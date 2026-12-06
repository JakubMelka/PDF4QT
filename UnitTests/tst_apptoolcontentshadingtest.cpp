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

// Edit Content, the GUI of the shadings: the card Shading, the tool Shading with its handles, the choices of a new
// shading of the service of the patterns (pdfappeditcontentcards_shading.*, pdfappeditcontenttools_shading.*, the
// class PDFAppEditContentPatterns of pdfappeditcontentcards_groups.cpp). The expected values are worked out by hand
// from the content of the page, from contract 10 (pdfshadingwriter.h, pdfcontentcommands_groups.h) and from the
// frame -shading (pe4_figma_texts.md section 5), never copied from a run. A row, which needs a body of the core (the
// reader of a shading, the factories of the commands), asserts that the body answers: a missing body is a failure.

#include "appdocumentfixture.h"
#include "contenttestdocuments.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcards_groups.h"
#include "pdfappeditcontentcards_shading.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentisolation.h"
#include "pdfappeditcontentitems.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontenttools_nodes.h"
#include "pdfappeditcontenttools_shading.h"
#include "pdfappeditcontentview.h"
#include "pdfapplocale.h"
#include "pdfdeferreddeletion.h"

#include "pdfcomponentbuttons.h"
#include "pdfcontentcommands_groups.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentundostack.h"
#include "pdfdocumentbuilder.h"
#include "pdffluentwidgets.h"

#include <QApplication>
#include <QCheckBox>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QSignalSpy>
#include <QVBoxLayout>
#include <QtTest>

#include <memory>

using Context = pdf::PDFAppEditContentContext;
using Registry = pdf::PDFAppEditContentRegistry;
using Documents = pdftest::ContentTestDocuments;
using Kind = pdf::PDFContentNodeKind;
using Models = pdf::PDFAppEditContentShadingModels;
using Target = pdf::PDFAppEditContentShadingTarget;
using Tool = pdf::PDFAppEditContentShadingTool;
using pdf::PDFObject;

/// Values and documents of the rows
class ShadingTestHelper
{
public:
    ShadingTestHelper() = delete;

    static bool isSame(qreal actual, qreal expected, qreal epsilon = 1e-6)
    {
        const bool result = qAbs(actual - expected) < epsilon;
        if (!result)
        {
            qWarning() << "value" << actual << "expected" << expected;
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

    static bool isSame(const std::vector<pdf::PDFReal>& actual, const std::vector<pdf::PDFReal>& expected, qreal epsilon = 1e-6)
    {
        bool result = actual.size() == expected.size();
        for (size_t i = 0; result && i < actual.size(); ++i)
        {
            result = qAbs(actual[i] - expected[i]) < epsilon;
        }
        if (!result)
        {
            qWarning() << "color" << actual << "expected" << expected;
        }
        return result;
    }

    static pdf::PDFContentShadingStop stop(pdf::PDFReal offset, std::vector<pdf::PDFReal> color, pdf::PDFReal exponent = 1.0)
    {
        pdf::PDFContentShadingStop result;
        result.offset = offset;
        result.color = std::move(color);
        result.exponent = exponent;
        return result;
    }

    /// An editable axial model in DeviceRGB
    static pdf::PDFContentShadingModel axial(QPointF start, QPointF end, std::vector<pdf::PDFContentShadingStop> stops)
    {
        pdf::PDFContentShadingModel model;
        model.shadingType = 2;
        model.isEditable = true;
        model.isExact = true;
        model.start = start;
        model.end = end;
        model.space = pdf::PDFContentColorSpace::createDevice(pdf::PDFContentColorFamily::DeviceRGB);
        model.stops = std::move(stops);
        return model;
    }

    static pdf::PDFContentShadingModel radial(QPointF start, pdf::PDFReal startRadius, QPointF end, pdf::PDFReal endRadius, std::vector<pdf::PDFContentShadingStop> stops)
    {
        pdf::PDFContentShadingModel model = axial(start, end, std::move(stops));
        model.shadingType = 3;
        model.startRadius = startRadius;
        model.endRadius = endRadius;
        return model;
    }

    /// A type 2 function over [0 1] (ISO 32000-2, 7.10.3)
    static PDFObject exponential(std::vector<pdf::PDFReal> c0, std::vector<pdf::PDFReal> c1)
    {
        return Documents::createDictionaryObject({ { "FunctionType", PDFObject::createInteger(2) },
                                                   { "Domain", Documents::createIntegerArrayObject({ 0, 1 }) },
                                                   { "C0", Documents::createNumberArrayObject(std::move(c0)) },
                                                   { "C1", Documents::createNumberArrayObject(std::move(c1)) },
                                                   { "N", PDFObject::createInteger(1) } });
    }

    /// A shading dictionary of the type 2 or 3 in DeviceRGB
    static PDFObject shading(int type, std::vector<pdf::PDFReal> coords, std::vector<pdf::PDFReal> c0, std::vector<pdf::PDFReal> c1, bool isExtended)
    {
        PDFObject extend = Documents::createArrayObject({ PDFObject::createBool(isExtended), PDFObject::createBool(isExtended) });
        return Documents::createDictionaryObject({ { "ShadingType", PDFObject::createInteger(type) },
                                                   { "ColorSpace", PDFObject::createName("DeviceRGB") },
                                                   { "Coords", Documents::createNumberArrayObject(std::move(coords)) },
                                                   { "Extend", std::move(extend) },
                                                   { "Function", exponential(std::move(c0), std::move(c1)) } });
    }

    /// A shading pattern around a shading with its /Matrix
    static PDFObject pattern(pdf::PDFDocumentBuilder* builder, PDFObject shading, std::vector<pdf::PDFReal> matrix)
    {
        return Documents::addObject(builder, Documents::createDictionaryObject({ { "Type", PDFObject::createName("Pattern") },
                                                                                 { "PatternType", PDFObject::createInteger(2) },
                                                                                 { "Matrix", Documents::createNumberArrayObject(std::move(matrix)) },
                                                                                 { "Shading", std::move(shading) } }));
    }

    /// The page of most rows. Its objects in the order of the content: a group with the Shading node /Sh0 under the
    /// matrix [1 0 0 1 20 30] (the shading of the frame -shading: axial, /Coords [0 0 100 0], C0 0.23 0.51 0.96, C1
    /// 0.66 0.33 0.97, extended both ways); a path filled with the shading pattern /P0 (/Matrix [1 0 0 1 50 60], a
    /// radial shading /Coords [0 0 5 50 0 20], red to blue, not extended); a path filled with red; the Shading node
    /// /Sh1 of a function-based shading (/ShadingType 1)
    static pdf::PDFDocumentPointer createDocument()
    {
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(Documents::createDocument("q 1 0 0 1 20 30 cm /Sh0 sh Q /Pattern cs /P0 scn 0 100 100 50 re f 1 0 0 rg 120 150 30 20 re f /Sh1 sh",
                                                                                      [](pdf::PDFDocumentBuilder* builder)
        {
            const PDFObject functionShading = Documents::createDictionaryObject({ { "ShadingType", PDFObject::createInteger(1) },
                                                                                  { "ColorSpace", PDFObject::createName("DeviceGray") },
                                                                                  { "Domain", Documents::createIntegerArrayObject({ 0, 1, 0, 1 }) },
                                                                                  { "Function", Documents::createDictionaryObject({ { "FunctionType", PDFObject::createInteger(4) },
                                                                                                                                    { "Domain", Documents::createIntegerArrayObject({ 0, 1, 0, 1 }) },
                                                                                                                                    { "Range", Documents::createIntegerArrayObject({ 0, 1 }) } }) } });

            pdf::PDFDictionaryBuilder resources;
            resources.addEntry(pdf::PDFInplaceOrMemoryString("Shading"), Documents::createDictionaryObject({ { "Sh0", shading(2, { 0, 0, 100, 0 }, { 0.23, 0.51, 0.96 }, { 0.66, 0.33, 0.97 }, true) },
                                                                                                             { "Sh1", functionShading } }));
            resources.addEntry(pdf::PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject({ { "P0", pattern(builder, shading(3, { 0, 0, 5, 50, 0, 20 }, { 1, 0, 0 }, { 0, 0, 1 }, false), { 1, 0, 0, 1, 50, 60 }) } }));
            return resources;
        })));
    }

    /// The worked example of contract 10 ("The space of the handles"): the content rotated by 90 degrees, the
    /// pattern /P0 with /Matrix [1 0 0 1 50 60] and /Coords [0 0 100 0]
    static pdf::PDFDocumentPointer createRotatedDocument()
    {
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(Documents::createDocument("0 1 -1 0 300 0 cm /Pattern cs /P0 scn 0 0 100 50 re f", [](pdf::PDFDocumentBuilder* builder)
        {
            pdf::PDFDictionaryBuilder resources;
            resources.addEntry(pdf::PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject({ { "P0", pattern(builder, shading(2, { 0, 0, 100, 0 }, { 1, 0, 0 }, { 0, 0, 1 }, false), { 1, 0, 0, 1, 50, 60 }) } }));
            return resources;
        })));
    }

