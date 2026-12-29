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

// Edit Content, the GUI of the shapes (row 4 of the frames): the shape tools, the
// pen and the freehand tool (pdfappeditcontenttools_shapes.*), the node editing (pdfappeditcontenttools_nodes.*), the
// clipping (pdfappeditcontenttools_clip.*), the cards Node and Clipping (pdfappeditcontentcards_path.*), the card
// Selection in a mode (pdfappeditcontentcards.cpp). A canvas over a context of a test registry and a card stack.

#include "appdocumentfixture.h"
#include "contenttestdocuments.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcards_appearance.h"
#include "pdfappeditcontentcards_geometry.h"
#include "pdfappeditcontentcards_path.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentgrid.h"
#include "pdfappeditcontentitems.h"
#include "pdfappeditcontentmenus.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontenttools_clip.h"
#include "pdfappeditcontenttools_image.h"
#include "pdfappeditcontenttools_nodes.h"
#include "pdfappeditcontenttools_shapes.h"
#include "pdfappeditcontentview.h"
#include "pdfdeferreddeletion.h"

#include "pdfcms.h"
#include "pdfcomponentbuttons.h"
#include "pdfcomponentsections.h"
#include "pdfcontentcommands_shapes.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentshapes.h"
#include "pdfcontentundostack.h"
#include "pdfdocumentbuilder.h"
#include "pdffluentwidgets.h"

#include <QApplication>
#include <QCheckBox>
#include <QElapsedTimer>
#include <QImage>
#include <QKeyEvent>
#include <QLayout>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtTest>

#include <algorithm>
#include <iterator>
#include <memory>
#include <set>

using Context = pdf::PDFAppEditContentContext;
using Registry = pdf::PDFAppEditContentRegistry;
using NodeReference = pdf::PDFContentNodeReference;
using ToolIds = pdf::PDFAppEditContentToolIds;
using Options = pdf::PDFAppEditContentOptions;
using CardIds = pdf::PDFAppEditContentCardIds;

/// Helpers of the test
class ShapesTestHelper
{
public:
    ShapesTestHelper() = delete;

    using D = pdftest::ContentTestDocuments;

    static pdf::PDFDocumentPointer createDocument(const QByteArray& content)
    {
        pdf::PDFDocument document = D::createDocument(content, &D::createNoResources);
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(std::move(document)));
    }

    static void fillRegistry(Registry* registry)
    {
        pdf::PDFAppEditContentTools::registerParts(registry);
        pdf::PDFAppEditContentItems::registerParts(registry);
        pdf::PDFAppEditContentShapeTools::registerParts(registry);
        pdf::PDFAppEditContentNodeTools::registerParts(registry);
        pdf::PDFAppEditContentClipTools::registerParts(registry);
        pdf::PDFAppEditContentCardStack::registerParts(registry);
        pdf::PDFAppEditContentAppearanceCards::registerParts(registry);
        pdf::PDFAppEditContentGeometryCards::registerParts(registry);
        pdf::PDFAppEditContentPathCards::registerParts(registry);
    }

    /// The paths of the page container in the order of the content (any depth)
    static std::vector<NodeReference> getPaths(const Context* context)
    {
        std::vector<NodeReference> result;
        for (const pdf::PDFContentNodeReference& reference : D::findNodeReferences(context->getContainer(), pdf::PDFContentNodeKind::Path))
        {
            result.push_back(reference);
        }
        return result;
    }

    static const pdf::PDFContentNode::Data& getData(const Context* context, const NodeReference& node)
    {
        return context->getContainer()->getNode(node.node)->getData();
    }

    static bool isSame(qreal actual, qreal expected, qreal epsilon = 1e-6)
    {
        const bool result = qAbs(actual - expected) < epsilon;
        if (!result)
        {
            qWarning() << "value" << actual << "expected" << expected;
        }
        return result;
    }

    static bool isSame(const QRectF& actual, const QRectF& expected, qreal epsilon = 1e-6)
    {
        const bool result = qAbs(actual.left() - expected.left()) < epsilon && qAbs(actual.top() - expected.top()) < epsilon &&
                            qAbs(actual.width() - expected.width()) < epsilon && qAbs(actual.height() - expected.height()) < epsilon;
        if (!result)
        {
            qWarning() << "rectangle" << actual << "expected" << expected;
        }
        return result;
    }

    static bool isSame(const QPointF& actual, const QPointF& expected, qreal epsilon = 1e-6)
    {
        const bool result = qAbs(actual.x() - expected.x()) < epsilon && qAbs(actual.y() - expected.y()) < epsilon;
        if (!result)
        {
            qWarning() << "point" << actual << "expected" << expected;
        }
        return result;
    }

    /// The end points of the segments of a path (m, l, c; h has none)
    static std::vector<QPointF> getEndPoints(const pdf::PDFContentPath& path)
    {
        std::vector<QPointF> points;
        for (const pdf::PDFContentPath::Segment& segment : path.getSegments())
        {
            switch (segment.type)
            {
                case pdf::PDFContentPath::SegmentType::MoveTo:
                case pdf::PDFContentPath::SegmentType::LineTo:
                    points.push_back(segment.points[0]);
                    break;
                case pdf::PDFContentPath::SegmentType::CurveTo:
                    points.push_back(segment.points[2]);
                    break;
                case pdf::PDFContentPath::SegmentType::Close:
                    break;
            }
        }
        return points;
    }
};

/// A color management, in which the full black ink is a dark gray (as a profile of a press has it) and the other
/// DeviceCMYK colors are one color
class ShapesTestCms : public pdf::PDFCMSGeneric
{
public:
    virtual QColor getColorFromDeviceCMYK(const pdf::PDFColor& color, pdf::RenderingIntent intent, pdf::PDFRenderErrorReporter* reporter) const override
    {
        Q_UNUSED(intent);
        Q_UNUSED(reporter);
        return color[3] == 1.0f ? QColor(35, 31, 32) : QColor(10, 200, 30);
    }
};

/// A canvas and a card stack over a context of the test registry
class ShapesTestFixture
{
public:
    /// \param addParts More entries of the registry (before the context creates its tools)
    /// \param cms Color management of the session (may be nullptr: the generic one)
    explicit ShapesTestFixture(pdf::PDFDocumentPointer document, void (*addParts)(Registry*) = nullptr, pdf::PDFCMSPointer cms = pdf::PDFCMSPointer())
    {
        ShapesTestHelper::fillRegistry(&registry);
        if (addParts)
        {
            addParts(&registry);
        }
        context = new Context(std::move(document), std::move(cms), &registry, nullptr);
        window = new QWidget();
        QVBoxLayout* layout = new QVBoxLayout(window);
        canvas = new pdf::PDFAppEditContentCanvas(context, window);
        layout->addWidget(canvas, 1);
        window->resize(800, 800);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
    }

    ~ShapesTestFixture()
    {
        if (stack)
        {
            pdf::PDFDeferredDeletion::retire(stack.data());
        }
        pdf::PDFDeferredDeletion::retire(window.data());
        pdf::PDFDeferredDeletion::retire(context.data());
        pdf::PDFDeferredDeletion::flush();
    }

    /// Shows the page 0 at one pixel per point
    bool showPage()
    {
        QSignalSpy loaded(context.data(), &Context::containerChanged);
        context->setPage(0);
        if (!context->getContainer() && !loaded.wait(15000 * pdftest::AppDocumentFixture::getTimeoutFactor()))
        {
            return false;
        }
        QCoreApplication::processEvents();
        pdf::PDFAppEditContentView* view = canvas->getView();
        view->setZoom(72.0 / view->logicalDpiX());
        view->centerOn(QPointF(100.0, 100.0));
        view->setFocus();
        QCoreApplication::processEvents();
        return context->getContainer() && context->isEditingAllowed();
    }

    /// Creates the card stack (a widget of its own)
    void createStack()
    {
        stack = new pdf::PDFAppEditContentCardStack(context, nullptr);
        stack->resize(320, 900);
        stack->show();
        settle();
    }

    bool settle()
    {
        for (int i = 0; i < 20 && stack && stack->isRebuildScheduled(); ++i)
        {
            QCoreApplication::processEvents();
        }
        QCoreApplication::processEvents();
        QCoreApplication::processEvents();
        return !stack || !stack->isRebuildScheduled();
    }

    template<typename T>
    T* find(const char* objectName) const
    {
        return stack ? stack->findChild<T*>(QLatin1String(objectName)) : nullptr;
    }

    pdf::PDFAppEditContentView* view() const { return canvas->getView(); }
    pdf::PDFAppEditContentToolController* controller() const { return context->getToolController(); }
    pdf::PDFAppEditContentTool* tool() const { return controller()->getActiveTool(); }
    size_t undoCount() const { return context->getSession()->getUndoStack()->getCount(); }

    QPoint pixel(const QPointF& scenePoint) const { return view()->mapFromScene(scenePoint); }
    QPointF point(const QPoint& pixel) const { return view()->mapToScene(pixel); }

    void sendMouse(QEvent::Type type, const QPoint& position, Qt::MouseButton mouseButton, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QWidget* viewport = view()->viewport();
        QMouseEvent event(type, QPointF(position), viewport->mapToGlobal(QPointF(position)), mouseButton, buttons, modifiers);
        QApplication::sendEvent(viewport, &event);
    }

    void click(const QPoint& position, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        sendMouse(QEvent::MouseButtonPress, position, Qt::LeftButton, Qt::LeftButton, modifiers);
        sendMouse(QEvent::MouseButtonRelease, position, Qt::LeftButton, Qt::NoButton, modifiers);
        QCoreApplication::processEvents();
    }

    void drag(const QPoint& from, const QPoint& to, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        sendMouse(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton, modifiers);
        constexpr int steps = 5;
        for (int i = 1; i <= steps; ++i)
        {
            sendMouse(QEvent::MouseMove, from + (to - from) * i / steps, Qt::NoButton, Qt::LeftButton, modifiers);
        }
        sendMouse(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton, modifiers);
        QCoreApplication::processEvents();
    }

    void key(Qt::Key key)
    {
        QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
        controller()->keyPress(&press);
        QCoreApplication::processEvents();
    }

    /// A key through the view, as the user presses it: the commands of the application of the canvas (edit.delete of
    /// Delete), the tool, Tab of focusNextPrevChild; the queued commands run
    void viewKey(Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QTest::keyClick(view(), key, modifiers);
        QCoreApplication::processEvents();
        QCoreApplication::processEvents();
    }

    /// A double click by the view (press, release, double click, release)
    void doubleClick(const QPoint& position)
    {
        sendMouse(QEvent::MouseButtonPress, position, Qt::LeftButton, Qt::LeftButton);
        sendMouse(QEvent::MouseButtonRelease, position, Qt::LeftButton, Qt::NoButton);
        sendMouse(QEvent::MouseButtonDblClick, position, Qt::LeftButton, Qt::LeftButton);
        sendMouse(QEvent::MouseButtonRelease, position, Qt::LeftButton, Qt::NoButton);
        QCoreApplication::processEvents();
    }

    /// Starts the node tool on the path
    pdf::PDFAppEditContentNodeTool* startNodes(const NodeReference& path)
    {
        pdf::PDFAppEditContentToolRequest request;
        request.target = path;
        if (!controller()->activateTool(QString::fromLatin1(ToolIds::NODES), request))
        {
            return nullptr;
        }
        QCoreApplication::processEvents();
        return dynamic_cast<pdf::PDFAppEditContentNodeTool*>(tool());
    }

    Registry registry;
    QPointer<Context> context;
    QPointer<QWidget> window;
    pdf::PDFAppEditContentCanvas* canvas = nullptr;
    QPointer<pdf::PDFAppEditContentCardStack> stack;
};

class AppToolContentShapesTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();

    void entriesOfTheTools();
    void nextShapeAppearance();
    void rectangleByDrag();
    void shiftAndClickSizes();
    void multipleKeepsTheTool();
    void dotAndMarks();
    void dotSizes();
    void penDrawsThePathInTheDocument();
    void penClosesAndEscapeKeeps();
    void freehandSmoothsTheDrag();
    void nodePathModel();
    void nodeEditingByTheCanvas();
    void clippingToolMakesGroup();
    void clippingActions();
    void selectionCardShowsTheTool();
    void nodeCardEdits();
    void clippingCardStates();
    void cardsOfTheNextShape();
    void nextShapeSwatchesAndPercent();
    void nextShapeColorAsOnPage();
    void nextShapeEyedropperFirst();

    // Fixes of stage E3 (the review of the tools on the canvas)
    void nodeDeleteThroughTheView();
    void nodeToolCostIsLinear();
    void clickPlacesEveryShape();
    void dotOnRotatedPage();
    void nodeCardInTheShownSpace();
    void clippingToolWithoutSelection();
    void nodeEditsThatChangeNothing();
    void nodeModeEndsWithItsPath();
    void doubleClickOnNodeAddsNothing();
    void freehandTakesPixelSteps();
    void penUndoKeepsDrawing();
    void nodeKeys();
    void textsOfTheSelectedObjects();
    void snapTextsInTheTools();

    // The last fixes of stage E3 (the control review of the fixes)
    void nodeDeleteDuringDrag();
    void nodeTabLeavesTheNodes();
    void nodeModeEndsBySelectAll();
    void clippingToolTakesLines();
    void clippingToolClipBetweenObjects();
    void penCurveNodeByDrag();
    void penUndoRedoOfCurve();
    void penDoubleClickFinishes();
    void penPageChangeAndPreview();
    void nodeDragOfSelectedNodes();
    void nodeEscapeDuringDrag();
    void nextShapeCapJoinDash();
    void shapeToolSnaps();
};

/// The eyedropper of the test (the tool of P34): a mode, which records its argument
class ShapesEyedropperTool : public pdf::PDFAppEditContentTool
{
public:
    using pdf::PDFAppEditContentTool::PDFAppEditContentTool;

    virtual void activate(const pdf::PDFAppEditContentToolRequest& request) override { argument = request.argument.toString(); }

    static QString argument;
};

QString ShapesEyedropperTool::argument;

class ShapesEyedropperEntry : public pdf::PDFAppEditContentToolEntry
{
public:
    virtual QString getId() const override { return QString::fromLatin1(ToolIds::EYEDROPPER); }
    virtual Place getPlace() const override { return Place::Mode; }
    virtual int getOrder() const override { return 900; }
    virtual QString getTitle() const override { return QStringLiteral("Eyedropper"); }
    virtual std::unique_ptr<pdf::PDFAppEditContentTool> createTool(Context* context) const override { return std::make_unique<ShapesEyedropperTool>(context); }

    static void addTo(Registry* registry) { registry->addTool(std::make_unique<ShapesEyedropperEntry>()); }
};

void AppToolContentShapesTest::initTestCase()
{
    qRegisterMetaType<pdf::PDFAppEditContentNoticeRequest>();
    qRegisterMetaType<pdf::PDFContentNodeReference>();
}

void AppToolContentShapesTest::entriesOfTheTools()
{
    // The menu Shape (the frame -menus-shape): nine rows in the order of the frame, the keys R, E, L; Pen N, Freehand F,
    // Clipping Path C on the toolbar (Select 100, Text 200, Image 300, Shape 400, Pen 500, Freehand 600, Clipping Path
    // 700); the nodes a mode, the editor of a path
    Registry registry;
    ShapesTestHelper::fillRegistry(&registry);
    const std::vector<const pdf::PDFAppEditContentToolEntry*> shapes = registry.getTools(pdf::PDFAppEditContentToolEntry::Place::ShapeMenu);
    QStringList ids;
    for (const pdf::PDFAppEditContentToolEntry* entry : shapes)
    {
        ids << entry->getId();
    }
    QCOMPARE(ids, QStringList({ ToolIds::SHAPE_RECTANGLE, ToolIds::SHAPE_ROUNDED_RECTANGLE, ToolIds::SHAPE_ELLIPSE, ToolIds::SHAPE_LINE, ToolIds::SHAPE_HORIZONTAL_LINE,
                                ToolIds::SHAPE_VERTICAL_LINE, ToolIds::SHAPE_DOT, ToolIds::SHAPE_CHECK_MARK, ToolIds::SHAPE_CROSS_MARK }));
    QCOMPARE(shapes[0]->getTitle(), QStringLiteral("Rectangle"));
    QCOMPARE(shapes[0]->getKey(), QKeySequence(Qt::Key_R));
    QCOMPARE(shapes[2]->getKey(), QKeySequence(Qt::Key_E));
    QCOMPARE(shapes[3]->getKey(), QKeySequence(Qt::Key_L));
    QVERIFY(shapes[1]->getKey().isEmpty());
    QCOMPARE(shapes[6]->getTitle(), QStringLiteral("Dot"));
    QCOMPARE(shapes[7]->getIconName(), QStringLiteral("mark-accept"));

    QCOMPARE(registry.findTool(QString::fromLatin1(ToolIds::PEN))->getKey(), QKeySequence(Qt::Key_N));
    QCOMPARE(registry.findTool(QString::fromLatin1(ToolIds::PEN))->getOrder(), 500);
    QCOMPARE(registry.findTool(QString::fromLatin1(ToolIds::FREEHAND))->getKey(), QKeySequence(Qt::Key_F));
    QCOMPARE(registry.findTool(QString::fromLatin1(ToolIds::CLIPPING_PATH))->getKey(), QKeySequence(Qt::Key_C));
    QCOMPARE(registry.findTool(QString::fromLatin1(ToolIds::CLIPPING_PATH))->getTitle(), QStringLiteral("Clipping Path"));
    QCOMPARE(registry.findTool(QString::fromLatin1(ToolIds::NODES))->getPlace(), pdf::PDFAppEditContentToolEntry::Place::Mode);

    // The cards of the modes (coordinator 2026-12-01): a creation tool Selection, Fill and stroke, Transparency, Arrange
    const QStringList creation({ CardIds::SELECTION, CardIds::FILL_AND_STROKE, CardIds::TRANSPARENCY, CardIds::ARRANGE });
    QCOMPARE(shapes[0]->getCardIds(nullptr), creation);
    QCOMPARE(registry.findTool(QString::fromLatin1(ToolIds::PEN))->getCardIds(nullptr), creation);
    QCOMPARE(registry.findTool(QString::fromLatin1(ToolIds::FREEHAND))->getCardIds(nullptr), creation);
    QCOMPARE(registry.findTool(QString::fromLatin1(ToolIds::CLIPPING_PATH))->getCardIds(nullptr), QStringList({ CardIds::SELECTION, CardIds::CLIPPING, CardIds::ARRANGE }));
}

