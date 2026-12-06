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

// Edit Content, stage E4, package P43 (forms, groups, patterns, shading), the GUI: the isolation (the rows of the head
// of pdfappeditcontentisolation.h), the cards Shared content, Shading and Tiling pattern, the group rows of the card
// Transparency, the tool Shading, the service of the patterns (pdfappeditcontentisolation.*,
// pdfappeditcontentcards_groups.*). The context of each test has its own registry with the entries of the package
// only, over a page written by hand; the expected values come from the content of the page and from the contract of
// the service (pdfappeditcontentcontext.h), never from a run.

#include "appdocumentfixture.h"
#include "contenttestdocuments.h"
#include "contenttestfonts.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcards_appearance.h"
#include "pdfappeditcontentcards_geometry.h"
#include "pdfappeditcontentcards_groups.h"
#include "pdfappeditcontentclipboard.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentisolation.h"
#include "pdfappeditcontentitems.h"
#include "pdfappeditcontentpanels_layers.h"
#include "pdfappeditcontentpanels_objects.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontenttools_shapes.h"
#include "pdfappeditcontentview.h"
#include "pdfappworkspace.h"

#include "pdfcomponentbuttons.h"
#include "pdfcomponentsections.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"

#include "pdfcontentcommands.h"
#include "pdfcontentcommands_groups.h"
#include "pdfcontentcommands_layers.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentstreamwriter.h"
#include "pdfcontentundostack.h"
#include "pdfdocumentbuilder.h"

#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QGraphicsItem>
#include <QImage>
#include <QPainter>
#include <QRadioButton>
#include <QToolButton>
#include <QGuiApplication>
#include <QMimeData>
#include <QPushButton>
#include <QFutureWatcher>
#include <QSignalSpy>
#include <QVBoxLayout>
#include <QtTest>

#include <memory>
#include <set>

using Context = pdf::PDFAppEditContentContext;
using Registry = pdf::PDFAppEditContentRegistry;
using Documents = pdftest::ContentTestDocuments;
using Kind = pdf::PDFContentNodeKind;

/// FX28: a service in place of the service of the patterns, which is no PDFAppEditContentPatterns - no owners job, the
/// uses are those of the loaded containers (PDFAppEditContentGroupCards::getUses without the service)
class ContentGroupsNoPatternsEntry : public pdf::PDFAppEditContentServiceEntry
{
public:
    virtual QString getId() const override { return QString::fromLatin1(pdf::PDFAppEditContentServiceIds::PATTERNS); }
    virtual QObject* createService(pdf::PDFAppEditContentContext* context, QObject* parent) const override
    {
        Q_UNUSED(context);
        return new QObject(parent);
    }
};

/// One test: the registry of the package and a context over the document
class ContentGroupsSetup
{
public:
    explicit ContentGroupsSetup(pdf::PDFDocumentPointer document)
    {
        pdf::PDFAppEditContentGroupCards::registerParts(&registry);
        context = new Context(std::move(document), pdf::PDFCMSPointer(), &registry, nullptr);
    }

    ~ContentGroupsSetup()
    {
        if (context)
        {
            pdf::PDFDeferredDeletion::retire(context.data());
        }
        pdf::PDFDeferredDeletion::flush();
    }

    /// Shows the page 0 and waits for its container
    bool open()
    {
        QSignalSpy loaded(context.data(), &Context::containerChanged);
        context->setPage(0);
        if (!context->getContainer() && !loaded.wait(15000 * pdftest::AppDocumentFixture::getTimeoutFactor()))
        {
            return false;
        }
        return context->getContainer() != nullptr;
    }

    pdf::PDFAppEditContentPatternService* patterns() const
    {
        return qobject_cast<pdf::PDFAppEditContentPatternService*>(context->getService(QString::fromLatin1(pdf::PDFAppEditContentServiceIds::PATTERNS)));
    }

    /// The node of a kind among the children of the root of the shown container, by its order
    pdf::PDFContentNodeReference node(Kind kind, size_t index = 0) const
    {
        const pdf::PDFContentContainerPointer container = context->getContainer();
        if (container)
        {
            for (const pdf::PDFContentNodePointer& child : container->getRoot()->getChildren())
            {
                if (child->getKind() == kind && index-- == 0)
                {
                    return pdf::PDFContentNodeReference{ container->getKey(), child->getId() };
                }
            }
        }
        return pdf::PDFContentNodeReference();
    }

    /// The written content of the shown container as its tokens
    QByteArray written() const
    {
        const pdf::PDFContentContainerPointer container = context->getContainer();
        return container ? Documents::tokens(pdf::PDFContentStreamWriter::write(*container).content) : QByteArray("<not loaded>");
    }

    /// The reference of a pattern of the resources of the shown container
    pdf::PDFObjectReference pattern(const char* name) const
    {
        const pdf::PDFContentContainerPointer container = context->getContainer();
        const pdf::PDFObject object = container ? container->getResources().getObject(pdf::PDFContentResourceCategory::Pattern, name) : pdf::PDFObject();
        return object.isReference() ? object.getReference() : pdf::PDFObjectReference();
    }

    Registry registry;
    QPointer<Context> context;
};

/// The isolation (contract 12): the tools, the items and the parts of the package over a canvas shown at one pixel
/// per point
class ContentIsolationSetup
{
public:
    using Key = pdf::PDFContentContainerKey;
    using Level = pdf::PDFAppEditContentIsolationLevel;
    using Reference = pdf::PDFContentNodeReference;

    /// \param isWithPanels The tab Objects, the cards of stage E1 and the clipboard are registered too
    explicit ContentIsolationSetup(pdf::PDFDocumentPointer document, bool isWithPanels = false)
    {
        pdf::PDFAppEditContentTools::registerParts(&registry);
        pdf::PDFAppEditContentItems::registerParts(&registry);
        pdf::PDFAppEditContentShapeTools::registerParts(&registry);
        pdf::PDFAppEditContentIsolation::registerParts(&registry);
        pdf::PDFAppEditContentGroupCards::registerParts(&registry);
        if (isWithPanels)
        {
            pdf::PDFAppEditContentObjectsPanel::registerParts(&registry);
            pdf::PDFAppEditContentCardStack::registerParts(&registry);
            pdf::PDFAppEditContentClipboard::registerParts(&registry);
        }
        context = new Context(std::move(document), pdf::PDFCMSPointer(), &registry, nullptr);
        window = new QWidget();
        QVBoxLayout* layout = new QVBoxLayout(window);
        canvas = new pdf::PDFAppEditContentCanvas(context, window);
        layout->addWidget(canvas, 1);
        window->resize(800, 800);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
    }

    ~ContentIsolationSetup()
    {
        pdf::PDFDeferredDeletion::retire(window.data());
        pdf::PDFDeferredDeletion::retire(context.data());
        pdf::PDFDeferredDeletion::flush();
    }

    static int timeout() { return int(15000 * pdftest::AppDocumentFixture::getTimeoutFactor()); }

    /// Shows the page 0 at one pixel per point and waits for its container
    bool open()
    {
        QSignalSpy loaded(context.data(), &Context::containerChanged);
        context->setPage(0);
        if (!context->getContainer() && !loaded.wait(timeout()))
        {
            return false;
        }
        QCoreApplication::processEvents();
        pdf::PDFAppEditContentView* view = canvas->getView();
        view->setZoom(72.0 / view->logicalDpiX());
        view->centerOn(QPointF(100.0, 100.0));
        view->setFocus();
        context->getToolController()->activateSelectTool();
        QCoreApplication::processEvents();
        return context->getContainer() && context->isEditingAllowed();
    }

    pdf::PDFContentEditSession* session() const { return context->getSession(); }
    const std::vector<Level>& path() const { return context->getIsolationPath(); }
    pdf::PDFAppEditContentScene* scene() const { return context->getScene(); }
    Key page() const { return context->getPageKey(); }

    /// Waits until the container is loaded
    bool wait(const Key& key) const
    {
        return key.isValid() && QTest::qWaitFor([this, &key]() { return session()->getContainer(key) != nullptr; }, timeout());
    }

    /// The node of a kind among the children of a node of a container (of its root by default), by its order
    Reference child(const Key& key, Kind kind, size_t index = 0, pdf::PDFContentNodeId parent = pdf::PDFContentNodeId()) const
    {
        const pdf::PDFContentContainerPointer container = session()->getContainer(key);
        const pdf::PDFContentNodePointer node = container ? (parent.isValid() ? container->getNode(parent) : container->getRoot()) : pdf::PDFContentNodePointer();
        if (node)
        {
            for (const pdf::PDFContentNodePointer& item : node->getChildren())
            {
                if (item->getKind() == kind && index-- == 0)
                {
                    return Reference{ key, item->getId() };
                }
            }
        }
        return Reference();
    }

    /// The root of a loaded container
    Reference root(const Key& key) const
    {
        const pdf::PDFContentContainerPointer container = session()->getContainer(key);
        return container ? Reference{ key, container->getRoot()->getId() } : Reference();
    }

    /// The key of the form / of the cell of the pattern, which the resources of a loaded container name
    Key form(const Key& owner, const char* name) const
    {
        const pdf::PDFContentContainerPointer container = session()->getContainer(owner);
        const pdf::PDFObject object = container ? container->getResources().getObject(pdf::PDFContentResourceCategory::XObject, name) : pdf::PDFObject();
        return object.isReference() ? Key::createForm(object.getReference()) : Key();
    }

    Key cell(const char* name) const
    {
        const pdf::PDFContentContainerPointer container = session()->getContainer(page());
        const pdf::PDFObject object = container ? container->getResources().getObject(pdf::PDFContentResourceCategory::Pattern, name) : pdf::PDFObject();
        return object.isReference() ? Key::createPatternCell(object.getReference()) : Key();
    }

    /// Asks for the isolation of the node and waits for the path of \p size levels
    bool enter(const Reference& node, size_t size)
    {
        context->requestIsolation(node);
        return QTest::qWaitFor([this, size]() { return path().size() == size; }, timeout());
    }

    /// The written content of a loaded container as its tokens
    QByteArray written(const Key& key) const
    {
        const pdf::PDFContentContainerPointer container = session()->getContainer(key);
        return container ? Documents::tokens(pdf::PDFContentStreamWriter::write(*container).content) : QByteArray("<not loaded>");
    }

    QWidget* bar() const { return canvas->findChild<QWidget*>(QStringLiteral("editContentIsolationBar")); }
    QString status() const { return context->getPartStatusText(true); }
    QString tool() const { return context->getToolController()->getActiveToolId(); }

    QPoint pixel(const QPointF& scenePoint) const { return canvas->getView()->mapFromScene(scenePoint); }

    void sendMouse(QEvent::Type type, const QPoint& position, Qt::MouseButton mouseButton, Qt::MouseButtons buttons)
    {
        QWidget* viewport = canvas->getView()->viewport();
        QMouseEvent event(type, QPointF(position), viewport->mapToGlobal(QPointF(position)), mouseButton, buttons, Qt::NoModifier);
        QApplication::sendEvent(viewport, &event);
    }

    void drag(const QPoint& from, const QPoint& to)
    {
        sendMouse(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        constexpr int steps = 5;
        for (int i = 1; i <= steps; ++i)
        {
            sendMouse(QEvent::MouseMove, from + (to - from) * i / steps, Qt::NoButton, Qt::LeftButton);
        }
        sendMouse(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
        QCoreApplication::processEvents();
    }

    Registry registry;
    QPointer<Context> context;
    QPointer<QWidget> window;
    QPointer<pdf::PDFAppEditContentCanvas> canvas;
};

class AppToolContentGroupsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // The service of the patterns (PDFAppEditContentPatternService)
    void patternServiceChoices();
    void patternServiceChoose();
    void patternServiceLabel();
    void patternServiceSignals();

    // The isolation (contract 12, the rows of the head of pdfappeditcontentisolation.h)
    void enterForm();
    void enterOrder();
    void enterGroupAndCell();
    void enterNotLoaded();
    void enterRefused();
    void leaveOneLevel();
    void leaveBySegment();
    void leaveCommitsPending();
    void leaveByPageSwitch();
    void leaveByApply();
    void undoOfCreation();
    void undoKeepsLevel();
    void undoOutsideDoesNotEnter();
    void barSegmentsAndTag();
    void readOnlyLevel();
    void statusOfTheLevel();
    void sceneOfTheLevel();
    void commandsUseTheLevel();
    void makeUniqueAction();

    // Inside of a level: the tab Objects, the card Selection, the frame, Paste (P43b, step 1)
    void objectsTabInsideLevel();
    void objectsTabLayerFromModel();
    void dragSourcesAssignLayer();
    void selectionCardInsideLevel();
    void isolationFrame();
    void pasteInsideLevel();
    void plainTextPastedInsideLevel();

    // Requests 2 and 3 of P43: the selection of a level, the gestures inside of a level (P43b, steps 2 and 3)
    void selectionTakesOnlyTheLevel();
    void gesturesInsideRotatedForm();
    void dragEndsWithTheLevel();
    void levelClippedToTheBox();
    void languageChangeUpdatesStatus();
    void selectionTextsOfTheFrames();

    // The cards Shared content, Tiling pattern, the group rows of Transparency, Make Transparency Group (steps 4 - 6)
    void sharedContentCard();
    void transparencyGroupRows();
    void transparencyGroupRowsRefused();
    void makeTransparencyGroupAction();
    void tilingPatternCard();

    // The last fixes of stage E4 (control review R24)
    void ownersJobOneAtATime();
    void positionCardInsideForm();
    void paintRowsInsideUncoloredCell();

    // FX28 (L4): texts, which could show a count 0
    void textsWithoutCount();

private:
    /// A page with a use of the transparency group /FmG (/Group << /S /Transparency >>), a use of the plain form /FmP and
    /// the two squares 0 0 10 10 and 5 5 10 10
    static pdf::PDFDocumentPointer createGroupDocument()
    {
        using pdf::PDFObject;

        return pdf::PDFDocumentPointer(new pdf::PDFDocument(Documents::createDocument("/FmG Do /FmP Do 0 0 10 10 re f 5 5 10 10 re f", [](pdf::PDFDocumentBuilder* builder)
        {
            const auto addForm = [builder](Documents::DictionaryEntries entries, int x)
            {
                entries.emplace_back("Type", PDFObject::createName("XObject"));
                entries.emplace_back("Subtype", PDFObject::createName("Form"));
                entries.emplace_back("BBox", Documents::createIntegerArrayObject({ x, 100, x + 20, 120 }));
                entries.emplace_back("Resources", Documents::createDictionaryObject({ }));
                return Documents::addStreamObject(builder, std::move(entries), QStringLiteral("%1 100 20 20 re f").arg(x).toLatin1());
            };
            pdf::PDFDictionaryBuilder resources;
            resources.addEntry(pdf::PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "FmG", addForm({ { "Group", Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") } }) } }, 100) },
                                                                                                             { "FmP", addForm({ }, 150) } }));
            return resources;
        })));
    }

    /// A page with the use of the form /FmR (/Matrix [0 2 -2 0 100 50]: a rotation by 90 degrees and a scale by 2,
    /// ISO 32000-2, 8.10.1 - the point (x, y) of the form is (100 - 2y, 50 + 2x) on the page), which holds the square
    /// 0 0 20 20, and the square 150 150 10 10 of the page
    static pdf::PDFDocumentPointer createRotatedFormDocument()
    {
        using pdf::PDFObject;

        return pdf::PDFDocumentPointer(new pdf::PDFDocument(Documents::createDocument("/FmR Do 150 150 10 10 re f", [](pdf::PDFDocumentBuilder* builder)
        {
            const PDFObject form = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") },
                                                                         { "Subtype", PDFObject::createName("Form") },
                                                                         { "BBox", Documents::createIntegerArrayObject({ 0, 0, 20, 20 }) },
                                                                         { "Matrix", Documents::createIntegerArrayObject({ 0, 2, -2, 0, 100, 50 }) },
                                                                         { "Resources", Documents::createDictionaryObject({ }) } }, "0 0 20 20 re f");
            pdf::PDFDictionaryBuilder resources;
            resources.addEntry(pdf::PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "FmR", form } }));
            return resources;
        })));
    }

    /// A page with the use of the isolated transparency group /FmM (/Group << /S /Transparency /I true /CS /DeviceRGB >>),
    /// which is also the /G of a luminosity soft mask dictionary of the document - its /CS cannot be removed (ISO
    /// 32000-2, 11.6.5.2 / 11.6.6: the group of a luminosity mask needs its own space; contract 9)
    static pdf::PDFDocumentPointer createMaskGroupDocument()
    {
        using pdf::PDFObject;

        return pdf::PDFDocumentPointer(new pdf::PDFDocument(Documents::createDocument("/FmM Do", [](pdf::PDFDocumentBuilder* builder)
        {
            const PDFObject group = Documents::createDictionaryObject({ { "S", PDFObject::createName("Transparency") },
                                                                        { "I", PDFObject::createBool(true) },
                                                                        { "CS", PDFObject::createName("DeviceRGB") } });
            const PDFObject form = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") },
                                                                         { "Subtype", PDFObject::createName("Form") },
                                                                         { "BBox", Documents::createIntegerArrayObject({ 0, 0, 20, 20 }) },
                                                                         { "Group", group },
                                                                         { "Resources", Documents::createDictionaryObject({ }) } }, "0 0 20 20 re f");
            Documents::addObject(builder, Documents::createDictionaryObject({ { "Type", PDFObject::createName("Mask") },
                                                                              { "S", PDFObject::createName("Luminosity") },
                                                                              { "G", form } }));
            pdf::PDFDictionaryBuilder resources;
            resources.addEntry(pdf::PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "FmM", form } }));
            return resources;
        })));
    }

    /// A page with the use of the form /FmC (/BBox 0 0 20 20, /Matrix [1 0 0 1 50 50]: the box covers the page box
    /// 50 50 20 20), which holds the blue square 2 2 6 6 (inside of the box) and the blue square 22 0 10 10 (wholly
    /// outside of it: the page box 72 50 10 10, which the document never shows - ISO 32000-2, 8.10.2, Table 93)
    static pdf::PDFDocumentPointer createClippedFormDocument()
    {
        using pdf::PDFObject;

        return pdf::PDFDocumentPointer(new pdf::PDFDocument(Documents::createDocument("/FmC Do", [](pdf::PDFDocumentBuilder* builder)
        {
            const PDFObject form = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") },
                                                                         { "Subtype", PDFObject::createName("Form") },
                                                                         { "BBox", Documents::createIntegerArrayObject({ 0, 0, 20, 20 }) },
                                                                         { "Matrix", Documents::createIntegerArrayObject({ 1, 0, 0, 1, 50, 50 }) },
                                                                         { "Resources", Documents::createDictionaryObject({ }) } }, "0 0 1 rg 2 2 6 6 re f 22 0 10 10 re f");
            pdf::PDFDictionaryBuilder resources;
            resources.addEntry(pdf::PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "FmC", form } }));
            return resources;
        })));
    }

    /// A page with the square 10 10 20 20 in the layer "A" (/OC /MC0 BDC ... EMC) and a square outside of a layer
    static pdf::PDFDocumentPointer createLayerDocument(pdf::PDFObjectReference* layer)
    {
        using pdf::PDFObject;

        pdf::PDFDocumentBuilder builder;
        const PDFObject group = Documents::addObject(&builder, Documents::createDictionaryObject({ { "Type", PDFObject::createName("OCG") }, { "Name", PDFObject::createString("A") } }));
        *layer = group.getReference();
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
        const PDFObject contents = Documents::addStreamObject(&builder, Documents::DictionaryEntries(), QByteArray("/OC /MC0 BDC 10 10 20 20 re f EMC 50 50 20 20 re f"));
        builder.mergeTo(page, Documents::createDictionaryObject({ { "Contents", contents },
                                                                  { "Resources", Documents::createDictionaryObject({ { "Properties", Documents::createDictionaryObject({ { "MC0", group } }) } }) } }));
        builder.mergeTo(builder.getCatalogReference(), Documents::createDictionaryObject({ { "OCProperties", Documents::createDictionaryObject({ { "OCGs", Documents::createArrayObject({ group }) },
                                                                                                                                                 { "D", Documents::createDictionaryObject({ { "Order", Documents::createArrayObject({ group }) } }) } }) } }));
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
    }

    /// The frame of the isolation (the overlay of pdfappeditcontentisolation.cpp) among the items of the scene
    static QGraphicsItem* frameItem(pdf::PDFAppEditContentScene* scene)
    {
        for (QGraphicsItem* item : scene->items())
        {
            if (item->data(0).toString() == QStringLiteral("editContentIsolationFrame"))
            {
                return item;
            }
        }
        return nullptr;
    }

    static bool isSame(const QRectF& actual, const QRectF& expected, qreal epsilon = 1e-6)
    {
        return qAbs(actual.left() - expected.left()) < epsilon && qAbs(actual.top() - expected.top()) < epsilon &&
               qAbs(actual.width() - expected.width()) < epsilon && qAbs(actual.height() - expected.height()) < epsilon;
    }

    static QString text(const QRectF& rectangle)
    {
        return QStringLiteral("%1 %2 %3 %4").arg(rectangle.left()).arg(rectangle.top()).arg(rectangle.width()).arg(rectangle.height());
    }

    /// The document of the isolation. Page 1, its objects in the order of the content: a use of the form /FmA, a group
    /// with the second use of /FmA (moved up by 100), a clipping group (a clip and a green square), three squares
    /// filled with the tiling patterns /PT1, /PT2, /PT3, a text, the image /Im1, a use of the form /FmS (which draws
    /// itself) and a use of the form /FmU (used once). The form /FmA (/Matrix: a move by 20, 30) holds a group with
    /// a red rectangle 5 5 20 10, a blue rectangle 40 5 20 10 and a use of the form /FmB; /FmB holds a group with one
    /// square. Page 2 draws /FmA once.
    static pdf::PDFDocumentPointer createIsolationDocument()
    {
        using pdf::PDFObject;

        const auto formA = std::make_shared<PDFObject>();
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(Documents::createDocumentFromObjects([](pdf::PDFDocumentBuilder* builder)
        {
            return Documents::addStreamObject(builder, Documents::DictionaryEntries(),
                                              "/FmA Do q 1 0 0 1 0 100 cm /FmA Do Q q 100 0 50 50 re W n 0 1 0 rg 110 10 20 20 re f Q "
                                              "/Pattern cs /PT1 scn 100 100 30 30 re f /PT2 scn 140 100 30 30 re f /PT3 scn 100 140 30 30 re f "
                                              "0 g BT /F1 12 Tf 10 180 Td (Hi) Tj ET /Im1 Do /FmS Do /FmU Do");
        }, [formA](pdf::PDFDocumentBuilder* builder)
        {
            // A use of a form is hit by the box of the form: the boxes of the forms do not overlap on the page
            const auto addForm = [builder](pdf::PDFInteger width, pdf::PDFInteger height, Documents::DictionaryEntries entries, const QByteArray& content)
            {
                entries.emplace_back("Type", PDFObject::createName("XObject"));
                entries.emplace_back("Subtype", PDFObject::createName("Form"));
                entries.emplace_back("BBox", Documents::createIntegerArrayObject({ 0, 0, width, height }));
                return Documents::addStreamObject(builder, std::move(entries), content);
            };
            const auto addTiling = [builder](const QByteArray& cell)
            {
                return Documents::addStreamObject(builder, { { "Type", PDFObject::createName("Pattern") },
                                                             { "PatternType", PDFObject::createInteger(1) },
                                                             { "PaintType", PDFObject::createInteger(1) },
                                                             { "TilingType", PDFObject::createInteger(1) },
                                                             { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                             { "XStep", PDFObject::createInteger(10) },
                                                             { "YStep", PDFObject::createInteger(10) },
                                                             { "Resources", Documents::createDictionaryObject({ }) } }, cell);
            };

            const PDFObject formB = addForm(20, 20, { { "Resources", Documents::createDictionaryObject({ }) } }, "q 0 1 1 rg 2 2 10 10 re f Q");
            *formA = addForm(100, 50, { { "Matrix", Documents::createIntegerArrayObject({ 1, 0, 0, 1, 20, 30 }) },
                                        { "Resources", Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "FmB", formB } }) } }) } },
                             "q 1 0 0 rg 5 5 20 10 re f Q 0 0 1 rg 40 5 20 10 re f /FmB Do");
            const PDFObject formU = addForm(4, 4, { { "Resources", Documents::createDictionaryObject({ }) } }, "0 0 4 4 re f");

            // The form /FmS draws itself
            const pdf::PDFObjectReference formSReference = builder->addObject(PDFObject());
            const PDFObject formS = PDFObject::createReference(formSReference);
            pdf::PDFDictionaryBuilder formSDictionary;
            formSDictionary.addEntry(pdf::PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
            formSDictionary.addEntry(pdf::PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Form"));
            formSDictionary.addEntry(pdf::PDFInplaceOrMemoryString("BBox"), Documents::createIntegerArrayObject({ 0, 0, 10, 10 }));
            formSDictionary.addEntry(pdf::PDFInplaceOrMemoryString("Resources"), Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "FmS", formS } }) } }));
            builder->setObject(formSReference, PDFObject::createStream(pdf::PDFStream(std::move(formSDictionary), QByteArray("0 0 3 3 re f /FmS Do"))));

            const PDFObject image = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") },
                                                                          { "Subtype", PDFObject::createName("Image") },
                                                                          { "Width", PDFObject::createInteger(1) },
                                                                          { "Height", PDFObject::createInteger(1) },
                                                                          { "ColorSpace", PDFObject::createName("DeviceGray") },
                                                                          { "BitsPerComponent", PDFObject::createInteger(8) } }, QByteArray(1, '\x40'));

            pdf::PDFDictionaryBuilder resources;
            resources.addEntry(pdf::PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "FmA", *formA }, { "FmS", formS }, { "FmU", formU }, { "Im1", image } }));
            resources.addEntry(pdf::PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject({ { "PT1", addTiling("1 0 0 rg 0 0 5 5 re f") },
                                                                                                             { "PT2", addTiling("0 1 0 rg 0 0 5 5 re f") },
                                                                                                             { "PT3", addTiling("0 0 1 rg 0 0 5 5 re f") } }));
            resources.addEntry(pdf::PDFInplaceOrMemoryString("Font"), Documents::createDictionaryObject({ { "F1", Documents::addStandardFontObject(builder, "Helvetica") } }));
            return resources;
        }, [formA](pdf::PDFDocumentBuilder* builder, pdf::PDFObjectReference)
        {
            builder->mergeTo(builder->appendPage(QRectF(0, 0, Documents::PAGE_SIZE, Documents::PAGE_SIZE)),
                             Documents::createDictionaryObject({ { "Contents", Documents::addStreamObject(builder, Documents::DictionaryEntries(), "/FmA Do") },
                                                                 { "Resources", Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "FmA", *formA } }) } }) } }));
        })));
    }

    /// The content of the form /FmA of createIsolationDocument, as it is written without a change
    static QByteArray formAContent() { return QByteArray("q 1 0 0 rg 5 5 20 10 re f Q 0 0 1 rg 40 5 20 10 re f /FmB Do"); }

    /// A page with the patterns /P0 (a colored tiling pattern), /P1 (an uncolored tiling pattern), /P2 (a shading
    /// pattern of an axial shading), /P3 (a colored tiling pattern), /P4 (a shading pattern of a radial shading) and
    /// the image /Im1; the content: a path filled with /P3, a path filled with the initial black, the image
    static pdf::PDFDocumentPointer createDocument()
    {
        using pdf::PDFObject;

        return pdf::PDFDocumentPointer(new pdf::PDFDocument(Documents::createDocument("/Pattern cs /P3 scn 0 0 10 10 re f 0 g 20 0 10 10 re f /Im1 Do", [](pdf::PDFDocumentBuilder* builder)
        {
            const auto addTiling = [builder](int paintType, const QByteArray& cell)
            {
                return Documents::addStreamObject(builder, { { "Type", PDFObject::createName("Pattern") },
                                                             { "PatternType", PDFObject::createInteger(1) },
                                                             { "PaintType", PDFObject::createInteger(paintType) },
                                                             { "TilingType", PDFObject::createInteger(1) },
                                                             { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                             { "XStep", PDFObject::createInteger(10) },
                                                             { "YStep", PDFObject::createInteger(10) },
                                                             { "Resources", Documents::createDictionaryObject({ }) } }, cell);
            };
            const auto addShading = [builder](int shadingType, std::vector<pdf::PDFInteger> coords)
            {
                const PDFObject function = Documents::createDictionaryObject({ { "FunctionType", PDFObject::createInteger(2) },
                                                                               { "Domain", Documents::createIntegerArrayObject({ 0, 1 }) },
                                                                               { "C0", Documents::createIntegerArrayObject({ 1, 0, 0 }) },
                                                                               { "C1", Documents::createIntegerArrayObject({ 0, 0, 1 }) },
                                                                               { "N", PDFObject::createInteger(1) } });
                const PDFObject shading = Documents::createDictionaryObject({ { "ShadingType", PDFObject::createInteger(shadingType) },
                                                                              { "ColorSpace", PDFObject::createName("DeviceRGB") },
                                                                              { "Coords", Documents::createIntegerArrayObject(std::move(coords)) },
                                                                              { "Function", function } });
                return Documents::addObject(builder, Documents::createDictionaryObject({ { "Type", PDFObject::createName("Pattern") },
                                                                                         { "PatternType", PDFObject::createInteger(2) },
                                                                                         { "Shading", shading } }));
            };

            const PDFObject image = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") },
                                                                          { "Subtype", PDFObject::createName("Image") },
                                                                          { "Width", PDFObject::createInteger(1) },
                                                                          { "Height", PDFObject::createInteger(1) },
                                                                          { "ColorSpace", PDFObject::createName("DeviceGray") },
                                                                          { "BitsPerComponent", PDFObject::createInteger(8) } }, QByteArray(1, '\x40'));

            pdf::PDFDictionaryBuilder resources;
            resources.addEntry(pdf::PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject({ { "P0", addTiling(1, "1 0 0 rg 0 0 5 5 re f") },
                                                                                                             { "P1", addTiling(2, "0 0 6 6 re f") },
                                                                                                             { "P2", addShading(2, { 0, 0, 100, 0 }) },
                                                                                                             { "P3", addTiling(1, "0 0 1 rg 0 0 5 5 re f") },
                                                                                                             { "P4", addShading(3, { 0, 0, 0, 0, 0, 50 }) } }));
            resources.addEntry(pdf::PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Im1", image } }));
            return resources;
        })));
    }

    static QString choiceId(pdf::PDFObjectReference pattern)
    {
        return QStringLiteral("pattern:%1:%2").arg(pattern.objectNumber).arg(pattern.generation);
    }
};