    /// Decision 8 of the last fixes of stage E4: shadings, whose handles lie on the handles of the frame of their object -
    /// the path 0 0 100 50 filled with the axial /PA (/Coords [0 0 100 0], the identity /Matrix: the stops on the two
    /// lower corners), the path 0 100 100 50 filled with the radial /PR (/Coords [50 125 0 50 125 50]: both centers in
    /// the middle of the box, the start radius 0, the end radius handle on the middle of the right edge); the path 0 200
    /// 100 50 filled with the axial /PB (/Coords [-11 197 100 197]: its start 8 px left of the lower left corner handle
    /// of the frame at (-3, 197) - not on it, so not displaced, but their hit areas overlap)
    static pdf::PDFDocumentPointer createFrameDocument()
    {
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(Documents::createDocument("/Pattern cs /PA scn 0 0 100 50 re f /Pattern cs /PR scn 0 100 100 50 re f /Pattern cs /PB scn 0 200 100 50 re f", [](pdf::PDFDocumentBuilder* builder)
        {
            pdf::PDFDictionaryBuilder resources;
            resources.addEntry(pdf::PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject({ { "PA", pattern(builder, shading(2, { 0, 0, 100, 0 }, { 1, 0, 0 }, { 0, 0, 1 }, false), { 1, 0, 0, 1, 0, 0 }) },
                                                                                                             { "PR", pattern(builder, shading(3, { 50, 125, 0, 50, 125, 50 }, { 1, 0, 0 }, { 0, 0, 1 }, false), { 1, 0, 0, 1, 0, 0 }) },
                                                                                                             { "PB", pattern(builder, shading(2, { -11, 197, 100, 197 }, { 1, 0, 0 }, { 0, 0, 1 }, false), { 1, 0, 0, 1, 0, 0 }) } }));
            return resources;
        })));
    }

    /// A page with a square filled with the uncolored tiling pattern /PU (/PaintType 2), whose cell paints the axial
    /// shading /Sh0 by sh (a color operator, which ISO 32000-2, 8.7.3.3 forbids in such a cell: EditShading of it is
    /// refused - contract 10, the check of the engine)
    static pdf::PDFDocumentPointer createUncoloredCellDocument()
    {
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(Documents::createDocument("/Pattern cs /PU scn 0 0 50 50 re f", [](pdf::PDFDocumentBuilder* builder)
        {
            const PDFObject cellResources = Documents::createDictionaryObject({ { "Shading", Documents::createDictionaryObject({ { "Sh0", shading(2, { 0, 0, 10, 0 }, { 1, 0, 0 }, { 0, 0, 1 }, false) } }) } });
            const PDFObject cell = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("Pattern") },
                                                                         { "PatternType", PDFObject::createInteger(1) },
                                                                         { "PaintType", PDFObject::createInteger(2) },
                                                                         { "TilingType", PDFObject::createInteger(1) },
                                                                         { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                                         { "XStep", PDFObject::createInteger(10) },
                                                                         { "YStep", PDFObject::createInteger(10) },
                                                                         { "Resources", cellResources } }, "/Sh0 sh");
            pdf::PDFDictionaryBuilder resources;
            resources.addEntry(pdf::PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject({ { "PU", cell } }));
            return resources;
        })));
    }

    /// The core reads a shading (pdfshadingwriter.cpp of P43c): asked with a session of its own
    static bool hasReader()
    {
        pdf::PDFContentEditSession session(createDocument(), pdf::PDFCMSPointer(), nullptr);
        const PDFObject object = shading(2, { 0, 0, 1, 0 }, { 0, 0, 0 }, { 1, 1, 1 }, false);
        return pdf::PDFShadingWriter::read(&session, object, nullptr).has_value();
    }

    /// The core has the command EditShading (P43c)
    static bool hasEditCommand() { return pdf::PDFContentGroupCommands::createEditShading(pdf::PDFContentNodeReference(), false, pdf::PDFContentShadingModel()) != nullptr; }

    /// The core has SetPatternFill with a new shading (P43c)
    static bool hasNewShadingCommand() { return pdf::PDFContentGroupCommands::createSetNewShadingFill({ }, false, pdf::PDFContentGroupCommands::NewShading::Axial) != nullptr; }
};

/// The registry of the shadings, a context, a canvas at one pixel per point and the card stack
class ShadingTestFixture
{
public:
    /// \param isWithIsolation The isolation is registered too (a pattern cell can be entered)
    explicit ShadingTestFixture(pdf::PDFDocumentPointer document, bool isWithIsolation = false)
    {
        if (isWithIsolation)
        {
            pdf::PDFAppEditContentIsolation::registerParts(&registry);
        }
        pdf::PDFAppEditContentTools::registerParts(&registry);
        pdf::PDFAppEditContentItems::registerParts(&registry);
        pdf::PDFAppEditContentNodeTools::registerParts(&registry);
        pdf::PDFAppEditContentCardStack::registerParts(&registry);
        pdf::PDFAppEditContentGroupCards::registerParts(&registry);
        pdf::PDFAppEditContentShadingCards::registerParts(&registry);
        context = new Context(std::move(document), pdf::PDFCMSPointer(), &registry, nullptr);
        window = new QWidget();
        QVBoxLayout* layout = new QVBoxLayout(window);
        canvas = new pdf::PDFAppEditContentCanvas(context, window);
        layout->addWidget(canvas, 1);
        window->resize(800, 800);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
    }

    ~ShadingTestFixture()
    {
        if (stack)
        {
            pdf::PDFDeferredDeletion::retire(stack.data());
        }
        pdf::PDFDeferredDeletion::retire(window.data());
        pdf::PDFDeferredDeletion::retire(context.data());
        pdf::PDFDeferredDeletion::flush();
    }

    bool open()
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

    void createStack()
    {
        stack = new pdf::PDFAppEditContentCardStack(context, nullptr);
        stack->resize(320, 900);
        stack->show();
        settle();
    }

    void settle()
    {
        for (int i = 0; i < 20 && stack && stack->isRebuildScheduled(); ++i)
        {
            QCoreApplication::processEvents();
        }
        QCoreApplication::processEvents();
        QCoreApplication::processEvents();
    }

    template<typename T>
    T* find(const char* objectName) const
    {
        return stack ? stack->findChild<T*>(QLatin1String(objectName)) : nullptr;
    }

    /// The node of a kind in the order of the content (any depth)
    pdf::PDFContentNodeReference node(Kind kind, size_t index = 0) const
    {
        const std::vector<pdf::PDFContentNodeReference> nodes = Documents::findNodeReferences(context->getContainer(), kind);
        return index < nodes.size() ? nodes[index] : pdf::PDFContentNodeReference();
    }

    void select(const pdf::PDFContentNodeReference& reference)
    {
        context->getSelection()->setNode(reference);
        settle();
    }

    pdf::PDFAppEditContentToolController* controller() const { return context->getToolController(); }
    QString toolId() const { return controller()->getActiveToolId(); }
    size_t undoCount() const { return context->getSession()->getUndoStack()->getCount(); }

    /// The owner's decision of 2026-12-05: the handles of the shading of the ONE selected object are shown by the tool
    /// Select (no mode). Selects the node; the engine of the handles of the tool Select, or nullptr when Select is not
    /// the active tool or shows no handles.
    const Tool* showHandles(const pdf::PDFContentNodeReference& target)
    {
        select(target);
        const pdf::PDFAppEditContentSelectTool* tool = dynamic_cast<const pdf::PDFAppEditContentSelectTool*>(controller()->getActiveTool());
        const Tool* handles = tool ? tool->getShadingHandles() : nullptr;
        return handles && handles->getTarget().hasHandles() ? handles : nullptr;
    }

    QPoint pixel(const QPointF& scenePoint) const { return canvas->getView()->mapFromScene(scenePoint); }

    void sendMouse(QEvent::Type type, const QPoint& position, Qt::MouseButton mouseButton, Qt::MouseButtons buttons)
    {
        QWidget* viewport = canvas->getView()->viewport();
        QMouseEvent event(type, QPointF(position), viewport->mapToGlobal(QPointF(position)), mouseButton, buttons, Qt::NoModifier);
        QApplication::sendEvent(viewport, &event);
    }

    void press(const QPoint& from) { sendMouse(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton); }

    void moveTo(const QPoint& from, const QPoint& to)
    {
        constexpr int steps = 5;
        for (int i = 1; i <= steps; ++i)
        {
            sendMouse(QEvent::MouseMove, from + (to - from) * i / steps, Qt::NoButton, Qt::LeftButton);
        }
    }

    void drag(const QPoint& from, const QPoint& to)
    {
        press(from);
        moveTo(from, to);
        sendMouse(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
        QCoreApplication::processEvents();
    }

    Registry registry;
    QPointer<Context> context;
    QPointer<QWidget> window;
    pdf::PDFAppEditContentCanvas* canvas = nullptr;
    QPointer<pdf::PDFAppEditContentCardStack> stack;
};

class AppToolContentShadingTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();

    // The changes of a model (PDFAppEditContentShadingModels; no core needed)
    void modelStopPoints();
    void modelAxisOffset();
    void modelType();
    void modelStopAdded();
    void modelStopRemoved();
    void modelComponentsText();
    void modelSpace();
    void modelSwatch();

    // The service of the patterns: the new shadings, the swatch
    void choicesNewShadings();
    void chooseNewShading();
    void paintSwatch();

    // The card Shading
    void cardOfTheFrame();
    void cardOtherTypes();
    void cardAddAndRemove();
    void cardExtendAndType();
    void cardSpaceConverts();
    void cardStopColor();
    void cardTabOrder();

    // The handles of the shading of the selection (the tool Select, decision 1)
    void toolEntry();
    void handlesOperator();
    void handlesPattern();
    void handlesPatternRotated();
    void dragEndPoint();
    void dragStopBetween();
    void escapeDuringDrag();
    void modeEndsWithSelection();
    void handlesByKeyboard();
    void cardRefusedShowsDocument();

    // The last fixes of stage E4 (control review R24)
    void cardOpenStopFollowsRemoval();
    void tabWalksPastHandles();
    void handlesAwayFromTheFrame();
    void frameHandleWinsOverlap();
    void radialCenterHandles();
};

void AppToolContentShadingTest::initTestCase()
{
    // The texts of the frame are English with a decimal point
    pdf::PDFAppLocale::setUiLocale(QLocale(QLocale::English, QLocale::UnitedStates));
}

void AppToolContentShadingTest::modelStopPoints()
{
    using H = ShadingTestHelper;

    // A stop lies on the axis at its offset: start + offset x (end - start)
    const pdf::PDFContentShadingModel model = H::axial(QPointF(10, 20), QPointF(110, 20), { H::stop(0, { 1, 0, 0 }), H::stop(0.25, { 0, 1, 0 }), H::stop(1, { 0, 0, 1 }) });
    QVERIFY(H::isSame(Models::getStopPoint(model, 0), QPointF(10, 20)));
    QVERIFY(H::isSame(Models::getStopPoint(model, 1), QPointF(35, 20)));
    QVERIFY(H::isSame(Models::getStopPoint(model, 2), QPointF(110, 20)));

    // The radius handle: the center plus (r, 0)
    const pdf::PDFContentShadingModel circles = H::radial(QPointF(0, 0), 5, QPointF(50, 0), 20, { H::stop(0, { 1, 0, 0 }), H::stop(1, { 0, 0, 1 }) });
    QVERIFY(H::isSame(Models::getRadiusPoint(circles, false), QPointF(5, 0)));
    QVERIFY(H::isSame(Models::getRadiusPoint(circles, true), QPointF(70, 0)));
}

