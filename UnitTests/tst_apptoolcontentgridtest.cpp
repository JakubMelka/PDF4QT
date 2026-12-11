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

// Edit Content, stage E3, package P32, the GUI (zadani_gui.md 4.15, 4.16, 4.26): the grid, the guides, the snapping
// service and the snap lines (pdfappeditcontentgrid.*), the rulers (pdfappeditcontentrulers.*), the card Grid and
// units (pdfappeditcontentcards_grid.*), the snapping of the Select tool. A canvas and a stack of the cards over a
// context of a test registry (P11, the card stack of P13 and the parts of P32), the zoom of one pixel per point, so the
// tolerance of snapping is 6 points. The page [0 0 200 200] holds A = "20 20 40 30 re f" and B = "100 100 30 30 re f".
// Expected values from the content and the frames (-snapping, -grid-rulers, -menus-view), never from a run.

#include "appdocumentfixture.h"
#include "contenttestdocuments.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcards_grid.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentgrid.h"
#include "pdfappeditcontentitems.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentrulers.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontentview.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentundostack.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumentbuilder.h"
#include "pdffluentwidgets.h"
#include "pdfthemecolors.h"
#include "pdfthememanager.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QImage>
#include <QMouseEvent>
#include <QSignalSpy>
#include <QtMath>
#include <QtTest>

#include <cmath>
#include <memory>

using Context = pdf::PDFAppEditContentContext;
using Registry = pdf::PDFAppEditContentRegistry;
using SelectTool = pdf::PDFAppEditContentSelectTool;
using Handle = pdf::PDFAppEditContentSelectionItem::Handle;
using NodeReference = pdf::PDFContentNodeReference;
using Options = pdf::PDFAppEditContentOptions;
using Snapping = pdf::PDFAppEditContentSnapping;
using Rulers = pdf::PDFAppEditContentRulers;
using Kind = pdf::PDFContentSnapTargetKind;

/// A tool of the test (another tool than Select; key Q)
class GridTestProbeToolEntry : public pdf::PDFAppEditContentToolEntry
{
public:
    virtual QString getId() const override { return QStringLiteral("probe"); }
    virtual Place getPlace() const override { return Place::Toolbar; }
    virtual int getOrder() const override { return 900; }
    virtual QString getTitle() const override { return QStringLiteral("Probe"); }
    virtual QKeySequence getKey() const override { return QKeySequence(Qt::Key_Q); }
    virtual std::unique_ptr<pdf::PDFAppEditContentTool> createTool(Context* context) const override { return std::make_unique<pdf::PDFAppEditContentTool>(context); }
};

/// Helpers of the test
class GridTestHelper
{
public:
    GridTestHelper() = delete;

    using D = pdftest::ContentTestDocuments;

    /// A = the path 20 20 40 30, B = the path 100 100 30 30
    static QByteArray content() { return QByteArrayLiteral("0 0 1 rg 20 20 40 30 re f\n1 0 0 rg 100 100 30 30 re f\n"); }

    /// One page [0 0 200 200] with the content (rotated by 90 degrees on request), or two such pages
    static pdf::PDFDocumentPointer createDocument(bool isRotated = false, int pageCount = 1)
    {
        pdf::PDFDocumentBuilder builder;
        for (int i = 0; i < pageCount; ++i)
        {
            const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
            const pdf::PDFObject contents = D::addStreamObject(&builder, D::DictionaryEntries(), content());
            builder.mergeTo(page, D::createDictionaryObject({ { "Resources", D::createDictionaryObject({ }) }, { "Contents", contents } }));
            if (isRotated)
            {
                builder.mergeTo(page, D::createDictionaryObject({ { "Rotate", pdf::PDFObject::createInteger(90) } }));
            }
        }
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
    }

    static int timeout(int milliseconds) { return milliseconds * pdftest::AppDocumentFixture::getTimeoutFactor(); }

    static bool isSame(qreal actual, qreal expected, qreal epsilon = 1e-6)
    {
        const bool isSame = std::abs(actual - expected) < epsilon;
        if (!isSame)
        {
            qWarning() << "value" << actual << "expected" << expected;
        }
        return isSame;
    }

    static bool isSame(const QPointF& actual, const QPointF& expected, qreal epsilon = 1e-6)
    {
        return isSame(actual.x(), expected.x(), epsilon) && isSame(actual.y(), expected.y(), epsilon);
    }

    static bool isSame(const QRectF& actual, const QRectF& expected, qreal epsilon = 1e-6)
    {
        const bool isSame = std::abs(actual.left() - expected.left()) < epsilon && std::abs(actual.top() - expected.top()) < epsilon &&
                            std::abs(actual.width() - expected.width()) < epsilon && std::abs(actual.height() - expected.height()) < epsilon;
        if (!isSame)
        {
            qWarning() << "rectangle" << actual << "expected" << expected;
        }
        return isSame;
    }

    /// Two colors differ by at most \p tolerance in every channel
    static bool isNearColor(const QColor& actual, const QColor& expected, int tolerance)
    {
        return std::abs(actual.red() - expected.red()) <= tolerance && std::abs(actual.green() - expected.green()) <= tolerance &&
               std::abs(actual.blue() - expected.blue()) <= tolerance;
    }

    /// A pixel of the image in the column x - 1 .. x + 1 of the row has the color
    static bool hasColorNear(const QImage& image, int x, int y, const QColor& color, int tolerance)
    {
        for (int dx = -1; dx <= 1; ++dx)
        {
            if (x + dx >= 0 && x + dx < image.width() && y >= 0 && y < image.height() && isNearColor(image.pixelColor(x + dx, y), color, tolerance))
            {
                return true;
            }
        }
        return false;
    }

    /// The same in the row y - 1 .. y + 1 of the column
    static bool hasColorNearRow(const QImage& image, int x, int y, const QColor& color, int tolerance)
    {
        for (int dy = -1; dy <= 1; ++dy)
        {
            if (x >= 0 && x < image.width() && y + dy >= 0 && y + dy < image.height() && isNearColor(image.pixelColor(x, y + dy), color, tolerance))
            {
                return true;
            }
        }
        return false;
    }
};

/// A canvas and the stack of the cards over a context of the test registry
class GridTestFixture
{
public:
    explicit GridTestFixture(pdf::PDFDocumentPointer document)
    {
        pdf::PDFAppEditContentTools::registerParts(&registry);
        pdf::PDFAppEditContentItems::registerParts(&registry);
        pdf::PDFAppEditContentCardStack::registerParts(&registry);
        pdf::PDFAppEditContentGrid::registerParts(&registry);
        pdf::PDFAppEditContentRulers::registerParts(&registry);
        pdf::PDFAppEditContentGridCards::registerParts(&registry);
        registry.addTool(std::make_unique<GridTestProbeToolEntry>());
        context = new Context(std::move(document), pdf::PDFCMSPointer(), &registry, nullptr);

        window = new QWidget();
        QHBoxLayout* layout = new QHBoxLayout(window);
        canvas = new pdf::PDFAppEditContentCanvas(context, window);
        layout->addWidget(canvas, 1);
        stack = new pdf::PDFAppEditContentCardStack(context, window);
        stack->setFixedWidth(320);
        layout->addWidget(stack);
        window->resize(1100, 800);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
    }

    ~GridTestFixture()
    {
        if (window)
        {
            pdf::PDFDeferredDeletion::retire(window.data());
        }
        if (context)
        {
            pdf::PDFDeferredDeletion::retire(context.data());
        }
        pdf::PDFDeferredDeletion::flush();
    }

    /// Shows the page with one pixel per point, its center in the middle of the view
    bool showPage(pdf::PDFInteger pageIndex)
    {
        QSignalSpy loaded(context.data(), &Context::containerChanged);
        context->setPage(pageIndex);
        if (!context->getContainer() && !loaded.wait(GridTestHelper::timeout(15000)))
        {
            return false;
        }
        QCoreApplication::processEvents();
        pdf::PDFAppEditContentView* view = canvas->getView();
        view->setZoom(72.0 / view->logicalDpiX());
        view->centerOn(QPointF(100.0, 100.0));
        view->setFocus();
        settle();
        return context->getContainer() && context->isEditingAllowed();
    }