void AppToolContentShapesTest::nextShapeAppearance()
{
    // The defaults of the options (pdfappeditcontentcontext.h): stroked by DeviceCMYK 0 0 0 1, not filled, 1 pt, butt,
    // miter, 10, solid
    ShapesTestFixture fixture(ShapesTestHelper::createDocument(""));
    pdf::PDFContentShapeAppearance appearance = pdf::PDFAppEditContentShapeTools::getNextShapeAppearance(fixture.context);
    QVERIFY(!appearance.fillColor);
    QVERIFY(appearance.strokeColor);
    QCOMPARE(appearance.strokeColor->deviceSpace, QByteArray("DeviceCMYK"));
    QCOMPARE(appearance.strokeColor->components, std::vector<pdf::PDFReal>({ 0.0, 0.0, 0.0, 1.0 }));
    QCOMPARE(appearance.lineWidth, 1.0);
    QCOMPARE(appearance.lineCap, pdf::PDFInteger(0));
    QCOMPARE(appearance.miterLimit, 10.0);
    QVERIFY(appearance.dash.getDashArray().empty());

    // Set: a red fill, a dash, a width over the limit (clamped to 1000), an unreadable stroke color (no stroke)
    pdf::PDFAppEditContentOptions* options = fixture.context->getOptions();
    options->setValue(QString::fromLatin1(Options::NEXT_SHAPE_FILL), true);
    options->setValue(QString::fromLatin1(Options::NEXT_SHAPE_FILL_COLOR), QStringLiteral("{\"space\":\"DeviceRGB\",\"values\":[1,0,0]}"));
    options->setValue(QString::fromLatin1(Options::NEXT_SHAPE_STROKE_COLOR), QStringLiteral("not json"));
    options->setValue(QString::fromLatin1(Options::NEXT_SHAPE_DASH), QStringLiteral("3 2"));
    options->setValue(QString::fromLatin1(Options::NEXT_SHAPE_LINE_WIDTH), 5000.0);
    options->setValue(QString::fromLatin1(Options::NEXT_SHAPE_LINE_JOIN), 2);
    appearance = pdf::PDFAppEditContentShapeTools::getNextShapeAppearance(fixture.context);
    QVERIFY(appearance.fillColor && appearance.fillColor->deviceSpace == "DeviceRGB");
    QCOMPARE(appearance.fillColor->components, std::vector<pdf::PDFReal>({ 1.0, 0.0, 0.0 }));
    QVERIFY(!appearance.strokeColor);
    QCOMPARE(appearance.dash.getDashArray(), std::vector<pdf::PDFReal>({ 3.0, 2.0 }));
    QCOMPARE(appearance.lineWidth, 1000.0);
    QCOMPARE(appearance.lineJoin, pdf::PDFInteger(2));

    // A dash of zeros is no dash (ISO 32000-2, 8.4.3.6): the solid line
    options->setValue(QString::fromLatin1(Options::NEXT_SHAPE_DASH), QStringLiteral("0 0"));
    QVERIFY(pdf::PDFAppEditContentShapeTools::getNextShapeAppearance(fixture.context).dash.getDashArray().empty());
    QCOMPARE(pdf::PDFAppEditContentShapeTools::formatSize(QSizeF(131.4, 38.6)), QStringLiteral("131 × 39 pt"));
}

void AppToolContentShapesTest::rectangleByDrag()
{
    // A drag of the tool Rectangle: one AddPath at the release - the rectangle of the drag (re, normalized) at the end of
    // the page, stroked by the next shape; Select is the tool again; the shape is the last one used
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("0 0 5 5 re f"));
    QVERIFY(fixture.showPage());
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::SHAPE_RECTANGLE)));
    QCOMPARE(fixture.context->getOptions()->getValue(QString::fromLatin1(Options::LAST_SHAPE)).toString(), QString::fromLatin1(ToolIds::SHAPE_RECTANGLE));
    QCOMPARE(fixture.tool()->getStatusText(), QStringLiteral("Shape: pick a shape, then drag on the page · Shift keeps the proportions"));

    const QPoint from = fixture.pixel(QPointF(20, 150));
    const QPoint to = fixture.pixel(QPointF(80, 120));
    const QRectF expected = QRectF(fixture.point(from), fixture.point(to)).normalized();
    fixture.drag(from, to);

    QCOMPARE(fixture.undoCount(), size_t(1));
    const std::vector<NodeReference> paths = ShapesTestHelper::getPaths(fixture.context);
    QCOMPARE(paths.size(), size_t(2));
    const pdf::PDFContentNode::Data& data = ShapesTestHelper::getData(fixture.context, paths[1]);
    QRectF rectangle;
    QVERIFY(data.path.isRectangle(&rectangle));
    QVERIFY(ShapesTestHelper::isSame(rectangle, expected));
    QVERIFY(data.paint.stroke && !data.paint.fill);
    QCOMPARE(data.override->properties.at(pdf::PDFContentStateProperty::StrokeColor).color.components, std::vector<pdf::PDFReal>({ 0.0, 0.0, 0.0, 1.0 }));
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::SELECT));
}

void AppToolContentShapesTest::shiftAndClickSizes()
{
    // Ellipse with Shift: a circle of the larger side in the direction of the drag; a click: the default size 72 pt with
    // the upper left corner at the point
    ShapesTestFixture fixture(ShapesTestHelper::createDocument(""));
    QVERIFY(fixture.showPage());
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::SHAPE_ELLIPSE)));
    const QPoint from = fixture.pixel(QPointF(20, 150));
    const QPoint to = fixture.pixel(QPointF(80, 130));
    const QPointF start = fixture.point(from);
    const QPointF end = fixture.point(to);
    const qreal side = qMax(qAbs(end.x() - start.x()), qAbs(end.y() - start.y()));
    fixture.drag(from, to, Qt::ShiftModifier);
    const std::vector<NodeReference> paths = ShapesTestHelper::getPaths(fixture.context);
    QCOMPARE(paths.size(), size_t(1));
    QVERIFY(ShapesTestHelper::isSame(ShapesTestHelper::getData(fixture.context, paths[0]).path.getBoundingBox(), QRectF(start.x(), start.y() - side, side, side), 1e-6));

    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::SHAPE_RECTANGLE)));
    const QPoint at = fixture.pixel(QPointF(100, 100));
    fixture.click(at);
    const std::vector<NodeReference> after = ShapesTestHelper::getPaths(fixture.context);
    QCOMPARE(after.size(), size_t(2));
    QRectF rectangle;
    QVERIFY(ShapesTestHelper::getData(fixture.context, after[1]).path.isRectangle(&rectangle));
    const QPointF point = fixture.point(at);
    QVERIFY(ShapesTestHelper::isSame(rectangle, QRectF(point.x(), point.y() - 72.0, 72.0, 72.0)));
}

void AppToolContentShapesTest::multipleKeepsTheTool()
{
    // Multiple: the tool stays; a click places the size of the last drawn shape (the frame -multiple and its status)
    ShapesTestFixture fixture(ShapesTestHelper::createDocument(""));
    QVERIFY(fixture.showPage());
    fixture.controller()->setMultiple(true);
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::SHAPE_RECTANGLE)));
    const QPoint from = fixture.pixel(QPointF(20, 150));
    const QPoint to = fixture.pixel(QPointF(80, 120));
    const QSizeF size = QRectF(fixture.point(from), fixture.point(to)).normalized().size();
    fixture.drag(from, to);
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::SHAPE_RECTANGLE));
    QCOMPARE(fixture.tool()->getStatusText(), QStringLiteral("Multiple: a click places a %1 rectangle · Shift+click draws a new size · the tool stays active")
                                                  .arg(pdf::PDFAppEditContentShapeTools::formatSize(size)));

    fixture.click(fixture.pixel(QPointF(120, 60)));
    const std::vector<NodeReference> paths = ShapesTestHelper::getPaths(fixture.context);
    QCOMPARE(paths.size(), size_t(2));
    QCOMPARE(fixture.undoCount(), size_t(2));
    QRectF second;
    QVERIFY(ShapesTestHelper::getData(fixture.context, paths[1]).path.isRectangle(&second));
    QVERIFY(ShapesTestHelper::isSame(second.width(), size.width()));
    QVERIFY(ShapesTestHelper::isSame(second.height(), size.height()));
    fixture.controller()->setMultiple(false);
}

void AppToolContentShapesTest::dotAndMarks()
{
    // A dot: a click, a filled circle in the stroke color; the line width 4 pt is below DEFAULT_DOT_DIAMETER, so the
    // diameter is 8 pt (it was the line width, 4 pt, before the owner's finding of 2026-12-04: "almost one pixel").
    // A check mark and a cross mark: filled in the stroke color, not stroked, even with the fill of the next shape on
    // and in another color (they were stroked only, open polylines of 3 / 4 points, before the same finding)
    ShapesTestFixture fixture(ShapesTestHelper::createDocument(""));
    QVERIFY(fixture.showPage());
    fixture.context->getOptions()->setValue(QString::fromLatin1(Options::NEXT_SHAPE_LINE_WIDTH), 4.0);
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::SHAPE_DOT)));
    const QPoint at = fixture.pixel(QPointF(50, 50));
    const QPointF center = fixture.point(at);
    fixture.click(at);
    std::vector<NodeReference> paths = ShapesTestHelper::getPaths(fixture.context);
    QCOMPARE(paths.size(), size_t(1));
    const pdf::PDFContentNode::Data& dot = ShapesTestHelper::getData(fixture.context, paths[0]);
    QVERIFY(dot.paint.fill && !dot.paint.stroke);
    QVERIFY(ShapesTestHelper::isSame(dot.path.getBoundingBox(), QRectF(center.x() - 4.0, center.y() - 4.0, 8.0, 8.0)));
    QCOMPARE(dot.override->properties.at(pdf::PDFContentStateProperty::FillColor).color.components, std::vector<pdf::PDFReal>({ 0.0, 0.0, 0.0, 1.0 }));

    fixture.context->getOptions()->setValue(QString::fromLatin1(Options::NEXT_SHAPE_FILL), true);
    fixture.context->getOptions()->setValue(QString::fromLatin1(Options::NEXT_SHAPE_FILL_COLOR), QStringLiteral("{\"space\":\"DeviceRGB\",\"values\":[1,0,0]}"));
    fixture.context->getOptions()->setValue(QString::fromLatin1(Options::NEXT_SHAPE_STROKE_COLOR), QStringLiteral("{\"space\":\"DeviceRGB\",\"values\":[0,0,1]}"));
    const char* marks[] = { ToolIds::SHAPE_CHECK_MARK, ToolIds::SHAPE_CROSS_MARK };
    const size_t segmentCounts[] = { 12, 17 };
    for (size_t i = 0; i < std::size(marks); ++i)
    {
        QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(marks[i])));
        const QPoint from = fixture.pixel(QPointF(100, 100 + 60 * i));
        const QPoint to = fixture.pixel(QPointF(150, 60 + 60 * i));
        const QRectF box = QRectF(fixture.point(from), fixture.point(to)).normalized();
        fixture.drag(from, to);
        paths = ShapesTestHelper::getPaths(fixture.context);
        QCOMPARE(paths.size(), size_t(2 + i));
        const pdf::PDFContentNode::Data& mark = ShapesTestHelper::getData(fixture.context, paths.back());
        QVERIFY2(mark.paint.fill && !mark.paint.stroke && !mark.paint.fillEvenOdd, marks[i]);
        QVERIFY2(!mark.override->properties.contains(pdf::PDFContentStateProperty::StrokeColor), marks[i]);
        const pdf::PDFContentColorValue& fill = mark.override->properties.at(pdf::PDFContentStateProperty::FillColor).color;
        QCOMPARE(fill.deviceSpace, QByteArray("DeviceRGB"));
        QCOMPARE(fill.components, std::vector<pdf::PDFReal>({ 0.0, 0.0, 1.0 }));

        // One closed outline of the contract in the dragged box
        const std::vector<pdf::PDFContentPath::Segment>& segments = mark.path.getSegments();
        QCOMPARE(segments.size(), segmentCounts[i]);
        QVERIFY(segments.front().type == pdf::PDFContentPath::SegmentType::MoveTo && segments.back().type == pdf::PDFContentPath::SegmentType::Close);
        QCOMPARE(std::count_if(segments.cbegin(), segments.cend(), [](const pdf::PDFContentPath::Segment& segment) { return segment.type == pdf::PDFContentPath::SegmentType::MoveTo; }), 1);
        QVERIFY2(box.adjusted(-1e-6, -1e-6, 1e-6, 1e-6).contains(mark.path.getBoundingBox()), marks[i]);
    }

    // Without a stroke of the next shape a mark has no paint, as a dot: nothing is placed (AddPath refuses a path
    // without a fill and a stroke)
    fixture.context->getOptions()->setValue(QString::fromLatin1(Options::NEXT_SHAPE_STROKE), false);
    const size_t undo = fixture.undoCount();
    for (const char* id : { ToolIds::SHAPE_CHECK_MARK, ToolIds::SHAPE_DOT })
    {
        QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(id)));
        fixture.drag(fixture.pixel(QPointF(30, 180)), fixture.pixel(QPointF(70, 150)));
        QCOMPARE(fixture.undoCount(), undo);
        QCOMPARE(ShapesTestHelper::getPaths(fixture.context).size(), size_t(3));
    }
}

void AppToolContentShapesTest::dotSizes()
{
    // The coordinator's rule of 2026-12-04 (pdfappeditcontenttools_shapes.h): a click places a dot of the diameter
    // max(DEFAULT_DOT_DIAMETER = 8 pt, the line width of the next shape), centered at the point; a drag places the circle
    // inscribed in the square Ellipse draws of the same drag with Shift (the larger side, anchored at the press point);
    // a drag shorter than the drag distance is a click; the size is in points of the page at every zoom and on a page
    // turned by /Rotate
    QCOMPARE(pdf::PDFAppEditContentShapeTools::DEFAULT_DOT_DIAMETER, 8.0);
    ShapesTestFixture fixture(ShapesTestHelper::createDocument(""));
    QVERIFY(fixture.showPage());
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::SHAPE_DOT)));
    QCOMPARE(fixture.tool()->getStatusText(), QStringLiteral("Dot: click on the page to place a dot · drag to give it a size"));
    const auto lastDot = [&fixture]() { return ShapesTestHelper::getData(fixture.context, ShapesTestHelper::getPaths(fixture.context).back()).path; };
    // A placed dot ends the gesture (Select is the tool again): the tool is chosen before every gesture
    const auto activate = [&fixture]() { return fixture.controller()->activateTool(QString::fromLatin1(ToolIds::SHAPE_DOT)); };
    const auto isCircle = [](const pdf::PDFContentPath& path, const QPointF& center, qreal diameter)
    {
        // The ellipse of the contract: four curves, the box of the circle (the control points lie on it)
        return path.getSegments().size() == 6 && ShapesTestHelper::isSame(path.getBoundingBox(), QRectF(center.x() - diameter * 0.5, center.y() - diameter * 0.5, diameter, diameter), 1e-6);
    };

    // The default appearance (1 pt): 8 pt
    QPoint at = fixture.pixel(QPointF(40, 40));
    fixture.click(at);
    QVERIFY(isCircle(lastDot(), fixture.point(at), 8.0));

    // A large line width: the line width
    fixture.context->getOptions()->setValue(QString::fromLatin1(Options::NEXT_SHAPE_LINE_WIDTH), 12.5);
    at = fixture.pixel(QPointF(80, 40));
    QVERIFY(activate());
    fixture.click(at);
    QVERIFY(isCircle(lastDot(), fixture.point(at), 12.5));

    // A drag: from (100, 150) by (+30, -20) in the page (y up) - the square of the side 30 from the press point in the
    // direction of the drag, (100, 120) - (130, 150): the circle of the diameter 30 around (115, 135)
    QPoint from = fixture.pixel(QPointF(100, 150));
    QPoint to = fixture.pixel(QPointF(130, 130));
    QPointF start = fixture.point(from);
    QPointF end = fixture.point(to);
    qreal side = qMax(qAbs(end.x() - start.x()), qAbs(end.y() - start.y()));
    QVERIFY(activate());
    fixture.drag(from, to);
    QVERIFY(isCircle(lastDot(), QPointF(start.x() + side * 0.5, start.y() - side * 0.5), side));
    QVERIFY(ShapesTestHelper::isSame(side, 30.0, 1.0));

    // A drag shorter than the drag distance: a click (12.5 pt at the press point)
    const int count = int(ShapesTestHelper::getPaths(fixture.context).size());
    from = fixture.pixel(QPointF(60, 100));
    QVERIFY(activate());
    fixture.drag(from, from + QPoint(1, 0));
    QCOMPARE(int(ShapesTestHelper::getPaths(fixture.context).size()), count + 1);
    QVERIFY(isCircle(lastDot(), fixture.point(from), 12.5));

    // At 200 % the same click places the same 12.5 pt (the size is no number of pixels)
    pdf::PDFAppEditContentView* view = fixture.view();
    view->setZoom(view->getZoom() * 2.0);
    QCoreApplication::processEvents();
    at = fixture.pixel(QPointF(150, 60));
    QVERIFY(activate());
    fixture.click(at);
    QVERIFY(isCircle(lastDot(), fixture.point(at), 12.5));
}