void AppToolContentShadingTest::modelAxisOffset()
{
    using H = ShadingTestHelper;

    // The projection onto the axis (10, 20) - (110, 20): x = 60 is the middle whatever y is; beyond the end 1.5
    const pdf::PDFContentShadingModel model = H::axial(QPointF(10, 20), QPointF(110, 20), { H::stop(0, { 0 }), H::stop(1, { 1 }) });
    QVERIFY(H::isSame(Models::getAxisOffset(model, QPointF(60, 99)), 0.5));
    QVERIFY(H::isSame(Models::getAxisOffset(model, QPointF(160, 20)), 1.5));

    // A slanted axis (0, 0) - (30, 40) of the length 50: the point (30, 40) is 1, (3, 4) is 0.1
    const pdf::PDFContentShadingModel slanted = H::axial(QPointF(0, 0), QPointF(30, 40), { H::stop(0, { 0 }), H::stop(1, { 1 }) });
    QVERIFY(H::isSame(Models::getAxisOffset(slanted, QPointF(3, 4)), 0.1));
}

void AppToolContentShadingTest::modelType()
{
    using H = ShadingTestHelper;
    const std::vector<pdf::PDFContentShadingStop> stops = { H::stop(0, { 1, 0, 0 }), H::stop(1, { 0, 0, 1 }) };

    // Axial (10, 20) - (40, 60) -> radial: both centers at the start, r0 = 0, r1 = the length of the axis (3-4-5: 50)
    const pdf::PDFContentShadingModel radial = Models::withType(H::axial(QPointF(10, 20), QPointF(40, 60), stops), 3);
    QCOMPARE(radial.shadingType, 3);
    QVERIFY(H::isSame(radial.start, QPointF(10, 20)));
    QVERIFY(H::isSame(radial.end, QPointF(10, 20)));
    QVERIFY(H::isSame(radial.startRadius, 0.0));
    QVERIFY(H::isSame(radial.endRadius, 50.0));
    QCOMPARE(radial.stops, stops);

    // Radial (0, 0) r 5, (50, 0) r 20 -> axial from the end center along x by the larger radius: (50, 0) - (70, 0)
    const pdf::PDFContentShadingModel axial = Models::withType(H::radial(QPointF(0, 0), 5, QPointF(50, 0), 20, stops), 2);
    QCOMPARE(axial.shadingType, 2);
    QVERIFY(H::isSame(axial.start, QPointF(50, 0)));
    QVERIFY(H::isSame(axial.end, QPointF(70, 0)));

    // Both radii 0: the axis is one unit long (an axis of the length 0 is refused by the core)
    const pdf::PDFContentShadingModel point = Models::withType(H::radial(QPointF(3, 4), 0, QPointF(3, 4), 0, stops), 2);
    QVERIFY(H::isSame(point.end, QPointF(4, 4)));
}

void AppToolContentShadingTest::modelStopAdded()
{
    using H = ShadingTestHelper;

    // Two stops: the new one in the middle, the color of the piece there (N = 1: the mean), the exponent of the piece
    std::optional<pdf::PDFContentShadingModel> added = Models::withStopAdded(H::axial(QPointF(0, 0), QPointF(1, 0), { H::stop(0, { 1, 0, 0 }), H::stop(1, { 0, 0, 1 }) }));
    QVERIFY(added);
    QCOMPARE(added->stops.size(), size_t(3));
    QVERIFY(H::isSame(added->stops[1].offset, 0.5));
    QVERIFY(H::isSame(added->stops[1].color, { 0.5, 0, 0.5 }));

    // N = 2: C0 + 0.5^2 (C1 - C0) = 1 - 0.25 and 0.25
    added = Models::withStopAdded(H::axial(QPointF(0, 0), QPointF(1, 0), { H::stop(0, { 1, 0, 0 }, 2.0), H::stop(1, { 0, 0, 1 }) }));
    QVERIFY(added);
    QVERIFY(H::isSame(added->stops[1].color, { 0.75, 0, 0.25 }));
    QVERIFY(H::isSame(added->stops[1].exponent, 2.0));

    // The widest gap: 0.25 - 1 (0.75 wide) -> 0.625
    added = Models::withStopAdded(H::axial(QPointF(0, 0), QPointF(1, 0), { H::stop(0, { 0 }), H::stop(0.25, { 0.5 }), H::stop(1, { 1 }) }));
    QVERIFY(added);
    QCOMPARE(added->stops.size(), size_t(4));
    QVERIFY(H::isSame(added->stops[2].offset, 0.625));
    QVERIFY(H::isSame(added->stops[2].color, { 0.75 }));

    // At the bound of the stops nothing is added
    std::vector<pdf::PDFContentShadingStop> many;
    for (size_t i = 0; i < pdf::PDFShadingWriter::MAXIMUM_STOPS; ++i)
    {
        many.push_back(H::stop(pdf::PDFReal(i) / pdf::PDFReal(pdf::PDFShadingWriter::MAXIMUM_STOPS - 1), { 0 }));
    }
    QVERIFY(!Models::withStopAdded(H::axial(QPointF(0, 0), QPointF(1, 0), std::move(many))));
}

void AppToolContentShadingTest::modelStopRemoved()
{
    using H = ShadingTestHelper;
    const pdf::PDFContentShadingModel model = H::axial(QPointF(0, 0), QPointF(1, 0), { H::stop(0, { 0 }), H::stop(0.4, { 0.5 }), H::stop(1, { 1 }) });

    // The middle one
    std::optional<pdf::PDFContentShadingModel> removed = Models::withStopRemoved(model, 1);
    QVERIFY(removed);
    QCOMPARE(removed->stops.size(), size_t(2));
    QVERIFY(H::isSame(removed->stops[1].color, { 1 }));

    // The first one: the next becomes the start (offset 0)
    removed = Models::withStopRemoved(model, 0);
    QVERIFY(removed);
    QVERIFY(H::isSame(removed->stops[0].offset, 0.0));
    QVERIFY(H::isSame(removed->stops[0].color, { 0.5 }));

    // The last one: the stop before becomes the end (offset 1)
    removed = Models::withStopRemoved(model, 2);
    QVERIFY(removed);
    QVERIFY(H::isSame(removed->stops[1].offset, 1.0));

    // Two stops are the least; an index out of the stops
    QVERIFY(!Models::withStopRemoved(*removed, 0));
    QVERIFY(!Models::withStopRemoved(model, 3));
}

void AppToolContentShadingTest::modelComponentsText()
{
    // The frame -shading: "0.23 · 0.51 · 0.96" (two decimals, the separator with a space on each side)
    QCOMPARE(Models::getComponentsText(ShadingTestHelper::stop(0, { 0.23, 0.51, 0.96 })), QStringLiteral("0.23 · 0.51 · 0.96"));
    QCOMPARE(Models::getComponentsText(ShadingTestHelper::stop(0, { 1 })), QStringLiteral("1.00"));
}

void AppToolContentShadingTest::modelSpace()
{
    using H = ShadingTestHelper;
    ShadingTestFixture setup(H::createDocument());
    QVERIFY(setup.open());

    // DeviceGray 0 and 1 into DeviceRGB without color management: the formulas of ISO 32000-2, 10.4.2 (r = g = b = gray)
    pdf::PDFContentShadingModel model = H::axial(QPointF(0, 0), QPointF(1, 0), { H::stop(0, { 0 }), H::stop(1, { 1 }) });
    model.space = pdf::PDFContentColorSpace::createDevice(pdf::PDFContentColorFamily::DeviceGray);
    QString errorText;
    const std::optional<pdf::PDFContentShadingModel> converted = Models::withSpace(setup.context->getSession(), model, pdf::PDFContentColorSpace::createDevice(pdf::PDFContentColorFamily::DeviceRGB),
                                                                                    pdf::RenderingIntent::RelativeColorimetric, &errorText);
    QVERIFY2(converted, qPrintable(errorText));
    QCOMPARE(converted->space.family, pdf::PDFContentColorFamily::DeviceRGB);
    QVERIFY(H::isSame(converted->stops[0].color, { 0, 0, 0 }));
    QVERIFY(H::isSame(converted->stops[1].color, { 1, 1, 1 }));
    QCOMPARE(converted->stops.size(), size_t(2));
}

