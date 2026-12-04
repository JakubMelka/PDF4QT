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

// Edit Content, stage E3, package P34, the GUI (zadani_gui.md 4.16, 4.19): the eyedropper
// (pdfappeditcontenttools_eyedropper.*) and the row of the operations with paths of the card Arrange
// (pdfappeditcontentcards_geometry.cpp). Each test has its own registry (Select, the items of the scene, the cards of
// the stack and of the geometry, the entries of P34) and a context over a page written by hand; a canvas in a window
// for the eyedropper, the stack of the cards for the card Arrange. The expected values come from the content of the
// page (ISO 32000-2: re, rg / RG / sc, f / S) and from the frames -eyedropper, -path-operations, never from a run.

#include "appdocumentfixture.h"
#include "contenttestdocuments.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcards_geometry.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentitems.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontenttools_eyedropper.h"
#include "pdfappeditcontentview.h"
#include "pdfapplocale.h"

#include "pdfcontentdisplay.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentundostack.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfthemecolors.h"
#include "pdfthememanager.h"

#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPushButton>
#include <QSignalSpy>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtTest>

#include <cmath>
#include <memory>

using Context = pdf::PDFAppEditContentContext;
using Registry = pdf::PDFAppEditContentRegistry;
using NodeReference = pdf::PDFContentNodeReference;
using Kind = pdf::PDFContentNodeKind;
using Eyedropper = pdf::PDFAppEditContentEyedropperTool;
using EyedropperTools = pdf::PDFAppEditContentEyedropperTools;
using ActionIds = pdf::PDFAppEditContentActionIds;
using ToolIds = pdf::PDFAppEditContentToolIds;

/// A creation tool of the test (the id of the tool Rectangle of P31): what the eyedropper sees before it
class ContentPathsShapeProbeEntry : public pdf::PDFAppEditContentToolEntry
{
public:
    virtual QString getId() const override { return QLatin1String(ToolIds::SHAPE_RECTANGLE); }
    virtual Place getPlace() const override { return Place::ShapeMenu; }
    virtual int getOrder() const override { return 100; }
    virtual QString getTitle() const override { return QStringLiteral("Rectangle"); }
    virtual std::unique_ptr<pdf::PDFAppEditContentTool> createTool(Context* context) const override { return std::make_unique<pdf::PDFAppEditContentTool>(context); }
};

/// Helpers of the test
class ContentPathsTestHelper
{
public:
    ContentPathsTestHelper() = delete;

    static int timeout(int milliseconds) { return milliseconds * pdftest::AppDocumentFixture::getTimeoutFactor(); }

    /// A page [0 0 200 200] of the content with the resources /ColorSpace << /CS0 [/Separation /PANTONE#20286#20C
    /// /DeviceCMYK << /FunctionType 2 /Domain [0 1] /C0 [0 0 0 0] /C1 [1 0.5 0 0] /N 1 >>] >> and the font /F1
    /// (Helvetica)
    static pdf::PDFDocumentPointer createDocument(const QByteArray& content)
    {
        using D = pdftest::ContentTestDocuments;
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(D::createDocument(content, [](pdf::PDFDocumentBuilder* builder)
        {
            const pdf::PDFObject function = D::createDictionaryObject({ { "FunctionType", pdf::PDFObject::createInteger(2) }, { "Domain", D::createNumberArrayObject({ 0, 1 }) },
                                                                        { "C0", D::createNumberArrayObject({ 0, 0, 0, 0 }) }, { "C1", D::createNumberArrayObject({ 1, 0.5, 0, 0 }) },
                                                                        { "N", pdf::PDFObject::createInteger(1) } });
            const pdf::PDFObject separation = D::createArrayObject({ pdf::PDFObject::createName("Separation"), pdf::PDFObject::createName("PANTONE 286 C"),
                                                                     pdf::PDFObject::createName("DeviceCMYK"), function });
            pdf::PDFDictionaryBuilder resources;
            resources.addEntry(pdf::PDFInplaceOrMemoryString("Font"), D::createDictionaryObject({ { "F1", D::addStandardFontObject(builder, "Helvetica") } }));
            resources.addEntry(pdf::PDFInplaceOrMemoryString("ColorSpace"), D::createDictionaryObject({ { "CS0", separation } }));
            return resources;
        })));
    }

    /// The nodes of the kind in the order of the content
    static std::vector<NodeReference> getNodes(const Context* context, Kind kind)
    {
        return pdftest::ContentTestDocuments::findNodeReferences(context->getContainer(), kind);
    }

    /// The area enclosed by the closed polygons of a path of lines: the sum of the areas of its subpaths by the
    /// shoelace formula (the results of the rows are polygons without holes, which do not overlap)
    static double getArea(const pdf::PDFContentPath& path, const QTransform& matrix)
    {
        double area = 0.0;
        std::vector<QPointF> polygon;
        const auto flush = [&area, &polygon]()
        {
            double polygonArea = 0.0;
            for (size_t i = 0; i < polygon.size(); ++i)
            {
                const QPointF a = polygon[i];
                const QPointF b = polygon[(i + 1) % polygon.size()];
                polygonArea += a.x() * b.y() - b.x() * a.y();
            }
            area += std::abs(polygonArea) / 2.0;
            polygon.clear();
        };

        for (const pdf::PDFContentPath::Segment& segment : path.getSegments())
        {
            if (segment.type == pdf::PDFContentPath::SegmentType::MoveTo)
            {
                flush();
            }
            if (segment.type == pdf::PDFContentPath::SegmentType::MoveTo || segment.type == pdf::PDFContentPath::SegmentType::LineTo)
            {
                polygon.push_back(matrix.map(segment.points[0]));
            }
        }
        flush();
        return area;
    }

    /// The fill color of a node as the content sets it (the components of the state of the builder)
    static std::vector<double> getFillComponents(const Context* context, const NodeReference& node)
    {
        std::vector<double> result;
        const pdf::PDFContentNodePointer pointer = context->getContainer()->getNode(node.node);
        if (pointer && pointer->getState())
        {
            const pdf::PDFColor color = pointer->getState()->getState().getFillColorOriginal();
            for (size_t i = 0; i < color.size(); ++i)
            {
                result.push_back(double(color[i]));
            }
        }
        return result;
    }

    /// The area of a Path node on the page (its path under its override and its state)
    static double getNodeArea(const Context* context, const NodeReference& node)
    {
        const pdf::PDFContentNodePointer pointer = context->getContainer()->getNode(node.node);
        if (!pointer || !pointer->getState())
        {
            return -1.0;
        }
        const QTransform overrideMatrix = pointer->getOverride() ? pointer->getOverride()->transform : QTransform();
        return getArea(pointer->getData().path, overrideMatrix * pointer->getState()->getCurrentTransformationMatrix());
    }

    static size_t getUndoCount(const Context* context) { return context->getSession()->getUndoStack()->getCount(); }
};