void AppToolContentShapesTest::penDrawsThePathInTheDocument()
{
    // The owner's decision of 2026-12-01: the first click is a state of the tool; the second adds the path (AddPath),
    // each further node is one EditPath; Backspace removes the last node; Enter ends the drawing
    ShapesTestFixture fixture(ShapesTestHelper::createDocument(""));
    QVERIFY(fixture.showPage());
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::PEN)));
    const QPoint a = fixture.pixel(QPointF(20, 20));
    const QPoint b = fixture.pixel(QPointF(80, 20));
    const QPoint c = fixture.pixel(QPointF(80, 80));

    fixture.click(a);
    QCOMPARE(fixture.undoCount(), size_t(0));
    QVERIFY(ShapesTestHelper::getPaths(fixture.context).empty());
    QCOMPARE(fixture.tool()->getSelectionInfo().title, QStringLiteral("New path"));
    QCOMPARE(fixture.tool()->getSelectionInfo().subtitle, QStringLiteral("1 node(s)"));
    QCOMPARE(fixture.tool()->getSelectionInfo().note, QStringLiteral("Enter or a double-click finishes the path; a click on the first node closes it."));

    fixture.click(b);
    QCOMPARE(fixture.undoCount(), size_t(1));
    std::vector<NodeReference> paths = ShapesTestHelper::getPaths(fixture.context);
    QCOMPARE(paths.size(), size_t(1));
    QCOMPARE(ShapesTestHelper::getEndPoints(ShapesTestHelper::getData(fixture.context, paths[0]).path), std::vector<QPointF>({ fixture.point(a), fixture.point(b) }));

    fixture.click(c);
    QCOMPARE(fixture.undoCount(), size_t(2));
    QCOMPARE(ShapesTestHelper::getEndPoints(ShapesTestHelper::getData(fixture.context, paths[0]).path), std::vector<QPointF>({ fixture.point(a), fixture.point(b), fixture.point(c) }));
    QCOMPARE(fixture.tool()->getSelectionInfo().subtitle, QStringLiteral("3 node(s)"));

    fixture.key(Qt::Key_Backspace);
    QCOMPARE(fixture.undoCount(), size_t(3));
    QCOMPARE(ShapesTestHelper::getEndPoints(ShapesTestHelper::getData(fixture.context, paths[0]).path), std::vector<QPointF>({ fixture.point(a), fixture.point(b) }));

    fixture.key(Qt::Key_Return);
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::SELECT));
    QCOMPARE(ShapesTestHelper::getPaths(fixture.context).size(), size_t(1));

    // Undo removes it node by node
    QVERIFY(fixture.context->getSession()->undo().has_value());
    QCOMPARE(ShapesTestHelper::getEndPoints(ShapesTestHelper::getData(fixture.context, paths[0]).path).size(), size_t(3));
}

void AppToolContentShapesTest::penClosesAndEscapeKeeps()
{
    // A click on the first node closes the path (h) and ends the drawing; Esc ends it and keeps the path
    ShapesTestFixture fixture(ShapesTestHelper::createDocument(""));
    QVERIFY(fixture.showPage());
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::PEN)));
    fixture.click(fixture.pixel(QPointF(20, 20)));
    fixture.click(fixture.pixel(QPointF(80, 20)));
    fixture.click(fixture.pixel(QPointF(80, 80)));
    fixture.click(fixture.pixel(QPointF(20, 20)));
    std::vector<NodeReference> paths = ShapesTestHelper::getPaths(fixture.context);
    QCOMPARE(paths.size(), size_t(1));
    const pdf::PDFContentPath& closed = ShapesTestHelper::getData(fixture.context, paths[0]).path;
    QCOMPARE(closed.getSegments().back().type, pdf::PDFContentPath::SegmentType::Close);
    QCOMPARE(ShapesTestHelper::getEndPoints(closed).size(), size_t(3));
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::SELECT));

    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::PEN)));
    fixture.click(fixture.pixel(QPointF(100, 100)));
    fixture.click(fixture.pixel(QPointF(150, 100)));
    QVERIFY(fixture.controller()->cancel());
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::PEN));
    QCOMPARE(ShapesTestHelper::getPaths(fixture.context).size(), size_t(2));
    QVERIFY(fixture.tool()->getSelectionInfo().subtitle.isEmpty());
}

void AppToolContentShapesTest::freehandSmoothsTheDrag()
{
    // A straight drag: the collinear points become m P0, l Pn (PDFContentShapes::createFreehand)
    ShapesTestFixture fixture(ShapesTestHelper::createDocument(""));
    QVERIFY(fixture.showPage());
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::FREEHAND)));
    QCOMPARE(fixture.tool()->getSelectionInfo().title, QStringLiteral("New freehand curve"));
    const QPoint from = fixture.pixel(QPointF(20, 100));
    const QPoint to = fixture.pixel(QPointF(120, 100));
    fixture.drag(from, to);
    const std::vector<NodeReference> paths = ShapesTestHelper::getPaths(fixture.context);
    QCOMPARE(paths.size(), size_t(1));
    const pdf::PDFContentNode::Data& data = ShapesTestHelper::getData(fixture.context, paths[0]);
    QCOMPARE(ShapesTestHelper::getEndPoints(data.path), std::vector<QPointF>({ fixture.point(from), fixture.point(to) }));
    QVERIFY(data.paint.stroke && !data.paint.fill);
}

void AppToolContentShapesTest::nodePathModel()
{
    using NodePath = pdf::PDFAppEditContentNodePath;

    // A rectangle of re: four corner nodes, closed; back as m, three l, h
    pdf::PDFContentPath rectangle;
    rectangle.addRectangle(QRectF(0, 0, 10, 20));
    NodePath nodes = NodePath::fromPath(rectangle);
    QCOMPARE(nodes.getNodeCount(), size_t(4));
    QVERIFY(nodes.isClosed(0));
    QVERIFY(!nodes.getNode(1)->isSmooth());
    QCOMPARE(ShapesTestHelper::getEndPoints(nodes.toPath()), std::vector<QPointF>({ QPointF(0, 0), QPointF(10, 0), QPointF(10, 20), QPointF(0, 20) }));
    QCOMPARE(nodes.toPath().getSegments().back().type, pdf::PDFContentPath::SegmentType::Close);

    // An ellipse: its fifth end point is the first one again - four smooth nodes; the path round trip is the same
    const pdf::PDFContentPath ellipse = pdf::PDFContentShapes::createEllipse(QRectF(0, 0, 200, 100));
    nodes = NodePath::fromPath(ellipse);
    QCOMPARE(nodes.getNodeCount(), size_t(4));
    QVERIFY(nodes.getNode(0)->isSmooth());
    const pdf::PDFContentPath back = nodes.toPath();
    QCOMPARE(back.getSegments().size(), ellipse.getSegments().size());
    for (size_t i = 0; i < back.getSegments().size(); ++i)
    {
        QCOMPARE(back.getSegments()[i].type, ellipse.getSegments()[i].type);
        QCOMPARE(back.getSegments()[i].points[2], ellipse.getSegments()[i].points[2]);
    }

    // A node in the middle of a line; in the middle of a curve by de Casteljau: the curve (0,0) (0,10) (10,10) (10,0) at
    // t = 0.5 is the point (5, 7.5), the halves have the control points (0,5) (2.5,7.5) | (7.5,7.5) (10,5)
    pdf::PDFContentPath line;
    line.moveTo(QPointF(0, 0));
    line.lineTo(QPointF(10, 0));
    NodePath lineNodes = NodePath::fromPath(line);
    QVERIFY(lineNodes.insertNode(0));
    QCOMPARE(lineNodes.getNode(1)->point, QPointF(5, 0));
    QVERIFY(!lineNodes.insertNode(2));

    pdf::PDFContentPath curve;
    curve.moveTo(QPointF(0, 0));
    curve.curveTo(QPointF(0, 10), QPointF(10, 10), QPointF(10, 0));
    NodePath curveNodes = NodePath::fromPath(curve);
    QVERIFY(curveNodes.insertNode(0, 0.5));
    QCOMPARE(curveNodes.getNode(1)->point, QPointF(5, 7.5));
    QCOMPARE(curveNodes.getNode(0)->out, QPointF(0, 5));
    QCOMPARE(curveNodes.getNode(1)->in, QPointF(2.5, 7.5));
    QCOMPARE(curveNodes.getNode(1)->out, QPointF(7.5, 7.5));
    QCOMPARE(curveNodes.getNode(2)->in, QPointF(10, 5));

    // Smooth: the control points along the chord of the neighbors, a sixth of it; corner: back to the point
    pdf::PDFContentPath bend;
    bend.moveTo(QPointF(0, 0));
    bend.lineTo(QPointF(6, 6));
    bend.lineTo(QPointF(12, 0));
    NodePath bendNodes = NodePath::fromPath(bend);
    bendNodes.setSmooth(1);
    QCOMPARE(bendNodes.getNode(1)->in, QPointF(4, 6));
    QCOMPARE(bendNodes.getNode(1)->out, QPointF(8, 6));
    bendNodes.setCorner(1);
    QVERIFY(!bendNodes.getNode(1)->isSmooth());

    // A subpath keeps two nodes at least
    QVERIFY(bendNodes.removeNode(1));
    QVERIFY(!bendNodes.removeNode(1));

    // The segment near a point: the line (0, 0) - (12, 0) at x = 3 is t = 0.25 of the segment of the node 0
    const std::optional<std::pair<size_t, qreal>> segment = bendNodes.findSegment(QPointF(3, 0.5), 1.0);
    QVERIFY(segment);
    QCOMPARE(segment->first, size_t(0));
    QVERIFY(ShapesTestHelper::isSame(segment->second, 0.25));
}

void AppToolContentShapesTest::nodeEditingByTheCanvas()
{
    // The tool of the nodes on "20 20 m 80 20 l 80 80 l S": the second node dragged by (dx, dy) - one EditPath; the
    // texts of the frame -path-nodes; Delete removes the selected node; Esc ends the mode
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("20 20 m 80 20 l 80 80 l S"));
    QVERIFY(fixture.showPage());
    const NodeReference path = ShapesTestHelper::getPaths(fixture.context).front();
    pdf::PDFAppEditContentToolRequest request;
    request.target = path;
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::NODES), request));
    QCOMPARE(fixture.controller()->getModeLabel(), QStringLiteral("Editing nodes"));
    pdf::PDFAppEditContentNodeTool* tool = dynamic_cast<pdf::PDFAppEditContentNodeTool*>(fixture.tool());
    QVERIFY(tool);
    QCOMPARE(tool->getNodePath().getNodeCount(), size_t(3));

    const QPoint node = fixture.pixel(QPointF(80, 20));
    const QPoint to = node + QPoint(10, -20);
    const QPointF delta = fixture.point(to) - fixture.point(node);
    fixture.drag(node, to);
    QCOMPARE(fixture.undoCount(), size_t(1));
    QCOMPARE(tool->getCurrentNode(), 1);
    QVERIFY(ShapesTestHelper::isSame(ShapesTestHelper::getEndPoints(ShapesTestHelper::getData(fixture.context, path).path)[1], QPointF(80, 20) + delta, 1e-4));
    QCOMPARE(tool->getSelectionInfo().title, QStringLiteral("Path · editing nodes"));
    QCOMPARE(tool->getSelectionInfo().subtitle, QStringLiteral("3 node(s) · open · node 2 selected"));
    QCOMPARE(tool->getStatusText(), QStringLiteral("Node 2 of 3 · drag the node or its handles · Shift+click adds nodes to the selection · Esc finishes"));

    fixture.key(Qt::Key_Delete);
    QCOMPARE(fixture.undoCount(), size_t(2));
    QCOMPARE(ShapesTestHelper::getEndPoints(ShapesTestHelper::getData(fixture.context, path).path), std::vector<QPointF>({ QPointF(20, 20), QPointF(80, 80) }));

    // Undo reads the nodes again
    QVERIFY(fixture.context->getSession()->undo().has_value());
    QCoreApplication::processEvents();
    QCOMPARE(tool->getNodePath().getNodeCount(), size_t(3));

    QVERIFY(!fixture.controller()->getActiveTool()->cancel());
}

void AppToolContentShapesTest::clippingToolMakesGroup()
{
    // The tool Clipping Path over the selected path: a rectangle dragged around it makes the clipping group; with the
    // rule Even-odd its clip is W*
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("10 10 50 50 re f 100 100 20 20 re f"));
    QVERIFY(fixture.showPage());
    const std::vector<NodeReference> paths = ShapesTestHelper::getPaths(fixture.context);
    fixture.context->getSelection()->setNode(paths[0]);
    fixture.context->getOptions()->setValue(QString::fromLatin1(Options::CLIPPING_EVEN_ODD), true);
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::CLIPPING_PATH)));
    QCOMPARE(fixture.tool()->getSelectionInfo().title, QStringLiteral("New clipping path"));
    // One clipped object is named by its kind (the frame -clip-draw: "Ellipse · clips Form XObject “Revenue chart”"; the
    // count was shown for one object too before the fixes of stage E3)
    QCOMPARE(fixture.tool()->getSelectionInfo().subtitle, QStringLiteral("Rectangle · clips Path"));
    fixture.drag(fixture.pixel(QPointF(20, 40)), fixture.pixel(QPointF(50, 20)));

    QCOMPARE(fixture.undoCount(), size_t(1));
    const std::vector<NodeReference> groups = pdftest::ContentTestDocuments::findNodeReferences(fixture.context->getContainer(), pdf::PDFContentNodeKind::Group);
    QCOMPARE(groups.size(), size_t(1));
    const pdf::PDFContentNodeId clip = pdf::PDFContentShapeCommands::getClippingPath(*fixture.context->getContainer(), groups.front().node);
    QVERIFY(clip.isValid());
    QCOMPARE(fixture.context->getContainer()->getNode(clip)->getData().paint.clip, pdf::PDFContentPathPaint::Clip::EvenOdd);
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::SELECT));
}

void AppToolContentShapesTest::clippingActions()
{
    // Make Clipping Group with the key object (the last selected) as the clip; Edit Clipping Path starts the nodes on
    // the clip (the mode of the frame -clip-edit, its cards); Release dissolves the group
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("10 10 50 50 re f 20 20 10 10 re f"));
    QVERIFY(fixture.showPage());
    const std::vector<NodeReference> paths = ShapesTestHelper::getPaths(fixture.context);
    fixture.context->getSelection()->setNodes({ paths[0], paths[1] });
    QCOMPARE(fixture.context->getSelection()->getKeyNode(), paths[1]);
    QVERIFY(fixture.context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::MAKE_CLIPPING_GROUP)));
    QCoreApplication::processEvents();
    QCOMPARE(fixture.undoCount(), size_t(1));
    const std::vector<NodeReference> groups = pdftest::ContentTestDocuments::findNodeReferences(fixture.context->getContainer(), pdf::PDFContentNodeKind::Group);
    QCOMPARE(groups.size(), size_t(1));
    QCOMPARE(pdf::PDFContentShapeCommands::getClippingPath(*fixture.context->getContainer(), groups.front().node), paths[1].node);

    fixture.context->getSelection()->setNode(groups.front());
    QVERIFY(fixture.context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::EDIT_CLIPPING_PATH)));
    QCoreApplication::processEvents();
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::NODES));
    QCOMPARE(fixture.controller()->getActiveToolTarget(), paths[1]);
    QCOMPARE(fixture.controller()->getModeLabel(), QStringLiteral("Editing the clipping path"));
    QCOMPARE(fixture.controller()->getActiveToolEntry()->getCardIds(fixture.context),
             QStringList({ CardIds::SELECTION, CardIds::NODE, CardIds::CLIPPING, CardIds::POSITION_AND_SIZE }));
    QCOMPARE(fixture.tool()->getSelectionInfo().badge, QStringLiteral("Clipping path"));

    fixture.controller()->activateSelectTool();
    fixture.context->getSelection()->setNode(groups.front());
    QVERIFY(fixture.context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::RELEASE_CLIPPING)));
    QCoreApplication::processEvents();
    QCOMPARE(fixture.undoCount(), size_t(2));
    QVERIFY(pdftest::ContentTestDocuments::findNodeReferences(fixture.context->getContainer(), pdf::PDFContentNodeKind::Group).empty());
}

void AppToolContentShapesTest::selectionCardShowsTheTool()
{
    // The card Selection in a mode (step 7): the texts of getSelectionInfo of the active tool; back to the selection
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("10 10 50 50 re f"));
    QVERIFY(fixture.showPage());
    fixture.createStack();
    pdf::PDFLabel* title = fixture.find<pdf::PDFLabel>("editContentSelectionTitle");
    pdf::PDFLabel* note = fixture.find<pdf::PDFLabel>("editContentSelectionNote");
    QVERIFY(title && note);
    QCOMPARE(title->text(), QStringLiteral("Nothing selected"));

    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::SHAPE_RECTANGLE)));
    QVERIFY(fixture.settle());
    title = fixture.find<pdf::PDFLabel>("editContentSelectionTitle");
    note = fixture.find<pdf::PDFLabel>("editContentSelectionNote");
    QCOMPARE(title->text(), QStringLiteral("New rectangle"));
    // The note names the shape (the frames -new-shape, -multiple; "shape" for every shape before the fixes of stage E3)
    QCOMPARE(note->text(), QStringLiteral("Appearance of the next rectangle. Objects already on the page keep their look."));
    QVERIFY(fixture.stack->getCard(QLatin1String(CardIds::SELECTION))->getSections().front()->getBadgeText() == QStringLiteral("New"));

    // The pen: the subtitle follows the nodes (stateChanged of the controller)
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::PEN)));
    QVERIFY(fixture.settle());
    fixture.click(fixture.pixel(QPointF(100, 100)));
    QVERIFY(fixture.settle());
    QCOMPARE(fixture.find<pdf::PDFLabel>("editContentSelectionSubtitle")->text(), QStringLiteral("1 node(s)"));

    fixture.controller()->activateSelectTool();
    QVERIFY(fixture.settle());
    QCOMPARE(fixture.find<pdf::PDFLabel>("editContentSelectionTitle")->text(), QStringLiteral("Nothing selected"));
}