void AppToolContentGroupsTest::patternServiceChoices()
{
    // The rows of the choice behind "Pattern...": the patterns of the loaded containers in the order of their names,
    // each with the title of its kind and its number among the patterns of that kind (the frame has no such list:
    // zadani.md KE.27); the pattern the key object has now is the current one
    ContentGroupsSetup setup(createDocument());
    QVERIFY(setup.open());
    pdf::PDFAppEditContentPatternService* service = setup.patterns();
    QVERIFY(service);

    // Nothing selected: no object takes a pattern
    QVERIFY(service->getChoices(false).empty());

    setup.context->getSelection()->setNode(setup.node(Kind::Path, 0));
    // The five patterns, then the two rows of the new shadings (contract 11; their rows are in
    // tst_apptoolcontentshadingtest.cpp, choicesNewShadings): 7 rows
    const std::vector<pdf::PDFAppEditContentPatternChoice> choices = service->getChoices(false);
    QCOMPARE(choices.size(), size_t(7));

    const QStringList expectedTitles = { QStringLiteral("Tiling pattern 1"), QStringLiteral("Tiling pattern 2"), QStringLiteral("Axial shading 1"),
                                         QStringLiteral("Tiling pattern 3"), QStringLiteral("Radial shading 1") };
    const char* names[] = { "P0", "P1", "P2", "P3", "P4" };
    for (size_t i = 0; i < 5; ++i)
    {
        QCOMPARE(choices[i].title, expectedTitles[qsizetype(i)]);
        QCOMPARE(choices[i].id, choiceId(setup.pattern(names[i])));
        QCOMPARE(choices[i].isCurrent, i == 3);
        QVERIFY(!choices[i].isSeparated);
    }

    // The stroke of the same path has no pattern: the same rows, none current
    const std::vector<pdf::PDFAppEditContentPatternChoice> strokeChoices = service->getChoices(true);
    QCOMPARE(strokeChoices.size(), size_t(7));
    QVERIFY(std::none_of(strokeChoices.cbegin(), strokeChoices.cend(), [](const pdf::PDFAppEditContentPatternChoice& choice) { return choice.isCurrent; }));

    // The second path has a plain fill: none current
    setup.context->getSelection()->setNode(setup.node(Kind::Path, 1));
    const std::vector<pdf::PDFAppEditContentPatternChoice> plainChoices = service->getChoices(false);
    QCOMPARE(plainChoices.size(), size_t(7));
    QVERIFY(std::none_of(plainChoices.cbegin(), plainChoices.cend(), [](const pdf::PDFAppEditContentPatternChoice& choice) { return choice.isCurrent; }));

    // An image alone takes no pattern: nothing is offered
    setup.context->getSelection()->setNode(setup.node(Kind::Image));
    QVERIFY(service->getChoices(false).empty());

    // The image with a path: the path takes it
    setup.context->getSelection()->setNodes({ setup.node(Kind::Image), setup.node(Kind::Path, 1) });
    QCOMPARE(service->getChoices(false).size(), size_t(7));
}

void AppToolContentGroupsTest::patternServiceChoose()
{
    // A chosen row is ONE command (SetPatternFill of the selection): the content of pdfcontentcommands_groups.h,
    // contract 11 ("/Pattern cs /<name> scn" in the wrap of the object), one step of Undo
    ContentGroupsSetup setup(createDocument());
    QVERIFY(setup.open());
    pdf::PDFAppEditContentPatternService* service = setup.patterns();
    QVERIFY(service);
    pdf::PDFContentUndoStack* undoStack = setup.context->getSession()->getUndoStack();
    const QByteArray before = setup.written();
    QCOMPARE(before, QByteArray("/Pattern cs /P3 scn 0 0 10 10 re f 0 g 20 0 10 10 re f /Im1 Do"));

    setup.context->getSelection()->setNodes({ setup.node(Kind::Path, 1), setup.node(Kind::Image) });

    // An identifier, which is no choice, does nothing
    service->choose(QStringLiteral("pattern:x:0"), false);
    service->choose(QStringLiteral("something"), false);
    service->choose(QString(), false);
    QVERIFY(!undoStack->canUndo());
    QCOMPARE(setup.written(), before);

    service->choose(choiceId(setup.pattern("P2")), false);
    QCOMPARE(setup.written(), QByteArray("/Pattern cs /P3 scn 0 0 10 10 re f 0 g q /Pattern cs /P2 scn 20 0 10 10 re f Q /Im1 Do"));
    QVERIFY(undoStack->canUndo());

    // One step: Undo gives the content of the document
    QVERIFY(setup.context->getSession()->undo().has_value());
    QCOMPARE(setup.written(), before);
    QVERIFY(!undoStack->canUndo());

    // The stroke
    setup.context->getSelection()->setNode(setup.node(Kind::Path, 1));
    service->choose(choiceId(setup.pattern("P0")), true);
    QCOMPARE(setup.written(), QByteArray("/Pattern cs /P3 scn 0 0 10 10 re f 0 g q /Pattern CS /P0 SCN 20 0 10 10 re f Q /Im1 Do"));
}

void AppToolContentGroupsTest::patternServiceLabel()
{
    // The kind of the pattern of a paint: the texts of the interface (pdfappeditcontentcontext.h, getPaintLabel)
    ContentGroupsSetup setup(createDocument());
    QVERIFY(setup.open());
    pdf::PDFAppEditContentPatternService* service = setup.patterns();
    QVERIFY(service);

    const pdf::PDFContentNodeReference first = setup.node(Kind::Path, 0);
    const pdf::PDFContentNodeReference second = setup.node(Kind::Path, 1);
    QCOMPARE(service->getPaintLabel(first, false), QStringLiteral("Tiling pattern"));
    QCOMPARE(service->getPaintLabel(first, true), QString());
    QCOMPARE(service->getPaintLabel(second, false), QString());
    QCOMPARE(service->getPaintLabel(setup.node(Kind::Image), false), QString());
    QCOMPARE(service->getPaintLabel(pdf::PDFContentNodeReference(), false), QString());

    setup.context->getSelection()->setNode(second);
    service->choose(choiceId(setup.pattern("P2")), false);
    QCOMPARE(service->getPaintLabel(second, false), QStringLiteral("Axial shading"));
    service->choose(choiceId(setup.pattern("P4")), true);
    QCOMPARE(service->getPaintLabel(second, true), QStringLiteral("Radial shading"));
    QCOMPARE(service->getPaintLabel(second, false), QStringLiteral("Axial shading"));

    // A tiling pattern has no picture (only an axial or a radial shading has one: tst_apptoolcontentshadingtest.cpp,
    // paintSwatch): the row draws its placeholder
    QVERIFY(service->getPaintSwatch(first, false, QSize(24, 24), 1.0).isNull());
}

void AppToolContentGroupsTest::patternServiceSignals()
{
    // choicesChanged: after a command (the answers about a node changed), after the session was replaced, and after
    // a command of the new session (the service follows sessionReplaced)
    ContentGroupsSetup setup(createDocument());
    QVERIFY(setup.open());
    pdf::PDFAppEditContentPatternService* service = setup.patterns();
    QVERIFY(service);
    QSignalSpy changed(service, &pdf::PDFAppEditContentPatternService::choicesChanged);

    setup.context->getSelection()->setNode(setup.node(Kind::Path, 1));
    service->choose(choiceId(setup.pattern("P0")), false);
    QVERIFY(changed.count() >= 1);
    QVERIFY(setup.context->getSession()->undo().has_value());

    // A session without work is loaded again over a new version of the document
    QVERIFY(!setup.context->getSession()->getUndoStack()->canUndo());
    QSignalSpy loaded(setup.context.data(), &Context::containerChanged);
    changed.clear();
    setup.context->reloadDocument(createDocument());
    QVERIFY(changed.count() >= 1);
    if (!setup.context->getContainer())
    {
        QVERIFY(loaded.wait(15000 * pdftest::AppDocumentFixture::getTimeoutFactor()));
    }
    QVERIFY(setup.context->getContainer());

    // The page of the new session was loaded: told too
    QCoreApplication::processEvents();
    changed.clear();
    setup.context->getSelection()->setNode(setup.node(Kind::Path, 1));
    service->choose(choiceId(setup.pattern("P0")), false);
    QVERIFY(changed.count() >= 1);
    QCOMPARE(service->getPaintLabel(setup.node(Kind::Path, 1), false), QStringLiteral("Tiling pattern"));
}

void AppToolContentGroupsTest::enterForm()
{
    // Contract 12, "What can be entered": a use of a form makes a level of the container of the form - its root is the
    // root of that container, its entry the use, its title the name the tab Objects shows (the name of the resource);
    // the selection is empty, the tool is Select, containerChanged is emitted once
    ContentIsolationSetup setup(createIsolationDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentContainerKey formA = setup.form(setup.page(), "FmA");
    QVERIFY(setup.wait(formA));
    const pdf::PDFContentNodeReference use = setup.child(setup.page(), Kind::FormUse, 0);
    QVERIFY(use.isValid());

    setup.context->getSelection()->setNode(use);
    QSignalSpy changed(setup.context.data(), &Context::containerChanged);
    setup.context->requestIsolation(use);

    QCOMPARE(setup.path().size(), size_t(1));
    QVERIFY(setup.path().front().root == setup.root(formA));
    QVERIFY(setup.path().front().entry == use);
    QCOMPARE(setup.path().front().title, QStringLiteral("FmA"));
    QVERIFY(setup.context->getContainerKey() == formA);
    QVERIFY(setup.context->getEditedRoot() == setup.root(formA));
    QVERIFY(setup.context->getSelection()->isEmpty());
    QCOMPARE(setup.tool(), QStringLiteral("select"));
    QCOMPARE(changed.count(), 1);
    QVERIFY(setup.context->isEditingAllowed());
}

void AppToolContentGroupsTest::enterOrder()
{
    // Contract 12, "The order of an enter": the commit of the pending values, the tool Select, the empty selection,
    // the path - each part hears them in this order (the first time each of them is told)
    ContentIsolationSetup setup(createIsolationDocument());
    QVERIFY(setup.open());
    QVERIFY(setup.wait(setup.form(setup.page(), "FmA")));
    const pdf::PDFContentNodeReference use = setup.child(setup.page(), Kind::FormUse, 0);

    QVERIFY(setup.context->getToolController()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::SHAPE_RECTANGLE)));
    setup.context->getSelection()->setNode(use);
    QVERIFY(setup.context->getSelection()->contains(use));

    QStringList order;
    Context* context = setup.context.data();
    QObject::connect(context, &Context::pendingEditsCommitRequested, context, [&order]() { order << QStringLiteral("commit"); });
    QObject::connect(context->getToolController(), &pdf::PDFAppEditContentToolController::activeToolChanged, context, [&order](const QString&) { order << QStringLiteral("tool"); });
    QObject::connect(context->getSelection(), &pdf::PDFAppEditContentSelection::changed, context, [&order]() { order << QStringLiteral("selection"); });
    QObject::connect(context, &Context::containerChanged, context, [&order]() { order << QStringLiteral("container"); });

    context->requestIsolation(use);
    QCOMPARE(setup.path().size(), size_t(1));

    // The switch of the tool commits once more itself: the first time of each
    order.removeDuplicates();
    QCOMPARE(order, QStringList({ QStringLiteral("commit"), QStringLiteral("tool"), QStringLiteral("selection"), QStringLiteral("container") }));
    QCOMPARE(setup.tool(), QStringLiteral("select"));
}

