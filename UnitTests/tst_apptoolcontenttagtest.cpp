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

// Edit Content, stage E5 (the cards of the tags and the reading order on the canvas): the cards Tag, Artifact, Actions,
// the group Table, the row Tag of the card Layer and tag, the actions Tag as, Mark as Artifact, Remove Tag, Select on
// Page (pdfappeditcontentcards_tag.*), the numbers of the reading order, their card and their drag
// (pdfappeditcontentreadingorder.*). The rows are the ones the heads of the two headers name (contracts 9 and 10).
//
// The documents are built here: one page [0 0 200 200] with filled rectangles in marked-content sequences and a
// structure tree given element by element (ISO 32000-2, 14.7.2, 14.7.5: /K of an element holds MCIDs of the page and
// child elements; /ParentTree maps (key 0, MCID) to the element). Expected values come from these documents and from
// the frames (pe5_figma_texts.md), never from a run.
//
// The core writes the classification of the content, the queries of the table and the commands; a row, which needs
// one, first probes the function on the document of the row and fails with its name when the core answers nothing.

#include "appdocumentfixture.h"
#include "applocaleguard.h"
#include "contenttestdocuments.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcards_layer.h"
#include "pdfappeditcontentcards_tag.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentitems.h"
#include "pdfappeditcontentmenus.h"
#include "pdfappeditcontentpanels_layers.h"
#include "pdfappeditcontentreadingorder.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontentview.h"
#include "pdfapplocale.h"

#include "pdfcomponentsections.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfthemecolors.h"
#include "pdfthememanager.h"

#include "pdfcontentcommands_structure.h"
#include "pdfcontentdocumentwriter.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentstructuretypes.h"
#include "pdfcontenttagging.h"
#include "pdfcontentundostack.h"
#include "pdfdocumentbuilder.h"

#include <QAction>
#include <QCheckBox>
#include <QApplication>
#include <QImage>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QSignalSpy>
#include <QVBoxLayout>
#include <QtTest>

#include <map>
#include <memory>
#include <set>

using namespace pdf;
using Documents = pdftest::ContentTestDocuments;
using ElementId = PDFContentStructureElementId;

#define TAG_TEST_REQUIRE(condition, function) \
    if (!(condition)) \
    { \
        QFAIL("the core does not answer: " function); \
    }

/// One element of a test structure tree
struct TagTestElement
{
    QByteArray type;
    int parent = -1;                ///< The index of the parent element; -1 = the root
    std::vector<int> kids;          ///< >= 0: an MCID of the page; < 0: the element -(kid + 1)
    QString title;
    QString alt;
    QString actual;
    QString lang;
    QByteArray id;
    PDFObject attributes;           ///< /A (null: none)
    QByteArray altBytes;            ///< /Alt as the bytes of a text string (7.9.2.2: UTF-16BE with its byte order mark); wins over alt
};

/// The documents of the tests
class TagTestDocument
{
public:
    TagTestDocument() = delete;

    /// The kid of an element, which is the element of the index
    static int child(int index) { return -(index + 1); }

    /// One page with the content, its fonts /F1 (Helvetica) and /F2 (a Type 0 font of the vertical writing mode,
    /// Documents::addType0VerticalFontObject: the codes <0041> A, <0042> B) and (with \p hasForm) the form /Fm1 (a blue
    /// square 5 5 20 20, /BBox [0 0 50 50]); the structure tree of the elements (none: no /StructTreeRoot),
    /// /StructParents 0 of the page, /ParentTree [0 [the owner of each MCID]], /RoleMap of \p roleMap
    static PDFDocumentPointer create(const QByteArray& content, const std::vector<TagTestElement>& elements,
                                     const Documents::DictionaryEntries& roleMap = Documents::DictionaryEntries(), bool hasForm = false)
    {
        return PDFDocumentPointer(new PDFDocument(Documents::createDocumentFromObjects(
            [&content](PDFDocumentBuilder* builder) { return Documents::addStreamObject(builder, Documents::DictionaryEntries(), content); },
            [hasForm](PDFDocumentBuilder* builder)
            {
                PDFDictionaryBuilder resources;
                resources.addEntry(PDFInplaceOrMemoryString("Font"), Documents::createDictionaryObject({ { "F1", Documents::addStandardFontObject(builder, "Helvetica") },
                                                                                                         { "F2", Documents::addType0VerticalFontObject(builder) } }));
                if (hasForm)
                {
                    const PDFObject form = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") },
                                                                                 { "Subtype", PDFObject::createName("Form") },
                                                                                 { "BBox", Documents::createIntegerArrayObject({ 0, 0, 50, 50 }) } },
                                                                      QByteArray("0 0 1 rg 5 5 20 20 re f"));
                    resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Fm1", form } }));
                }
                return resources;
            },
            [&elements, &roleMap](PDFDocumentBuilder* builder, PDFObjectReference pageReference)
            {
                if (elements.empty())
                {
                    return;
                }

                const PDFObject page = PDFObject::createReference(pageReference);
                const PDFObject root = PDFObject::createReference(builder->addObject(PDFObject()));
                std::vector<PDFObject> references;
                for (size_t i = 0; i < elements.size(); ++i)
                {
                    references.push_back(PDFObject::createReference(builder->addObject(PDFObject())));
                }

                std::vector<PDFObject> rootKids;
                std::map<int, PDFObject> owners;
                for (size_t i = 0; i < elements.size(); ++i)
                {
                    const TagTestElement& element = elements[i];
                    std::vector<PDFObject> kids;
                    for (const int kid : element.kids)
                    {
                        if (kid >= 0)
                        {
                            kids.push_back(PDFObject::createInteger(kid));
                            owners[kid] = references[i];
                        }
                        else
                        {
                            kids.push_back(references[size_t(-kid - 1)]);
                        }
                    }
                    if (element.parent < 0)
                    {
                        rootKids.push_back(references[i]);
                    }

                    Documents::DictionaryEntries entries = { { "Type", PDFObject::createName("StructElem") },
                                                             { "S", PDFObject::createName(element.type) },
                                                             { "P", element.parent < 0 ? root : references[size_t(element.parent)] },
                                                             { "Pg", page },
                                                             { "K", Documents::createArrayObject(std::move(kids)) } };
                    const std::pair<const char*, const QString*> texts[] = { { "T", &element.title }, { "Alt", &element.alt }, { "ActualText", &element.actual }, { "Lang", &element.lang } };
                    for (const auto& [key, text] : texts)
                    {
                        if (!text->isEmpty() && !(qstrcmp(key, "Alt") == 0 && !element.altBytes.isEmpty()))
                        {
                            entries.emplace_back(key, PDFObject::createString(text->toLatin1()));
                        }
                    }
                    if (!element.altBytes.isEmpty())
                    {
                        entries.emplace_back("Alt", PDFObject::createString(element.altBytes));
                    }
                    if (!element.id.isEmpty())
                    {
                        entries.emplace_back("ID", PDFObject::createString(element.id));
                    }
                    if (!element.attributes.isNull())
                    {
                        entries.emplace_back("A", element.attributes);
                    }
                    builder->setObject(references[i].getReference(), Documents::createDictionaryObject(std::move(entries)));
                }

                // /ParentTree: the key 0 of the page, the array indexed by the MCID (null for an MCID nobody owns)
                std::vector<PDFObject> pageArray;
                const int largest = owners.empty() ? -1 : owners.rbegin()->first;
                for (int mcid = 0; mcid <= largest; ++mcid)
                {
                    pageArray.push_back(owners.count(mcid) ? owners[mcid] : PDFObject::createNull());
                }
                const PDFObject parentTree = Documents::addObject(builder, Documents::createDictionaryObject({ { "Nums", Documents::createArrayObject({ PDFObject::createInteger(0), Documents::createArrayObject(std::move(pageArray)) }) } }));
                Documents::DictionaryEntries rootEntries = { { "Type", PDFObject::createName("StructTreeRoot") },
                                                             { "K", Documents::createArrayObject(std::move(rootKids)) },
                                                             { "ParentTree", parentTree },
                                                             { "ParentTreeNextKey", PDFObject::createInteger(1) } };
                if (!roleMap.empty())
                {
                    rootEntries.emplace_back("RoleMap", Documents::createDictionaryObject(roleMap));
                }
                builder->setObject(root.getReference(), Documents::createDictionaryObject(std::move(rootEntries)));
                builder->mergeTo(pageReference, Documents::createDictionaryObject({ { "StructParents", PDFObject::createInteger(0) } }));
                builder->mergeTo(builder->getCatalogReference(), Documents::createDictionaryObject({ { "MarkInfo", Documents::createDictionaryObject({ { "Marked", PDFObject::createBool(true) } }) },
                                                                                                    { "StructTreeRoot", root } }));
            })));
    }

    /// A sequence of a tag around a filled rectangle
    static QByteArray sequence(const char* tag, int mcid, int x, int y, int width, int height)
    {
        return QByteArray("/%1 << /MCID %2 >> BDC %3 %4 %5 %6 re f EMC\n").replace("%1", tag).replace("%2", QByteArray::number(mcid)).replace("%3", QByteArray::number(x))
            .replace("%4", QByteArray::number(y)).replace("%5", QByteArray::number(width)).replace("%6", QByteArray::number(height));
    }

    /// An element of a type with its title and kids
    static TagTestElement element(const char* type, const char* title, int parent, std::vector<int> kids)
    {
        TagTestElement element;
        element.type = type;
        element.title = QString::fromLatin1(title);
        element.parent = parent;
        element.kids = std::move(kids);
        return element;
    }

    /// An attribute object of a table /A << /O /Table ... >>
    static PDFObject tableAttributes(Documents::DictionaryEntries entries)
    {
        entries.insert(entries.begin(), { "O", PDFObject::createName("Table") });
        return Documents::createDictionaryObject(std::move(entries));
    }
};

/// A context of the test registry (the tool Select, the items, the cards of this package, the menus; the layers on
/// request), its card stack and, on request, a canvas in a window
class TagTestSetup
{
public:
    explicit TagTestSetup(PDFDocumentPointer document, bool hasCanvas = false, bool hasLayers = false) :
        m_hasLayers(hasLayers)
    {
        PDFAppEditContentTools::registerParts(&registry);
        PDFAppEditContentItems::registerParts(&registry);
        PDFAppEditContentCardStack::registerParts(&registry);
        PDFAppEditContentMenus::registerParts(&registry);
        if (hasLayers)
        {
            PDFAppEditContentLayersPanel::registerParts(&registry);
            PDFAppEditContentLayerCards::registerParts(&registry);
        }
        PDFAppEditContentTagCards::registerParts(&registry);
        PDFAppEditContentReadingOrder::registerParts(&registry);
        context = new PDFAppEditContentContext(std::move(document), PDFCMSPointer(), &registry, nullptr);
        if (hasCanvas)
        {
            window = new QWidget();
            QVBoxLayout* layout = new QVBoxLayout(window);
            canvas = new PDFAppEditContentCanvas(context, window);
            layout->addWidget(canvas, 1);
            window->resize(600, 600);
            window->show();
            m_isExposed = QTest::qWaitForWindowExposed(window);
        }
    }

    ~TagTestSetup()
    {
        for (QWidget* widget : { static_cast<QWidget*>(stack.data()), window.data() })
        {
            if (widget)
            {
                PDFDeferredDeletion::retire(widget);
            }
        }
        if (context)
        {
            PDFDeferredDeletion::retire(context.data());
        }
        PDFDeferredDeletion::flush();
    }

    static int timeout(int milliseconds) { return int(milliseconds * pdftest::AppDocumentFixture::getTimeoutFactor()); }

    /// Shows the page 0, reads the structure model, creates the stack (and sets the zoom of the canvas to one pixel
    /// per point)
    bool open()
    {
        QSignalSpy loaded(context.data(), &PDFAppEditContentContext::containerChanged);
        context->setPage(0);
        if (!m_isExposed || (!context->getContainer() && !loaded.wait(timeout(15000))))
        {
            return false;
        }
        if (!context->getSession()->loadStructure(nullptr))
        {
            return false;
        }
        if (m_hasLayers && !context->getSession()->getLayers())
        {
            QSignalSpy layers(context->getSession(), &PDFContentEditSession::layersLoaded);
            if (!layers.wait(timeout(15000)))
            {
                return false;
            }
        }
        stack = new PDFAppEditContentCardStack(context, nullptr);
        stack->resize(320, 1400);
        stack->show();
        if (canvas)
        {
            setZoom(1.0);
        }
        settle();
        return context->getContainer() != nullptr;
    }

    void setZoom(qreal pixelsPerPoint)
    {
        PDFAppEditContentView* view = canvas->getView();
        view->setZoom(pixelsPerPoint * 72.0 / view->logicalDpiX());
        view->centerOn(QPointF(100.0, 100.0));
        settle();
    }

    void settle()
    {
        for (int i = 0; i < 20; ++i)
        {
            QCoreApplication::processEvents();
        }
    }

    PDFContentEditSession* session() const { return context->getSession(); }
    PDFContentStructureModelPointer model() const { return session()->getStructure(); }
    PDFAppEditContentReadingOrderService* order() const { return PDFAppEditContentReadingOrderService::find(context.data()); }
    PDFAppEditContentTagService* service() const { return PDFAppEditContentTagService::find(context.data()); }
    size_t undoCount() const { return session()->getUndoStack()->getCount(); }
    QStringList cards() const { return stack->getCardIds(); }
    PDFAppEditContentView* view() const { return canvas ? canvas->getView() : nullptr; }

    /// The element of the title (/T of the document); -1 = none
    ElementId element(const QString& title) const
    {
        const PDFContentStructureModelPointer structure = model();
        for (const PDFContentStructureElement& element : structure ? structure->getElements() : std::vector<PDFContentStructureElement>())
        {
            if (element.title && *element.title == title && !element.isRemoved)
            {
                return element.id;
            }
        }
        return -1;
    }

    const PDFContentStructureElement* get(ElementId id) const { return model() ? model()->getElement(id) : nullptr; }

    /// The paths of the page in the order of the content
    std::vector<PDFContentNodeReference> paths() const { return Documents::findNodeReferences(context->getContainer(), PDFContentNodeKind::Path); }

    void selectElements(std::vector<ElementId> elements)
    {
        context->setStructureSelection(PDFAppEditContentStructureSelection::createElements(std::move(elements)));
        settle();
    }

    template<typename T>
    T* find(const QString& name) const
    {
        return stack->findChild<T*>(name);
    }

    QLineEdit* field(const char* name) const { return find<QLineEdit>(QString::fromLatin1(name)); }

    void setOption(const char* name, const QVariant& value)
    {
        context->getOptions()->setValue(QString::fromLatin1(name), value);
        settle();
    }

    const PDFAppEditContentActionEntry* action(const char* id) const { return registry.findAction(QString::fromLatin1(id)); }

    /// The content of the page for the structure (the classification of the core)
    PDFContentTaggedPagePointer content() const { return PDFAppEditContentStructureService::getPageContentOf(context.data()); }

    /// The tag of a node
    PDFContentNodeTag tagOf(const PDFContentNodeReference& node) const
    {
        const PDFContentContainerPointer container = context->getContainer();
        return PDFContentTagging::getTagOfNode(container.get(), model().get(), node.node);
    }

    /// Sends a mouse event to the viewport of the canvas view
    void sendMouse(QEvent::Type type, const QPoint& position, Qt::MouseButton button, Qt::MouseButtons buttons)
    {
        QWidget* viewport = view()->viewport();
        QMouseEvent event(type, QPointF(position), viewport->mapToGlobal(QPointF(position)), button, buttons, Qt::NoModifier);
        QApplication::sendEvent(viewport, &event);
    }