void AppToolContentShapesTest::nodeCardEdits()
{
    // The card Node: X of the current node typed - one EditPath (the key of the field merges the next step); Smooth
    // makes the node smooth; Closed path closes the subpath
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("20 20 m 80 20 l 80 80 l S"));
    QVERIFY(fixture.showPage());
    fixture.createStack();
    const NodeReference path = ShapesTestHelper::getPaths(fixture.context).front();
    pdf::PDFAppEditContentToolRequest request;
    request.target = path;
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::NODES), request));
    pdf::PDFAppEditContentNodeTool* tool = dynamic_cast<pdf::PDFAppEditContentNodeTool*>(fixture.tool());
    tool->setSelectedNodes({ 1 }, 1);
    QVERIFY(fixture.settle());
    QVERIFY(fixture.stack->getCard(QLatin1String(CardIds::NODE)));
    QVERIFY(!fixture.stack->getCard(QLatin1String(CardIds::TRANSPARENCY)));

    pdf::PDFDoubleSpinBox* x = fixture.find<pdf::PDFDoubleSpinBox>("editContentNodeX");
    QVERIFY(x);
    QCOMPARE(x->value(), 80.0);
    x->setValue(90.0);
    Q_EMIT x->valueEntered(90.0);
    QCOMPARE(fixture.undoCount(), size_t(1));
    QCOMPARE(ShapesTestHelper::getEndPoints(ShapesTestHelper::getData(fixture.context, path).path)[1], QPointF(90, 20));
    x->setValue(95.0);
    Q_EMIT x->valueEntered(95.0);
    QCOMPARE(fixture.undoCount(), size_t(1));
    QCOMPARE(ShapesTestHelper::getEndPoints(ShapesTestHelper::getData(fixture.context, path).path)[1], QPointF(95, 20));

    fixture.find<QToolButton>("editContentNodeSmooth")->click();
    QCOMPARE(fixture.undoCount(), size_t(2));
    QVERIFY(tool->getNodePath().getNode(1)->isSmooth());

    fixture.find<QCheckBox>("editContentNodeClosed")->click();
    QCOMPARE(fixture.undoCount(), size_t(3));
    QCOMPARE(ShapesTestHelper::getData(fixture.context, path).path.getSegments().back().type, pdf::PDFContentPath::SegmentType::Close);
}

void AppToolContentShapesTest::clippingCardStates()
{
    // The card Clipping by state: while drawing Shape + Rule (options); on a group Rule + the two buttons, the rule an
    // EditPath of the clip
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("q 0 0 50 50 re W n 1 0 0 rg 0 0 100 100 re f Q"));
    QVERIFY(fixture.showPage());
    fixture.createStack();
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::CLIPPING_PATH)));
    QVERIFY(fixture.settle());
    pdf::PDFComboBox* shape = fixture.find<pdf::PDFComboBox>("editContentClippingShape");
    QVERIFY(shape && shape->isVisibleTo(fixture.stack));
    QVERIFY(!fixture.find<QPushButton>("editContentClippingRelease")->isVisibleTo(fixture.stack));
    Q_EMIT shape->activated(1);
    QCOMPARE(fixture.context->getOptions()->getValue(QString::fromLatin1(Options::CLIPPING_SHAPE)).toString(), QStringLiteral("ellipse"));

    fixture.controller()->activateSelectTool();
    const NodeReference group = pdftest::ContentTestDocuments::findNodeReferences(fixture.context->getContainer(), pdf::PDFContentNodeKind::Group).front();
    fixture.context->getSelection()->setNode(group);
    QVERIFY(fixture.settle());
    QVERIFY(!fixture.find<pdf::PDFComboBox>("editContentClippingShape")->isVisibleTo(fixture.stack));
    QVERIFY(fixture.find<QPushButton>("editContentClippingRelease")->isVisibleTo(fixture.stack));
    pdf::PDFComboBox* rule = fixture.find<pdf::PDFComboBox>("editContentClippingRule");
    QCOMPARE(rule->currentIndex(), 0);
    Q_EMIT rule->activated(1);
    QCOMPARE(fixture.undoCount(), size_t(1));
    const pdf::PDFContentNodeId clip = pdf::PDFContentShapeCommands::getClippingPath(*fixture.context->getContainer(), group.node);
    QCOMPARE(fixture.context->getContainer()->getNode(clip)->getData().paint.clip, pdf::PDFContentPathPaint::Clip::EvenOdd);
}

void AppToolContentShapesTest::cardsOfTheNextShape()
{
    // A creation tool: the cards Fill and stroke and Transparency without a selection show and set the next shape (the
    // options, no command); the eyedropper of a row starts the tool EYEDROPPER with the row as its argument
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("10 10 50 50 re f"), &ShapesEyedropperEntry::addTo);
    QVERIFY(fixture.showPage());
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::SHAPE_RECTANGLE)));
    fixture.createStack();
    QVERIFY(fixture.stack->getCard(QLatin1String(CardIds::FILL_AND_STROKE)));
    QVERIFY(fixture.stack->getCard(QLatin1String(CardIds::TRANSPARENCY)));
    QVERIFY(!fixture.stack->getCard(QLatin1String(CardIds::POSITION_AND_SIZE)));

    QCheckBox* fill = fixture.find<QCheckBox>("editContentFillCheck");
    QCheckBox* stroke = fixture.find<QCheckBox>("editContentStrokeCheck");
    QCOMPARE(fill->checkState(), Qt::Unchecked);
    QCOMPARE(stroke->checkState(), Qt::Checked);
    QCOMPARE(fixture.find<pdf::PDFDoubleSpinBox>("editContentStrokeValue3")->value(), 100.0);     // K in percent (was 1.0 before 2026-12-04)

    fill->click();
    QVERIFY(fixture.context->getOptions()->getBool(QString::fromLatin1(Options::NEXT_SHAPE_FILL)));
    pdf::PDFDoubleSpinBox* width = fixture.find<pdf::PDFDoubleSpinBox>("editContentStrokeWidth");
    width->setValue(3.0);
    Q_EMIT width->valueEntered(3.0);
    QCOMPARE(fixture.context->getOptions()->getValue(QString::fromLatin1(Options::NEXT_SHAPE_LINE_WIDTH)).toDouble(), 3.0);
    QCOMPARE(fixture.undoCount(), size_t(0));

    // The next rectangle has them
    fixture.drag(fixture.pixel(QPointF(100, 150)), fixture.pixel(QPointF(150, 120)));
    const std::vector<NodeReference> paths = ShapesTestHelper::getPaths(fixture.context);
    QCOMPARE(paths.size(), size_t(2));
    const pdf::PDFContentNode::Data& data = ShapesTestHelper::getData(fixture.context, paths[1]);
    QVERIFY(data.paint.fill && data.paint.stroke);
    QCOMPARE(data.override->properties.at(pdf::PDFContentStateProperty::LineWidth).real, 3.0);

    // The eyedropper of the row Stroke
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::SHAPE_RECTANGLE)));
    QVERIFY(fixture.settle());
    QToolButton* eyedropper = fixture.find<QToolButton>("editContentStrokeEyedropper");
    QVERIFY(eyedropper);
    eyedropper->click();
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::EYEDROPPER));
    QCOMPARE(ShapesEyedropperTool::argument, QStringLiteral("stroke"));
}

void AppToolContentShapesTest::nextShapeSwatchesAndPercent()
{
    // The card of the next shape (no selection, a shape tool active) has the swatches of the selection (owner 2026-12-04):
    // the one color of the page (the black of "f", DeviceGray 0), then the standard colors without black - white #ffffff,
    // red #ff3b30, orange #ff9500, yellow #ffd60a, green #34c759, blue #0a84ff: seven, one line. The default stroke
    // DeviceCMYK 0 0 0 1 looks black: the black swatch is selected (the frame -new-shape). A click on blue sets the
    // option (DeviceRGB 10 132 255 / 255, no undo step); the values show percent and an entry keeps the other components
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("10 10 50 50 re f"));
    QVERIFY(fixture.showPage());
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::SHAPE_RECTANGLE)));
    fixture.createStack();
    const auto swatch = [&fixture](int index) { return fixture.find<pdf::PDFColorSwatch>(QStringLiteral("editContentStrokeSwatch%1").arg(index).toLatin1().constData()); };
    const QColor expected[] = { QColor(0, 0, 0), QColor(0xff, 0xff, 0xff), QColor(0xff, 0x3b, 0x30), QColor(0xff, 0x95, 0x00), QColor(0xff, 0xd6, 0x0a),
                                QColor(0x34, 0xc7, 0x59), QColor(0x0a, 0x84, 0xff) };
    for (int i = 0; i < 14; ++i)
    {
        QVERIFY(swatch(i));
        QCOMPARE(!swatch(i)->isHidden(), i < 7);
        if (i < 7)
        {
            QCOMPARE(swatch(i)->getColor(), expected[i]);
            QCOMPARE(swatch(i)->isSelected(), i == 0);
        }
    }
    QVERIFY(fixture.find<QWidget>("editContentStrokeSwatchLine2")->isHidden());

    swatch(6)->click();
    QVERIFY(fixture.settle());
    QCOMPARE(fixture.undoCount(), size_t(0));
    const pdf::PDFContentShapeAppearance appearance = pdf::PDFAppEditContentShapeTools::getNextShapeAppearance(fixture.context);
    QVERIFY(appearance.strokeColor && appearance.strokeColor->deviceSpace == "DeviceRGB");
    QCOMPARE(appearance.strokeColor->components, std::vector<pdf::PDFReal>({ 10.0 / 255.0, 132.0 / 255.0, 1.0 }));
    QVERIFY(swatch(6)->isSelected() && !swatch(0)->isSelected());

    // R 10 / 255 = 3.92 % shown 3.9, G 132 / 255 = 51.76 % shown 51.8; G entered as 40: R keeps 10 / 255 exactly
    pdf::PDFDoubleSpinBox* red = fixture.find<pdf::PDFDoubleSpinBox>("editContentStrokeValue0");
    pdf::PDFDoubleSpinBox* green = fixture.find<pdf::PDFDoubleSpinBox>("editContentStrokeValue1");
    QCOMPARE(red->value(), 3.9);
    QCOMPARE(green->value(), 51.8);
    green->setFocus();
    QTest::keyClick(green, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClicks(green, QStringLiteral("40"));
    QTest::keyClick(green, Qt::Key_Return);
    QCOMPARE(pdf::PDFAppEditContentShapeTools::getNextShapeAppearance(fixture.context).strokeColor->components, std::vector<pdf::PDFReal>({ 10.0 / 255.0, 0.4, 1.0 }));
    QCOMPARE(fixture.undoCount(), size_t(0));
}

void AppToolContentShapesTest::nextShapeColorAsOnPage()
{
    // The color of the next shape is taken as the page will show it, so the swatch of the same shown color is selected:
    // the inks (0.4, 0.2, 0, 0.4) are (0.2, 0.4, 0.6) by ISO 32000-2, 10.4.2.5 without a color management, with one its
    // color (10, 200, 30). The black swatch is the one of the inks 0 0 0 1, also when they are shown as a dark gray.
    for (const bool isManaged : { false, true })
    {
        ShapesTestFixture fixture(ShapesTestHelper::createDocument(isManaged ? "0.0392157 0.784314 0.117647 rg 10 10 50 50 re f" : "0.2 0.4 0.6 rg 10 10 50 50 re f"), nullptr,
                                  isManaged ? pdf::PDFCMSPointer(new ShapesTestCms()) : pdf::PDFCMSPointer());
        QVERIFY(fixture.showPage());
        QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::SHAPE_RECTANGLE)));
        fixture.createStack();
        const auto getSelectedColor = [&fixture]()
        {
            for (int i = 0; i < 14; ++i)
            {
                const pdf::PDFColorSwatch* swatch = fixture.find<pdf::PDFColorSwatch>(QStringLiteral("editContentStrokeSwatch%1").arg(i).toLatin1().constData());
                if (swatch && !swatch->isHidden() && swatch->isSelected())
                {
                    return swatch->getColor();
                }
            }
            return QColor();
        };
        QCOMPARE(getSelectedColor(), QColor(0, 0, 0));

        fixture.context->getOptions()->setValue(QString::fromLatin1(Options::NEXT_SHAPE_STROKE_COLOR), QStringLiteral("{\"space\":\"DeviceCMYK\",\"values\":[0.4,0.2,0,0.4]}"));
        QVERIFY(fixture.settle());
        const QColor selected = getSelectedColor();
        QVERIFY(selected.isValid());
        QCOMPARE(QColor(selected.rgb()), isManaged ? QColor(10, 200, 30) : QColor(51, 102, 153));
    }
}

void AppToolContentShapesTest::nextShapeEyedropperFirst()
{
    // The owner, 2026-12-04: the eyedropper of a paint row comes first also in the card of the next shape (no selection,
    // a shape tool active). The page has one color, the blue fill (0 0 1): with the seven standard colors eight swatches,
    // the eighth on the second line. In both rows the eyedropper is in front of the first swatch on its line (left of it,
    // the middle of each within the height of the other) and the second line starts under the first swatch; in the row
    // Stroke (the default stroke DeviceCMYK 0 0 0 1, the row Fill is off and disabled) the chain of the focus from the
    // color space has the eyedropper, the eight swatches and the field C, backward in reverse, and the keyboard walks it
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("0 0 1 rg 10 10 50 50 re f"), &ShapesEyedropperEntry::addTo);
    QVERIFY(fixture.showPage());
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::SHAPE_RECTANGLE)));
    fixture.createStack();
    const auto rect = [&fixture](const QWidget* widget) { return QRect(widget->mapTo(fixture.stack, QPoint(0, 0)), widget->size()); };
    const auto hasFocus = [](const QWidget* widget)
    {
        const QWidget* focus = QApplication::focusWidget();
        return widget && focus && (focus == widget || widget->isAncestorOf(focus));
    };

    std::vector<QWidget*> stops;
    for (const QString& row : { QStringLiteral("Fill"), QStringLiteral("Stroke") })
    {
        QToolButton* eyedropper = fixture.find<QToolButton>(qPrintable(QStringLiteral("editContent%1Eyedropper").arg(row)));
        QVERIFY(eyedropper);
        std::vector<QWidget*> swatches;
        for (int i = 0; i < 14; ++i)
        {
            pdf::PDFColorSwatch* swatch = fixture.find<pdf::PDFColorSwatch>(qPrintable(QStringLiteral("editContent%1Swatch%2").arg(row).arg(i)));
            QVERIFY(swatch);
            QCOMPARE(!swatch->isHidden(), i < 8);
            if (i < 8)
            {
                swatches.push_back(swatch);
            }
        }
        const QRect button = rect(eyedropper);
        const QRect first = rect(swatches.front());
        QVERIFY2(button.right() < first.left(), qPrintable(row));
        QVERIFY2(button.top() <= first.center().y() && first.center().y() <= button.bottom(), qPrintable(row));
        QVERIFY2(first.top() <= button.center().y() && button.center().y() <= first.bottom(), qPrintable(row));
        QVERIFY2(rect(swatches[1]).left() > first.right() && rect(swatches[1]).top() == first.top(), qPrintable(row));
        QVERIFY2(rect(swatches[7]).top() > first.bottom() && rect(swatches[7]).left() == first.left(), qPrintable(row));
        if (row == QLatin1String("Stroke"))
        {
            stops.push_back(eyedropper);
            stops.insert(stops.end(), swatches.cbegin(), swatches.cend());
        }
    }
    QVERIFY(!fixture.find<QWidget>("editContentFillEyedropper")->isEnabled());

    QWidget* space = fixture.find<QWidget>("editContentStrokeSpace");
    QWidget* field = fixture.find<pdf::PDFDoubleSpinBox>("editContentStrokeValue0");
    QVERIFY(space && field && field->isVisible());
    stops.push_back(field);

    // The chain of the focus (its stops of Tab before a swatch has had the focus), forward and backward
    const auto nextStop = [](QWidget* widget, bool isForward)
    {
        for (QWidget* next = isForward ? widget->nextInFocusChain() : widget->previousInFocusChain(); next && next != widget;
             next = isForward ? next->nextInFocusChain() : next->previousInFocusChain())
        {
            if (next->isVisible() && next->isEnabled() && (next->focusPolicy() & Qt::TabFocus))
            {
                return next;
            }
        }
        return static_cast<QWidget*>(nullptr);
    };
    QWidget* stop = space;
    for (QWidget* expected : stops)
    {
        stop = nextStop(stop, true);
        QCOMPARE(stop, expected);
    }
    for (auto it = std::next(stops.crbegin()); it != stops.crend(); ++it)
    {
        stop = nextStop(stop, false);
        QCOMPARE(stop, *it);
    }
    QCOMPARE(nextStop(stop, false), space);

    // The keyboard: the eyedropper, the first swatch (the swatches of a row are one QButtonGroup, one stop of Tab), the
    // field C; Shift+Tab back to the space
    const std::vector<QWidget*> keyboardStops = { stops.front(), stops[1], field };
    fixture.stack->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(fixture.stack));
    space->setFocus(Qt::TabFocusReason);
    QVERIFY(hasFocus(space));
    for (QWidget* keyboardStop : keyboardStops)
    {
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
        QVERIFY(hasFocus(keyboardStop));
    }
    for (auto it = std::next(keyboardStops.crbegin()); it != keyboardStops.crend(); ++it)
    {
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Backtab, Qt::ShiftModifier);
        QVERIFY(hasFocus(*it));
    }
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Backtab, Qt::ShiftModifier);
    QVERIFY(hasFocus(space));
}

/// The registry parts the fixes of stage E3 add to the rows: the actions of the menus (Delete of the selection, as in the
/// application) and the service of snapping
class ShapesTestParts
{
public:
    ShapesTestParts() = delete;

    static void addMenus(Registry* registry) { pdf::PDFAppEditContentMenus::registerParts(registry); }

    static void addSnapping(Registry* registry)
    {
        pdf::PDFAppEditContentMenus::registerParts(registry);
        pdf::PDFAppEditContentGrid::registerParts(registry);
    }

    static void addImages(Registry* registry) { pdf::PDFAppEditContentImageTools::registerParts(registry); }