    void settle()
    {
        for (int i = 0; i < 5; ++i)
        {
            QCoreApplication::processEvents();
        }
    }

    pdf::PDFAppEditContentView* view() const { return canvas->getView(); }
    pdf::PDFAppEditContentScene* scene() const { return canvas->getScene(); }
    Snapping* snapping() const { return Snapping::getInstance(context); }
    Options* options() const { return context->getOptions(); }
    SelectTool* select() const { return static_cast<SelectTool*>(context->getToolController()->getTool(QStringLiteral("select"))); }

    void setOption(const char* name, const QVariant& value) { options()->setValue(QLatin1String(name), value); }

    /// The objects A and B of the page (the paths in the order of the content)
    NodeReference object(int index) const
    {
        const std::vector<NodeReference> paths = GridTestHelper::D::findNodeReferences(context->getContainer(), pdf::PDFContentNodeKind::Path);
        return paths.at(size_t(index));
    }

    QRectF box(const NodeReference& node) const { return pdf::PDFAppEditContentGeometryHelper::getPageBoundingBox(context, node); }

    QPoint pixel(const QPointF& scenePoint) const { return view()->mapFromScene(scenePoint); }
    QPointF point(const QPoint& pixel) const { return view()->mapToScene(pixel); }

    void sendMouse(QEvent::Type type, const QPoint& position, Qt::MouseButton mouseButton, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QWidget* viewport = view()->viewport();
        QMouseEvent event(type, QPointF(position), viewport->mapToGlobal(QPointF(position)), mouseButton, buttons, modifiers);
        QApplication::sendEvent(viewport, &event);
    }

    void click(const QPoint& position)
    {
        sendMouse(QEvent::MouseButtonPress, position, Qt::LeftButton, Qt::LeftButton);
        sendMouse(QEvent::MouseButtonRelease, position, Qt::LeftButton, Qt::NoButton);
        QCoreApplication::processEvents();
    }