void AppToolContentGroupsTest::enterGroupAndCell()
{
    // A clipping group: a level of the same container - the group is its root, it has no entry. Edit Pattern Cell of
    // an object with a tiling pattern: the root of the cell container, the object as the entry (ISO 32000-2, 8.7.3.1:
    // the cell is a content stream of its own).
    ContentIsolationSetup setup(createIsolationDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentNodeReference group = setup.child(setup.page(), Kind::Group, 1);
    QVERIFY(group.isValid());

    setup.context->requestIsolation(group);
    QCOMPARE(setup.path().size(), size_t(1));
    QVERIFY(setup.path().front().root == group);
    QVERIFY(!setup.path().front().entry.isValid());
    QCOMPARE(setup.path().front().title, QStringLiteral("Clipping group"));
    QVERIFY(setup.context->getContainerKey() == setup.page());
    QVERIFY(setup.context->getEditedRoot() == group);

    // Leaving a group selects the group
    setup.context->requestLeaveIsolation(1);
    QVERIFY(setup.path().empty());
    QCOMPARE(setup.context->getSelection()->getCount(), 1);
    QVERIFY(setup.context->getSelection()->contains(group));

    // The action is offered for the one selected object with a tiling pattern only
    const pdf::PDFAppEditContentActionEntry* action = setup.registry.findAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::EDIT_PATTERN_CELL));
    QVERIFY(action);
    QVERIFY(!action->isVisible(setup.context.data()));

    const pdf::PDFContentNodeReference painted = setup.child(setup.page(), Kind::Path, 0);
    const pdf::PDFContentContainerKey cell = setup.cell("PT1");
    QVERIFY(painted.isValid() && cell.isValid());
    setup.context->getSelection()->setNode(painted);
    QVERIFY(action->isVisible(setup.context.data()) && action->isEnabled(setup.context.data()));
    QVERIFY(setup.context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::EDIT_PATTERN_CELL)));
    QVERIFY(QTest::qWaitFor([&setup]() { return setup.path().size() == 1; }, ContentIsolationSetup::timeout()));
    QVERIFY(setup.path().front().root == setup.root(cell));
    QVERIFY(setup.path().front().entry == painted);
    QVERIFY(setup.context->getContainerKey() == cell);
    QCOMPARE(setup.written(cell), QByteArray("1 0 0 rg 0 0 5 5 re f"));
}