    /// A page [0 0 200 200] turned by /Rotate 90 with the crop box [36 36 200 200]
    static pdf::PDFDocumentPointer createRotatedCroppedDocument(const QByteArray& content)
    {
        using D = pdftest::ContentTestDocuments;
        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
        const pdf::PDFObject contents = D::addStreamObject(&builder, D::DictionaryEntries(), content);
        builder.mergeTo(page, D::createDictionaryObject({ { "Resources", D::createDictionaryObject({ }) }, { "Contents", contents }, { "Rotate", pdf::PDFObject::createInteger(90) },
                                                          { "CropBox", D::createNumberArrayObject({ 36.0, 36.0, 200.0, 200.0 }) } }));
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
    }

    /// Two pages [0 0 200 200], the content of each \p content
    static pdf::PDFDocumentPointer createTwoPageDocument(const QByteArray& content)
    {
        using D = pdftest::ContentTestDocuments;
        pdf::PDFDocumentBuilder builder;
        for (int i = 0; i < 2; ++i)
        {
            const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
            const pdf::PDFObject contents = D::addStreamObject(&builder, D::DictionaryEntries(), content);
            builder.mergeTo(page, D::createDictionaryObject({ { "Resources", D::createDictionaryObject({ }) }, { "Contents", contents } }));
        }
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
    }

    /// Shows another page of the fixture (its container loaded)
    static bool showPage(ShapesTestFixture* fixture, pdf::PDFInteger pageIndex)
    {
        QSignalSpy loaded(fixture->context.data(), &Context::containerChanged);
        fixture->context->setPage(pageIndex);
        if (fixture->context->getPageIndex() != pageIndex || (!fixture->context->getContainer() && !loaded.wait(15000 * pdftest::AppDocumentFixture::getTimeoutFactor())))
        {
            return false;
        }
        QCoreApplication::processEvents();
        return fixture->context->getContainer() != nullptr;
    }

    /// The groups of the page, which are clipping groups
    static std::vector<NodeReference> getClippingGroups(const Context* context)
    {
        std::vector<NodeReference> result;
        for (const NodeReference& group : pdftest::ContentTestDocuments::findNodeReferences(context->getContainer(), pdf::PDFContentNodeKind::Group))
        {
            if (pdf::PDFContentShapeCommands::getClippingPath(*context->getContainer(), group.node).isValid())
            {
                result.push_back(group);
            }
        }
        return result;
    }

    static pdf::PDFContentNodeId getParent(const Context* context, const NodeReference& node)
    {
        return context->getContainer()->getNode(node.node)->getParentId();
    }
};

void AppToolContentShapesTest::nodeDeleteThroughTheView()
{
    // Delete is the shortcut of the application command edit.delete (scope Canvas), which the view routes before the
    // keys of the tool: in the node mode the tool answers it - the selected node goes, never the path or the clipping
    // group; without a selected node nothing is deleted. The key goes through
    // the view; the action Delete of the selection is registered, as in the application.
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("20 20 m 80 20 l 80 80 l S"), &ShapesTestParts::addMenus);
    QVERIFY(fixture.showPage());
    const NodeReference path = ShapesTestHelper::getPaths(fixture.context).front();
    fixture.context->getSelection()->setNode(path);
    pdf::PDFAppEditContentNodeTool* tool = fixture.startNodes(path);
    QVERIFY(tool);

    fixture.viewKey(Qt::Key_Delete);
    QCOMPARE(fixture.undoCount(), size_t(0));
    QCOMPARE(ShapesTestHelper::getPaths(fixture.context).size(), size_t(1));
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::NODES));

    // The node (80, 20) clicked, Delete: "20 20 m 80 80 l S"
    fixture.click(fixture.pixel(QPointF(80, 20)));
    QCOMPARE(tool->getCurrentNode(), 1);
    fixture.viewKey(Qt::Key_Delete);
    QCOMPARE(fixture.undoCount(), size_t(1));
    QCOMPARE(ShapesTestHelper::getPaths(fixture.context).size(), size_t(1));
    QCOMPARE(ShapesTestHelper::getEndPoints(ShapesTestHelper::getData(fixture.context, path).path), std::vector<QPointF>({ QPointF(20, 20), QPointF(80, 80) }));
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::NODES));

    // Edit Clipping Path of "q 10 10 50 50 re W n ... Q": the corner (60, 60) goes, the group and its object stay
    ShapesTestFixture clip(ShapesTestHelper::createDocument("q 10 10 50 50 re W n 1 0 0 rg 0 0 100 100 re f Q"), &ShapesTestParts::addMenus);
    QVERIFY(clip.showPage());
    const NodeReference group = pdftest::ContentTestDocuments::findNodeReferences(clip.context->getContainer(), pdf::PDFContentNodeKind::Group).front();
    clip.context->getSelection()->setNode(group);
    QVERIFY(clip.context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::EDIT_CLIPPING_PATH)));
    QCoreApplication::processEvents();
    QCOMPARE(clip.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::NODES));
    const NodeReference clipPath = clip.controller()->getActiveToolTarget();
    clip.click(clip.pixel(QPointF(60, 60)));
    clip.viewKey(Qt::Key_Delete);
    QCOMPARE(clip.undoCount(), size_t(1));
    QCOMPARE(pdftest::ContentTestDocuments::findNodeReferences(clip.context->getContainer(), pdf::PDFContentNodeKind::Group).size(), size_t(1));
    QCOMPARE(ShapesTestHelper::getPaths(clip.context).size(), size_t(2));
    QCOMPARE(ShapesTestHelper::getEndPoints(ShapesTestHelper::getData(clip.context, clipPath).path), std::vector<QPointF>({ QPointF(10, 10), QPointF(60, 10), QPointF(10, 60) }));
}

void AppToolContentShapesTest::nodeToolCostIsLinear()
{
    // A path of 10 000 subpaths of two nodes (20 000 nodes, the size the core accepts): a move of the pointer (the view
    // asks the cursor, the hit test of the tool) and a paint of the node marks are one pass over the nodes. Ten moves
    // far from every node (no early hit) and one paint end well under the limit; a search of the subpath of each node
    // (nodes x subpaths: 2 x 10^8 steps per move) does not.
    QByteArray content;
    for (int i = 0; i < 10000; ++i)
    {
        const int x = 10 + (i % 100) * 4;
        const int y = 10 + (i / 100) * 4;
        content += QByteArray::number(x) + ' ' + QByteArray::number(y) + " m " + QByteArray::number(x + 2) + ' ' + QByteArray::number(y) + " l\n";
    }
    content += "S";
    ShapesTestFixture fixture(ShapesTestHelper::createDocument(content));
    QVERIFY(fixture.showPage());
    pdf::PDFAppEditContentNodeTool* tool = fixture.startNodes(ShapesTestHelper::getPaths(fixture.context).front());
    QVERIFY(tool);
    QCOMPARE(tool->getNodePath().getNodeCount(), size_t(20000));

    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < 10; ++i)
    {
        fixture.sendMouse(QEvent::MouseMove, fixture.pixel(QPointF(-150.0 - i, -150.0)), Qt::NoButton, Qt::NoButton);
    }
    QImage image(400, 400, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        tool->paint(&painter);
    }
    const qint64 elapsed = timer.elapsed();
    qInfo("Ten moves and one paint of 20 000 nodes: %lld ms", elapsed);
    QVERIFY2(elapsed < 500 * pdftest::AppDocumentFixture::getTimeoutFactor(), qPrintable(QStringLiteral("%1 ms").arg(elapsed)));
}

void AppToolContentShapesTest::clickPlacesEveryShape()
{
    // A click places the shape in the default size of 72 pt from the point to the right and down the screen (the y of
    // the page goes up): the box (x, y - 72, 72, 72); a line its diagonal (x, y - 72) - (x + 72, y), a horizontal line
    // (x, y) - (x + 72, y), a vertical line (x, y - 72) - (x, y), a dot its center at the point; Enter places a
    // horizontal line in the middle of the view, horizontal too
    ShapesTestFixture fixture(ShapesTestHelper::createDocument(""));
    QVERIFY(fixture.showPage());
    const QPoint at = fixture.pixel(QPointF(100, 100));
    const QPointF p = fixture.point(at);
    const QRectF box(p.x(), p.y() - 72.0, 72.0, 72.0);
    const char* ids[] = { ToolIds::SHAPE_RECTANGLE, ToolIds::SHAPE_ROUNDED_RECTANGLE, ToolIds::SHAPE_ELLIPSE, ToolIds::SHAPE_LINE, ToolIds::SHAPE_HORIZONTAL_LINE,
                          ToolIds::SHAPE_VERTICAL_LINE, ToolIds::SHAPE_DOT, ToolIds::SHAPE_CHECK_MARK, ToolIds::SHAPE_CROSS_MARK };
    for (size_t i = 0; i < std::size(ids); ++i)
    {
        QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ids[i])));
        fixture.click(at);
        const std::vector<NodeReference> paths = ShapesTestHelper::getPaths(fixture.context);
        QCOMPARE(paths.size(), i + 1);
        const pdf::PDFContentPath& path = ShapesTestHelper::getData(fixture.context, paths.back()).path;
        const std::vector<QPointF> points = ShapesTestHelper::getEndPoints(path);
        const QString id = QString::fromLatin1(ids[i]);
        if (id == QLatin1String(ToolIds::SHAPE_LINE))
        {
            QCOMPARE(points.size(), size_t(2));
            QVERIFY(ShapesTestHelper::isSame(points[0], QPointF(p.x(), p.y() - 72.0)));
            QVERIFY(ShapesTestHelper::isSame(points[1], QPointF(p.x() + 72.0, p.y())));
        }
        else if (id == QLatin1String(ToolIds::SHAPE_HORIZONTAL_LINE))
        {
            QCOMPARE(points.size(), size_t(2));
            QVERIFY(ShapesTestHelper::isSame(points[0], p));
            QVERIFY(ShapesTestHelper::isSame(points[1], QPointF(p.x() + 72.0, p.y())));
        }
        else if (id == QLatin1String(ToolIds::SHAPE_VERTICAL_LINE))
        {
            QCOMPARE(points.size(), size_t(2));
            QVERIFY(ShapesTestHelper::isSame(points[0], QPointF(p.x(), p.y() - 72.0)));
            QVERIFY(ShapesTestHelper::isSame(points[1], p));
        }
        else if (id == QLatin1String(ToolIds::SHAPE_DOT))
        {
            // The default line width is 1 pt: the diameter is DEFAULT_DOT_DIAMETER, 8 pt (it was the line width, at
            // least MINIMUM_DOT_DIAMETER, before the owner's finding of 2026-12-04)
            const qreal diameter = 8.0;
            QVERIFY(ShapesTestHelper::isSame(path.getBoundingBox(), QRectF(p.x() - diameter * 0.5, p.y() - diameter * 0.5, diameter, diameter)));
        }
        else if (id == QLatin1String(ToolIds::SHAPE_CHECK_MARK) || id == QLatin1String(ToolIds::SHAPE_CROSS_MARK))
        {
            // The marks lie in the box and span it partly
            const QRectF bounds = path.getBoundingBox();
            QVERIFY2(box.adjusted(-1e-6, -1e-6, 1e-6, 1e-6).contains(bounds), qPrintable(id));
            QVERIFY2(bounds.width() > 36.0 && bounds.height() > 36.0, qPrintable(id));
        }
        else
        {
            QVERIFY2(ShapesTestHelper::isSame(path.getBoundingBox(), box, 1e-4), qPrintable(id));
        }
    }

    // Enter: the horizontal line of 72 pt at the middle of the view, the vertical one likewise
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::SHAPE_HORIZONTAL_LINE)));
    fixture.viewKey(Qt::Key_Return);
    std::vector<QPointF> points = ShapesTestHelper::getEndPoints(ShapesTestHelper::getData(fixture.context, ShapesTestHelper::getPaths(fixture.context).back()).path);
    QCOMPARE(points.size(), size_t(2));
    QVERIFY(ShapesTestHelper::isSame(points[0].y(), points[1].y()));
    QVERIFY(ShapesTestHelper::isSame(points[1].x() - points[0].x(), 72.0));
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::SHAPE_VERTICAL_LINE)));
    fixture.viewKey(Qt::Key_Return);
    points = ShapesTestHelper::getEndPoints(ShapesTestHelper::getData(fixture.context, ShapesTestHelper::getPaths(fixture.context).back()).path);
    QCOMPARE(points.size(), size_t(2));
    QVERIFY(ShapesTestHelper::isSame(points[0].x(), points[1].x()));
    QVERIFY(ShapesTestHelper::isSame(points[1].y() - points[0].y(), 72.0));
}

void AppToolContentShapesTest::dotOnRotatedPage()
{
    // A page turned by /Rotate 90 (pdfappeditcontenttools_shapes.h: the size of a dot is in points of the page): a click
    // places a circle of DEFAULT_DOT_DIAMETER (8 pt) in the space of the content, a drag the circle of the larger side
    // of the drag; Enter places the default dot in the middle of the view
    ShapesTestFixture fixture(ShapesTestParts::createRotatedCroppedDocument(""));
    QVERIFY(fixture.showPage());
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::SHAPE_DOT)));
    fixture.click(fixture.pixel(QPointF(100, 100)));
    std::vector<NodeReference> paths = ShapesTestHelper::getPaths(fixture.context);
    QCOMPARE(paths.size(), size_t(1));
    QRectF dot = ShapesTestHelper::getData(fixture.context, paths[0]).path.getBoundingBox();
    QVERIFY(ShapesTestHelper::isSame(dot.width(), 8.0) && ShapesTestHelper::isSame(dot.height(), 8.0));

    const QPoint from = fixture.pixel(QPointF(80, 120));
    const QPoint to = fixture.pixel(QPointF(120, 140));
    const QPointF start = fixture.point(from);
    const QPointF end = fixture.point(to);
    const qreal side = qMax(qAbs(end.x() - start.x()), qAbs(end.y() - start.y()));
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::SHAPE_DOT)));
    fixture.drag(from, to);
    paths = ShapesTestHelper::getPaths(fixture.context);
    QCOMPARE(paths.size(), size_t(2));
    dot = ShapesTestHelper::getData(fixture.context, paths[1]).path.getBoundingBox();
    QVERIFY(ShapesTestHelper::isSame(dot.width(), side) && ShapesTestHelper::isSame(dot.height(), side));
    QVERIFY(ShapesTestHelper::isSame(side, 40.0, 1.0));

    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::SHAPE_DOT)));
    fixture.viewKey(Qt::Key_Return);
    paths = ShapesTestHelper::getPaths(fixture.context);
    QCOMPARE(paths.size(), size_t(3));
    dot = ShapesTestHelper::getData(fixture.context, paths[2]).path.getBoundingBox();
    QVERIFY(ShapesTestHelper::isSame(dot.width(), 8.0) && ShapesTestHelper::isSame(dot.height(), 8.0));
}

void AppToolContentShapesTest::nodeCardInTheShownSpace()
{
    // The card Node shows and takes X / Y as Position and size does (R5-6): the page turned by /Rotate 90 (ISO 32000-2,
    // Table 31: clockwise on the screen), from the lower left corner of the crop box [36 36 200 200] as the user sees
    // it. The screen's left edge is the page's lower edge y = 36, the screen's lower edge the page's right edge x = 200:
    // the node (80.375, 60) is X = 60 - 36 = 24, Y = 200 - 80.375 = 119.625. Typing one field changes only its own
    // coordinate - exactly, not by the rounded value of the other field: X 30 -> page y = 66, x stays 80.375; then
    // Y 100 -> page x = 100, y stays 66.
    ShapesTestFixture fixture(ShapesTestParts::createRotatedCroppedDocument("40 50 m 80.375 60 l 150 150 l S"));
    QVERIFY(fixture.showPage());
    fixture.createStack();
    const NodeReference path = ShapesTestHelper::getPaths(fixture.context).front();
    pdf::PDFAppEditContentNodeTool* tool = fixture.startNodes(path);
    QVERIFY(tool);
    tool->setSelectedNodes({ 1 }, 1);
    QVERIFY(fixture.settle());

    pdf::PDFDoubleSpinBox* x = fixture.find<pdf::PDFDoubleSpinBox>("editContentNodeX");
    pdf::PDFDoubleSpinBox* y = fixture.find<pdf::PDFDoubleSpinBox>("editContentNodeY");
    QVERIFY(x && y);
    QVERIFY(ShapesTestHelper::isSame(x->value(), 24.0));
    QVERIFY(ShapesTestHelper::isSame(y->value(), 119.625, 0.0051));

    x->setValue(30.0);
    Q_EMIT x->valueEntered(30.0);
    QVERIFY(fixture.settle());
    QVERIFY(ShapesTestHelper::isSame(ShapesTestHelper::getEndPoints(ShapesTestHelper::getData(fixture.context, path).path)[1], QPointF(80.375, 66.0)));

    y->setValue(100.0);
    Q_EMIT y->valueEntered(100.0);
    QVERIFY(fixture.settle());
    QVERIFY(ShapesTestHelper::isSame(ShapesTestHelper::getEndPoints(ShapesTestHelper::getData(fixture.context, path).path)[1], QPointF(100.0, 66.0)));
    QCOMPARE(fixture.undoCount(), size_t(2));
}