void AppToolContentShadingTest::modelSwatch()
{
    using H = ShadingTestHelper;
    ShadingTestFixture setup(H::createDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentEditSession* session = setup.context->getSession();

    // Red at the left edge, blue at the right one, the mean in the middle (N = 1)
    const pdf::PDFContentShadingModel model = H::axial(QPointF(0, 0), QPointF(1, 0), { H::stop(0, { 1, 0, 0 }), H::stop(1, { 0, 0, 1 }) });
    const QImage image = Models::createSwatch(session, model, pdf::RenderingIntent::RelativeColorimetric, QSize(101, 10), 1.0).toImage();
    QCOMPARE(image.size(), QSize(101, 10));
    const QColor left = image.pixelColor(0, 5);
    const QColor middle = image.pixelColor(50, 5);
    const QColor right = image.pixelColor(100, 5);
    QVERIFY2(left.red() > 245 && left.blue() < 10, qPrintable(left.name()));
    QVERIFY2(right.blue() > 245 && right.red() < 10, qPrintable(right.name()));
    QVERIFY2(qAbs(middle.red() - 128) <= 6 && qAbs(middle.blue() - 128) <= 6, qPrintable(middle.name()));

    // An exponent of 2: the color at the middle is C0 + 0.25 (C1 - C0) - red 191, blue 64
    const pdf::PDFContentShadingModel curved = H::axial(QPointF(0, 0), QPointF(1, 0), { H::stop(0, { 1, 0, 0 }, 2.0), H::stop(1, { 0, 0, 1 }) });
    const QColor curvedMiddle = Models::createSwatch(session, curved, pdf::RenderingIntent::RelativeColorimetric, QSize(101, 10), 1.0).toImage().pixelColor(50, 5);
    QVERIFY2(qAbs(curvedMiddle.red() - 191) <= 6 && qAbs(curvedMiddle.blue() - 64) <= 6, qPrintable(curvedMiddle.name()));

    // A model, which is not editable (a mesh), has no picture
    pdf::PDFContentShadingModel mesh;
    mesh.shadingType = 4;
    QVERIFY(Models::createSwatch(session, mesh, pdf::RenderingIntent::RelativeColorimetric, QSize(10, 10), 1.0).isNull());
}

void AppToolContentShadingTest::choicesNewShadings()
{
    // KE.27 / contract 11: the choices behind "Pattern..." end with "New axial shading" and "New radial shading", the
    // first of them after a separator; nothing without an object, which takes a pattern
    ShadingTestFixture setup(ShadingTestHelper::createDocument());
    QVERIFY(setup.open());
    pdf::PDFAppEditContentPatternService* service = qobject_cast<pdf::PDFAppEditContentPatternService*>(setup.context->getService(QString::fromLatin1(pdf::PDFAppEditContentServiceIds::PATTERNS)));
    QVERIFY(service);
    QVERIFY(service->getChoices(false).empty());

    setup.select(setup.node(Kind::Path, 1));
    const std::vector<pdf::PDFAppEditContentPatternChoice> choices = service->getChoices(false);
    QVERIFY(choices.size() >= 2);
    const pdf::PDFAppEditContentPatternChoice& axial = choices[choices.size() - 2];
    const pdf::PDFAppEditContentPatternChoice& radial = choices.back();
    QCOMPARE(axial.title, QStringLiteral("New axial shading"));
    QCOMPARE(axial.id, QStringLiteral("new:axial"));
    QVERIFY(axial.isSeparated);
    QVERIFY(!axial.isCurrent);
    QCOMPARE(radial.title, QStringLiteral("New radial shading"));
    QCOMPARE(radial.id, QStringLiteral("new:radial"));
    QVERIFY(!radial.isSeparated);

    // The shading node alone takes no pattern
    setup.select(setup.node(Kind::Shading, 0));
    QVERIFY(service->getChoices(false).empty());
}

void AppToolContentShadingTest::chooseNewShading()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasNewShadingCommand() && H::hasReader());

    // "New axial shading" for the red path 120 150 30 20: ONE command; the path is filled with a new shading pattern of
    // the box (contract 10 "A NEW shading": /Matrix [30 0 0 20 120 150], /Coords [0 0 1 0], extended, red to white)
    ShadingTestFixture setup(H::createDocument());
    QVERIFY(setup.open());
    pdf::PDFAppEditContentPatternService* service = qobject_cast<pdf::PDFAppEditContentPatternService*>(setup.context->getService(QString::fromLatin1(pdf::PDFAppEditContentServiceIds::PATTERNS)));
    QVERIFY(service);
    const pdf::PDFContentNodeReference path = setup.node(Kind::Path, 1);
    setup.select(path);
    service->choose(QStringLiteral("new:axial"), false);
    QCOMPARE(setup.undoCount(), size_t(1));

    const Target target = Target::read(setup.context, path);
    QVERIFY(target.isEditable());
    QVERIFY(!target.isStroking);
    QVERIFY(target.model.isAxial());
    QVERIFY(H::isSame(target.model.start, QPointF(0, 0)));
    QVERIFY(H::isSame(target.model.end, QPointF(1, 0)));
    QVERIFY(target.model.isExtendedBefore && target.model.isExtendedAfter);
    QCOMPARE(target.model.stops.size(), size_t(2));
    QVERIFY(H::isSame(target.model.stops[0].color, { 1, 0, 0 }));
    QVERIFY(H::isSame(target.model.stops[1].color, { 1, 1, 1 }));
    QVERIFY(target.shadingToPage);
    QVERIFY(H::isSame(target.shadingToPage->map(QPointF(1, 1)), QPointF(150, 170)));

    // "New radial shading" for the stroke: the same path gets a radial one on its stroke, the fill keeps the axial one
    service->choose(QStringLiteral("new:radial"), true);
    QCOMPARE(setup.undoCount(), size_t(2));
    const pdf::PDFContentEditSession* session = setup.context->getSession();
    const std::optional<pdf::PDFContentPatternInfo> stroke = pdf::PDFContentPatterns::describe(session, pdf::PDFContentPatterns::getPatternOfNode(session, path.container, path.node, true));
    QVERIFY(stroke);
    QCOMPARE(stroke->shadingType, 3);
    QVERIFY(Target::read(setup.context, path).model.isAxial());
}

void AppToolContentShadingTest::paintSwatch()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader());

    // The swatch of the radial pattern fill: red in the center, blue at the edge; a plain fill has no picture
    ShadingTestFixture setup(H::createDocument());
    QVERIFY(setup.open());
    pdf::PDFAppEditContentPatternService* service = qobject_cast<pdf::PDFAppEditContentPatternService*>(setup.context->getService(QString::fromLatin1(pdf::PDFAppEditContentServiceIds::PATTERNS)));
    QVERIFY(service);
    const QImage image = service->getPaintSwatch(setup.node(Kind::Path, 0), false, QSize(41, 41), 1.0).toImage();
    QCOMPARE(image.size(), QSize(41, 41));
    const QColor center = image.pixelColor(20, 20);
    const QColor edge = image.pixelColor(40, 20);
    QVERIFY2(center.red() > 240 && center.blue() < 15, qPrintable(center.name()));
    QVERIFY2(edge.blue() > 230 && edge.red() < 25, qPrintable(edge.name()));
    QVERIFY(service->getPaintSwatch(setup.node(Kind::Path, 0), true, QSize(41, 41), 1.0).isNull());
    QVERIFY(service->getPaintSwatch(setup.node(Kind::Path, 1), false, QSize(41, 41), 1.0).isNull());
}

void AppToolContentShadingTest::cardOfTheFrame()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader());

    // The frame -shading: Type Axial, Color space DeviceRGB, "Stop 0 %" "0.23 · 0.51 · 0.96", "Stop 100 %" "0.66 · 0.33
    // · 0.97", the remove buttons disabled (two stops), Add stop, both Extend boxes checked, the note
    ShadingTestFixture setup(H::createDocument());
    QVERIFY(setup.open());
    setup.createStack();
    setup.select(setup.node(Kind::Shading, 0));
    QVERIFY(setup.stack->getCardIds().contains(QStringLiteral("shading")));
    QCOMPARE(setup.stack->getCardIds().indexOf(QStringLiteral("shading")), setup.stack->getCardIds().indexOf(QStringLiteral("selection")) + 1);

    pdf::PDFComboBox* type = setup.find<pdf::PDFComboBox>("editContentShadingType");
    pdf::PDFComboBox* space = setup.find<pdf::PDFComboBox>("editContentShadingSpace");
    QVERIFY(type && space);
    QCOMPARE(type->currentText(), QStringLiteral("Axial"));
    QCOMPARE(space->currentText(), QStringLiteral("DeviceRGB"));
    QCOMPARE(setup.find<pdf::PDFLabel>("editContentShadingStopTitle0")->text(), QStringLiteral("Stop 0 %"));
    QCOMPARE(setup.find<pdf::PDFLabel>("editContentShadingStopValues0")->text(), QStringLiteral("0.23 · 0.51 · 0.96"));
    QCOMPARE(setup.find<pdf::PDFLabel>("editContentShadingStopTitle1")->text(), QStringLiteral("Stop 100 %"));
    QCOMPARE(setup.find<pdf::PDFLabel>("editContentShadingStopValues1")->text(), QStringLiteral("0.66 · 0.33 · 0.97"));
    QVERIFY(!setup.find<pdf::PDFIconButton>("editContentShadingStopRemove0")->isEnabled());
    QVERIFY(!setup.find<pdf::PDFIconButton>("editContentShadingStopRemove1")->isEnabled());
    QVERIFY(setup.find<pdf::PDFTextLink>("editContentShadingAddStop")->isVisibleTo(setup.stack));
    QCOMPARE(setup.find<pdf::PDFTextLink>("editContentShadingAddStop")->text(), QStringLiteral("Add stop"));
    QCOMPARE(setup.find<QCheckBox>("editContentShadingExtendBefore")->text(), QStringLiteral("Extend before the start"));
    QCOMPARE(setup.find<QCheckBox>("editContentShadingExtendAfter")->text(), QStringLiteral("Extend after the end"));
    QVERIFY(setup.find<QCheckBox>("editContentShadingExtendBefore")->isChecked());
    QVERIFY(setup.find<QCheckBox>("editContentShadingExtendAfter")->isChecked());
    QCOMPARE(setup.find<pdf::PDFLabel>("editContentShadingNote")->text(),
             QStringLiteral("Axial and radial shadings with simple color functions are edited here. Mesh shadings (types 4 to 7) can only be moved and transformed."));

    // The swatch of a stop is the color of the stop (0.23 0.51 0.96 -> 59 130 245); a button (decision 2: it opens the
    // fields of the color of the stop), whose accessible name says which stop
    pdf::PDFColorSwatch* swatch = setup.find<pdf::PDFColorSwatch>("editContentShadingStopSwatch0");
    QVERIFY(swatch);
    const QColor color = swatch->getColor();
    QVERIFY2(qAbs(color.red() - 59) <= 2 && qAbs(color.green() - 130) <= 2 && qAbs(color.blue() - 245) <= 2, qPrintable(color.name()));
    QCOMPARE(swatch->accessibleName(), QStringLiteral("Color of the stop 0 %"));
    QCOMPARE(setup.find<pdf::PDFIconButton>("editContentShadingStopRemove1")->accessibleName(), QStringLiteral("Remove the stop 100 %"));

    // R21-11, the card Selection of frame 5: "Shading · axial" / "Footer band · 2 color stops" - FX28 (L4): the name of
    // the object as its row of the tab Objects has it (the resource /Sh0 of "/Sh0 sh"), then the stops
    QCOMPARE(setup.find<pdf::PDFLabel>("editContentSelectionTitle")->text(), QStringLiteral("Shading · axial"));
    QCOMPARE(setup.find<pdf::PDFLabel>("editContentSelectionSubtitle")->text(), QStringLiteral("Sh0 · 2 color stops"));

    // A path with a plain fill has no card Shading
    setup.select(setup.node(Kind::Path, 1));
    QVERIFY(!setup.stack->getCardIds().contains(QStringLiteral("shading")));

    // The radial pattern fill of a path has it: Type Radial
    setup.select(setup.node(Kind::Path, 0));
    QVERIFY(setup.stack->getCardIds().contains(QStringLiteral("shading")));
    QCOMPARE(setup.find<pdf::PDFComboBox>("editContentShadingType")->currentText(), QStringLiteral("Radial"));
    QVERIFY(!setup.find<QCheckBox>("editContentShadingExtendBefore")->isChecked());
}