using Helper = ContentPathsTestHelper;

/// A context of the test registry with a canvas in a window and the stack of the cards beside it
class ContentPathsFixture
{
public:
    explicit ContentPathsFixture(pdf::PDFDocumentPointer document, bool isPathsRegistered = true, bool hasShapeProbe = false)
    {
        pdf::PDFAppEditContentTools::registerParts(&registry);
        pdf::PDFAppEditContentItems::registerParts(&registry);
        pdf::PDFAppEditContentCardStack::registerParts(&registry);
        pdf::PDFAppEditContentGeometryCards::registerParts(&registry);
        if (isPathsRegistered)
        {
            EyedropperTools::registerParts(&registry);
        }
        if (hasShapeProbe)
        {
            registry.addTool(std::make_unique<ContentPathsShapeProbeEntry>());
        }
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
    }

    ~ContentPathsFixture()
    {
        // The window with the canvas and the stack first (parts), then the context (order 2 of zadani_gui.md 4.14)
        pdf::PDFDeferredDeletion::retire(window.data());
        pdf::PDFDeferredDeletion::retire(context.data());
        pdf::PDFDeferredDeletion::flush();
    }

    /// Shows the page 0 with a zoom of one pixel per point and waits for its container
    bool showPage()
    {
        if (!QTest::qWaitForWindowExposed(window))
        {
            return false;
        }
        QSignalSpy loaded(context.data(), &Context::containerChanged);
        context->setPage(0);
        if (!context->getContainer() && !loaded.wait(Helper::timeout(15000)))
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

    /// The rebuilds and the queued calls have run
    void settle()
    {
        for (int i = 0; i < 20 && stack && stack->isRebuildScheduled(); ++i)
        {
            QCoreApplication::processEvents();
        }
        QCoreApplication::processEvents();
        QCoreApplication::processEvents();
    }

    pdf::PDFAppEditContentView* view() const { return canvas->getView(); }
    pdf::PDFAppEditContentToolController* controller() const { return context->getToolController(); }
    Eyedropper* eyedropper() const { return dynamic_cast<Eyedropper*>(controller()->getTool(QLatin1String(ToolIds::EYEDROPPER))); }

    QPoint pixel(const QPointF& scenePoint) const { return view()->mapFromScene(scenePoint); }

    void sendMouse(QEvent::Type type, const QPointF& scenePoint, Qt::MouseButton mouseButton, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QWidget* viewport = view()->viewport();
        const QPoint position = pixel(scenePoint);
        QMouseEvent event(type, QPointF(position), viewport->mapToGlobal(QPointF(position)), mouseButton, buttons, modifiers);
        QApplication::sendEvent(viewport, &event);
    }

    void move(const QPointF& scenePoint, Qt::KeyboardModifiers modifiers = Qt::NoModifier) { sendMouse(QEvent::MouseMove, scenePoint, Qt::NoButton, Qt::NoButton, modifiers); }

    void click(const QPointF& scenePoint, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        move(scenePoint, modifiers);
        sendMouse(QEvent::MouseButtonPress, scenePoint, Qt::LeftButton, Qt::LeftButton, modifiers);
        sendMouse(QEvent::MouseButtonRelease, scenePoint, Qt::LeftButton, Qt::NoButton, modifiers);
        settle();
    }

    /// Starts the eyedropper of a row
    bool startEyedropper(const char* row)
    {
        pdf::PDFAppEditContentToolRequest request;
        request.argument = QString::fromLatin1(row);
        return controller()->activateTool(QLatin1String(ToolIds::EYEDROPPER), request);
    }

    template<typename T>
    T* find(const char* objectName) const { return stack ? stack->findChild<T*>(QLatin1String(objectName)) : nullptr; }

    Registry registry;
    QPointer<Context> context;
    QPointer<QWidget> window;
    pdf::PDFAppEditContentCanvas* canvas = nullptr;
    QPointer<pdf::PDFAppEditContentCardStack> stack;
};

class AppToolContentPathsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();

    // The path operations
    void pathActionsRegistered();
    void pathOperationsDisabledReason();
    void operandWithoutAreaReason();
    void pathOperationTakesKeyObject();
    void arrangeRowOfPathOperations();

    // The eyedropper
    void eyedropperTexts();
    void creationTools();
    void eyedropperHoverAndLabel();
    void eyedropperPaintsOutlineAndLabel();
    void eyedropperPicksIntoSelection();
    void eyedropperRefusesWithNotice();
    void eyedropperNextShape();
    void eyedropperForgetsChangedHover();
};

void AppToolContentPathsTest::initTestCase()
{
    qRegisterMetaType<pdf::PDFAppEditContentNoticeRequest>();
    qRegisterMetaType<pdf::PDFContentNodeReference>();

    // The numbers of the labels in the locale of the user interface: English (United States) for the expected texts
    pdf::PDFAppLocale::setUiLocale(QLocale(QLocale::English, QLocale::UnitedStates));
}