void AppToolContentShapesTest::clippingToolWithoutSelection()
{
    // Without a selection the tool clips what the shape covers - the objects themselves (the leaves a
    // click takes), at the level where they share a parent. A page written as one wrapping group: only the covered square
    // is clipped, inside the wrapper; the other square stays where it was.
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("q 1 0 0 rg 10 10 30 30 re f 0 0 1 rg 100 100 30 30 re f Q"));
    QVERIFY(fixture.showPage());
    const NodeReference wrapper = pdftest::ContentTestDocuments::findNodeReferences(fixture.context->getContainer(), pdf::PDFContentNodeKind::Group).front();
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::CLIPPING_PATH)));
    fixture.drag(fixture.pixel(QPointF(5, 50)), fixture.pixel(QPointF(50, 5)));
    QCOMPARE(fixture.undoCount(), size_t(1));
    std::vector<NodeReference> groups = ShapesTestParts::getClippingGroups(fixture.context);
    QCOMPARE(groups.size(), size_t(1));
    QCOMPARE(ShapesTestParts::getParent(fixture.context, groups.front()), wrapper.node);
    std::vector<NodeReference> paths = ShapesTestHelper::getPaths(fixture.context);
    QCOMPARE(paths.size(), size_t(3));      // the clip, the clipped square, the other square
    QRectF second;
    for (const NodeReference& reference : paths)
    {
        QRectF rectangle;
        if (ShapesTestHelper::getData(fixture.context, reference).path.isRectangle(&rectangle) && rectangle.left() > 90.0)
        {
            QCOMPARE(ShapesTestParts::getParent(fixture.context, reference), wrapper.node);
            second = rectangle;
        }
    }
    QVERIFY(ShapesTestHelper::isSame(second, QRectF(100, 100, 30, 30)));

    // The covered objects lie in two groups, one of which holds an uncovered object too: refused with a text, nothing
    // changes
    ShapesTestFixture refused(ShapesTestHelper::createDocument("q 10 10 30 30 re f 100 100 30 30 re f Q q 10 60 30 30 re f Q"));
    QVERIFY(refused.showPage());
    QSignalSpy notices(refused.context.data(), &Context::noticeRequested);
    QVERIFY(refused.controller()->activateTool(QString::fromLatin1(ToolIds::CLIPPING_PATH)));
    refused.drag(refused.pixel(QPointF(5, 95)), refused.pixel(QPointF(50, 5)));
    QCOMPARE(refused.undoCount(), size_t(0));
    QVERIFY(ShapesTestParts::getClippingGroups(refused.context).empty());
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.front().front().value<pdf::PDFAppEditContentNoticeRequest>().text,
             QStringLiteral("The shape covers only a part of a group, whose other objects would disappear. Select the objects to clip, or enter the group first."));

    // A clip set at the root without q (it changes the clipping of everything behind it): skipped, the covered square
    // is clipped
    ShapesTestFixture rootClip(ShapesTestHelper::createDocument("0 0 200 200 re W n 10 10 30 30 re f 100 100 30 30 re f"));
    QVERIFY(rootClip.showPage());
    QVERIFY(rootClip.controller()->activateTool(QString::fromLatin1(ToolIds::CLIPPING_PATH)));
    rootClip.drag(rootClip.pixel(QPointF(5, 50)), rootClip.pixel(QPointF(50, 5)));
    QCOMPARE(rootClip.undoCount(), size_t(1));
    groups = ShapesTestParts::getClippingGroups(rootClip.context);
    QCOMPARE(groups.size(), size_t(1));
    QCOMPARE(rootClip.context->getContainer()->getNode(groups.front().node)->getChildren().size(), size_t(2));      // the clip and the square
}

void AppToolContentShapesTest::nodeEditsThatChangeNothing()
{
    // An edit, which changes nothing, is no command and shows no refusal: Corner on a corner node, a drag back to the
    // place of the node; Smooth on a smooth node keeps its control points; Remove is disabled with its reason when no
    // selected node can go (a subpath keeps two nodes)
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("20 20 m 80 20 l 80 80 l S 120 120 m 160 120 l S"));
    QVERIFY(fixture.showPage());
    fixture.createStack();
    QSignalSpy notices(fixture.context.data(), &Context::noticeRequested);
    QSignalSpy refusals(fixture.context.data(), &Context::commandRefused);
    const std::vector<NodeReference> paths = ShapesTestHelper::getPaths(fixture.context);
    pdf::PDFAppEditContentNodeTool* tool = fixture.startNodes(paths[0]);
    QVERIFY(tool);
    tool->setSelectedNodes({ 1 }, 1);
    QVERIFY(fixture.settle());

    fixture.find<QToolButton>("editContentNodeCorner")->click();
    QCoreApplication::processEvents();
    QCOMPARE(fixture.undoCount(), size_t(0));
    QVERIFY(notices.isEmpty());
    QVERIFY(refusals.isEmpty());

    // A press on the node, a move away and back to it, the release: nothing
    const QPoint node = fixture.pixel(QPointF(80, 20));
    fixture.sendMouse(QEvent::MouseButtonPress, node, Qt::LeftButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseMove, node + QPoint(20, 0), Qt::NoButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseMove, node, Qt::NoButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseButtonRelease, node, Qt::LeftButton, Qt::NoButton);
    QCoreApplication::processEvents();
    QCOMPARE(fixture.undoCount(), size_t(0));
    QVERIFY(notices.isEmpty());
    QVERIFY(refusals.isEmpty());

    // Smooth makes the corner smooth (one step); its control point moved by a drag; Smooth again keeps it
    fixture.find<QToolButton>("editContentNodeSmooth")->click();
    QCOMPARE(fixture.undoCount(), size_t(1));
    const QPointF out = tool->getNodePath().getNode(1)->out;
    fixture.drag(fixture.pixel(out), fixture.pixel(out) + QPoint(15, -10), Qt::AltModifier);
    QCOMPARE(fixture.undoCount(), size_t(2));
    const pdf::PDFAppEditContentNodePath::Node moved = *tool->getNodePath().getNode(1);
    QVERIFY(moved.out != out);
    QVERIFY(fixture.settle());
    fixture.find<QToolButton>("editContentNodeSmooth")->click();
    QCOMPARE(fixture.undoCount(), size_t(2));
    QCOMPARE(tool->getNodePath().getNode(1)->in, moved.in);
    QCOMPARE(tool->getNodePath().getNode(1)->out, moved.out);
    QVERIFY(notices.isEmpty());
    QVERIFY(refusals.isEmpty());

    // A node of the subpath of two nodes: Remove disabled, the tooltip says why
    pdf::PDFAppEditContentNodeTool* second = fixture.startNodes(paths[1]);
    QVERIFY(second);
    second->setSelectedNodes({ 0 }, 0);
    QVERIFY(fixture.settle());
    QToolButton* remove = fixture.find<QToolButton>("editContentNodeRemove");
    QVERIFY(remove && !remove->isEnabled());
    QCOMPARE(remove->toolTip(), QStringLiteral("A subpath keeps two nodes at least. Select a node of a subpath with more nodes to remove it."));
}

void AppToolContentShapesTest::nodeModeEndsWithItsPath()
{
    // The node mode ends (Select from the event loop) when its path is removed, and when the selection is anything else
    // than the path
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("20 20 m 80 20 l 80 80 l S 100 100 20 20 re f"));
    QVERIFY(fixture.showPage());
    const std::vector<NodeReference> paths = ShapesTestHelper::getPaths(fixture.context);

    // The path removed (here with nothing selected, so the selection does not change: the change of the model alone)
    QVERIFY(fixture.startNodes(paths[0]));
    QVERIFY(fixture.context->execute(pdf::PDFContentCommandFactory::createDelete({ paths[0] })));
    QCoreApplication::processEvents();
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::SELECT));

    QVERIFY(fixture.context->getSession()->undo().has_value());
    QCoreApplication::processEvents();
    fixture.context->getSelection()->setNode(paths[0]);
    QVERIFY(fixture.startNodes(paths[0]));
    fixture.context->getSelection()->setNode(paths[0]);
    QCoreApplication::processEvents();
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::NODES));

    // A selection, which grows beyond the path (Ctrl+click in the tree), ends the mode too: the cards of the selection
    // would act on both objects while the canvas edits the nodes of one (this row asserted the mode kept before)
    fixture.context->getSelection()->setNodes({ paths[0], paths[1] });
    QCoreApplication::processEvents();
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::SELECT));

    fixture.context->getSelection()->setNode(paths[0]);
    QVERIFY(fixture.startNodes(paths[0]));
    fixture.context->getSelection()->setNode(paths[1]);
    QCoreApplication::processEvents();
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::SELECT));
}

void AppToolContentShapesTest::doubleClickOnNodeAddsNothing()
{
    // A double click on a node (its first click selected it) adds no node beside it, also on a short segment, whose
    // samples near its end lie within the tolerance of the node; a double click on a segment still adds one
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("20 20 m 30 20 l 100 20 l S"));
    QVERIFY(fixture.showPage());
    const NodeReference path = ShapesTestHelper::getPaths(fixture.context).front();
    pdf::PDFAppEditContentNodeTool* tool = fixture.startNodes(path);
    QVERIFY(tool);
    fixture.doubleClick(fixture.pixel(QPointF(30, 20)));
    QCOMPARE(fixture.undoCount(), size_t(0));
    QCOMPARE(tool->getNodePath().getNodeCount(), size_t(3));

    fixture.doubleClick(fixture.pixel(QPointF(65, 20)));
    QCOMPARE(fixture.undoCount(), size_t(1));
    QCOMPARE(tool->getNodePath().getNodeCount(), size_t(4));
}

void AppToolContentShapesTest::freehandTakesPixelSteps()
{
    // Freehand takes a point of the drag only a pixel of the screen away from the last one (at one pixel per point here):
    // fifty moves at the pixel of the press add nothing, twenty moves by one pixel add twenty points
    ShapesTestFixture fixture(ShapesTestHelper::createDocument(""));
    QVERIFY(fixture.showPage());
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::FREEHAND)));
    const QPoint start = fixture.pixel(QPointF(50, 50));
    fixture.sendMouse(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    for (int i = 0; i < 50; ++i)
    {
        fixture.sendMouse(QEvent::MouseMove, start, Qt::NoButton, Qt::LeftButton);
    }
    QCOMPARE(pdf::PDFAppEditContentShapeTools::getFreehandPointCount(fixture.tool()), size_t(1));
    for (int i = 1; i <= 20; ++i)
    {
        fixture.sendMouse(QEvent::MouseMove, start + QPoint(i, 0), Qt::NoButton, Qt::LeftButton);
    }
    QCOMPARE(pdf::PDFAppEditContentShapeTools::getFreehandPointCount(fixture.tool()), size_t(21));
    fixture.sendMouse(QEvent::MouseButtonRelease, start + QPoint(20, 0), Qt::LeftButton, Qt::NoButton);
    QCoreApplication::processEvents();
    QCOMPARE(ShapesTestHelper::getPaths(fixture.context).size(), size_t(1));
}

void AppToolContentShapesTest::penUndoKeepsDrawing()
{
    // An undo in the middle of the Pen keeps the drawing (the owner: every node is one step of Undo): the Pen reads its
    // nodes from the path again, the next click goes on from the last node; the undo of the AddPath (the path is gone)
    // is "no path yet" - the next click is the first node again, no command
    ShapesTestFixture fixture(ShapesTestHelper::createDocument(""));
    QVERIFY(fixture.showPage());
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::PEN)));
    const QPoint a = fixture.pixel(QPointF(20, 20));
    const QPoint b = fixture.pixel(QPointF(80, 20));
    const QPoint c = fixture.pixel(QPointF(80, 80));
    const QPoint d = fixture.pixel(QPointF(20, 80));
    fixture.click(a);
    fixture.click(b);
    fixture.click(c);
    QCOMPARE(fixture.undoCount(), size_t(2));
    const NodeReference path = ShapesTestHelper::getPaths(fixture.context).front();

    QVERIFY(fixture.context->getSession()->undo().has_value());
    QCoreApplication::processEvents();
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::PEN));
    QCOMPARE(fixture.tool()->getSelectionInfo().subtitle, QStringLiteral("2 node(s)"));
    fixture.click(d);
    QCOMPARE(ShapesTestHelper::getEndPoints(ShapesTestHelper::getData(fixture.context, path).path), std::vector<QPointF>({ fixture.point(a), fixture.point(b), fixture.point(d) }));

    QVERIFY(fixture.context->getSession()->undo().has_value());
    QVERIFY(fixture.context->getSession()->undo().has_value());
    QCoreApplication::processEvents();
    QVERIFY(ShapesTestHelper::getPaths(fixture.context).empty());
    QVERIFY(fixture.tool()->getSelectionInfo().subtitle.isEmpty());
    const size_t steps = fixture.undoCount();
    fixture.click(a);
    QCOMPARE(fixture.undoCount(), steps);
    QVERIFY(ShapesTestHelper::getPaths(fixture.context).empty());
    QCOMPARE(fixture.tool()->getSelectionInfo().subtitle, QStringLiteral("1 node(s)"));
}

void AppToolContentShapesTest::nodeKeys()
{
    // The keyboard in the node mode (the plan names no keys): Tab / Shift+Tab select the next /
    // the previous node, the arrows move the selected nodes by 1 pt (Shift: 10 pt) in the directions of the screen - the
    // steps of the arrows of one node are one step of Undo (the merging of EditPath)
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("20 20 m 80 20 l 80 80 l S"));
    QVERIFY(fixture.showPage());
    fixture.window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(fixture.window));
    fixture.view()->setFocus();
    const NodeReference path = ShapesTestHelper::getPaths(fixture.context).front();
    pdf::PDFAppEditContentNodeTool* tool = fixture.startNodes(path);
    QVERIFY(tool);
    fixture.viewKey(Qt::Key_Tab);
    QCOMPARE(tool->getCurrentNode(), 0);
    fixture.viewKey(Qt::Key_Tab);
    QCOMPARE(tool->getCurrentNode(), 1);
    fixture.viewKey(Qt::Key_Backtab, Qt::ShiftModifier);
    QCOMPARE(tool->getCurrentNode(), 0);
    QCOMPARE(tool->getSelectedNodes(), std::set<size_t>({ 0 }));
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::NODES));

    fixture.viewKey(Qt::Key_Right);
    fixture.viewKey(Qt::Key_Right);
    fixture.viewKey(Qt::Key_Up, Qt::ShiftModifier);
    QVERIFY(ShapesTestHelper::isSame(ShapesTestHelper::getEndPoints(ShapesTestHelper::getData(fixture.context, path).path)[0], QPointF(22, 30)));
    QCOMPARE(fixture.undoCount(), size_t(1));
}

void AppToolContentShapesTest::textsOfTheSelectedObjects()
{
    // The texts of the frames -path-selected, -path-operations, -clip-made, -clip-edit word by word (the names of the
    // mock-ups, "Table rules", are no data of a PDF): the status of Select, the card Selection, the label "Key object"
    // over the frame of the key object, the icon of the mode pill
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("20 20 m 80 20 l 30 30 m 40 40 l S 100 100 50 50 re f"));
    QVERIFY(fixture.showPage());
    fixture.createStack();
    const std::vector<NodeReference> paths = ShapesTestHelper::getPaths(fixture.context);
    pdf::PDFAppEditContentSelectionItem* frames = fixture.canvas->getScene()->getSelectionItem();
    QVERIFY(frames);

    fixture.context->getSelection()->setNode(paths[0]);
    QVERIFY(fixture.settle());
    QCOMPARE(fixture.controller()->getStatusText(), QStringLiteral("Path selected · drag to move · double-click or Enter edits its nodes"));
    QCOMPARE(fixture.find<pdf::PDFLabel>("editContentSelectionTitle")->text(), QStringLiteral("Path · 2 segment(s)"));
    QCOMPARE(fixture.find<pdf::PDFLabel>("editContentSelectionSubtitle")->text(), QStringLiteral("open subpaths · stroke only"));
    QVERIFY(frames->getKeyLabel().isEmpty());

    fixture.context->getSelection()->setNodes({ paths[0], paths[1] });
    QVERIFY(fixture.settle());
    QCOMPARE(fixture.controller()->getStatusText(), QStringLiteral("2 path(s) selected · path operations are in the Arrange card · the result keeps the look of the key object"));
    QCOMPARE(fixture.find<pdf::PDFLabel>("editContentSelectionSubtitle")->text(), QStringLiteral("Path, Path Rectangle"));
    QCOMPARE(frames->getKeyLabel(), QStringLiteral("Key object"));

    // The node mode: the pill with its icon
    QVERIFY(fixture.startNodes(paths[0]));
    QCoreApplication::processEvents();
    QCOMPARE(fixture.canvas->getModeLabelText(), QStringLiteral("Editing nodes"));
    QCOMPARE(fixture.canvas->getModeLabelIconName(), QStringLiteral("node-edit"));
    fixture.controller()->activateSelectTool();
    QCoreApplication::processEvents();
    QVERIFY(fixture.canvas->getModeLabelIconName().isEmpty());

    // A clipping group made by the tool Clipping Path around the rectangle: -clip-made
    fixture.context->getSelection()->setNode(paths[1]);
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::CLIPPING_PATH)));
    fixture.drag(fixture.pixel(QPointF(90, 160)), fixture.pixel(QPointF(160, 90)));
    QCOMPARE(fixture.undoCount(), size_t(1));
    const NodeReference group = ShapesTestParts::getClippingGroups(fixture.context).front();
    fixture.context->getSelection()->setNode(group);
    QVERIFY(fixture.settle());
    QCOMPARE(fixture.controller()->getStatusText(), QStringLiteral("Clipping group made · the drawn rectangle is its clipping path · double-click the group to enter it"));
    QCOMPARE(fixture.find<pdf::PDFLabel>("editContentSelectionTitle")->text(), QStringLiteral("Clipping group · 1 object(s)"));
    QVERIFY(fixture.find<pdf::PDFLabel>("editContentSelectionSubtitle")->text().startsWith(QStringLiteral("Clipped by Rectangle · ")));

    // A clipping group of the document; its path edited (-clip-edit)
    ShapesTestFixture loaded(ShapesTestHelper::createDocument("q 10 10 50 50 re W n 1 0 0 rg 0 0 100 100 re f Q"));
    QVERIFY(loaded.showPage());
    const NodeReference loadedGroup = ShapesTestParts::getClippingGroups(loaded.context).front();
    loaded.context->getSelection()->setNode(loadedGroup);
    QCoreApplication::processEvents();
    QCOMPARE(loaded.controller()->getStatusText(), QStringLiteral("Clipping group selected · Enter enters the group · its clipping path is shown dashed"));
    QVERIFY(loaded.context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::EDIT_CLIPPING_PATH)));
    QCoreApplication::processEvents();
    pdf::PDFAppEditContentNodeTool* tool = dynamic_cast<pdf::PDFAppEditContentNodeTool*>(loaded.tool());
    QVERIFY(tool);
    tool->setSelectedNodes({ 2 }, 2);
    QCOMPARE(tool->getSelectionInfo().subtitle, QStringLiteral("Rectangle · 4 node(s) · closed · node 3 selected"));
    QCOMPARE(tool->getSelectionInfo().path, QStringList({ QStringLiteral("Page 1"), QStringLiteral("…"), QStringLiteral("Clipping path"), QStringLiteral("Node 3") }));

    // The size of a shape on the canvas is a number of the locale of the user interface (the group separator of the
    // frames: "Page 3 of 1,592")
    QCOMPARE(pdf::PDFAppEditContentShapeTools::formatSize(QSizeF(1234.4, 38.6)), QStringLiteral("1,234 × 39 pt"));

    // An image (-image-selected): the image object of 2 x 2 pixels placed as 40 x 20 pt is placed at the larger of
    // 2 x 72 / 40 = 3.6 and 2 x 72 / 20 = 7.2 ppi, written as a whole number: 7; no note (the editor of an image is the
    // crop, registered here as in the application - the status bar says it)
    ShapesTestFixture image(pdf::PDFDocumentPointer(new pdf::PDFDocument(pdftest::ContentTestDocuments::createImageOrientationsDocument())), &ShapesTestParts::addImages);
    QVERIFY(image.showPage());
    image.createStack();
    const NodeReference picture = pdftest::ContentTestDocuments::findNodeReferences(image.context->getContainer(), pdf::PDFContentNodeKind::Image).front();
    image.context->getSelection()->setNode(picture);
    QVERIFY(image.settle());
    QCOMPARE(image.controller()->getStatusText(), QStringLiteral("Image selected · drag a handle to resize, the proportions are kept · Shift resizes freely · double-click crops it"));
    QCOMPARE(image.find<pdf::PDFLabel>("editContentSelectionSubtitle")->text(), QStringLiteral("2 × 2 px · placed at 7 ppi"));
    QVERIFY(!image.find<pdf::PDFLabel>("editContentSelectionNote")->isVisibleTo(image.stack));
}