void AppToolContentShadingTest::cardOtherTypes()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader());

    // A shading of the type 1 shows the note and no controls (contract 10: read only as far as the type)
    ShadingTestFixture setup(H::createDocument());
    QVERIFY(setup.open());
    setup.createStack();
    setup.select(setup.node(Kind::Shading, 1));
    QVERIFY(setup.stack->getCardIds().contains(QStringLiteral("shading")));
    QVERIFY(!setup.find<pdf::PDFComboBox>("editContentShadingType")->isVisibleTo(setup.stack));
    QVERIFY(!setup.find<QWidget>("editContentShadingStops")->isVisibleTo(setup.stack));
    QVERIFY(!setup.find<pdf::PDFTextLink>("editContentShadingAddStop")->isVisibleTo(setup.stack));
    QVERIFY(!setup.find<QCheckBox>("editContentShadingExtendBefore")->isVisibleTo(setup.stack));
    QVERIFY(setup.find<pdf::PDFLabel>("editContentShadingNote")->isVisibleTo(setup.stack));
}

void AppToolContentShadingTest::cardAddAndRemove()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader() && H::hasEditCommand());

    ShadingTestFixture setup(H::createDocument());
    QVERIFY(setup.open());
    setup.createStack();
    const pdf::PDFContentNodeReference node = setup.node(Kind::Shading, 0);
    setup.select(node);

    // Add stop: ONE command, the stop at 0.5 with the mean color of the two (N = 1)
    setup.find<pdf::PDFTextLink>("editContentShadingAddStop")->click();
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(1));
    Target target = Target::read(setup.context, setup.node(Kind::Shading, 0));
    QCOMPARE(target.model.stops.size(), size_t(3));
    QVERIFY(H::isSame(target.model.stops[1].offset, 0.5));
    QVERIFY(H::isSame(target.model.stops[1].color, { 0.445, 0.42, 0.965 }));
    QCOMPARE(setup.find<pdf::PDFLabel>("editContentShadingStopTitle1")->text(), QStringLiteral("Stop 50 %"));
    QVERIFY(setup.find<pdf::PDFIconButton>("editContentShadingStopRemove1")->isEnabled());

    // Remove the first stop: the middle one becomes the start (R24-9: a click of the card is an EditShading without a
    // merge key - contract 10: never merged -, so it is a step of its own)
    setup.find<pdf::PDFIconButton>("editContentShadingStopRemove0")->click();
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(2));
    target = Target::read(setup.context, setup.node(Kind::Shading, 0));
    QCOMPARE(target.model.stops.size(), size_t(2));
    QVERIFY(H::isSame(target.model.stops[0].offset, 0.0));
    QVERIFY(H::isSame(target.model.stops[0].color, { 0.445, 0.42, 0.965 }));
    QVERIFY(!setup.find<pdf::PDFIconButton>("editContentShadingStopRemove0")->isEnabled());
}

void AppToolContentShadingTest::cardExtendAndType()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader() && H::hasEditCommand());

    ShadingTestFixture setup(H::createDocument());
    QVERIFY(setup.open());
    setup.createStack();
    setup.select(setup.node(Kind::Shading, 0));

    // Extend before the start off: one command, the other value stays
    setup.find<QCheckBox>("editContentShadingExtendBefore")->click();
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(1));
    Target target = Target::read(setup.context, setup.node(Kind::Shading, 0));
    QVERIFY(!target.model.isExtendedBefore);
    QVERIFY(target.model.isExtendedAfter);

    // Type Radial: both centers at the start (0, 0), r1 = the length of the axis (100); the extend kept (merged with
    // the step before within the merge interval, or a step of its own)
    pdf::PDFComboBox* type = setup.find<pdf::PDFComboBox>("editContentShadingType");
    type->setCurrentIndex(1);
    Q_EMIT type->activated(1);
    setup.settle();
    QVERIFY(setup.undoCount() >= 1 && setup.undoCount() <= 2);
    target = Target::read(setup.context, setup.node(Kind::Shading, 0));
    QVERIFY(target.model.isRadial());
    QVERIFY(H::isSame(target.model.end, QPointF(0, 0)));
    QVERIFY(H::isSame(target.model.endRadius, 100.0));
    QVERIFY(!target.model.isExtendedBefore);
}

void AppToolContentShadingTest::cardSpaceConverts()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader() && H::hasEditCommand());

    // Color space DeviceCMYK: the stops converted by ISO 32000-2, 10.4.2.4 with BG = UCR = k (contract 2 without color
    // management): 0.23 0.51 0.96 -> c 0.77 m 0.49 y 0.04, k 0.04 -> 0.73 0.45 0 0.04; 0.66 0.33 0.97 -> 0.31 0.64 0 0.03
    ShadingTestFixture setup(H::createDocument());
    QVERIFY(setup.open());
    setup.createStack();
    setup.select(setup.node(Kind::Shading, 0));
    pdf::PDFComboBox* space = setup.find<pdf::PDFComboBox>("editContentShadingSpace");
    const int cmyk = space->findText(QStringLiteral("DeviceCMYK"));
    QVERIFY(cmyk >= 0);
    space->setCurrentIndex(cmyk);
    Q_EMIT space->activated(cmyk);
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(1));

    const Target target = Target::read(setup.context, setup.node(Kind::Shading, 0));
    QCOMPARE(target.model.space.family, pdf::PDFContentColorFamily::DeviceCMYK);
    QVERIFY(H::isSame(target.model.stops[0].color, { 0.73, 0.45, 0, 0.04 }, 1e-4));
    QVERIFY(H::isSame(target.model.stops[1].color, { 0.31, 0.64, 0, 0.03 }, 1e-4));
    QCOMPARE(setup.find<pdf::PDFComboBox>("editContentShadingSpace")->currentText(), QStringLiteral("DeviceCMYK"));
}

void AppToolContentShadingTest::cardStopColor()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader() && H::hasEditCommand());

    // Decision 2: a click on the swatch of a stop opens the fields of its color under its row - DeviceRGB: three fields
    // in percent (the rule of a paint row, owner 2026-12-04), the stop 0 shows 23, 51, 96 %. Green 80 %: one
    // EditShading, the stop 0.23 0.80 0.96 (value / 100 exactly, the other components keep their stored values); 85 % of
    // the same field merges with it (the merge key of the field: still one step of Undo); Blue 50 % of the same stop
    // is a step of its own. One stop open at a time; a second click closes it. A value typed and not confirmed is
    // committed by commitPendingEdits (10 % of Red). Another object closes the fields.
    ShadingTestFixture setup(H::createDocument());
    QVERIFY(setup.open());
    setup.createStack();
    const pdf::PDFContentNodeReference node = setup.node(Kind::Shading, 0);
    setup.select(node);
    QWidget* editor0 = setup.find<QWidget>("editContentShadingStopEditor0");
    QWidget* editor1 = setup.find<QWidget>("editContentShadingStopEditor1");
    QVERIFY(editor0 && editor1);
    QVERIFY(!editor0->isVisibleTo(setup.stack) && !editor1->isVisibleTo(setup.stack));

    setup.find<pdf::PDFColorSwatch>("editContentShadingStopSwatch0")->click();
    setup.settle();
    QVERIFY(editor0->isVisibleTo(setup.stack) && !editor1->isVisibleTo(setup.stack));
    pdf::PDFDoubleSpinBox* red = setup.find<pdf::PDFDoubleSpinBox>("editContentShadingStop0Value0");
    pdf::PDFDoubleSpinBox* green = setup.find<pdf::PDFDoubleSpinBox>("editContentShadingStop0Value1");
    pdf::PDFDoubleSpinBox* blue = setup.find<pdf::PDFDoubleSpinBox>("editContentShadingStop0Value2");
    QVERIFY(red && green && blue);
    QVERIFY(H::isSame(red->value(), 23.0) && H::isSame(green->value(), 51.0) && H::isSame(blue->value(), 96.0));
    QVERIFY(!setup.find<QWidget>("editContentShadingStop0Value3") || !setup.find<QWidget>("editContentShadingStop0Value3")->isVisibleTo(setup.stack));

    Q_EMIT green->valueEntered(80.0);
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(1));
    QVERIFY(H::isSame(Target::read(setup.context, node).model.stops[0].color, { 0.23, 0.80, 0.96 }));
    green = setup.find<pdf::PDFDoubleSpinBox>("editContentShadingStop0Value1");
    QVERIFY(green && H::isSame(green->value(), 80.0));
    Q_EMIT green->valueEntered(85.0);
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(1));
    QVERIFY(H::isSame(Target::read(setup.context, node).model.stops[0].color, { 0.23, 0.85, 0.96 }));
    Q_EMIT setup.find<pdf::PDFDoubleSpinBox>("editContentShadingStop0Value2")->valueEntered(50.0);
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(2));
    QVERIFY(H::isSame(Target::read(setup.context, node).model.stops[0].color, { 0.23, 0.85, 0.50 }));
    QVERIFY(H::isSame(Target::read(setup.context, node).model.stops[1].color, { 0.66, 0.33, 0.97 }));

    // One stop at a time; a second click closes
    setup.find<pdf::PDFColorSwatch>("editContentShadingStopSwatch1")->click();
    setup.settle();
    QVERIFY(!editor0->isVisibleTo(setup.stack) && editor1->isVisibleTo(setup.stack));
    setup.find<pdf::PDFColorSwatch>("editContentShadingStopSwatch1")->click();
    setup.settle();
    QVERIFY(!editor0->isVisibleTo(setup.stack) && !editor1->isVisibleTo(setup.stack));

    // A typed value, not confirmed, is committed before a leave (commitPendingEdits)
    setup.find<pdf::PDFColorSwatch>("editContentShadingStopSwatch0")->click();
    setup.settle();
    setup.stack->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(setup.stack));
    red = setup.find<pdf::PDFDoubleSpinBox>("editContentShadingStop0Value0");
    red->setFocus();
    red->selectAll();
    QTest::keyClicks(red, QStringLiteral("10"));
    QCOMPARE(setup.undoCount(), size_t(2));
    setup.context->commitPendingEdits();
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(3));
    QVERIFY(H::isSame(Target::read(setup.context, node).model.stops[0].color, { 0.10, 0.85, 0.50 }));

    // Another object: the fields close
    setup.select(setup.node(Kind::Path, 0));
    QVERIFY(!setup.find<QWidget>("editContentShadingStopEditor0")->isVisibleTo(setup.stack));
}