    /// A drag by the left button in steps; the modifiers of the moves and of the release are \p modifiers
    void drag(const QPoint& from, const QPoint& to, Qt::KeyboardModifiers modifiers = Qt::NoModifier, bool isReleased = true)
    {
        sendMouse(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        constexpr int steps = 5;
        for (int i = 1; i <= steps; ++i)
        {
            sendMouse(QEvent::MouseMove, from + (to - from) * i / steps, Qt::NoButton, Qt::LeftButton, modifiers);
        }
        if (isReleased)
        {
            sendMouse(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton, modifiers);
        }
        QCoreApplication::processEvents();
    }

    /// A mouse event of a ruler at the point of the viewport of the view (the drag out of a ruler)
    void sendRulerMouse(QWidget* ruler, QEvent::Type type, const QPoint& viewportPoint, Qt::MouseButton mouseButton, Qt::MouseButtons buttons)
    {
        const QPointF position = ruler->mapFrom(window.data(), view()->viewport()->mapTo(window.data(), QPointF(viewportPoint)));
        QMouseEvent event(type, position, ruler->mapToGlobal(position), mouseButton, buttons, Qt::NoModifier);
        QApplication::sendEvent(ruler, &event);
    }

    /// A drag out of a ruler (pressed in the middle of the ruler) to the point of the viewport
    void dragFromRuler(QWidget* ruler, const QPoint& viewportPoint, bool isReleased = true)
    {
        const QPointF center = QRectF(ruler->rect()).center();
        QMouseEvent press(QEvent::MouseButtonPress, center, ruler->mapToGlobal(center), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(ruler, &press);
        sendRulerMouse(ruler, QEvent::MouseMove, viewportPoint, Qt::NoButton, Qt::LeftButton);
        if (isReleased)
        {
            sendRulerMouse(ruler, QEvent::MouseButtonRelease, viewportPoint, Qt::LeftButton, Qt::NoButton);
        }
        QCoreApplication::processEvents();
    }

    /// The picture of the viewport as it is painted now
    QImage grabViewport()
    {
        settle();
        return view()->viewport()->grab().toImage();
    }

    Registry registry;
    QPointer<Context> context;
    QPointer<QWidget> window;
    pdf::PDFAppEditContentCanvas* canvas = nullptr;
    pdf::PDFAppEditContentCardStack* stack = nullptr;
};

class AppToolContentGridTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void serviceAndParts();
    void moveSnapsToObject();
    void altSwitchesSnappingOff();
    void shiftKeepsAxisOfSnap();
    void resizeSnapsMovingEdge();
    void gridSnapsWhileShown();
    void snapTexts();
    void excludedAndHiddenObjects();
    void indexOncePerVersion();
    void noSnapWhileEditingStopped();
    void snapEndsWithToolAndPage();
    void rulersFollowOption();
    void rulerScale();
    void rulerScaleRotatedAndUnits();
    void guidesFromRulers();
    void guideMovedAndRemoved();
    void guideClickKeepsItsPlace();
    void guideDragAcrossPageChange();
    void menuRows();
    void gridAndUnitsCard();
    void gridStatusText();
    void overlaysPaintTokens();
    void contextGoesFirst();
};

void AppToolContentGridTest::serviceAndParts()
{
    // The parts of P32: the service SNAPPING, the three overlays of the layers, the three rulers, the card, the six rows
    GridTestFixture fixture(GridTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.snapping());
    QCOMPARE(fixture.context->getService(QLatin1String(pdf::PDFAppEditContentServiceIds::SNAPPING)), static_cast<QObject*>(fixture.snapping()));
    std::map<QString, pdf::PDFAppEditContentSceneLayer> overlays;
    for (const pdf::PDFAppEditContentOverlayEntry* entry : fixture.registry.getOverlays())
    {
        overlays[entry->getId()] = entry->getLayer();
    }
    QCOMPARE(overlays.at(QStringLiteral("edit-content.grid")), pdf::PDFAppEditContentSceneLayer::Grid);
    QCOMPARE(overlays.at(QStringLiteral("edit-content.guides")), pdf::PDFAppEditContentSceneLayer::Guides);
    QCOMPARE(overlays.at(QStringLiteral("edit-content.snap-lines")), pdf::PDFAppEditContentSceneLayer::SnapLines);
    QVERIFY(fixture.canvas->getTopRuler());
    QVERIFY(fixture.canvas->getLeftRuler());
    QVERIFY(fixture.canvas->getRulerCorner());
    QCOMPARE(fixture.canvas->getTopRuler()->sizeHint(), QSize(18, 18));
    QVERIFY(fixture.registry.findCard(QLatin1String(pdf::PDFAppEditContentCardIds::GRID_AND_UNITS)));
    for (const char* id : { pdf::PDFAppEditContentActionIds::VIEW_RULERS, pdf::PDFAppEditContentActionIds::VIEW_GRID, pdf::PDFAppEditContentActionIds::VIEW_GUIDES,
                            pdf::PDFAppEditContentActionIds::VIEW_SNAP_OBJECTS, pdf::PDFAppEditContentActionIds::VIEW_SNAP_GRID, pdf::PDFAppEditContentActionIds::VIEW_GRID_AND_UNITS })
    {
        QVERIFY2(fixture.registry.findAction(QLatin1String(id)), id);
    }
}

void AppToolContentGridTest::moveSnapsToObject()
{
    // B (100 100 30 30) dragged by 37 px to the left: its left edge 63 is 3 from the right edge 60 of A (its right edge 93
    // is 7 from the center line 100 of the page - out of the tolerance 6): it snaps to 60. Its bottom edge 100 lies on the
    // center line y = 100 of the page (distance 0).
    GridTestFixture fixture(GridTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    const NodeReference b = fixture.object(1);
    fixture.click(fixture.pixel(QPointF(115, 115)));
    QCOMPARE(fixture.context->getSelection()->getNodes(), std::vector<NodeReference>{ b });

    const QPoint from = fixture.pixel(QPointF(115, 115));
    const QPoint to = from + QPoint(-37, 0);
    QVERIFY(GridTestHelper::isSame(fixture.point(to).x() - fixture.point(from).x(), -37.0));
    fixture.drag(from, to, Qt::NoModifier, false);

    // During the drag: the gesture moves by -40, the line of the snap is x = 60 from the bottom of A (20) to the top of the
    // moved B (130), the status says the snap (the frame -snapping)
    QCOMPARE(fixture.select()->getGesture(), SelectTool::Gesture::Move);
    QVERIFY(GridTestHelper::isSame(fixture.select()->getGestureTransform().dx(), -40.0));
    QVERIFY(fixture.snapping()->isSnapShown());
    const pdf::PDFContentSnapResult& result = fixture.snapping()->getLastResult();
    QCOMPARE(result.horizontal.kind, Kind::Edge);
    QCOMPARE(result.horizontal.node, fixture.object(0).node);
    QVERIFY(GridTestHelper::isSame(result.horizontal.line.p1(), QPointF(60, 20)));
    QVERIFY(GridTestHelper::isSame(result.horizontal.line.p2(), QPointF(60, 130)));
    QCOMPARE(fixture.context->getToolController()->getStatusText(),
             QStringLiteral("Snapped to the right edge of the path and the center of the page · hold Alt to move without snapping"));

    // The release: one command, B at 60; the lines go
    fixture.sendMouse(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
    QCoreApplication::processEvents();
    QCOMPARE(fixture.context->getSession()->getUndoStack()->getCount(), size_t(1));
    QVERIFY(GridTestHelper::isSame(fixture.box(b), QRectF(60, 100, 30, 30)));
    QVERIFY(!fixture.snapping()->isSnapShown());
    QVERIFY(fixture.snapping()->getSnapText().isEmpty());
}

void AppToolContentGridTest::altSwitchesSnappingOff()
{
    // The same drag with Alt: B moves by the pointer only (left edge 63), no line is shown
    GridTestFixture fixture(GridTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    const NodeReference b = fixture.object(1);
    fixture.click(fixture.pixel(QPointF(115, 115)));
    const QPoint from = fixture.pixel(QPointF(115, 115));
    const QPoint to = from + QPoint(-37, 0);
    const qreal dx = fixture.point(to).x() - fixture.point(from).x();

    // Alt pressed in the middle of a snapped gesture: the gesture follows the pointer again and the lines go
    fixture.drag(from, to, Qt::NoModifier, false);
    QVERIFY(fixture.snapping()->isSnapShown());
    fixture.context->getToolController()->modifiersChanged(Qt::AltModifier);
    QVERIFY(GridTestHelper::isSame(fixture.select()->getGestureTransform().dx(), dx));
    QVERIFY(!fixture.snapping()->isSnapShown());
    QCOMPARE(fixture.context->getToolController()->getStatusText(), QStringLiteral("Drag to move - Shift keeps the direction, Ctrl makes a copy"));
    fixture.sendMouse(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton, Qt::AltModifier);
    QCoreApplication::processEvents();
    QVERIFY(GridTestHelper::isSame(fixture.box(b), QRectF(100 + dx, 100, 30, 30)));

    // A whole drag with Alt
    fixture.context->getSession()->undo();
    QCoreApplication::processEvents();
    QVERIFY(GridTestHelper::isSame(fixture.box(b), QRectF(100, 100, 30, 30)));
    fixture.drag(from, to, Qt::AltModifier);
    QVERIFY(GridTestHelper::isSame(fixture.box(b), QRectF(100 + dx, 100, 30, 30)));
    QVERIFY(!fixture.snapping()->isSnapShown());
}

void AppToolContentGridTest::shiftKeepsAxisOfSnap()
{
    // Shift keeps the axis of the larger move: A (20 20 40 30) dragged by (37, 2) px with Shift moves along x only and
    // snaps along x (its right edge 97 to the left edge 100 of B); only the lines of x snap - its top edge 50 stays,
    // although a horizontal guide at y = 52 is within the tolerance
    GridTestFixture fixture(GridTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    QCOMPARE(fixture.snapping()->addGuide(Qt::Horizontal, 52.0), 0);
    const NodeReference a = fixture.object(0);
    fixture.click(fixture.pixel(QPointF(40, 35)));
    const QPoint from = fixture.pixel(QPointF(40, 35));
    fixture.drag(from, from + QPoint(37, -2), Qt::ShiftModifier);
    QVERIFY(GridTestHelper::isSame(fixture.box(a), QRectF(60, 20, 40, 30)));

    // Without Shift the same drag snaps in both axes: x to B, the top edge 52 to the guide (the pointer moved 2 up)
    fixture.context->getSession()->undo();
    QCoreApplication::processEvents();
    fixture.drag(from, from + QPoint(37, -1));
    QVERIFY(GridTestHelper::isSame(fixture.box(a), QRectF(60, 22, 40, 30)));
}

void AppToolContentGridTest::resizeSnapsMovingEdge()
{
    // The handle Right of A (20 20 40 30) dragged by 37 px: its right edge 97 is 3 from the left edge 100 of B: the width
    // becomes 80 (the left edge, the anchor, stays 20); one command, a resize
    GridTestFixture fixture(GridTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    const NodeReference a = fixture.object(0);
    fixture.click(fixture.pixel(QPointF(40, 35)));
    QCOMPARE(fixture.context->getSelection()->getNodes(), std::vector<NodeReference>{ a });

    pdf::PDFAppEditContentSelectionItem* item = fixture.scene()->getSelectionItem();
    const qreal offset = pdf::PDFAppEditContentSelectionItem::FRAME_OFFSET * fixture.scene()->getPixelSize();
    const QRectF frame = item->getHandleBox().adjusted(-offset, -offset, offset, offset);
    const QPoint from = fixture.pixel(pdf::PDFAppEditContentSelectionItem::getHandlePoint(frame, Handle::Right));
    QCOMPARE(item->getHandleAt(fixture.point(from), fixture.scene()->getPixelSize()), Handle::Right);
    fixture.drag(from, from + QPoint(37, 0));

    QCOMPARE(fixture.context->getSession()->getUndoStack()->getCount(), size_t(1));
    QCOMPARE(fixture.context->getSession()->getUndoStack()->getUndoText(), QStringLiteral("Resize 1 Object(s)"));
    QVERIFY(GridTestHelper::isSame(fixture.box(a), QRectF(20, 20, 80, 30)));
}

void AppToolContentGridTest::gridSnapsWhileShown()
{
    // The rectangle (33, 160, 40, 10): x 33, 53, 73 and y 160, 165, 170 are far from A, B and the page lines (the
    // tolerance 6). The grid of 36 from the lower left corner has x = 72 (the right edge by -1) and y = 144, 180 (none
    // within 6) - it snaps only while it is shown (decision of P32) and SNAP_TO_GRID is on.
    GridTestFixture fixture(GridTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    Snapping* snapping = fixture.snapping();
    const QRectF rectangle(33, 160, 40, 10);
    QVERIFY(GridTestHelper::isSame(snapping->snapRectangle(rectangle, pdf::PDFContentSnapEdge::All, { }), QPointF(0, 0)));

    fixture.setOption(Options::SHOW_GRID, true);
    QVERIFY(GridTestHelper::isSame(snapping->snapRectangle(rectangle, pdf::PDFContentSnapEdge::All, { }), QPointF(-1, 0)));
    QCOMPARE(snapping->getLastResult().horizontal.kind, Kind::Grid);

    fixture.setOption(Options::SNAP_TO_GRID, false);
    QVERIFY(GridTestHelper::isSame(snapping->snapRectangle(rectangle, pdf::PDFContentSnapEdge::All, { }), QPointF(0, 0)));

    // The upper left origin: y = 200 - 36 k (164): the center 165 snaps by -1
    fixture.setOption(Options::SNAP_TO_GRID, true);
    fixture.setOption(Options::GRID_ORIGIN, QStringLiteral("top-left"));
    QVERIFY(GridTestHelper::isSame(snapping->snapRectangle(rectangle, pdf::PDFContentSnapEdge::All, { }), QPointF(-1, -1)));

    // The spacing 50 (top left): x = 50 (the center 53 by -3), y = 150, 200 (none within 6)
    fixture.setOption(Options::GRID_SPACING, 50.0);
    QVERIFY(GridTestHelper::isSame(snapping->snapRectangle(rectangle, pdf::PDFContentSnapEdge::All, { }), QPointF(-3, 0)));
}

void AppToolContentGridTest::snapTexts()
{
    // The rectangle (101.5, 60, 20, 10): its left edge snaps to the left edge 100 of B (the center line 100 of the page is
    // as near: the object wins); below B (B bottom 100, the rectangle top 70) the gap is 30. The status of the frame
    // -snapping in this form.
    GridTestFixture fixture(GridTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    Snapping* snapping = fixture.snapping();
    QVERIFY(GridTestHelper::isSame(snapping->snapRectangle(QRectF(101.5, 60, 20, 10), pdf::PDFContentSnapEdge::All, { }), QPointF(-1.5, 0)));
    QCOMPARE(snapping->getSnapText(), QStringLiteral("Snapped to the left edge of the path and 30 pt below Path"));
    QCOMPARE(snapping->getLastResult().spacings.size(), size_t(1));
    QCOMPARE(snapping->getSpacingLabel(snapping->getLastResult().spacings.front()), QStringLiteral("30 pt"));

    // In millimeters: 30 pt = 10.583 mm
    fixture.setOption(Options::UNITS, QStringLiteral("mm"));
    QCOMPARE(snapping->getSnapText(), QStringLiteral("Snapped to the left edge of the path and 10.6 mm below Path"));
    fixture.setOption(Options::UNITS, QStringLiteral("pt"));

    // A point near the corner (60, 50) of A: the frame -pen ("Corner of Shading")
    QVERIFY(GridTestHelper::isSame(snapping->snapPoint(QPointF(61.5, 51.5), { }), QPointF(60, 50)));
    QVERIFY(snapping->isLastQueryPoint());
    QCOMPARE(snapping->getPointLabel(), QStringLiteral("Corner of Path"));
    QCOMPARE(snapping->getSnapText(), QStringLiteral("Snapped to a corner of Path"));

    // Nothing near: no text
    QVERIFY(GridTestHelper::isSame(snapping->snapPoint(QPointF(80, 170), { }), QPointF(80, 170)));
    QVERIFY(snapping->getSnapText().isEmpty());
    QVERIFY(!snapping->isSnapShown());
}

void AppToolContentGridTest::excludedAndHiddenObjects()
{
    // The rectangle of snapTexts without B: B excluded (a moved object) or hidden in the editor - the left edge snaps to
    // the center line of the page, no label
    GridTestFixture fixture(GridTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    Snapping* snapping = fixture.snapping();
    const NodeReference b = fixture.object(1);
    const QRectF rectangle(101.5, 60, 20, 10);

    snapping->snapRectangle(rectangle, pdf::PDFContentSnapEdge::All, { b });
    QCOMPARE(snapping->getLastResult().horizontal.kind, Kind::PageCenter);
    QVERIFY(snapping->getLastResult().spacings.empty());

    snapping->snapRectangle(rectangle, pdf::PDFContentSnapEdge::All, { });
    QCOMPARE(snapping->getLastResult().horizontal.kind, Kind::Edge);

    fixture.context->getSession()->setNodeHidden(b, true);
    QCoreApplication::processEvents();
    snapping->snapRectangle(rectangle, pdf::PDFContentSnapEdge::All, { });
    QCOMPARE(snapping->getLastResult().horizontal.kind, Kind::PageCenter);
    QVERIFY(snapping->getLastResult().spacings.empty());

    fixture.context->getSession()->setNodeHidden(b, false);
    QCoreApplication::processEvents();
    snapping->snapRectangle(rectangle, pdf::PDFContentSnapEdge::All, { });
    QCOMPARE(snapping->getLastResult().horizontal.kind, Kind::Edge);
}

void AppToolContentGridTest::indexOncePerVersion()
{
    // The index is built at the first query of a version of the container, not per query (zadani_gui.md 4.24)
    GridTestFixture fixture(GridTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    Snapping* snapping = fixture.snapping();
    QCOMPARE(snapping->getIndexBuildCount(), 0);
    for (int i = 0; i < 5; ++i)
    {
        snapping->snapPoint(QPointF(61 + i, 51), { });
    }
    QCOMPARE(snapping->getIndexBuildCount(), 1);
    QCOMPARE(snapping->getIndex()->getNodeCount(), size_t(2));

    // A command makes a new version: one more build at the next query, then none
    QVERIFY(fixture.context->execute(pdf::PDFContentCommandFactory::createTransform({ fixture.object(0) }, QTransform::fromTranslate(5, 0))));
    QCOMPARE(snapping->getIndexBuildCount(), 1);
    snapping->snapPoint(QPointF(66, 51), { });
    snapping->snapPoint(QPointF(67, 51), { });
    QCOMPARE(snapping->getIndexBuildCount(), 2);
    QCOMPARE(snapping->getIndex()->getContainerVersion(), fixture.context->getContainer()->getVersion());

    // The moved A snaps at its new corner (65, 50)
    QVERIFY(GridTestHelper::isSame(snapping->snapPoint(QPointF(66, 51), { }), QPointF(65, 50)));
}

void AppToolContentGridTest::noSnapWhileEditingStopped()
{
    // A run of the tool (the editing is paused): the position comes back unchanged, no line
    GridTestFixture fixture(GridTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    Snapping* snapping = fixture.snapping();
    fixture.context->setRunning(true);
    QVERIFY(GridTestHelper::isSame(snapping->snapPoint(QPointF(61.5, 51.5), { }), QPointF(61.5, 51.5)));
    QVERIFY(GridTestHelper::isSame(snapping->snapRectangle(QRectF(101.5, 60, 20, 10), pdf::PDFContentSnapEdge::All, { }), QPointF(0, 0)));
    QVERIFY(!snapping->isSnapShown());
    fixture.context->setRunning(false);
    QVERIFY(GridTestHelper::isSame(snapping->snapPoint(QPointF(61.5, 51.5), { }), QPointF(60, 50)));
}

void AppToolContentGridTest::snapEndsWithToolAndPage()
{
    // The lines of a snap go when another tool becomes the active one or the page changes (a tool deactivated in the middle
    // of its gesture leaves no line)
    GridTestFixture fixture(GridTestHelper::createDocument(false, 2));
    QVERIFY(fixture.showPage(0));
    Snapping* snapping = fixture.snapping();
    snapping->snapPoint(QPointF(61.5, 51.5), { });
    QVERIFY(snapping->isSnapShown());
    QVERIFY(fixture.context->getToolController()->activateTool(QStringLiteral("probe")));
    QVERIFY(!snapping->isSnapShown());

    // A tool, which does not end its snap itself (the probe tool): the service ends it when Select comes back
    snapping->snapPoint(QPointF(61.5, 51.5), { });
    QVERIFY(snapping->isSnapShown());
    fixture.context->getToolController()->activateSelectTool();
    QVERIFY(!snapping->isSnapShown());

    snapping->snapPoint(QPointF(61.5, 51.5), { });
    QVERIFY(snapping->isSnapShown());
    QVERIFY(fixture.showPage(1));
    QVERIFY(!snapping->isSnapShown());

    // The guides belong to their page
    QVERIFY(fixture.showPage(0));
    QCOMPARE(snapping->addGuide(Qt::Vertical, 75.0), 0);
    QVERIFY(fixture.showPage(1));
    QVERIFY(snapping->getGuides(Qt::Vertical).empty());
    QVERIFY(fixture.showPage(0));
    QCOMPARE(snapping->getGuides(Qt::Vertical), std::vector<pdf::PDFReal>{ 75.0 });
}

void AppToolContentGridTest::rulersFollowOption()
{
    // The rulers are hidden by default; Rulers of the menu View (Ctrl+R) shows them: strips of 18 px over the view
    GridTestFixture fixture(GridTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    QWidget* top = fixture.canvas->getTopRuler();
    QWidget* left = fixture.canvas->getLeftRuler();
    QVERIFY(top->isHidden());
    QVERIFY(left->isHidden());
    QCOMPARE(fixture.view()->getRulerTopMargin(), 0);

    QVERIFY(fixture.context->triggerAction(QLatin1String(pdf::PDFAppEditContentActionIds::VIEW_RULERS)));
    fixture.settle();
    QVERIFY(fixture.options()->getBool(QLatin1String(Options::SHOW_RULERS)));
    QVERIFY(!top->isHidden());
    QVERIFY(!left->isHidden());
    QVERIFY(!fixture.canvas->getRulerCorner()->isHidden());
    QCOMPARE(fixture.view()->getRulerTopMargin(), Rulers::RULER_SIZE);
    QCOMPARE(fixture.view()->getRulerLeadingMargin(), Rulers::RULER_SIZE);
    QCOMPARE(top->height(), Rulers::RULER_SIZE);
    QCOMPARE(left->width(), Rulers::RULER_SIZE);

    QVERIFY(fixture.context->triggerAction(QLatin1String(pdf::PDFAppEditContentActionIds::VIEW_RULERS)));
    fixture.settle();
    QVERIFY(top->isHidden());
    QCOMPARE(fixture.view()->getRulerTopMargin(), 0);
}

void AppToolContentGridTest::rulerScale()
{
    // The major step: the smallest of 1, 2, 5 x 10^k at least 50 px apart - the frame has 100 pt at 91.4 px (0.914 px per
    // pt: 54.7 pt at least -> 100); 10 units over 50 px -> 10
    Rulers::Scale frame;
    frame.length = 914.0;
    frame.startValue = 0.0;
    frame.endValue = 1000.0;
    QVERIFY(GridTestHelper::isSame(Rulers::getMajorStep(frame), 100.0));
    const std::vector<Rulers::Tick> ticks = Rulers::getTicks(frame);
    QCOMPARE(ticks.size(), size_t(21));     // 0, 50, 100, ..., 1000: the minor ticks at the halves
    QVERIFY(ticks.front().isMajor);
    QVERIFY(!ticks[1].isMajor);
    QVERIFY(GridTestHelper::isSame(ticks[2].value, 100.0));
    QVERIFY(GridTestHelper::isSame(ticks[2].pixel, 91.4));
    Rulers::Scale small;
    small.length = 50.0;
    small.startValue = 0.0;
    small.endValue = 10.0;
    QVERIFY(GridTestHelper::isSame(Rulers::getMajorStep(small), 10.0));
    QVERIFY(GridTestHelper::isSame(Rulers::getMajorStep(Rulers::Scale()), 0.0));
    Rulers::Scale five;     // 40 units at least: 50 (not 100)
    five.length = 500.0;
    five.startValue = 0.0;
    five.endValue = 400.0;
    QVERIFY(GridTestHelper::isSame(Rulers::getMajorStep(five), 50.0));
    Rulers::Scale two;      // 15 units at least: 20
    two.length = 100.0;
    two.startValue = 0.0;
    two.endValue = 30.0;
    QVERIFY(GridTestHelper::isSame(Rulers::getMajorStep(two), 20.0));

    // The rulers of the canvas at one pixel per point: the top ruler shows x of the page from its left edge, the value 0
    // at the pixel of the left edge of the page; the left ruler y from the bottom edge, growing upward
    GridTestFixture fixture(GridTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    fixture.setOption(Options::SHOW_RULERS, true);
    fixture.settle();
    QWidget* top = fixture.canvas->getTopRuler();
    const std::optional<Rulers::Scale> scale = Rulers::getScale(fixture.context, top, true);
    QVERIFY(scale);
    QCOMPARE(scale->axis, Qt::Horizontal);
    const qreal pageLeft = top->mapFrom(fixture.window.data(), fixture.view()->viewport()->mapTo(fixture.window.data(), QPointF(fixture.pixel(QPointF(0, 100))))).x();
    const qreal valueAtLeft = scale->startValue + (scale->endValue - scale->startValue) * pageLeft / scale->length;
    QVERIFY(GridTestHelper::isSame(valueAtLeft, 0.0, 1.0));
    QVERIFY(GridTestHelper::isSame((scale->endValue - scale->startValue) / scale->length, 1.0, 0.01));

    // The major tick of the value 0 is painted at the left edge of the page: 12 px long, reaching the inner edge of the
    // ruler (the frame), in the token icon/muted; at the half of the length (6 px from the inner edge) the minor tick of
    // 25 is there, at 9 px only the major ones
    const QImage ruler = top->grab().toImage();
    const QColor muted = pdf::PDFThemeManager::getInstance()->getColor(pdf::PDFThemeColors::IconMuted);
    const int inner = top->height() - 2;
    QVERIFY(GridTestHelper::hasColorNear(ruler, qFloor(pageLeft), inner, muted, 24));
    QVERIFY(GridTestHelper::hasColorNear(ruler, qFloor(pageLeft), inner - 9, muted, 24));
    QVERIFY(GridTestHelper::hasColorNear(ruler, qFloor(pageLeft + 25.0), inner, muted, 24));
    QVERIFY(!GridTestHelper::hasColorNear(ruler, qFloor(pageLeft + 25.0), inner - 9, muted, 24));

    const std::optional<Rulers::Scale> leftScale = Rulers::getScale(fixture.context, fixture.canvas->getLeftRuler(), false);
    QVERIFY(leftScale);
    QCOMPARE(leftScale->axis, Qt::Vertical);
    QVERIFY(leftScale->endValue < leftScale->startValue);       // the bottom of the ruler is lower on the page
    QWidget* leftRuler = fixture.canvas->getLeftRuler();
    const qreal pageBottom = leftRuler->mapFrom(fixture.window.data(), fixture.view()->viewport()->mapTo(fixture.window.data(), QPointF(fixture.pixel(QPointF(100, 0))))).y();
    QVERIFY(GridTestHelper::isSame(leftScale->startValue + (leftScale->endValue - leftScale->startValue) * pageBottom / leftScale->length, 0.0, 1.0));

    // The upper left origin: 0 at the top edge of the page (y = 200), growing downward
    fixture.setOption(Options::GRID_ORIGIN, QStringLiteral("top-left"));
    const std::optional<Rulers::Scale> topOrigin = Rulers::getScale(fixture.context, leftRuler, false);
    const qreal pageTop = leftRuler->mapFrom(fixture.window.data(), fixture.view()->viewport()->mapTo(fixture.window.data(), QPointF(fixture.pixel(QPointF(100, 200))))).y();
    QVERIFY(topOrigin->endValue > topOrigin->startValue);
    QVERIFY(GridTestHelper::isSame(topOrigin->startValue + (topOrigin->endValue - topOrigin->startValue) * pageTop / topOrigin->length, 0.0, 1.0));
}

void AppToolContentGridTest::rulerScaleRotatedAndUnits()
{
    // A page rotated by 90 degrees: the top ruler shows the axis of the page, which is horizontal on the screen - y
    // (zadani_gui.md 4.15)
    GridTestFixture fixture(GridTestHelper::createDocument(true));
    QVERIFY(fixture.showPage(0));
    fixture.setOption(Options::SHOW_RULERS, true);
    fixture.settle();
    const std::optional<Rulers::Scale> top = Rulers::getScale(fixture.context, fixture.canvas->getTopRuler(), true);
    QVERIFY(top);
    QCOMPARE(top->axis, Qt::Vertical);
    const std::optional<Rulers::Scale> left = Rulers::getScale(fixture.context, fixture.canvas->getLeftRuler(), false);
    QCOMPARE(left->axis, Qt::Horizontal);

    // Millimeters: 72 / 25.4 points per unit (one pixel per point: 0.3528 mm per pixel)
    const qreal pointsPerPixel = std::abs(top->endValue - top->startValue) / top->length;
    fixture.setOption(Options::UNITS, QStringLiteral("mm"));
    const std::optional<Rulers::Scale> millimeters = Rulers::getScale(fixture.context, fixture.canvas->getTopRuler(), true);
    QVERIFY(GridTestHelper::isSame(std::abs(millimeters->endValue - millimeters->startValue) / millimeters->length, pointsPerPixel * 25.4 / 72.0, 1e-6));
}

void AppToolContentGridTest::guidesFromRulers()
{
    // A drag out of the top ruler into the view makes a horizontal guide at the y of the drop; out of the left ruler a
    // vertical one; a drop back on the ruler makes none (zadani_gui.md 4.15)
    GridTestFixture fixture(GridTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    fixture.setOption(Options::SHOW_RULERS, true);
    fixture.setOption(Options::SHOW_GUIDES, false);
    fixture.settle();
    Snapping* snapping = fixture.snapping();
    QWidget* top = fixture.canvas->getTopRuler();
    QWidget* left = fixture.canvas->getLeftRuler();

    const QPoint drop = fixture.pixel(QPointF(80, 150));
    fixture.dragFromRuler(top, drop, false);
    Qt::Orientation orientation = Qt::Vertical;
    const std::optional<pdf::PDFReal> dragged = snapping->getDraggedGuide(&orientation);
    QVERIFY(dragged);
    QCOMPARE(orientation, Qt::Horizontal);
    QVERIFY(GridTestHelper::isSame(*dragged, fixture.point(drop).y(), 1e-3));
    fixture.sendRulerMouse(top, QEvent::MouseButtonRelease, drop, Qt::LeftButton, Qt::NoButton);
    QVERIFY(!snapping->getDraggedGuide(nullptr));
    QCOMPARE(snapping->getGuides(Qt::Horizontal).size(), size_t(1));
    QVERIFY(GridTestHelper::isSame(snapping->getGuides(Qt::Horizontal).front(), fixture.point(drop).y(), 1e-3));
    QVERIFY(fixture.options()->getBool(QLatin1String(Options::SHOW_GUIDES)));     // a new guide shows the guides

    fixture.dragFromRuler(left, fixture.pixel(QPointF(80, 100)));
    QCOMPARE(snapping->getGuides(Qt::Vertical).size(), size_t(1));
    QVERIFY(GridTestHelper::isSame(snapping->getGuides(Qt::Vertical).front(), fixture.point(fixture.pixel(QPointF(80, 100))).x(), 1e-3));

    // Dropped back on the ruler (a point of the viewport under the strip of the top ruler): no guide
    fixture.dragFromRuler(top, QPoint(300, 5));
    QCOMPARE(snapping->getGuides(Qt::Horizontal).size(), size_t(1));

    // The guide attracts: a point 1.5 from the vertical guide snaps to it (kind Guide); off with SNAP_TO_GUIDES
    const qreal guideX = snapping->getGuides(Qt::Vertical).front();
    QVERIFY(GridTestHelper::isSame(snapping->snapPoint(QPointF(guideX + 1.5, 70), { }).x(), guideX));
    QCOMPARE(snapping->getLastResult().horizontal.kind, Kind::Guide);
    fixture.setOption(Options::SNAP_TO_GUIDES, false);
    QVERIFY(GridTestHelper::isSame(snapping->snapPoint(QPointF(guideX + 1.5, 70), { }).x(), guideX + 1.5));
}

void AppToolContentGridTest::guideMovedAndRemoved()
{
    // The tool Select drags a guide (no command): Esc puts it back, a drop on a ruler removes it
    GridTestFixture fixture(GridTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    fixture.setOption(Options::SHOW_RULERS, true);
    fixture.settle();
    Snapping* snapping = fixture.snapping();
    QCOMPARE(snapping->addGuide(Qt::Vertical, 80.0), 0);

    // A press on the guide (on an empty place) and a drag by 10 px
    const QPoint from = fixture.pixel(QPointF(80, 75));
    const QPoint to = from + QPoint(10, 0);
    fixture.drag(from, to, Qt::NoModifier, false);
    QCOMPARE(fixture.select()->getGesture(), SelectTool::Gesture::Guide);
    QVERIFY(GridTestHelper::isSame(snapping->getGuides(Qt::Vertical).front(), fixture.point(to).x()));
    QCOMPARE(fixture.context->getToolController()->getStatusText(), QStringLiteral("Drag the guide · drop it on a ruler to remove it · Esc puts it back"));
    QVERIFY(fixture.context->getToolController()->cancel());
    QVERIFY(GridTestHelper::isSame(snapping->getGuides(Qt::Vertical).front(), 80.0));
    fixture.sendMouse(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);

    // Moved and released over the page: it stays there; nothing selected, no command
    fixture.drag(from, to);
    QVERIFY(GridTestHelper::isSame(snapping->getGuides(Qt::Vertical).front(), fixture.point(to).x()));
    QVERIFY(fixture.context->getSelection()->isEmpty());
    QVERIFY(fixture.context->getSession()->getUndoStack()->isClean());

    // Dropped on the left ruler (the strip over the leading 18 px of the view): removed
    const QPoint onRuler(5, to.y());
    fixture.drag(to, onRuler);
    QVERIFY(snapping->getGuides(Qt::Vertical).empty());
}

void AppToolContentGridTest::guideClickKeepsItsPlace()
{
    // A click 5 px beside a guide (within the hit tolerance of 6 px) without a drag changes nothing (R6-10: a jitter
    // below the drag distance is no drag); a drag moves the guide by the way of the pointer, so the grab offset stays:
    // pressed 5 px right of the guide at 80 and moved 20 px right, the guide is at 100 (not at the pointer, 105)
    GridTestFixture fixture(GridTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    Snapping* snapping = fixture.snapping();
    QCOMPARE(snapping->addGuide(Qt::Vertical, 80.0), 0);

    const QPoint beside = fixture.pixel(QPointF(85, 75));
    fixture.click(beside);
    QVERIFY(GridTestHelper::isSame(snapping->getGuides(Qt::Vertical).front(), 80.0));
    QCOMPARE(fixture.select()->getGesture(), SelectTool::Gesture::None);

    const QPoint to = beside + QPoint(20, 0);
    fixture.drag(beside, to);
    QVERIFY(GridTestHelper::isSame(snapping->getGuides(Qt::Vertical).front(), 80.0 + (fixture.point(to).x() - fixture.point(beside).x())));
    QVERIFY(fixture.context->getSession()->getUndoStack()->isClean());
}

void AppToolContentGridTest::guideDragAcrossPageChange()
{
    // The guides belong to their page (zadani_gui.md 4.26): a drag of the guide of the page 1, which the change to the
    // page 2 ends, puts that guide back - the guide of the same index on the page 2 keeps its place
    GridTestFixture fixture(GridTestHelper::createDocument(false, 2));
    QVERIFY(fixture.showPage(1));
    Snapping* snapping = fixture.snapping();
    QCOMPARE(snapping->addGuide(Qt::Vertical, 50.0), 0);
    QVERIFY(fixture.showPage(0));
    QCOMPARE(snapping->addGuide(Qt::Vertical, 80.0), 0);

    const QPoint from = fixture.pixel(QPointF(80, 75));
    fixture.drag(from, from + QPoint(30, 0), Qt::NoModifier, false);
    QCOMPARE(fixture.select()->getGesture(), SelectTool::Gesture::Guide);
    QVERIFY(!GridTestHelper::isSame(snapping->getGuides(Qt::Vertical).front(), 80.0, 1.0));

    QVERIFY(fixture.showPage(1));
    QVERIFY(GridTestHelper::isSame(snapping->getGuides(Qt::Vertical).front(), 50.0));
    fixture.sendMouse(QEvent::MouseButtonRelease, from + QPoint(30, 0), Qt::LeftButton, Qt::NoButton);
    QVERIFY(GridTestHelper::isSame(snapping->getGuides(Qt::Vertical).front(), 50.0));
    QVERIFY(fixture.showPage(0));
    QVERIFY(GridTestHelper::isSame(snapping->getGuides(Qt::Vertical).front(), 80.0));
}

void AppToolContentGridTest::menuRows()
{
    // The rows of the frame -menus-view: SHOW Rulers (Ctrl+R), Grid (Ctrl+', "Every 36 pt"), Guides; SNAP TO Objects,
    // Grid and guides; Grid and Units... (the settings above Keyboard Shortcuts)
    using Ids = pdf::PDFAppEditContentActionIds;
    using Menus = pdf::PDFAppEditContentMenuIds;
    GridTestFixture fixture(GridTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    const Registry& registry = fixture.registry;
    const Context* context = fixture.context;

    struct Row
    {
        const char* id;
        const char* title;
        int group;
        int order;
    };
    const Row rows[] = { { Ids::VIEW_RULERS, "Rulers", Menus::GROUP_SHOW, 100 }, { Ids::VIEW_GRID, "Grid", Menus::GROUP_SHOW, 200 },
                         { Ids::VIEW_GUIDES, "Guides", Menus::GROUP_SHOW, 300 }, { Ids::VIEW_SNAP_OBJECTS, "Objects", Menus::GROUP_SNAP, 100 },
                         { Ids::VIEW_SNAP_GRID, "Grid and guides", Menus::GROUP_SNAP, 200 }, { Ids::VIEW_GRID_AND_UNITS, "Grid and Units…", Menus::GROUP_SETTINGS, 100 } };
    for (const Row& row : rows)
    {
        const pdf::PDFAppEditContentActionEntry* entry = registry.findAction(QLatin1String(row.id));
        QVERIFY(entry);
        QCOMPARE(entry->getTitle(context), QString::fromUtf8(row.title));
        const std::optional<pdf::PDFAppEditContentActionEntry::Placement> placement = Registry::findPlacement(entry->getPlacements(), QLatin1String(Menus::VIEW));
        QVERIFY(placement);
        QCOMPARE(placement->group, row.group);
        QCOMPARE(placement->order, row.order);
    }

    const pdf::PDFAppEditContentActionEntry* rulers = registry.findAction(QLatin1String(Ids::VIEW_RULERS));
    QCOMPARE(rulers->getKeys().size(), size_t(1));
    QCOMPARE(rulers->getKeys().front().sequence, QKeySequence(Qt::CTRL | Qt::Key_R));
    const pdf::PDFAppEditContentActionEntry* grid = registry.findAction(QLatin1String(Ids::VIEW_GRID));
    QCOMPARE(grid->getKeys().front().sequence, QKeySequence(Qt::CTRL | Qt::Key_Apostrophe));
    QCOMPARE(grid->getDescription(context), QStringLiteral("Every 36 pt"));
    QCOMPARE(registry.findAction(QLatin1String(Ids::VIEW_GUIDES))->getDescription(context), QStringLiteral("Drag a guide out of a ruler"));
    QCOMPARE(registry.findAction(QLatin1String(Ids::VIEW_SNAP_OBJECTS))->getDescription(context), QStringLiteral("Edges, centers and path nodes"));
    QCOMPARE(registry.findAction(QLatin1String(Ids::VIEW_GRID_AND_UNITS))->getDescription(context), QStringLiteral("Spacing, origin, pt · mm · in"));
    fixture.setOption(Options::UNITS, QStringLiteral("mm"));
    QCOMPARE(grid->getDescription(context), QStringLiteral("Every 12.7 mm"));

    // Grid and guides: checked when both are on; it sets both
    const pdf::PDFAppEditContentActionEntry* snapGrid = registry.findAction(QLatin1String(Ids::VIEW_SNAP_GRID));
    QVERIFY(snapGrid->isCheckable());
    QVERIFY(snapGrid->isChecked(context));
    QVERIFY(fixture.context->triggerAction(QLatin1String(Ids::VIEW_SNAP_GRID)));
    fixture.settle();
    QVERIFY(!fixture.options()->getBool(QLatin1String(Options::SNAP_TO_GRID)));
    QVERIFY(!fixture.options()->getBool(QLatin1String(Options::SNAP_TO_GUIDES)));
    fixture.setOption(Options::SNAP_TO_GUIDES, true);
    QVERIFY(!snapGrid->isChecked(context));
    QVERIFY(fixture.context->triggerAction(QLatin1String(Ids::VIEW_SNAP_GRID)));
    fixture.settle();
    QVERIFY(fixture.options()->getBool(QLatin1String(Options::SNAP_TO_GRID)));
    QVERIFY(fixture.options()->getBool(QLatin1String(Options::SNAP_TO_GUIDES)));
    QVERIFY(snapGrid->isChecked(context));

    // The check rows switch their options (also while the editing is stopped: they change no content)
    fixture.context->setRunning(true);
    for (const auto& pair : { std::make_pair(Ids::VIEW_GRID, Options::SHOW_GRID), std::make_pair(Ids::VIEW_GUIDES, Options::SHOW_GUIDES),
                              std::make_pair(Ids::VIEW_SNAP_OBJECTS, Options::SNAP_TO_OBJECTS) })
    {
        const bool before = fixture.options()->getBool(QLatin1String(pair.second));
        QVERIFY(registry.findAction(QLatin1String(pair.first))->isEnabled(context));
        QVERIFY(fixture.context->triggerAction(QLatin1String(pair.first)));
        fixture.settle();
        QCOMPARE(fixture.options()->getBool(QLatin1String(pair.second)), !before);
        QCOMPARE(registry.findAction(QLatin1String(pair.first))->isChecked(context), !before);
    }
    fixture.context->setRunning(false);
}

void AppToolContentGridTest::gridAndUnitsCard()
{
    // Grid and Units... clears the selection and requests the card (shown with nothing selected, after Arrange in the
    // table of the order); the card changes the options; a selection ends the request
    using CardIds = pdf::PDFAppEditContentCardIds;
    GridTestFixture fixture(GridTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    fixture.context->getSelection()->setNode(fixture.object(0));
    QVERIFY(fixture.context->triggerAction(QLatin1String(pdf::PDFAppEditContentActionIds::VIEW_GRID_AND_UNITS)));
    fixture.settle();
    QVERIFY(fixture.context->getSelection()->isEmpty());
    QVERIFY(fixture.context->isCardRequested(QLatin1String(CardIds::GRID_AND_UNITS)));
    QVERIFY(fixture.stack->getCard(QLatin1String(CardIds::GRID_AND_UNITS)));

    pdf::PDFComboBox* units = fixture.stack->findChild<pdf::PDFComboBox*>(QStringLiteral("editContentGridUnits"));
    pdf::PDFDoubleSpinBox* spacing = fixture.stack->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("editContentGridSpacing"));
    pdf::PDFComboBox* origin = fixture.stack->findChild<pdf::PDFComboBox*>(QStringLiteral("editContentGridOrigin"));
    QCheckBox* snapToGrid = fixture.stack->findChild<QCheckBox*>(QStringLiteral("editContentGridSnapToGrid"));
    QCheckBox* snapToGuides = fixture.stack->findChild<QCheckBox*>(QStringLiteral("editContentGridSnapToGuides"));
    QVERIFY(units && spacing && origin && snapToGrid && snapToGuides);
    QCOMPARE(units->count(), 3);
    QCOMPARE(units->currentText(), QStringLiteral("Points"));
    QCOMPARE(origin->currentText(), QStringLiteral("Lower left corner"));
    QVERIFY(GridTestHelper::isSame(spacing->value(), 36.0));
    QVERIFY(snapToGrid->isChecked());
    QVERIFY(snapToGuides->isChecked());
    QCOMPARE(snapToGrid->text(), QStringLiteral("Snap to the grid"));
    QCOMPARE(snapToGuides->text(), QStringLiteral("Snap to guides"));

    // Millimeters: the spacing 36 pt is shown as 12.7 mm; 10 mm entered is 10 x 72 / 25.4 pt
    QSignalSpy unitsActivated(units, &pdf::PDFComboBox::activated);
    units->setCurrentIndex(1);
    Q_EMIT units->activated(1);
    fixture.settle();
    QCOMPARE(fixture.options()->getValue(QLatin1String(Options::UNITS)).toString(), QStringLiteral("mm"));
    spacing = fixture.stack->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("editContentGridSpacing"));
    QVERIFY(GridTestHelper::isSame(spacing->value(), 12.7));
    spacing->setFocus();
    QTest::keyClick(spacing, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClicks(spacing, QStringLiteral("10"));
    QTest::keyClick(spacing, Qt::Key_Return);
    fixture.settle();
    QVERIFY(GridTestHelper::isSame(fixture.options()->getValue(QLatin1String(Options::GRID_SPACING)).toDouble(), 10.0 * 72.0 / 25.4, 1e-9));

    origin = fixture.stack->findChild<pdf::PDFComboBox*>(QStringLiteral("editContentGridOrigin"));
    origin->setCurrentIndex(1);
    Q_EMIT origin->activated(1);
    fixture.settle();
    QCOMPARE(fixture.options()->getValue(QLatin1String(Options::GRID_ORIGIN)).toString(), QStringLiteral("top-left"));

    snapToGrid = fixture.stack->findChild<QCheckBox*>(QStringLiteral("editContentGridSnapToGrid"));
    snapToGrid->click();
    fixture.settle();
    QVERIFY(!fixture.options()->getBool(QLatin1String(Options::SNAP_TO_GRID)));
    snapToGuides = fixture.stack->findChild<QCheckBox*>(QStringLiteral("editContentGridSnapToGuides"));
    snapToGuides->click();
    fixture.settle();
    QVERIFY(!fixture.options()->getBool(QLatin1String(Options::SNAP_TO_GUIDES)));
    QVERIFY(fixture.context->getSession()->getUndoStack()->isClean());

    // A selection ends the request: the card goes and does not come back with nothing selected
    fixture.context->getSelection()->setNode(fixture.object(0));
    fixture.settle();
    QVERIFY(!fixture.context->isCardRequested(QLatin1String(CardIds::GRID_AND_UNITS)));
    QVERIFY(!fixture.stack->getCard(QLatin1String(CardIds::GRID_AND_UNITS)));
    fixture.context->getSelection()->clear();
    fixture.settle();
    QVERIFY(!fixture.stack->getCard(QLatin1String(CardIds::GRID_AND_UNITS)));
}

void AppToolContentGridTest::gridStatusText()
{
    // Nothing selected, the grid and the rulers shown, two guides: the status of the frame -grid-rulers (without them
    // the status of the frame -nothing-selected)
    GridTestFixture fixture(GridTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    const pdf::PDFAppEditContentToolController* controller = fixture.context->getToolController();
    QCOMPARE(controller->getStatusText(), QStringLiteral("Click an object to select it · double-click a text to type in it · Ctrl+A selects everything on the page"));
    fixture.setOption(Options::SHOW_GRID, true);
    fixture.setOption(Options::SHOW_RULERS, true);
    fixture.snapping()->addGuide(Qt::Vertical, 50.0);
    fixture.snapping()->addGuide(Qt::Horizontal, 50.0);
    // (the count is %Ln: "2 guides" of the frame comes with the numerus form of the English translation)
    QCOMPARE(controller->getStatusText(), QStringLiteral("Grid 36 pt · rulers in points · 2 guide(s) · drag a guide out of a ruler"));

    // The rulers alone; a selection: nothing of the grid - the status of the selected object (a selected path has the
    // status of the frame -path-selected since the fixes of stage E3; before, the status of the selection was empty)
    fixture.setOption(Options::SHOW_GRID, false);
    QCOMPARE(controller->getStatusText(), QStringLiteral("Rulers in points · 2 guide(s) · drag a guide out of a ruler"));
    fixture.context->getSelection()->setNode(fixture.object(0));
    QCOMPARE(controller->getStatusText(), QStringLiteral("Path selected · drag to move · double-click or Enter edits its nodes"));
}

void AppToolContentGridTest::overlaysPaintTokens()
{
    // The grid (bg/accent at 0.3 over the white paper), a guide (ink/cyan) and a snap line (annotation/red) as they are
    // painted on the canvas; nothing in the leak color #A000FF
    GridTestFixture fixture(GridTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    pdf::PDFThemeManager* theme = pdf::PDFThemeManager::getInstance();
    const QColor accent = theme->getColor(pdf::PDFThemeColors::BgAccent);
    const QColor white(255, 255, 255);
    const QColor gridColor(qRound(accent.red() * 0.3 + white.red() * 0.7), qRound(accent.green() * 0.3 + white.green() * 0.7), qRound(accent.blue() * 0.3 + white.blue() * 0.7));

    // The grid line x = 36 at y = 180 (an empty place of the paper): only while the grid is shown
    const QPoint gridPixel = fixture.pixel(QPointF(36, 180));
    QVERIFY(!GridTestHelper::hasColorNear(fixture.grabViewport(), gridPixel.x(), gridPixel.y(), gridColor, 12));
    fixture.setOption(Options::SHOW_GRID, true);
    QVERIFY(GridTestHelper::hasColorNear(fixture.grabViewport(), gridPixel.x(), gridPixel.y(), gridColor, 12));

    // A vertical guide x = 170 (it spans the whole canvas: also outside of the paper)
    fixture.setOption(Options::SHOW_GRID, false);
    fixture.snapping()->addGuide(Qt::Vertical, 170.0);
    const QPoint guidePixel = fixture.pixel(QPointF(170, 180));
    const QPoint outsidePixel = fixture.pixel(QPointF(170, 240));
    QImage image = fixture.grabViewport();
    const QColor cyan = theme->getColor(pdf::PDFThemeColors::InkCyan);
    QVERIFY(GridTestHelper::hasColorNear(image, guidePixel.x(), guidePixel.y(), cyan, 12));
    QVERIFY(GridTestHelper::hasColorNear(image, outsidePixel.x(), outsidePixel.y(), cyan, 12));
    fixture.setOption(Options::SHOW_GUIDES, false);
    QVERIFY(!GridTestHelper::hasColorNear(fixture.grabViewport(), guidePixel.x(), guidePixel.y(), cyan, 12));

    // The snap line of a drag of B to the right edge of A: x = 60 between A and B (y = 75)
    fixture.click(fixture.pixel(QPointF(115, 115)));
    const QPoint from = fixture.pixel(QPointF(115, 115));
    fixture.drag(from, from + QPoint(-37, 0), Qt::NoModifier, false);
    QVERIFY(fixture.snapping()->isSnapShown());
    const QPoint linePixel = fixture.pixel(QPointF(60, 75));
    const QColor red = theme->getColor(pdf::PDFThemeColors::AnnotationRed);
    image = fixture.grabViewport();
    QVERIFY(GridTestHelper::hasColorNear(image, linePixel.x(), linePixel.y(), red, 12));

    for (int y = 0; y < image.height(); ++y)
    {
        for (int x = 0; x < image.width(); ++x)
        {
            QVERIFY(!GridTestHelper::isNearColor(image.pixelColor(x, y), QColor(0xA0, 0x00, 0xFF), 2));
        }
    }

    // The release: the line goes
    fixture.sendMouse(QEvent::MouseButtonRelease, from + QPoint(-37, 0), Qt::LeftButton, Qt::NoButton);
    QCoreApplication::processEvents();
    const QPoint emptyPixel = fixture.pixel(QPointF(60, 75));
    QVERIFY(!GridTestHelper::hasColorNear(fixture.grabViewport(), emptyPixel.x(), emptyPixel.y(), red, 12));
}

void AppToolContentGridTest::contextGoesFirst()
{
    // Order of the destruction (zadani_gui.md 4.14): the context retired while the canvas with its rulers lives - the
    // rulers keep no pointer to it (QPointer), their connections are cut; a repaint and a drag on a ruler then do nothing
    GridTestFixture fixture(GridTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    fixture.setOption(Options::SHOW_RULERS, true);
    fixture.settle();
    QPointer<QWidget> top = fixture.canvas->getTopRuler();
    QVERIFY(top);

    pdf::PDFDeferredDeletion::retire(fixture.context.data());
    pdf::PDFDeferredDeletion::flush();
    QVERIFY(!fixture.context);
    QVERIFY(top);
    top->repaint();
    const QPointF center = QRectF(top->rect()).center();
    QMouseEvent press(QEvent::MouseButtonPress, center, top->mapToGlobal(center), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(top, &press);
    QMouseEvent release(QEvent::MouseButtonRelease, center + QPointF(0, 100), top->mapToGlobal(center + QPointF(0, 100)), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(top, &release);
    fixture.window->resize(900, 700);
    QCoreApplication::processEvents();
}

QTEST_MAIN(AppToolContentGridTest)

#include "tst_apptoolcontentgridtest.moc"