void AppToolContentShapesTest::snapTextsInTheTools()
{
    // A snap in the sentence of a tool has no capital (the frames -pen, -new-shape): "Pen: snapped to a corner of Path";
    // the subtitle of the Pen names the kind of the point ("1 node(s) · the next node snaps to a corner"); a corner of
    // a new rectangle aligned with the left edge of an object: "the left edge is aligned with the path". The object is a
    // circle of four curves in the box (100, 100) - (150, 150): the corners of its box are no nodes of it.
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("100 125 m 100 138.8 111.2 150 125 150 c 138.8 150 150 138.8 150 125 c "
                                                               "150 111.2 138.8 100 125 100 c 111.2 100 100 111.2 100 125 c h f"), &ShapesTestParts::addSnapping);
    QVERIFY(fixture.showPage());
    fixture.context->getOptions()->setValue(QString::fromLatin1(Options::SNAP_TO_OBJECTS), true);
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::PEN)));
    fixture.click(fixture.pixel(QPointF(20, 20)));
    fixture.sendMouse(QEvent::MouseMove, fixture.pixel(QPointF(101, 101)), Qt::NoButton, Qt::NoButton);
    QCOMPARE(fixture.tool()->getStatusText(), QStringLiteral("Pen: snapped to a corner of Path · click adds a corner, drag adds a curve · Enter finishes · Backspace removes the last node"));
    QCOMPARE(fixture.tool()->getSelectionInfo().subtitle, QStringLiteral("1 node(s) · the next node snaps to a corner"));
    QVERIFY(fixture.controller()->cancel());

    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::SHAPE_RECTANGLE)));
    fixture.sendMouse(QEvent::MouseButtonPress, fixture.pixel(QPointF(40, 30)), Qt::LeftButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseMove, fixture.pixel(QPointF(102, 60)), Qt::NoButton, Qt::LeftButton);
    QCOMPARE(fixture.tool()->getStatusText(), QStringLiteral("Rectangle: release to finish · the left edge is aligned with the path · Shift keeps a square · Esc cancels"));
    QVERIFY(fixture.controller()->cancel());
    fixture.sendMouse(QEvent::MouseButtonRelease, fixture.pixel(QPointF(102, 60)), Qt::LeftButton, Qt::NoButton);
}

void AppToolContentShapesTest::nodeDeleteDuringDrag()
{
    // A change of the structure of the nodes ends a drag in progress: the drag never goes on over the nodes of the
    // press, so a later move or the release never writes a removed node back.
    using H = ShapesTestHelper;

    // Delete (the application command edit.delete, through the view) while the node (80, 20) of "20 20 m 80 20 l 80 80
    // l 20 80 l S" is dragged: the node goes - "20 20 m 80 80 l 20 80 l S", one step of Undo; a move and the release
    // after it change nothing, the tool shows the three nodes of the document
    ShapesTestFixture fixture(H::createDocument("20 20 m 80 20 l 80 80 l 20 80 l S"), &ShapesTestParts::addMenus);
    QVERIFY(fixture.showPage());
    const NodeReference path = H::getPaths(fixture.context).front();
    fixture.context->getSelection()->setNode(path);
    pdf::PDFAppEditContentNodeTool* tool = fixture.startNodes(path);
    QVERIFY(tool);
    const std::vector<QPointF> original({ QPointF(20, 20), QPointF(80, 20), QPointF(80, 80), QPointF(20, 80) });
    const std::vector<QPointF> removed({ QPointF(20, 20), QPointF(80, 80), QPointF(20, 80) });
    const QPoint node = fixture.pixel(QPointF(80, 20));
    fixture.sendMouse(QEvent::MouseButtonPress, node, Qt::LeftButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseMove, node + QPoint(10, -10), Qt::NoButton, Qt::LeftButton);
    QVERIFY(tool->isDragActive());
    fixture.viewKey(Qt::Key_Delete);
    QCOMPARE(fixture.undoCount(), size_t(1));
    QCOMPARE(H::getEndPoints(H::getData(fixture.context, path).path), removed);
    QVERIFY(!tool->isDragActive());
    fixture.sendMouse(QEvent::MouseMove, node + QPoint(20, -20), Qt::NoButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseButtonRelease, node + QPoint(20, -20), Qt::LeftButton, Qt::NoButton);
    QCoreApplication::processEvents();
    QCOMPARE(fixture.undoCount(), size_t(1));
    QCOMPARE(H::getEndPoints(H::getData(fixture.context, path).path), removed);
    QCOMPARE(H::getEndPoints(tool->getNodePath().toPath()), removed);

    // The next edit starts from the nodes of the document: the first node moved by the arrow Right (1 pt) - three nodes
    tool->setSelectedNodes({ 0 }, 0);
    fixture.viewKey(Qt::Key_Right);
    QCOMPARE(fixture.undoCount(), size_t(2));
    QCOMPARE(H::getEndPoints(H::getData(fixture.context, path).path), std::vector<QPointF>({ QPointF(21, 20), QPointF(80, 80), QPointF(20, 80) }));

    // An undo during a drag (another version of the nodes): the drag ends, the release writes nothing - the document
    // keeps the nodes of the undo
    const QPoint corner = fixture.pixel(QPointF(80, 80));
    fixture.sendMouse(QEvent::MouseButtonPress, corner, Qt::LeftButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseMove, corner + QPoint(10, 10), Qt::NoButton, Qt::LeftButton);
    QVERIFY(tool->isDragActive());
    QVERIFY(fixture.context->getSession()->undo().has_value());
    QVERIFY(fixture.context->getSession()->undo().has_value());
    QCoreApplication::processEvents();
    QVERIFY(!tool->isDragActive());
    fixture.sendMouse(QEvent::MouseMove, corner + QPoint(20, 20), Qt::NoButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseButtonRelease, corner + QPoint(20, 20), Qt::LeftButton, Qt::NoButton);
    QCoreApplication::processEvents();
    QCOMPARE(fixture.context->getSession()->getUndoStack()->getPosition(), size_t(0));
    QCOMPARE(fixture.undoCount(), size_t(2));
    QCOMPARE(H::getEndPoints(H::getData(fixture.context, path).path), original);
    QCOMPARE(H::getEndPoints(tool->getNodePath().toPath()), original);

    // Backspace (the key of the tool) while the outgoing control point of the smooth node (80, 20) of two curves is
    // dragged: the node goes and the two curves become one from (20, 20) to (140, 20) with the outer control points
    // (40, 40) and (120, 0); the dragged control point is not written, a move and the release change nothing
    ShapesTestFixture curve(H::createDocument("20 20 m 40 40 60 40 80 20 c 100 0 120 0 140 20 c S"), &ShapesTestParts::addMenus);
    QVERIFY(curve.showPage());
    const NodeReference curvePath = H::getPaths(curve.context).front();
    curve.context->getSelection()->setNode(curvePath);
    pdf::PDFAppEditContentNodeTool* curveTool = curve.startNodes(curvePath);
    QVERIFY(curveTool);
    curve.click(curve.pixel(QPointF(80, 20)));
    QCOMPARE(curveTool->getCurrentNode(), 1);
    const QPoint control = curve.pixel(QPointF(100, 0));
    curve.sendMouse(QEvent::MouseButtonPress, control, Qt::LeftButton, Qt::LeftButton);
    curve.sendMouse(QEvent::MouseMove, control + QPoint(10, 10), Qt::NoButton, Qt::LeftButton);
    QVERIFY(curveTool->isDragActive());
    curve.viewKey(Qt::Key_Backspace);
    QCOMPARE(curve.undoCount(), size_t(1));
    const pdf::PDFContentPath& joined = H::getData(curve.context, curvePath).path;
    QCOMPARE(joined.getSegments().size(), size_t(2));
    QCOMPARE(joined.getSegments()[1].type, pdf::PDFContentPath::SegmentType::CurveTo);
    QCOMPARE(joined.getSegments()[1].points[0], QPointF(40, 40));
    QCOMPARE(joined.getSegments()[1].points[1], QPointF(120, 0));
    QCOMPARE(joined.getSegments()[1].points[2], QPointF(140, 20));
    curve.sendMouse(QEvent::MouseMove, control + QPoint(20, 20), Qt::NoButton, Qt::LeftButton);
    curve.sendMouse(QEvent::MouseButtonRelease, control + QPoint(20, 20), Qt::LeftButton, Qt::NoButton);
    QCoreApplication::processEvents();
    QCOMPARE(curve.undoCount(), size_t(1));
    QCOMPARE(H::getData(curve.context, curvePath).path.getSegments().size(), size_t(2));
    QCOMPARE(curveTool->getNodePath().getNodeCount(), size_t(2));

    // The removal starts from the nodes of the document, not from the dragged ones: "20 20 m 80 20 l 20 60 m 50 60 l 80
    // 60 l S", the nodes (20, 20) (of a subpath of two nodes: it cannot go) and (50, 60) selected, (20, 20) dragged
    // (both move), Delete: only (50, 60) goes, (20, 20) stays where it was - "20 20 m 80 20 l 20 60 m 80 60 l"
    ShapesTestFixture two(H::createDocument("20 20 m 80 20 l 20 60 m 50 60 l 80 60 l S"), &ShapesTestParts::addMenus);
    QVERIFY(two.showPage());
    const NodeReference twoPath = H::getPaths(two.context).front();
    two.context->getSelection()->setNode(twoPath);
    pdf::PDFAppEditContentNodeTool* twoTool = two.startNodes(twoPath);
    QVERIFY(twoTool);
    const QPoint start = two.pixel(QPointF(20, 20));
    two.click(start);
    two.click(two.pixel(QPointF(50, 60)), Qt::ShiftModifier);
    QCOMPARE(twoTool->getSelectedNodes(), std::set<size_t>({ 0, 3 }));
    two.sendMouse(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    two.sendMouse(QEvent::MouseMove, start + QPoint(10, -10), Qt::NoButton, Qt::LeftButton);
    two.viewKey(Qt::Key_Delete);
    two.sendMouse(QEvent::MouseButtonRelease, start + QPoint(10, -10), Qt::LeftButton, Qt::NoButton);
    QCoreApplication::processEvents();
    QCOMPARE(two.undoCount(), size_t(1));
    QCOMPARE(H::getEndPoints(H::getData(two.context, twoPath).path), std::vector<QPointF>({ QPointF(20, 20), QPointF(80, 20), QPointF(20, 60), QPointF(80, 60) }));
}

void AppToolContentShapesTest::nodeTabLeavesTheNodes()
{
    // Tab after the last node and Shift+Tab before the first one leave the canvas to the next / the previous widget
    // of the focus chain (no wrap: no trap of the keyboard); the mode, its node and the selection stay. Tab during a
    // drag does nothing: the drag goes on, its release is one command.
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("20 20 m 80 20 l 80 80 l S 100 100 20 20 re f"));
    QLineEdit* next = new QLineEdit(fixture.window);
    fixture.window->layout()->addWidget(next);
    QVERIFY(fixture.showPage());
    fixture.window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(fixture.window));
    const NodeReference path = ShapesTestHelper::getPaths(fixture.context).front();
    fixture.context->getSelection()->setNode(path);
    pdf::PDFAppEditContentNodeTool* tool = fixture.startNodes(path);
    QVERIFY(tool);
    fixture.view()->setFocus();
    QVERIFY(fixture.view()->hasFocus());

    fixture.viewKey(Qt::Key_Tab);
    fixture.viewKey(Qt::Key_Tab);
    fixture.viewKey(Qt::Key_Tab);
    QCOMPARE(tool->getCurrentNode(), 2);
    QVERIFY(fixture.view()->hasFocus());
    fixture.viewKey(Qt::Key_Tab);
    QVERIFY(!fixture.view()->hasFocus());
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::NODES));
    QCOMPARE(tool->getCurrentNode(), 2);
    QCOMPARE(fixture.context->getSelection()->getNodes(), std::vector<NodeReference>({ path }));

    fixture.view()->setFocus();
    fixture.viewKey(Qt::Key_Backtab, Qt::ShiftModifier);
    fixture.viewKey(Qt::Key_Backtab, Qt::ShiftModifier);
    QCOMPARE(tool->getCurrentNode(), 0);
    QVERIFY(fixture.view()->hasFocus());
    fixture.viewKey(Qt::Key_Backtab, Qt::ShiftModifier);
    QVERIFY(!fixture.view()->hasFocus());
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::NODES));
    QCOMPARE(tool->getCurrentNode(), 0);
    QCOMPARE(fixture.context->getSelection()->getNodes(), std::vector<NodeReference>({ path }));

    // Tab during a drag of the node (80, 20) by (10, -20) px: nothing; the release moves that node (one step)
    fixture.view()->setFocus();
    const QPoint node = fixture.pixel(QPointF(80, 20));
    const QPoint to = node + QPoint(10, -20);
    fixture.sendMouse(QEvent::MouseButtonPress, node, Qt::LeftButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseMove, node + QPoint(5, -10), Qt::NoButton, Qt::LeftButton);
    fixture.viewKey(Qt::Key_Tab);
    QVERIFY(tool->isDragActive());
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::NODES));
    QCOMPARE(tool->getCurrentNode(), 1);
    QCOMPARE(fixture.context->getSelection()->getNodes(), std::vector<NodeReference>({ path }));
    fixture.sendMouse(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
    QCoreApplication::processEvents();
    QCOMPARE(fixture.undoCount(), size_t(1));
    const std::vector<QPointF> points = ShapesTestHelper::getEndPoints(ShapesTestHelper::getData(fixture.context, path).path);
    QCOMPARE(points.size(), size_t(3));
    QVERIFY(ShapesTestHelper::isSame(points[1], QPointF(80, 20) + (fixture.point(to) - fixture.point(node)), 1e-4));
    QCOMPARE(points[2], QPointF(80, 80));
}

void AppToolContentShapesTest::nodeModeEndsBySelectAll()
{
    // Select All (Ctrl+A, the application command through the view) in the node mode selects every object: the
    // selection is more than the edited path - the cards would act on all of them -, so the mode ends (Select)
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("20 20 m 80 20 l 80 80 l S 100 100 20 20 re f"), &ShapesTestParts::addMenus);
    QVERIFY(fixture.showPage());
    const std::vector<NodeReference> paths = ShapesTestHelper::getPaths(fixture.context);
    fixture.context->getSelection()->setNode(paths[0]);
    QVERIFY(fixture.startNodes(paths[0]));
    fixture.viewKey(Qt::Key_A, Qt::ControlModifier);
    QCOMPARE(fixture.context->getSelection()->getNodes().size(), size_t(2));
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::SELECT));
}

void AppToolContentShapesTest::clippingToolTakesLines()
{
    // Without a selection the tool clips everything the shape covers - also an object whose box
    // (without the line width) has no height or no width: a horizontal line, a vertical line, a dot (a path of one
    // point, painted by the round cap). The shape (0, 0) - (70, 50) covers the square (10, 10, 30, 30), the line y = 25
    // from x = 5 to 60, the line x = 65 from y = 5 to 45 and the dot (50, 45); the square (100, 100) stays outside.
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("1 0 0 rg 10 10 30 30 re f 0 G 5 25 m 60 25 l S 65 5 m 65 45 l S 1 J 5 w 50 45 m 50 45 l S "
                                                               "100 100 30 30 re f"));
    QVERIFY(fixture.showPage());
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::CLIPPING_PATH)));
    fixture.drag(fixture.pixel(QPointF(0, 50)), fixture.pixel(QPointF(70, 0)));
    QCOMPARE(fixture.undoCount(), size_t(1));
    const std::vector<NodeReference> groups = ShapesTestParts::getClippingGroups(fixture.context);
    QCOMPARE(groups.size(), size_t(1));
    QCOMPARE(fixture.context->getContainer()->getNode(groups.front().node)->getChildren().size(), size_t(5));      // the clip and the four objects
    for (const NodeReference& reference : ShapesTestHelper::getPaths(fixture.context))
    {
        QRectF rectangle;
        if (ShapesTestHelper::getData(fixture.context, reference).path.isRectangle(&rectangle) && rectangle.left() > 90.0)
        {
            QCOMPARE(ShapesTestParts::getParent(fixture.context, reference), fixture.context->getContainer()->getRoot()->getId());
        }
    }

    // A group (q ... Q) holding the square and the horizontal line, and a square outside of it, all covered by the shape
    // (0, 0) - (150, 150): the group and the square are clipped together (the line is covered, so the group holds no
    // uncovered object - no refusal)
    ShapesTestFixture group(ShapesTestHelper::createDocument("q 10 10 30 30 re f 5 25 m 60 25 l S Q 100 100 30 30 re f"));
    QVERIFY(group.showPage());
    QSignalSpy notices(group.context.data(), &Context::noticeRequested);
    QVERIFY(group.controller()->activateTool(QString::fromLatin1(ToolIds::CLIPPING_PATH)));
    group.drag(group.pixel(QPointF(0, 150)), group.pixel(QPointF(150, 0)));
    QVERIFY(notices.isEmpty());
    QCOMPARE(group.undoCount(), size_t(1));
    const std::vector<NodeReference> clipping = ShapesTestParts::getClippingGroups(group.context);
    QCOMPARE(clipping.size(), size_t(1));
    QCOMPARE(group.context->getContainer()->getNode(clipping.front().node)->getChildren().size(), size_t(3));      // the clip, the group, the square
}