    /// The center of the badge of the item of the index in the viewport
    QPoint badge(size_t index) const { return order()->getBadgeRectangle(index, view()->viewportTransform()).center().toPoint(); }

    /// A drag from the badge \p from to the badge \p to by the left button in steps, released
    void dragNumber(size_t from, size_t to, bool isReleased = true)
    {
        const QPoint start = badge(from);
        const QPoint end = badge(to);
        sendMouse(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
        for (int i = 1; i <= 5; ++i)
        {
            sendMouse(QEvent::MouseMove, start + (end - start) * i / 5, Qt::NoButton, Qt::LeftButton);
        }
        if (isReleased)
        {
            sendMouse(QEvent::MouseButtonRelease, end, Qt::LeftButton, Qt::NoButton);
        }
        settle();
    }

    /// The children elements of an element (titles), in their order
    QStringList childTitles(ElementId parent) const
    {
        QStringList titles;
        const PDFContentStructureElement* element = get(parent);
        for (const PDFContentStructureChild& kid : element ? element->children : std::vector<PDFContentStructureChild>())
        {
            const PDFContentStructureElement* childElement = kid.kind == PDFContentStructureChild::Kind::Element ? get(kid.element) : nullptr;
            if (childElement && childElement->title)
            {
                titles << *childElement->title;
            }
        }
        return titles;
    }

    PDFAppEditContentRegistry registry;
    QPointer<PDFAppEditContentContext> context;
    QPointer<PDFAppEditContentCardStack> stack;
    QPointer<QWidget> window;
    QPointer<PDFAppEditContentCanvas> canvas;

private:
    bool m_hasLayers = false;
    bool m_isExposed = true;    ///< The window of the canvas was exposed (no canvas: true)
};

/// The probes of the guards: the function of the core answers on the document of the row
class TagTestReady
{
public:
    TagTestReady() = delete;

    static bool isClassify(const TagTestSetup& setup)
    {
        const PDFContentTaggedPagePointer content = setup.content();
        return content && (!content->items.empty() || !content->artifacts.empty());
    }

    static bool isCommand()
    {
        PDFContentStructureProperties properties;
        properties.title = QStringLiteral("x");
        return PDFContentStructureCommands::createSetTagProperties({ 1 }, properties) != nullptr;
    }

    static bool isTagOfNode(const TagTestSetup& setup, const PDFContentNodeReference& taggedNode)
    {
        return setup.tagOf(taggedNode).kind != PDFContentNodeTag::Kind::NotTagged;
    }

    static bool isTable(const TagTestSetup& setup, ElementId cell)
    {
        return setup.model() && setup.model()->getTableAttributes(cell).isCell;
    }

    static bool isNodesOfElement(const TagTestSetup& setup, ElementId element)
    {
        const PDFContentContainerPointer container = setup.context->getContainer();
        return !PDFContentTagging::getNodesOfElement(container.get(), setup.model().get(), element, false).empty();
    }
};

/// The documents of the rows
class TagTestFixtures
{
public:
    TagTestFixtures() = delete;

    using D = TagTestDocument;

    /// Document > P "P" (MCID 0), Figure "Figure" (MCID 1; /Alt, /ActualText, /Lang), Sect "Sect" (MCID 2), Heading1
    /// "Heading" (MCID 3; /RoleMap Heading1 -> H1); a bare path after them
    static PDFDocumentPointer basic()
    {
        TagTestElement figure = D::element("Figure", "Figure", 0, { 1 });
        figure.alt = QStringLiteral("Bar chart");
        figure.actual = QStringLiteral("Chart");
        figure.lang = QStringLiteral("en-US");
        TagTestElement paragraph = D::element("P", "P", 0, { 0 });
        paragraph.alt = QStringLiteral("Other");
        return D::create(D::sequence("P", 0, 10, 150, 60, 20) + D::sequence("Figure", 1, 10, 100, 60, 40) + D::sequence("Sect", 2, 10, 70, 60, 20) +
                         D::sequence("Heading1", 3, 10, 40, 60, 20) + QByteArray("120 20 30 30 re f\n"),
                         { D::element("Document", "Document", -1, { D::child(1), D::child(2), D::child(3), D::child(4) }),
                           paragraph, figure, D::element("Sect", "Sect", 0, { 2 }), D::element("Heading1", "Heading", 0, { 3 }) },
                         { { "Heading1", PDFObject::createName("H1") } });
    }

    /// Document > Part "Part" > [P "P" (MCID 0, a path 10 150 60 20) with its child Span "Span" (MCID 1, a path 10 120
    /// 60 20)], and a bare path
    static PDFDocumentPointer nested()
    {
        return D::create(D::sequence("P", 0, 10, 150, 60, 20) + D::sequence("Span", 1, 10, 120, 60, 20) + QByteArray("120 20 30 30 re f\n"),
                         { D::element("Document", "Document", -1, { D::child(1) }), D::element("Part", "Part", 0, { D::child(2) }),
                           D::element("P", "P", 1, { 0, D::child(3) }), D::element("Span", "Span", 2, { 1 }) });
    }

    /// A table (ISO 32000-2, 14.8.4.8.3, Table 371): Table > TR > [TH "Header 1" (its content the text "Name"), TH
    /// "Header 2" (a path and /Alt (Value)), TH "Header 3" (a long text)], TR > [TD "Cell 1" (/A << /O /Table /RowSpan
    /// 2 >>), TD "Cell 2" holding a nested Table > TR > TH "Inner"], TR > [TD "Cell 3" (/A << /O /Table /Headers [(nope)]
    /// >>)] (the titles are /T: an ordinary table - the text of a header cell is its content, /Alt before /T)
    static PDFDocumentPointer table()
    {
        TagTestElement name = D::element("TH", "Header 1", 1, { 0 });
        TagTestElement value = D::element("TH", "Header 2", 1, { 1 });
        value.alt = QStringLiteral("Value");
        TagTestElement cell1 = D::element("TD", "Cell 1", 4, { 2 });
        cell1.attributes = D::tableAttributes({ { "RowSpan", PDFObject::createInteger(2) } });
        TagTestElement cell3 = D::element("TD", "Cell 3", 10, { 5 });
        cell3.attributes = D::tableAttributes({ { "Headers", Documents::createArrayObject({ PDFObject::createString("nope") }) } });
        TagTestElement inner = D::element("TH", "Inner", 8, { 4 });
        inner.actual = QStringLiteral("Inner");
        return D::create(QByteArray("/TH << /MCID 0 >> BDC BT /F1 8 Tf 10 172 Td (Name) Tj ET EMC\n") + D::sequence("TH", 1, 60, 170, 40, 10) +
                         D::sequence("TD", 2, 10, 150, 40, 10) + D::sequence("TD", 3, 60, 150, 40, 10) + D::sequence("TH", 4, 60, 140, 20, 5) +
                         D::sequence("TD", 5, 10, 130, 40, 10) +
                         QByteArray("/TH << /MCID 6 >> BDC BT /F1 8 Tf 110 172 Td (Quarterly revenue of the region in thousands of euros) Tj ET EMC\n"),
                         { D::element("Table", "Table", -1, { D::child(1), D::child(4), D::child(10) }),    // 0
                           D::element("TR", "Row 1", 0, { D::child(2), D::child(3), D::child(12) }),      // 1
                           name, value,                                                                   // 2, 3
                           D::element("TR", "Row 2", 0, { D::child(5), D::child(6) }),                    // 4
                           cell1,                                                                         // 5
                           D::element("TD", "Cell 2", 4, { 3, D::child(7) }),                             // 6
                           D::element("Table", "Inner table", 6, { D::child(8) }),                        // 7
                           D::element("TR", "Inner row", 7, { D::child(9) }),                             // 8
                           inner,                                                                         // 9
                           D::element("TR", "Row 3", 0, { D::child(11) }),                                // 10
                           cell3,                                                                         // 11
                           D::element("TH", "Header 3", 1, { 6 }) });                                     // 12
    }

    /// The reading order: the content draws B (MCID 1) first and A (MCID 0) second; the tree is Document > [A, B]
    static PDFDocumentPointer order()
    {
        return D::create(D::sequence("P", 1, 40, 150, 60, 20) + D::sequence("P", 0, 10, 100, 60, 20),
                         { D::element("Document", "Document", -1, { D::child(1), D::child(2) }), D::element("P", "A", 0, { 0 }), D::element("P", "B", 0, { 1 }) });
    }

    /// Five paragraphs E1 ... E5 under the Document in the order of the content (paths 10, 160 - 30 * i, 60, 20)
    static PDFDocumentPointer five()
    {
        QByteArray content;
        std::vector<TagTestElement> elements = { D::element("Document", "Document", -1, { D::child(1), D::child(2), D::child(3), D::child(4), D::child(5) }) };
        for (int i = 0; i < 5; ++i)
        {
            content += D::sequence("P", i, 40, 160 - 30 * i, 60, 20);
            elements.push_back(D::element("P", QByteArray("E").append(QByteArray::number(i + 1)).constData(), 0, { i }));
        }
        return D::create(content, elements);
    }

    /// Artifacts: Pagination / Header (one path), Layout (two paths), a tagged P (MCID 0) and two bare paths
    static PDFDocumentPointer artifacts()
    {
        return D::create(QByteArray("/Artifact << /Type /Pagination /Subtype /Header >> BDC 10 180 40 10 re f EMC\n"
                                    "/Artifact << /Type /Layout >> BDC 10 10 40 10 re f 60 10 40 10 re f EMC\n") +
                         D::sequence("P", 0, 10, 100, 60, 20) + QByteArray("120 20 30 30 re f 160 20 30 30 re f\n"),
                         { D::element("Document", "Document", -1, { D::child(1) }), D::element("P", "P", 0, { 0 }) });
    }
};

class AppToolContentTagTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // The card Tag (contract 9)
    void tagCardShownAlone();
    void tagCardFields();
    void tagCardTypeNotOffered();
    void tagCardEditTitle();
    void tagCardSameTextNoCommand();
    void tagCardPendingBeforeUndo();
    void tagCardPendingBeforeOtherElement();
    void tagCardPendingElementGone();
    void tagCardMixed();
    void tagCardContentRows();
    void tagCardSelectOnPage();
    void tagCardRemoveTag();

    // The group Table
    void tableGroupShown();
    void tableHeadersChoice();
    void tableHeaderMissing();
    void tableSpanEdit();
    void tableMixed();

    // The card Artifact, the card Actions, the row Tag, the actions
    void artifactCardShownAlone();
    void artifactCardMixed();
    void artifactCardSetType();
    void artifactSubtypeOnlyForPagination();
    void actionsCardOnlyInStructureTab();
    void tagRowCombo();
    void tagRowNoneUntags();
    void tagRowTypeTags();
    void tagAsChoices();
    void tagAsDisabledInForm();
    void moreTypesList();
    void tagSelectionNoticeAndStatus();
    void tagOutlineOfSelection();

    // The reading order (contract 10)
    void orderNumbersFollowTree();
    void orderOneNumberPerElement();
    void orderNoNumberForArtifactAndUntagged();
    void orderBadgePlace();
    void orderHiddenInPreview();
    void orderNotWritten();
    void orderNotInIsolation();
    void orderBound();
    void orderRecomputedAfterMoveTag();
    void orderOffComputesNothing();
    void orderCardShownAlone();
    void orderCardCounts();
    void orderActionToggles();
    void orderDragUp();
    void orderDragDown();
    void orderDragIntoOwnChildRefused();
    void orderDragCanceledByEsc();
    void orderDragCanceledByModelChange();
    void orderClickSelectsTag();

    // After the reviews R26, R27 (pe5_fix.md, FX32)
    void tagNodesOneWalkForManyTags();
    void tagCardEscRestoresFields();
    void tagCardFocusTexts();
    void tableHeadersPerCell();
    void tableHeadersOtherNote();
    void artifactCardNames();
    void tagRowNotes();
    void tagAsMenuPosition();
    void orderDoubleClickOnBadge();
    void orderNumberTextLocale();
    void orderDragStatusText();

    // After the reviews R29, R30 (pe5_fix2.md, FX33)
    void tableHeadersOwnSequenceText();
    void tableHeadersTextLines();
    void tableHeadersTextCost();
};

// ---------------------------------------------------------------------------------------------------------------------
//  The card Tag
// ---------------------------------------------------------------------------------------------------------------------

void AppToolContentTagTest::tagCardShownAlone()
{
    // One selected element: the stack is the card Tag alone (the frame -structure has no card Selection); a selected
    // object is deselected by the context
    TagTestSetup setup(TagTestFixtures::basic());
    QVERIFY(setup.open());
    setup.context->getSelection()->setNode(setup.paths().back());
    setup.settle();
    QVERIFY(setup.cards().contains(QLatin1String(PDFAppEditContentCardIds::SELECTION)));

    setup.selectElements({ setup.element(QStringLiteral("Figure")) });
    QCOMPARE(setup.cards(), QStringList({ QStringLiteral("tag") }));
    QVERIFY(setup.context->getSelection()->isEmpty());
    PDFAppEditContentCard* card = setup.stack->getCard(QStringLiteral("tag"));
    QVERIFY(card);
    QCOMPARE(card->getSections().front()->getTitle(), QStringLiteral("Tag"));
}

void AppToolContentTagTest::tagCardFields()
{
    // The five values of the element Figure: Type Figure, /Alt, /ActualText, /T, /Lang (the row of the list "English
    // (en-US)")
    TagTestSetup setup(TagTestFixtures::basic());
    QVERIFY(setup.open());
    setup.selectElements({ setup.element(QStringLiteral("Figure")) });

    PDFComboBox* type = setup.find<PDFComboBox>(QStringLiteral("editContentTagType"));
    QVERIFY(type);
    QCOMPARE(type->currentText(), QStringLiteral("Figure"));
    QCOMPARE(setup.field("editContentTagAlternateText")->text(), QStringLiteral("Bar chart"));
    QCOMPARE(setup.field("editContentTagActualText")->text(), QStringLiteral("Chart"));
    QCOMPARE(setup.field("editContentTagTitle")->text(), QStringLiteral("Figure"));
    PDFComboBox* language = setup.find<PDFComboBox>(QStringLiteral("editContentTagLanguage"));
    QVERIFY(language);
    QCOMPARE(language->lineEdit()->text(), QStringLiteral("English (en-US)"));
    QCOMPARE(language->currentData().toString(), QStringLiteral("en-US"));

    // The combo Type holds every offered type with its bare name (ISO 32000-2, 14.8.4)
    QCOMPARE(type->count(), int(PDFContentStructureTypes::getOfferedTypes().size()));
    QCOMPARE(setup.field("editContentTagAlternateText")->placeholderText(), QString());
}

void AppToolContentTagTest::tagCardTypeNotOffered()
{
    // Sect (dropped by PDF 2.0, Annex M) and Heading1 (a type of the document, /RoleMap -> H1) are in the combo and
    // chosen: "Sect", "Heading1 (H1)"
    TagTestSetup setup(TagTestFixtures::basic());
    QVERIFY(setup.open());
    PDFComboBox* type = nullptr;

    setup.selectElements({ setup.element(QStringLiteral("Sect")) });
    type = setup.find<PDFComboBox>(QStringLiteral("editContentTagType"));
    QVERIFY(type);
    QCOMPARE(type->currentText(), QStringLiteral("Sect"));
    QCOMPARE(type->count(), int(PDFContentStructureTypes::getOfferedTypes().size()) + 1);

    setup.selectElements({ setup.element(QStringLiteral("Heading")) });
    type = setup.find<PDFComboBox>(QStringLiteral("editContentTagType"));
    QCOMPARE(type->currentText(), QStringLiteral("Heading1 (H1)"));
    QCOMPARE(type->currentData().toString(), QStringLiteral("Heading1"));
}

