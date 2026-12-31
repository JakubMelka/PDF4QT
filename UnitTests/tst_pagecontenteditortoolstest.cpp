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
#include "pdfcompiler.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentdrawinterface.h"
#include "pdfdrawwidget.h"
#include "pdfpagecontenteditortools.h"
#include "pdfpagecontentelements.h"

#include <QtTest>
#include <QApplication>
#include <QPainter>
#include <QPalette>
#include <QPointer>
#include <QScopeGuard>

#include <memory>

class PageContentEditorToolsTest : public QObject
{
    Q_OBJECT

private slots:
    void toolIsDeactivatedAfterSingleElement();
    void lineToolForgetsStartPointOfUnfinishedLine();
    void previewIsDrawnWhilePageIsNotCompiled();
    void pageContentIsDrawnWhenPageIsCompiled();
    void toolStateIsFinishedBeforeSceneChanges();
    void toolRetiredBySceneChange_data();
    void toolRetiredBySceneChange();
    void selectionUsesModifiersOfEvent();
    void dragUsesModifiersOfRelease();
    void elementRemovedUnderPressedButton();
    void removedElementsLeaveSelection();
    void formLayoutKeepsUnpairedElements();
    void sceneLeavesViewInItsCall_data();
    void sceneLeavesViewInItsCall();
    void textSelectionHasViewColors();
    void toolSurvivesItsProxy();
    void toolForgetsItsProxy();
};

/// A rectangle tool (a pick tool in its stack), which shows its proxy
class ProxyProbeRectangleTool : public pdf::PDFCreatePCElementRectangleTool
{
public:
    using pdf::PDFCreatePCElementRectangleTool::PDFCreatePCElementRectangleTool;

    pdf::PDFDrawWidgetProxy* proxy() const { return getProxy(); }
};

/// Widget with a single page document, on which the page content editing tools
/// are tested. The page is large enough to be entirely visible in the widget.
struct EditorToolsFixture
{
    pdf::PDFDocument document;
    pdf::PDFCMSManager cms{nullptr};
    pdf::PDFWidget widget{&cms, pdf::RendererEngine::QPainter, nullptr};
    pdf::PDFPageContentScene scene{nullptr};

    explicit EditorToolsFixture(pdf::PDFDocument doc) : document(std::move(doc))
    {
        widget.resize(800, 800);
        widget.getDrawWidget()->getWidget()->resize(800, 800);
        pdf::PDFModifiedDocument modified(&document, nullptr);
        widget.setDocument(modified, {});
        scene.setWidget(&widget);
        scene.setActive(true);
    }

    ~EditorToolsFixture()
    {
        scene.setActive(false);
        scene.setWidget(nullptr);
        widget.setDocument(pdf::PDFModifiedDocument(), {});
    }

    /// Returns position in the widget, on which the given point of the first page lies.
    QPoint getDevicePoint(QPointF pagePoint) const
    {
        const auto snapshot = widget.getDrawWidgetProxy()->getSnapshot();
        Q_ASSERT(!snapshot.items.empty());
        return snapshot.items.front().pageToDeviceMatrix.map(pagePoint).toPoint();
    }

    /// Returns area of the widget, which is covered by the given rectangle of the first page.
    QRectF getDeviceRect(QRectF pageRect) const
    {
        const auto snapshot = widget.getDrawWidgetProxy()->getSnapshot();
        Q_ASSERT(!snapshot.items.empty());
        return snapshot.items.front().pageToDeviceMatrix.mapRect(pageRect);
    }

    /// Creates two rectangles 50 .. 130 and 200 .. 280 (both directions), nothing is selected.
    std::vector<pdf::PDFInteger> createRectangles()
    {
        pdf::PDFCreatePCElementRectangleTool tool(widget.getDrawWidgetProxy(), &scene, false, nullptr);
        for (const QPointF corner : { QPointF(50, 50), QPointF(200, 200) })
        {
            tool.setActive(true);
            click(&tool, corner);
            click(&tool, corner + QPointF(80, 80));
            tool.setActive(false);
        }
        scene.setSelectedElementIds({ });
        const std::set<pdf::PDFInteger> ids = scene.getElementIds();
        return std::vector<pdf::PDFInteger>(ids.cbegin(), ids.cend());
    }