void AppToolContentShapesTest::clippingToolClipBetweenObjects()
{
    // Without a selection, a clip set without q (it clips everything painted after it) between the covered objects: the
    // objects behind it would lose it in the clipping group - the tool refuses with its own text, which says what to
    // select (the user selected nothing and does not see the clip); nothing changes
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("10 10 30 30 re f 0 0 200 200 re W n 20 20 30 30 re f"));
    QVERIFY(fixture.showPage());
    QSignalSpy notices(fixture.context.data(), &Context::noticeRequested);
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::CLIPPING_PATH)));
    fixture.drag(fixture.pixel(QPointF(0, 60)), fixture.pixel(QPointF(60, 0)));
    QCOMPARE(fixture.undoCount(), size_t(0));
    QVERIFY(ShapesTestParts::getClippingGroups(fixture.context).empty());
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.front().front().value<pdf::PDFAppEditContentNoticeRequest>().text,
             QStringLiteral("The shape covers objects on both sides of a clipping path, which clips everything painted after it. Select only the objects painted "
                            "before it, or only those painted after it, then draw the shape again."));
}

void AppToolContentShapesTest::penCurveNodeByDrag()
{
    // A drag of the Pen adds a smooth node (the frame -pen: "drag adds a curve"): its outgoing control point is where
    // the drag ended, the incoming one its mirror. a = (20, 20) clicked, b = (80, 20) pressed and dragged by d (20 px to
    // the right), c = (80, 80) clicked: m a, c a (b - d) b (a is a corner: its outgoing control point is a), then
    // c (b + d) c c (c is a corner: its incoming control point is c)
    using H = ShapesTestHelper;
    ShapesTestFixture fixture(H::createDocument(""));
    QVERIFY(fixture.showPage());
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::PEN)));
    const QPoint a = fixture.pixel(QPointF(20, 20));
    const QPoint b = fixture.pixel(QPointF(80, 20));
    const QPoint c = fixture.pixel(QPointF(80, 80));
    const QPointF pa = fixture.point(a);
    const QPointF pb = fixture.point(b);
    const QPointF pc = fixture.point(c);
    const QPointF d = fixture.point(b + QPoint(20, 0)) - pb;

    fixture.click(a);
    fixture.drag(b, b + QPoint(20, 0));
    QCOMPARE(fixture.undoCount(), size_t(1));
    const NodeReference path = H::getPaths(fixture.context).front();
    std::vector<pdf::PDFContentPath::Segment> segments = H::getData(fixture.context, path).path.getSegments();
    QCOMPARE(segments.size(), size_t(2));
    QCOMPARE(segments[1].type, pdf::PDFContentPath::SegmentType::CurveTo);
    QCOMPARE(segments[1].points[0], pa);
    QCOMPARE(segments[1].points[1], pb - d);
    QCOMPARE(segments[1].points[2], pb);

    fixture.click(c);
    QCOMPARE(fixture.undoCount(), size_t(2));
    segments = H::getData(fixture.context, path).path.getSegments();
    QCOMPARE(segments.size(), size_t(3));
    QCOMPARE(segments[2].type, pdf::PDFContentPath::SegmentType::CurveTo);
    QCOMPARE(segments[2].points[0], pb + d);
    QCOMPARE(segments[2].points[1], pc);
    QCOMPARE(segments[2].points[2], pc);
}

void AppToolContentShapesTest::penUndoRedoOfCurve()
{
    // An undo and a redo in the middle of the Pen keep the drawing, and the nodes read again from the path keep their
    // control points: a, b (a curve node by a drag by d), c, e drawn; undo (e goes): 3 nodes; redo (e back): 4 nodes;
    // undo again, then a click f continues from c - the path is m a, c a (b - d) b, c (b + d) c c, l f (the curve
    // through b unchanged, c - f a line of two corners)
    using H = ShapesTestHelper;
    ShapesTestFixture fixture(H::createDocument(""));
    QVERIFY(fixture.showPage());
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::PEN)));
    const QPoint a = fixture.pixel(QPointF(20, 20));
    const QPoint b = fixture.pixel(QPointF(80, 20));
    const QPoint c = fixture.pixel(QPointF(80, 80));
    const QPoint e = fixture.pixel(QPointF(20, 80));
    const QPoint f = fixture.pixel(QPointF(50, 120));
    const QPointF pb = fixture.point(b);
    const QPointF d = fixture.point(b + QPoint(20, 0)) - pb;
    fixture.click(a);
    fixture.drag(b, b + QPoint(20, 0));
    fixture.click(c);
    fixture.click(e);
    QCOMPARE(fixture.undoCount(), size_t(3));
    const NodeReference path = H::getPaths(fixture.context).front();

    QVERIFY(fixture.context->getSession()->undo().has_value());
    QCoreApplication::processEvents();
    QCOMPARE(fixture.tool()->getSelectionInfo().subtitle, QStringLiteral("3 node(s)"));
    QVERIFY(fixture.context->getSession()->redo().has_value());
    QCoreApplication::processEvents();
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::PEN));
    QCOMPARE(fixture.tool()->getSelectionInfo().subtitle, QStringLiteral("4 node(s)"));
    QVERIFY(fixture.context->getSession()->undo().has_value());
    QCoreApplication::processEvents();

    fixture.click(f);
    const std::vector<pdf::PDFContentPath::Segment> segments = H::getData(fixture.context, path).path.getSegments();
    QCOMPARE(segments.size(), size_t(4));
    QCOMPARE(segments[1].type, pdf::PDFContentPath::SegmentType::CurveTo);
    QCOMPARE(segments[1].points[1], pb - d);
    QCOMPARE(segments[2].type, pdf::PDFContentPath::SegmentType::CurveTo);
    QCOMPARE(segments[2].points[0], pb + d);
    QCOMPARE(segments[2].points[2], fixture.point(c));
    QCOMPARE(segments[3].type, pdf::PDFContentPath::SegmentType::LineTo);
    QCOMPARE(segments[3].points[0], fixture.point(f));
}

void AppToolContentShapesTest::penDoubleClickFinishes()
{
    // A double click finishes the path (the note of the frame -pen): its first click adds the node, the drawing ends
    // (Select, without Multiple); the path is open
    using H = ShapesTestHelper;
    ShapesTestFixture fixture(H::createDocument(""));
    QVERIFY(fixture.showPage());
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::PEN)));
    const QPoint a = fixture.pixel(QPointF(20, 20));
    const QPoint b = fixture.pixel(QPointF(80, 20));
    const QPoint c = fixture.pixel(QPointF(80, 80));
    fixture.click(a);
    fixture.click(b);
    fixture.doubleClick(c);
    QCOMPARE(fixture.undoCount(), size_t(2));
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::SELECT));
    const std::vector<NodeReference> paths = H::getPaths(fixture.context);
    QCOMPARE(paths.size(), size_t(1));
    const pdf::PDFContentPath& path = H::getData(fixture.context, paths.front()).path;
    QCOMPARE(H::getEndPoints(path), std::vector<QPointF>({ fixture.point(a), fixture.point(b), fixture.point(c) }));
    QVERIFY(path.getSegments().back().type != pdf::PDFContentPath::SegmentType::Close);
}

void AppToolContentShapesTest::penPageChangeAndPreview()
{
    // A page change and Preview while the Pen draws end the drawing (Select) and keep the path; the Pen chosen again
    // starts a new drawing - its first click is a state of the tool (no command), the old path keeps its two nodes
    using H = ShapesTestHelper;
    ShapesTestFixture fixture(ShapesTestParts::createTwoPageDocument(""));
    QVERIFY(fixture.showPage());
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::PEN)));
    const QPoint a = fixture.pixel(QPointF(20, 20));
    const QPoint b = fixture.pixel(QPointF(80, 20));
    fixture.click(a);
    fixture.click(b);
    QCOMPARE(fixture.undoCount(), size_t(1));

    QVERIFY(ShapesTestParts::showPage(&fixture, 1));
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::SELECT));
    QVERIFY(fixture.showPage());
    QCOMPARE(H::getPaths(fixture.context).size(), size_t(1));
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::PEN)));
    fixture.click(fixture.pixel(QPointF(120, 120)));
    QCOMPARE(fixture.undoCount(), size_t(1));
    QCOMPARE(fixture.tool()->getSelectionInfo().subtitle, QStringLiteral("1 node(s)"));
    QCOMPARE(H::getEndPoints(H::getData(fixture.context, H::getPaths(fixture.context).front()).path), std::vector<QPointF>({ fixture.point(a), fixture.point(b) }));

    // Preview: Select; after it the Pen starts again
    fixture.context->setPreviewActive(true);
    QCoreApplication::processEvents();
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::SELECT));
    fixture.context->setPreviewActive(false);
    QCoreApplication::processEvents();
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::PEN)));
    QVERIFY(fixture.tool()->getSelectionInfo().subtitle.isEmpty());
    fixture.click(fixture.pixel(QPointF(120, 150)));
    QCOMPARE(fixture.undoCount(), size_t(1));
    fixture.click(fixture.pixel(QPointF(160, 150)));
    QCOMPARE(fixture.undoCount(), size_t(2));
    QCOMPARE(H::getPaths(fixture.context).size(), size_t(2));
}

void AppToolContentShapesTest::nodeDragOfSelectedNodes()
{
    // A drag of a selected node moves all selected nodes by the same vector, one step of Undo: (80, 20) clicked, (80, 80)
    // added by Shift+click, the node (80, 20) dragged by d (10, -10 px): both moved by d, the others stay
    using H = ShapesTestHelper;
    ShapesTestFixture fixture(H::createDocument("20 20 m 80 20 l 80 80 l 20 80 l S"));
    QVERIFY(fixture.showPage());
    const NodeReference path = H::getPaths(fixture.context).front();
    pdf::PDFAppEditContentNodeTool* tool = fixture.startNodes(path);
    QVERIFY(tool);
    const QPoint first = fixture.pixel(QPointF(80, 20));
    fixture.click(first);
    fixture.click(fixture.pixel(QPointF(80, 80)), Qt::ShiftModifier);
    QCOMPARE(tool->getSelectedNodes(), std::set<size_t>({ 1, 2 }));
    const QPoint to = first + QPoint(10, -10);
    const QPointF d = fixture.point(to) - fixture.point(first);
    fixture.drag(first, to);
    QCOMPARE(fixture.undoCount(), size_t(1));
    const std::vector<QPointF> points = H::getEndPoints(H::getData(fixture.context, path).path);
    QCOMPARE(points.size(), size_t(4));
    QCOMPARE(points[0], QPointF(20, 20));
    QVERIFY(H::isSame(points[1], QPointF(80, 20) + d, 1e-4));
    QVERIFY(H::isSame(points[2], QPointF(80, 80) + d, 1e-4));
    QCOMPARE(points[3], QPointF(20, 80));
}

void AppToolContentShapesTest::nodeEscapeDuringDrag()
{
    // Esc during a drag of a node puts the nodes back and ends only the drag: no command, the mode stays; the release
    // after it changes nothing; Esc again ends the mode. (Esc is the controller's cancel - the chain of Esc of the
    // window calls it, KE.16; the view does not route the key.)
    using H = ShapesTestHelper;
    ShapesTestFixture fixture(H::createDocument("20 20 m 80 20 l 80 80 l S"));
    QVERIFY(fixture.showPage());
    const NodeReference path = H::getPaths(fixture.context).front();
    pdf::PDFAppEditContentNodeTool* tool = fixture.startNodes(path);
    QVERIFY(tool);
    const std::vector<QPointF> original({ QPointF(20, 20), QPointF(80, 20), QPointF(80, 80) });
    const QPoint node = fixture.pixel(QPointF(80, 20));
    fixture.sendMouse(QEvent::MouseButtonPress, node, Qt::LeftButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseMove, node + QPoint(15, -15), Qt::NoButton, Qt::LeftButton);
    QVERIFY(H::getEndPoints(tool->getNodePath().toPath()) != original);
    QVERIFY(fixture.controller()->cancel());
    QCoreApplication::processEvents();
    QVERIFY(!tool->isDragActive());
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::NODES));
    QCOMPARE(H::getEndPoints(tool->getNodePath().toPath()), original);
    fixture.sendMouse(QEvent::MouseMove, node + QPoint(25, -25), Qt::NoButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseButtonRelease, node + QPoint(25, -25), Qt::LeftButton, Qt::NoButton);
    QCoreApplication::processEvents();
    QCOMPARE(fixture.undoCount(), size_t(0));
    QCOMPARE(H::getEndPoints(H::getData(fixture.context, path).path), original);
    QVERIFY(fixture.controller()->cancel());
    QCoreApplication::processEvents();
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(ToolIds::SELECT));
}

void AppToolContentShapesTest::nextShapeCapJoinDash()
{
    // The card Fill and stroke of a creation tool sets the cap, the join and the dash of the next shape (options, no
    // command) by the keyboard of its combo boxes: Butt -> Round (1 J), Miter -> Round -> Bevel (2 j), Solid -> Dashed
    // ([3 3] 0 d, in the units of the line); the next rectangle has them in its override
    ShapesTestFixture fixture(ShapesTestHelper::createDocument(""));
    QVERIFY(fixture.showPage());
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::SHAPE_RECTANGLE)));
    fixture.createStack();
    pdf::PDFComboBox* cap = fixture.find<pdf::PDFComboBox>("editContentCap");
    QVERIFY(cap && cap->isEnabled());
    QTest::keyClick(cap, Qt::Key_Down);
    QVERIFY(fixture.settle());
    pdf::PDFComboBox* join = fixture.find<pdf::PDFComboBox>("editContentJoin");
    QTest::keyClick(join, Qt::Key_Down);
    QTest::keyClick(join, Qt::Key_Down);
    QVERIFY(fixture.settle());
    pdf::PDFComboBox* dash = fixture.find<pdf::PDFComboBox>("editContentDash");
    QTest::keyClick(dash, Qt::Key_Down);
    QVERIFY(fixture.settle());
    const pdf::PDFAppEditContentOptions* options = fixture.context->getOptions();
    QCOMPARE(options->getValue(QString::fromLatin1(Options::NEXT_SHAPE_LINE_CAP)).toInt(), 1);
    QCOMPARE(options->getValue(QString::fromLatin1(Options::NEXT_SHAPE_LINE_JOIN)).toInt(), 2);
    QCOMPARE(options->getValue(QString::fromLatin1(Options::NEXT_SHAPE_DASH)).toString(), QStringLiteral("3 3"));
    QCOMPARE(fixture.undoCount(), size_t(0));

    fixture.drag(fixture.pixel(QPointF(100, 150)), fixture.pixel(QPointF(150, 120)));
    const std::vector<NodeReference> paths = ShapesTestHelper::getPaths(fixture.context);
    QCOMPARE(paths.size(), size_t(1));
    const pdf::PDFContentNode::Data& data = ShapesTestHelper::getData(fixture.context, paths.front());
    QVERIFY(data.override);
    QCOMPARE(data.override->properties.at(pdf::PDFContentStateProperty::LineCap).integer, 1);
    QCOMPARE(data.override->properties.at(pdf::PDFContentStateProperty::LineJoin).integer, 2);
    const pdf::PDFLineDashPattern& pattern = data.override->properties.at(pdf::PDFContentStateProperty::DashPattern).dash;
    QCOMPARE(pattern.getDashArray(), std::vector<pdf::PDFReal>({ 3.0, 3.0 }));
    QCOMPARE(pattern.getDashOffset(), 0.0);
}

void AppToolContentShapesTest::shapeToolSnaps()
{
    // A shape tool snaps the corner it is pressed at: the ellipse pressed 1.5 pt right of and 1.2 pt below the corner
    // (100, 100) of the square "100 100 50 50 re f" (within the tolerance of the snap) and released at a point far from
    // every candidate has the box from exactly (100, 100) to the released point
    ShapesTestFixture fixture(ShapesTestHelper::createDocument("100 100 50 50 re f"), &ShapesTestParts::addSnapping);
    QVERIFY(fixture.showPage());
    fixture.context->getOptions()->setValue(QString::fromLatin1(Options::SNAP_TO_OBJECTS), true);
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(ToolIds::SHAPE_ELLIPSE)));
    const QPoint press = fixture.pixel(QPointF(101.5, 98.8));
    const QPoint release = fixture.pixel(QPointF(63.3, 37.7));
    QVERIFY(fixture.point(press) != QPointF(100, 100));
    fixture.drag(press, release);
    const std::vector<NodeReference> paths = ShapesTestHelper::getPaths(fixture.context);
    QCOMPARE(paths.size(), size_t(2));
    const QRectF expected = QRectF(QPointF(100, 100), fixture.point(release)).normalized();
    QVERIFY(ShapesTestHelper::isSame(ShapesTestHelper::getData(fixture.context, paths.back()).path.getBoundingBox(), expected, 1e-4));
}

QTEST_MAIN(AppToolContentShapesTest)

#include "tst_apptoolcontentshapestest.moc"