void AppToolContentTagTest::tagCardEditTitle()
{
    // Enter in the field Title: one SetTagProperties, one step of undo; the model has /T
    TAG_TEST_REQUIRE(TagTestReady::isCommand(), "PDFContentStructureCommands::createSetTagProperties");
    TagTestSetup setup(TagTestFixtures::basic());
    QVERIFY(setup.open());
    const ElementId paragraph = setup.element(QStringLiteral("P"));
    setup.selectElements({ paragraph });

    QLineEdit* title = setup.field("editContentTagTitle");
    QVERIFY(title);
    title->selectAll();
    QTest::keyClicks(title, QStringLiteral("Intro"));
    QTest::keyClick(title, Qt::Key_Return);
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(1));
    QCOMPARE(setup.get(paragraph)->title.value_or(QString()), QStringLiteral("Intro"));

    // A second Enter without a change is no command
    QTest::keyClick(setup.field("editContentTagTitle"), Qt::Key_Return);
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(1));
}

void AppToolContentTagTest::tagCardSameTextNoCommand()
{
    // The same text typed again: no command (the core would refuse it as unchanged - no refusal either)
    TAG_TEST_REQUIRE(TagTestReady::isCommand(), "PDFContentStructureCommands::createSetTagProperties");
    TagTestSetup setup(TagTestFixtures::basic());
    QVERIFY(setup.open());
    setup.selectElements({ setup.element(QStringLiteral("Figure")) });
    QSignalSpy refused(setup.context.data(), &PDFAppEditContentContext::commandRefused);

    QLineEdit* alternate = setup.field("editContentTagAlternateText");
    alternate->selectAll();
    QTest::keyClicks(alternate, QStringLiteral("Bar chart"));
    QVERIFY(alternate->isModified());
    QTest::keyClick(alternate, Qt::Key_Return);
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(0));
    QCOMPARE(refused.count(), 0);
}

void AppToolContentTagTest::tagCardPendingBeforeUndo()
{
    // A typed text, which is not confirmed, is given before Undo (PDFAppEditContentContext::commitPendingEdits); Undo
    // takes it back
    TAG_TEST_REQUIRE(TagTestReady::isCommand(), "PDFContentStructureCommands::createSetTagProperties");
    TagTestSetup setup(TagTestFixtures::basic());
    QVERIFY(setup.open());
    const ElementId paragraph = setup.element(QStringLiteral("P"));
    setup.selectElements({ paragraph });

    QLineEdit* alternate = setup.field("editContentTagAlternateText");
    alternate->selectAll();
    QTest::keyClicks(alternate, QStringLiteral("Pending"));
    setup.context->commitPendingEdits();
    QCOMPARE(setup.undoCount(), size_t(1));
    QCOMPARE(setup.get(paragraph)->alternateText.value_or(QString()), QStringLiteral("Pending"));

    setup.session()->undo();
    setup.settle();
    QCOMPARE(setup.get(paragraph)->alternateText.value_or(QString()), QStringLiteral("Other"));
}

void AppToolContentTagTest::tagCardPendingBeforeOtherElement()
{
    // The typed text lands in the element the field showed (P), not in the one selected next (Figure)
    TAG_TEST_REQUIRE(TagTestReady::isCommand(), "PDFContentStructureCommands::createSetTagProperties");
    TagTestSetup setup(TagTestFixtures::basic());
    QVERIFY(setup.open());
    const ElementId paragraph = setup.element(QStringLiteral("P"));
    const ElementId figure = setup.element(QStringLiteral("Figure"));
    setup.selectElements({ paragraph });

    QLineEdit* alternate = setup.field("editContentTagAlternateText");
    alternate->selectAll();
    QTest::keyClicks(alternate, QStringLiteral("Typed"));
    setup.selectElements({ figure });
    QCOMPARE(setup.undoCount(), size_t(1));
    QCOMPARE(setup.get(paragraph)->alternateText.value_or(QString()), QStringLiteral("Typed"));
    QCOMPARE(setup.get(figure)->alternateText.value_or(QString()), QStringLiteral("Bar chart"));
    QCOMPARE(setup.field("editContentTagAlternateText")->text(), QStringLiteral("Bar chart"));
}

void AppToolContentTagTest::tagCardPendingElementGone()
{
    // The element of a typed text is removed meanwhile (DeleteTag): no command for it, no refusal, no crash
    TAG_TEST_REQUIRE(TagTestReady::isCommand(), "PDFContentStructureCommands::createDeleteTag");
    TagTestSetup setup(TagTestFixtures::basic());
    QVERIFY(setup.open());
    const ElementId paragraph = setup.element(QStringLiteral("P"));
    setup.selectElements({ paragraph });
    QSignalSpy refused(setup.context.data(), &PDFAppEditContentContext::commandRefused);

    QLineEdit* alternate = setup.field("editContentTagAlternateText");
    alternate->selectAll();
    QTest::keyClicks(alternate, QStringLiteral("Lost"));
    QVERIFY(setup.context->execute(PDFContentStructureCommands::createDeleteTag({ paragraph }, PDFContentStructureChange::Removal::DetachContent)));
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(1));
    QCOMPARE(refused.count(), 0);
    QVERIFY(setup.context->getStructureSelection().isEmpty());

    // P and Figure selected, a text typed for both, P removed: the text goes to Figure only (one more step), no refusal
    const ElementId figure = setup.element(QStringLiteral("Figure"));
    setup.session()->undo();
    setup.settle();
    const ElementId restored = setup.element(QStringLiteral("P"));
    setup.selectElements({ restored, figure });
    alternate = setup.field("editContentTagAlternateText");
    alternate->selectAll();
    QTest::keyClicks(alternate, QStringLiteral("Both"));
    QVERIFY(setup.context->execute(PDFContentStructureCommands::createDeleteTag({ restored }, PDFContentStructureChange::Removal::DetachContent)));
    setup.settle();
    QCOMPARE(refused.count(), 0);
    QCOMPARE(setup.get(figure)->alternateText.value_or(QString()), QStringLiteral("Both"));
    QCOMPARE(setup.context->getStructureSelection(), PDFAppEditContentStructureSelection::createElements({ figure }));
}

void AppToolContentTagTest::tagCardMixed()
{
    // Two elements with different values: the fields show Mixed (empty, the placeholder), the combo Type is mixed;
    // a value the two share (no /T of Sect and Heading: both empty) is no Mixed
    TagTestSetup setup(TagTestFixtures::basic());
    QVERIFY(setup.open());
    setup.selectElements({ setup.element(QStringLiteral("P")), setup.element(QStringLiteral("Figure")) });

    QLineEdit* alternate = setup.field("editContentTagAlternateText");
    QCOMPARE(alternate->text(), QString());
    QCOMPARE(alternate->placeholderText(), QStringLiteral("Mixed"));
    QVERIFY(setup.find<PDFComboBox>(QStringLiteral("editContentTagType"))->isMixed());
    QCOMPARE(setup.field("editContentTagActualText")->placeholderText(), QStringLiteral("Mixed"));

    setup.selectElements({ setup.element(QStringLiteral("Sect")), setup.element(QStringLiteral("Heading")) });
    QCOMPARE(setup.field("editContentTagAlternateText")->placeholderText(), QString());
}

void AppToolContentTagTest::tagCardContentRows()
{
    // Content of the tag: P holds one object on the page (its child Span has its own row) and one child tag; the rows
    // of the objects
    TagTestSetup setup(TagTestFixtures::nested());
    QVERIFY(setup.open());
    TAG_TEST_REQUIRE(TagTestReady::isClassify(setup), "PDFContentTagging::classify");
    setup.selectElements({ setup.element(QStringLiteral("P")) });

    QCOMPARE(setup.find<PDFLabel>(QStringLiteral("editContentTagOnPage"))->text(), QStringLiteral("1 object"));
    QCOMPARE(setup.find<PDFLabel>(QStringLiteral("editContentTagChildTags"))->text(), QStringLiteral("1"));
    QVERIFY(!setup.find<PDFLabel>(QStringLiteral("editContentTagOtherPages"))->isVisibleTo(setup.stack));
    QCOMPARE(setup.stack->findChildren<PDFLabel*>(QStringLiteral("editContentTagObjectRow")).size(), 1);

    setup.selectElements({ setup.element(QStringLiteral("Part")) });
    QCOMPARE(setup.find<PDFLabel>(QStringLiteral("editContentTagOnPage"))->text(), QStringLiteral("0 objects"));
    QCOMPARE(setup.find<PDFLabel>(QStringLiteral("editContentTagChildTags"))->text(), QStringLiteral("1"));
}

void AppToolContentTagTest::tagCardSelectOnPage()
{
    // Select on Page of P: the objects of P and of its child Span become the selection; the structure selection goes
    TagTestSetup setup(TagTestFixtures::nested());
    QVERIFY(setup.open());
    const ElementId paragraph = setup.element(QStringLiteral("P"));
    TAG_TEST_REQUIRE(TagTestReady::isNodesOfElement(setup, paragraph), "PDFContentTagging::getNodesOfElement");
    setup.selectElements({ paragraph });

    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::TAG_SELECT_ON_PAGE)));
    setup.settle();
    const std::vector<PDFContentNodeReference> paths = setup.paths();
    QCOMPARE(setup.context->getSelection()->getNodes(), std::vector<PDFContentNodeReference>({ paths[0], paths[1] }));
    QVERIFY(setup.context->getStructureSelection().isEmpty());
}

void AppToolContentTagTest::tagCardRemoveTag()
{
    // Remove Tag of P (DeleteTag "content", no question): P leaves the tree, its child Span goes to Part, the content
    // of P is not tagged any more; the parent Part is selected
    TAG_TEST_REQUIRE(TagTestReady::isCommand(), "PDFContentStructureCommands::createDeleteTag");
    TagTestSetup setup(TagTestFixtures::nested());
    QVERIFY(setup.open());
    const ElementId paragraph = setup.element(QStringLiteral("P"));
    const ElementId part = setup.element(QStringLiteral("Part"));
    setup.selectElements({ paragraph });

    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::TAG_REMOVE)));
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(1));
    QVERIFY(setup.get(paragraph)->isRemoved);
    QCOMPARE(setup.childTitles(part), QStringList({ QStringLiteral("Span") }));
    QCOMPARE(setup.context->getStructureSelection(), PDFAppEditContentStructureSelection::createElements({ part }));
    QCOMPARE(setup.tagOf(setup.paths()[0]).kind, PDFContentNodeTag::Kind::NotTagged);
}

// ---------------------------------------------------------------------------------------------------------------------
//  The group Table (zadani.md 12.8)
// ---------------------------------------------------------------------------------------------------------------------

void AppToolContentTagTest::tableGroupShown()
{
    // A TD: the group Table without Scope; a TH: with Scope; a TR: no group
    TagTestSetup setup(TagTestFixtures::table());
    QVERIFY(setup.open());
    const ElementId cell = setup.element(QStringLiteral("Cell 1"));
    TAG_TEST_REQUIRE(TagTestReady::isTable(setup, cell), "PDFContentStructureModel::getTableAttributes");

    setup.selectElements({ cell });
    PDFComboBox* scope = setup.find<PDFComboBox>(QStringLiteral("editContentTagScope"));
    QVERIFY(scope);
    QVERIFY(scope->parentWidget()->parentWidget()->isVisibleTo(setup.stack));
    QVERIFY(!scope->isVisibleTo(setup.stack));

    setup.selectElements({ setup.element(QStringLiteral("Header 1")) });
    QVERIFY(setup.find<PDFComboBox>(QStringLiteral("editContentTagScope"))->isVisibleTo(setup.stack));

    setup.selectElements({ setup.element(QStringLiteral("Row 1")) });
    QVERIFY(!setup.find<PDFSpinBox>(QStringLiteral("editContentTagRowSpan"))->isVisibleTo(setup.stack));
}

void AppToolContentTagTest::tableHeadersChoice()
{
    // Cell 1 of the outer table: the header cells of the same table are offered, Inner of the nested table is not; the
    // text of a row (zadani.md 12.8, R27-4): the text of the content of the cell ("Name"), else /Alt ("Value": the cell
    // holds a path), one line of 48 characters then "…"
    TagTestSetup setup(TagTestFixtures::table());
    QVERIFY(setup.open());
    const ElementId cell = setup.element(QStringLiteral("Cell 1"));
    TAG_TEST_REQUIRE(TagTestReady::isTable(setup, cell), "PDFContentStructureModel::getTableHeaderCells");
    setup.selectElements({ cell });

    QStringList texts;
    QStringList identifiers;
    for (const QCheckBox* box : setup.stack->findChildren<QCheckBox*>(QStringLiteral("editContentTagHeader")))
    {
        if (!PDFDeferredDeletion::isRetired(box))
        {
            texts << box->text();
            identifiers << box->accessibleIdentifier();
        }
    }
    QCOMPARE(texts, QStringList({ QStringLiteral("Name"), QStringLiteral("Value"), QStringLiteral("Quarterly revenue of the region in thousands of…") }));

    // The rows share the object name; the accessible identifier (the AutomationId of UI Automation) tells them apart
    // (pe6_a6_objectnames.md, D2): the index of the row
    QCOMPARE(identifiers, QStringList({ QStringLiteral("editContentTagHeader-0"), QStringLiteral("editContentTagHeader-1"), QStringLiteral("editContentTagHeader-2") }));
}

void AppToolContentTagTest::tableHeaderMissing()
{
    // Cell 3 names the header (nope), which no element has: "Missing header (nope)", checked; unchecked, it leaves the
    // list (one SetTagProperties with the headers of the other rows: none)
    TagTestSetup setup(TagTestFixtures::table());
    QVERIFY(setup.open());
    const ElementId cell = setup.element(QStringLiteral("Cell 3"));
    TAG_TEST_REQUIRE(TagTestReady::isTable(setup, cell), "PDFContentStructureModel::getTableAttributes");
    setup.selectElements({ cell });

    QCheckBox* missing = nullptr;
    for (QCheckBox* box : setup.stack->findChildren<QCheckBox*>(QStringLiteral("editContentTagHeader")))
    {
        if (box->text() == QStringLiteral("Missing header (nope)"))
        {
            missing = box;
        }
    }
    QVERIFY(missing);
    QCOMPARE(missing->checkState(), Qt::Checked);

    TAG_TEST_REQUIRE(TagTestReady::isCommand(), "PDFContentStructureCommands::createSetTagProperties");
    missing->click();
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(1));
    QVERIFY(setup.model()->getTableAttributes(cell).headers.empty());
}

void AppToolContentTagTest::tableSpanEdit()
{
    // Row span 2 entered: one SetTagProperties, the attribute object of the cell has /RowSpan 2 (Table 384)
    TagTestSetup setup(TagTestFixtures::table());
    QVERIFY(setup.open());
    const ElementId cell = setup.element(QStringLiteral("Cell 3"));
    TAG_TEST_REQUIRE(TagTestReady::isTable(setup, cell), "PDFContentStructureModel::getTableAttributes");
    TAG_TEST_REQUIRE(TagTestReady::isCommand(), "PDFContentStructureCommands::createSetTagProperties");
    setup.selectElements({ cell });

    PDFSpinBox* rowSpan = setup.find<PDFSpinBox>(QStringLiteral("editContentTagRowSpan"));
    QCOMPARE(rowSpan->value(), 1);
    Q_EMIT rowSpan->valueEntered(2);
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(1));
    QCOMPARE(setup.model()->getTableAttributes(cell).rowSpan, PDFInteger(2));
    QCOMPARE(setup.model()->getTableAttributes(cell).columnSpan, PDFInteger(1));
}