void AppToolContentGroupsTest::enterNotLoaded()
{
    // A container, which is not loaded (the cell of a pattern is loaded on request only): the level appears after
    // containerLoaded; another request before it replaces the waiting one; a page switch before it forgets it
    ContentIsolationSetup setup(createIsolationDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentContainerKey cell1 = setup.cell("PT1");
    const pdf::PDFContentContainerKey cell2 = setup.cell("PT2");
    const pdf::PDFContentContainerKey cell3 = setup.cell("PT3");
    QVERIFY(cell1.isValid() && cell2.isValid() && cell3.isValid());
    QVERIFY(!setup.session()->getContainer(cell1) && !setup.session()->getContainer(cell2) && !setup.session()->getContainer(cell3));

    setup.context->requestIsolation(setup.child(setup.page(), Kind::Path, 0));
    QVERIFY(setup.path().empty());
    QVERIFY(QTest::qWaitFor([&setup]() { return setup.path().size() == 1; }, ContentIsolationSetup::timeout()));
    QVERIFY(setup.context->getContainerKey() == cell1);
    setup.context->requestLeaveIsolation(1);
    QVERIFY(setup.path().empty());

    // The second request replaces the waiting one: the cell /PT2 is loaded later and is not entered
    const pdf::PDFContentNodeReference group = setup.child(setup.page(), Kind::Group, 1);
    setup.context->requestIsolation(setup.child(setup.page(), Kind::Path, 1));
    QVERIFY(setup.path().empty());
    setup.context->requestIsolation(group);
    QCOMPARE(setup.path().size(), size_t(1));
    QVERIFY(setup.wait(cell2));
    QCoreApplication::processEvents();
    QCOMPARE(setup.path().size(), size_t(1));
    QVERIFY(setup.path().front().root == group);
    setup.context->requestLeaveIsolation(1);

    // A page switch forgets the waiting request: the cell /PT3 arrives and nothing is entered on the other page
    setup.context->requestIsolation(setup.child(setup.page(), Kind::Path, 2));
    QVERIFY(setup.path().empty());
    setup.context->setPage(1);
    QVERIFY(setup.wait(cell3));
    QCoreApplication::processEvents();
    QVERIFY(setup.path().empty());
    QCOMPARE(setup.context->getPageIndex(), pdf::PDFInteger(1));
}

void AppToolContentGroupsTest::enterRefused()
{
    // Not entered: a text object without a pattern, an image, a node outside of the edited root, and a form, which is
    // a level of the path already (a form, which draws itself, would be entered without an end)
    ContentIsolationSetup setup(createIsolationDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentContainerKey formS = setup.form(setup.page(), "FmS");
    QVERIFY(setup.wait(formS));

    const pdf::PDFContentNodeReference text = setup.child(setup.page(), Kind::TextObject, 0);
    const pdf::PDFContentNodeReference image = setup.child(setup.page(), Kind::Image, 0);
    const pdf::PDFContentNodeReference useS = setup.child(setup.page(), Kind::FormUse, 1);
    QVERIFY(text.isValid() && image.isValid() && useS.isValid());

    QSignalSpy changed(setup.context.data(), &Context::containerChanged);
    setup.context->requestIsolation(text);
    setup.context->requestIsolation(image);
    setup.context->requestIsolation(setup.root(setup.page()));
    QCoreApplication::processEvents();
    QVERIFY(setup.path().empty());
    QCOMPARE(changed.count(), 0);

    // The form /FmS: entered once; its use of itself inside is refused, and so is a node of the page
    QVERIFY(setup.enter(useS, 1));
    QVERIFY(setup.context->getContainerKey() == formS);
    const pdf::PDFContentNodeReference inner = setup.child(formS, Kind::FormUse, 0);
    QVERIFY(inner.isValid());
    setup.context->requestIsolation(inner);
    setup.context->requestIsolation(setup.child(setup.page(), Kind::FormUse, 0));
    QCoreApplication::processEvents();
    QCOMPARE(setup.path().size(), size_t(1));
}

void AppToolContentGroupsTest::leaveOneLevel()
{
    // Contract 12, "The order of a leave": one level left (the Esc step and the dimmed page ask for one level), the
    // node, through which the left level was entered, is selected
    ContentIsolationSetup setup(createIsolationDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentContainerKey formA = setup.form(setup.page(), "FmA");
    QVERIFY(setup.wait(formA));
    const pdf::PDFContentContainerKey formB = setup.form(formA, "FmB");
    QVERIFY(setup.wait(formB));

    const pdf::PDFContentNodeReference useA = setup.child(setup.page(), Kind::FormUse, 0);
    QVERIFY(setup.enter(useA, 1));
    const pdf::PDFContentNodeReference useB = setup.child(formA, Kind::FormUse, 0);
    QVERIFY(useB.isValid());
    QVERIFY(setup.enter(useB, 2));
    QVERIFY(setup.context->getContainerKey() == formB);

    setup.context->requestLeaveIsolation(1);
    QCOMPARE(setup.path().size(), size_t(1));
    QVERIFY(setup.context->getContainerKey() == formA);
    QCOMPARE(setup.context->getSelection()->getCount(), 1);
    QVERIFY(setup.context->getSelection()->contains(useB));

    setup.context->requestLeaveIsolation(1);
    QVERIFY(setup.path().empty());
    QCOMPARE(setup.context->getSelection()->getCount(), 1);
    QVERIFY(setup.context->getSelection()->contains(useA));
}

void AppToolContentGroupsTest::leaveBySegment()
{
    // Three levels (the form /FmA, the form /FmB in it, the group of /FmB); the segment of the page leaves them all
    // and the use of /FmA - the entry of the outermost left level - is selected
    ContentIsolationSetup setup(createIsolationDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentContainerKey formA = setup.form(setup.page(), "FmA");
    QVERIFY(setup.wait(formA));
    const pdf::PDFContentContainerKey formB = setup.form(formA, "FmB");
    QVERIFY(setup.wait(formB));

    const pdf::PDFContentNodeReference useA = setup.child(setup.page(), Kind::FormUse, 0);
    QVERIFY(setup.enter(useA, 1));
    QVERIFY(setup.enter(setup.child(formA, Kind::FormUse, 0), 2));
    QVERIFY(setup.enter(setup.child(formB, Kind::Group, 0), 3));
    QCoreApplication::processEvents();

    QWidget* bar = setup.bar();
    QVERIFY(bar && bar->isVisible());
    pdf::PDFPathBar* path = bar->findChild<pdf::PDFPathBar*>();
    QVERIFY(path);
    QCOMPARE(path->getSegments(), QStringList({ QStringLiteral("Page 1"), QStringLiteral("FmA"), QStringLiteral("FmB"), QStringLiteral("Group") }));

    // The segment "FmA" leaves the two levels behind it
    QVERIFY(path->getSegmentWidget(1));
    QTest::mouseClick(path->getSegmentWidget(1), Qt::LeftButton);
    QCoreApplication::processEvents();
    QCOMPARE(setup.path().size(), size_t(1));
    QVERIFY(setup.context->getContainerKey() == formA);
    QVERIFY(setup.context->getSelection()->contains(setup.child(formA, Kind::FormUse, 0)));

    QVERIFY(setup.enter(setup.child(formA, Kind::FormUse, 0), 2));
    QVERIFY(setup.enter(setup.child(formB, Kind::Group, 0), 3));
    QCoreApplication::processEvents();
    QVERIFY(path->getSegmentWidget(0));
    QTest::mouseClick(path->getSegmentWidget(0), Qt::LeftButton);
    QCoreApplication::processEvents();
    QVERIFY(setup.path().empty());
    QCOMPARE(setup.context->getSelection()->getCount(), 1);
    QVERIFY(setup.context->getSelection()->contains(useA));
    QVERIFY(!bar->isVisible());
}

void AppToolContentGroupsTest::leaveCommitsPending()
{
    // A value of a card, which is typed and not confirmed, is committed for the object inside BEFORE the path changes
    // (step 1 of a leave): the listener of pendingEditsCommitRequested stands for the card - it executes its command
    // for the selected rectangle of the form, as a card does
    ContentIsolationSetup setup(createIsolationDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentContainerKey formA = setup.form(setup.page(), "FmA");
    QVERIFY(setup.wait(formA));
    const pdf::PDFContentNodeReference useA = setup.child(setup.page(), Kind::FormUse, 0);
    QVERIFY(setup.enter(useA, 1));
    QCoreApplication::processEvents();

    const pdf::PDFContentNodeReference rectangle = setup.child(formA, Kind::Path, 0);
    QVERIFY(rectangle.isValid());
    setup.context->getSelection()->setNode(rectangle);
    QCOMPARE(setup.session()->getContainer(formA)->getDrawnBoundingBox(rectangle.node), QRectF(40.0, 5.0, 20.0, 10.0));

    int commitCount = 0;
    size_t levelsAtCommit = 0;
    bool isSelectedAtCommit = false;
    bool isExecuted = false;
    Context* context = setup.context.data();
    QObject::connect(context, &Context::pendingEditsCommitRequested, context, [&]()
    {
        if (commitCount++ == 0)
        {
            levelsAtCommit = setup.path().size();
            isSelectedAtCommit = context->getSelection()->contains(rectangle);
            isExecuted = context->execute(pdf::PDFContentCommandFactory::createTransform({ rectangle }, QTransform::fromTranslate(3.0, 4.0)));
        }
    });

    // Leave of the bar
    QPushButton* leave = setup.bar() ? setup.bar()->findChild<QPushButton*>(QStringLiteral("editContentIsolationLeave")) : nullptr;
    QVERIFY(leave && leave->isVisible());
    QCOMPARE(leave->text(), QStringLiteral("Leave"));
    QTest::mouseClick(leave, Qt::LeftButton);
    QVERIFY(QTest::qWaitFor([&setup]() { return setup.path().empty(); }, ContentIsolationSetup::timeout()));

    QVERIFY(commitCount >= 1);
    QCOMPARE(levelsAtCommit, size_t(1));
    QVERIFY(isSelectedAtCommit);
    QVERIFY(isExecuted);
    QCOMPARE(setup.session()->getContainer(formA)->getDrawnBoundingBox(rectangle.node), QRectF(43.0, 9.0, 20.0, 10.0));
    QVERIFY(setup.context->getSelection()->contains(useA));
}

void AppToolContentGroupsTest::leaveByPageSwitch()
{
    // Another page: the path is empty (PDFAppEditContentContext::setPage clears it), the bar is hidden, the status
    // text of the level is taken away
    ContentIsolationSetup setup(createIsolationDocument());
    QVERIFY(setup.open());
    QVERIFY(setup.wait(setup.form(setup.page(), "FmA")));
    QVERIFY(setup.enter(setup.child(setup.page(), Kind::FormUse, 0), 1));
    QCoreApplication::processEvents();
    QVERIFY(setup.bar() && setup.bar()->isVisible());
    QVERIFY(!setup.status().isEmpty());

    setup.context->setPage(1);
    QCoreApplication::processEvents();
    QVERIFY(setup.path().empty());
    QVERIFY(!setup.bar()->isVisible());
    QVERIFY(setup.status().isEmpty());
}

void AppToolContentGroupsTest::leaveByApply()
{
    // A new version of the document (Apply): reloadDocument clears the path; the request, which waits for its
    // container, is forgotten - the cell of the new session does not enter anything
    ContentIsolationSetup setup(createIsolationDocument());
    QVERIFY(setup.open());
    QVERIFY(setup.wait(setup.form(setup.page(), "FmA")));
    QVERIFY(setup.enter(setup.child(setup.page(), Kind::FormUse, 0), 1));

    setup.context->reloadDocument(createIsolationDocument());
    QVERIFY(setup.path().empty());
    QVERIFY(QTest::qWaitFor([&setup]() { return setup.context->getContainer() != nullptr; }, ContentIsolationSetup::timeout()));
    QCoreApplication::processEvents();
    QVERIFY(setup.path().empty());
    QVERIFY(setup.status().isEmpty());

    // A waiting request and a new session
    const pdf::PDFContentContainerKey cell = setup.cell("PT1");
    QVERIFY(cell.isValid() && !setup.session()->getContainer(cell));
    setup.context->requestIsolation(setup.child(setup.page(), Kind::Path, 0));
    QVERIFY(setup.path().empty());
    setup.context->reloadDocument(createIsolationDocument());
    QVERIFY(QTest::qWaitFor([&setup]() { return setup.context->getContainer() != nullptr; }, ContentIsolationSetup::timeout()));
    QString errorText;
    QVERIFY2(setup.session()->loadContainer(setup.cell("PT1"), nullptr, &errorText), qPrintable(errorText));
    QCoreApplication::processEvents();
    QVERIFY(setup.path().empty());
}

void AppToolContentGroupsTest::undoKeepsLevel()
{
    // Undo of a step made inside of a form: the level is valid - it stays; the rectangle is where it was
    ContentIsolationSetup setup(createIsolationDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentContainerKey formA = setup.form(setup.page(), "FmA");
    QVERIFY(setup.wait(formA));
    QVERIFY(setup.enter(setup.child(setup.page(), Kind::FormUse, 0), 1));

    const pdf::PDFContentNodeReference rectangle = setup.child(formA, Kind::Path, 0);
    QVERIFY(setup.context->execute(pdf::PDFContentCommandFactory::createTransform({ rectangle }, QTransform::fromTranslate(3.0, 4.0))));
    QCOMPARE(setup.session()->getContainer(formA)->getDrawnBoundingBox(rectangle.node), QRectF(43.0, 9.0, 20.0, 10.0));
    QCoreApplication::processEvents();
    QCOMPARE(setup.path().size(), size_t(1));

    QVERIFY(setup.session()->undo().has_value());
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    QCOMPARE(setup.path().size(), size_t(1));
    QVERIFY(setup.context->getContainerKey() == formA);
    QCOMPARE(setup.session()->getContainer(formA)->getDrawnBoundingBox(rectangle.node), QRectF(40.0, 5.0, 20.0, 10.0));
    QCOMPARE(setup.written(formA), formAContent());
}

void AppToolContentGroupsTest::undoOutsideDoesNotEnter()
{
    // Undo and Redo never enter a level: a step made inside of the form, the level left, Undo and Redo - the path
    // stays empty, no node of the form is selected on the page, the form is as before the step / as after it
    ContentIsolationSetup setup(createIsolationDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentContainerKey formA = setup.form(setup.page(), "FmA");
    QVERIFY(setup.wait(formA));
    QVERIFY(setup.enter(setup.child(setup.page(), Kind::FormUse, 0), 1));

    const pdf::PDFContentNodeReference rectangle = setup.child(formA, Kind::Path, 0);
    QVERIFY(setup.context->execute(pdf::PDFContentCommandFactory::createTransform({ rectangle }, QTransform::fromTranslate(3.0, 4.0))));
    setup.context->requestLeaveIsolation(1);
    QVERIFY(setup.path().empty());
    setup.context->getSelection()->clear();

    QVERIFY(setup.session()->undo().has_value());
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    QVERIFY(setup.path().empty());
    QVERIFY(setup.context->getContainerKey() == setup.page());
    for (const pdf::PDFContentNodeReference& node : setup.context->getSelection()->getNodes())
    {
        QVERIFY(node.container == setup.page());
    }
    QCOMPARE(setup.written(formA), formAContent());

    QVERIFY(setup.session()->redo().has_value());
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    QVERIFY(setup.path().empty());
    QCOMPARE(setup.session()->getContainer(formA)->getDrawnBoundingBox(rectangle.node), QRectF(43.0, 9.0, 20.0, 10.0));
}

void AppToolContentGroupsTest::undoOfCreation()
{
    // Undo of the command, which created the entered container (here MakeFormUnique: the use names the original form
    // again, so the entry does not lead to the container of the level any more): the level is left - from the event
    // loop, never inside of the emission of modelChanged (the other listeners see one consistent state)
    ContentIsolationSetup setup(createIsolationDocument());
    QVERIFY(setup.open());
    QVERIFY(setup.wait(setup.form(setup.page(), "FmA")));
    const pdf::PDFContentNodeReference useA = setup.child(setup.page(), Kind::FormUse, 0);

    QVERIFY(setup.context->execute(pdf::PDFContentGroupCommands::createMakeFormUnique(useA)));
    const pdf::PDFContentContainerKey copy = pdf::PDFContentContainerKey::createForm(setup.session()->getContainer(setup.page())->getNode(useA.node)->getData().xobject);
    QVERIFY(copy != setup.form(setup.page(), "FmA"));
    QVERIFY(setup.wait(copy));
    QVERIFY(setup.enter(useA, 1));
    QVERIFY(setup.context->getContainerKey() == copy);
    QCoreApplication::processEvents();
    QCOMPARE(setup.path().size(), size_t(1));

    QVERIFY(setup.session()->undo().has_value());
    QCOMPARE(setup.path().size(), size_t(1));
    QVERIFY(QTest::qWaitFor([&setup]() { return setup.path().empty(); }, ContentIsolationSetup::timeout()));
    QVERIFY(setup.context->getContainerKey() == setup.page());
    QVERIFY(setup.status().isEmpty());

    // The use still exists (it draws the original again): the user sees what he has just left
    QCOMPARE(setup.context->getSelection()->getCount(), 1);
    QVERIFY(setup.context->getSelection()->contains(useA));
}

void AppToolContentGroupsTest::readOnlyLevel()
{
    // Owner 2026-12-05: a form created in the session (the unique copy of a use) is read-only until the changes are
    // applied. It IS entered - its content is shown -, the editing is not allowed, a command inside is refused and
    // the status text says why (the issue of the container, never the command, which made it).
    ContentIsolationSetup setup(createIsolationDocument());
    QVERIFY(setup.open());
    QVERIFY(setup.wait(setup.form(setup.page(), "FmA")));
    const pdf::PDFContentNodeReference useA = setup.child(setup.page(), Kind::FormUse, 0);

    QVERIFY(setup.context->execute(pdf::PDFContentGroupCommands::createMakeFormUnique(useA)));
    const pdf::PDFContentContainerKey copy = pdf::PDFContentContainerKey::createForm(setup.session()->getContainer(setup.page())->getNode(useA.node)->getData().xobject);
    QVERIFY(setup.wait(copy));
    QVERIFY(setup.context->isEditingAllowed());

    QVERIFY(setup.enter(useA, 1));
    QVERIFY(setup.context->getContainerKey() == copy);
    QVERIFY(!setup.context->isEditingAllowed());
    const pdf::PDFContentNodeReference rectangle = setup.child(copy, Kind::Path, 0);
    QVERIFY(rectangle.isValid());
    const size_t undoBefore = setup.session()->getUndoStack()->getCount();
    QVERIFY(!setup.context->execute(pdf::PDFContentCommandFactory::createDelete({ rectangle })));
    QCOMPARE(setup.session()->getUndoStack()->getCount(), undoBefore);
    QCOMPARE(setup.status(), QStringLiteral("Inside the form XObject “Fm1” · the rest of the page is dimmed · Esc leaves · it can be changed after the changes are applied"));

    // The level is left as any other
    setup.context->requestLeaveIsolation(1);
    QVERIFY(setup.path().empty());
    QVERIFY(setup.context->isEditingAllowed());
    QVERIFY(setup.context->getSelection()->contains(useA));
}

void AppToolContentGroupsTest::barSegmentsAndTag()
{
    // The bar (the frames -isolation and -group-isolation): hidden on the page; "Page 1" and the names of the levels,
    // the button Leave; the tag "Editing all N uses" of a shared content - the form /FmA is drawn twice by page 1
    // (loaded, counted exactly) and by page 2 (not loaded: one owner of the document), N = 3 (contract 8) -, no tag
    // for a clipping group and for a form used once
    ContentIsolationSetup setup(createIsolationDocument());
    QVERIFY(setup.open());
    QVERIFY(setup.wait(setup.form(setup.page(), "FmA")));
    QCoreApplication::processEvents();

    QWidget* bar = setup.bar();
    QVERIFY(bar);
    QVERIFY(!bar->isVisible());
    QVERIFY(bar->sizeHint().isEmpty());
    pdf::PDFPathBar* path = bar->findChild<pdf::PDFPathBar*>();
    pdf::PDFTag* tag = bar->findChild<pdf::PDFTag*>();
    QPushButton* leave = bar->findChild<QPushButton*>();
    QVERIFY(path && tag && leave);

    QVERIFY(setup.enter(setup.child(setup.page(), Kind::Group, 1), 1));
    QCoreApplication::processEvents();
    QVERIFY(bar->isVisible());
    QCOMPARE(bar->sizeHint().height(), 64);
    QCOMPARE(path->getSegments(), QStringList({ QStringLiteral("Page 1"), QStringLiteral("Clipping group") }));
    QVERIFY(tag->isHidden());
    QCOMPARE(leave->text(), QStringLiteral("Leave"));

    setup.context->requestLeaveIsolation(1);
    QCoreApplication::processEvents();
    QVERIFY(!bar->isVisible());

    QVERIFY(setup.enter(setup.child(setup.page(), Kind::FormUse, 0), 1));
    QCoreApplication::processEvents();
    QVERIFY(bar->isVisible());
    QCOMPARE(path->getSegments(), QStringList({ QStringLiteral("Page 1"), QStringLiteral("FmA") }));

    // The owners of the document arrive from their job: the tag counts the page, which is not loaded, too
    QVERIFY(QTest::qWaitFor([tag]() { return tag->text() == QStringLiteral("Editing all 3 uses"); }, ContentIsolationSetup::timeout()));
    QVERIFY(!tag->isHidden());
    setup.context->requestLeaveIsolation(1);

    // A form used once
    QVERIFY(setup.wait(setup.form(setup.page(), "FmU")));
    QVERIFY(setup.enter(setup.child(setup.page(), Kind::FormUse, 2), 1));
    QCoreApplication::processEvents();
    QCOMPARE(path->getSegments(), QStringList({ QStringLiteral("Page 1"), QStringLiteral("FmU") }));
    QVERIFY(tag->isHidden());
}

void AppToolContentGroupsTest::makeUniqueAction()
{
    // The action FORM_MAKE_UNIQUE (contract 8; the radio button "Make this use unique" of the card Shared content): it
    // is offered for the ONE selected use of a form with more uses - the form /FmA is drawn twice by page 1 and by
    // page 2 -, not for a form used once (/FmU, known when the owners of the document have arrived), not for two
    // selected uses and not for a path. Triggered: the selected use names a new form (one step of Undo), the second
    // use of the page keeps /FmA.
    ContentIsolationSetup setup(createIsolationDocument());
    QVERIFY(setup.open());
    QVERIFY(setup.wait(setup.form(setup.page(), "FmA")));
    QVERIFY(setup.wait(setup.form(setup.page(), "FmU")));
    const pdf::PDFAppEditContentActionEntry* action = setup.registry.findAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::FORM_MAKE_UNIQUE));
    QVERIFY(action);
    QCOMPARE(action->getTitle(setup.context), QStringLiteral("Make this use unique"));

    const pdf::PDFContentNodeReference useA = setup.child(setup.page(), Kind::FormUse, 0);
    const pdf::PDFContentNodeReference useU = setup.child(setup.page(), Kind::FormUse, 2);
    const pdf::PDFContentNodeReference path = setup.child(setup.page(), Kind::Path, 0);
    QVERIFY(useA.isValid() && useU.isValid() && path.isValid());
    const pdf::PDFObjectReference formA = setup.session()->getContainer(setup.page())->getNode(useA.node)->getData().xobject;
    const pdf::PDFObjectReference formU = setup.session()->getContainer(setup.page())->getNode(useU.node)->getData().xobject;

    // Nothing selected
    QVERIFY(!action->isVisible(setup.context));
    QVERIFY(!action->isEnabled(setup.context));

    // The owners of the document arrive from their job: the one use of /FmU is exact then (its only owner is the
    // loaded page); /FmA has the two uses of page 1 and one owner, which is not loaded (page 2): 3, not exact
    QVERIFY(QTest::qWaitFor([&setup, formU]() { return pdf::PDFAppEditContentGroupCards::getUses(setup.context, formU).isExact; }, ContentIsolationSetup::timeout()));
    QCOMPARE(pdf::PDFAppEditContentGroupCards::getUses(setup.context, formU).count, pdf::PDFInteger(1));
    QCOMPARE(pdf::PDFAppEditContentGroupCards::getUses(setup.context, formA).count, pdf::PDFInteger(3));
    QVERIFY(!pdf::PDFAppEditContentGroupCards::getUses(setup.context, formA).isExact);

    setup.context->getSelection()->setNodes({ useU });
    QVERIFY(!action->isVisible(setup.context));
    setup.context->getSelection()->setNodes({ path });
    QVERIFY(!action->isVisible(setup.context));
    // Two selected uses of the shared form (the second one stands inside of the group moved up)
    pdf::PDFContentNodeReference secondUseA;
    for (const pdf::PDFContentNodeReference& use : Documents::findNodeReferences(setup.session()->getContainer(setup.page()), Kind::FormUse))
    {
        if (use != useA && setup.session()->getContainer(setup.page())->getNode(use.node)->getData().xobject == formA)
        {
            secondUseA = use;
        }
    }
    QVERIFY(secondUseA.isValid());
    setup.context->getSelection()->setNodes({ useA, secondUseA });
    QCOMPARE(setup.context->getSelection()->getCount(), 2);
    QVERIFY(!action->isVisible(setup.context));
    QVERIFY(!action->isEnabled(setup.context));

    setup.context->getSelection()->setNodes({ useA });
    QVERIFY(action->isVisible(setup.context));
    QVERIFY(action->isEnabled(setup.context));

    pdf::PDFContentUndoStack* undoStack = setup.session()->getUndoStack();
    QVERIFY(!undoStack->canUndo());
    QVERIFY(setup.context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::FORM_MAKE_UNIQUE)));
    QVERIFY(QTest::qWaitFor([undoStack]() { return undoStack->canUndo(); }, ContentIsolationSetup::timeout()));
    const pdf::PDFObjectReference copy = setup.session()->getContainer(setup.page())->getNode(useA.node)->getData().xobject;
    QVERIFY(copy.isValid());
    QVERIFY(copy != formA);
    QCOMPARE(*setup.session()->getObjectByReference(copy).getStream()->getContent(), formAContent());

    // The second use of the page (inside of the group moved up) still names /FmA; the use is selected and is the one
    // use of its form now: the action is not offered again
    const pdf::PDFContentContainerPointer pageContainer = setup.session()->getContainer(setup.page());
    int originalUses = 0;
    for (const pdf::PDFContentNodePointer& node : Documents::findNodes(*pageContainer, Kind::FormUse))
    {
        originalUses += node->getData().xobject == formA ? 1 : 0;
    }
    QCOMPARE(originalUses, 1);
    QVERIFY(setup.context->getSelection()->contains(useA));
    QVERIFY(QTest::qWaitFor([&setup, copy]() { return pdf::PDFAppEditContentGroupCards::getUses(setup.context, copy).isExact; }, ContentIsolationSetup::timeout()));
    QCOMPARE(pdf::PDFAppEditContentGroupCards::getUses(setup.context, copy).count, pdf::PDFInteger(1));
    QVERIFY(!action->isVisible(setup.context));

    // One step of Undo: the use names /FmA again and the action is offered again
    QVERIFY(setup.session()->undo().has_value());
    QVERIFY(!undoStack->canUndo());
    QCOMPARE(setup.session()->getContainer(setup.page())->getNode(useA.node)->getData().xobject, formA);
    QCoreApplication::processEvents();
    setup.context->getSelection()->setNodes({ useA });
    QVERIFY(QTest::qWaitFor([&setup, action]() { return action->isVisible(setup.context) && action->isEnabled(setup.context); }, ContentIsolationSetup::timeout()));
}

void AppToolContentGroupsTest::statusOfTheLevel()
{
    // The status text of a level (the frames -isolation and -group-isolation), taken away on the page
    ContentIsolationSetup setup(createIsolationDocument());
    QVERIFY(setup.open());
    QVERIFY(setup.wait(setup.form(setup.page(), "FmA")));
    QVERIFY(setup.status().isEmpty());

    QVERIFY(setup.enter(setup.child(setup.page(), Kind::FormUse, 0), 1));
    QCOMPARE(setup.status(), QStringLiteral("Inside the form XObject “FmA” · the rest of the page is dimmed · Esc leaves"));
    setup.context->requestLeaveIsolation(1);
    QVERIFY(setup.status().isEmpty());

    QVERIFY(setup.enter(setup.child(setup.page(), Kind::Group, 1), 1));
    QCOMPARE(setup.status(), QStringLiteral("Inside the clipping group · the rest of the page is dimmed · Esc leaves"));
    setup.context->requestLeaveIsolation(1);
    QVERIFY(setup.status().isEmpty());
}

void AppToolContentGroupsTest::sceneOfTheLevel()
{
    // The scene inside of a form: the objects of the form are the items, which are hit and selected - at their place
    // on the page (the /Matrix of the form moves it by 20, 30; ISO 32000-2, 8.10.1) -, the page around is the
    // backdrop: its objects are not hit
    ContentIsolationSetup setup(createIsolationDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentContainerKey formA = setup.form(setup.page(), "FmA");
    QVERIFY(setup.wait(formA));
    QVERIFY(setup.wait(setup.form(formA, "FmB")));
    QCoreApplication::processEvents();

    pdf::PDFAppEditContentScene* scene = setup.scene();
    QVERIFY(scene);
    const pdf::PDFContentNodeReference useA = setup.child(setup.page(), Kind::FormUse, 0);
    const pdf::PDFContentNodeReference rectangle = setup.child(formA, Kind::Path, 0);
    QVERIFY(useA.isValid() && rectangle.isValid());

    // On the page: the blue rectangle of the form (40 5 20 10, moved by 20, 30) gives the use of the form
    const QPointF blue(70.0, 40.0);
    const QPointF green(120.0, 20.0);
    std::vector<pdf::PDFContentNodeReference> hit = scene->getNodesAt(blue, 1.0, false);
    QCOMPARE(hit.size(), size_t(1));
    QVERIFY(hit.front() == useA);
    QVERIFY(scene->findItem(useA));
    QVERIFY(!scene->findItem(rectangle));
    QCOMPARE(scene->getNodesAt(green, 1.0, false).size(), size_t(1));

    QVERIFY(setup.enter(useA, 1));
    QCoreApplication::processEvents();
    hit = scene->getNodesAt(blue, 1.0, false);
    QCOMPARE(hit.size(), size_t(1));
    QVERIFY(hit.front() == rectangle);
    QVERIFY(scene->findItem(rectangle));
    QVERIFY(!scene->findItem(useA));
    QVERIFY(scene->getNodesAt(green, 1.0, false).empty());

    // The objects a click can select: the red rectangle of the group, the blue rectangle, the use of /FmB
    QCOMPARE(scene->getSelectableLeaves().size(), size_t(3));

    // The box of the selection is drawn at the place on the page
    setup.context->getSelection()->setNode(rectangle);
    QCOMPARE(setup.context->getSelection()->getBoundingBox(), QRectF(60.0, 35.0, 20.0, 10.0));

    setup.context->requestLeaveIsolation(1);
    QCoreApplication::processEvents();
    hit = scene->getNodesAt(blue, 1.0, false);
    QCOMPARE(hit.size(), size_t(1));
    QVERIFY(hit.front() == useA);
    QVERIFY(!scene->findItem(rectangle));
}

void AppToolContentGroupsTest::commandsUseTheLevel()
{
    // Inside of a form a new rectangle of the shape tool becomes a child of the root of the FORM container, at the
    // place the pointer shows: drawn on the page from 120, 60 to 140, 70, it lies in the form space (the /Matrix of
    // the form moves by 20, 30) at 100 30 .. 120 40; the page container is unchanged
    ContentIsolationSetup setup(createIsolationDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentContainerKey formA = setup.form(setup.page(), "FmA");
    QVERIFY(setup.wait(formA));
    QVERIFY(setup.enter(setup.child(setup.page(), Kind::FormUse, 0), 1));
    QCoreApplication::processEvents();

    const pdf::PDFContentContainerPointer pageBefore = setup.session()->getContainer(setup.page());
    std::set<pdf::PDFContentNodeId> before;
    for (const pdf::PDFContentNodePointer& node : setup.session()->getContainer(formA)->getRoot()->getChildren())
    {
        before.insert(node->getId());
    }

    QVERIFY(setup.context->getToolController()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::SHAPE_RECTANGLE)));
    setup.drag(setup.pixel(QPointF(120.0, 60.0)), setup.pixel(QPointF(140.0, 70.0)));
    QCoreApplication::processEvents();

    const pdf::PDFContentContainerPointer form = setup.session()->getContainer(formA);
    std::vector<pdf::PDFContentNodeId> added;
    for (const pdf::PDFContentNodePointer& node : form->getRoot()->getChildren())
    {
        if (!before.count(node->getId()) && node->getKind() != Kind::StateRun)
        {
            added.push_back(node->getId());
        }
    }
    QCOMPARE(added.size(), size_t(1));

    // The pointer moves by whole pixels and the stroke widens the box: within 2 points
    const QRectF box = form->getDrawnBoundingBox(added.front());
    QVERIFY2(qAbs(box.left() - 100.0) <= 2.0 && qAbs(box.right() - 120.0) <= 2.0 && qAbs(box.top() - 30.0) <= 2.0 && qAbs(box.bottom() - 40.0) <= 2.0,
             qPrintable(QStringLiteral("%1 %2 %3 %4").arg(box.left()).arg(box.top()).arg(box.right()).arg(box.bottom())));
    QVERIFY(setup.session()->getContainer(setup.page()) == pageBefore);
    QCOMPARE(setup.path().size(), size_t(1));
}

void AppToolContentGroupsTest::objectsTabInsideLevel()
{
    // The tab Objects inside of a level (the frames -isolation and -group-isolation; coordinator's items 1, 2): the
    // header "Inside <the name of the level> · N objects", only the content of the level, the note of the level. The
    // form /FmA holds a group (with the red rectangle), the blue rectangle and a use of /FmB: 4 rows; the clipping
    // group holds its clipping path and the green square: "clipping path and 1 object".
    ContentIsolationSetup setup(createIsolationDocument(), true);
    QVERIFY(setup.open());
    QVERIFY(setup.wait(setup.form(setup.page(), "FmA")));
    pdf::PDFAppEditContentObjectsModel* model = qobject_cast<pdf::PDFAppEditContentObjectsModel*>(setup.context->getTabState(QString::fromLatin1(pdf::PDFAppEditContentTabEntry::TAB_OBJECTS)));
    QVERIFY(model);
    QWidget* host = new QWidget();
    pdf::PDFAppEditContentObjectsPanel* panel = new pdf::PDFAppEditContentObjectsPanel(setup.context, model, host);
    pdf::PDFLabel* hint = panel->findChild<pdf::PDFLabel*>(QStringLiteral("editContentObjectsHint"));
    QVERIFY(hint);
    QCoreApplication::processEvents();
    QVERIFY(panel->getSubtitle()->text().startsWith(QStringLiteral("Page 1 · ")));
    QCOMPARE(hint->text(), QStringLiteral("Rows follow the content stream: the last row is painted on top. Drag a row to reorder it or to move it into a group; double-click enters a group."));

    QVERIFY(setup.enter(setup.child(setup.page(), Kind::FormUse, 0), 1));
    QVERIFY(QTest::qWaitFor([model, &setup]() { return model->getContainer() && model->getContainer()->getKey() == setup.form(setup.page(), "FmA"); }, ContentIsolationSetup::timeout()));
    QCoreApplication::processEvents();
    QCOMPARE(panel->getSubtitle()->text(), QStringLiteral("Inside FmA · 4 objects"));
    QCOMPARE(model->rowCount(), 3);
    QCOMPARE(hint->text(), QStringLiteral("Only the content of the form XObject is listed. Leave it with Esc, with the bar above the page or by a double-click outside of it."));

    setup.context->requestLeaveIsolation(1);
    QVERIFY(setup.enter(setup.child(setup.page(), Kind::Group, 1), 1));
    QVERIFY(QTest::qWaitFor([model, &setup]() { return model->rowCount() == 2 && model->getContainer() && model->getContainer()->getKey() == setup.page(); }, ContentIsolationSetup::timeout()));
    QCoreApplication::processEvents();
    QCOMPARE(panel->getSubtitle()->text(), QStringLiteral("Inside Clipping group · clipping path and 1 object"));
    QCOMPARE(hint->text(), QStringLiteral("Only the content of the group is listed. Leave it with Esc, with the bar above the page or by a double-click outside of it."));

    // Back on the page: the header of the page
    setup.context->requestLeaveIsolation(1);
    QVERIFY(QTest::qWaitFor([panel]() { return panel->getSubtitle()->text().startsWith(QStringLiteral("Page 1 · ")); }, ContentIsolationSetup::timeout()));
    pdf::PDFDeferredDeletion::retire(host);
}

void AppToolContentGroupsTest::objectsTabLayerFromModel()
{
    // The layer of a row is named by the layers model of the session (coordinator: "the layer label read through
    // session->getLayers()"): a rename is a command - the document still says "A", the row says the new name at once,
    // and the rows are painted again (dataChanged from the event loop)
    pdf::PDFObjectReference layer;
    Registry registry;
    pdf::PDFAppEditContentObjectsPanel::registerParts(&registry);
    QPointer<Context> context = new Context(createLayerDocument(&layer), pdf::PDFCMSPointer(), &registry, nullptr);
    QSignalSpy loaded(context.data(), &Context::containerChanged);
    context->setPage(0);
    QVERIFY(context->getContainer() || loaded.wait(ContentIsolationSetup::timeout()));
    context->getSession()->requestLayers();
    QVERIFY(QTest::qWaitFor([&context]() { return context->getSession()->getLayers() != nullptr; }, ContentIsolationSetup::timeout()));
    pdf::PDFAppEditContentObjectsModel* model = qobject_cast<pdf::PDFAppEditContentObjectsModel*>(context->getTabState(QString::fromLatin1(pdf::PDFAppEditContentTabEntry::TAB_OBJECTS)));
    QVERIFY(model);
    QVERIFY(QTest::qWaitFor([model]() { return model->rowCount() == 2; }, ContentIsolationSetup::timeout()));
    QCOMPARE(model->index(0, 0).data(Qt::DisplayRole).toString(), QStringLiteral("Layer content A"));

    QSignalSpy dataChanged(model, &QAbstractItemModel::dataChanged);
    QVERIFY(context->execute(pdf::PDFContentLayerCommands::createRenameLayer(layer, QStringLiteral("Figures"))));
    QCOMPARE(model->index(0, 0).data(Qt::DisplayRole).toString(), QStringLiteral("Layer content Figures"));
    QVERIFY(QTest::qWaitFor([&dataChanged]() { return !dataChanged.isEmpty(); }, ContentIsolationSetup::timeout()));

    // Undo: the old name again
    QVERIFY(context->getSession()->undo().has_value());
    QCoreApplication::processEvents();
    QCOMPARE(model->index(0, 0).data(Qt::DisplayRole).toString(), QStringLiteral("Layer content A"));
    pdf::PDFDeferredDeletion::retire(context.data());
    pdf::PDFDeferredDeletion::flush();
}

void AppToolContentGroupsTest::dragSourcesAssignLayer()
{
    // Decision 8: the payload of both drag sources of the tool - the canvas (PDFAppEditContentSelectTool::
    // createNodesMimeData of the selection, the QDrag of the view) and the rows of the tab Objects (the MIME data of the
    // model) - carries NODES_MIME_TYPE, which a row of a layer of the tab Layers accepts; the drop issues ONE AssignLayer
    // of the selection (from the event loop): the bare square 50 50 20 20 is then in the layer "A". (The source check
    // of the tab, isDragOfTool, needs a running QDrag: the view and the tree of the tab Objects are its sources.)
    pdf::PDFObjectReference layer;
    Registry registry;
    pdf::PDFAppEditContentObjectsPanel::registerParts(&registry);
    pdf::PDFAppEditContentLayersPanel::registerParts(&registry);
    QPointer<Context> context = new Context(createLayerDocument(&layer), pdf::PDFCMSPointer(), &registry, nullptr);
    QSignalSpy loaded(context.data(), &Context::containerChanged);
    context->setPage(0);
    QVERIFY(context->getContainer() || loaded.wait(ContentIsolationSetup::timeout()));
    context->getSession()->requestLayers();
    QVERIFY(QTest::qWaitFor([&context]() { return context->getSession()->getLayers() != nullptr; }, ContentIsolationSetup::timeout()));
    pdf::PDFAppEditContentObjectsModel* objects = qobject_cast<pdf::PDFAppEditContentObjectsModel*>(context->getTabState(QString::fromLatin1(pdf::PDFAppEditContentTabEntry::TAB_OBJECTS)));
    QVERIFY(objects);
    QVERIFY(QTest::qWaitFor([objects]() { return objects->rowCount() == 2; }, ContentIsolationSetup::timeout()));
    QPointer<pdf::PDFAppEditContentLayersTab> tab = new pdf::PDFAppEditContentLayersTab(context, nullptr);
    tab->resize(300, 500);
    tab->show();
    for (int i = 0; i < 20; ++i)
    {
        QCoreApplication::processEvents();
    }

    pdf::PDFContentNodeReference bare;
    for (const pdf::PDFContentNodePointer& node : context->getContainer()->getRoot()->getChildren())
    {
        bare = node->getKind() == Kind::Path ? pdf::PDFContentNodeReference{ context->getPageKey(), node->getId() } : bare;
    }
    QVERIFY(bare.isValid());
    pdf::PDFContentUndoStack* undoStack = context->getSession()->getUndoStack();

    const std::vector<std::pair<QString, std::shared_ptr<QMimeData>>> payloads = {
        { QStringLiteral("canvas"), std::shared_ptr<QMimeData>(pdf::PDFAppEditContentSelectTool::createNodesMimeData(context, { bare })) },
        { QStringLiteral("objects"), std::shared_ptr<QMimeData>(objects->mimeData({ objects->index(1, 0) })) } };
    for (const auto& payload : payloads)
    {
        context->getSelection()->setNode(bare);
        for (int i = 0; i < 20; ++i)
        {
            QCoreApplication::processEvents();
        }

        // The rows of the tab are built again at a change of the model: the model and the row are read now
        QAbstractItemModel* layers = tab->getTree()->model();
        const QModelIndex row = tab->findLayer(layer);
        QVERIFY(layers && row.isValid());
        QVERIFY2(payload.second && payload.second->hasFormat(QString::fromLatin1(pdf::PDFAppEditContentView::NODES_MIME_TYPE)), qPrintable(payload.first));
        QVERIFY2(layers->canDropMimeData(payload.second.get(), Qt::MoveAction, -1, 0, row), qPrintable(payload.first));
        QVERIFY(!undoStack->canUndo());
        QVERIFY(!layers->dropMimeData(payload.second.get(), Qt::MoveAction, -1, 0, row));
        QVERIFY2(QTest::qWaitFor([undoStack]() { return undoStack->canUndo(); }, ContentIsolationSetup::timeout()), qPrintable(payload.first));
        QCOMPARE(undoStack->getUndoStep()->commands.size(), size_t(1));
        QCOMPARE(pdf::PDFContentLayers::getLayerOfNode(context->getSession(), bare.container, bare.node).reference, layer);
        QVERIFY(context->getSession()->undo().has_value());
        QCoreApplication::processEvents();
        QVERIFY(!undoStack->canUndo());
        QVERIFY(!pdf::PDFContentLayers::getLayerOfNode(context->getSession(), bare.container, bare.node).reference.isValid());
    }
    pdf::PDFDeferredDeletion::retire(tab.data());
    pdf::PDFDeferredDeletion::retire(context.data());
    pdf::PDFDeferredDeletion::flush();
}

void AppToolContentGroupsTest::selectionCardInsideLevel()
{
    // The card Selection (the frames -form-xobject, -isolation; coordinator's item 32): a use of a form - "Form XObject ·
    // FmA" / "3 objects inside · used on pages 1 and 2" (the root of /FmA has 3 rows: a group, a path, a use; /FmA is
    // drawn by page 1, loaded, and by page 2, an owner of the document); inside of the form the path names the levels
    // by their kinds: "Page 1" › "Form XObject" › "Path" (the bar names them "Page 1" › "FmA")
    ContentIsolationSetup setup(createIsolationDocument(), true);
    QVERIFY(setup.open());
    QVERIFY(setup.wait(setup.form(setup.page(), "FmA")));
    pdf::PDFAppEditContentCardStack* stack = new pdf::PDFAppEditContentCardStack(setup.context, nullptr);
    stack->resize(320, 800);
    stack->show();
    QCoreApplication::processEvents();

    const pdf::PDFContentNodeReference useA = setup.child(setup.page(), Kind::FormUse, 0);
    setup.context->getSelection()->setNode(useA);
    QCoreApplication::processEvents();
    pdf::PDFAppEditContentCard* card = stack->getCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::SELECTION));
    QVERIFY(card);
    pdf::PDFLabel* title = card->findChild<pdf::PDFLabel*>(QStringLiteral("editContentSelectionTitle"));
    pdf::PDFLabel* subtitle = card->findChild<pdf::PDFLabel*>(QStringLiteral("editContentSelectionSubtitle"));
    pdf::PDFPathBar* path = card->findChild<pdf::PDFPathBar*>(QStringLiteral("editContentSelectionPath"));
    QVERIFY(title && subtitle && path);
    QCOMPARE(title->text(), QStringLiteral("Form XObject · FmA"));
    QVERIFY(QTest::qWaitFor([subtitle]() { return subtitle->text() == QStringLiteral("3 objects inside · used on pages 1 and 2"); }, ContentIsolationSetup::timeout()));

    QVERIFY(setup.enter(useA, 1));
    const pdf::PDFContentNodeReference blue = setup.child(setup.form(setup.page(), "FmA"), Kind::Path, 0);
    QVERIFY(blue.isValid());
    setup.context->getSelection()->setNode(blue);
    QVERIFY(QTest::qWaitFor([path]() { return path->getSegments() == QStringList({ QStringLiteral("Page 1"), QStringLiteral("Form XObject"), QStringLiteral("Path") }); },
                            ContentIsolationSetup::timeout()));
    pdf::PDFDeferredDeletion::retire(stack);
}

void AppToolContentGroupsTest::isolationFrame()
{
    // The frame of the isolated content (the frames -isolation, -group-isolation; coordinator's items 1, 2): none on the
    // page; inside of /FmA a frame (no clipping outline) around the box of the use - the /BBox 0 0 100 50 moved by the
    // /Matrix 20 30; inside of a plain group around the group (the second use of /FmA moved up by 100); inside of the
    // clipping group the dashed outline of its clipping path 100 0 50 50 instead of the frame
    ContentIsolationSetup setup(createIsolationDocument());
    QVERIFY(setup.open());
    QVERIFY(setup.wait(setup.form(setup.page(), "FmA")));
    QGraphicsItem* frame = frameItem(setup.scene());
    QVERIFY(frame);
    QVERIFY(frame->data(1).toRectF().isNull());

    QVERIFY(setup.enter(setup.child(setup.page(), Kind::FormUse, 0), 1));
    QCoreApplication::processEvents();
    QVERIFY2(isSame(frame->data(1).toRectF(), QRectF(20.0, 30.0, 100.0, 50.0)), qPrintable(text(frame->data(1).toRectF())));
    QVERIFY(!frame->data(2).toBool());
    QVERIFY(frame->boundingRect().contains(frame->data(1).toRectF()));

    setup.context->requestLeaveIsolation(1);
    QCoreApplication::processEvents();
    QVERIFY(frame->data(1).toRectF().isNull());

    QVERIFY(setup.enter(setup.child(setup.page(), Kind::Group, 0), 1));
    QCoreApplication::processEvents();
    QVERIFY2(isSame(frame->data(1).toRectF(), QRectF(20.0, 130.0, 100.0, 50.0)), qPrintable(text(frame->data(1).toRectF())));
    QVERIFY(!frame->data(2).toBool());
    setup.context->requestLeaveIsolation(1);

    QVERIFY(setup.enter(setup.child(setup.page(), Kind::Group, 1), 1));
    QCoreApplication::processEvents();
    QVERIFY2(isSame(frame->data(1).toRectF(), QRectF(100.0, 0.0, 50.0, 50.0)), qPrintable(text(frame->data(1).toRectF())));
    QVERIFY(frame->data(2).toBool());
}

void AppToolContentGroupsTest::pasteInsideLevel()
{
    // Paste without a view inside of a level: the copied square 100 100 30 30 of the page lands with its center at the
    // center of the box of the level on the page, the point (70, 55) for /FmA (the box 20 30 100 50) - the page box
    // 55 40 30 30, in the form space (the /Matrix moves by 20, 30) 35 10 30 30 -, a child of the root of the FORM
    // container; the page container is unchanged. (The center of the page would give the form box 65 55 30 30.)
    Registry registry;
    pdf::PDFAppEditContentIsolation::registerParts(&registry);
    pdf::PDFAppEditContentGroupCards::registerParts(&registry);
    pdf::PDFAppEditContentClipboard::registerParts(&registry);
    QPointer<Context> context = new Context(createIsolationDocument(), pdf::PDFCMSPointer(), &registry, nullptr);
    QSignalSpy loaded(context.data(), &Context::containerChanged);
    context->setPage(0);
    QVERIFY(context->getContainer() || loaded.wait(ContentIsolationSetup::timeout()));
    const pdf::PDFContentContainerKey page = context->getPageKey();
    const pdf::PDFObject formObject = context->getContainer()->getResources().getObject(pdf::PDFContentResourceCategory::XObject, "FmA");
    const pdf::PDFContentContainerKey formA = pdf::PDFContentContainerKey::createForm(formObject.getReference());
    QVERIFY(QTest::qWaitFor([&context, formA]() { return context->getSession()->getContainer(formA) != nullptr; }, ContentIsolationSetup::timeout()));
    pdf::PDFContentNodeReference useA;
    pdf::PDFContentNodeReference square;
    for (const pdf::PDFContentNodePointer& node : context->getContainer()->getRoot()->getChildren())
    {
        if (node->getKind() == Kind::FormUse && !useA.isValid())
        {
            useA = pdf::PDFContentNodeReference{ page, node->getId() };
        }
        if (node->getKind() == Kind::Path && !square.isValid())
        {
            square = pdf::PDFContentNodeReference{ page, node->getId() };
        }
    }
    QCOMPARE(context->getContainer()->getDrawnBoundingBox(square.node), QRectF(100.0, 100.0, 30.0, 30.0));

    // Copy of the square on the page
    context->getSelection()->setNode(square);
    QVERIFY(context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::COPY)));
    const pdf::PDFAppEditContentClipboardState* clipboard = qobject_cast<pdf::PDFAppEditContentClipboardState*>(context->getService(QString::fromLatin1(pdf::PDFAppEditContentServiceIds::CLIPBOARD)));
    QVERIFY(clipboard);
    QVERIFY(QTest::qWaitFor([clipboard]() { return clipboard->canPaste(); }, ContentIsolationSetup::timeout()));

    context->requestIsolation(useA);
    QVERIFY(QTest::qWaitFor([&context, formA]() { return context->getContainerKey() == formA; }, ContentIsolationSetup::timeout()));
    QVERIFY(!context->getView());
    QVERIFY(context->isEditingAllowed());

    const pdf::PDFContentContainerPointer pageBefore = context->getSession()->getContainer(page);
    QVERIFY(context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::PASTE)));
    QVERIFY(QTest::qWaitFor([&context]() { return context->getSession()->getUndoStack()->getCount() == 1; }, ContentIsolationSetup::timeout()));
    QVERIFY(context->getSession()->getContainer(page) == pageBefore);

    const pdf::PDFContentNodeReference pasted = context->getSelection()->getKeyNode();
    QVERIFY(pasted.container == formA);
    const QRectF box = context->getSession()->getContainer(formA)->getDrawnBoundingBox(pasted.node);
    QVERIFY2(isSame(box, QRectF(35.0, 10.0, 30.0, 30.0)), qPrintable(text(box)));
    pdf::PDFDeferredDeletion::retire(context.data());
    pdf::PDFDeferredDeletion::flush();
}