// -------------------------------------------------------------------------------------------------
//  The path operations
// -------------------------------------------------------------------------------------------------

void AppToolContentPathsTest::pathActionsRegistered()
{
    // The four actions of the row Path operations: their titles and icons (the frame -path-operations: icon/path-union,
    // icon/path-subtract, icon/path-intersect, icon/path-exclude), no key, no menu (the card Arrange only)
    Registry registry;
    EyedropperTools::registerParts(&registry);

    struct Row
    {
        const char* id;
        const char* title;
        const char* icon;
    };
    for (const Row& row : { Row{ ActionIds::PATH_UNITE, "Unite", "path-union" }, Row{ ActionIds::PATH_SUBTRACT, "Subtract", "path-subtract" },
                            Row{ ActionIds::PATH_INTERSECT, "Intersect", "path-intersect" }, Row{ ActionIds::PATH_EXCLUDE, "Exclude", "path-exclude" } })
    {
        const pdf::PDFAppEditContentActionEntry* entry = registry.findAction(QLatin1String(row.id));
        QVERIFY2(entry, row.id);
        QCOMPARE(entry->getTitle(nullptr), QLatin1String(row.title));
        QCOMPARE(entry->getIconName(), QLatin1String(row.icon));
        QVERIFY(entry->getKeys().empty());
        QVERIFY(entry->getPlacements().empty());
        QVERIFY(EyedropperTools::isPathOperation(QLatin1String(row.id)));

        // Without a context nothing can run
        QVERIFY(!entry->isEnabled(nullptr));
    }
    QVERIFY(!EyedropperTools::isPathOperation(QLatin1String(ActionIds::GROUP)));

    // The eyedropper: a mode without a button and without a key
    const pdf::PDFAppEditContentToolEntry* tool = registry.findTool(QLatin1String(ToolIds::EYEDROPPER));
    QVERIFY(tool);
    QVERIFY(tool->getPlace() == pdf::PDFAppEditContentToolEntry::Place::Mode);
    QVERIFY(tool->getKey().isEmpty());
    QCOMPARE(tool->getTitle(), QStringLiteral("Eyedropper"));
}

void AppToolContentPathsTest::pathOperationsDisabledReason()
{
    // Two squares, a text, a clipping path, a path painting nothing (n), a third square
    ContentPathsFixture fixture(Helper::createDocument("1 0 0 rg 10 10 50 50 re f 0 0 1 rg 40 40 50 50 re f BT /F1 12 Tf 20 150 Td (A) Tj ET "
                                                       "q 100 100 20 20 re W n Q 130 130 20 20 re n 0 1 0 rg 150 10 20 20 re f"));
    QVERIFY(fixture.showPage());
    Context* context = fixture.context;
    const std::vector<NodeReference> paths = Helper::getNodes(context, Kind::Path);
    QCOMPARE(paths.size(), size_t(5));
    const NodeReference text = Helper::getNodes(context, Kind::TextObject).front();
    const pdf::PDFAppEditContentActionEntry* unite = context->getRegistry()->findAction(QLatin1String(ActionIds::PATH_UNITE));

    const QString twoText = QStringLiteral("Path operations combine two or more paths. Select at least two paths.");
    QCOMPARE(EyedropperTools::getPathOperationsDisabledReason(context), twoText);
    context->getSelection()->setNode(paths[0]);
    QCOMPARE(EyedropperTools::getPathOperationsDisabledReason(context), twoText);
    QVERIFY(!unite->isEnabled(context));

    context->getSelection()->setNodes({ paths[0], paths[1] });
    QCOMPARE(EyedropperTools::getPathOperationsDisabledReason(context), QString());
    QVERIFY(unite->isEnabled(context));

    context->getSelection()->setNodes({ paths[0], text });
    QCOMPARE(EyedropperTools::getPathOperationsDisabledReason(context),
             QStringLiteral("Path operations combine paths only. Leave the other objects out of the selection, or convert a text to paths first."));
    QVERIFY(!unite->isEnabled(context));

    context->getSelection()->setNodes({ paths[0], paths[2] });
    QCOMPARE(EyedropperTools::getPathOperationsDisabledReason(context), QStringLiteral("A clipping path or a path, which clips, cannot be combined. Leave it out of the selection."));

    context->getSelection()->setNodes({ paths[3], paths[0] });
    QCOMPARE(EyedropperTools::getPathOperationsDisabledReason(context), QStringLiteral("A path, which paints nothing, cannot be combined. Switch its fill or its stroke on first."));

    // A locked object is left alone (R7-4): one changeable path is not enough
    context->getSelection()->setNodes({ paths[0], paths[1] });
    context->getSession()->setNodeLocked(paths[1], true);
    QCOMPARE(EyedropperTools::getPathOperationsDisabledReason(context), twoText);
    context->getSession()->setNodeLocked(paths[1], false);
    QCOMPARE(EyedropperTools::getPathOperationsDisabledReason(context), QString());

    // Preview pauses the editing
    context->setPreviewActive(true);
    QCOMPARE(EyedropperTools::getPathOperationsDisabledReason(context), QStringLiteral("The page cannot be changed now. Turn Preview off, or wait until the page is loaded."));
    QVERIFY(!unite->isEnabled(context));
    context->setPreviewActive(false);
}

