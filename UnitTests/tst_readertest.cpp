// tst_readertest.cpp | UnitTests/tst_readertest.cpp | rev 1.7.2
#include "readerfeatures.h"
#include "readerview.h"
#include "readerwindow.h"

#include "pdfaction.h"
#include "pdfcompiler.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumentbuilder.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgetformmanager.h"
#include "pdfwidgettool.h"

#include <QLineEdit>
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

QTEST_MAIN(ReaderTest)

#include "tst_readertest.moc"