void AppToolContentGroupsTest::plainTextPastedInsideLevel()
{
    // P43b's request 3 (contract 12, commandsUseTheLevel): inside of /FmA a plain text of another application pasted by
    // Paste (without a view: at the center of the box of the level) is ONE AddText of the FORM container - a new text
    // object there with a font of the system, else refused for the missing font; the page container is unchanged
    Registry registry;
    pdf::PDFAppEditContentIsolation::registerParts(&registry);
    pdf::PDFAppEditContentGroupCards::registerParts(&registry);
    pdf::PDFAppEditContentClipboard::registerParts(&registry);
    QPointer<Context> context = new Context(createIsolationDocument(), pdf::PDFCMSPointer(), &registry, nullptr);
    QSignalSpy loaded(context.data(), &Context::containerChanged);
    QSignalSpy refused(context.data(), &Context::commandRefused);
    QSignalSpy notices(context.data(), &Context::noticeRequested);
    context->setPage(0);
    QVERIFY(context->getContainer() || loaded.wait(ContentIsolationSetup::timeout()));
    const pdf::PDFContentContainerKey page = context->getPageKey();
    const pdf::PDFObject formObject = context->getContainer()->getResources().getObject(pdf::PDFContentResourceCategory::XObject, "FmA");
    const pdf::PDFContentContainerKey formA = pdf::PDFContentContainerKey::createForm(formObject.getReference());
    QVERIFY(QTest::qWaitFor([&context, formA]() { return context->getSession()->getContainer(formA) != nullptr; }, ContentIsolationSetup::timeout()));
    pdf::PDFContentNodeReference useA;
    for (const pdf::PDFContentNodePointer& node : context->getContainer()->getRoot()->getChildren())
    {
        if (node->getKind() == Kind::FormUse && !useA.isValid())
        {
            useA = pdf::PDFContentNodeReference{ page, node->getId() };
        }
    }
    context->requestIsolation(useA);
    QVERIFY(QTest::qWaitFor([&context, formA]() { return context->getContainerKey() == formA; }, ContentIsolationSetup::timeout()));
    const size_t textsBefore = Documents::findNodeReferences(context->getSession()->getContainer(formA), Kind::TextObject).size();

    QGuiApplication::clipboard()->setText(QStringLiteral("Hi"));
    const pdf::PDFAppEditContentClipboardState* clipboard = qobject_cast<pdf::PDFAppEditContentClipboardState*>(context->getService(QString::fromLatin1(pdf::PDFAppEditContentServiceIds::CLIPBOARD)));
    QVERIFY(clipboard);
    QVERIFY(QTest::qWaitFor([clipboard]() { return clipboard->canPaste(); }, ContentIsolationSetup::timeout()));
    const pdf::PDFContentContainerPointer pageBefore = context->getSession()->getContainer(page);
    QVERIFY(context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::PASTE)));
    if (!pdftest::ContentTestFonts::hasFontWithFile())
    {
        // The cause of P43b's observation: the test platform (offscreen, no QT_QPA_FONTDIR) has no font of the system,
        // and a new text needs one (QE.1) - AddText of the FORM is refused with its text; the bare context shows no
        // notice (the GUI of the tool turns commandRefused into one). Nothing changes, not the form, not the page.
        QVERIFY(QTest::qWaitFor([&refused]() { return !refused.isEmpty(); }, ContentIsolationSetup::timeout()));
        QCOMPARE(refused.front().front().toString(), QStringLiteral("No font of the system can write the text."));
        QCOMPARE(context->getSession()->getUndoStack()->getCount(), size_t(0));
        QCOMPARE(Documents::findNodeReferences(context->getSession()->getContainer(formA), Kind::TextObject).size(), textsBefore);
    }
    else
    {
        QVERIFY2(QTest::qWaitFor([&context]() { return context->getSession()->getUndoStack()->getCount() == 1; }, ContentIsolationSetup::timeout()),
                 qPrintable(QStringLiteral("refused %1 notices %2").arg(refused.size()).arg(notices.size())));
        QCOMPARE(Documents::findNodeReferences(context->getSession()->getContainer(formA), Kind::TextObject).size(), textsBefore + 1);
    }
    QVERIFY(context->getSession()->getContainer(page) == pageBefore);
    pdf::PDFDeferredDeletion::retire(context.data());
    pdf::PDFDeferredDeletion::flush();
}