void AppToolContentPathsTest::operandWithoutAreaReason()
{
    // A stroked line encloses no area: the operation refuses it, so the disabled row says so before (the text of the
    // core, PDFContentPathOperations::getWithoutAreaText) and the buttons of the card Arrange are disabled with it
    ContentPathsFixture fixture(Helper::createDocument("1 0 0 rg 10 10 50 50 re f 0 0 1 RG 20 150 m 120 150 l S"));
    QVERIFY(fixture.showPage());
    Context* context = fixture.context;
    const std::vector<NodeReference> paths = Helper::getNodes(context, Kind::Path);
    QCOMPARE(paths.size(), size_t(2));
    context->getSelection()->setNodes({ paths[0], paths[1] });
    fixture.settle();
    const QString text = QStringLiteral("A path, which encloses no area (a line or a point), cannot be combined; select paths with an area.");
    QCOMPARE(EyedropperTools::getPathOperationsDisabledReason(context), text);
    QVERIFY(!context->getRegistry()->findAction(QLatin1String(ActionIds::PATH_UNITE))->isEnabled(context));
    QToolButton* unite = fixture.find<QToolButton>("editContentArrange_path-union");
    QVERIFY(unite && !unite->isEnabled());
    QCOMPARE(unite->toolTip(), text);
}

void AppToolContentPathsTest::pathOperationTakesKeyObject()
{
    // The squares A = (10, 10) - (60, 60) red and B = (40, 40) - (90, 90) blue overlap by 20 x 20: the union is
    // 2500 + 2500 - 400 = 4600, A - B is 2100
    ContentPathsFixture fixture(Helper::createDocument("1 0 0 rg 10 10 50 50 re f 0 0 1 rg 40 40 50 50 re f 0 1 0 rg 150 10 20 20 re f"));
    QVERIFY(fixture.showPage());
    Context* context = fixture.context;
    const std::vector<NodeReference> paths = Helper::getNodes(context, Kind::Path);

    // Selected A, then B: the key object is B (the last selected one) - the result is blue at the place of B
    context->getSelection()->setNodes({ paths[0], paths[1] });
    QCOMPARE(context->getSelection()->getKeyNode(), paths[1]);
    QVERIFY(context->triggerAction(QLatin1String(ActionIds::PATH_UNITE)));
    fixture.settle();
    std::vector<NodeReference> after = Helper::getNodes(context, Kind::Path);
    QCOMPARE(after.size(), size_t(2));
    QCOMPARE(after[0], paths[1]);
    QCOMPARE(Helper::getNodeArea(context, paths[1]), 4600.0);
    QCOMPARE(Helper::getFillComponents(context, paths[1]), std::vector<double>({ 0.0, 0.0, 1.0 }));
    QCOMPARE(Helper::getUndoCount(context), size_t(1));

    // Undo; the key object A: the front object is taken from the back one, red at the place of A
    QVERIFY(context->getSession()->undo().has_value());
    fixture.settle();
    context->getSelection()->setNodes({ paths[0], paths[1] });
    context->getSelection()->setKeyNode(paths[0]);
    QVERIFY(context->triggerAction(QLatin1String(ActionIds::PATH_SUBTRACT)));
    fixture.settle();
    after = Helper::getNodes(context, Kind::Path);
    QCOMPARE(after.size(), size_t(2));
    QCOMPARE(after[0], paths[0]);
    QCOMPARE(Helper::getNodeArea(context, paths[0]), 2100.0);
    QCOMPARE(Helper::getFillComponents(context, paths[0]), std::vector<double>({ 1.0, 0.0, 0.0 }));

    // A locked key object is left alone: the key is the last changeable node (as Arrange); C stays as it is
    QVERIFY(context->getSession()->undo().has_value());
    fixture.settle();
    context->getSelection()->setNodes({ paths[0], paths[1], paths[2] });
    QCOMPARE(context->getSelection()->getKeyNode(), paths[2]);
    context->getSession()->setNodeLocked(paths[2], true);
    QVERIFY(context->triggerAction(QLatin1String(ActionIds::PATH_INTERSECT)));
    fixture.settle();
    after = Helper::getNodes(context, Kind::Path);
    QCOMPARE(after.size(), size_t(2));
    QCOMPARE(after[0], paths[1]);
    QCOMPARE(after[1], paths[2]);
    QCOMPARE(Helper::getNodeArea(context, paths[1]), 400.0);
    QCOMPARE(Helper::getNodeArea(context, paths[2]), 400.0);
}