void AppToolContentTagTest::tableMixed()
{
    // Cell 1 (/RowSpan 2) and Cell 3 (the default 1): Row span Mixed, Column span 1
    TagTestSetup setup(TagTestFixtures::table());
    QVERIFY(setup.open());
    const ElementId cell1 = setup.element(QStringLiteral("Cell 1"));
    const ElementId cell3 = setup.element(QStringLiteral("Cell 3"));
    TAG_TEST_REQUIRE(TagTestReady::isTable(setup, cell1), "PDFContentStructureModel::getTableAttributes");
    setup.selectElements({ cell1, cell3 });

    QVERIFY(setup.find<PDFSpinBox>(QStringLiteral("editContentTagRowSpan"))->isMixed());
    QVERIFY(!setup.find<PDFSpinBox>(QStringLiteral("editContentTagColumnSpan"))->isMixed());
    QCOMPARE(setup.find<PDFSpinBox>(QStringLiteral("editContentTagColumnSpan"))->value(), 1);
}

// ---------------------------------------------------------------------------------------------------------------------
//  The card Artifact, the card Actions, the row Tag, the actions
// ---------------------------------------------------------------------------------------------------------------------

void AppToolContentTagTest::artifactCardShownAlone()
{
    // The row Artifacts selected: the card Artifact alone (its own head "Selection" with the tag "Artifact")
    TagTestSetup setup(TagTestFixtures::artifacts());
    QVERIFY(setup.open());
    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createArtifacts());
    setup.settle();
    QCOMPARE(setup.cards(), QStringList({ QStringLiteral("artifact") }));
    PDFAppEditContentCard* card = setup.stack->getCard(QStringLiteral("artifact"));
    QCOMPARE(card->getSections().size(), size_t(3));
    QCOMPARE(card->getSections()[0]->getTitle(), QStringLiteral("Selection"));
    QCOMPARE(card->getSections()[0]->getBadgeText(), QStringLiteral("Artifact"));
}

void AppToolContentTagTest::artifactCardMixed()
{
    // Two artifacts of the types Pagination / Header and Layout: Type Mixed, Subtype Mixed; the head counts the objects
    TagTestSetup setup(TagTestFixtures::artifacts());
    QVERIFY(setup.open());
    TAG_TEST_REQUIRE(TagTestReady::isClassify(setup), "PDFContentTagging::classify");
    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createArtifacts());
    setup.settle();

    QVERIFY(setup.find<PDFComboBox>(QStringLiteral("editContentArtifactType"))->isMixed());
    QVERIFY(setup.find<PDFComboBox>(QStringLiteral("editContentArtifactSubtype"))->isMixed());
    QCOMPARE(setup.find<PDFLabel>(QStringLiteral("editContentArtifactTitle"))->text(), QStringLiteral("Artifacts · 3 objects"));
}

void AppToolContentTagTest::artifactCardSetType()
{
    // Type Page chosen: ONE MarkArtifact over the objects of both artifacts; afterwards every artifact of the page is
    // of the type Page without a subtype (Table 363)
    TagTestSetup setup(TagTestFixtures::artifacts());
    QVERIFY(setup.open());
    TAG_TEST_REQUIRE(TagTestReady::isClassify(setup), "PDFContentTagging::classify");
    TAG_TEST_REQUIRE(TagTestReady::isCommand(), "PDFContentStructureCommands::createMarkArtifact");
    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createArtifacts());
    setup.settle();

    PDFComboBox* type = setup.find<PDFComboBox>(QStringLiteral("editContentArtifactType"));
    Q_EMIT type->activated(type->findData(QStringLiteral("Page")));
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(1));
    const PDFContentTaggedPagePointer content = setup.content();
    QCOMPARE(content->getArtifactObjects().size(), size_t(3));
    for (const PDFContentTaggedArtifact& artifact : content->artifacts)
    {
        QCOMPARE(artifact.type, QByteArray("Page"));
        QCOMPARE(artifact.subtype, QByteArray());
    }
}

void AppToolContentTagTest::artifactSubtypeOnlyForPagination()
{
    // Subtype is enabled only for the type Pagination (Table 363: "should appear only when the Type entry has a value
    // of Pagination")
    TagTestSetup pagination(TagTestDocument::create(QByteArray("/Artifact << /Type /Pagination /Subtype /Footer >> BDC 10 10 40 10 re f EMC\n"), { }));
    QVERIFY(pagination.open());
    TAG_TEST_REQUIRE(TagTestReady::isClassify(pagination), "PDFContentTagging::classify");
    pagination.context->setStructureSelection(PDFAppEditContentStructureSelection::createArtifacts());
    pagination.settle();
    QVERIFY(pagination.find<PDFComboBox>(QStringLiteral("editContentArtifactSubtype"))->isEnabled());
    QCOMPARE(pagination.find<PDFComboBox>(QStringLiteral("editContentArtifactSubtype"))->currentData().toString(), QStringLiteral("Footer"));

    TagTestSetup layout(TagTestDocument::create(QByteArray("/Artifact << /Type /Layout >> BDC 10 10 40 10 re f EMC\n"), { }));
    QVERIFY(layout.open());
    layout.context->setStructureSelection(PDFAppEditContentStructureSelection::createArtifacts());
    layout.settle();
    QVERIFY(!layout.find<PDFComboBox>(QStringLiteral("editContentArtifactSubtype"))->isEnabled());
}

void AppToolContentTagTest::actionsCardOnlyInStructureTab()
{
    // The card Actions (Tag as..., Mark as Artifact) of a selected object: only while the tab Structure is the current
    // one, right below the card Selection (the frame -structure-tag-selection)
    TagTestSetup setup(TagTestFixtures::basic());
    QVERIFY(setup.open());
    setup.context->getSelection()->setNode(setup.paths().back());
    setup.settle();
    QVERIFY(!setup.cards().contains(QStringLiteral("tag-actions")));

    setup.setOption(PDFAppEditContentOptions::LEFT_TAB, QString::fromLatin1(PDFAppEditContentTabEntry::TAB_STRUCTURE));
    QCOMPARE(setup.cards().mid(0, 2), QStringList({ QStringLiteral("selection"), QStringLiteral("tag-actions") }));
    QVERIFY(setup.find<QPushButton>(QStringLiteral("editContentTagActionsTagAs")));
    QCOMPARE(setup.find<QPushButton>(QStringLiteral("editContentTagActionsTagAs"))->text(), QStringLiteral("Tag as…"));
    QCOMPARE(setup.find<QPushButton>(QStringLiteral("editContentTagActionsMarkArtifact"))->text(), QStringLiteral("Mark as Artifact"));

    setup.setOption(PDFAppEditContentOptions::LEFT_TAB, QString::fromLatin1(PDFAppEditContentTabEntry::TAB_OBJECTS));
    QVERIFY(!setup.cards().contains(QStringLiteral("tag-actions")));
}

void AppToolContentTagTest::tagRowCombo()
{
    // The row Tag of the card Layer and tag: P · paragraph for an object of P, None for the bare path, Mixed for both,
    // "Sect" (not in the list) for an object of Sect
    TagTestSetup setup(TagTestFixtures::basic(), false, true);
    QVERIFY(setup.open());
    const std::vector<PDFContentNodeReference> paths = setup.paths();
    TAG_TEST_REQUIRE(TagTestReady::isTagOfNode(setup, paths[0]), "PDFContentTagging::getTagOfNode");

    setup.context->getSelection()->setNode(paths[0]);
    setup.settle();
    PDFComboBox* combo = setup.find<PDFComboBox>(QStringLiteral("editContentTagRowCombo"));
    QVERIFY(combo);
    QCOMPARE(combo->currentText(), QStringLiteral("P · paragraph"));

    setup.context->getSelection()->setNode(paths[4]);
    setup.settle();
    QCOMPARE(setup.find<PDFComboBox>(QStringLiteral("editContentTagRowCombo"))->currentText(), QStringLiteral("None"));

    setup.context->getSelection()->setNodes({ paths[0], paths[4] });
    setup.settle();
    QVERIFY(setup.find<PDFComboBox>(QStringLiteral("editContentTagRowCombo"))->isMixed());

    setup.context->getSelection()->setNode(paths[2]);
    setup.settle();
    QCOMPARE(setup.find<PDFComboBox>(QStringLiteral("editContentTagRowCombo"))->currentText(), QStringLiteral("Sect"));
}

void AppToolContentTagTest::tagRowNoneUntags()
{
    // None chosen for the object of P: Untag (one step); the object is not tagged
    TagTestSetup setup(TagTestFixtures::basic(), false, true);
    QVERIFY(setup.open());
    const PDFContentNodeReference path = setup.paths()[0];
    TAG_TEST_REQUIRE(TagTestReady::isTagOfNode(setup, path), "PDFContentTagging::getTagOfNode");
    TAG_TEST_REQUIRE(TagTestReady::isCommand(), "PDFContentStructureCommands::createUntag");
    setup.context->getSelection()->setNode(path);
    setup.settle();

    PDFComboBox* combo = setup.find<PDFComboBox>(QStringLiteral("editContentTagRowCombo"));
    Q_EMIT combo->activated(combo->findText(QStringLiteral("None")));
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(1));
    QCOMPARE(setup.tagOf(setup.paths()[0]).kind, PDFContentNodeTag::Kind::NotTagged);
}

void AppToolContentTagTest::tagRowTypeTags()
{
    // H1 · heading 1 chosen for the bare path: TagContent into a NEW element of the type H1
    TagTestSetup setup(TagTestFixtures::basic(), false, true);
    QVERIFY(setup.open());
    TAG_TEST_REQUIRE(TagTestReady::isTagOfNode(setup, setup.paths()[0]), "PDFContentTagging::getTagOfNode");
    TAG_TEST_REQUIRE(TagTestReady::isCommand(), "PDFContentStructureCommands::createTagContent");
    setup.context->getSelection()->setNode(setup.paths()[4]);
    setup.settle();

    PDFComboBox* combo = setup.find<PDFComboBox>(QStringLiteral("editContentTagRowCombo"));
    Q_EMIT combo->activated(combo->findText(QStringLiteral("H1 · heading 1")));
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(1));
    const PDFContentNodeTag tag = setup.tagOf(setup.paths()[4]);
    QCOMPARE(tag.kind, PDFContentNodeTag::Kind::Tagged);
    QCOMPARE(setup.get(tag.element)->type, QByteArray("H1"));
}

void AppToolContentTagTest::tagAsChoices()
{
    // The menu Tag as of the frame -structure-tag-selection: the eight types, a separator, Artifact, a separator, More
    // Types... (no icon); for the row Artifacts no Artifact
    TagTestSetup setup(TagTestFixtures::basic());
    QVERIFY(setup.open());
    setup.context->getSelection()->setNode(setup.paths().back());
    setup.settle();

    const PDFAppEditContentActionEntry* entry = setup.action(PDFAppEditContentActionIds::TAG_AS);
    QVERIFY(entry);
    QCOMPARE(entry->getTitle(setup.context), QStringLiteral("Tag as"));
    QStringList ids;
    QStringList titles;
    QStringList separated;
    for (const PDFAppEditContentActionChoice& choice : entry->getChoices(setup.context))
    {
        ids << choice.id;
        titles << choice.title;
        if (choice.isSeparatorBefore)
        {
            separated << choice.id;
        }
    }
    QCOMPARE(ids, QStringList({ QStringLiteral("type:P"), QStringLiteral("type:H1"), QStringLiteral("type:H2"), QStringLiteral("type:H3"), QStringLiteral("type:L"),
                                QStringLiteral("type:Table"), QStringLiteral("type:Figure"), QStringLiteral("type:Span"), QStringLiteral("artifact"), QStringLiteral("more") }));
    QCOMPARE(titles, QStringList({ QStringLiteral("P · paragraph"), QStringLiteral("H1 · heading 1"), QStringLiteral("H2 · heading 2"), QStringLiteral("H3 · heading 3"),
                                   QStringLiteral("L · list"), QStringLiteral("Table"), QStringLiteral("Figure"), QStringLiteral("Span"), QStringLiteral("Artifact"),
                                   QStringLiteral("More Types…") }));
    QCOMPARE(separated, QStringList({ QStringLiteral("artifact"), QStringLiteral("more") }));
    QVERIFY(entry->isEnabled(setup.context));

    // The row of the context menu: after Move to Layer in the group Assign
    const std::optional<PDFAppEditContentActionEntry::Placement> placement = PDFAppEditContentRegistry::findPlacement(entry->getPlacements(), QLatin1String(PDFAppEditContentMenuIds::CONTEXT));
    QVERIFY(placement);
    QCOMPARE(placement->group, PDFAppEditContentMenuIds::GROUP_ASSIGN);

    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createArtifacts());
    for (const PDFAppEditContentActionChoice& choice : entry->getChoices(setup.context))
    {
        QVERIFY(choice.id != QStringLiteral("artifact"));
    }
}

void AppToolContentTagTest::tagAsDisabledInForm()
{
    // Tag as and Mark as Artifact are enabled for an object of the page and disabled inside of a form (the core tags
    // the content of a page only, ISO 32000-2, 14.7.5.2); the row Tag shows None for the object of the page and no
    // value inside of the form (R27-6: the core tells no tag of the content of a form - not None, not Mixed)
    TagTestSetup setup(TagTestDocument::create(QByteArray("10 10 20 20 re f /Fm1 Do\n"), { }, Documents::DictionaryEntries(), true), false, true);
    QVERIFY(setup.open());
    const std::vector<PDFContentNodeReference> uses = Documents::findNodeReferences(setup.context->getContainer(), PDFContentNodeKind::FormUse);
    QCOMPARE(uses.size(), size_t(1));
    setup.context->getSelection()->setNode(uses.front());
    setup.settle();
    QVERIFY(setup.action(PDFAppEditContentActionIds::TAG_AS)->isEnabled(setup.context));
    QVERIFY(setup.action(PDFAppEditContentActionIds::MARK_ARTIFACT)->isEnabled(setup.context));
    QVERIFY(setup.find<PDFComboBox>(QStringLiteral("editContentTagRowCombo")));
    QCOMPARE(setup.find<PDFComboBox>(QStringLiteral("editContentTagRowCombo"))->currentText(), QStringLiteral("None"));

    // The form entered as a level of the isolation (as P43 enters it): the edited container is the form
    const PDFContentContainerKey formKey = PDFContentContainerKey::createForm(setup.context->getContainer()->getNode(uses.front().node)->getData().xobject);
    QString errorText;
    QVERIFY(setup.session()->loadContainer(formKey, nullptr, &errorText));
    const PDFContentContainerPointer form = setup.session()->getContainer(formKey);
    PDFAppEditContentIsolationLevel level;
    level.root = PDFContentNodeReference{ formKey, form->getRoot()->getId() };
    level.entry = uses.front();
    level.title = QStringLiteral("Form");
    setup.context->getSelection()->clear();
    setup.context->setIsolationPath({ level });
    setup.settle();
    const std::vector<PDFContentNodeReference> formPaths = Documents::findNodeReferences(form, PDFContentNodeKind::Path);
    QCOMPARE(formPaths.size(), size_t(1));
    setup.context->getSelection()->setNode(formPaths.front());
    setup.settle();
    QCOMPARE(setup.context->getChangeableSelection().size(), size_t(1));
    QVERIFY(!setup.action(PDFAppEditContentActionIds::TAG_AS)->isEnabled(setup.context));
    QVERIFY(!setup.action(PDFAppEditContentActionIds::MARK_ARTIFACT)->isEnabled(setup.context));
    PDFComboBox* row = setup.find<PDFComboBox>(QStringLiteral("editContentTagRowCombo"));
    QVERIFY(row);
    QCOMPARE(row->currentIndex(), -1);
    QVERIFY(!row->isMixed());
    QVERIFY(!row->isEnabled());
}