void AppToolContentGroupsTest::selectionTakesOnlyTheLevel()
{
    // Request 2 of P43 (contract 12, "Undo and Redo never enter a level"): the selection request of the session names
    // nodes of another container or outside of the edited group - the selection takes none of them, at once (not from
    // the event loop afterwards)
    ContentIsolationSetup setup(createIsolationDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentContainerKey formA = setup.form(setup.page(), "FmA");
    QVERIFY(setup.wait(formA));

    // A copy made inside of the form selects the copy (a node of the form, the user's now)
    QVERIFY(setup.enter(setup.child(setup.page(), Kind::FormUse, 0), 1));
    const pdf::PDFContentNodeReference rectangle = setup.child(formA, Kind::Path, 0);
    QVERIFY(setup.context->execute(pdf::PDFContentCommandFactory::createCopy({ rectangle }, setup.context->getEditedRoot(), -1, QTransform::fromTranslate(3.0, 4.0))));
    QCOMPARE(setup.context->getSelection()->getCount(), 1);
    const pdf::PDFContentNodeReference copy = setup.context->getSelection()->getKeyNode();
    QVERIFY(copy.container == formA && copy != rectangle);

    // The level left, Undo and Redo on the page: the request of Redo names the copy in the form - nothing is selected
    setup.context->requestLeaveIsolation(1);
    setup.context->getSelection()->clear();
    QVERIFY(setup.session()->undo().has_value());
    QVERIFY(setup.session()->redo().has_value());
    QVERIFY(setup.session()->getContainer(formA)->getNode(copy.node));
    QVERIFY(setup.context->getSelection()->isEmpty());

    // A copy made on the page of a square outside of the clipping group; Undo and Redo inside of the group: nothing
    const pdf::PDFContentNodeReference square = setup.child(setup.page(), Kind::Path, 0);
    QVERIFY(square.isValid());
    QVERIFY(setup.context->execute(pdf::PDFContentCommandFactory::createCopy({ square }, setup.context->getEditedRoot(), -1, QTransform::fromTranslate(1.0, 0.0))));
    QCOMPARE(setup.context->getSelection()->getCount(), 1);
    QVERIFY(setup.context->getSelection()->getKeyNode().container == setup.page());
    QVERIFY(setup.enter(setup.child(setup.page(), Kind::Group, 1), 1));
    QVERIFY(setup.session()->undo().has_value());
    QVERIFY(setup.session()->redo().has_value());
    QVERIFY(setup.context->getSelection()->isEmpty());
    QCOMPARE(setup.path().size(), size_t(1));
}

void AppToolContentGroupsTest::gesturesInsideRotatedForm()
{
    // Request 3 of P43: inside of the form /FmR (the point (x, y) of the form is (100 - 2y, 50 + 2x) on the page) the
    // move and the resize of the tool Select land where the pointer is. The square 0 0 20 20 of the form covers the page
    // box 60 50 40 40 (40 px: all eight handles are drawn).
    //  - Shift+Right moves by 10 pt on the page: the page box 70 50 40 40; back in the form: x = (v - 50) / 2 in 0 .. 20,
    //    y = (100 - u) / 2 in -5 .. 15 - the form box 0 -5 20 20 (the matrix of the command C x T x C^-1 maps the point
    //    (0, 0) of the form: (0, 0) x C = (100, 50), + (10, 0) = (110, 50), x C^-1 = (0, -5)). The page vector applied
    //    in the form would give 10 0 20 20.
    //  - a drag by (du, dv) on the page: the form box moves by (dv / 2, -du / 2);
    //  - the handle Right dragged by dx: the page box grows to the right by dx, the form box grows down by dx / 2 (its y
    //    starts at (100 - u_right) / 2).
    // On the page the same key moves the square of the page by (10, 0) exactly.
    ContentIsolationSetup setup(createRotatedFormDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentContainerKey formR = setup.form(setup.page(), "FmR");
    QVERIFY(setup.wait(formR));
    pdf::PDFAppEditContentView* view = setup.canvas->getView();

    // The page level first
    const pdf::PDFContentNodeReference pageSquare = setup.child(setup.page(), Kind::Path, 0);
    setup.context->getSelection()->setNode(pageSquare);
    QTest::keyClick(view, Qt::Key_Right, Qt::ShiftModifier);
    QCoreApplication::processEvents();
    QVERIFY2(isSame(setup.session()->getContainer(setup.page())->getDrawnBoundingBox(pageSquare.node), QRectF(160.0, 150.0, 10.0, 10.0)),
             qPrintable(text(setup.session()->getContainer(setup.page())->getDrawnBoundingBox(pageSquare.node))));

    QVERIFY(setup.enter(setup.child(setup.page(), Kind::FormUse, 0), 1));
    QCoreApplication::processEvents();
    const pdf::PDFContentNodeReference square = setup.child(formR, Kind::Path, 0);
    QVERIFY(square.isValid());
    setup.context->getSelection()->setNode(square);
    QVERIFY(isSame(setup.context->getSelection()->getBoundingBox(), QRectF(60.0, 50.0, 40.0, 40.0)));

    view->setFocus();
    QTest::keyClick(view, Qt::Key_Right, Qt::ShiftModifier);
    QCoreApplication::processEvents();
    const auto formBox = [&setup, formR, square]() { return setup.session()->getContainer(formR)->getDrawnBoundingBox(square.node); };
    QVERIFY2(isSame(formBox(), QRectF(0.0, -5.0, 20.0, 20.0)), qPrintable(text(formBox())));
    QVERIFY(isSame(setup.context->getSelection()->getBoundingBox(), QRectF(70.0, 50.0, 40.0, 40.0)));

    // A drag of the square by about (20, 10) points
    const QPoint from = setup.pixel(QPointF(90.0, 70.0));
    const QPoint to = from + QPoint(20, -10);
    const QPointF delta = view->mapToScene(to) - view->mapToScene(from);
    setup.drag(from, to);
    QCoreApplication::processEvents();
    const QRectF moved(delta.y() / 2.0, -5.0 - delta.x() / 2.0, 20.0, 20.0);
    QVERIFY2(isSame(formBox(), moved, 1e-3), qPrintable(text(formBox()) + QStringLiteral(" / ") + text(moved)));

    // The handle Right (drawn outside of the box by FRAME_OFFSET pixels) dragged to the right
    pdf::PDFAppEditContentSelectionItem* item = setup.scene()->getSelectionItem();
    const qreal offset = pdf::PDFAppEditContentSelectionItem::FRAME_OFFSET * setup.scene()->getPixelSize();
    const QRectF handles = item->getHandleBox().adjusted(-offset, -offset, offset, offset);
    const QPoint handle = setup.pixel(pdf::PDFAppEditContentSelectionItem::getHandlePoint(handles, pdf::PDFAppEditContentSelectionItem::Handle::Right)) + QPoint(4, 0);
    QVERIFY2(item->getHandleAt(view->mapToScene(handle), setup.scene()->getPixelSize()) == pdf::PDFAppEditContentSelectionItem::Handle::Right,
             qPrintable(text(item->getHandleBox()) + QStringLiteral(" / ") + text(setup.context->getSelection()->getBoundingBox())));
    const QPoint handleTo = handle + QPoint(30, 0);
    const qreal dx = view->mapToScene(handleTo).x() - view->mapToScene(handle).x();
    setup.drag(handle, handleTo);
    QCoreApplication::processEvents();
    const QRectF resized(moved.left(), moved.top() - dx / 2.0, 20.0, 20.0 + dx / 2.0);
    QVERIFY2(isSame(formBox(), resized, 1e-3), qPrintable(text(formBox()) + QStringLiteral(" / ") + text(resized)));
}

void AppToolContentGroupsTest::levelClippedToTheBox()
{
    // R20-9, zadani_gui.md 4.27: inside of the form /FmC its content is cut to /BBox as the document draws it (ISO
    // 32000-2, 8.10.2) - the clip of the scene is the page box 50 50 20 20; the square outside of the box (the page box
    // 72 50 10 10) is not drawn, is not hit (also by a click 2 pt beside the box, where the tolerance of the hit reaches
    // the box) and is not taken by a rectangle; the square inside is hit and drawn. A drag of the inner square (the
    // page box 52 52 6 6) by 11 pt to the right stays inside (no warning); by 20 pt its box 72 52 6 6 leaves the box
    // and the status says that the part outside is cut off. On the page itself there is no clip.
    ContentIsolationSetup setup(createClippedFormDocument());
    QVERIFY(setup.open());
    pdf::PDFAppEditContentScene* scene = setup.scene();
    QVERIFY(!scene->getContentClip());
    const pdf::PDFContentContainerKey formC = setup.form(setup.page(), "FmC");
    QVERIFY(setup.wait(formC));
    QVERIFY(setup.enter(setup.child(setup.page(), Kind::FormUse, 0), 1));
    QCoreApplication::processEvents();

    const pdf::PDFContentNodeReference inside = setup.child(formC, Kind::Path, 0);
    const pdf::PDFContentNodeReference outside = setup.child(formC, Kind::Path, 1);
    QVERIFY(inside.isValid() && outside.isValid());
    QVERIFY(scene->getContentClip());
    QVERIFY2(isSame(scene->getContentClip()->boundingRect(), QRectF(50.0, 50.0, 20.0, 20.0)), qPrintable(text(scene->getContentClip()->boundingRect())));

    // The hit and the rectangle
    QVERIFY(scene->getNodesAt(QPointF(74.0, 55.0), 6.0, false).empty());
    QVERIFY(scene->getNodesAt(QPointF(77.0, 55.0), 6.0, false).empty());
    const std::vector<pdf::PDFContentNodeReference> hit = scene->getNodesAt(QPointF(55.0, 55.0), 6.0, false);
    QCOMPARE(hit.size(), size_t(1));
    QVERIFY(hit.front() == inside);
    QVERIFY(scene->getNodesIn(QRectF(70.0, 45.0, 15.0, 20.0)).empty());
    const std::vector<pdf::PDFContentNodeReference> taken = scene->getNodesIn(QRectF(45.0, 45.0, 45.0, 20.0));
    QCOMPARE(taken.size(), size_t(1));
    QVERIFY(taken.front() == inside);

    // The painting: blue inside of the box, nothing of the outer square beside it (the scene drawn at 1 px per point)
    QVERIFY(scene->findItem(outside) && scene->findItem(outside)->isClipped());
    QImage image(200, 200, QImage::Format_ARGB32);
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        scene->render(&painter, QRectF(0.0, 0.0, 200.0, 200.0), QRectF(0.0, 0.0, 200.0, 200.0), Qt::IgnoreAspectRatio);
    }
    const QRgb drawn = image.pixel(55, 55);
    const QRgb cut = image.pixel(77, 55);
    QVERIFY2(qBlue(drawn) > 200 && qRed(drawn) < 80, qPrintable(QString::number(drawn, 16)));
    QVERIFY2(qBlue(cut) - qRed(cut) < 40, qPrintable(QString::number(cut, 16)));

    // The drag of the inner square (not selected before the press: the press selects it, no handle of a frame is hit)
    setup.context->getSelection()->clear();
    QCoreApplication::processEvents();
    const QPoint from = setup.pixel(QPointF(55.0, 55.0));
    const QString warning = QStringLiteral("outside of the box of the form it is cut off");
    setup.sendMouse(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
    for (int i = 1; i <= 11; ++i)
    {
        setup.sendMouse(QEvent::MouseMove, setup.pixel(QPointF(55.0 + i, 55.0)), Qt::NoButton, Qt::LeftButton);
    }
    pdf::PDFAppEditContentToolController* tools = setup.context->getToolController();
    QCOMPARE(dynamic_cast<pdf::PDFAppEditContentSelectTool*>(tools->getActiveTool())->getGesture(), pdf::PDFAppEditContentSelectTool::Gesture::Move);
    QVERIFY2(!tools->getStatusText().contains(warning), qPrintable(tools->getStatusText()));
    setup.sendMouse(QEvent::MouseMove, setup.pixel(QPointF(75.0, 55.0)), Qt::NoButton, Qt::LeftButton);
    QVERIFY2(tools->getStatusText().endsWith(QStringLiteral(" · ") + warning), qPrintable(tools->getStatusText()));
    setup.sendMouse(QEvent::MouseButtonRelease, setup.pixel(QPointF(75.0, 55.0)), Qt::LeftButton, Qt::NoButton);
    QCoreApplication::processEvents();
    QVERIFY(!tools->getStatusText().contains(warning));

    // Back on the page: no clip
    setup.context->requestLeaveIsolation(1);
    QCoreApplication::processEvents();
    QVERIFY(!scene->getContentClip());
}

void AppToolContentGroupsTest::languageChangeUpdatesStatus()
{
    // R20-16: the status text of a level is computed again at a change of the language (the controller survives it;
    // the bar, a widget, gets the event): a text set over it in between is replaced by the text of the level
    ContentIsolationSetup setup(createRotatedFormDocument());
    QVERIFY(setup.open());
    QVERIFY(setup.wait(setup.form(setup.page(), "FmR")));
    QVERIFY(setup.enter(setup.child(setup.page(), Kind::FormUse, 0), 1));
    QCoreApplication::processEvents();
    const QString text = setup.status();
    QVERIFY(text.startsWith(QStringLiteral("Inside the form XObject")));
    setup.context->setPartStatusText(QStringLiteral("isolation"), QStringLiteral("old language"), false);
    QCOMPARE(setup.status(), QStringLiteral("old language"));

    QWidget* bar = setup.bar();
    QVERIFY(bar);
    QEvent event(QEvent::LanguageChange);
    QApplication::sendEvent(bar, &event);
    QCOMPARE(setup.status(), text);
    QCOMPARE(bar->findChild<QPushButton*>(QStringLiteral("editContentIsolationLeave"))->text(), QStringLiteral("Leave"));
}

void AppToolContentGroupsTest::selectionTextsOfTheFrames()
{
    // R21-11: the status texts of the tool Select for one selected object (frames 1, 4, 6) and the card Selection of a
    // path filled with a tiling pattern (frame 6: the fill names the pattern instead of the size and the paint):
    //  - the use of /FmU (one use; exact, when the owners of the document have arrived): "Form XObject selected · it is
    //    used 1× in the document · double-click or Enter edits its content"
    //  - the square filled with /PT1: "The fill is a tiling pattern · Edit Pattern Cell opens the cell like a group";
    //    the card: "Path · rectangle" / "Fill: tiling pattern PT1" (R21-11 of the control review R24, changed on
    //    purpose: frame 6 writes "Fill: tiling pattern P1" - the kind in the sentence and the name of the pattern)
    //  - the use of the transparency group /FmG: "Transparency group selected · opacity and blend mode apply to the group
    //    as a whole"
    {
        ContentIsolationSetup setup(createIsolationDocument(), true);
        QVERIFY(setup.open());
        pdf::PDFAppEditContentCardStack* stack = new pdf::PDFAppEditContentCardStack(setup.context, nullptr);
        stack->resize(320, 900);
        stack->show();
        pdf::PDFAppEditContentToolController* tools = setup.context->getToolController();

        setup.context->getSelection()->setNode(setup.child(setup.page(), Kind::FormUse, 2));
        QVERIFY2(QTest::qWaitFor([tools]() { return tools->getStatusText() == QStringLiteral("Form XObject selected · it is used 1× in the document · double-click or Enter edits its content"); },
                                 ContentIsolationSetup::timeout()), qPrintable(tools->getStatusText()));

        // /FmA: two uses on page 1 and one on page 2, which is not loaded (contract 8: a lower bound); the group with the
        // second use deleted - the answer follows the command at once (R20-18: the kept answer is not old)
        setup.context->getSelection()->setNode(setup.child(setup.page(), Kind::FormUse, 0));
        QVERIFY2(QTest::qWaitFor([tools]() { return tools->getStatusText() == QStringLiteral("Form XObject selected · it is used at least 3× in the document · double-click or Enter edits its content"); },
                                 ContentIsolationSetup::timeout()), qPrintable(tools->getStatusText()));
        QVERIFY(setup.context->execute(pdf::PDFContentCommandFactory::createDelete({ setup.child(setup.page(), Kind::Group, 0) })));
        QCOMPARE(tools->getStatusText(), QStringLiteral("Form XObject selected · it is used at least 2× in the document · double-click or Enter edits its content"));

        setup.context->getSelection()->setNode(setup.child(setup.page(), Kind::Path, 0));
        QCoreApplication::processEvents();
        QCOMPARE(tools->getStatusText(), QStringLiteral("The fill is a tiling pattern · Edit Pattern Cell opens the cell like a group"));
        QVERIFY(QTest::qWaitFor([stack]() { pdf::PDFLabel* label = stack->findChild<pdf::PDFLabel*>(QStringLiteral("editContentSelectionSubtitle"));
                                            return label && label->text() == QStringLiteral("Fill: tiling pattern PT1"); }, ContentIsolationSetup::timeout()));
        QCOMPARE(stack->findChild<pdf::PDFLabel*>(QStringLiteral("editContentSelectionTitle"))->text(), QStringLiteral("Path · rectangle"));
        pdf::PDFDeferredDeletion::retire(stack);
    }
    {
        ContentIsolationSetup setup(createGroupDocument());
        QVERIFY(setup.open());
        setup.context->getSelection()->setNode(setup.child(setup.page(), Kind::FormUse, 0));
        QCoreApplication::processEvents();
        QCOMPARE(setup.context->getToolController()->getStatusText(), QStringLiteral("Transparency group selected · opacity and blend mode apply to the group as a whole"));
    }
}

void AppToolContentGroupsTest::dragEndsWithTheLevel()
{
    // Contract 12, step 2: no drag of the tool Select outlives a change of the container. A drag of the page square
    // 150 150 10 10, during which the form /FmR is entered (a delayed enter of a loaded container), and a drag of the
    // square of the form, during which the level is left: the release executes nothing (the undo stack stays empty, both
    // squares stay where they were - the page square at 150 150 10 10, the form square at 0 0 20 20 of the form).
    // Without the cancel the release would move the page square by C x T x C^-1 of the form (a rotation and a scale by
    // 2 of the matrix of /FmR) or the form square by the page vector.
    ContentIsolationSetup setup(createRotatedFormDocument());
    QVERIFY(setup.open());
    const pdf::PDFContentContainerKey formR = setup.form(setup.page(), "FmR");
    QVERIFY(setup.wait(formR));
    pdf::PDFAppEditContentSelectTool* select = dynamic_cast<pdf::PDFAppEditContentSelectTool*>(setup.context->getToolController()->getActiveTool());
    QVERIFY(select);
    pdf::PDFContentUndoStack* undoStack = setup.session()->getUndoStack();
    const pdf::PDFContentNodeReference pageSquare = setup.child(setup.page(), Kind::Path, 0);
    const auto pageBox = [&setup, pageSquare]() { return setup.session()->getContainer(setup.page())->getDrawnBoundingBox(pageSquare.node); };

    // On the page: press on the square, move, enter the form, move on, release
    const QPoint from = setup.pixel(QPointF(155.0, 155.0));
    setup.sendMouse(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
    for (int i = 1; i <= 3; ++i)
    {
        setup.sendMouse(QEvent::MouseMove, from + QPoint(10 * i, 0), Qt::NoButton, Qt::LeftButton);
    }
    QCOMPARE(select->getGesture(), pdf::PDFAppEditContentSelectTool::Gesture::Move);
    QVERIFY(setup.enter(setup.child(setup.page(), Kind::FormUse, 0), 1));
    QCOMPARE(select->getGesture(), pdf::PDFAppEditContentSelectTool::Gesture::None);
    setup.sendMouse(QEvent::MouseMove, from + QPoint(40, 0), Qt::NoButton, Qt::LeftButton);
    setup.sendMouse(QEvent::MouseButtonRelease, from + QPoint(40, 0), Qt::LeftButton, Qt::NoButton);
    QCoreApplication::processEvents();
    QVERIFY(!undoStack->canUndo());
    QVERIFY2(isSame(pageBox(), QRectF(150.0, 150.0, 10.0, 10.0)), qPrintable(text(pageBox())));

    // Inside of the form: press on its square (the page box 60 50 40 40), move, leave the level, release
    const pdf::PDFContentNodeReference formSquare = setup.child(formR, Kind::Path, 0);
    const auto formBox = [&setup, formR, formSquare]() { return setup.session()->getContainer(formR)->getDrawnBoundingBox(formSquare.node); };
    const QPoint inside = setup.pixel(QPointF(80.0, 70.0));
    setup.sendMouse(QEvent::MouseButtonPress, inside, Qt::LeftButton, Qt::LeftButton);
    for (int i = 1; i <= 3; ++i)
    {
        setup.sendMouse(QEvent::MouseMove, inside + QPoint(10 * i, 0), Qt::NoButton, Qt::LeftButton);
    }
    QCOMPARE(select->getGesture(), pdf::PDFAppEditContentSelectTool::Gesture::Move);
    setup.context->requestLeaveIsolation(1);
    QVERIFY(setup.path().empty());
    QCOMPARE(select->getGesture(), pdf::PDFAppEditContentSelectTool::Gesture::None);
    setup.sendMouse(QEvent::MouseButtonRelease, inside + QPoint(30, 0), Qt::LeftButton, Qt::NoButton);
    QCoreApplication::processEvents();
    QVERIFY(!undoStack->canUndo());
    QVERIFY2(isSame(formBox(), QRectF(0.0, 0.0, 20.0, 20.0)), qPrintable(text(formBox())));
    QVERIFY2(isSame(pageBox(), QRectF(150.0, 150.0, 10.0, 10.0)), qPrintable(text(pageBox())));
}

void AppToolContentGroupsTest::sharedContentCard()
{
    // The card Shared content (the frame -form-xobject; coordinator's item 17; contract 8). /FmA: two uses on page 1
    // (loaded) and the owner page 2 (not loaded) - "at least 3" (contract 8: a lower bound); its pages 1 and 2, page 2
    // keeps the original. Make this use unique: one MakeFormUnique (one step of Undo); the copy has one use - no radio
    // buttons, the note of a read-only copy (owner 2026-12-05), Enter Group enters it. /FmU (one use): Enter Group only.
    ContentIsolationSetup setup(createIsolationDocument(), true);
    QVERIFY(setup.open());
    QVERIFY(setup.wait(setup.form(setup.page(), "FmA")));
    QVERIFY(setup.wait(setup.form(setup.page(), "FmU")));
    pdf::PDFAppEditContentCardStack* stack = new pdf::PDFAppEditContentCardStack(setup.context, nullptr);
    stack->resize(320, 900);
    stack->show();

    const pdf::PDFContentNodeReference useA = setup.child(setup.page(), Kind::FormUse, 0);
    setup.context->getSelection()->setNode(useA);
    const QString cardId = QString::fromLatin1(pdf::PDFAppEditContentCardIds::SHARED_CONTENT);
    QVERIFY(QTest::qWaitFor([stack, &cardId]() { return stack->getCard(cardId) != nullptr; }, ContentIsolationSetup::timeout()));
    QCOMPARE(stack->getCardIds().indexOf(cardId), stack->getCardIds().indexOf(QString::fromLatin1(pdf::PDFAppEditContentCardIds::SELECTION)) + 1);
    pdf::PDFAppEditContentCard* card = stack->getCard(cardId);
    QRadioButton* editAll = card->findChild<QRadioButton*>(QStringLiteral("editContentSharedEditAll"));
    QRadioButton* makeUnique = card->findChild<QRadioButton*>(QStringLiteral("editContentSharedMakeUnique"));
    pdf::PDFLabel* editAllNote = card->findChild<pdf::PDFLabel*>(QStringLiteral("editContentSharedEditAllNote"));
    pdf::PDFLabel* makeUniqueNote = card->findChild<pdf::PDFLabel*>(QStringLiteral("editContentSharedMakeUniqueNote"));
    pdf::PDFLabel* readOnlyNote = card->findChild<pdf::PDFLabel*>(QStringLiteral("editContentSharedReadOnlyNote"));
    QPushButton* enter = card->findChild<QPushButton*>(QStringLiteral("editContentSharedEnter"));
    QVERIFY(editAll && makeUnique && editAllNote && makeUniqueNote && readOnlyNote && enter);

    QVERIFY(QTest::qWaitFor([editAll]() { return editAll->text() == QStringLiteral("Edit all uses (at least 3)"); }, ContentIsolationSetup::timeout()));
    QVERIFY(editAll->isChecked() && !makeUnique->isChecked());
    QVERIFY(!editAll->isHidden() && !makeUnique->isHidden());
    QCOMPARE(makeUnique->text(), QStringLiteral("Make this use unique"));
    QCOMPARE(editAllNote->text(), QStringLiteral("Changes inside appear on pages 1 and 2."));
    QCOMPARE(makeUniqueNote->text(), QStringLiteral("This use gets its own copy; page 2 keeps the original."));
    QVERIFY(readOnlyNote->isHidden());
    QCOMPARE(enter->text(), QStringLiteral("Enter Group"));
    QVERIFY(makeUnique->isEnabled() && enter->isEnabled());

    // R20-7: an arrow key (also with Shift) on a radio button only moves the focus; no command is issued and "Edit all"
    // stays checked (Qt itself would click the neighbor of the checked button of an exclusive group)
    pdf::PDFContentUndoStack* undoStack = setup.session()->getUndoStack();
    stack->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(stack));
    editAll->setFocus(Qt::TabFocusReason);
    QVERIFY(editAll->hasFocus());
    for (const QKeyCombination key : { QKeyCombination(Qt::Key_Down), QKeyCombination(Qt::ShiftModifier, Qt::Key_Right), QKeyCombination(Qt::Key_Up), QKeyCombination(Qt::Key_Right) })
    {
        QTest::keyClick(QApplication::focusWidget(), key.key(), key.keyboardModifiers());
        QCoreApplication::processEvents();
        QCoreApplication::processEvents();
        QCOMPARE(undoStack->getCount(), size_t(0));
        QVERIFY(editAll->isChecked() && !makeUnique->isChecked());
    }
    QVERIFY(makeUnique->hasFocus());
    QTest::keyClick(makeUnique, Qt::Key_Up);
    QVERIFY(editAll->hasFocus());
    QTest::keyClick(editAll, Qt::Key_Down);
    QVERIFY(makeUnique->hasFocus());

    // Make this use unique by Space: one command, "Edit all" stays the state of the button group
    QTest::keyClick(makeUnique, Qt::Key_Space);
    QVERIFY(editAll->isChecked());
    QVERIFY(QTest::qWaitFor([undoStack]() { return undoStack->getCount() == 1; }, ContentIsolationSetup::timeout()));
    const pdf::PDFContentContainerKey copy = pdf::PDFContentContainerKey::createForm(setup.session()->getContainer(setup.page())->getNode(useA.node)->getData().xobject);
    QVERIFY(copy != setup.form(setup.page(), "FmA"));
    QVERIFY(setup.wait(copy));
    QVERIFY(QTest::qWaitFor([stack, &cardId, readOnlyNote]() { return stack->getCard(cardId) && !readOnlyNote->isHidden(); }, ContentIsolationSetup::timeout()));
    QVERIFY(editAll->isHidden() && makeUnique->isHidden() && editAllNote->isHidden() && makeUniqueNote->isHidden());
    QCOMPARE(readOnlyNote->text(), QStringLiteral("The form is new in this editing: its content can be changed after the changes are applied."));

    // Enter Group: the copy is entered (its content is shown, read-only)
    QVERIFY(enter->isEnabled());
    enter->click();
    QVERIFY(QTest::qWaitFor([&setup, copy]() { return setup.context->getContainerKey() == copy; }, ContentIsolationSetup::timeout()));
    setup.context->requestLeaveIsolation(1);

    // A form used once: no radio buttons, no note of a copy
    setup.context->getSelection()->setNode(setup.child(setup.page(), Kind::FormUse, 2));
    QVERIFY(QTest::qWaitFor([stack, &cardId]() { return stack->getCard(cardId) != nullptr; }, ContentIsolationSetup::timeout()));
    card = stack->getCard(cardId);
    QVERIFY(QTest::qWaitFor([card]() { return card->findChild<pdf::PDFLabel*>(QStringLiteral("editContentSharedReadOnlyNote"))->isHidden(); }, ContentIsolationSetup::timeout()));
    QVERIFY(card->findChild<QRadioButton*>(QStringLiteral("editContentSharedEditAll"))->isHidden());
    QVERIFY(card->findChild<QPushButton*>(QStringLiteral("editContentSharedEnter"))->isEnabled());

    // A path: no card
    setup.context->getSelection()->setNode(setup.child(setup.page(), Kind::Path, 0));
    QVERIFY(QTest::qWaitFor([stack, &cardId]() { return stack->getCard(cardId) == nullptr; }, ContentIsolationSetup::timeout()));
    pdf::PDFDeferredDeletion::retire(stack);
}

void AppToolContentGroupsTest::textsWithoutCount()
{
    // FX28 (L4): (1) the use of an empty form /FmE (no row in its content): the card Selection says "nothing inside", not
    // "0 objects inside"; (2) inside of the cell of the tiling pattern /PT, which draws the form /FmC twice: the card
    // Shared content offers "Edit all 2 uses", and no page shows the uses themselves (contract 8: a use in a pattern
    // cell has no page) - the note says "at every use", not "on pages ."
    using pdf::PDFObject;
    const pdf::PDFDocumentPointer document(new pdf::PDFDocument(Documents::createDocument("/FmE Do /Pattern cs /PT scn 0 0 30 30 re f", [](pdf::PDFDocumentBuilder* builder)
    {
        const auto addForm = [builder](const QByteArray& content)
        {
            return Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Form") },
                                                         { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) }, { "Resources", Documents::createDictionaryObject({ }) } }, content);
        };
        const PDFObject formC = addForm("0 0 2 2 re f");
        const PDFObject pattern = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("Pattern") },
                                                                        { "PatternType", PDFObject::createInteger(1) },
                                                                        { "PaintType", PDFObject::createInteger(1) },
                                                                        { "TilingType", PDFObject::createInteger(1) },
                                                                        { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                                        { "XStep", PDFObject::createInteger(10) },
                                                                        { "YStep", PDFObject::createInteger(10) },
                                                                        { "Resources", Documents::createDictionaryObject({ { "XObject", Documents::createDictionaryObject({ { "FmC", formC } }) } }) } },
                                                             "/FmC Do q 1 0 0 1 5 5 cm /FmC Do Q");
        pdf::PDFDictionaryBuilder resources;
        resources.addEntry(pdf::PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "FmE", addForm(QByteArray()) } }));
        resources.addEntry(pdf::PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject({ { "PT", pattern } }));
        return resources;
    })));

    ContentIsolationSetup setup(document, true);
    QVERIFY(setup.open());
    QVERIFY(setup.wait(setup.form(setup.page(), "FmE")));
    pdf::PDFAppEditContentCardStack* stack = new pdf::PDFAppEditContentCardStack(setup.context, nullptr);
    stack->resize(320, 900);
    stack->show();

    setup.context->getSelection()->setNode(setup.child(setup.page(), Kind::FormUse, 0));
    QVERIFY(QTest::qWaitFor([stack]() { return stack->getCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::SELECTION)) != nullptr; }, ContentIsolationSetup::timeout()));
    pdf::PDFLabel* subtitle = stack->getCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::SELECTION))->findChild<pdf::PDFLabel*>(QStringLiteral("editContentSelectionSubtitle"));
    QVERIFY(subtitle);
    QVERIFY2(QTest::qWaitFor([subtitle]() { return subtitle->text() == QStringLiteral("nothing inside · used on page 1"); }, ContentIsolationSetup::timeout()), qPrintable(subtitle->text()));

    // Into the cell, the first use of /FmC: with the owners of the document (the job of the service of the patterns) the
    // page of the pattern shows the uses - "on page 1"
    const QString cardId = QString::fromLatin1(pdf::PDFAppEditContentCardIds::SHARED_CONTENT);
    const auto enterCell = [](Context* context) -> pdf::PDFContentNodeReference
    {
        const pdf::PDFContentContainerPointer page = context->getContainer();
        const PDFObject pattern = page ? page->getResources().getObject(pdf::PDFContentResourceCategory::Pattern, "PT") : PDFObject();
        if (!pattern.isReference() || page->getRoot()->getChildren().empty())
        {
            return pdf::PDFContentNodeReference();
        }
        const pdf::PDFContentContainerKey cell = pdf::PDFContentContainerKey::createPatternCell(pattern.getReference());
        for (const pdf::PDFContentNodePointer& child : page->getRoot()->getChildren())
        {
            if (child->getKind() == Kind::Path)
            {
                context->getSelection()->setNode(pdf::PDFContentNodeReference{ page->getKey(), child->getId() });
                break;
            }
        }
        if (!context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::EDIT_PATTERN_CELL)) ||
            !QTest::qWaitFor([context, &cell]() { return context->getContainerKey() == cell && context->getContainer(); }, ContentIsolationSetup::timeout()))
        {
            return pdf::PDFContentNodeReference();
        }
        const pdf::PDFContentContainerPointer content = context->getContainer();
        const PDFObject form = content->getResources().getObject(pdf::PDFContentResourceCategory::XObject, "FmC");
        const pdf::PDFContentContainerKey formKey = form.isReference() ? pdf::PDFContentContainerKey::createForm(form.getReference()) : pdf::PDFContentContainerKey();
        if (!formKey.isValid() || !QTest::qWaitFor([context, &formKey]() { return context->getSession()->getContainer(formKey) != nullptr; }, ContentIsolationSetup::timeout()))
        {
            return pdf::PDFContentNodeReference();
        }
        for (const pdf::PDFContentNodePointer& child : content->getRoot()->getChildren())
        {
            if (child->getKind() == Kind::FormUse)
            {
                return pdf::PDFContentNodeReference{ cell, child->getId() };
            }
        }
        return pdf::PDFContentNodeReference();
    };
    const auto editAllNote = [&cardId](pdf::PDFAppEditContentCardStack* cards) -> QString
    {
        pdf::PDFAppEditContentCard* card = nullptr;
        QRadioButton* editAll = nullptr;
        if (!QTest::qWaitFor([&]() { card = cards->getCard(cardId); editAll = card ? card->findChild<QRadioButton*>(QStringLiteral("editContentSharedEditAll")) : nullptr;
                                     return editAll && !editAll->isHidden() && editAll->text().contains(QLatin1Char('2')); }, ContentIsolationSetup::timeout()))
        {
            return QStringLiteral("<no card Shared content with 2 uses: %1>").arg(editAll ? editAll->text() + (editAll->isHidden() ? QStringLiteral(" hidden") : QString()) : QStringLiteral("none"));
        }
        return card->findChild<pdf::PDFLabel*>(QStringLiteral("editContentSharedEditAllNote"))->text();
    };

    const pdf::PDFContentNodeReference use = enterCell(setup.context);
    QVERIFY(use.isValid());
    setup.context->getSelection()->setNode(use);
    QVERIFY(QTest::qWaitFor([&]() { return editAllNote(stack) == QStringLiteral("Changes inside appear on page 1."); }, ContentIsolationSetup::timeout()));
    pdf::PDFDeferredDeletion::retire(stack);

    // Without the owners (the service of the patterns replaced by a plain object: the uses of the loaded containers only,
    // contract 8) a use inside of the cell has no page
    Registry registry;
    pdf::PDFAppEditContentIsolation::registerParts(&registry);
    pdf::PDFAppEditContentGroupCards::registerParts(&registry);
    pdf::PDFAppEditContentCardStack::registerParts(&registry);
    QVERIFY(registry.addService(std::make_unique<ContentGroupsNoPatternsEntry>(), true));
    QPointer<Context> context = new Context(document, pdf::PDFCMSPointer(), &registry, nullptr);
    QSignalSpy loaded(context.data(), &Context::containerChanged);
    context->setPage(0);
    QVERIFY(context->getContainer() || loaded.wait(ContentIsolationSetup::timeout()));
    const pdf::PDFContentNodeReference cellUse = enterCell(context);
    QVERIFY(cellUse.isValid());
    context->getSelection()->setNode(cellUse);
    pdf::PDFAppEditContentCardStack* cellStack = new pdf::PDFAppEditContentCardStack(context, nullptr);
    cellStack->resize(320, 900);
    cellStack->show();
    QCOMPARE(editAllNote(cellStack), QStringLiteral("Changes inside appear at every use of the form."));
    pdf::PDFDeferredDeletion::retire(cellStack);
    pdf::PDFDeferredDeletion::retire(context.data());
    pdf::PDFDeferredDeletion::flush();
}