void AppToolContentPathsTest::arrangeRowOfPathOperations()
{
    // The row Path operations of the card Arrange (the frame -path-operations): four icon buttons with their
    // tooltips, the caption under them; a disabled button tells why (the frame -multi-selected: all four disabled
    // with a text in the selection)
    const QByteArray content = "1 0 0 rg 10 10 50 50 re f 0 0 1 rg 40 40 50 50 re f BT /F1 12 Tf 20 150 Td (A) Tj ET";
    ContentPathsFixture fixture(Helper::createDocument(content));
    QVERIFY(fixture.showPage());
    Context* context = fixture.context;
    const std::vector<NodeReference> paths = Helper::getNodes(context, Kind::Path);
    const NodeReference text = Helper::getNodes(context, Kind::TextObject).front();

    context->getSelection()->setNodes({ paths[0], paths[1] });
    fixture.settle();

    struct Row
    {
        const char* name;
        const char* tooltip;
    };
    const std::vector<Row> rows = { { "editContentArrange_path-union", "Unite" }, { "editContentArrange_path-subtract", "Subtract (front object from the back one)" },
                                    { "editContentArrange_path-intersect", "Intersect" }, { "editContentArrange_path-exclude", "Exclude (overlap removed)" } };
    for (const Row& row : rows)
    {
        QToolButton* button = fixture.find<QToolButton>(row.name);
        QVERIFY2(button, row.name);
        QVERIFY(button->isVisibleTo(fixture.stack));
        QVERIFY(button->isEnabled());
        QCOMPARE(button->toolTip(), QLatin1String(row.tooltip));
        QCOMPARE(button->accessibleName(), QLatin1String(row.tooltip));
    }
    pdf::PDFLabel* caption = fixture.find<pdf::PDFLabel>("editContentArrangePathCaption");
    QVERIFY(caption);
    QCOMPARE(caption->text(), QStringLiteral("Unite · Subtract · Intersect · Exclude"));

    // A text in the selection: all four disabled, the reason is the tooltip
    context->getSelection()->setNodes({ paths[0], text });
    fixture.settle();
    for (const Row& row : rows)
    {
        QToolButton* button = fixture.find<QToolButton>(row.name);
        QVERIFY2(button, row.name);
        QVERIFY(!button->isEnabled());
        QCOMPARE(button->toolTip(), QStringLiteral("Path operations combine paths only. Leave the other objects out of the selection, or convert a text to paths first."));
    }

    // Enabled again; a click on Exclude runs the action (from the event loop): one path of 4600 - 400 = 4200
    context->getSelection()->setNodes({ paths[0], paths[1] });
    fixture.settle();
    QToolButton* exclude = fixture.find<QToolButton>("editContentArrange_path-exclude");
    QVERIFY(exclude && exclude->isEnabled());
    QCOMPARE(exclude->toolTip(), QStringLiteral("Exclude (overlap removed)"));
    QTest::mouseClick(exclude, Qt::LeftButton);
    fixture.settle();
    QCOMPARE(Helper::getNodes(context, Kind::Path).size(), size_t(1));
    QCOMPARE(Helper::getNodeArea(context, paths[1]), 4200.0);

    // Without the entries of P34 the row is not there (hidden, not disabled: zadani_gui.md 4.16)
    ContentPathsFixture without(Helper::createDocument(content), false);
    QVERIFY(without.showPage());
    without.context->getSelection()->setNodes(Helper::getNodes(without.context, Kind::Path));
    without.settle();
    QVERIFY(without.find<QToolButton>("editContentArrange_obj-align-left"));
    QVERIFY(!without.find<QToolButton>("editContentArrange_path-union"));
    QVERIFY(!without.find<pdf::PDFLabel>("editContentArrangePathCaption"));
}

// -------------------------------------------------------------------------------------------------
//  The eyedropper
// -------------------------------------------------------------------------------------------------

void AppToolContentPathsTest::eyedropperTexts()
{
    // The frame -eyedropper (the mode pill, the status bar) and its mirror for the stroke (coordinator, item 13)
    ContentPathsFixture fixture(Helper::createDocument("1 0 0 rg 10 10 50 50 re f"));
    QVERIFY(fixture.showPage());

    QVERIFY(fixture.startEyedropper(Eyedropper::ROW_FILL));
    QCOMPARE(fixture.controller()->getActiveToolId(), QLatin1String(ToolIds::EYEDROPPER));
    QCOMPARE(fixture.controller()->getModeLabel(), QStringLiteral("Eyedropper · fill color"));

    // The pill of the canvas has the icon of the frame (icon/eyedropper) before its text
    fixture.settle();
    QCOMPARE(fixture.canvas->getModeLabelText(), QStringLiteral("Eyedropper · fill color"));
    QCOMPARE(fixture.canvas->getModeLabelIconName(), QStringLiteral("eyedropper"));
    QCOMPARE(fixture.controller()->getStatusText(), QStringLiteral("Eyedropper for the fill: click an object to take its fill color · Shift+click takes its stroke color · Esc finishes"));
    QCOMPARE(EyedropperTools::getActiveRow(fixture.context), QStringLiteral("fill"));
    QVERIFY(!EyedropperTools::isNextShapeTarget(fixture.context));

    // The card Selection describes the selection (the frame: "Text · 1 line"): no answer of the tool, no restriction
    // of the cards
    QVERIFY(!fixture.eyedropper()->getSelectionInfo().isValid());
    QVERIFY(fixture.registry.findTool(QLatin1String(ToolIds::EYEDROPPER))->getCardIds(fixture.context).isEmpty());

    QVERIFY(fixture.startEyedropper(Eyedropper::ROW_STROKE));
    QCOMPARE(fixture.controller()->getModeLabel(), QStringLiteral("Eyedropper · stroke color"));
    QCOMPARE(fixture.controller()->getStatusText(), QStringLiteral("Eyedropper for the stroke: click an object to take its stroke color · Shift+click takes its fill color · Esc finishes"));
    QCOMPARE(EyedropperTools::getActiveRow(fixture.context), QStringLiteral("stroke"));
    QCOMPARE(fixture.eyedropper()->getCursor(QPointF()).shape(), Qt::CrossCursor);

    // Esc (KE.16) without a creation tool before: the controller returns to Select
    QVERIFY(fixture.controller()->cancel());
    QCOMPARE(fixture.controller()->getActiveToolId(), QLatin1String(ToolIds::SELECT));
    QCOMPARE(EyedropperTools::getActiveRow(fixture.context), QString());
}

void AppToolContentPathsTest::creationTools()
{
    for (const char* id : { ToolIds::SHAPE_RECTANGLE, ToolIds::SHAPE_ROUNDED_RECTANGLE, ToolIds::SHAPE_ELLIPSE, ToolIds::SHAPE_LINE, ToolIds::SHAPE_HORIZONTAL_LINE,
                            ToolIds::SHAPE_VERTICAL_LINE, ToolIds::SHAPE_DOT, ToolIds::SHAPE_CHECK_MARK, ToolIds::SHAPE_CROSS_MARK, ToolIds::PEN, ToolIds::FREEHAND })
    {
        QVERIFY2(Eyedropper::isCreationTool(QLatin1String(id)), id);
    }
    for (const char* id : { ToolIds::SELECT, ToolIds::TEXT, ToolIds::IMAGE, ToolIds::CLIPPING_PATH, ToolIds::NODES, ToolIds::EYEDROPPER, "" })
    {
        QVERIFY2(!Eyedropper::isCreationTool(QLatin1String(id)), id);
    }
}