void AppToolContentTagTest::moreTypesList()
{
    // More Types...: a popup menu of every offered type ("P · paragraph" texts), grouped by the categories with a
    // separator between two groups (no dialog, no nested event loop); a row runs Tag as with the type
    TagTestSetup setup(TagTestFixtures::basic());
    QVERIFY(setup.open());
    setup.context->getSelection()->setNode(setup.paths().back());
    setup.settle();

    setup.action(PDFAppEditContentActionIds::TAG_AS)->triggerChoice(setup.context, QStringLiteral("more"));
    QMenu* menu = setup.service()->getMenu();
    QVERIFY(menu);
    QCOMPARE(menu->objectName(), QStringLiteral("editContentTagTypesMenu"));

    const std::vector<PDFContentStructureTypeInfo> offered = PDFContentStructureTypes::getOfferedTypes();
    QStringList rows;
    int separators = 0;
    for (const QAction* action : menu->actions())
    {
        if (action->isSeparator())
        {
            ++separators;
        }
        else
        {
            rows << action->data().toString();
        }
    }
    QCOMPARE(rows.size(), qsizetype(offered.size()));
    QCOMPARE(rows.front(), QStringLiteral("type:") + QString::fromLatin1(offered.front().name));
    std::set<PDFContentStructureTypeInfo::Category> categories;
    for (const PDFContentStructureTypeInfo& info : offered)
    {
        categories.insert(info.category);
    }
    QCOMPARE(separators, int(categories.size()) - 1);
    QCOMPARE(menu->actions()[1]->text(), PDFContentStructureTypes::getMenuText(offered[1].name));
    menu->close();
}

void AppToolContentTagTest::tagSelectionNoticeAndStatus()
{
    // The frame -structure-tag-selection: a text, which is not tagged, selected while the tab Structure is current - the
    // amber event notice "Not tagged" and the status text of the frame; the frame -structure-artifact: its status text
    TagTestSetup setup(TagTestDocument::create(TagTestDocument::sequence("P", 0, 10, 150, 60, 20) + QByteArray("BT /F1 12 Tf 20 20 Td (Reviewed) Tj ET\n"),
                                               { TagTestDocument::element("Document", "Document", -1, { TagTestDocument::child(1) }), TagTestDocument::element("P", "P", 0, { 0 }) }));
    QVERIFY(setup.open());
    TAG_TEST_REQUIRE(TagTestReady::isTagOfNode(setup, setup.paths()[0]), "PDFContentTagging::getTagOfNode");
    setup.setOption(PDFAppEditContentOptions::LEFT_TAB, QString::fromLatin1(PDFAppEditContentTabEntry::TAB_STRUCTURE));
    QSignalSpy notices(setup.context.data(), &PDFAppEditContentContext::noticeRequested);

    const std::vector<PDFContentNodeReference> texts = Documents::findNodeReferences(setup.context->getContainer(), PDFContentNodeKind::TextObject);
    QCOMPARE(texts.size(), size_t(1));
    setup.context->getSelection()->setNode(texts.front());
    setup.settle();
    QCOMPARE(notices.count(), 1);
    const PDFAppEditContentNoticeRequest notice = notices.front().front().value<PDFAppEditContentNoticeRequest>();
    QCOMPARE(notice.title, QStringLiteral("Not tagged"));
    QCOMPARE(notice.text, QStringLiteral("This object is not in the structure tree, so a screen reader skips it. Tag it, or mark it as an artifact if it is decoration."));
    QCOMPARE(notice.severity, PDFAppEditContentNoticeRequest::Severity::Warning);
    QCOMPARE(notice.kind, PDFAppEditContentNoticeRequest::Kind::Event);
    QCOMPARE(setup.context->getPartStatusText(true), QStringLiteral("“Reviewed” is not tagged · choose a tag or mark it as an artifact"));

    // The tagged path: no notice, no text of this part
    notices.clear();
    setup.context->getSelection()->setNode(setup.paths()[0]);
    setup.settle();
    QCOMPARE(notices.count(), 0);
    QCOMPARE(setup.context->getPartStatusText(true), QString());

    // The text and the tagged path together: only one of the two is not tagged, so the notice does not say "This object"
    setup.context->getSelection()->setNodes({ texts.front(), setup.paths()[0] });
    setup.settle();
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.front().front().value<PDFAppEditContentNoticeRequest>().text,
             QStringLiteral("At least one of the selected objects is not in the structure tree, so a screen reader skips it. Tag it, or mark it as an artifact if it is decoration."));
    notices.clear();
    setup.context->getSelection()->setNode(setup.paths()[0]);
    setup.settle();
    QCOMPARE(notices.count(), 0);

    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createArtifacts());
    setup.settle();
    QCOMPARE(setup.context->getPartStatusText(true), QStringLiteral("Artifacts are outside the structure tree · a screen reader skips them"));
}

void AppToolContentTagTest::tagOutlineOfSelection()
{
    // A selected tag: the canvas outlines the content of the element AND of its descendants (the decision of the
    // coordinator, item 1); the row Artifacts: the objects of the artifacts; nothing in Preview
    TagTestSetup setup(TagTestFixtures::nested(), true);
    QVERIFY(setup.open());
    const ElementId paragraph = setup.element(QStringLiteral("P"));
    TAG_TEST_REQUIRE(TagTestReady::isNodesOfElement(setup, paragraph), "PDFContentTagging::getNodesOfElement");
    setup.selectElements({ paragraph });
    QCOMPARE(setup.service()->getOutlines(), std::vector<QRectF>({ QRectF(10, 150, 60, 20), QRectF(10, 120, 60, 20) }));

    setup.selectElements({ setup.element(QStringLiteral("Span")) });
    QCOMPARE(setup.service()->getOutlines(), std::vector<QRectF>({ QRectF(10, 120, 60, 20) }));

    setup.context->setPreviewActive(true);
    setup.settle();
    QVERIFY(setup.service()->getOutlines().empty());
}

// ---------------------------------------------------------------------------------------------------------------------
//  The reading order
// ---------------------------------------------------------------------------------------------------------------------

void AppToolContentTagTest::orderNumbersFollowTree()
{
    // The content draws B before A, the tree holds A before B: the number 1 stands at the box of A (14.8.2.5.1: the
    // logical content order is the depth-first order of the structure tree)
    TagTestSetup setup(TagTestFixtures::order(), true);
    QVERIFY(setup.open());
    TAG_TEST_REQUIRE(TagTestReady::isClassify(setup), "PDFContentTagging::classify");
    setup.setOption(PDFAppEditContentOptions::SHOW_READING_ORDER, true);

    QVERIFY(setup.order()->isShown());
    const std::vector<PDFAppEditContentReadingOrderService::Item>& items = setup.order()->getItems();
    QCOMPARE(items.size(), size_t(2));
    QCOMPARE(items[0].number, PDFInteger(1));
    QCOMPARE(items[0].element, setup.element(QStringLiteral("A")));
    QCOMPARE(items[0].box, QRectF(10, 100, 60, 20));
    QCOMPARE(items[1].element, setup.element(QStringLiteral("B")));
    QCOMPARE(items[1].box, QRectF(40, 150, 60, 20));
}

void AppToolContentTagTest::orderOneNumberPerElement()
{
    // A with two sequences (MCID 0 and 2) around B (MCID 1): one number for A, one outline around both of its objects
    TagTestSetup setup(TagTestDocument::create(TagTestDocument::sequence("P", 0, 20, 150, 40, 10) + TagTestDocument::sequence("P", 1, 20, 100, 40, 10) +
                                               TagTestDocument::sequence("P", 2, 20, 50, 40, 10),
                                               { TagTestDocument::element("Document", "Document", -1, { TagTestDocument::child(1), TagTestDocument::child(2) }),
                                                 TagTestDocument::element("P", "A", 0, { 0, 2 }), TagTestDocument::element("P", "B", 0, { 1 }) }),
                       true);
    QVERIFY(setup.open());
    TAG_TEST_REQUIRE(TagTestReady::isClassify(setup), "PDFContentTagging::classify");
    setup.setOption(PDFAppEditContentOptions::SHOW_READING_ORDER, true);

    const std::vector<PDFAppEditContentReadingOrderService::Item>& items = setup.order()->getItems();
    QCOMPARE(items.size(), size_t(2));
    QCOMPARE(items[0].element, setup.element(QStringLiteral("A")));
    QCOMPARE(items[0].box, QRectF(20, 50, 40, 110));
    QCOMPARE(items[1].box, QRectF(20, 100, 40, 10));
}

void AppToolContentTagTest::orderNoNumberForArtifactAndUntagged()
{
    // Artifacts and bare paths have no number; the card On this page counts them: 1 in the reading order, 3 objects of
    // artifacts, 2 not tagged
    TagTestSetup setup(TagTestFixtures::artifacts(), true);
    QVERIFY(setup.open());
    TAG_TEST_REQUIRE(TagTestReady::isClassify(setup), "PDFContentTagging::classify");
    setup.setOption(PDFAppEditContentOptions::SHOW_READING_ORDER, true);

    QCOMPARE(setup.order()->getItems().size(), size_t(1));
    QCOMPARE(setup.order()->getItems()[0].element, setup.element(QStringLiteral("P")));
    QCOMPARE(setup.find<PDFLabel>(QStringLiteral("editContentReadingOrderItems"))->text(), QStringLiteral("1"));
    QCOMPARE(setup.find<PDFLabel>(QStringLiteral("editContentReadingOrderArtifacts"))->text(), QStringLiteral("3"));
    QCOMPARE(setup.find<PDFLabel>(QStringLiteral("editContentReadingOrderNotTagged"))->text(), QStringLiteral("2"));
}

void AppToolContentTagTest::orderBadgePlace()
{
    // The badge: 24 px left of the outline with the tops aligned; inside of the outline at its top left corner, when it
    // would leave the page on the left (the frame -structure-reading-order)
    const QRectF outline(100, 50, 60, 20);
    QCOMPARE(PDFAppEditContentReadingOrderService::getBadgeRectangle(outline, 0.0, 1).topLeft(), QPointF(76, 50));
    QCOMPARE(PDFAppEditContentReadingOrderService::getBadgeRectangle(outline, 90.0, 1).topLeft(), QPointF(100, 50));
    QVERIFY(PDFAppEditContentReadingOrderService::getBadgeRectangle(outline, 0.0, 10).width() > PDFAppEditContentReadingOrderService::getBadgeRectangle(outline, 0.0, 1).width());

    // On the canvas at 100 % and 400 %: A at x 10 (inside at 100 %: 10 px from the edge, outside at 400 %), B at x 40
    TagTestSetup setup(TagTestFixtures::order(), true);
    QVERIFY(setup.open());
    TAG_TEST_REQUIRE(TagTestReady::isClassify(setup), "PDFContentTagging::classify");
    setup.setOption(PDFAppEditContentOptions::SHOW_READING_ORDER, true);
    for (const qreal zoom : { 1.0, 4.0 })
    {
        setup.setZoom(zoom);
        const QTransform pageToView = setup.view()->viewportTransform();
        const QRectF outlineA = setup.order()->getOutlineRectangle(0, pageToView);
        const QRectF outlineB = setup.order()->getOutlineRectangle(1, pageToView);
        const QRectF badgeA = setup.order()->getBadgeRectangle(0, pageToView);
        const QRectF badgeB = setup.order()->getBadgeRectangle(1, pageToView);
        QCOMPARE(badgeB.left(), outlineB.left() - 24.0);
        QCOMPARE(badgeB.top(), outlineB.top());
        QCOMPARE(badgeA.left(), zoom == 1.0 ? outlineA.left() : outlineA.left() - 24.0);
        QCOMPARE(badgeA.top(), outlineA.top());
    }
}

void AppToolContentTagTest::orderHiddenInPreview()
{
    // Preview: the service holds no item and the overlay paints nothing - the place of the badge has no accent pixel
    TagTestSetup setup(TagTestFixtures::order(), true);
    QVERIFY(setup.open());
    TAG_TEST_REQUIRE(TagTestReady::isClassify(setup), "PDFContentTagging::classify");
    setup.setOption(PDFAppEditContentOptions::SHOW_READING_ORDER, true);

    const QColor accent = PDFThemeManager::getInstance()->getColor(PDFThemeColors::BgAccent);
    const QRectF badge = setup.order()->getBadgeRectangle(1, setup.view()->viewportTransform());
    const QPoint sample(int(badge.left()) + 2, int(badge.center().y()));
    auto isAccent = [&setup, &accent, &sample]()
    {
        const QColor color = setup.view()->viewport()->grab().toImage().pixelColor(sample);
        return qAbs(color.red() - accent.red()) < 12 && qAbs(color.green() - accent.green()) < 12 && qAbs(color.blue() - accent.blue()) < 12;
    };
    QVERIFY(isAccent());

    setup.context->setPreviewActive(true);
    setup.settle();
    QVERIFY(!setup.order()->isShown());
    QVERIFY(setup.order()->getItems().empty());
    QVERIFY(!isAccent());
}

void AppToolContentTagTest::orderNotWritten()
{
    // The numbers are no content: Apply with the reading order on writes the same content streams as with it off
    TagTestSetup setup(TagTestFixtures::order(), true);
    QVERIFY(setup.open());
    QVERIFY(setup.context->execute(PDFContentCommandFactory::createTransform({ setup.paths()[0] }, QTransform::fromTranslate(5, 0))));

    auto writtenContent = [&setup]()
    {
        const PDFContentEditSnapshotPointer snapshot = setup.session()->createSnapshot();
        PDFDocumentBuilder builder(setup.session()->getDocument());
        const PDFContentWriteResult result = PDFContentDocumentWriter::write(setup.session()->getDocument(), *snapshot, &builder, PDFContentDocumentWriter::Options(), nullptr, nullptr);
        const PDFDocument written = builder.build();
        const PDFObject contents = written.getObject(written.getCatalog()->getPage(0)->getContents());
        return result.isSuccess() && contents.isStream() ? written.getDecodedStream(contents.getStream()) : QByteArray();
    };
    setup.setOption(PDFAppEditContentOptions::SHOW_READING_ORDER, true);
    const QByteArray withNumbers = writtenContent();
    setup.setOption(PDFAppEditContentOptions::SHOW_READING_ORDER, false);
    const QByteArray withoutNumbers = writtenContent();
    QVERIFY(!withNumbers.isEmpty());
    QCOMPARE(withNumbers, withoutNumbers);
    QCOMPARE(setup.undoCount(), size_t(1));
}