    /// Sends an event of the left button to the scene (the dispatch of the draw widget).
    void sendToScene(QEvent::Type type, QPointF pagePoint, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        const QPoint position = getDevicePoint(pagePoint);
        const Qt::MouseButton button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
        QMouseEvent event(type, position, position, button, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, modifiers);
        event.ignore();
        switch (type)
        {
            case QEvent::MouseMove:
                scene.mouseMoveEvent(&widget, &event);
                break;
            case QEvent::MouseButtonPress:
                scene.mousePressEvent(&widget, &event);
                break;
            default:
                scene.mouseReleaseEvent(&widget, &event);
                break;
        }
    }

    /// Sends a left button click to the tool.
    void click(pdf::PDFWidgetTool* tool, QPointF pagePoint, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        const QPoint position = getDevicePoint(pagePoint);
        QMouseEvent move(QEvent::MouseMove, position, position, Qt::NoButton, Qt::NoButton, modifiers);
        QMouseEvent press(QEvent::MouseButtonPress, position, position, Qt::LeftButton, Qt::LeftButton, modifiers);
        QMouseEvent release(QEvent::MouseButtonRelease, position, position, Qt::LeftButton, Qt::NoButton, modifiers);
        tool->mouseMoveEvent(&widget, &move);
        tool->mousePressEvent(&widget, &press);
        tool->mouseReleaseEvent(&widget, &release);
    }
};

static pdf::PDFDocument createSinglePageDocument()
{
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 400, 400));
    return builder.build();
}

void PageContentEditorToolsTest::toolIsDeactivatedAfterSingleElement()
{
    EditorToolsFixture fixture(createSinglePageDocument());
    pdf::PDFCreatePCElementRectangleTool tool(fixture.widget.getDrawWidgetProxy(), &fixture.scene, false, nullptr);
    tool.setActive(true);

    fixture.click(&tool, QPointF(50, 50));
    fixture.click(&tool, QPointF(150, 100));

    QCOMPARE(fixture.scene.getElementIds().size(), size_t(1));
    QVERIFY(!tool.isActive());
}

void PageContentEditorToolsTest::lineToolForgetsStartPointOfUnfinishedLine()
{
    EditorToolsFixture fixture(createSinglePageDocument());
    pdf::PDFCreatePCElementLineTool tool(fixture.widget.getDrawWidgetProxy(), &fixture.scene, true, false, nullptr);

    // The user picks the start point of a horizontal line and leaves the tool
    tool.setActive(true);
    fixture.click(&tool, QPointF(50, 50));
    QVERIFY(fixture.scene.isEmpty());
    tool.setActive(false);

    // The start point of the unfinished line must not be used in the next session,
    // the first picked point is the start point of a new line
    tool.setActive(true);
    fixture.click(&tool, QPointF(100, 300));
    QVERIFY(fixture.scene.isEmpty());

    fixture.click(&tool, QPointF(300, 300));

    const std::set<pdf::PDFInteger> elementIds = fixture.scene.getElementIds();
    QCOMPARE(elementIds.size(), size_t(1));
    const pdf::PDFPageContentElementLine* element = fixture.scene.getElementById(*elementIds.begin())->asElementLine();
    QVERIFY(element);

    const QLineF line = element->getLine();
    QVERIFY(qAbs(line.p1().x() - 100.0) < 2.0);
    QVERIFY(qAbs(line.p1().y() - 300.0) < 2.0);
    QVERIFY(qAbs(line.p2().x() - 300.0) < 2.0);
    QVERIFY(qAbs(line.p2().y() - 300.0) < 2.0);
}

/// Counts, how many times the draw interfaces were asked to draw a page.
struct CountingDrawInterface : public pdf::IDocumentDrawInterface
{
    virtual void drawPage(QPainter* painter,
                          pdf::PDFInteger pageIndex,
                          const pdf::PDFPrecompiledPage* compiledPage,
                          pdf::PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const pdf::PDFColorConvertor& convertor,
                          QList<pdf::PDFRenderError>& errors) const override
    {
        Q_UNUSED(painter);
        Q_UNUSED(pageIndex);
        Q_UNUSED(compiledPage);
        Q_UNUSED(layoutGetter);
        Q_UNUSED(pagePointToDevicePointMatrix);
        Q_UNUSED(convertor);
        Q_UNUSED(errors);

        ++drawPageCount;
    }

    mutable int drawPageCount = 0;
};