void AppToolContentShadingTest::cardTabOrder()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader() && H::hasEditCommand());

    // R21-17 (c): the Tab order follows the rows as they stand - Color space, then per stop its swatch and its remove
    // button, then Add stop and the two Extend boxes - also for a row of a stop created after the card (Add stop)
    ShadingTestFixture setup(H::createDocument());
    QVERIFY(setup.open());
    setup.createStack();
    setup.select(setup.node(Kind::Shading, 0));

    // The widgets of the card, which Tab reaches (the focus chain from Type: a Tab focus, shown), in the order of Tab
    const auto tabOrder = [&setup]()
    {
        QStringList names;
        QWidget* start = setup.find<QWidget>("editContentShadingType");
        QWidget* widget = start;
        for (int i = 0; widget && i < 1000; ++i)
        {
            widget = widget->nextInFocusChain();
            if (widget == start)
            {
                break;
            }
            if (widget && (widget->focusPolicy() & Qt::TabFocus) && widget->isVisibleTo(setup.stack) && widget->objectName().startsWith(QStringLiteral("editContentShading")))
            {
                names << widget->objectName().mid(18);
            }
        }
        return names;
    };
    QCOMPARE(tabOrder(), QStringList({ "Space", "StopSwatch0", "StopRemove0", "StopSwatch1", "StopRemove1", "AddStop", "ExtendBefore", "ExtendAfter" }));

    setup.find<pdf::PDFTextLink>("editContentShadingAddStop")->click();
    setup.settle();
    QCOMPARE(tabOrder(), QStringList({ "Space", "StopSwatch0", "StopRemove0", "StopSwatch1", "StopRemove1", "StopSwatch2", "StopRemove2", "AddStop", "ExtendBefore", "ExtendAfter" }));
}

void AppToolContentShadingTest::toolEntry()
{
    // The owner's decision of 2026-12-05 (frame 5: the tool Select is active, no mode pill): no mode to enter - neither
    // the tool SHADING nor the action EDIT_SHADING is registered, a Shading node has no editor tool (a double click
    // changes nothing). The plain selection of the Shading node shows its handles with the tool Select still active,
    // the status text of the frame; another object without a shading shows none.
    ShadingTestFixture setup(ShadingTestHelper::createDocument());
    QVERIFY(setup.open());
    // (FX26's request 4: the ids of the tool and of the action are gone with them - the old names are not registered)
    QVERIFY(!setup.registry.findTool(QStringLiteral("shading")));
    QVERIFY(!setup.registry.findAction(QStringLiteral("edit-shading")));
    const pdf::PDFContentContainerPointer container = setup.context->getContainer();
    QVERIFY(!setup.registry.findEditorTool(*container->getNode(setup.node(Kind::Shading, 0).node), *container));

    const Tool* handles = setup.showHandles(setup.node(Kind::Shading, 0));
    QVERIFY(handles);
    QCOMPARE(setup.toolId(), QStringLiteral("select"));
    QCOMPARE(handles->getHandles().size(), size_t(2));
    QCOMPARE(setup.controller()->getStatusText(), QStringLiteral("Axial shading · drag the end points or a color stop on the page"));
    QVERIFY(setup.controller()->getModeLabel().isEmpty());

    QVERIFY(!setup.showHandles(setup.node(Kind::Path, 1)));
    QVERIFY(setup.controller()->getStatusText() != QStringLiteral("Axial shading · drag the end points or a color stop on the page"));
}

void AppToolContentShadingTest::handlesOperator()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader());

    // Contract 10: the handles of sh are in the user space at the operator: "1 0 0 1 20 30 cm" with /Coords [0 0 100 0]
    // -> (20, 30) and (120, 30); the status text of the frame
    ShadingTestFixture setup(H::createDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentNodeReference node = setup.node(Kind::Shading, 0);
    const Tool* tool = setup.showHandles(node);
    QVERIFY(tool);
    const std::vector<Tool::Handle> handles = tool->getHandles();
    QCOMPARE(handles.size(), size_t(2));
    QVERIFY(H::isSame(handles[0].point, QPointF(20, 30)));
    QVERIFY(H::isSame(handles[1].point, QPointF(120, 30)));
    QCOMPARE(tool->getStatusText(), QStringLiteral("Axial shading · drag the end points or a color stop on the page"));
    QCOMPARE(setup.toolId(), QStringLiteral("select"));
}

void AppToolContentShadingTest::handlesPattern()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader());

    // A radial pattern fill: the pattern space (/Matrix [1 0 0 1 50 60]) - the centers (0, 0) and (50, 0) at (50, 60)
    // and (100, 60), the radius handles (0 + 5, 0) and (50 + 20, 0) at (55, 60) and (120, 60)
    ShadingTestFixture setup(H::createDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentNodeReference node = setup.node(Kind::Path, 0);
    const Tool* tool = setup.showHandles(node);
    QVERIFY(tool);
    const std::vector<Tool::Handle> handles = tool->getHandles();
    QCOMPARE(handles.size(), size_t(4));
    QVERIFY(H::isSame(handles[0].point, QPointF(50, 60)));
    QVERIFY(H::isSame(handles[1].point, QPointF(100, 60)));
    QCOMPARE(handles[2].kind, Tool::Handle::Kind::StartRadius);
    QVERIFY(H::isSame(handles[2].point, QPointF(55, 60)));
    QCOMPARE(handles[3].kind, Tool::Handle::Kind::EndRadius);
    QVERIFY(H::isSame(handles[3].point, QPointF(120, 60)));
}

void AppToolContentShadingTest::handlesPatternRotated()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader());

    // The worked example of contract 10: the content rotated by 90 degrees does not turn the pattern - the handles stand
    // at (50, 60) and (150, 60) of the page, a horizontal axis
    ShadingTestFixture setup(H::createRotatedDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentNodeReference node = setup.node(Kind::Path, 0);
    const Tool* tool = setup.showHandles(node);
    QVERIFY(tool);
    const std::vector<Tool::Handle> handles = tool->getHandles();
    QCOMPARE(handles.size(), size_t(2));
    QVERIFY(H::isSame(handles[0].point, QPointF(50, 60)));
    QVERIFY(H::isSame(handles[1].point, QPointF(150, 60)));
}

void AppToolContentShadingTest::dragEndPoint()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader() && H::hasEditCommand());

    // The end point (120, 30) dragged to (140, 50) of the page: ONE command at the release; in the space of sh (the page
    // minus (20, 30)) the end is (120, 20), the start stays (0, 0)
    ShadingTestFixture setup(H::createDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentNodeReference node = setup.node(Kind::Shading, 0);
    const Tool* tool = setup.showHandles(node);
    QVERIFY(tool);
    setup.drag(setup.pixel(QPointF(120, 30)), setup.pixel(QPointF(140, 50)));
    QCOMPARE(setup.undoCount(), size_t(1));

    const Target target = Target::read(setup.context, setup.node(Kind::Shading, 0));
    QVERIFY(H::isSame(target.model.start, QPointF(0, 0), 0.5));
    QVERIFY(H::isSame(target.model.end, QPointF(120, 20), 0.5));
    QCOMPARE(setup.toolId(), QStringLiteral("select"));

    // The handles stay on the selected object with its new shading (the selection did not change)
    QVERIFY(tool->getTarget().hasHandles());
    QVERIFY(setup.context->getSelection()->getCount() == 1 && setup.context->getSelection()->contains(node));
}

void AppToolContentShadingTest::dragStopBetween()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader() && H::hasEditCommand());

    // A stop between the end points lies on the axis at its offset (0.5: (70, 30)); dragged to (95, 70) it takes the
    // projection 0.75; dragged beyond the end it stays before it (the order of the stops; two stops at 1 are no shading)
    ShadingTestFixture setup(H::createDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentNodeReference node = setup.node(Kind::Shading, 0);
    setup.select(node);
    const Target first = Target::read(setup.context, node);
    QVERIFY(Target::execute(setup.context, first, *Models::withStopAdded(first.model)));
    QCOMPARE(setup.undoCount(), size_t(1));

    const Tool* tool = setup.showHandles(setup.node(Kind::Shading, 0));
    QVERIFY(tool);
    QVERIFY(H::isSame(tool->getHandles()[1].point, QPointF(70, 30)));
    // R24-9: a drag is an EditShading without a merge key (contract 10: "0: never merged") - a step of its own after
    // the step of the added stop
    setup.drag(setup.pixel(QPointF(70, 30)), setup.pixel(QPointF(95, 70)));
    QCOMPARE(setup.undoCount(), size_t(2));
    QVERIFY(H::isSame(Target::read(setup.context, setup.node(Kind::Shading, 0)).model.stops[1].offset, 0.75, 0.01));

    // Beyond the end: the last stop is the end at 1, a stop between stays 0.001 before it (the gap the tool keeps
    // from an end point, so that two stops never stand at 1)
    setup.drag(setup.pixel(QPointF(95, 30)), setup.pixel(QPointF(180, 30)));
    const Target target = Target::read(setup.context, setup.node(Kind::Shading, 0));
    QCOMPARE(target.model.stops.size(), size_t(3));
    QVERIFY(H::isSame(target.model.stops[1].offset, 0.999, 1e-9));
}

void AppToolContentShadingTest::escapeDuringDrag()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader());

    // Esc during a drag puts the handle back (no command, the handles stay); the next Esc belongs to the selection
    ShadingTestFixture setup(H::createDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentNodeReference node = setup.node(Kind::Shading, 0);
    const Tool* tool = setup.showHandles(node);
    QVERIFY(tool);
    setup.press(setup.pixel(QPointF(120, 30)));
    setup.moveTo(setup.pixel(QPointF(120, 30)), setup.pixel(QPointF(150, 60)));
    QVERIFY(tool->isDragActive());
    QVERIFY(!H::isSame(tool->getModel().end, QPointF(100, 0)));

    QVERIFY(setup.controller()->cancel());
    QVERIFY(!tool->isDragActive());
    QVERIFY(H::isSame(tool->getModel().end, QPointF(100, 0)));
    setup.sendMouse(QEvent::MouseButtonRelease, setup.pixel(QPointF(150, 60)), Qt::LeftButton, Qt::NoButton);
    QCoreApplication::processEvents();
    QCOMPARE(setup.undoCount(), size_t(0));
    QCOMPARE(setup.toolId(), QStringLiteral("select"));
    QVERIFY(tool->getTarget().hasHandles());

    // No drag and no focused handle: the tool has nothing to cancel (the GUI clears the selection then)
    QVERIFY(!setup.controller()->cancel());
}