void AppToolContentTagTest::orderNotInIsolation()
{
    // Inside of a form (a level of the isolation) the numbers are not shown; back on the page they are
    TagTestSetup setup(TagTestDocument::create(TagTestDocument::sequence("P", 0, 100, 100, 40, 20) + QByteArray("/Fm1 Do\n"),
                                               { TagTestDocument::element("Document", "Document", -1, { TagTestDocument::child(1) }), TagTestDocument::element("P", "P", 0, { 0 }) },
                                               Documents::DictionaryEntries(), true),
                       true);
    QVERIFY(setup.open());
    TAG_TEST_REQUIRE(TagTestReady::isClassify(setup), "PDFContentTagging::classify");
    setup.setOption(PDFAppEditContentOptions::SHOW_READING_ORDER, true);
    QVERIFY(setup.order()->isShown());

    const std::vector<PDFContentNodeReference> uses = Documents::findNodeReferences(setup.context->getContainer(), PDFContentNodeKind::FormUse);
    const PDFContentContainerKey formKey = PDFContentContainerKey::createForm(setup.context->getContainer()->getNode(uses.front().node)->getData().xobject);
    QString errorText;
    QVERIFY(setup.session()->loadContainer(formKey, nullptr, &errorText));
    PDFAppEditContentIsolationLevel level;
    level.root = PDFContentNodeReference{ formKey, setup.session()->getContainer(formKey)->getRoot()->getId() };
    level.entry = uses.front();
    setup.context->setIsolationPath({ level });
    setup.settle();
    QVERIFY(!setup.order()->isShown());
    QVERIFY(setup.order()->getItems().empty());

    setup.context->setIsolationPath({ });
    setup.settle();
    QVERIFY(setup.order()->isShown());
}

void AppToolContentTagTest::orderBound()
{
    // The bound lowered to 2 (the hook of the service): two numbers, the card counts all five, the status text says it
    TagTestSetup setup(TagTestFixtures::five(), true);
    QVERIFY(setup.open());
    TAG_TEST_REQUIRE(TagTestReady::isClassify(setup), "PDFContentTagging::classify");
    setup.order()->setMaximumNumbers(2);
    setup.setOption(PDFAppEditContentOptions::SHOW_READING_ORDER, true);

    QCOMPARE(setup.order()->getItems().size(), size_t(2));
    QCOMPARE(setup.order()->getItemCount(), size_t(5));
    QVERIFY(setup.order()->isBounded());
    QCOMPARE(setup.find<PDFLabel>(QStringLiteral("editContentReadingOrderItems"))->text(), QStringLiteral("5"));
    QCOMPARE(setup.context->getPartStatusText(true),
             QStringLiteral("Reading order is shown · the numbers follow the structure tree · drag a number or a tag to change the order · the first 2 numbers are shown"));
}

void AppToolContentTagTest::orderRecomputedAfterMoveTag()
{
    // MoveTag of B before A (a command of the tree): the numbers follow the new tree
    TagTestSetup setup(TagTestFixtures::order(), true);
    QVERIFY(setup.open());
    TAG_TEST_REQUIRE(TagTestReady::isClassify(setup), "PDFContentTagging::classify");
    TAG_TEST_REQUIRE(TagTestReady::isCommand(), "PDFContentStructureCommands::createMoveTag");
    setup.setOption(PDFAppEditContentOptions::SHOW_READING_ORDER, true);
    const ElementId a = setup.element(QStringLiteral("A"));
    const ElementId b = setup.element(QStringLiteral("B"));
    QCOMPARE(setup.order()->getItems()[0].element, a);

    QVERIFY(setup.context->execute(PDFContentStructureCommands::createMoveTag({ b }, setup.element(QStringLiteral("Document")), 0)));
    setup.settle();
    QCOMPARE(setup.order()->getItems()[0].element, b);
    QCOMPARE(setup.order()->getItems()[1].element, a);
}

void AppToolContentTagTest::orderOffComputesNothing()
{
    // The option off: nothing is computed (no item, the content not asked)
    TagTestSetup setup(TagTestFixtures::order(), true);
    QVERIFY(setup.open());
    QVERIFY(!setup.order()->isOn());
    QVERIFY(setup.order()->getItems().empty());
    QVERIFY(!setup.order()->isContentKnown());
    QCOMPARE(setup.order()->getItemCount(), size_t(0));

    setup.setOption(PDFAppEditContentOptions::SHOW_READING_ORDER, true);
    QVERIFY(setup.order()->isContentKnown());
}

void AppToolContentTagTest::orderCardShownAlone()
{
    // The reading order on and nothing selected: the card of the reading order alone; an object selected: it goes
    TagTestSetup setup(TagTestFixtures::order());
    QVERIFY(setup.open());
    setup.setOption(PDFAppEditContentOptions::SHOW_READING_ORDER, true);
    QCOMPARE(setup.cards(), QStringList({ QStringLiteral("reading-order") }));
    PDFAppEditContentCard* card = setup.stack->getCard(QStringLiteral("reading-order"));
    QCOMPARE(card->getSections()[0]->getTitle(), QStringLiteral("Selection"));
    QCOMPARE(card->getSections()[1]->getTitle(), QStringLiteral("On this page"));
    QCOMPARE(setup.find<PDFLabel>(QStringLiteral("editContentReadingOrderTitle"))->text(), QStringLiteral("Reading order"));

    setup.context->getSelection()->setNode(setup.paths()[0]);
    setup.settle();
    QVERIFY(!setup.cards().contains(QStringLiteral("reading-order")));
}

void AppToolContentTagTest::orderCardCounts()
{
    // A page like the frame: ten tagged paragraphs, four objects of three artifacts, nothing untagged: 10 / 4 / 0
    QByteArray content;
    std::vector<TagTestElement> elements = { TagTestDocument::element("Document", "Document", -1, { }) };
    for (int i = 0; i < 10; ++i)
    {
        content += TagTestDocument::sequence("P", i, 40, 180 - 15 * i, 60, 10);
        elements.front().kids.push_back(TagTestDocument::child(i + 1));
        elements.push_back(TagTestDocument::element("P", "P", 0, { i }));
    }
    content += QByteArray("/Artifact BMC 0 0 5 5 re f 10 0 5 5 re f EMC /Artifact BMC 20 0 5 5 re f EMC /Artifact BMC 30 0 5 5 re f EMC\n");
    TagTestSetup setup(TagTestDocument::create(content, elements));
    QVERIFY(setup.open());
    TAG_TEST_REQUIRE(TagTestReady::isClassify(setup), "PDFContentTagging::classify");
    setup.setOption(PDFAppEditContentOptions::SHOW_READING_ORDER, true);

    QCOMPARE(setup.find<PDFLabel>(QStringLiteral("editContentReadingOrderItems"))->text(), QStringLiteral("10"));
    QCOMPARE(setup.find<PDFLabel>(QStringLiteral("editContentReadingOrderArtifacts"))->text(), QStringLiteral("4"));
    QCOMPARE(setup.find<PDFLabel>(QStringLiteral("editContentReadingOrderNotTagged"))->text(), QStringLiteral("0"));
}

void AppToolContentTagTest::orderActionToggles()
{
    // View > Reading order and the button of the tab are ONE checkable action of the option
    TagTestSetup setup(TagTestFixtures::order());
    QVERIFY(setup.open());
    const PDFAppEditContentActionEntry* entry = setup.action(PDFAppEditContentActionIds::VIEW_READING_ORDER);
    QVERIFY(entry);
    QVERIFY(entry->isCheckable());
    QCOMPARE(entry->getTitle(setup.context), QStringLiteral("Reading order"));
    QCOMPARE(entry->getDescription(setup.context), QStringLiteral("Numbers from the structure tree"));
    QVERIFY(PDFAppEditContentRegistry::findPlacement(entry->getPlacements(), QLatin1String(PDFAppEditContentMenuIds::VIEW)));
    QVERIFY(!entry->isChecked(setup.context));

    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::VIEW_READING_ORDER)));
    setup.settle();
    QVERIFY(setup.context->getOptions()->getBool(QLatin1String(PDFAppEditContentOptions::SHOW_READING_ORDER)));
    QVERIFY(entry->isChecked(setup.context));

    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::VIEW_READING_ORDER)));
    setup.settle();
    QVERIFY(!entry->isChecked(setup.context));
}

void AppToolContentTagTest::orderDragUp()
{
    // The place of a drag: 5 onto 2 (upwards) is right BEFORE E2, 2 onto 5 (downwards) right AFTER E5 - counted among
    // the children as they are without the dragged element (contract 10)
    TagTestSetup setup(TagTestFixtures::five(), true);
    QVERIFY(setup.open());
    const ElementId document = setup.element(QStringLiteral("Document"));
    ElementId parent = -1;
    PDFInteger position = -1;
    QVERIFY(PDFAppEditContentReadingOrderService::getMovePlace(*setup.model(), setup.element(QStringLiteral("E5")), setup.element(QStringLiteral("E2")), false, &parent, &position));
    QCOMPARE(parent, document);
    QCOMPARE(position, PDFInteger(1));

    // The gesture on the canvas: one MoveTag, the element of 5 right before that of 2 - it takes the number 2
    TAG_TEST_REQUIRE(TagTestReady::isClassify(setup), "PDFContentTagging::classify");
    TAG_TEST_REQUIRE(TagTestReady::isCommand(), "PDFContentStructureCommands::createMoveTag");
    setup.setOption(PDFAppEditContentOptions::SHOW_READING_ORDER, true);
    setup.dragNumber(4, 1);
    QCOMPARE(setup.undoCount(), size_t(1));
    QCOMPARE(setup.childTitles(document), QStringList({ QStringLiteral("E1"), QStringLiteral("E5"), QStringLiteral("E2"), QStringLiteral("E3"), QStringLiteral("E4") }));
    QCOMPARE(setup.order()->getItems()[1].element, setup.element(QStringLiteral("E5")));
}

void AppToolContentTagTest::orderDragDown()
{
    TagTestSetup setup(TagTestFixtures::five(), true);
    QVERIFY(setup.open());
    const ElementId document = setup.element(QStringLiteral("Document"));
    ElementId parent = -1;
    PDFInteger position = -1;
    QVERIFY(PDFAppEditContentReadingOrderService::getMovePlace(*setup.model(), setup.element(QStringLiteral("E2")), setup.element(QStringLiteral("E5")), true, &parent, &position));
    QCOMPARE(parent, document);
    QCOMPARE(position, PDFInteger(4));
    QVERIFY(!PDFAppEditContentReadingOrderService::getMovePlace(*setup.model(), setup.element(QStringLiteral("E2")), setup.element(QStringLiteral("E2")), true, &parent, &position));

    // 2 onto 5: right after E5 - the dragged item takes the number 5
    TAG_TEST_REQUIRE(TagTestReady::isClassify(setup), "PDFContentTagging::classify");
    TAG_TEST_REQUIRE(TagTestReady::isCommand(), "PDFContentStructureCommands::createMoveTag");
    setup.setOption(PDFAppEditContentOptions::SHOW_READING_ORDER, true);
    setup.dragNumber(1, 4);
    QCOMPARE(setup.undoCount(), size_t(1));
    QCOMPARE(setup.childTitles(document), QStringList({ QStringLiteral("E1"), QStringLiteral("E3"), QStringLiteral("E4"), QStringLiteral("E5"), QStringLiteral("E2") }));
}

void AppToolContentTagTest::orderDragIntoOwnChildRefused()
{
    // P (1) dragged onto its child Span (2): the core refuses (a tag cannot be moved into itself); the refusal is told
    // as every refusal, the tree stays
    TagTestSetup setup(TagTestFixtures::nested(), true);
    QVERIFY(setup.open());
    TAG_TEST_REQUIRE(TagTestReady::isClassify(setup), "PDFContentTagging::classify");
    TAG_TEST_REQUIRE(TagTestReady::isCommand(), "PDFContentStructureCommands::createMoveTag");
    setup.setOption(PDFAppEditContentOptions::SHOW_READING_ORDER, true);
    QCOMPARE(setup.order()->getItems().size(), size_t(2));
    QSignalSpy refused(setup.context.data(), &PDFAppEditContentContext::commandRefused);

    setup.dragNumber(0, 1);
    QCOMPARE(refused.count(), 1);
    QCOMPARE(setup.undoCount(), size_t(0));
    QCOMPARE(setup.childTitles(setup.element(QStringLiteral("Part"))), QStringList({ QStringLiteral("P") }));
}

void AppToolContentTagTest::orderDragCanceledByEsc()
{
    // Esc during the drag of a number: the gesture ends, the release changes nothing
    TagTestSetup setup(TagTestFixtures::five(), true);
    QVERIFY(setup.open());
    TAG_TEST_REQUIRE(TagTestReady::isClassify(setup), "PDFContentTagging::classify");
    setup.setOption(PDFAppEditContentOptions::SHOW_READING_ORDER, true);

    setup.dragNumber(4, 1, false);
    QVERIFY(setup.order()->isDragging());
    QCOMPARE(setup.order()->getDragTarget(), 1);
    QVERIFY(setup.context->getToolController()->cancel());
    QVERIFY(!setup.order()->isDragging());
    setup.sendMouse(QEvent::MouseButtonRelease, setup.badge(1), Qt::LeftButton, Qt::NoButton);
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(0));
}

void AppToolContentTagTest::orderDragCanceledByModelChange()
{
    // A command during the drag (an undo, a key): the gesture ends, the release changes nothing in the tree
    TagTestSetup setup(TagTestFixtures::five(), true);
    QVERIFY(setup.open());
    TAG_TEST_REQUIRE(TagTestReady::isClassify(setup), "PDFContentTagging::classify");
    TAG_TEST_REQUIRE(TagTestReady::isCommand(), "PDFContentStructureCommands::createMoveTag");
    setup.setOption(PDFAppEditContentOptions::SHOW_READING_ORDER, true);
    const QPoint target = setup.badge(1);

    setup.dragNumber(4, 1, false);
    QVERIFY(setup.order()->isDragging());
    QVERIFY(setup.context->execute(PDFContentCommandFactory::createTransform({ setup.paths()[0] }, QTransform::fromTranslate(1, 0))));
    setup.sendMouse(QEvent::MouseButtonRelease, target, Qt::LeftButton, Qt::NoButton);
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(1));
    QCOMPARE(setup.childTitles(setup.element(QStringLiteral("Document"))),
             QStringList({ QStringLiteral("E1"), QStringLiteral("E2"), QStringLiteral("E3"), QStringLiteral("E4"), QStringLiteral("E5") }));
}

void AppToolContentTagTest::orderClickSelectsTag()
{
    // A click on the badge 1 without a move: its element is the structure selection, the card Tag stands instead of the
    // card of the reading order
    TagTestSetup setup(TagTestFixtures::order(), true);
    QVERIFY(setup.open());
    TAG_TEST_REQUIRE(TagTestReady::isClassify(setup), "PDFContentTagging::classify");
    setup.setOption(PDFAppEditContentOptions::SHOW_READING_ORDER, true);

    const QPoint badge = setup.badge(0);
    setup.sendMouse(QEvent::MouseButtonPress, badge, Qt::LeftButton, Qt::LeftButton);
    setup.sendMouse(QEvent::MouseButtonRelease, badge, Qt::LeftButton, Qt::NoButton);
    setup.settle();
    QCOMPARE(setup.context->getStructureSelection(), PDFAppEditContentStructureSelection::createElements({ setup.element(QStringLiteral("A")) }));
    QCOMPARE(setup.cards(), QStringList({ QStringLiteral("tag") }));
    QVERIFY(setup.context->getSelection()->isEmpty());
}

// ---------------------------------------------------------------------------------------------------------------------
//  After the reviews R26, R27
// ---------------------------------------------------------------------------------------------------------------------

