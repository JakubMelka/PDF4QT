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
#include "pdfdocumentbuilder.h"
#include "pdfdocumentdrawinterface.h"
#include "pdfdrawwidget.h"
#include "pdfpagecontenteditortools.h"
#include "pdfpagecontenteditorwidget.h"
#include "pdfpagecontentelements.h"
#include "pdfprogress.h"

#include <QtTest>
#include <QAction>
#include <QPainter>
#include <QToolButton>
#include <QPushButton>
#include <QSignalSpy>
#include <QScrollArea>

#include <memory>

class PageContentEditorToolsTest : public QObject
{
    Q_OBJECT

private slots:
    void toolIsDeactivatedAfterSingleElement();
    void toolStaysActiveWhenCreatingMultipleElements();
    void sizeOfLastElementIsReusedBySingleClick();
    void shiftDefinesNewSizeOfElement();
    void sizeOfLastElementIsNotReusedInNextSession();
    void dotToolStaysActiveWhenCreatingMultipleElements();
    void lineToolForgetsStartPointOfUnfinishedLine();
    void previewIsDrawnWhilePageIsNotCompiled();
    void pageContentIsDrawnWhenPageIsCompiled();
    void toolButtonHasNoShortcutOfItsAction();
    void markIsCenteredAtClickedPoint();
    void shiftClickDefinesSizeOfMark();
    void markSizeResizesSelectedMarks();
    void textIsTypedAtClickedPoint();
    void escapeCancelsTextPlacedByClick();
    void arrowKeysMoveSelectedElements();
    void quickActionButtonTriggersAction();
    void toolButtonsFitIntoNarrowToolbox();
    void clickOnPlacedMarkIsLeftToScene();
    void applyChangesButtonIsShownOnRequest();
};

/// Widget with a single page document, on which the page content editing tools
/// are tested. The page is large enough to be entirely visible in the widget.
struct EditorToolsFixture
{
    pdf::PDFDocument document;
    pdf::PDFCMSManager cms{nullptr};
    pdf::PDFProgress progress{nullptr};
    pdf::PDFWidget widget{&cms, pdf::RendererEngine::QPainter, nullptr};
    pdf::PDFPageContentScene scene{nullptr};