void AppToolContentPathsTest::eyedropperHoverAndLabel()
{
    // The red square (10, 10) - (60, 60) filled, the square (100, 100) - (140, 140) stroked blue (4 pt), the
    // separation PANTONE 286 C at the tint 0.85 (20, 150) - (80, 170) filled. The components of a device space are in
    // percent as the card Fill and stroke shows them (owner 2026-12-04; they were "1.00 0.00 0.00" before), a tint of
    // a separation keeps its number (the frame -eyedropper)
    ContentPathsFixture fixture(Helper::createDocument("1 0 0 rg 10 10 50 50 re f 0 0 1 RG 4 w 100 100 40 40 re S /CS0 cs 0.85 sc 20 150 60 20 re f"));
    QVERIFY(fixture.showPage());
    const std::vector<NodeReference> paths = Helper::getNodes(fixture.context, Kind::Path);
    QVERIFY(fixture.startEyedropper(Eyedropper::ROW_FILL));
    Eyedropper* tool = fixture.eyedropper();
    QVERIFY(tool);
    QVERIFY(tool->getPreviewRectangle(1.0).isEmpty());

    fixture.move(QPointF(35, 35));
    QCOMPARE(tool->getHoverNode(), paths[0]);
    QCOMPARE(tool->getHoverBox(), QRectF(10, 10, 50, 50));
    QCOMPARE(tool->getPointerLabel(), QStringLiteral("Fill · DeviceRGB · 100 / 0 / 0 %"));
    QVERIFY(tool->getPreviewRectangle(1.0).contains(QRectF(10, 10, 50, 50)));

    // The frame: "Fill · PANTONE 286 C · 0.85"
    fixture.move(QPointF(50, 160));
    QCOMPARE(tool->getHoverNode(), paths[2]);
    QCOMPARE(tool->getPointerLabel(), QStringLiteral("Fill · PANTONE 286 C · 0.85"));

    // The stroked square on its outline: it paints no fill; Shift names its stroke
    fixture.move(QPointF(100, 120));
    QCOMPARE(tool->getHoverNode(), paths[1]);
    QCOMPARE(tool->getPointerLabel(), QStringLiteral("No fill"));
    fixture.controller()->modifiersChanged(Qt::ShiftModifier);
    QCOMPARE(tool->getPointerLabel(), QStringLiteral("Stroke · DeviceRGB · 0 / 0 / 100 %"));
    fixture.controller()->modifiersChanged(Qt::NoModifier);
    QCOMPARE(tool->getPointerLabel(), QStringLiteral("No fill"));

    // Nothing under the pointer: no outline, nothing to paint
    fixture.move(QPointF(190, 60));
    QVERIFY(!tool->getHoverNode().isValid());
    QVERIFY(tool->getPointerLabel().isEmpty());
    QVERIFY(tool->getPreviewRectangle(1.0).isEmpty());

    // The row Stroke mirrors it: the stroke without Shift, the fill with Shift
    QVERIFY(fixture.startEyedropper(Eyedropper::ROW_STROKE));
    tool = fixture.eyedropper();
    QVERIFY(!tool->getHoverNode().isValid());
    fixture.move(QPointF(100, 120));
    QCOMPARE(tool->getPointerLabel(), QStringLiteral("Stroke · DeviceRGB · 0 / 0 / 100 %"));
    fixture.move(QPointF(35, 35), Qt::ShiftModifier);
    QCOMPARE(tool->getPointerLabel(), QStringLiteral("Fill · DeviceRGB · 100 / 0 / 0 %"));

    // The tool left: the hover goes
    fixture.controller()->activateSelectTool();
    QVERIFY(!tool->getHoverNode().isValid());
    QVERIFY(tool->getPreviewRectangle(1.0).isEmpty());
}

void AppToolContentPathsTest::eyedropperPaintsOutlineAndLabel()
{
    // The frame -eyedropper: the outline 1 px bg/accent around the object, the label bg/accent 6 px right of it with
    // its top 2 px above the top of the outline. Painted into a picture by a painter of the scale 1 and the y axis
    // turned down (as the view: the page point (x, y) is the pixel (x, 200 - y)).
    ContentPathsFixture fixture(Helper::createDocument("1 0 0 rg 10 10 50 50 re f"));
    QVERIFY(fixture.showPage());
    QVERIFY(fixture.startEyedropper(Eyedropper::ROW_FILL));
    Eyedropper* tool = fixture.eyedropper();
    fixture.move(QPointF(35, 35));
    QCOMPARE(tool->getHoverBox(), QRectF(10, 10, 50, 50));

    QImage image(300, 200, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        painter.setWorldTransform(QTransform(1, 0, 0, -1, 0, 200));
        tool->paint(&painter, pdf::PDFAppEditContentToolPaintContext());
    }

    const QColor accent = pdf::PDFThemeManager::getInstance()->getColor(pdf::PDFThemeColors::BgAccent);
    // The outline: the box (10, 10) - (60, 60) is the pixels x 10 ... 60, y 140 ... 190 (a line of 1 px lies on the
    // pixel at its coordinate or the one before it); its middle stays white
    const auto isAccentNear = [&image, &accent](int x, int y, bool isHorizontal)
    {
        for (int d = -1; d <= 0; ++d)
        {
            const QColor color = isHorizontal ? image.pixelColor(x, y + d) : image.pixelColor(x + d, y);
            if (color.rgb() == accent.rgb())
            {
                return true;
            }
        }
        return false;
    };
    QVERIFY(isAccentNear(35, 190, true));
    QVERIFY(isAccentNear(35, 140, true));
    QVERIFY(isAccentNear(10, 165, false));
    QVERIFY(isAccentNear(60, 165, false));
    QCOMPARE(image.pixelColor(35, 165).rgb(), QColor(Qt::white).rgb());
    QCOMPARE(image.pixelColor(35, 185).rgb(), QColor(Qt::white).rgb());
    // The label: its left edge at 60 + 6 = 66, its top at 140 - 2 = 138; a pixel inside of its padding is accent,
    // a pixel left of it is white
    QCOMPARE(image.pixelColor(68, 140).rgb(), accent.rgb());
    QCOMPARE(image.pixelColor(64, 140).rgb(), QColor(Qt::white).rgb());
    QCOMPARE(image.pixelColor(68, 136).rgb(), QColor(Qt::white).rgb());
}