void AppToolContentTagTest::tagNodesOneWalkForManyTags()
{
    // R26-1: the content of the selected tags is not classified per tag - a change of the structure selection to 100
    // tags costs as many walks of the container (PDFContentTagging::getContainerWalkCount) as a change to one tag
    QByteArray content;
    std::vector<TagTestElement> elements = { TagTestDocument::element("Document", "Document", -1, { }) };
    for (int i = 0; i < 110; ++i)
    {
        content += TagTestDocument::sequence("P", i, 10 + (i % 10) * 18, 10 + (i / 10) * 16, 15, 10);
        elements.front().kids.push_back(TagTestDocument::child(i + 1));
        elements.push_back(TagTestDocument::element("P", QByteArray("E").append(QByteArray::number(i)).constData(), 0, { i }));
    }
    TagTestSetup setup(TagTestDocument::create(content, elements));
    QVERIFY(setup.open());
    std::vector<ElementId> tags;
    for (int i = 0; i < 110; ++i)
    {
        tags.push_back(setup.element(QStringLiteral("E%1").arg(i)));
    }
    TAG_TEST_REQUIRE(TagTestReady::isNodesOfElement(setup, tags.front()), "PDFContentTagging::getNodesOfElement");
    setup.selectElements({ tags[0] });

    const quint64 beforeOne = PDFContentTagging::getContainerWalkCount();
    setup.selectElements({ tags[1] });
    const quint64 one = PDFContentTagging::getContainerWalkCount() - beforeOne;

    const quint64 beforeMany = PDFContentTagging::getContainerWalkCount();
    setup.selectElements(std::vector<ElementId>(tags.begin() + 2, tags.begin() + 102));
    const quint64 many = PDFContentTagging::getContainerWalkCount() - beforeMany;
    QCOMPARE(many, one);

    // The nodes are those of the 100 tags all the same (the outline: one box per object)
    QCOMPARE(setup.service()->getOutlines().size(), size_t(100));
}

void AppToolContentTagTest::tagCardEscRestoresFields()
{
    // R26-3 (contract 9: "Esc restores it"): Esc in a typed field and in the editable combo Language is taken by the card
    // (the ShortcutOverride is accepted, so the Esc of the tool does not leave it) and restores the value; no command
    TagTestSetup setup(TagTestFixtures::basic());
    QVERIFY(setup.open());
    setup.selectElements({ setup.element(QStringLiteral("Figure")) });

    QLineEdit* alternate = setup.field("editContentTagAlternateText");
    alternate->selectAll();
    QTest::keyClicks(alternate, QStringLiteral("Typed"));
    QVERIFY(alternate->isModified());
    QKeyEvent alternateOverride(QEvent::ShortcutOverride, Qt::Key_Escape, Qt::NoModifier);
    alternateOverride.ignore();
    QApplication::sendEvent(alternate, &alternateOverride);
    QVERIFY(alternateOverride.isAccepted());
    QKeyEvent alternatePress(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(alternate, &alternatePress);
    QCOMPARE(alternate->text(), QStringLiteral("Bar chart"));
    QVERIFY(!alternate->isModified());

    // The combo has the focus itself (its line edit is its focus proxy): the keys come to the combo
    PDFComboBox* language = setup.find<PDFComboBox>(QStringLiteral("editContentTagLanguage"));
    language->lineEdit()->selectAll();
    QTest::keyClicks(language->lineEdit(), QStringLiteral("de"));
    QVERIFY(language->lineEdit()->isModified());
    QKeyEvent languageOverride(QEvent::ShortcutOverride, Qt::Key_Escape, Qt::NoModifier);
    languageOverride.ignore();
    QApplication::sendEvent(language, &languageOverride);
    QVERIFY(languageOverride.isAccepted());
    QKeyEvent languagePress(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(language, &languagePress);
    QCOMPARE(language->lineEdit()->text(), QStringLiteral("English (en-US)"));
    QVERIFY(!language->lineEdit()->isModified());
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(0));
    QCOMPARE(setup.get(setup.element(QStringLiteral("Figure")))->language.value_or(QString()), QStringLiteral("en-US"));
}

void AppToolContentTagTest::tagCardFocusTexts()
{
    // R27-6: the status texts of the focus of Language ("type its code") and of the group Table ("Table attributes of
    // the tag")
    TagTestSetup setup(TagTestFixtures::basic());
    QVERIFY(setup.open());
    setup.selectElements({ setup.element(QStringLiteral("P")) });
    PDFAppEditContentCard* card = setup.stack->getCard(QStringLiteral("tag"));
    QVERIFY(card);
    QCOMPARE(card->getFocusStatusText(setup.find<PDFComboBox>(QStringLiteral("editContentTagLanguage"))),
             QStringLiteral("Language of the tag “P” · choose a language or type its code (en-US)"));

    TagTestSetup table(TagTestFixtures::table());
    QVERIFY(table.open());
    const ElementId cell = table.element(QStringLiteral("Cell 1"));
    TAG_TEST_REQUIRE(TagTestReady::isTable(table, cell), "PDFContentStructureModel::getTableAttributes");
    table.selectElements({ cell });
    QCOMPARE(table.stack->getCard(QStringLiteral("tag"))->getFocusStatusText(table.find<PDFSpinBox>(QStringLiteral("editContentTagRowSpan"))),
             QStringLiteral("Table attributes of the tag “TD” · for a screen reader"));
}

void AppToolContentTagTest::tableHeadersPerCell()
{
    // R26-4 (the decision of the coordinator): Cell 1 (no /Headers) and Cell 3 (/Headers [(nope)]) selected; a click on
    // "Name" adds ONLY that header to every cell - Cell 3 keeps (nope), which is partly checked; one step of undo. A
    // second click (now checked) removes only it: Cell 1 [], Cell 3 [(nope)]
    TagTestSetup setup(TagTestFixtures::table());
    QVERIFY(setup.open());
    const ElementId cell1 = setup.element(QStringLiteral("Cell 1"));
    const ElementId cell3 = setup.element(QStringLiteral("Cell 3"));
    const ElementId name = setup.element(QStringLiteral("Header 1"));
    TAG_TEST_REQUIRE(TagTestReady::isTable(setup, cell1), "PDFContentStructureModel::getTableAttributes");
    TAG_TEST_REQUIRE(TagTestReady::isCommand(), "PDFContentStructureCommands::createSetTagProperties");
    setup.selectElements({ cell1, cell3 });

    const auto box = [&setup](const QString& text) -> QCheckBox*
    {
        for (QCheckBox* candidate : setup.stack->findChildren<QCheckBox*>(QStringLiteral("editContentTagHeader")))
        {
            if (!PDFDeferredDeletion::isRetired(candidate) && candidate->text() == text)
            {
                return candidate;
            }
        }
        return nullptr;
    };
    QVERIFY(box(QStringLiteral("Name")) && box(QStringLiteral("Missing header (nope)")));
    QCOMPARE(box(QStringLiteral("Missing header (nope)"))->checkState(), Qt::PartiallyChecked);
    QCOMPARE(box(QStringLiteral("Name"))->checkState(), Qt::Unchecked);

    box(QStringLiteral("Name"))->click();
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(1));
    const std::vector<PDFContentTableHeader> headers1 = setup.model()->getTableAttributes(cell1).headers;
    const std::vector<PDFContentTableHeader> headers3 = setup.model()->getTableAttributes(cell3).headers;
    QCOMPARE(headers1.size(), size_t(1));
    QCOMPARE(headers1[0].element, name);
    QCOMPARE(headers3.size(), size_t(2));
    QCOMPARE(headers3[0].identifier, QByteArray("nope"));
    QCOMPARE(headers3[0].element, ElementId(-1));
    QCOMPARE(headers3[1].element, name);

    QVERIFY(box(QStringLiteral("Name")));
    QCOMPARE(box(QStringLiteral("Name"))->checkState(), Qt::Checked);
    box(QStringLiteral("Name"))->click();
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(2));
    QVERIFY(setup.model()->getTableAttributes(cell1).headers.empty());
    QCOMPARE(setup.model()->getTableAttributes(cell3).headers.size(), size_t(1));
    QCOMPARE(setup.model()->getTableAttributes(cell3).headers[0].identifier, QByteArray("nope"));

    QVERIFY(setup.session()->undo().has_value());
    setup.settle();
    QCOMPARE(setup.model()->getTableAttributes(cell1).headers.size(), size_t(1));
    QCOMPARE(setup.model()->getTableAttributes(cell3).headers.size(), size_t(2));
}

void AppToolContentTagTest::tableHeadersOtherNote()
{
    // R27-6: Inner is the only header cell of the nested table and it is the selected cell - "The table has no other
    // header cell." (not "no header cell")
    TagTestSetup setup(TagTestFixtures::table());
    QVERIFY(setup.open());
    const ElementId inner = setup.element(QStringLiteral("Inner"));
    TAG_TEST_REQUIRE(TagTestReady::isTable(setup, inner), "PDFContentStructureModel::getTableAttributes");
    setup.selectElements({ inner });
    PDFLabel* note = setup.find<PDFLabel>(QStringLiteral("editContentTagHeadersNote"));
    QVERIFY(note && note->isVisibleTo(setup.stack));
    QCOMPARE(note->text(), QStringLiteral("The table has no other header cell."));
}

void AppToolContentTagTest::artifactCardNames()
{
    // R27-6: the names of the artifacts as one sentence-case list (frame -structure-artifact), a repeated name once with
    // its count: two generic artifacts of a path each and a page number - "Path ×2, page number"
    TagTestSetup setup(TagTestDocument::create(QByteArray("/Artifact BMC 0 0 5 5 re f EMC /Artifact BMC 20 0 5 5 re f EMC "
                                                          "/Artifact << /Type /Pagination /Subtype /PageNum >> BDC 30 0 5 5 re f EMC\n"), { }));
    QVERIFY(setup.open());
    TAG_TEST_REQUIRE(TagTestReady::isClassify(setup), "PDFContentTagging::classify");
    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createArtifacts());
    setup.settle();
    QCOMPARE(setup.find<PDFLabel>(QStringLiteral("editContentArtifactNames"))->text(), QStringLiteral("Path ×2, page number"));

    // The fixture with a header (Pagination / Header) and a layout artifact
    TagTestSetup artifacts(TagTestFixtures::artifacts());
    QVERIFY(artifacts.open());
    artifacts.context->setStructureSelection(PDFAppEditContentStructureSelection::createArtifacts());
    artifacts.settle();
    QCOMPARE(artifacts.find<PDFLabel>(QStringLiteral("editContentArtifactNames"))->text(), QStringLiteral("Header, layout"));
}

void AppToolContentTagTest::tagRowNotes()
{
    // R27-1, R27-2: the row Tag stands open right under the row Layer (no link of the card); under it the notes of the
    // frames - -text-new-box (an object, which the tagged document has not tagged), -image-selected (a Figure without
    // /Alt) - outside of the tabs Structure and Layers; the tab Layers shows the note of the layers instead
    TagTestElement figure = TagTestDocument::element("Figure", "F", 0, { 0 });
    TagTestElement chart = TagTestDocument::element("Figure", "G", 0, { 1 });
    chart.alt = QStringLiteral("Chart");
    TagTestSetup setup(TagTestDocument::create(TagTestDocument::sequence("Figure", 0, 10, 150, 60, 20) + TagTestDocument::sequence("Figure", 1, 10, 100, 60, 20) +
                                               QByteArray("120 20 30 30 re f\n"),
                                               { TagTestDocument::element("Document", "Document", -1, { TagTestDocument::child(1), TagTestDocument::child(2) }), figure, chart }),
                       false, true);
    QVERIFY(setup.open());
    const std::vector<PDFContentNodeReference> paths = setup.paths();
    TAG_TEST_REQUIRE(TagTestReady::isTagOfNode(setup, paths[0]), "PDFContentTagging::getTagOfNode");
    setup.setOption(PDFAppEditContentOptions::LEFT_TAB, QString::fromLatin1(PDFAppEditContentTabEntry::TAB_OBJECTS));
    const auto note = [&setup]() { PDFLabel* label = setup.find<PDFLabel>(QStringLiteral("editContentTagRowNote")); return (label && label->isVisibleTo(setup.stack)) ? label->text() : QString(); };
    const auto layerNote = [&setup]() { QWidget* label = setup.find<QWidget>(QStringLiteral("editContentLayerAndTagNote")); return label && label->isVisibleTo(setup.stack); };
    // R30-3 (the decision of the coordinator): the session cannot tell a new object from one the document had - the
    // sentence of the frame -text-new-box with "This content is" for its "New content is"
    const QString newContent = QStringLiteral("This content is not tagged. Tag it here or in the Structure tab; until then the Structure tab lists it under Not tagged.");
    const QString needsAlt = QStringLiteral("A figure needs an alternate text. Add it in the Structure tab.");

    setup.context->getSelection()->setNode(paths[2]);
    setup.settle();
    PDFAppEditContentCard* card = setup.stack->getCard(QLatin1String(PDFAppEditContentCardIds::LAYER_AND_TAG));
    QVERIFY(card);
    QVERIFY(!card->getSections().front()->isExpandable());
    QVERIFY(setup.find<PDFComboBox>(QStringLiteral("editContentTagRowCombo"))->isVisibleTo(setup.stack));
    QCOMPARE(note(), newContent);
    QVERIFY(!layerNote());

    setup.context->getSelection()->setNode(paths[0]);
    setup.settle();
    QCOMPARE(note(), needsAlt);
    setup.context->getSelection()->setNode(paths[1]);
    setup.settle();
    QCOMPARE(note(), QString());
    setup.context->getSelection()->setNodes({ paths[0], paths[2] });
    setup.settle();
    QCOMPARE(note(), QString());

    setup.context->getSelection()->setNode(paths[2]);
    setup.setOption(PDFAppEditContentOptions::LEFT_TAB, QString::fromLatin1(PDFAppEditContentTabEntry::TAB_STRUCTURE));
    QCOMPARE(note(), QString());
    setup.setOption(PDFAppEditContentOptions::LEFT_TAB, QString::fromLatin1(PDFAppEditContentTabEntry::TAB_LAYERS));
    QCOMPARE(note(), QString());
    QVERIFY(layerNote());
    setup.setOption(PDFAppEditContentOptions::LEFT_TAB, QString::fromLatin1(PDFAppEditContentTabEntry::TAB_OBJECTS));
    QCOMPARE(note(), newContent);
    QVERIFY(!layerNote());
}

void AppToolContentTagTest::tagAsMenuPosition()
{
    // R27-8: the menu Tag as... 4 px below its button, its leading edge at the leading edge of the button - the left
    // edges left to right, the right edges right to left (QMenu::popup mirrors only a position at the pointer)
    QWidget window;
    QPushButton* button = new QPushButton(QStringLiteral("Tag as…"), &window);
    window.resize(400, 120);
    button->setGeometry(100, 20, 112, 36);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    const QSize menu(240, 348);
    QCOMPARE(PDFAppEditContentTagCards::getMenuPosition(button, menu), button->mapToGlobal(QPoint(0, 40)));
    window.setLayoutDirection(Qt::RightToLeft);
    QVERIFY(button->isRightToLeft());
    QCOMPARE(PDFAppEditContentTagCards::getMenuPosition(button, menu), button->mapToGlobal(QPoint(112, 40)) - QPoint(240, 0));
}