void PageContentEditorToolsTest::previewIsDrawnWhilePageIsNotCompiled()
{
    // The preview of the created element is drawn by a draw interface of the tool.
    // The draw interfaces must be asked to draw even when the compiled page is not
    // available yet, otherwise the preview disappears while the page is compiled.
    EditorToolsFixture fixture(createSinglePageDocument());
    auto* proxy = fixture.widget.getDrawWidgetProxy();

    CountingDrawInterface drawInterface;
    proxy->registerDrawInterface(&drawInterface);

    // The compiled page is not available while the page is being compiled - the
    // stopped compiler returns no compiled page in the same way.
    if (proxy->getCompiler()->getState() == pdf::PDFAsynchronousPageCompiler::State::Active)
    {
        proxy->getCompiler()->stop(true);
    }

    QImage image(800, 800, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);

    {
        QPainter painter(&image);
        proxy->draw(&painter, QRect(0, 0, 800, 800));
    }

    proxy->unregisterDrawInterface(&drawInterface);
    QVERIFY(drawInterface.drawPageCount > 0);
}

void PageContentEditorToolsTest::pageContentIsDrawnWhenPageIsCompiled()
{
    // Counterpart of previewIsDrawnWhilePageIsNotCompiled - the content of the compiled
    // page must still be drawn, the draw interfaces must not have replaced it.
    pdf::PDFDocumentBuilder builder;
    const auto page = builder.appendPage(QRectF(0, 0, 400, 400));
    builder.createAnnotationSquare(page, QRectF(50, 50, 300, 300), 5.0, Qt::black, Qt::black, QString(), QString(), QString());

    EditorToolsFixture fixture(builder.build());
    auto* proxy = fixture.widget.getDrawWidgetProxy();

    QImage image(800, 800, QImage::Format_ARGB32_Premultiplied);

    auto drawAndCountPaperPixels = [&]() -> int
    {
        image.fill(Qt::transparent);
        QPainter painter(&image);
        proxy->draw(&painter, QRect(0, 0, 800, 800));
        painter.end();

        int paperPixels = 0;
        for (int y = 0; y < image.height(); ++y)
        {
            for (int x = 0; x < image.width(); ++x)
            {
                if (image.pixelColor(x, y) == QColor(Qt::white))
                {
                    ++paperPixels;
                }
            }
        }

        return paperPixels;
    };

    // The page is compiled asynchronously, the paper of the page appears when it is done
    QTRY_VERIFY_WITH_TIMEOUT(drawAndCountPaperPixels() > 10000, 10000);
}

void PageContentEditorToolsTest::toolStateIsFinishedBeforeSceneChanges()
{
    // Emit last (CLAUDE.md, lifetime): the scene emits sceneChanged from addElement, its slot may run
    // anything - the tool has finished its own element before (the dot and the line forget their page,
    // so the next pick starts a new element; P2S6INTAPP item 5, PDFCreatePCElementDotTool::onPointPicked)
    EditorToolsFixture fixture(createSinglePageDocument());
    pdf::PDFCreatePCElementDotTool dotTool(fixture.widget.getDrawWidgetProxy(), &fixture.scene, nullptr);
    dotTool.setActive(true);

    std::vector<pdf::PDFInteger> pagesAtChange;
    QMetaObject::Connection connection = QObject::connect(&fixture.scene, &pdf::PDFPageContentScene::sceneChanged, &fixture.scene, [&dotTool, &pagesAtChange](bool)
    {
        pagesAtChange.push_back(dotTool.getElement()->getPageIndex());
    });
    fixture.click(&dotTool, QPointF(50, 50));
    QObject::disconnect(connection);
    QCOMPARE(fixture.scene.getElementIds().size(), size_t(1));
    QVERIFY(!pagesAtChange.empty());
    QCOMPARE(pagesAtChange.front(), pdf::PDFInteger(-1));
    dotTool.setActive(false);

    // The line: the start point and the page of the finished line are forgotten before the change
    pdf::PDFCreatePCElementLineTool lineTool(fixture.widget.getDrawWidgetProxy(), &fixture.scene, true, false, nullptr);
    lineTool.setActive(true);
    pagesAtChange.clear();
    connection = QObject::connect(&fixture.scene, &pdf::PDFPageContentScene::sceneChanged, &fixture.scene, [&lineTool, &pagesAtChange](bool)
    {
        pagesAtChange.push_back(lineTool.getElement()->getPageIndex());
    });
    fixture.click(&lineTool, QPointF(100, 300));
    fixture.click(&lineTool, QPointF(300, 300));
    QObject::disconnect(connection);
    QCOMPARE(fixture.scene.getElementIds().size(), size_t(2));
    QVERIFY(!pagesAtChange.empty());
    QCOMPARE(pagesAtChange.front(), pdf::PDFInteger(-1));
}