void AppToolContentShadingTest::modeEndsWithSelection()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader());

    // The handles follow the selection at once (the canvas and the cards never edit different objects): another object
    // without a shading - none; the radial pattern fill of a path - its four handles; two objects - none; the selection
    // cleared - none (the target forgotten, no node of it kept)
    ShadingTestFixture setup(H::createDocument());
    QVERIFY(setup.open());
    const Tool* tool = setup.showHandles(setup.node(Kind::Shading, 0));
    QVERIFY(tool);
    setup.context->getSelection()->setNode(setup.node(Kind::Path, 1));
    QVERIFY(!tool->getTarget().isValid());
    QVERIFY(tool->getHandles().empty());
    setup.context->getSelection()->setNode(setup.node(Kind::Path, 0));
    QCOMPARE(tool->getHandles().size(), size_t(4));
    QVERIFY(tool->getTarget().node == setup.node(Kind::Path, 0));
    setup.context->getSelection()->setNodes({ setup.node(Kind::Path, 0), setup.node(Kind::Shading, 0) });
    QVERIFY(tool->getHandles().empty());
    setup.context->getSelection()->setNode(setup.node(Kind::Shading, 0));
    QCOMPARE(tool->getHandles().size(), size_t(2));
    setup.context->getSelection()->clear();
    QVERIFY(!tool->getTarget().isValid());
    QCOMPARE(setup.toolId(), QStringLiteral("select"));
}

void AppToolContentShadingTest::handlesByKeyboard()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader() && H::hasEditCommand());

    // Decision 1, zadani_gui.md 4.23 (as the nodes of a path): Tab walks the handles of the axial /Sh0 (the start
    // (20, 30), the end (120, 30) of the page) and leaves them after the last one (the key is not taken), Shift+Tab goes
    // back. Right moves the focused start by 1 pt, Shift+Up by 10 pt (the page at one pixel per point, y up): in the
    // space of sh (the page minus (20, 30)) the start is (1, 0), then (2, 0), then (2, 10) - the keys of one handle are
    // one step of Undo (the merge key of the handle). Esc takes the focus from the handle; an arrow then moves the
    // object (the tool Select: one Transform, a step of its own).
    ShadingTestFixture setup(H::createDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentNodeReference node = setup.node(Kind::Shading, 0);
    const Tool* tool = setup.showHandles(node);
    QVERIFY(tool);
    QVERIFY(!tool->getFocusedHandle());
    // (changed on purpose by decision 6 of the last fixes: the handles are a part of the Tab walk of the objects - the
    // tool Select has no Tab walk of its own, a Tab past the last handle goes to the next object; tabWalksPastHandles)
    QVERIFY(!setup.controller()->getActiveTool()->hasOwnTabWalk());

    const auto key = [&setup](int code, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QKeyEvent event(QEvent::KeyPress, code, modifiers);
        const bool isTaken = setup.controller()->keyPress(&event);
        QCoreApplication::processEvents();
        return isTaken;
    };
    QVERIFY(key(Qt::Key_Tab));
    QCOMPARE(tool->getFocusedHandle().value_or(99), size_t(0));
    QVERIFY(key(Qt::Key_Tab));
    QCOMPARE(tool->getFocusedHandle().value_or(99), size_t(1));
    QVERIFY(!key(Qt::Key_Tab));
    QVERIFY(key(Qt::Key_Backtab, Qt::ShiftModifier));
    QCOMPARE(tool->getFocusedHandle().value_or(99), size_t(0));

    QVERIFY(key(Qt::Key_Right));
    QCOMPARE(setup.undoCount(), size_t(1));
    QVERIFY(H::isSame(Target::read(setup.context, node).model.start, QPointF(1, 0), 1e-6));
    QVERIFY(key(Qt::Key_Right));
    QVERIFY(key(Qt::Key_Up, Qt::ShiftModifier));
    QCOMPARE(setup.undoCount(), size_t(1));
    const Target moved = Target::read(setup.context, node);
    QVERIFY(H::isSame(moved.model.start, QPointF(2, 10), 1e-6));
    QVERIFY(H::isSame(moved.model.end, QPointF(100, 0), 1e-6));
    QCOMPARE(tool->getFocusedHandle().value_or(99), size_t(0));
    QVERIFY(H::isSame(tool->getHandles()[0].point, QPointF(22, 40)));

    // Esc: the focus leaves the handle; the arrow belongs to the object again
    QVERIFY(setup.controller()->cancel());
    QVERIFY(!tool->getFocusedHandle());
    QVERIFY(key(Qt::Key_Right));
    QCOMPARE(setup.undoCount(), size_t(2));
    QVERIFY(H::isSame(tool->getHandles()[0].point, QPointF(23, 40)));
    QVERIFY(H::isSame(tool->getHandles()[1].point, QPointF(121, 30)));
    QCOMPARE(setup.toolId(), QStringLiteral("select"));
}

void AppToolContentShadingTest::cardRefusedShowsDocument()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader() && H::hasEditCommand());

    // R20-5 (5): inside the cell of the uncolored pattern /PU the EditShading of its sh is refused (ISO 32000-2,
    // 8.7.3.3; contract 10): Extend before the start clicked - no step of Undo, the shading unchanged, and the check box
    // shows the document again (unchecked), not the state the user clicked
    ShadingTestFixture setup(H::createUncoloredCellDocument(), true);
    QVERIFY(setup.open());
    setup.context->requestIsolation(setup.node(Kind::Path, 0));
    QVERIFY(QTest::qWaitFor([&setup]() { return setup.context->getIsolationPath().size() == 1; }, int(15000 * pdftest::AppDocumentFixture::getTimeoutFactor())));
    QCOMPARE(setup.context->getContainerKey().kind, pdf::PDFContentContainerKey::Kind::PatternCell);
    setup.createStack();
    const pdf::PDFContentNodeReference shading = setup.node(Kind::Shading, 0);
    QVERIFY(shading.isValid());
    setup.select(shading);
    QCheckBox* extend = setup.find<QCheckBox>("editContentShadingExtendBefore");
    QVERIFY(extend && extend->isVisibleTo(setup.stack) && extend->isEnabled());
    QVERIFY(!extend->isChecked());

    extend->click();
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(0));
    QVERIFY(!Target::read(setup.context, shading).model.isExtendedBefore);
    QVERIFY(!extend->isChecked());
}

void AppToolContentShadingTest::cardOpenStopFollowsRemoval()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader() && H::hasEditCommand());

    // R24-8: the open stop is kept by its identity. /Sh0 with two stops added (the middle of the widest gap, the first
    // of equal gaps: 0.5, then 0.25) has the stops 0, 0.25, 0.5, 1; the stop at 50 % (row 2) opened. The stop at 25 %
    // removed: the stop at 50 % is row 1 now and its fields stay open under it (not under row 2, the end stop); the
    // removal undone: row 2 again. The open stop removed itself: no fields open.
    ShadingTestFixture setup(H::createDocument());
    QVERIFY(setup.open());
    setup.createStack();
    setup.select(setup.node(Kind::Shading, 0));
    for (int i = 0; i < 2; ++i)
    {
        setup.find<pdf::PDFTextLink>("editContentShadingAddStop")->click();
        setup.settle();
    }
    Target target = Target::read(setup.context, setup.node(Kind::Shading, 0));
    QCOMPARE(target.model.stops.size(), size_t(4));
    QVERIFY(H::isSame(target.model.stops[1].offset, 0.25) && H::isSame(target.model.stops[2].offset, 0.5));
    const auto openRows = [&setup]()
    {
        QStringList rows;
        for (int i = 0; i < 4; ++i)
        {
            const QWidget* editor = setup.find<QWidget>(qPrintable(QStringLiteral("editContentShadingStopEditor%1").arg(i)));
            if (editor && editor->isVisibleTo(setup.stack))
            {
                rows << QString::number(i);
            }
        }
        return rows.join(QLatin1Char(','));
    };

    setup.find<pdf::PDFColorSwatch>("editContentShadingStopSwatch2")->click();
    setup.settle();
    QCOMPARE(openRows(), QStringLiteral("2"));

    setup.find<pdf::PDFIconButton>("editContentShadingStopRemove1")->click();
    setup.settle();
    QCOMPARE(Target::read(setup.context, setup.node(Kind::Shading, 0)).model.stops.size(), size_t(3));
    QCOMPARE(openRows(), QStringLiteral("1"));
    QCOMPARE(setup.find<pdf::PDFLabel>("editContentShadingStopTitle1")->text(), QStringLiteral("Stop 50 %"));

    QVERIFY(setup.context->getSession()->undo().has_value());
    setup.settle();
    QCOMPARE(openRows(), QStringLiteral("2"));

    setup.find<pdf::PDFIconButton>("editContentShadingStopRemove2")->click();
    setup.settle();
    QCOMPARE(openRows(), QString());
}