    explicit EditorToolsFixture(pdf::PDFDocument doc) : document(std::move(doc))
    {
        widget.resize(800, 800);
        widget.getDrawWidget()->getWidget()->resize(800, 800);
        widget.getDrawWidgetProxy()->setProgress(&progress);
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

/// Returns the single rectangle element stored in the scene.
static const pdf::PDFPageContentElementRectangle* getSingleRectangle(const pdf::PDFPageContentScene& scene)
{
    const auto elementsByPage = scene.getElementsByPage();
    if (elementsByPage.size() != 1 || elementsByPage.begin()->second.size() != 1)
    {
        return nullptr;
    }

    return elementsByPage.begin()->second.front()->asElementRectangle();
}

void PageContentEditorToolsTest::toolIsDeactivatedAfterSingleElement()
{
    EditorToolsFixture fixture(createSinglePageDocument());
    QAction action;
    pdf::PDFCreatePCElementRectangleTool tool(fixture.widget.getDrawWidgetProxy(), &fixture.scene, &action, false, nullptr);
    tool.setActive(true);

    fixture.click(&tool, QPointF(50, 50));
    fixture.click(&tool, QPointF(150, 100));

    QCOMPARE(fixture.scene.getElementIds().size(), size_t(1));
    QVERIFY(!tool.isActive());
}

void PageContentEditorToolsTest::toolStaysActiveWhenCreatingMultipleElements()
{
    EditorToolsFixture fixture(createSinglePageDocument());
    QAction action;
    pdf::PDFCreatePCElementRectangleTool tool(fixture.widget.getDrawWidgetProxy(), &fixture.scene, &action, false, nullptr);
    tool.setMultipleElementCreationEnabled(true);
    tool.setActive(true);

    fixture.click(&tool, QPointF(50, 50));
    fixture.click(&tool, QPointF(150, 100));

    QCOMPARE(fixture.scene.getElementIds().size(), size_t(1));
    QVERIFY(tool.isActive());
}

void PageContentEditorToolsTest::sizeOfLastElementIsReusedBySingleClick()
{
    EditorToolsFixture fixture(createSinglePageDocument());
    QAction action;
    pdf::PDFCreatePCElementRectangleTool tool(fixture.widget.getDrawWidgetProxy(), &fixture.scene, &action, false, nullptr);
    tool.setMultipleElementCreationEnabled(true);
    tool.setActive(true);

    // The first element defines the size, which is reused by the next elements
    fixture.click(&tool, QPointF(50, 50));
    fixture.click(&tool, QPointF(150, 100));
    const pdf::PDFPageContentElementRectangle* firstElement = getSingleRectangle(fixture.scene);
    QVERIFY(firstElement);
    const QSizeF size = firstElement->getRectangle().size();

    fixture.scene.clear();

    // A single click creates the next element of the same size, centered at the point
    fixture.click(&tool, QPointF(250, 250));

    const pdf::PDFPageContentElementRectangle* secondElement = getSingleRectangle(fixture.scene);
    QVERIFY(secondElement);
    const QRectF rectangle = secondElement->getRectangle();
    QVERIFY(qFuzzyCompare(rectangle.width(), size.width()));
    QVERIFY(qFuzzyCompare(rectangle.height(), size.height()));

    // The element lies in the bottom right quadrant of the cross, which marks the
    // picked point, so the picked point is its top left corner in the widget.
    const QPoint pickedPoint = fixture.getDevicePoint(QPointF(250, 250));
    const QRectF deviceRectangle = fixture.getDeviceRect(rectangle);
    QVERIFY(qAbs(deviceRectangle.left() - pickedPoint.x()) < 2.0);
    QVERIFY(qAbs(deviceRectangle.top() - pickedPoint.y()) < 2.0);
    QVERIFY(tool.isActive());
}

void PageContentEditorToolsTest::shiftDefinesNewSizeOfElement()
{
    EditorToolsFixture fixture(createSinglePageDocument());
    QAction action;
    pdf::PDFCreatePCElementRectangleTool tool(fixture.widget.getDrawWidgetProxy(), &fixture.scene, &action, false, nullptr);
    tool.setMultipleElementCreationEnabled(true);
    tool.setActive(true);

    fixture.click(&tool, QPointF(50, 50));
    fixture.click(&tool, QPointF(150, 100));
    fixture.scene.clear();

    // The size of the last element is not reused, the user defines a new one
    fixture.click(&tool, QPointF(200, 200), Qt::ShiftModifier);
    QVERIFY(fixture.scene.isEmpty());

    fixture.click(&tool, QPointF(380, 300));

    const pdf::PDFPageContentElementRectangle* element = getSingleRectangle(fixture.scene);
    QVERIFY(element);
    // The picked points are rounded to the pixels of the widget, so the size of
    // the rectangle is not exact.
    const QRectF rectangle = element->getRectangle();
    QVERIFY(qAbs(rectangle.width() - 180.0) < 2.0);
    QVERIFY(qAbs(rectangle.height() - 100.0) < 2.0);
}

void PageContentEditorToolsTest::sizeOfLastElementIsNotReusedInNextSession()
{
    EditorToolsFixture fixture(createSinglePageDocument());
    QAction action;
    pdf::PDFCreatePCElementRectangleTool tool(fixture.widget.getDrawWidgetProxy(), &fixture.scene, &action, false, nullptr);
    tool.setMultipleElementCreationEnabled(true);
    tool.setActive(true);

    fixture.click(&tool, QPointF(50, 50));
    fixture.click(&tool, QPointF(150, 100));
    fixture.scene.clear();

    tool.setActive(false);
    tool.setActive(true);

    // An accidental single click must not create an element of the size used
    // in the previous session of the tool
    fixture.click(&tool, QPointF(250, 250));
    QVERIFY(fixture.scene.isEmpty());
}

void PageContentEditorToolsTest::dotToolStaysActiveWhenCreatingMultipleElements()
{
    EditorToolsFixture fixture(createSinglePageDocument());
    QAction action;
    pdf::PDFCreatePCElementDotTool tool(fixture.widget.getDrawWidgetProxy(), &fixture.scene, &action, nullptr);
    tool.setMultipleElementCreationEnabled(true);
    tool.setActive(true);

    fixture.click(&tool, QPointF(50, 50));
    QVERIFY(tool.isActive());
    fixture.click(&tool, QPointF(100, 100));
    QVERIFY(tool.isActive());

    QCOMPARE(fixture.scene.getElementIds().size(), size_t(2));
}

void PageContentEditorToolsTest::lineToolForgetsStartPointOfUnfinishedLine()
{
    EditorToolsFixture fixture(createSinglePageDocument());
    QAction action;
    pdf::PDFCreatePCElementLineTool tool(fixture.widget.getDrawWidgetProxy(), &fixture.scene, &action,
                                         true, false, nullptr);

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

    const auto elementsByPage = fixture.scene.getElementsByPage();
    QCOMPARE(elementsByPage.size(), size_t(1));
    QCOMPARE(elementsByPage.begin()->second.size(), size_t(1));
    const pdf::PDFPageContentElementLine* element = elementsByPage.begin()->second.front()->asElementLine();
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

void PageContentEditorToolsTest::toolButtonHasNoShortcutOfItsAction()
{
    // Two shortcuts of the same key sequence in a single window are ambiguous
    // and neither of them works, so the button of the action must not have one.
    pdf::PDFPageContentEditorWidget editorWidget(nullptr);
    QAction action(QString("Create Rectangle"));
    action.setShortcut(QKeySequence("R"));
    editorWidget.addAction(&action);

    const QList<QToolButton*> buttons = editorWidget.findChildren<QToolButton*>();
    const auto it = std::find_if(buttons.cbegin(), buttons.cend(), [](const QToolButton* button) { return button->text() == QString("Create Rectangle"); });
    QVERIFY(it != buttons.cend());
    QVERIFY((*it)->shortcut().isEmpty());
    QVERIFY((*it)->toolTip().contains(QString("R")));
}

/// Returns the elements of the scene in the order of their identifiers
static std::vector<const pdf::PDFPageContentElement*> getElements(const pdf::PDFPageContentScene& scene)
{
    std::vector<const pdf::PDFPageContentElement*> elements;
    for (pdf::PDFInteger id : scene.getElementIds())
    {
        elements.push_back(scene.getElementById(id));
    }
    return elements;
}

static bool isNear(QPointF a, QPointF b)
{
    // Picked points are rounded to the pixels of the widget
    return qAbs(a.x() - b.x()) < 2.0 && qAbs(a.y() - b.y()) < 2.0;
}

void PageContentEditorToolsTest::markIsCenteredAtClickedPoint()
{
    EditorToolsFixture fixture(createSinglePageDocument());
    QAction action;
    pdf::PDFCreatePCElementImageTool tool(fixture.widget.getDrawWidgetProxy(), &fixture.scene, &action, QByteArray("<svg/>"), false, nullptr);
    pdf::PDFCreatePCElementTool::setupQuickFillTools(nullptr, { &tool }, 12.0);
    tool.setActive(true);

    // Each click places a mark, the tool stays active for the next mark
    fixture.click(&tool, QPointF(100, 100));
    fixture.click(&tool, QPointF(250, 300));

    const std::vector<const pdf::PDFPageContentElement*> elements = getElements(fixture.scene);
    QCOMPARE(elements.size(), size_t(2));
    const QRectF first = elements[0]->getBoundingBox();
    const QRectF second = elements[1]->getBoundingBox();
    QVERIFY(qFuzzyCompare(first.width(), 12.0));
    QVERIFY(qFuzzyCompare(first.height(), 12.0));
    QVERIFY(isNear(first.center(), QPointF(100, 100)));
    QVERIFY(isNear(second.center(), QPointF(250, 300)));
    QVERIFY(tool.isActive());
}

void PageContentEditorToolsTest::shiftClickDefinesSizeOfMark()
{
    EditorToolsFixture fixture(createSinglePageDocument());
    QAction action;
    pdf::PDFCreatePCElementImageTool tool(fixture.widget.getDrawWidgetProxy(), &fixture.scene, &action, QByteArray("<svg/>"), false, nullptr);
    pdf::PDFCreatePCElementTool::setupQuickFillTools(nullptr, { &tool }, 12.0);
    tool.setActive(true);

    fixture.click(&tool, QPointF(100, 100), Qt::ShiftModifier);
    QVERIFY(fixture.scene.isEmpty());
    fixture.click(&tool, QPointF(150, 130));

    const std::vector<const pdf::PDFPageContentElement*> elements = getElements(fixture.scene);
    QCOMPARE(elements.size(), size_t(1));
    const QRectF rectangle = elements[0]->getBoundingBox();
    QVERIFY(qAbs(rectangle.width() - 50.0) < 2.0);
    QVERIFY(qAbs(rectangle.height() - 30.0) < 2.0);
}

void PageContentEditorToolsTest::markSizeResizesSelectedMarks()
{
    EditorToolsFixture fixture(createSinglePageDocument());
    QAction acceptAction;
    QAction otherAction;
    pdf::PDFCreatePCElementImageTool acceptTool(fixture.widget.getDrawWidgetProxy(), &fixture.scene, &acceptAction, QByteArray("<svg id='yes'/>"), false, nullptr);
    pdf::PDFCreatePCElementImageTool otherTool(fixture.widget.getDrawWidgetProxy(), &fixture.scene, &otherAction, QByteArray("<svg id='other'/>"), false, nullptr);
    pdf::PDFCreatePCElementTool::setupQuickFillTools(nullptr, { &acceptTool, &otherTool }, 12.0);

    acceptTool.setActive(true);
    fixture.click(&acceptTool, QPointF(100, 100));
    acceptTool.setActive(false);

    // An image, which is not a mark, is not resized
    otherTool.setActive(true);
    fixture.click(&otherTool, QPointF(200, 200));
    otherTool.setActive(false);

    const std::set<pdf::PDFInteger> ids = fixture.scene.getElementIds();
    QCOMPARE(ids.size(), size_t(2));
    fixture.scene.setSelectedElementIds(ids);

    const QPointF markCenter = fixture.scene.getElementById(*ids.begin())->getBoundingBox().center();
    pdf::PDFCreatePCElementTool::setMarkSize(&fixture.scene, { &acceptTool }, 30.0);

    const QRectF resizedMark = fixture.scene.getElementById(*ids.begin())->getBoundingBox();
    const QRectF otherImage = fixture.scene.getElementById(*ids.rbegin())->getBoundingBox();
    QVERIFY(qFuzzyCompare(resizedMark.width(), 30.0));
    QVERIFY(qFuzzyCompare(resizedMark.height(), 30.0));
    QVERIFY(isNear(resizedMark.center(), markCenter));
    QVERIFY(qFuzzyCompare(otherImage.width(), 12.0));

    // New marks have the new size
    QCOMPARE(acceptTool.getClickPlacementSize(), QSizeF(30.0, 30.0));
}

void PageContentEditorToolsTest::textIsTypedAtClickedPoint()
{
    EditorToolsFixture fixture(createSinglePageDocument());
    QAction action;
    pdf::PDFCreatePCElementTextTool tool(fixture.widget.getDrawWidgetProxy(), &fixture.scene, &action, nullptr);
    pdf::PDFCreatePCElementTool::setupQuickFillTools(&tool, { }, 12.0);
    tool.setActive(true);

    fixture.click(&tool, QPointF(100, 200));

    QKeyEvent keyX(QEvent::KeyPress, Qt::Key_X, Qt::NoModifier, QString("X"));
    tool.keyPressEvent(&fixture.widget, &keyX);
    QVERIFY(fixture.scene.isEmpty());

    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    tool.keyPressEvent(&fixture.widget, &enter);

    const std::vector<const pdf::PDFPageContentElement*> elements = getElements(fixture.scene);
    QCOMPARE(elements.size(), size_t(1));
    const pdf::PDFPageContentElementTextBox* textBox = elements[0]->asElementTextBox();
    QVERIFY(textBox);
    QCOMPARE(textBox->getText(), QString("X"));

    // The box starts at the clicked point, is shrunk to the text and the clicked
    // point lies in its middle line
    const QRectF rectangle = textBox->getRectangle();
    QVERIFY(qAbs(rectangle.left() - 100.0) < 2.0);
    QVERIFY(rectangle.top() < 200.0 && rectangle.bottom() > 200.0);
    QVERIFY(rectangle.width() < 30.0);
}

void PageContentEditorToolsTest::escapeCancelsTextPlacedByClick()
{
    EditorToolsFixture fixture(createSinglePageDocument());
    QAction action;
    pdf::PDFCreatePCElementTextTool tool(fixture.widget.getDrawWidgetProxy(), &fixture.scene, &action, nullptr);
    pdf::PDFCreatePCElementTool::setupQuickFillTools(&tool, { }, 12.0);
    tool.setMultipleElementCreationEnabled(true);
    tool.setActive(true);

    fixture.click(&tool, QPointF(100, 200));
    QKeyEvent keyX(QEvent::KeyPress, Qt::Key_X, Qt::NoModifier, QString("X"));
    tool.keyPressEvent(&fixture.widget, &keyX);
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    tool.keyPressEvent(&fixture.widget, &escape);

    QVERIFY(fixture.scene.isEmpty());
    QVERIFY(tool.isActive());
}

void PageContentEditorToolsTest::arrowKeysMoveSelectedElements()
{
    EditorToolsFixture fixture(createSinglePageDocument());
    QAction action;
    pdf::PDFCreatePCElementImageTool tool(fixture.widget.getDrawWidgetProxy(), &fixture.scene, &action, QByteArray("<svg/>"), false, nullptr);
    pdf::PDFCreatePCElementTool::setupQuickFillTools(nullptr, { &tool }, 12.0);
    tool.setActive(true);
    fixture.click(&tool, QPointF(100, 100));
    tool.setActive(false);

    const pdf::PDFInteger id = *fixture.scene.getElementIds().begin();
    fixture.scene.setSelectedElementIds({ id });
    const QPointF center = fixture.scene.getElementById(id)->getBoundingBox().center();

    QKeyEvent right(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
    fixture.scene.keyPressEvent(&fixture.widget, &right);
    QVERIFY(right.isAccepted());
    QKeyEvent up(QEvent::KeyPress, Qt::Key_Up, Qt::ShiftModifier);
    fixture.scene.keyPressEvent(&fixture.widget, &up);

    const QPointF movedCenter = fixture.scene.getElementById(id)->getBoundingBox().center();
    QVERIFY(qFuzzyCompare(movedCenter.x(), center.x() + 1.0));
    QVERIFY(qFuzzyCompare(movedCenter.y(), center.y() + 10.0));
    QCOMPARE(fixture.scene.getSelectedElementIds(), std::set<pdf::PDFInteger>({ id }));
}

void PageContentEditorToolsTest::quickActionButtonTriggersAction()
{
    pdf::PDFPageContentEditorWidget editorWidget(nullptr);
    QAction action(QString("Create Accept Mark"));
    action.setCheckable(true);
    editorWidget.addAction(&action);
    editorWidget.addQuickAction(&action, QString("Check"));

    const QList<QToolButton*> buttons = editorWidget.findChildren<QToolButton*>();
    const auto it = std::find_if(buttons.cbegin(), buttons.cend(), [](const QToolButton* button) { return button->text() == QString("Check"); });
    QVERIFY(it != buttons.cend());

    (*it)->click();
    QVERIFY(action.isChecked());
    QVERIFY((*it)->isChecked());

    // Change of the action (deactivation of the tool) is shown by the button
    action.setChecked(false);
    QVERIFY(!(*it)->isChecked());
}

void PageContentEditorToolsTest::applyChangesButtonIsShownOnRequest()
{
    // The toolbox is shared by more plugins, the button must not be displayed
    // in a plugin, which does not handle it
    pdf::PDFPageContentEditorWidget editorWidget(nullptr);
    QPushButton* button = editorWidget.findChild<QPushButton*>("applyChangesButton");
    QVERIFY(button);
    QVERIFY(button->isHidden());

    editorWidget.setApplyChangesButtonVisible(true);
    QVERIFY(!button->isHidden());

    QSignalSpy spy(&editorWidget, &pdf::PDFPageContentEditorWidget::applyChangesRequested);
    button->click();
    QCOMPARE(spy.count(), 1);
}

void PageContentEditorToolsTest::clickOnPlacedMarkIsLeftToScene()
{
    EditorToolsFixture fixture(createSinglePageDocument());
    QAction action;
    pdf::PDFCreatePCElementImageTool tool(fixture.widget.getDrawWidgetProxy(), &fixture.scene, &action, QByteArray("<svg/>"), false, nullptr);
    pdf::PDFCreatePCElementTool::setupQuickFillTools(nullptr, { &tool }, 12.0);
    tool.setActive(true);

    fixture.click(&tool, QPointF(100, 100));
    QCOMPARE(fixture.scene.getElementIds().size(), size_t(1));

    // A press on the placed mark is not taken by the tool - the scene moves the mark
    const QPoint position = fixture.getDevicePoint(QPointF(101, 101));
    QMouseEvent press(QEvent::MouseButtonPress, position, position, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    press.accept();
    tool.mousePressEvent(&fixture.widget, &press);
    QVERIFY(!press.isAccepted());

    fixture.click(&tool, QPointF(101, 101));
    QCOMPARE(fixture.scene.getElementIds().size(), size_t(1));

    // A click elsewhere places the next mark
    fixture.click(&tool, QPointF(200, 200));
    QCOMPARE(fixture.scene.getElementIds().size(), size_t(2));
    QVERIFY(tool.isActive());
}

void PageContentEditorToolsTest::toolButtonsFitIntoNarrowToolbox()
{
    pdf::PDFPageContentEditorWidget editorWidget(nullptr);
    std::vector<std::unique_ptr<QAction>> actions;
    for (int i = 0; i < 12; ++i)
    {
        actions.push_back(std::make_unique<QAction>(QString("Tool %1").arg(i)));
        editorWidget.addAction(actions.back().get());
    }

    // Toolbox narrower than six tool buttons - the buttons wrap to more rows
    QScrollArea* scrollArea = editorWidget.findChild<QScrollArea*>("editorScrollArea");
    QVERIFY(scrollArea);
    const QList<QToolButton*> allButtons = editorWidget.findChildren<QToolButton*>();
    const auto it = std::find_if(allButtons.cbegin(), allButtons.cend(), [](const QToolButton* button) { return button->text() == QString("Tool 0"); });
    QVERIFY(it != allButtons.cend());
    const int buttonWidth = (*it)->sizeHint().width();
    QWidget* appearanceGroupBox = editorWidget.findChild<QWidget*>("appearanceGroupBox");
    QVERIFY(appearanceGroupBox);
    const int width = qMax(buttonWidth * 4, appearanceGroupBox->minimumSizeHint().width() + 60);
    QVERIFY(width < buttonWidth * 6);

    editorWidget.resize(width, 900);
    editorWidget.show();
    QCoreApplication::processEvents();

    QVERIFY(scrollArea->widget()->minimumSizeHint().width() <= scrollArea->viewport()->width());
    for (const QToolButton* button : allButtons)
    {
        if (!button->text().startsWith(QString("Tool ")))
        {
            continue;
        }

        const QRect buttonRect(button->mapTo(scrollArea->viewport(), QPoint(0, 0)), button->size());
        QVERIFY2(buttonRect.left() >= 0 && buttonRect.right() <= scrollArea->viewport()->width(), qPrintable(button->text()));
    }
}

QTEST_MAIN(PageContentEditorToolsTest)

#include "tst_pagecontenteditortoolstest.moc"