void PageContentEditorToolsTest::selectionUsesModifiersOfEvent()
{
    // Ctrl adds an element to the selection, Shift takes it out - by the modifiers of the mouse event, not by the keys
    // held now, when the event may have waited in the queue
    EditorToolsFixture fixture(createSinglePageDocument());
    pdf::PDFCreatePCElementRectangleTool tool(fixture.widget.getDrawWidgetProxy(), &fixture.scene, false, nullptr);
    for (const QPointF corner : { QPointF(50, 50), QPointF(200, 200) })
    {
        tool.setActive(true);
        fixture.click(&tool, corner);
        fixture.click(&tool, corner + QPointF(80, 80));
        tool.setActive(false);
    }
    const std::set<pdf::PDFInteger> ids = fixture.scene.getElementIds();
    QCOMPARE(ids.size(), size_t(2));
    fixture.scene.setSelectedElementIds({ });

    const auto click = [&fixture](QPointF pagePoint, Qt::KeyboardModifiers modifiers)
    {
        const QPoint position = fixture.getDevicePoint(pagePoint);
        QMouseEvent press(QEvent::MouseButtonPress, position, position, Qt::LeftButton, Qt::LeftButton, modifiers);
        QMouseEvent release(QEvent::MouseButtonRelease, position, position, Qt::LeftButton, Qt::NoButton, modifiers);
        fixture.scene.mousePressEvent(&fixture.widget, &press);
        fixture.scene.mouseReleaseEvent(&fixture.widget, &release);
    };
    QCOMPARE(QApplication::keyboardModifiers(), Qt::KeyboardModifiers(Qt::NoModifier));
    click(QPointF(90, 90), Qt::NoModifier);
    QCOMPARE(fixture.scene.getSelectedElementIds(), std::set<pdf::PDFInteger>({ *ids.begin() }));
    click(QPointF(240, 240), Qt::ControlModifier);
    QCOMPARE(fixture.scene.getSelectedElementIds(), ids);
    click(QPointF(90, 90), Qt::ShiftModifier);
    QCOMPARE(fixture.scene.getSelectedElementIds(), std::set<pdf::PDFInteger>({ *ids.rbegin() }));
}

void PageContentEditorToolsTest::dragUsesModifiersOfRelease()
{
    // Ctrl held at the release of a drag copies the element, its cursor says it during the drag - by the modifiers
    // of the events
    EditorToolsFixture fixture(createSinglePageDocument());
    const std::vector<pdf::PDFInteger> ids = fixture.createRectangles();
    QCOMPARE(ids.size(), size_t(2));
    const QPointF center(90, 90);
    const QPointF end = center + QPointF(20, 30);
    const QRectF original = fixture.scene.getElementById(ids.front())->getBoundingBox();

    for (const Qt::KeyboardModifiers modifiers : { Qt::KeyboardModifiers(Qt::ControlModifier), Qt::KeyboardModifiers(Qt::NoModifier) })
    {
        const bool isCopy = modifiers.testFlag(Qt::ControlModifier);
        fixture.sendToScene(QEvent::MouseButtonPress, center);
        fixture.sendToScene(QEvent::MouseMove, end, modifiers);
        fixture.sendToScene(QEvent::MouseMove, end, modifiers);
        QVERIFY(fixture.scene.getCursor().has_value());
        QCOMPARE(fixture.scene.getCursor()->shape(), isCopy ? Qt::DragCopyCursor : Qt::DragMoveCursor);
        fixture.sendToScene(QEvent::MouseButtonRelease, end, modifiers);

        // The copy leaves the original, the move takes it along (by the distance of the mouse, whole pixels)
        QCOMPARE(fixture.scene.getElementIds().size(), size_t(3));
        const QPointF distance = fixture.scene.getElementById(ids.front())->getBoundingBox().center() - original.center();
        const QPointF expected = isCopy ? QPointF() : QPointF(20, 30);
        QVERIFY2(QLineF(distance, expected).length() < (isCopy ? 0.001 : 1.0), qPrintable(QStringLiteral("%1 %2").arg(distance.x()).arg(distance.y())));
    }
}