void AppToolContentPathsTest::eyedropperPicksIntoSelection()
{
    // A click takes the fill color of the object into the row Fill of the selected objects (SetAppearance, the fill
    // switched on); Shift+click its stroke color into the same row; the row Stroke mirrors it
    ContentPathsFixture fixture(Helper::createDocument("1 0 0 rg 10 10 50 50 re f 0 0 1 RG 4 w 100 100 40 40 re S 0 g 150 10 20 20 re S"));
    QVERIFY(fixture.showPage());
    Context* context = fixture.context;
    const std::vector<NodeReference> paths = Helper::getNodes(context, Kind::Path);
    const NodeReference target = paths[2];
    context->getSelection()->setNode(target);
    QVERIFY(!context->getContainer()->getNode(target.node)->getData().paint.fill);

    QVERIFY(fixture.startEyedropper(Eyedropper::ROW_FILL));
    fixture.click(QPointF(35, 35));
    QCOMPARE(Helper::getUndoCount(context), size_t(1));
    pdf::PDFContentNodePointer node = context->getContainer()->getNode(target.node);
    QVERIFY(node->getData().paint.fill);
    QVERIFY(node->getData().paint.stroke);
    QVERIFY(node->getOverride());
    const pdf::PDFContentStateValue& fill = node->getOverride()->properties.at(pdf::PDFContentStateProperty::FillColor);
    QCOMPARE(fill.color.deviceSpace, QByteArray("DeviceRGB"));
    QCOMPARE(fill.color.components, std::vector<pdf::PDFReal>({ 1.0, 0.0, 0.0 }));
    QCOMPARE(fixture.controller()->getActiveToolId(), QLatin1String(ToolIds::EYEDROPPER));

    // Shift+click on the outline of the blue square: its stroke color into the fill. (Two picks of the same row on the
    // same objects within the merge interval of SetAppearance are one undo step, as a dragged value: the count is 1
    // or 2 by the time between the clicks.)
    fixture.click(QPointF(100, 120), Qt::ShiftModifier);
    node = context->getContainer()->getNode(target.node);
    QCOMPARE(node->getOverride()->properties.at(pdf::PDFContentStateProperty::FillColor).color.components, std::vector<pdf::PDFReal>({ 0.0, 0.0, 1.0 }));
    const size_t steps = Helper::getUndoCount(context);
    QVERIFY(steps == 1 || steps == 2);

    // The row Stroke: Shift+click on the red square takes its fill color into the stroke of the target (another
    // property: a step of its own)
    QVERIFY(fixture.startEyedropper(Eyedropper::ROW_STROKE));
    fixture.click(QPointF(35, 35), Qt::ShiftModifier);
    QCOMPARE(Helper::getUndoCount(context), steps + 1);
    node = context->getContainer()->getNode(target.node);
    QCOMPARE(node->getOverride()->properties.at(pdf::PDFContentStateProperty::StrokeColor).color.components, std::vector<pdf::PDFReal>({ 1.0, 0.0, 0.0 }));
    QCOMPARE(node->getOverride()->properties.at(pdf::PDFContentStateProperty::StrokeColor).color.deviceSpace, QByteArray("DeviceRGB"));

    // A locked target is left alone: nothing to change, a notice
    context->getSession()->setNodeLocked(target, true);
    QSignalSpy notices(context, &Context::noticeRequested);
    fixture.click(QPointF(100, 120));
    QCOMPARE(Helper::getUndoCount(context), steps + 1);
    QCOMPARE(notices.count(), 1);
    const pdf::PDFAppEditContentNoticeRequest notice = notices.front().front().value<pdf::PDFAppEditContentNoticeRequest>();
    QCOMPARE(notice.id, QStringLiteral("eyedropper"));
    QCOMPARE(notice.text, QStringLiteral("Nothing is selected to take the color. Select the objects, whose color you want to change, first."));
}

void AppToolContentPathsTest::eyedropperRefusesWithNotice()
{
    // A part the object does not paint, an object without a color, a pattern: nothing is taken, a notice says why
    using D = pdftest::ContentTestDocuments;
    ContentPathsFixture fixture(pdf::PDFDocumentPointer(new pdf::PDFDocument(D::createTilingPatternDocument(QByteArray("/Pattern cs /P1 scn 25 25 40 40 re f 1 0 0 rg 100 100 40 40 re f\n")))));
    QVERIFY(fixture.showPage());
    Context* context = fixture.context;
    const std::vector<NodeReference> paths = Helper::getNodes(context, Kind::Path);
    QCOMPARE(paths.size(), size_t(2));
    context->getSelection()->setNode(paths[1]);
    QSignalSpy notices(context, &Context::noticeRequested);

    QVERIFY(fixture.startEyedropper(Eyedropper::ROW_FILL));
    fixture.move(QPointF(45, 45));
    QCOMPARE(fixture.eyedropper()->getPointerLabel(), QStringLiteral("Fill · Pattern"));
    fixture.click(QPointF(45, 45));
    QCOMPARE(Helper::getUndoCount(context), size_t(0));
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.last().front().value<pdf::PDFAppEditContentNoticeRequest>().text,
             QStringLiteral("A pattern or a shading has no single color, the eyedropper takes plain colors only. Click an object of a plain color."));

    // The row Stroke on a filled square: it paints no stroke
    QVERIFY(fixture.startEyedropper(Eyedropper::ROW_STROKE));
    context->getSelection()->setNode(paths[0]);
    fixture.click(QPointF(120, 120));
    QCOMPARE(Helper::getUndoCount(context), size_t(0));
    QCOMPARE(notices.count(), 2);
    QCOMPARE(notices.last().front().value<pdf::PDFAppEditContentNoticeRequest>().text,
             QStringLiteral("The object paints no stroke, so it has no stroke color to take. Click an object with a stroke."));

    // Nothing under the pointer: nothing at all
    fixture.click(QPointF(190, 190));
    QCOMPARE(notices.count(), 2);
}