void AppToolContentGroupsTest::transparencyGroupRows()
{
    // The group rows of the card Transparency (the frame -transparency-group; contract 9): shown for the use of the
    // transparency group /FmG only (not for the plain form /FmP, not for a path); Isolated group sets /I true (one
    // command); Blending space is disabled while the group is not isolated and offers None and the device spaces;
    // DeviceCMYK sets /CS /DeviceCMYK; Isolated group unchecked: /I false and no /CS (the command), the combo disabled
    Registry registry;
    pdf::PDFAppEditContentCardStack::registerParts(&registry);
    pdf::PDFAppEditContentAppearanceCards::registerParts(&registry);
    pdf::PDFAppEditContentGroupCards::registerParts(&registry);
    QPointer<Context> context = new Context(createGroupDocument(), pdf::PDFCMSPointer(), &registry, nullptr);
    QSignalSpy loaded(context.data(), &Context::containerChanged);
    context->setPage(0);
    QVERIFY(context->getContainer() || loaded.wait(ContentIsolationSetup::timeout()));
    pdf::PDFAppEditContentCardStack* stack = new pdf::PDFAppEditContentCardStack(context, nullptr);
    stack->resize(320, 900);
    stack->show();

    std::vector<pdf::PDFContentNodeReference> uses;
    std::vector<pdf::PDFContentNodeReference> paths;
    for (const pdf::PDFContentNodePointer& node : context->getContainer()->getRoot()->getChildren())
    {
        (node->getKind() == Kind::FormUse ? uses : paths).push_back(pdf::PDFContentNodeReference{ context->getPageKey(), node->getId() });
    }
    QCOMPARE(uses.size(), size_t(2));

    context->getSelection()->setNode(uses[0]);
    const QString cardId = QString::fromLatin1(pdf::PDFAppEditContentCardIds::TRANSPARENCY);
    QVERIFY(QTest::qWaitFor([stack, &cardId]() { return stack->getCard(cardId) != nullptr; }, ContentIsolationSetup::timeout()));
    QWidget* rows = stack->getCard(cardId)->findChild<QWidget*>(QStringLiteral("editContentGroupRows"));
    QVERIFY(rows);
    QVERIFY(QTest::qWaitFor([rows]() { return !rows->isHidden(); }, ContentIsolationSetup::timeout()));
    QCheckBox* isolated = rows->findChild<QCheckBox*>(QStringLiteral("editContentGroupIsolated"));
    QCheckBox* knockout = rows->findChild<QCheckBox*>(QStringLiteral("editContentGroupKnockout"));
    QComboBox* space = rows->findChild<QComboBox*>(QStringLiteral("editContentGroupSpace"));
    QVERIFY(isolated && knockout && space);
    QCOMPARE(isolated->text(), QStringLiteral("Isolated group"));
    QCOMPARE(knockout->text(), QStringLiteral("Knockout group"));
    QCOMPARE(rows->findChild<pdf::PDFLabel*>(QStringLiteral("editContentGroupNote"))->text(),
             QStringLiteral("The editing view draws the group with simple opacity. Isolated, knockout and blend modes without a simple equivalent are exact only in Preview."));
    QVERIFY(!isolated->isChecked() && !knockout->isChecked());
    // FX26's request 2: the note of a single object is hidden while the group rows carry the note of frame 4
    QWidget* objectNote = stack->getCard(cardId)->findChild<QWidget*>(QStringLiteral("editContentTransparencyNote"));
    QVERIFY(objectNote && objectNote->isHidden());
    QVERIFY(!space->isEnabled());
    QCOMPARE(space->itemText(0), QStringLiteral("None"));
    QCOMPARE(space->currentIndex(), 0);
    const int cmyk = space->findText(QStringLiteral("DeviceCMYK"));
    QVERIFY(cmyk > 0);
    QVERIFY(space->findText(QStringLiteral("DeviceGray")) > 0 && space->findText(QStringLiteral("DeviceRGB")) > 0);

    const auto group = [&context, &uses]() { return pdf::PDFContentTransparencyGroups::getGroup(context->getSession(), uses[0].container, uses[0].node).value_or(pdf::PDFContentTransparencyGroup()); };
    isolated->click();
    QCOMPARE(context->getSession()->getUndoStack()->getCount(), size_t(1));
    QVERIFY(group().isIsolated && !group().isKnockout && !group().space);
    QVERIFY2(QTest::qWaitFor([space]() { return space->isEnabled(); }, ContentIsolationSetup::timeout()),
             qPrintable(QStringLiteral("isolated %1 %2, selection %3, changeable %4, editing %5").arg(isolated->isEnabled()).arg(isolated->isChecked())
                        .arg(context->getSelection()->getCount()).arg(context->getChangeableSelection().size()).arg(context->isEditingAllowed())));

    Q_EMIT space->activated(cmyk);
    QCOMPARE(context->getSession()->getUndoStack()->getCount(), size_t(2));
    QVERIFY(group().space && group().space->deviceSpace == QByteArray("DeviceCMYK"));
    QVERIFY(QTest::qWaitFor([space, cmyk]() { return space->currentIndex() == cmyk; }, ContentIsolationSetup::timeout()));

    knockout->click();
    QVERIFY(group().isKnockout && group().isIsolated);

    // Not isolated: the command removes /CS (11.6.6), the combo says None and is disabled
    isolated->click();
    QVERIFY(!group().isIsolated && !group().space);
    QVERIFY(QTest::qWaitFor([space]() { return !space->isEnabled() && space->currentIndex() == 0; }, ContentIsolationSetup::timeout()));

    // The plain form and a path: no group rows
    context->getSelection()->setNode(uses[1]);
    QVERIFY(QTest::qWaitFor([stack, &cardId]() { QWidget* row = stack->getCard(cardId) ? stack->getCard(cardId)->findChild<QWidget*>(QStringLiteral("editContentGroupRows")) : nullptr;
                                                 return row && row->isHidden(); }, ContentIsolationSetup::timeout()));
    context->getSelection()->setNode(paths[0]);
    QVERIFY(QTest::qWaitFor([stack, &cardId]() { QWidget* row = stack->getCard(cardId) ? stack->getCard(cardId)->findChild<QWidget*>(QStringLiteral("editContentGroupRows")) : nullptr;
                                                 return row && row->isHidden(); }, ContentIsolationSetup::timeout()));
    QWidget* pathNote = stack->getCard(cardId)->findChild<QWidget*>(QStringLiteral("editContentTransparencyNote"));
    QVERIFY(pathNote && !pathNote->isHidden());
    pdf::PDFDeferredDeletion::retire(stack);
    pdf::PDFDeferredDeletion::retire(context.data());
    pdf::PDFDeferredDeletion::flush();
}

void AppToolContentGroupsTest::transparencyGroupRowsRefused()
{
    // R20-5 (1): the group /FmM is isolated with /CS /DeviceRGB and is the /G of a luminosity soft mask. Unchecking
    // Isolated group is refused by SetTransparencyGroup (its space cannot go; contract 9): nothing changes in the
    // document (no step of Undo, the group stays isolated with DeviceRGB) and the rows show the document again -
    // Isolated checked, the combo enabled with DeviceRGB - not the state the user clicked.
    Registry registry;
    pdf::PDFAppEditContentCardStack::registerParts(&registry);
    pdf::PDFAppEditContentAppearanceCards::registerParts(&registry);
    pdf::PDFAppEditContentGroupCards::registerParts(&registry);
    QPointer<Context> context = new Context(createMaskGroupDocument(), pdf::PDFCMSPointer(), &registry, nullptr);
    QSignalSpy loaded(context.data(), &Context::containerChanged);
    context->setPage(0);
    QVERIFY(context->getContainer() || loaded.wait(ContentIsolationSetup::timeout()));
    pdf::PDFAppEditContentCardStack* stack = new pdf::PDFAppEditContentCardStack(context, nullptr);
    stack->resize(320, 900);
    stack->show();

    const pdf::PDFContentNodeReference use{ context->getPageKey(), context->getContainer()->getRoot()->getChildren().front()->getId() };
    context->getSelection()->setNode(use);
    const QString cardId = QString::fromLatin1(pdf::PDFAppEditContentCardIds::TRANSPARENCY);
    QVERIFY(QTest::qWaitFor([stack, &cardId]() { return stack->getCard(cardId) != nullptr; }, ContentIsolationSetup::timeout()));
    QWidget* rows = stack->getCard(cardId)->findChild<QWidget*>(QStringLiteral("editContentGroupRows"));
    QVERIFY(rows);
    QCheckBox* isolated = rows->findChild<QCheckBox*>(QStringLiteral("editContentGroupIsolated"));
    QComboBox* space = rows->findChild<QComboBox*>(QStringLiteral("editContentGroupSpace"));
    QVERIFY(isolated && space);
    QVERIFY(QTest::qWaitFor([isolated, space]() { return isolated->isChecked() && space->isEnabled() && space->currentText() == QStringLiteral("DeviceRGB"); }, ContentIsolationSetup::timeout()));

    isolated->click();
    QCOMPARE(context->getSession()->getUndoStack()->getCount(), size_t(0));
    const std::optional<pdf::PDFContentTransparencyGroup> group = pdf::PDFContentTransparencyGroups::getGroup(context->getSession(), use.container, use.node);
    QVERIFY(group && group->isIsolated && group->space && group->space->deviceSpace == QByteArray("DeviceRGB"));
    QVERIFY(QTest::qWaitFor([isolated, space]() { return isolated->isChecked() && space->isEnabled() && space->currentText() == QStringLiteral("DeviceRGB"); }, ContentIsolationSetup::timeout()));
    pdf::PDFDeferredDeletion::retire(stack);
    pdf::PDFDeferredDeletion::retire(context.data());
    pdf::PDFDeferredDeletion::flush();
}