void AppToolContentShadingTest::tabWalksPastHandles()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader());

    // R24-2 (decision 6 of the last fixes, zadani_gui.md 4.20 with 4.23): the handles of a shading are a part of the
    // Tab walk of the objects. The walk selects the axial /Sh0 (2 handles), Tab walks its handles, the Tab after the
    // last one selects the next object - the path of the radial /P0 (4 handles: 2 centers, 2 radii, r0 = 5) - and
    // the focus stays on the canvas; after its 4 handles the red path. Shift+Tab back: the path of /P0 again, its
    // handles from the last one, before the first one /Sh0.
    ShadingTestFixture setup(H::createDocument());
    QVERIFY(setup.open());
    setup.window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(setup.window));
    pdf::PDFAppEditContentView* view = setup.canvas->getView();
    view->setFocus();
    QVERIFY(view->hasFocus());
    const pdf::PDFContentNodeReference sh0 = setup.node(Kind::Shading, 0);
    const pdf::PDFContentNodeReference radialPath = setup.node(Kind::Path, 0);
    const pdf::PDFContentNodeReference redPath = setup.node(Kind::Path, 1);
    const auto* select = dynamic_cast<const pdf::PDFAppEditContentSelectTool*>(setup.controller()->getActiveTool());
    QVERIFY(select);
    const Tool* tool = select->getShadingHandles();
    const auto isSelected = [&setup](const pdf::PDFContentNodeReference& node)
    {
        const std::vector<pdf::PDFContentNodeReference>& nodes = setup.context->getSelection()->getNodes();
        return nodes.size() == 1 && nodes.front() == node;
    };

    QTest::keyClick(view, Qt::Key_Tab);
    QVERIFY(isSelected(sh0));
    QVERIFY(!tool->getFocusedHandle());
    for (size_t handle = 0; handle < 2; ++handle)
    {
        QTest::keyClick(view, Qt::Key_Tab);
        QCOMPARE(tool->getFocusedHandle().value_or(99), handle);
        QVERIFY(isSelected(sh0));
    }
    QTest::keyClick(view, Qt::Key_Tab);
    QVERIFY(isSelected(radialPath));
    QVERIFY(view->hasFocus());
    QVERIFY(!tool->getFocusedHandle());
    for (size_t handle = 0; handle < 4; ++handle)
    {
        QTest::keyClick(view, Qt::Key_Tab);
        QCOMPARE(tool->getFocusedHandle().value_or(99), handle);
    }
    QTest::keyClick(view, Qt::Key_Tab);
    QVERIFY(isSelected(redPath));
    QVERIFY(view->hasFocus());

    QTest::keyClick(view, Qt::Key_Tab, Qt::ShiftModifier);
    QVERIFY(isSelected(radialPath));
    for (size_t handle = 4; handle > 0; --handle)
    {
        QTest::keyClick(view, Qt::Key_Tab, Qt::ShiftModifier);
        QCOMPARE(tool->getFocusedHandle().value_or(99), handle - 1);
    }
    QTest::keyClick(view, Qt::Key_Tab, Qt::ShiftModifier);
    QVERIFY(isSelected(sh0));
    QVERIFY(view->hasFocus());
    QCOMPARE(setup.undoCount(), size_t(0));
}

void AppToolContentShadingTest::handlesAwayFromTheFrame()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader() && H::hasEditCommand());

    // R24-4 (decision 8 of the last fixes): the stops of /PA lie on the lower corners of the box 0 0 100 50, where the
    // corner handles of the frame are (3 px outside, hit within 7 px). The frame handles win: the stops are shown and
    // hit 16 px (the page at one pixel per point) along the axis toward the inside - at (16, 0) and (84, 0) - with a
    // line to their true points (0, 0), (100, 0). A press on the corner is a resize of the frame, not a drag of the
    // stop. A drag of the shown start by (20, 10) moves its TRUE point by the move of the pointer: the start of the
    // axis is (20, 10) (the identity /Matrix: the pattern space is the page), the end stays; one EditShading.
    ShadingTestFixture setup(H::createFrameDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentNodeReference node = setup.node(Kind::Path, 0);
    const Tool* tool = setup.showHandles(node);
    QVERIFY(tool);
    const std::vector<Tool::Handle> handles = tool->getHandles();
    QCOMPARE(handles.size(), size_t(2));
    QVERIFY(H::isSame(handles[0].point, QPointF(0, 0), 1e-3));
    QVERIFY(H::isSame(handles[1].point, QPointF(100, 0), 1e-3));
    QVERIFY(H::isSame(handles[0].shownPoint, QPointF(16, 0), 1e-3));
    QVERIFY(H::isSame(handles[1].shownPoint, QPointF(84, 0), 1e-3));
    QVERIFY(handles[0].isShown && handles[1].isShown);
    QVERIFY(!tool->getHandleAt(QPointF(0, 0)));
    const std::optional<Tool::Handle> start = tool->getHandleAt(QPointF(16, 0));
    QVERIFY(start && start->kind == Tool::Handle::Kind::Stop && start->stop == 0);

    // The press on the lower left corner of the frame: a resize (pending behind the drag distance), no shading drag
    const auto* select = dynamic_cast<const pdf::PDFAppEditContentSelectTool*>(setup.controller()->getActiveTool());
    QVERIFY(select);
    const pdf::PDFAppEditContentSelectionItem* frame = setup.canvas->getScene()->getSelectionItem();
    QVERIFY(frame->getHandleAt(QPointF(0, 0), setup.canvas->getScene()->getPixelSize()) != pdf::PDFAppEditContentSelectionItem::Handle::None);
    setup.press(setup.pixel(QPointF(0, 0)));
    QCOMPARE(select->getGesture(), pdf::PDFAppEditContentSelectTool::Gesture::Pending);
    QVERIFY(!tool->isDragActive());
    setup.sendMouse(QEvent::MouseButtonRelease, setup.pixel(QPointF(0, 0)), Qt::LeftButton, Qt::NoButton);
    QCoreApplication::processEvents();
    QCOMPARE(setup.undoCount(), size_t(0));

    // The drag of the shown start
    setup.drag(setup.pixel(QPointF(16, 0)), setup.pixel(QPointF(36, 10)));
    QCOMPARE(setup.undoCount(), size_t(1));
    const Target target = Target::read(setup.context, setup.node(Kind::Path, 0));
    QVERIFY(H::isSame(target.model.start, QPointF(20, 10), 0.5));
    QVERIFY(H::isSame(target.model.end, QPointF(100, 0), 1e-6));
}

void AppToolContentShadingTest::frameHandleWinsOverlap()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader());

    // R24-4 (decision 8 of the last fixes: the handles of the frame first): the start of /PB (-11, 197) is 8 px from the
    // lower left corner handle of the frame (-3, 197) - outside of its hit square (7 px), so it is drawn at its true
    // point; a press at (-6, 197) lies in both hit areas (3 px from the corner, 5 px from the stop) and is a resize of
    // the frame, not a drag of the stop
    ShadingTestFixture setup(H::createFrameDocument());
    QVERIFY(setup.open());
    const Tool* tool = setup.showHandles(setup.node(Kind::Path, 2));
    QVERIFY(tool);
    const std::vector<Tool::Handle> handles = tool->getHandles();
    QCOMPARE(handles.size(), size_t(2));
    QVERIFY(H::isSame(handles[0].shownPoint, QPointF(-11, 197), 1e-3));
    QVERIFY(tool->getHandleAt(QPointF(-6, 197)));
    const pdf::PDFAppEditContentSelectionItem* frame = setup.canvas->getScene()->getSelectionItem();
    QCOMPARE(frame->getHandleAt(QPointF(-6, 197), setup.canvas->getScene()->getPixelSize()), pdf::PDFAppEditContentSelectionItem::Handle::BottomLeft);

    const auto* select = dynamic_cast<const pdf::PDFAppEditContentSelectTool*>(setup.controller()->getActiveTool());
    QVERIFY(select);
    setup.press(setup.pixel(QPointF(-6, 197)));
    QCOMPARE(select->getGesture(), pdf::PDFAppEditContentSelectTool::Gesture::Pending);
    QVERIFY(!tool->isDragActive());
    setup.sendMouse(QEvent::MouseButtonRelease, setup.pixel(QPointF(-6, 197)), Qt::LeftButton, Qt::NoButton);
    QCoreApplication::processEvents();
    QCOMPARE(setup.undoCount(), size_t(0));
}

void AppToolContentShadingTest::radialCenterHandles()
{
    using H = ShadingTestHelper;
    QVERIFY(H::hasReader());

    // R24-4 (decision 8 of the last fixes): /PR has both centers in the middle (50, 125) of the box 0 100 100 50 and
    // the start radius 0. The radius handle of the radius 0 is neither drawn nor hit: a press in the middle takes the
    // start center (stop 0), never the start radius. The end center (stop 1) on the start center is shown 16 px along
    // -y of the pattern space (the axis has no length): (50, 109). The end radius handle (100, 125) lies on the handle
    // of the middle of the right edge (103, 125): shown 16 px toward its center, (84, 125); a press on (103, 125) is a
    // resize of the frame.
    ShadingTestFixture setup(H::createFrameDocument());
    QVERIFY(setup.open());
    const Tool* tool = setup.showHandles(setup.node(Kind::Path, 1));
    QVERIFY(tool);
    const std::vector<Tool::Handle> handles = tool->getHandles();
    QCOMPARE(handles.size(), size_t(4));
    QCOMPARE(handles[2].kind, Tool::Handle::Kind::StartRadius);
    QVERIFY(!handles[2].isShown);
    QVERIFY(handles[0].isShown && handles[1].isShown && handles[3].isShown);
    QVERIFY(H::isSame(handles[0].shownPoint, QPointF(50, 125), 1e-3));
    QVERIFY(H::isSame(handles[1].point, QPointF(50, 125), 1e-3));
    QVERIFY(H::isSame(handles[1].shownPoint, QPointF(50, 109), 1e-3));
    QVERIFY(H::isSame(handles[3].point, QPointF(100, 125), 1e-3));
    QVERIFY(H::isSame(handles[3].shownPoint, QPointF(84, 125), 1e-3));

    const std::optional<Tool::Handle> center = tool->getHandleAt(QPointF(50, 125));
    QVERIFY(center && center->kind == Tool::Handle::Kind::Stop && center->stop == 0);
    const std::optional<Tool::Handle> end = tool->getHandleAt(QPointF(50, 109));
    QVERIFY(end && end->kind == Tool::Handle::Kind::Stop && end->stop == 1);
    const std::optional<Tool::Handle> radius = tool->getHandleAt(QPointF(84, 125));
    QVERIFY(radius && radius->kind == Tool::Handle::Kind::EndRadius);

    const auto* select = dynamic_cast<const pdf::PDFAppEditContentSelectTool*>(setup.controller()->getActiveTool());
    QVERIFY(select);
    setup.press(setup.pixel(QPointF(103, 125)));
    QCOMPARE(select->getGesture(), pdf::PDFAppEditContentSelectTool::Gesture::Pending);
    QVERIFY(!tool->isDragActive());
    setup.sendMouse(QEvent::MouseButtonRelease, setup.pixel(QPointF(103, 125)), Qt::LeftButton, Qt::NoButton);
    QCoreApplication::processEvents();
    QCOMPARE(setup.undoCount(), size_t(0));
}

QTEST_MAIN(AppToolContentShadingTest)

#include "tst_apptoolcontentshadingtest.moc"