void PageContentEditorToolsTest::elementRemovedUnderPressedButton()
{
    // The key Delete (or an Undo) removes the element, on which the mouse button is held: the next moves and the
    // release find no element and change nothing
    EditorToolsFixture fixture(createSinglePageDocument());
    const std::vector<pdf::PDFInteger> ids = fixture.createRectangles();
    QCOMPARE(ids.size(), size_t(2));

    fixture.sendToScene(QEvent::MouseButtonPress, QPointF(90, 90));
    QCOMPARE(fixture.scene.getSelectedElementIds(), std::set<pdf::PDFInteger>({ ids.front() }));
    QKeyEvent key(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
    fixture.scene.keyPressEvent(&fixture.widget, &key);
    QVERIFY(key.isAccepted());
    QCOMPARE(fixture.scene.getElementIds(), std::set<pdf::PDFInteger>({ ids.back() }));

    fixture.sendToScene(QEvent::MouseMove, QPointF(120, 120));
    fixture.sendToScene(QEvent::MouseMove, QPointF(240, 240));
    fixture.sendToScene(QEvent::MouseButtonRelease, QPointF(240, 240));
    QCOMPARE(fixture.scene.getElementIds(), std::set<pdf::PDFInteger>({ ids.back() }));

    // The button is free again: a click selects the other element
    fixture.sendToScene(QEvent::MouseButtonPress, QPointF(240, 240));
    fixture.sendToScene(QEvent::MouseButtonRelease, QPointF(240, 240));
    QCOMPARE(fixture.scene.getSelectedElementIds(), std::set<pdf::PDFInteger>({ ids.back() }));
}

void PageContentEditorToolsTest::removedElementsLeaveSelection()
{
    // Clear All and the delete button of the list remove elements by their ids, also the selected ones; what is
    // selected afterwards has them no more, so an arrangement works with the elements of the scene only
    EditorToolsFixture fixture(createSinglePageDocument());
    const std::vector<pdf::PDFInteger> ids = fixture.createRectangles();
    QCOMPARE(ids.size(), size_t(2));
    fixture.scene.setSelectedElementIds({ ids.front(), ids.back() });

    int selectionChanges = 0;
    QObject::connect(&fixture.scene, &pdf::PDFPageContentScene::selectionChanged, &fixture.scene, [&selectionChanges]() { ++selectionChanges; });
    const QRectF rectangle = fixture.scene.getElementById(ids.back())->getBoundingBox();
    fixture.scene.removeElementsById({ ids.front() });
    QCOMPARE(selectionChanges, 1);
    QCOMPARE(fixture.scene.getSelectedElementIds(), std::set<pdf::PDFInteger>({ ids.back() }));
    fixture.scene.performOperation(int(pdf::PDFPageContentElementManipulator::Operation::AlignLeft));
    QCOMPARE(fixture.scene.getElementById(ids.back())->getBoundingBox(), rectangle);

    // A saved selection may still contain a removed rectangle. Arrange only the one still in the scene.
    fixture.scene.setSelectedElementIds({ ids.front(), ids.back() });
    fixture.scene.performOperation(int(pdf::PDFPageContentElementManipulator::Operation::AlignLeft));
    QCOMPARE(fixture.scene.getElementById(ids.back())->getBoundingBox(), rectangle);

    // Nothing is selected without an element: the key Delete is not taken from the shortcuts of the application
    fixture.scene.removeElementsById({ ids.back() });
    fixture.scene.setSelectedElementIds({ ids.front() });
    QVERIFY(fixture.scene.isEmpty());
    QKeyEvent key(QEvent::ShortcutOverride, Qt::Key_Delete, Qt::NoModifier);
    key.ignore();
    fixture.scene.shortcutOverrideEvent(&fixture.widget, &key);
    QVERIFY(!key.isAccepted());
}

void PageContentEditorToolsTest::formLayoutKeepsUnpairedElements()
{
    pdf::PDFPageContentScene scene(nullptr);
    const auto addRectangle = [&scene](QRectF bounds)
    {
        auto* element = new pdf::PDFPageContentElementRectangle();
        element->setPageIndex(0);
        element->setRectangle(bounds);
        scene.addElement(element);
        return element->getElementId();
    };

    // The lower pair has greater overlap and is matched first. The two left-only
    // rows have equal centers and must keep their original order after sorting.
    const auto lowerLeft = addRectangle(QRectF(65, 20, 30, 30));
    const auto upperRight = addRectangle(QRectF(320, 200, 40, 30));
    const auto firstLeft = addRectangle(QRectF(10, 80, 45, 30));
    const auto secondLeft = addRectangle(QRectF(112, 85, 30, 20));
    const auto lowerRight = addRectangle(QRectF(310, 28, 34, 20));
    const auto upperLeft = addRectangle(QRectF(55, 195, 30, 20));
    const auto onlyRight = addRectangle(QRectF(240, 290, 100, 20));
    const auto ids = scene.getElementIds();
    scene.setSelectedElementIds(ids);
    scene.performOperation(int(pdf::PDFPageContentElementManipulator::Operation::LayoutForm));
    QCOMPARE(scene.getElementIds(), ids);

    // The unpaired right element sets the column width. Each pair consumes the
    // height of its taller element, with both elements aligned at the top.
    QCOMPARE(scene.getElementById(onlyRight)->getBoundingBox(), QRectF(260, 290, 100, 20));
    QCOMPARE(scene.getElementById(upperLeft)->getBoundingBox(), QRectF(10, 270, 30, 20));
    QCOMPARE(scene.getElementById(upperRight)->getBoundingBox(), QRectF(260, 260, 40, 30));
    QCOMPARE(scene.getElementById(firstLeft)->getBoundingBox(), QRectF(10, 230, 45, 30));
    QCOMPARE(scene.getElementById(secondLeft)->getBoundingBox(), QRectF(10, 210, 30, 20));
    QCOMPARE(scene.getElementById(lowerLeft)->getBoundingBox(), QRectF(10, 180, 30, 30));
    QCOMPARE(scene.getElementById(lowerRight)->getBoundingBox(), QRectF(260, 190, 34, 20));
}

void PageContentEditorToolsTest::sceneLeavesViewInItsCall_data()
{
    QTest::addColumn<QString>("gesture");
    for (const char* gesture : { "select", "deselect", "move" })
    {
        QTest::newRow(gesture) << QString::fromLatin1(gesture);
    }
}

void PageContentEditorToolsTest::sceneLeavesViewInItsCall()
{
    // A receiver of a signal of the scene closes the tool, which takes the scene out of the view at once
    // (PDFAppToolDrawingPart::retire): the scene has no widget then and the rest of its call does not ask for it
    QFETCH(QString, gesture);
    EditorToolsFixture fixture(createSinglePageDocument());
    const std::vector<pdf::PDFInteger> ids = fixture.createRectangles();
    QCOMPARE(ids.size(), size_t(2));

    int closes = 0;
    bool isClosing = false;
    const auto close = [&fixture, &closes, &isClosing]()
    {
        if (!isClosing && fixture.scene.isActive())
        {
            isClosing = true;
            ++closes;
            fixture.scene.setActive(false);
            fixture.scene.setWidget(nullptr);
        }
    };

    QObject context;
    if (gesture == QStringLiteral("select"))
    {
        QObject::connect(&fixture.scene, &pdf::PDFPageContentScene::selectionChanged, &context, close);
        fixture.sendToScene(QEvent::MouseButtonPress, QPointF(90, 90));
    }
    else if (gesture == QStringLiteral("deselect"))
    {
        fixture.scene.setSelectedElementIds({ ids.front() });
        QObject::connect(&fixture.scene, &pdf::PDFPageContentScene::selectionChanged, &context, close);
        fixture.sendToScene(QEvent::MouseButtonPress, QPointF(350, 350));
    }
    else
    {
        fixture.sendToScene(QEvent::MouseButtonPress, QPointF(90, 90));
        fixture.sendToScene(QEvent::MouseMove, QPointF(110, 120));
        QObject::connect(&fixture.scene, &pdf::PDFPageContentScene::sceneChanged, &context, [close](bool isGraphicsOnly)
        {
            if (!isGraphicsOnly)
            {
                close();
            }
        });
        fixture.sendToScene(QEvent::MouseButtonRelease, QPointF(110, 120));
    }

    QCOMPARE(closes, 1);
    QVERIFY(!fixture.scene.isActive());
    QVERIFY(!fixture.scene.widget());
    QVERIFY(fixture.scene.getSelectedElementIds().empty());
    QCOMPARE(fixture.scene.getElementIds().size(), size_t(2));
}

void PageContentEditorToolsTest::toolRetiredBySceneChange_data()
{
    QTest::addColumn<QString>("kind");
    for (const char* kind : { "rectangle", "line", "image", "dot", "freehand", "text" })
    {
        QTest::newRow(kind) << QString::fromLatin1(kind);
    }
}

void PageContentEditorToolsTest::toolRetiredBySceneChange()
{
    // A slot of sceneChanged closes the tool (the application closes the tool when the drawing changes): the tool
    // is retired, so it finishes its call - it deactivates itself - as a whole object and is deleted from the event
    // loop. A deletion instead of the retire is a use of freed memory (ASan)
    QFETCH(QString, kind);

    EditorToolsFixture fixture(createSinglePageDocument());
    pdf::PDFDrawWidgetProxy* proxy = fixture.widget.getDrawWidgetProxy();
    pdf::PDFPageContentScene* scene = &fixture.scene;
    const QByteArray svg = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"10\" height=\"10\"><rect width=\"10\" height=\"10\"/></svg>";

    QPointer<pdf::PDFCreatePCElementTool> tool;
    if (kind == QStringLiteral("rectangle"))
    {
        tool = new pdf::PDFCreatePCElementRectangleTool(proxy, scene, false, nullptr);
    }
    else if (kind == QStringLiteral("line"))
    {
        tool = new pdf::PDFCreatePCElementLineTool(proxy, scene, false, false, nullptr);
    }
    else if (kind == QStringLiteral("image"))
    {
        tool = new pdf::PDFCreatePCElementImageTool(proxy, scene, svg, nullptr);
    }
    else if (kind == QStringLiteral("dot"))
    {
        tool = new pdf::PDFCreatePCElementDotTool(proxy, scene, nullptr);
    }
    else if (kind == QStringLiteral("freehand"))
    {
        tool = new pdf::PDFCreatePCElementFreehandCurveTool(proxy, scene, nullptr);
    }
    else
    {
        tool = new pdf::PDFCreatePCElementTextTool(proxy, scene, nullptr);
    }
    tool->setActive(true);

    QObject context;
    int changes = 0;
    QObject::connect(scene, &pdf::PDFPageContentScene::sceneChanged, &context, [&tool, &changes](bool)
    {
        ++changes;
        pdf::PDFDeferredDeletion::retire(tool.data());
    });

    auto send = [&fixture, &tool](QEvent::Type type, QPointF pagePoint, Qt::MouseButton button, Qt::MouseButtons buttons)
    {
        const QPoint position = fixture.getDevicePoint(pagePoint);
        QMouseEvent event(type, position, position, button, buttons, Qt::NoModifier);
        switch (type)
        {
            case QEvent::MouseMove:
                tool->mouseMoveEvent(&fixture.widget, &event);
                break;
            case QEvent::MouseButtonPress:
                tool->mousePressEvent(&fixture.widget, &event);
                break;
            default:
                tool->mouseReleaseEvent(&fixture.widget, &event);
                break;
        }
    };

    if (kind == QStringLiteral("freehand"))
    {
        send(QEvent::MouseButtonPress, QPointF(50, 50), Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseMove, QPointF(100, 80), Qt::NoButton, Qt::LeftButton);
        send(QEvent::MouseButtonRelease, QPointF(150, 100), Qt::LeftButton, Qt::NoButton);
    }
    else
    {
        if (kind != QStringLiteral("dot"))
        {
            fixture.click(tool, QPointF(50, 50));
        }
        send(QEvent::MouseMove, QPointF(150, 100), Qt::NoButton, Qt::NoButton);
        send(QEvent::MouseButtonPress, QPointF(150, 100), Qt::LeftButton, Qt::LeftButton);
        if (kind == QStringLiteral("text"))
        {
            // The text is typed, a press outside of its rectangle creates it
            QKeyEvent key(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, QStringLiteral("a"));
            tool->keyPressEvent(&fixture.widget, &key);
            QCOMPARE(changes, 0);
            send(QEvent::MouseButtonPress, QPointF(300, 300), Qt::LeftButton, Qt::LeftButton);
        }
    }

    QCOMPARE(changes, 1);
    QCOMPARE(fixture.scene.getElementIds().size(), size_t(1));
    QVERIFY(tool);
    QVERIFY(pdf::PDFDeferredDeletion::isRetired(tool));
    pdf::PDFDeferredDeletion::flush();
    QVERIFY(!tool);
}

void PageContentEditorToolsTest::textSelectionHasViewColors()
{
    // The text element of Sign by Hand: the selection of the edited text has the colors of the view, which the
    // application takes from its theme (PDFDrawWidgetProxy::setViewColors), never the highlight of the palette -
    // that is the leak color in the application
    const QPalette oldPalette = QGuiApplication::palette();
    const auto paletteGuard = qScopeGuard([oldPalette]() { QGuiApplication::setPalette(oldPalette); });
    const QColor leakColor(0xA0, 0x00, 0xFF);
    QPalette palette = oldPalette;
    palette.setColor(QPalette::Highlight, leakColor);
    palette.setColor(QPalette::HighlightedText, leakColor);
    QGuiApplication::setPalette(palette);

    EditorToolsFixture fixture(createSinglePageDocument());
    pdf::PDFDrawWidgetProxy* proxy = fixture.widget.getDrawWidgetProxy();
    pdf::PDFViewColors colors = pdf::PDFViewColors::getDefaultColors();
    colors.selection = QColor(0x12, 0xC8, 0x56);
    colors.selectionText = QColor(0x20, 0x30, 0x40);
    proxy->setViewColors(colors);

    pdf::PDFCreatePCElementTextTool tool(proxy, &fixture.scene, nullptr);
    tool.setActive(true);
    fixture.click(&tool, QPointF(50, 50));
    fixture.click(&tool, QPointF(350, 350));
    for (int i = 0; i < 8; ++i)
    {
        QKeyEvent key(QEvent::KeyPress, Qt::Key_M, Qt::NoModifier, QStringLiteral("m"));
        tool.keyPressEvent(&fixture.widget, &key);
    }

    auto count = [&fixture, &tool](const QColor& color)
    {
        QImage image(800, 800, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter painter(&image);
        pdf::PDFTextLayoutGetter getter(nullptr, 0);
        QList<pdf::PDFRenderError> errors;
        tool.drawPage(&painter, 0, nullptr, getter, fixture.widget.getDrawWidgetProxy()->getSnapshot().items.front().pageToDeviceMatrix, pdf::PDFColorConvertor(), errors);
        painter.end();

        int pixels = 0;
        for (int y = 0; y < image.height(); ++y)
        {
            for (int x = 0; x < image.width(); ++x)
            {
                pixels += image.pixelColor(x, y).rgb() == color.rgb() ? 1 : 0;
            }
        }
        return pixels;
    };
    QCOMPARE(count(colors.selection), 0);

    QKeyEvent selectAll(QEvent::KeyPress, Qt::Key_A, Qt::ControlModifier);
    tool.keyPressEvent(&fixture.widget, &selectAll);
    QVERIFY(count(colors.selection) > 100);
    QCOMPARE(count(leakColor), 0);
    tool.setActive(false);
}

void PageContentEditorToolsTest::toolSurvivesItsProxy()
{
    // PDFWidgetTool::setActive with its proxy gone (the view dies before the tool, the tool is
    // deactivated by its owner afterwards): no use of the dead proxy
    pdf::PDFDocument document = createSinglePageDocument();
    pdf::PDFCMSManager cms(nullptr);
    auto widget = std::make_unique<pdf::PDFWidget>(&cms, pdf::RendererEngine::QPainter, nullptr);
    pdf::PDFPageContentScene scene(nullptr);
    pdf::PDFCreatePCElementDotTool tool(widget->getDrawWidgetProxy(), &scene, nullptr);
    tool.setActive(true);
    QVERIFY(tool.isActive());
    widget.reset();

    tool.setActive(false);
    QVERIFY(!tool.isActive());
}

void PageContentEditorToolsTest::toolForgetsItsProxy()
{
    // ASan B (PDFPickTool::resetTool used the dead proxy): a tool of a view, which is gone, forgets the
    // proxy, its deactivation (with the pick tool of its stack) uses none, and it is never activated
    // again - it has no view to work on
    pdf::PDFDocument document = createSinglePageDocument();
    pdf::PDFCMSManager cms(nullptr);
    auto widget = std::make_unique<pdf::PDFWidget>(&cms, pdf::RendererEngine::QPainter, nullptr);
    pdf::PDFPageContentScene scene(nullptr);
    ProxyProbeRectangleTool tool(widget->getDrawWidgetProxy(), &scene, false, nullptr);
    QCOMPARE(tool.proxy(), widget->getDrawWidgetProxy());
    tool.setActive(true);
    QVERIFY(tool.isActive());

    widget.reset();
    QVERIFY(!tool.proxy());

    tool.setActive(false);
    QVERIFY(!tool.isActive());

    tool.setActive(true);
    QVERIFY(!tool.isActive());

    // A change of the style asks for a repaint: there is no proxy to ask
    tool.setPen(QPen(Qt::red));
    QVERIFY(!tool.isActive());
}

QTEST_MAIN(PageContentEditorToolsTest)

#include "tst_pagecontenteditortoolstest.moc"