void AppToolContentGroupsTest::makeTransparencyGroupAction()
{
    // The action MAKE_TRANSPARENCY_GROUP (contract 9; coordinator's item 19): "Make Transparency Group" in the context
    // menu after Make Clipping Group (GROUP_GROUPING, order 400), offered for a selection; one MakeTransparencyGroup of
    // the two adjacent squares - one step of Undo, the page then draws one use of a transparency group in their place
    Registry registry;
    pdf::PDFAppEditContentCardStack::registerParts(&registry);
    pdf::PDFAppEditContentGeometryCards::registerParts(&registry);
    pdf::PDFAppEditContentGroupCards::registerParts(&registry);
    QPointer<Context> context = new Context(createGroupDocument(), pdf::PDFCMSPointer(), &registry, nullptr);
    QSignalSpy loaded(context.data(), &Context::containerChanged);
    context->setPage(0);
    QVERIFY(context->getContainer() || loaded.wait(ContentIsolationSetup::timeout()));
    const pdf::PDFAppEditContentActionEntry* action = registry.findAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::MAKE_TRANSPARENCY_GROUP));
    QVERIFY(action);
    QCOMPARE(action->getTitle(context), QStringLiteral("Make Transparency Group"));
    QCOMPARE(action->getIconName(), QStringLiteral("transparency-group"));
    QCOMPARE(action->getPlacements().size(), size_t(1));
    QCOMPARE(action->getPlacements().front().menuId, QString::fromLatin1(pdf::PDFAppEditContentMenuIds::CONTEXT));
    QCOMPARE(action->getPlacements().front().group, pdf::PDFAppEditContentMenuIds::GROUP_GROUPING);
    QCOMPARE(action->getPlacements().front().order, 400);
    QVERIFY(!action->isVisible(context));

    std::vector<pdf::PDFContentNodeReference> paths;
    for (const pdf::PDFContentNodePointer& node : context->getContainer()->getRoot()->getChildren())
    {
        if (node->getKind() == Kind::Path)
        {
            paths.push_back(pdf::PDFContentNodeReference{ context->getPageKey(), node->getId() });
        }
    }
    QCOMPARE(paths.size(), size_t(2));
    context->getSelection()->setNodes(paths);
    QVERIFY(action->isVisible(context) && action->isEnabled(context));

    QVERIFY(pdf::PDFContentGroupCommands::createMakeTransparencyGroup(paths));

    // Contract 9: the action is also a button of the card Arrange, beside Group (P43b's request 1); its click triggers it
    pdf::PDFAppEditContentCardStack* stack = new pdf::PDFAppEditContentCardStack(context, nullptr);
    stack->resize(320, 900);
    stack->show();
    QVERIFY(QTest::qWaitFor([stack]() { return stack->findChild<QToolButton*>(QStringLiteral("editContentArrange_transparency-group")) != nullptr; }, ContentIsolationSetup::timeout()));
    QToolButton* button = stack->findChild<QToolButton*>(QStringLiteral("editContentArrange_transparency-group"));
    QCOMPARE(button->toolTip(), QStringLiteral("Make Transparency Group"));
    QVERIFY(QTest::qWaitFor([button]() { return button->isEnabled(); }, ContentIsolationSetup::timeout()));
    button->click();
    QVERIFY(QTest::qWaitFor([&context]() { return context->getSession()->getUndoStack()->getCount() == 1; }, ContentIsolationSetup::timeout()));
    pdf::PDFDeferredDeletion::retire(stack);
    int groups = 0;
    int squares = 0;
    for (const pdf::PDFContentNodePointer& node : context->getContainer()->getRoot()->getChildren())
    {
        groups += node->getKind() == Kind::FormUse && pdf::PDFContentTransparencyGroups::isGroup(context->getSession(), context->getPageKey(), node->getId()) ? 1 : 0;
        squares += node->getKind() == Kind::Path ? 1 : 0;
    }
    QCOMPARE(groups, 2);
    QCOMPARE(squares, 0);
    pdf::PDFDeferredDeletion::retire(context.data());
    pdf::PDFDeferredDeletion::flush();
}

void AppToolContentGroupsTest::tilingPatternCard()
{
    // The cards Tiling pattern and Actions (the frame -tiling-pattern; coordinator's items 5, 26; contract 11): the path
    // filled with the colored pattern /P3 (/BBox 0 0 10 10, /XStep 10, /YStep 10) - Cell "10 × 10 pt", Step "10 × 10
    // pt", Paint "Colored", Used by "1 object" (the one path of the one page, exact when the owners have arrived), no
    // base color; Edit Pattern Cell enters the cell. The other path given the uncolored /P1 by SetPatternFill (its base
    // is its plain color "0 g", contract 11): Paint "Uncolored", Base color "0". The card stands between Fill and stroke
    // and Transparency (Fill and stroke is not registered here: right after Selection).
    ContentIsolationSetup setup(createDocument(), true);
    QVERIFY(setup.open());
    pdf::PDFAppEditContentCardStack* stack = new pdf::PDFAppEditContentCardStack(setup.context, nullptr);
    stack->resize(320, 900);
    stack->show();

    const pdf::PDFContentNodeReference colored = setup.child(setup.page(), Kind::Path, 0);
    const pdf::PDFContentNodeReference plain = setup.child(setup.page(), Kind::Path, 1);
    setup.context->getSelection()->setNode(colored);
    const QString cardId = QString::fromLatin1(pdf::PDFAppEditContentCardIds::TILING_PATTERN);
    QVERIFY(QTest::qWaitFor([stack, &cardId]() { return stack->getCard(cardId) != nullptr; }, ContentIsolationSetup::timeout()));
    pdf::PDFAppEditContentCard* card = stack->getCard(cardId);
    const auto label = [&card](const char* name) { return card->findChild<pdf::PDFLabel*>(QLatin1String(name)); };
    QVERIFY(label("editContentTilingCell") && label("editContentTilingStep") && label("editContentTilingPaint") && label("editContentTilingUsedBy") && label("editContentTilingBase"));
    QCOMPARE(label("editContentTilingCell")->text(), QStringLiteral("10 × 10 pt"));
    QCOMPARE(label("editContentTilingStep")->text(), QStringLiteral("10 × 10 pt"));
    QCOMPARE(label("editContentTilingPaint")->text(), QStringLiteral("Colored"));

    // R21-15 (control review R24): the "Key value row" of the frame - 28 px, the key Regular 12 text/tertiary 120 px, the
    // value Medium 12 at the trailing edge, gap 12
    for (const char* name : { "editContentTilingCell", "editContentTilingStep", "editContentTilingPaint", "editContentTilingUsedBy" })
    {
        const pdf::PDFLabel* value = label(name);
        const QWidget* row = value->parentWidget();
        QVERIFY2(row->minimumHeight() == 28, name);
        QVERIFY(row->layout() && row->layout()->spacing() == 12);
        const pdf::PDFLabel* key = qobject_cast<const pdf::PDFLabel*>(row->layout()->itemAt(0)->widget());
        QVERIFY2(key && key != value && key->minimumWidth() == 120 && key->maximumWidth() == 120, name);
        QCOMPARE(key->font().pixelSize(), 12);
        QCOMPARE(key->font().weight(), QFont::Normal);
        QCOMPARE(value->font().pixelSize(), 12);
        QCOMPARE(value->font().weight(), QFont::Medium);
        QVERIFY(value->alignment().testFlag(Qt::AlignRight));
    }
    QVERIFY(QTest::qWaitFor([&label]() { return label("editContentTilingUsedBy")->text() == QStringLiteral("1 object"); }, ContentIsolationSetup::timeout()));
    QVERIFY(label("editContentTilingBase")->parentWidget()->isHidden() || label("editContentTilingBase")->isHidden());
    QCOMPARE(label("editContentTilingNote")->text(), QStringLiteral("The cell is edited like a group. Every object filled with this pattern changes with it."));
    QVERIFY(label("editContentTilingReadOnlyNote")->isHidden());
    QCOMPARE(card->getSections().size(), size_t(2));

    QPushButton* edit = card->findChild<QPushButton*>(QStringLiteral("editContentTilingEdit"));
    QVERIFY(edit && edit->isEnabled());
    QCOMPARE(edit->text(), QStringLiteral("Edit Pattern Cell"));
    edit->click();
    QVERIFY(QTest::qWaitFor([&setup]() { return setup.context->getContainerKey() == setup.cell("P3"); }, ContentIsolationSetup::timeout()));
    setup.context->requestLeaveIsolation(1);

    // The uncolored pattern
    QVERIFY(setup.context->execute(pdf::PDFContentGroupCommands::createSetPatternFill({ plain }, false, setup.cell("P1").reference, std::nullopt)));
    setup.context->getSelection()->setNode(plain);
    QVERIFY(QTest::qWaitFor([stack, &cardId]() { return stack->getCard(cardId) != nullptr; }, ContentIsolationSetup::timeout()));
    card = stack->getCard(cardId);
    QVERIFY(QTest::qWaitFor([&label]() { return label("editContentTilingPaint")->text() == QStringLiteral("Uncolored"); }, ContentIsolationSetup::timeout()));
    QCOMPARE(label("editContentTilingBase")->text(), QStringLiteral("0"));
    QVERIFY(!label("editContentTilingBase")->parentWidget()->isHidden());

    // The image: no card
    setup.context->getSelection()->setNode(setup.child(setup.page(), Kind::Image, 0));
    QVERIFY(QTest::qWaitFor([stack, &cardId]() { return stack->getCard(cardId) == nullptr; }, ContentIsolationSetup::timeout()));
    pdf::PDFDeferredDeletion::retire(stack);
}

void AppToolContentGroupsTest::ownersJobOneAtATime()
{
    // R20-18 (control review R24): the owners of the document are collected by ONE job at a time. Two renames of the
    // layer "A" without a turn of the event loop between them (each replaces the dictionary of the group: a new table of
    // the replaced objects): the first starts a job, the second cancels it and waits for its end - one watcher of a job,
    // never two side by side; when the event loop turns, the canceled job ends, the job of the newest table runs and
    // ends: no watcher is left.
    pdf::PDFObjectReference layer;
    ContentIsolationSetup setup(createLayerDocument(&layer));
    QVERIFY(setup.open());
    setup.session()->requestLayers();
    QVERIFY(QTest::qWaitFor([&setup]() { return setup.session()->getLayers() != nullptr; }, ContentIsolationSetup::timeout()));
    QObject* service = setup.context->getService(QString::fromLatin1(pdf::PDFAppEditContentServiceIds::PATTERNS));
    QVERIFY(service);
    const auto watchers = [service]() { return service->findChildren<QFutureWatcherBase*>(Qt::FindDirectChildrenOnly).size(); };
    QVERIFY(QTest::qWaitFor([&watchers]() { return watchers() == 0; }, ContentIsolationSetup::timeout()));

    const quint64 revision = setup.session()->getReplacedObjectsRevision();
    QVERIFY(setup.context->execute(pdf::PDFContentLayerCommands::createRenameLayer(layer, QStringLiteral("B"))));
    const quint64 first = setup.session()->getReplacedObjectsRevision();
    QVERIFY(first != revision);
    QCOMPARE(watchers(), qsizetype(1));
    QVERIFY(setup.context->execute(pdf::PDFContentLayerCommands::createRenameLayer(layer, QStringLiteral("C"))));
    QVERIFY(setup.session()->getReplacedObjectsRevision() != first);
    QCOMPARE(watchers(), qsizetype(1));

    QVERIFY(QTest::qWaitFor([&watchers]() { return watchers() == 0; }, ContentIsolationSetup::timeout()));
}

void AppToolContentGroupsTest::positionCardInsideForm()
{
    // Decision 9 of the last fixes (the frame -isolation: "In the form: X 26.2 · Y 3.3 · W 322.6 · H 106.1 pt"): inside
    // of /FmA (/Matrix: a move by 20, 30) the card Position and size measures in the space of the form - the blue
    // rectangle 40 5 20 10 of the form (60 35 on the page): "In the form: X 40 · Y 5 · W 20 · H 10 pt", the field X
    // 40; X 50 entered moves it by 10 in the form (ONE command): the form box 50 5 20 10. On the page the same card
    // measures the page: the use of /FmA at its box 20 30 100 50 of the page.
    Registry registry;
    pdf::PDFAppEditContentTools::registerParts(&registry);
    pdf::PDFAppEditContentItems::registerParts(&registry);
    pdf::PDFAppEditContentIsolation::registerParts(&registry);
    pdf::PDFAppEditContentCardStack::registerParts(&registry);
    pdf::PDFAppEditContentGeometryCards::registerParts(&registry);
    QPointer<Context> context = new Context(createIsolationDocument(), pdf::PDFCMSPointer(), &registry, nullptr);
    QSignalSpy loaded(context.data(), &Context::containerChanged);
    context->setPage(0);
    QVERIFY(context->getContainer() || loaded.wait(ContentIsolationSetup::timeout()));
    QPointer<pdf::PDFAppEditContentCardStack> stack = new pdf::PDFAppEditContentCardStack(context, nullptr);
    stack->resize(320, 900);
    stack->show();
    const QString cardId = QString::fromLatin1(pdf::PDFAppEditContentCardIds::POSITION_AND_SIZE);
    const auto summary = [&stack, &cardId]()
    {
        pdf::PDFAppEditContentCard* card = stack->getCard(cardId);
        return card ? card->getSections().front()->getSummaryText() : QString();
    };

    pdf::PDFContentNodeReference use;
    for (const pdf::PDFContentNodePointer& node : context->getContainer()->getRoot()->getChildren())
    {
        use = !use.isValid() && node->getKind() == Kind::FormUse ? pdf::PDFContentNodeReference{ context->getPageKey(), node->getId() } : use;
    }
    QVERIFY(use.isValid());
    context->getSelection()->setNode(use);
    QVERIFY2(QTest::qWaitFor([&summary]() { return summary() == QStringLiteral("X 20 · Y 30 · W 100 · H 50 pt"); }, ContentIsolationSetup::timeout()), qPrintable(summary()));

    context->requestIsolation(use);
    QVERIFY(QTest::qWaitFor([&context]() { return context->getIsolationPath().size() == 1; }, ContentIsolationSetup::timeout()));
    const pdf::PDFContentContainerKey formA = context->getContainerKey();
    QCOMPARE(formA.kind, pdf::PDFContentContainerKey::Kind::Form);
    pdf::PDFContentNodeReference blue;
    for (const pdf::PDFContentNodePointer& node : context->getContainer()->getRoot()->getChildren())
    {
        blue = !blue.isValid() && node->getKind() == Kind::Path ? pdf::PDFContentNodeReference{ formA, node->getId() } : blue;
    }
    QVERIFY(blue.isValid());
    context->getSelection()->setNode(blue);
    QVERIFY2(QTest::qWaitFor([&summary]() { return summary() == QStringLiteral("In the form: X 40 · Y 5 · W 20 · H 10 pt"); }, ContentIsolationSetup::timeout()), qPrintable(summary()));
    pdf::PDFDoubleSpinBox* x = stack->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("editContentX"));
    QVERIFY(x);
    QCOMPARE(x->value(), 40.0);

    Q_EMIT x->valueEntered(50.0);
    QVERIFY(QTest::qWaitFor([&context]() { return context->getSession()->getUndoStack()->getCount() == 1; }, ContentIsolationSetup::timeout()));
    QCOMPARE(context->getSession()->getContainer(formA)->getDrawnBoundingBox(blue.node), QRectF(50.0, 5.0, 20.0, 10.0));
    QVERIFY2(QTest::qWaitFor([&summary]() { return summary() == QStringLiteral("In the form: X 50 · Y 5 · W 20 · H 10 pt"); }, ContentIsolationSetup::timeout()), qPrintable(summary()));

    pdf::PDFDeferredDeletion::retire(stack.data());
    pdf::PDFDeferredDeletion::retire(context.data());
    pdf::PDFDeferredDeletion::flush();
}

void AppToolContentGroupsTest::paintRowsInsideUncoloredCell()
{
    // FX26's request 1 (decision 3 of the fix wave): inside of the cell of the uncolored /PU (/PaintType 2: a color has
    // no effect there, ISO 32000-2, 8.7.3.3) the card Fill and stroke of the square of the cell keeps the check box of
    // the fill and shows no color space, no swatches, no values - the note says why. On the page the same rows are
    // shown.
    Registry registry;
    pdf::PDFAppEditContentTools::registerParts(&registry);
    pdf::PDFAppEditContentItems::registerParts(&registry);
    pdf::PDFAppEditContentIsolation::registerParts(&registry);
    pdf::PDFAppEditContentGroupCards::registerParts(&registry);
    pdf::PDFAppEditContentCardStack::registerParts(&registry);
    pdf::PDFAppEditContentAppearanceCards::registerParts(&registry);
    // A square filled with the uncolored /PU (its cell: a square 0 0 6 6 without a color), a red square
    using pdf::PDFObject;
    pdf::PDFDocumentPointer document(new pdf::PDFDocument(Documents::createDocument("/Pattern cs /PU scn 0 0 50 50 re f 1 0 0 rg 60 0 20 20 re f", [](pdf::PDFDocumentBuilder* builder)
    {
        const PDFObject cell = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("Pattern") },
                                                                     { "PatternType", PDFObject::createInteger(1) },
                                                                     { "PaintType", PDFObject::createInteger(2) },
                                                                     { "TilingType", PDFObject::createInteger(1) },
                                                                     { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                                     { "XStep", PDFObject::createInteger(10) },
                                                                     { "YStep", PDFObject::createInteger(10) },
                                                                     { "Resources", Documents::createDictionaryObject({ }) } }, "0 0 6 6 re f");
        pdf::PDFDictionaryBuilder resources;
        resources.addEntry(pdf::PDFInplaceOrMemoryString("Pattern"), Documents::createDictionaryObject({ { "PU", cell } }));
        return resources;
    })));
    QPointer<Context> context = new Context(document, pdf::PDFCMSPointer(), &registry, nullptr);
    QSignalSpy loaded(context.data(), &Context::containerChanged);
    context->setPage(0);
    QVERIFY(context->getContainer() || loaded.wait(ContentIsolationSetup::timeout()));
    QPointer<pdf::PDFAppEditContentCardStack> stack = new pdf::PDFAppEditContentCardStack(context, nullptr);
    stack->resize(320, 900);
    stack->show();

    std::vector<pdf::PDFContentNodeReference> paths;
    for (const pdf::PDFContentNodePointer& node : context->getContainer()->getRoot()->getChildren())
    {
        if (node->getKind() == Kind::Path)
        {
            paths.push_back(pdf::PDFContentNodeReference{ context->getPageKey(), node->getId() });
        }
    }
    QCOMPARE(paths.size(), size_t(2));

    // On the page: the rows are there (the red square)
    context->getSelection()->setNode(paths[1]);
    const auto find = [&stack](const char* name) { return stack->findChild<QWidget*>(QLatin1String(name)); };
    QVERIFY(QTest::qWaitFor([&find, &stack]() { return find("editContentFillSpace") && find("editContentFillSpace")->isVisibleTo(stack); }, ContentIsolationSetup::timeout()));
    QVERIFY(find("editContentFillSwatches")->isVisibleTo(stack));

    // Inside of the cell
    context->requestIsolation(paths[0]);
    QVERIFY(QTest::qWaitFor([&context]() { return context->getContainerKey().kind == pdf::PDFContentContainerKey::Kind::PatternCell; }, ContentIsolationSetup::timeout()));
    QVERIFY(context->getContainer()->isColorIgnored());
    pdf::PDFContentNodeReference square;
    for (const pdf::PDFContentNodePointer& node : context->getContainer()->getRoot()->getChildren())
    {
        square = !square.isValid() && node->getKind() == Kind::Path ? pdf::PDFContentNodeReference{ context->getContainerKey(), node->getId() } : square;
    }
    QVERIFY(square.isValid());
    context->getSelection()->setNode(square);
    const QString note = QStringLiteral("The cell of an uncolored pattern takes its color from the object that uses it; a color cannot be set inside of it.");
    QVERIFY(QTest::qWaitFor([&stack, &note]() { const pdf::PDFLabel* label = stack->findChild<pdf::PDFLabel*>(QStringLiteral("editContentFillAndStrokeNote"));
                                                return label && label->text() == note; }, ContentIsolationSetup::timeout()));
    QVERIFY(find("editContentFillCheck")->isVisibleTo(stack));
    QVERIFY(!find("editContentFillSpace")->isVisibleTo(stack));
    QVERIFY(!find("editContentFillSwatches")->isVisibleTo(stack));
    QVERIFY(!find("editContentFillValue0")->isVisibleTo(stack));
    QVERIFY(!find("editContentStrokeSpace")->isVisibleTo(stack));

    pdf::PDFDeferredDeletion::retire(stack.data());
    pdf::PDFDeferredDeletion::retire(context.data());
    pdf::PDFDeferredDeletion::flush();
}

QTEST_MAIN(AppToolContentGroupsTest)

#include "tst_apptoolcontentgroupstest.moc"
