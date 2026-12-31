// tst_readertest.cpp | UnitTests/tst_readertest.cpp | rev 1.9.0
#include "readerfeatures.h"
#include "readerview.h"
#include "readerwindow.h"

#include "pdfaction.h"
#include "pdfcompiler.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentwriter.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgetformmanager.h"
#include "pdfwidgettool.h"

#include <QAction>
#include <QLineEdit>
#include <QMenu>
#include <QSpinBox>
#include <QStatusBar>
#include <QTabWidget>
#include <QPainter>
#include <QPdfWriter>
#include <QTemporaryDir>
#include <QtTest>

class ReaderTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void loadErrors();
    void canvasAndNavigation();
    void search();
    void closeDuringSearch();
    void readerWindow();
    void facingPages();
    void autoCropPages();

private:
    QTemporaryDir m_directory;
    QString m_fileName;
};

void ReaderTest::initTestCase()
{
    QVERIFY(m_directory.isValid());
    m_fileName = m_directory.filePath(QStringLiteral("Reader sample.pdf"));
    QPdfWriter writer(m_fileName);
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setResolution(72);
    QPainter painter(&writer);
    QVERIFY(painter.isActive());
    painter.setFont(QFont(QStringLiteral("DejaVu Sans"), 24));
    painter.fillRect(QRect(40, 40, 200, 100), QColor(224, 32, 32));
    painter.drawText(QPoint(40, 225), QStringLiteral("Atlas"));
    QVERIFY(writer.newPage());
    painter.drawText(QPoint(40, 225), QStringLiteral("Delta"));
    QVERIFY(writer.newPage());
    painter.drawText(QPoint(40, 225), QStringLiteral("Atlas"));
    QVERIFY(painter.end());
}