void AppToolContentPathsTest::eyedropperNextShape()
{
    // A creation tool before the eyedropper: the color goes to the appearance of the next shape (the stored options),
    // no command; the cards of the creation tools; Esc returns to the creation tool
    ContentPathsFixture fixture(Helper::createDocument("1 0 0 rg 10 10 50 50 re f 0 0 1 RG 4 w 100 100 40 40 re S /CS0 cs 0.85 sc 20 150 60 20 re f"), true, true);
    QVERIFY(fixture.showPage());
    Context* context = fixture.context;
    pdf::PDFAppEditContentOptions* options = context->getOptions();
    options->setValue(QLatin1String(pdf::PDFAppEditContentOptions::NEXT_SHAPE_FILL), false);

    QVERIFY(fixture.controller()->activateTool(QLatin1String(ToolIds::SHAPE_RECTANGLE)));
    QVERIFY(fixture.startEyedropper(Eyedropper::ROW_FILL));
    Eyedropper* tool = fixture.eyedropper();
    QVERIFY(tool->isNextShapeTarget());
    QVERIFY(EyedropperTools::isNextShapeTarget(context));
    QCOMPARE(fixture.registry.findTool(QLatin1String(ToolIds::EYEDROPPER))->getCardIds(context),
             QStringList({ QStringLiteral("selection"), QStringLiteral("fill-and-stroke"), QStringLiteral("transparency"), QStringLiteral("arrange") }));
    const pdf::PDFAppEditContentToolSelectionInfo info = tool->getSelectionInfo();
    QVERIFY(info.isValid());
    QCOMPARE(info.badge, QStringLiteral("New"));
    QCOMPARE(info.title, QStringLiteral("Appearance of the next shape"));
    QCOMPARE(info.subtitle, QStringLiteral("Eyedropper · fill color"));

    fixture.click(QPointF(35, 35));
    QCOMPARE(Helper::getUndoCount(context), size_t(0));
    QCOMPARE(options->getValue(QLatin1String(pdf::PDFAppEditContentOptions::NEXT_SHAPE_FILL_COLOR)).toString(), QStringLiteral("{\"space\":\"DeviceRGB\",\"values\":[1,0,0]}"));
    QVERIFY(options->getBool(QLatin1String(pdf::PDFAppEditContentOptions::NEXT_SHAPE_FILL)));

    // A separation is no device color: its display color in DeviceRGB
    fixture.click(QPointF(50, 160));
    const QJsonObject color = QJsonDocument::fromJson(options->getValue(QLatin1String(pdf::PDFAppEditContentOptions::NEXT_SHAPE_FILL_COLOR)).toString().toUtf8()).object();
    QCOMPARE(color.value(QStringLiteral("space")).toString(), QStringLiteral("DeviceRGB"));
    QCOMPARE(color.value(QStringLiteral("values")).toArray().size(), 3);

    // The row Stroke: the stroke color of the blue square into the stroke of the next shape
    QVERIFY(fixture.startEyedropper(Eyedropper::ROW_STROKE));
    QVERIFY(fixture.eyedropper()->isNextShapeTarget());
    fixture.click(QPointF(100, 120));
    QCOMPARE(options->getValue(QLatin1String(pdf::PDFAppEditContentOptions::NEXT_SHAPE_STROKE_COLOR)).toString(), QStringLiteral("{\"space\":\"DeviceRGB\",\"values\":[0,0,1]}"));
    QCOMPARE(Helper::getUndoCount(context), size_t(0));

    // Esc: back to the creation tool
    QVERIFY(fixture.controller()->cancel());
    QCOMPARE(fixture.controller()->getActiveToolId(), QLatin1String(ToolIds::SHAPE_RECTANGLE));
    QVERIFY(!EyedropperTools::isNextShapeTarget(context));

    // From Select the selection is the target again
    fixture.controller()->activateSelectTool();
    QVERIFY(fixture.startEyedropper(Eyedropper::ROW_FILL));
    QVERIFY(!fixture.eyedropper()->isNextShapeTarget());
}

void AppToolContentPathsTest::eyedropperForgetsChangedHover()
{
    // The object under the pointer changed by a command (here Delete): the outline goes at once
    ContentPathsFixture fixture(Helper::createDocument("1 0 0 rg 10 10 50 50 re f 0 0 1 rg 100 100 40 40 re f"));
    QVERIFY(fixture.showPage());
    Context* context = fixture.context;
    const std::vector<NodeReference> paths = Helper::getNodes(context, Kind::Path);
    QVERIFY(fixture.startEyedropper(Eyedropper::ROW_FILL));
    fixture.move(QPointF(35, 35));
    QCOMPARE(fixture.eyedropper()->getHoverNode(), paths[0]);

    // Another object changes: the hover stays
    QVERIFY(context->execute(pdf::PDFContentCommandFactory::createDelete({ paths[1] })));
    QCOMPARE(fixture.eyedropper()->getHoverNode(), paths[0]);

    QVERIFY(context->execute(pdf::PDFContentCommandFactory::createDelete({ paths[0] })));
    QVERIFY(!fixture.eyedropper()->getHoverNode().isValid());
    QVERIFY(fixture.eyedropper()->getPreviewRectangle(1.0).isEmpty());
}

QTEST_MAIN(AppToolContentPathsTest)

#include "tst_apptoolcontentpathstest.moc"