void AppToolContentTagTest::orderDoubleClickOnBadge()
{
    // R26-5: a form drawn large (4 x its square 5 5 20 20: 20 ... 100) and a tagged P at 40 60 20 20; the badge of P
    // stands 24 px left of P (x 16 ... 32 at 100 %) over the form. A double click on the form away from the badge opens it
    // (isolationRequested); a double click on the badge opens nothing - it selects the tag
    TagTestSetup setup(TagTestDocument::create(QByteArray("q 4 0 0 4 0 0 cm /Fm1 Do Q\n") + TagTestDocument::sequence("P", 0, 40, 60, 20, 20),
                                               { TagTestDocument::element("Document", "Document", -1, { TagTestDocument::child(1) }), TagTestDocument::element("P", "P", 0, { 0 }) },
                                               Documents::DictionaryEntries(), true),
                       true);
    QVERIFY(setup.open());
    TAG_TEST_REQUIRE(TagTestReady::isClassify(setup), "PDFContentTagging::classify");
    setup.setOption(PDFAppEditContentOptions::SHOW_READING_ORDER, true);
    QCOMPARE(setup.order()->getItems().size(), size_t(1));
    QSignalSpy isolation(setup.context.data(), &PDFAppEditContentContext::isolationRequested);
    const auto doubleClick = [&setup](const QPoint& point)
    {
        setup.sendMouse(QEvent::MouseButtonPress, point, Qt::LeftButton, Qt::LeftButton);
        setup.sendMouse(QEvent::MouseButtonRelease, point, Qt::LeftButton, Qt::NoButton);
        setup.sendMouse(QEvent::MouseButtonDblClick, point, Qt::LeftButton, Qt::LeftButton);
        setup.sendMouse(QEvent::MouseButtonRelease, point, Qt::LeftButton, Qt::NoButton);
        setup.settle();
    };

    doubleClick(setup.view()->mapFromScene(QPointF(90.0, 30.0)));
    QCOMPARE(isolation.count(), 1);

    const QPoint badge = setup.badge(0);
    QVERIFY(setup.order()->getItemAt(badge) == 0);
    doubleClick(badge);
    QCOMPARE(isolation.count(), 1);
    QCOMPARE(setup.context->getStructureSelection(), PDFAppEditContentStructureSelection::createElements({ setup.element(QStringLiteral("P")) }));
}

void AppToolContentTagTest::orderNumberTextLocale()
{
    // R26-7: the number of a badge by PDFAppLocale - "1,234" in English (United States), the Arabic-Indic digits of
    // Arabic (Egypt) for 12 (U+0661 U+0662)
    pdftest::AppSystemLocaleGuard guard(QLocale(QLocale::English, QLocale::UnitedStates));
    PDFAppLocale::setUiLocale(QLocale(QLocale::English, QLocale::UnitedStates));
    QCOMPARE(PDFAppEditContentReadingOrderService::getNumberText(1234), QStringLiteral("1,234"));
    PDFAppLocale::setUiLocale(QLocale(QLocale::Arabic, QLocale::Egypt));
    QCOMPARE(PDFAppEditContentReadingOrderService::getNumberText(12), QString::fromUtf16(u"١٢"));
}

void AppToolContentTagTest::orderDragStatusText()
{
    // R27-6: Document > [A (P), F (Figure) > C (Caption)]: numbers A 1, F 2, C 3. A dragged onto F (downwards) lands
    // AFTER the subtree of F and takes the number 3, not 2 - the status text names the place, no number
    TagTestSetup setup(TagTestDocument::create(TagTestDocument::sequence("P", 0, 10, 150, 60, 20) + TagTestDocument::sequence("Figure", 1, 10, 100, 60, 30) +
                                               TagTestDocument::sequence("Caption", 2, 10, 60, 60, 10),
                                               { TagTestDocument::element("Document", "Document", -1, { TagTestDocument::child(1), TagTestDocument::child(2) }),
                                                 TagTestDocument::element("P", "A", 0, { 0 }), TagTestDocument::element("Figure", "F", 0, { 1, TagTestDocument::child(3) }),
                                                 TagTestDocument::element("Caption", "C", 2, { 2 }) }),
                       true);
    QVERIFY(setup.open());
    TAG_TEST_REQUIRE(TagTestReady::isClassify(setup), "PDFContentTagging::classify");
    TAG_TEST_REQUIRE(TagTestReady::isCommand(), "PDFContentStructureCommands::createMoveTag");
    setup.setOption(PDFAppEditContentOptions::SHOW_READING_ORDER, true);
    QCOMPARE(setup.order()->getItems().size(), size_t(3));

    setup.dragNumber(0, 1, false);
    QCOMPARE(setup.order()->getDragTarget(), 1);
    QCOMPARE(setup.order()->getDragStatusText(), QStringLiteral("Moving the tag “P” after the tag “Figure” · release to drop it · the reading order changes, the page does not"));
    setup.sendMouse(QEvent::MouseButtonRelease, setup.badge(1), Qt::LeftButton, Qt::NoButton);
    setup.settle();
    QCOMPARE(setup.undoCount(), size_t(1));
    QCOMPARE(setup.childTitles(setup.element(QStringLiteral("Document"))), QStringList({ QStringLiteral("F"), QStringLiteral("A") }));
    QCOMPARE(setup.order()->getItems()[2].element, setup.element(QStringLiteral("A")));

    // A (now 3) onto F (now 1), upwards: before the tag of F
    setup.dragNumber(2, 0, false);
    QCOMPARE(setup.order()->getDragStatusText(), QStringLiteral("Moving the tag “P” before the tag “Figure” · release to drop it · the reading order changes, the page does not"));
    QVERIFY(setup.context->getToolController()->cancel());
}

/// The texts of the rows of the choice Headers, which are not retired
class TagTestHeaders
{
public:
    TagTestHeaders() = delete;

    static QStringList texts(const TagTestSetup& setup)
    {
        QStringList result;
        for (const QCheckBox* box : setup.stack->findChildren<QCheckBox*>(QStringLiteral("editContentTagHeader")))
        {
            if (!PDFDeferredDeletion::isRetired(box))
            {
                result << box->text();
            }
        }
        return result;
    }
};

void AppToolContentTagTest::tableHeadersOwnSequenceText()
{
    // R30-2: two header cells marked inside of ONE text object on one line (contract 7: the text object is an object of
    // the item of each MCID) - each row shows the glyphs of its own sequence, "Name" and "Value", not the text of the
    // whole object. A header without content shows its /Alt, cut at 48 characters with "…" - never between the two
    // halves of a surrogate pair: 47 letters and U+1F600 (UTF-16 D83D DE00 at the characters 48 and 49) give the 47
    // letters and "…".
    QByteArray alt("\xFE\xFF", 2);
    for (int i = 0; i < 47; ++i)
    {
        alt.append('\0').append('a');
    }
    alt.append(QByteArray("\xD8\x3D\xDE\x00\x00\x62\x00\x62", 8));
    TagTestElement long1 = TagTestDocument::element("TH", "Header 3", 1, { });
    long1.altBytes = alt;

    TagTestSetup setup(TagTestDocument::create(QByteArray("BT /F1 8 Tf 10 172 Td /TH << /MCID 0 >> BDC (Name) Tj EMC /TH << /MCID 1 >> BDC (Value) Tj EMC ET\n") +
                                               TagTestDocument::sequence("TD", 2, 10, 150, 40, 10),
                                               { TagTestDocument::element("Table", "Table", -1, { TagTestDocument::child(1), TagTestDocument::child(5) }),   // 0
                                                 TagTestDocument::element("TR", "Row 1", 0, { TagTestDocument::child(2), TagTestDocument::child(3), TagTestDocument::child(4) }), // 1
                                                 TagTestDocument::element("TH", "Header 1", 1, { 0 }),                                                        // 2
                                                 TagTestDocument::element("TH", "Header 2", 1, { 1 }),                                                        // 3
                                                 long1,                                                                                                       // 4
                                                 TagTestDocument::element("TR", "Row 2", 0, { TagTestDocument::child(6) }),                                   // 5
                                                 TagTestDocument::element("TD", "Cell 1", 5, { 2 }) }));                                                      // 6
    QVERIFY(setup.open());
    const ElementId cell = setup.element(QStringLiteral("Cell 1"));
    TAG_TEST_REQUIRE(TagTestReady::isTable(setup, cell), "PDFContentStructureModel::getTableHeaderCells");
    setup.selectElements({ cell });
    QCOMPARE(TagTestHeaders::texts(setup), QStringList({ QStringLiteral("Name"), QStringLiteral("Value"), QString(47, QLatin1Char('a')) + QChar(0x2026) }));
}

void AppToolContentTagTest::tableHeadersTextLines()
{
    // R31-4: a space between the glyphs of a header cell only at a new line - a move of the text position, which is not
    // the advance of the previous glyph (ISO 32000-2, 9.4.4: after a glyph Tm = [1 0 0 1 tx ty] x Tm; 9.4.2: Td, T*,
    // Tm; 9.4.3: ' = T* and Tj), whatever the text matrix is:
    //   rotated by 90 degrees (0 1 -1 0 20 100 Tm): every glyph moves the position along y of the page - "Name";
    //   the vertical writing mode (/F2, /Identity-V: tx = 0, ty = w1 * Tfs): the glyphs go down the page - "AB";
    //   the same font, a Td across the text direction (10 0 Td, the next column) between two shows - "A B";
    //   two lines of one cell (0 -10 Td between two shows) - "First line", one space;
    //   a ' (a new line by T*, TL 10) - "One two";
    //   a TJ with a kerning number (30: a move of -0.24 of the text space, no glyph, 9.4.3) - "Value", no space.
    const QByteArray content = QByteArray("BT /F1 8 Tf 0 1 -1 0 20 100 Tm /TH << /MCID 0 >> BDC (Name) Tj EMC ET\n"
                                          "BT /F2 8 Tf 40 180 Td /TH << /MCID 1 >> BDC <00410042> Tj EMC ET\n"
                                          "BT /F2 8 Tf 60 180 Td /TH << /MCID 2 >> BDC <0041> Tj 10 0 Td <0042> Tj EMC ET\n"
                                          "BT /F1 8 Tf 90 180 Td /TH << /MCID 3 >> BDC (First) Tj 0 -10 Td (line) Tj EMC ET\n"
                                          "BT /F1 8 Tf 10 TL 130 180 Td /TH << /MCID 4 >> BDC (One) Tj (two) ' EMC ET\n"
                                          "BT /F1 8 Tf 160 180 Td /TH << /MCID 5 >> BDC [(Va) 30 (lue)] TJ EMC ET\n") +
                               TagTestDocument::sequence("TD", 6, 10, 20, 40, 10);
    std::vector<TagTestElement> elements = { TagTestDocument::element("Table", "Table", -1, { TagTestDocument::child(1), TagTestDocument::child(2) }),
                                             TagTestDocument::element("TR", "Row 1", 0, { }),
                                             TagTestDocument::element("TR", "Row 2", 0, { TagTestDocument::child(3) }),
                                             TagTestDocument::element("TD", "Cell 1", 2, { 6 }) };
    for (int i = 0; i < 6; ++i)
    {
        elements[1].kids.push_back(TagTestDocument::child(int(elements.size())));
        elements.push_back(TagTestDocument::element("TH", "", 1, { i }));
    }

    TagTestSetup setup(TagTestDocument::create(content, elements));
    QVERIFY(setup.open());
    const ElementId cell = setup.element(QStringLiteral("Cell 1"));
    TAG_TEST_REQUIRE(TagTestReady::isTable(setup, cell), "PDFContentStructureModel::getTableHeaderCells");
    setup.selectElements({ cell });
    QCOMPARE(TagTestHeaders::texts(setup), QStringList({ QStringLiteral("Name"), QStringLiteral("AB"), QStringLiteral("A B"), QStringLiteral("First line"),
                                                         QStringLiteral("One two"), QStringLiteral("Value") }));
}

void AppToolContentTagTest::tableHeadersTextCost()
{
    // R30-2: 1 000 header cells (MAXIMUM_HEADER_ROWS), each a sequence inside of one text object: the first update of
    // the card makes the 1 000 texts; another cell of the same table with the same content and model makes none (the
    // texts are kept); a new model (a title changed) makes them again - counted, not timed. R31-5: the items of the
    // header cells are found by ONE pass over the items of the page content per update, which makes texts (not a
    // search per row); an update served by the kept texts makes no pass
    QByteArray content("BT /F1 8 Tf 10 180 Td\n");
    std::vector<int> headerKids;
    std::vector<TagTestElement> elements = { TagTestDocument::element("Table", "Table", -1, { TagTestDocument::child(1), TagTestDocument::child(2) }),
                                             TagTestDocument::element("TR", "Row 1", 0, { }),
                                             TagTestDocument::element("TR", "Row 2", 0, { TagTestDocument::child(3), TagTestDocument::child(4) }),
                                             TagTestDocument::element("TD", "Cell 1", 2, { 1000 }),
                                             TagTestDocument::element("TD", "Cell 2", 2, { 1001 }) };
    for (int i = 0; i < 1000; ++i)
    {
        content += "/TH << /MCID " + QByteArray::number(i) + " >> BDC (H" + QByteArray::number(i) + ") Tj EMC\n";
        elements[1].kids.push_back(TagTestDocument::child(int(elements.size())));
        elements.push_back(TagTestDocument::element("TH", "", 1, { i }));
    }
    content += "ET\n" + TagTestDocument::sequence("TD", 1000, 10, 100, 40, 10) + TagTestDocument::sequence("TD", 1001, 60, 100, 40, 10);

    TagTestSetup setup(TagTestDocument::create(content, elements));
    QVERIFY(setup.open());
    const ElementId cell1 = setup.element(QStringLiteral("Cell 1"));
    const ElementId cell2 = setup.element(QStringLiteral("Cell 2"));
    TAG_TEST_REQUIRE(TagTestReady::isTable(setup, cell1), "PDFContentStructureModel::getTableHeaderCells");

    const quint64 before = PDFAppEditContentTagCards::getHeaderTextCount();
    const quint64 passesBefore = PDFAppEditContentTagCards::getHeaderItemPassCount();
    setup.selectElements({ cell1 });
    const QStringList texts = TagTestHeaders::texts(setup);
    QCOMPARE(texts.size(), qsizetype(1000));
    QCOMPARE(texts.front(), QStringLiteral("H0"));
    QCOMPARE(texts.back(), QStringLiteral("H999"));
    QCOMPARE(PDFAppEditContentTagCards::getHeaderTextCount() - before, quint64(1000));
    QCOMPARE(PDFAppEditContentTagCards::getHeaderItemPassCount() - passesBefore, quint64(1));

    const quint64 kept = PDFAppEditContentTagCards::getHeaderTextCount();
    const quint64 passesKept = PDFAppEditContentTagCards::getHeaderItemPassCount();
    setup.selectElements({ cell2 });
    QCOMPARE(TagTestHeaders::texts(setup).size(), qsizetype(1000));
    QCOMPARE(PDFAppEditContentTagCards::getHeaderTextCount(), kept);
    QCOMPARE(PDFAppEditContentTagCards::getHeaderItemPassCount(), passesKept);

    PDFContentStructureProperties properties;
    properties.title = QStringLiteral("Second cell");
    QVERIFY(setup.context->execute(PDFContentStructureCommands::createSetTagProperties({ cell2 }, properties)));
    setup.settle();
    QCOMPARE(PDFAppEditContentTagCards::getHeaderTextCount() - kept, quint64(1000));
    QCOMPARE(PDFAppEditContentTagCards::getHeaderItemPassCount() - passesKept, quint64(1));
}

QTEST_MAIN(AppToolContentTagTest)

#include "tst_apptoolcontenttagtest.moc"