void ReaderTest::loadErrors()
{
    pdf::ReaderView view;
    QString error;
    QVERIFY(!view.load(m_directory.filePath(QStringLiteral("missing.pdf")), &error));
    QVERIFY(!error.isEmpty());

    QFile invalid(m_directory.filePath(QStringLiteral("invalid.pdf")));
    QVERIFY(invalid.open(QIODevice::WriteOnly));
    QVERIFY(invalid.write("Invalid PDF") > 0);
    invalid.close();
    QVERIFY(!view.load(invalid.fileName(), &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!view.document());
    QCOMPARE(view.pageCount(), 0);

    QVERIFY2(view.load(m_fileName, &error), qPrintable(error));
    QVERIFY(error.isEmpty());
    QVERIFY(view.document());
    const auto loaded = view.document();
    QVERIFY(!view.load(m_fileName, &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(view.document().data(), loaded.data());
    QCOMPARE(view.fileName(), m_fileName);
    QCOMPARE(view.pageCount(), 3);
}

void ReaderTest::canvasAndNavigation()
{
    pdf::ReaderView view;
    view.resize(720, 480);
    QString error;
    QVERIFY2(view.load(m_fileName, &error), qPrintable(error));
    view.show();

    pdf::PDFWidget* widget = view.widget();
    pdf::PDFDrawWidgetProxy* proxy = widget->getDrawWidgetProxy();
    QVERIFY(widget->getAnnotationManager()->isReadOnly());
    QVERIFY(widget->getFormManager()->isReadOnlyForm());
    QCOMPARE(proxy->getPageLayout(), pdf::PageLayout::OneColumn);
    QVERIFY(proxy->getZoomFitHint() == pdf::PDFDrawWidgetProxy::ZoomHint::FitWidth);
    QCOMPARE(view.currentPage(), 0);

    // Wait for the asynchronous compiler and check the visible canvas, including page content.
    using Mode = pdf::PDFAsynchronousPageCompiler::CompileMode;
    QTRY_VERIFY_WITH_TIMEOUT(proxy->getCompiler()->getCompiledPage(0, Mode::None), 15000);
    const QImage image = widget->getDrawWidget()->getWidget()->grab().toImage();
    int red = 0;
    for (int y = 0; y < image.height(); y += 8)
    {
        for (int x = 0; x < image.width(); x += 8)
        {
            const QColor pixel = image.pixelColor(x, y);
            if (pixel.red() > 160 && pixel.green() < 90 && pixel.blue() < 90)
            {
                ++red;
            }
        }
    }
    QVERIFY(red > 50);

    auto* tools = widget->getToolManager();
    view.setSelectText(true);
    QVERIFY(tools->getActiveTool() == tools->getSelectTextTool());
    view.setSelectText(false);
    QVERIFY(!tools->getActiveTool());

    QSignalSpy changes(&view, &pdf::ReaderView::viewChanged);
    const auto* page = view.document()->getCatalog()->getPage(2);
    pdf::PDFActionGoTo goTo(pdf::PDFDestination::createFitH(page->getPageReference(), page->getMediaBox().bottom()), pdf::PDFDestination());
    view.followLink(&goTo);
    QCOMPARE(view.currentPage(), 2);
    QVERIFY(!changes.isEmpty());

    QSignalSpy messages(&view, &pdf::ReaderView::message);
    pdf::PDFActionGoTo missing(pdf::PDFDestination::createNamed("missing"), pdf::PDFDestination());
    view.followLink(&missing);
    QCOMPARE(messages.size(), 1);

    pdf::PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("S");
    factory << pdf::WrapName("URI");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("URI");
    factory << QStringLiteral("https://example.invalid/");
    factory.endDictionaryItem();
    factory.endDictionary();
    const auto external = pdf::PDFAction::parse(&view.document()->getStorage(), factory.takeObject());
    QVERIFY(external);
    view.followLink(external.data());
    QCOMPARE(messages.size(), 2);
    QCOMPARE(view.currentPage(), 2);
}

void ReaderTest::search()
{
    pdf::ReaderView view;
    view.resize(720, 480);
    QString error;
    QVERIFY2(view.load(m_fileName, &error), qPrintable(error));
    view.show();

    auto* features = view.features();
    QString status;
    connect(features, &pdf::ReaderFeatures::message, this, [&status](const QString& text) { status = text; });

    const QString query = QStringLiteral("Atlas");
    features->find(query);
    QTRY_COMPARE_WITH_TIMEOUT(status, QStringLiteral("1 of 2 matches, page 1"), 15000);
    features->find(query, true);
    QCOMPARE(status, QStringLiteral("2 of 2 matches, page 3"));
    QCOMPARE(view.currentPage(), 2);
    features->find(query);
    QCOMPARE(status, QStringLiteral("1 of 2 matches, page 1"));
    QCOMPARE(view.currentPage(), 0);

    // A superseded request must not replace the newer result.
    features->find(QStringLiteral("Delta"));
    features->find(QStringLiteral("Absent"));
    QTRY_COMPARE_WITH_TIMEOUT(status, QStringLiteral("No matches found."), 15000);
    features->find(QString());
    QVERIFY(status.isEmpty());
}

void ReaderTest::closeDuringSearch()
{
    QWidget parent;
    QPointer<pdf::ReaderView> view = new pdf::ReaderView(&parent);
    QString error;
    QVERIFY2(view->load(m_fileName, &error), qPrintable(error));
    QPointer<pdf::ReaderFeatures> features = view->features();
    features->find(QStringLiteral("Delta"));
    pdf::PDFDeferredDeletion::retire(view);
    pdf::PDFDeferredDeletion::flush();
    QVERIFY(!view);
    QVERIFY(!features);
}

void ReaderTest::readerWindow()
{
    const auto other = m_directory.filePath(QStringLiteral("Second & last.pdf"));
    QVERIFY(QFile::copy(m_fileName, other));
    pdf::ReaderWindow window;
    window.show();
    QTRY_VERIFY(window.isActiveWindow());
    auto* tabs = window.findChild<QTabWidget*>();
    auto* page = window.findChild<QSpinBox*>(QStringLiteral("pageNumber"));
    auto* zoom = window.findChild<QSpinBox*>(QStringLiteral("zoomPercent"));
    auto* query = window.findChild<QLineEdit*>(QStringLiteral("findText"));
    if (!tabs || !page || !zoom || !query)
        QFAIL("The reader is missing the document tabs, page selector, zoom control or search field.");
    QVERIFY(!page->isEnabled());

    window.openFile(m_fileName);
    QPointer<pdf::ReaderView> first = qobject_cast<pdf::ReaderView*>(tabs->currentWidget());
    if (!first)
        QFAIL("Opening a PDF did not create a reader tab.");
    QCOMPARE(page->maximum(), 3);
    zoom->setValue(125);
    QCOMPARE(first->widget()->getDrawWidgetProxy()->getZoom(), 1.25);
    page->setValue(3);
    QCOMPARE(first->currentPage(), 2);
    window.openFile(other);
    QCOMPARE(tabs->count(), 2);
    QCOMPARE(page->value(), 1);
    window.openFile(m_fileName);
    QCOMPARE(tabs->count(), 2);
    QCOMPARE(tabs->currentWidget(), first.data());
    QCOMPARE(page->value(), 3);
    QCOMPARE(zoom->value(), 125);

    QTest::keyClick(&window, Qt::Key_F, Qt::ControlModifier);
    QTRY_VERIFY(query->hasFocus());
    QTest::keyClicks(query, "Delta");
    QTest::keyClick(query, Qt::Key_Return);
    QTRY_COMPARE_WITH_TIMEOUT(window.statusBar()->currentMessage(), QStringLiteral("1 of 1 matches, page 2"), 15000);
    QCOMPARE(page->value(), 2);
    QTest::keyClick(query, Qt::Key_Escape);
    QVERIFY(!query->isVisible());
    QTest::keyClick(&window, Qt::Key_F11);
    QTRY_VERIFY(window.isFullScreen());
    QTest::keyClick(&window, Qt::Key_Escape);
    QTRY_VERIFY(!window.isFullScreen());
    QTest::keyClick(&window, Qt::Key_W, Qt::ControlModifier);
    QCOMPARE(tabs->count(), 1);
    pdf::PDFDeferredDeletion::flush();
    QVERIFY(!first);
    QTest::keyClick(&window, Qt::Key_W, Qt::ControlModifier);
    QCOMPARE(tabs->count(), 0);
    QVERIFY(!page->isEnabled());
    window.openFile(m_fileName);
    QCOMPARE(tabs->count(), 1);
}

void ReaderTest::facingPages()
{
    pdf::ReaderWindow window;
    window.resize(900, 750);
    window.show();
    auto* tabs = window.findChild<QTabWidget*>();
    auto* facing = window.findChild<QAction*>(QStringLiteral("facingPages"));
    auto* right = window.findChild<QAction*>(QStringLiteral("firstPageOnRightSide"));
    auto* crop = window.findChild<QAction*>(QStringLiteral("autoCropPages"));
    QVERIFY(tabs && facing && right && crop);
    auto* menu = qobject_cast<QMenu*>(facing->parent());
    QVERIFY(menu);
    QCOMPARE(menu->title(), QStringLiteral("&View"));
    QCOMPARE(menu->actions().indexOf(right), menu->actions().indexOf(facing) + 1);
    QVERIFY(menu->actions().contains(crop));
    QCOMPARE(right->text(), QStringLiteral("First page on right side"));
    QCOMPARE(crop->text(), QStringLiteral("Auto-crop Pages"));
    QVERIFY(right->isCheckable() && crop->isCheckable());
    QVERIFY(!right->isEnabled() && !crop->isEnabled());

    window.openFile(m_fileName);
    auto* view = qobject_cast<pdf::ReaderView*>(tabs->currentWidget());
    QVERIFY(view);
    auto* proxy = view->widget()->getDrawWidgetProxy();
    QVERIFY(!right->isEnabled() && !right->isChecked());
    QVERIFY(crop->isEnabled() && !crop->isChecked());
    facing->trigger();
    QVERIFY(facing->isChecked() && right->isEnabled());
    QCOMPARE(proxy->getPageLayout(), pdf::PageLayout::TwoColumnLeft);
    proxy->zoom(0.15);
    proxy->goToPage(0);
    const auto left = proxy->getSnapshot();
    QVERIFY(left.hasPage(0) && left.hasPage(1));
    QCOMPARE(left.getPageSnapshot(0)->rect.top(), left.getPageSnapshot(1)->rect.top());
    // The subpixel gutter can round to zero, so QRectF edges can touch.
    QVERIFY(left.getPageSnapshot(0)->rect.right() <= left.getPageSnapshot(1)->rect.left());

    right->trigger();
    QVERIFY(facing->isChecked() && right->isChecked());
    QCOMPARE(proxy->getPageLayout(), pdf::PageLayout::TwoColumnRight);
    const auto spread = proxy->getSnapshot();
    QVERIFY(spread.hasPage(0) && spread.hasPage(1) && spread.hasPage(2));
    QVERIFY(spread.getPageSnapshot(0)->rect.bottom() < spread.getPageSnapshot(1)->rect.top());
    QCOMPARE(spread.getPageSnapshot(0)->rect.left(), spread.getPageSnapshot(2)->rect.left());
    QCOMPARE(spread.getPageSnapshot(1)->rect.top(), spread.getPageSnapshot(2)->rect.top());
    QVERIFY(spread.getPageSnapshot(1)->rect.right() <= spread.getPageSnapshot(2)->rect.left());

    crop->trigger();
    QVERIFY(view->isAutoCropPages() && right->isChecked());
    const auto second = m_directory.filePath(QStringLiteral("Other layout.pdf"));
    QVERIFY(QFile::copy(m_fileName, second));
    window.openFile(second);
    QCOMPARE(tabs->count(), 2);
    QVERIFY(!right->isChecked() && !crop->isChecked());
    tabs->setCurrentWidget(view);
    QVERIFY(facing->isChecked() && right->isChecked() && crop->isChecked());
    right->trigger();
    QCOMPARE(proxy->getPageLayout(), pdf::PageLayout::TwoColumnLeft);
    QVERIFY(facing->isChecked() && !right->isChecked() && crop->isChecked());
}

void ReaderTest::autoCropPages()
{
    // Asymmetric margins distinguish the PDF origin from the raster's top left.
    const QRectF paper(0, 0, 480, 640);
    const QRectF content(72, 196, 240, 320);
    const QRectF blank(0, 0, 358, 512);
    const QRectF turnedContent(110, 60, 310, 140);
    pdf::PDFDocumentBuilder builder;
    pdf::PDFPageContentStreamBuilder stream(&builder, pdf::PDFContentStreamBuilder::CoordinateSystem::PDF);
    QPainter* painter = stream.beginNewPage(paper);
    QVERIFY(painter);
    painter->fillRect(paper, QColor(253, 253, 253));
    painter->fillRect(content, Qt::red);
    stream.end(painter);
    builder.appendPage(blank);
    const auto turned = builder.appendPage(QRectF(0, 0, 520, 440));
    builder.setPageRotation(turned, pdf::PageRotation::Rotate90);
    painter = stream.begin(turned);
    QVERIFY(painter);
    painter->fillRect(turnedContent, Qt::blue);
    stream.end(painter);
    const auto document = builder.build();
    const auto path = m_directory.filePath(QStringLiteral("Mixed margins.pdf"));
    pdf::PDFDocumentWriter writer(nullptr);
    const auto result = writer.write(path, &document, false);
    QVERIFY2(bool(result), qPrintable(result.getErrorMessage()));

    pdf::ReaderWindow window;
    window.resize(900, 700);
    window.show();
    window.openFile(path);
    auto* view = window.findChild<pdf::ReaderView*>();
    auto* crop = window.findChild<QAction*>(QStringLiteral("autoCropPages"));
    auto* fitWidth = window.findChild<QAction*>(QStringLiteral("fitWidth"));
    auto* fitHeight = window.findChild<QAction*>(QStringLiteral("fitHeight"));
    QVERIFY(view && crop && fitWidth && fitHeight);
    auto* proxy = view->widget()->getDrawWidgetProxy();
    auto* canvas = view->widget()->getDrawWidget()->getWidget();
    proxy->setPageLayout(pdf::PageLayout::SinglePage);
    fitWidth->trigger();
    QTRY_VERIFY(canvas->width() > 0 && proxy->getSnapshot().hasPage(0));
    QCOMPARE(proxy->getPageViewBox(0), paper);
    const auto originalZoom = proxy->getZoom();
    const auto closeBox = [](QRectF actual, QRectF expected)
    {
        // Allow for rounding out to a pixel on the detection raster.
        return actual.isValid() && expected.adjusted(-3, -3, 3, 3).contains(actual) &&
               actual.adjusted(-3, -3, 3, 3).contains(expected);
    };

    crop->trigger();
    QVERIFY(crop->isChecked() && view->isAutoCropPages());
    QTRY_VERIFY_WITH_TIMEOUT(closeBox(proxy->getPageViewBox(0), content), 15000);
    QCOMPARE(view->document()->getCatalog()->getPage(0)->getMediaBox(), paper);
    QVERIFY(proxy->getZoomFitHint() == pdf::PDFDrawWidgetProxy::ZoomHint::FitWidth);
    QTRY_VERIFY(proxy->getZoom() > 1.9 * originalZoom);
    const auto fits = [proxy, canvas](int page, bool width)
    {
        const auto snapshot = proxy->getSnapshot();
        const auto* item = snapshot.getPageSnapshot(page);
        if (!item)
            return false;
        const QRectF mapped = item->pageToDeviceMatrix.mapRect(proxy->getPageViewBox(page));
        if (QLineF(mapped.topLeft(), item->rect.topLeft()).length() > 0.01 ||
            QLineF(mapped.bottomRight(), item->rect.bottomRight()).length() > 0.01)
            return false;
        const auto unused = width ? canvas->width() - item->rect.width() : canvas->height() - item->rect.height();
        return unused >= 0 && unused <= 3;
    };
    QTRY_VERIFY(fits(0, true));
    fitHeight->trigger();
    QVERIFY(proxy->getZoomFitHint() == pdf::PDFDrawWidgetProxy::ZoomHint::FitHeight);
    QTRY_VERIFY(fits(0, false));
    const auto croppedZoom = proxy->getZoom();

    // The same mapping must place the content and hit-test it in original page coordinates.
    const auto snapshot = proxy->getSnapshot();
    const auto* item = snapshot.getPageSnapshot(0);
    QVERIFY(item);
    const auto box = proxy->getPageViewBox(0);
    QVERIFY(closeBox(item->pageToDeviceMatrix.mapRect(box), item->rect));
    QPointF hit;
    QCOMPARE(proxy->getPageUnderPoint(item->rect.center(), &hit), 0);
    QVERIFY(QLineF(hit, content.center()).length() < 3.0);

    using Mode = pdf::PDFAsynchronousPageCompiler::CompileMode;
    QTRY_VERIFY_WITH_TIMEOUT(proxy->getCompiler()->getCompiledPage(0, Mode::None), 15000);
    const QImage image = canvas->grab().toImage();
    // Sample inside the new upper left corner, where uncropped paper would be white.
    const QPointF inside = item->rect.topLeft() + QPointF(item->rect.width() / 8, item->rect.height() / 8);
    const QPoint sample = (inside * image.devicePixelRatio()).toPoint();
    QVERIFY(image.rect().contains(sample));
    const QColor color = image.pixelColor(sample);
    QVERIFY(color.red() > 160 && color.green() < 90 && color.blue() < 90);

    proxy->goToPage(1);
    QTRY_VERIFY(fits(1, false));
    QCOMPARE(proxy->getPageViewBox(1), blank);
    proxy->goToPage(2);
    QTRY_VERIFY_WITH_TIMEOUT(closeBox(proxy->getPageViewBox(2), turnedContent), 15000);
    QTRY_VERIFY(fits(2, false));
    const auto rotated = proxy->getSnapshot();
    const auto* rotatedPage = rotated.getPageSnapshot(2);
    QVERIFY(rotatedPage && rotatedPage->rect.height() > rotatedPage->rect.width());
    for (int i = 0; i < 4; ++i)
    {
        proxy->performOperation(pdf::PDFDrawWidgetProxy::RotateRight);
        fitWidth->trigger();
        QTRY_VERIFY(fits(2, true));
        fitHeight->trigger();
        QTRY_VERIFY(fits(2, false));
    }

    proxy->goToPage(0);
    crop->trigger();
    QVERIFY(!crop->isChecked() && !view->isAutoCropPages());
    QCOMPARE(proxy->getPageViewBox(0), paper);
    QCOMPARE(proxy->getPageViewBox(2), QRectF(0, 0, 520, 440));
    QTRY_VERIFY(fits(0, false));
    QVERIFY(proxy->getZoom() < 0.55 * croppedZoom);
    fitWidth->trigger();
    QTRY_VERIFY(fits(0, true));
    QVERIFY(qAbs(proxy->getZoom() - originalZoom) < 0.01);

    // Reuse the cached bounds in continuous and facing layouts. The narrower
    // page must fit in the viewport even when a wider page owns the scrollbar.
    crop->trigger();
    proxy->setPageLayout(pdf::PageLayout::OneColumn);
    proxy->goToPage(0);
    fitWidth->trigger();
    QTRY_VERIFY(fits(0, true));
    auto visibleWidth = [proxy, canvas](int page)
    {
        const auto current = proxy->getSnapshot();
        const auto* entry = current.getPageSnapshot(page);
        return entry && entry->rect.left() >= -1 && entry->rect.right() <= canvas->width() + 1;
    };
    QTRY_VERIFY(visibleWidth(0));
    proxy->goToPage(2);
    QTRY_VERIFY(fits(2, true));
    QTRY_VERIFY(visibleWidth(2));

    proxy->setPageLayout(pdf::PageLayout::TwoColumnLeft);
    proxy->goToPage(0);
    fitWidth->trigger();
    const auto pairFits = [proxy, canvas]()
    {
        const auto current = proxy->getSnapshot();
        if (!current.hasPage(0) || !current.hasPage(1))
            return false;
        const QRectF pair = current.getPageSnapshot(0)->rect.united(current.getPageSnapshot(1)->rect);
        return pair.left() >= -1 && pair.right() <= canvas->width() + 1 && pair.width() >= canvas->width() - 3;
    };
    QTRY_VERIFY(pairFits());
    fitHeight->trigger();
    QTRY_VERIFY(fits(1, false));
    auto* right = window.findChild<QAction*>(QStringLiteral("firstPageOnRightSide"));
    QVERIFY(right && right->isEnabled());
    right->trigger();
    QTRY_VERIFY(fits(0, false));
    QVERIFY(crop->isChecked() && right->isChecked());
}

QTEST_MAIN(ReaderTest)

#include "tst_readertest.moc"
