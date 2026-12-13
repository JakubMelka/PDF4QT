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

// Edit Content, stage E6.5: the objects of the page as accessible children of the canvas (the contract in the head of
// pdfappeditcontentaccessibleobjects.h; the rows are named in its item 9). A row is a client: it asks the
// QAccessibleInterface of the canvas and of its children directly - what a bridge of a platform would read - and
// catches the events by the update handler of QAccessible. No bridge exists on the offscreen platform.
//
// The documents are built here: B, the basic page [0 0 200 200] with a red rectangle 10 10 50 50, the text "AB" of the
// Type 3 font of the test documents (20 pt at 20 120: no system font is asked for) and an image of 2 x 2 pixels at
// 120 120; F, the full document, adds a path in a layer, a tagged path, a use of a form and a shading in a clip.
// Expected values come from the contract and from the geometry of these documents, never from a run.

#include "appdocumentfixture.h"
#include "apptoolshellfixture.h"
#include "contenttestdocuments.h"

#include "pdfappdocument.h"
#include "pdfappdocumenttab.h"
#include "pdfappeditcontentaccessibleobjects.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentitems.h"
#include "pdfappeditcontentpanels_objects.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontentview.h"
#include "pdfapptoolgui_content.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttoolshell.h"
#include "pdfthemecolors.h"
#include "pdfthememanager.h"
#include "pdfwidgetstyle.h"

#include "pdfcontentcommands.h"
#include "pdfcontentcommands_layers.h"
#include "pdfcontentcommands_text.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentlayers.h"
#include "pdfcontenttext.h"
#include "pdfdocumentbuilder.h"

#include <QAbstractButton>
#include <QAccessible>
#include <QApplication>
#include <QDir>
#include <QKeySequence>
#include <QMenu>
#include <QPointer>
#include <QScrollBar>
#include <QSignalSpy>
#include <QVBoxLayout>
#include <QtTest>

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

using Context = pdf::PDFAppEditContentContext;
using GUI = pdf::PDFAppToolGUIContent;
using Objects = pdf::PDFAppEditContentAccessibleObjects;
using NodeReference = pdf::PDFContentNodeReference;

/// The tool opened on a document of a row
class AccessibleObjectsTestOpened
{
public:
    pdf::PDFAppDocumentTab* tab = nullptr;
    QPointer<pdf::PDFDocumentToolShell> shell;
    QPointer<GUI> gui;
    QPointer<Context> context;

    bool isValid() const { return tab && shell && gui && context && view(); }
    pdf::PDFAppEditContentView* view() const { return context ? context->getView() : nullptr; }
    pdf::PDFAppEditContentScene* scene() const { return context ? context->getScene() : nullptr; }
    pdf::PDFAppEditContentSelection* selection() const { return context ? context->getSelection() : nullptr; }
    Objects* objects() const { return view() ? view()->getAccessibleObjects() : nullptr; }
};

/// An event of the accessibility as plain values (a QAccessibleEvent lives only inside of the call of the handler)
class AccessibleObjectsTestEvent
{
public:
    QAccessible::Event type = QAccessible::InvalidEvent;
    QAccessible::Id id = 0;         ///< The interface of the event (QAccessible::accessibleInterface(id)); 0 = none
    QObject* object = nullptr;      ///< The object of the event (nullptr for a child of the canvas)
    QString text;                   ///< The inserted text of a text event, the message of an announcement
    QString removedText;            ///< The removed text of a text event
    int position = -1;              ///< The position of the change of a text event, the start of a text selection
    int cursor = -1;                ///< The caret of a text event, the end of a text selection
    QAccessible::State states;      ///< The changed states of a state change
};

/// A client of the accessibility for the time of a row: QAccessible is active and its events are recorded; the
/// destructor gives back the handler and the active state it found (both belong to the whole process)
class AccessibleObjectsTestClient
{
public:
    AccessibleObjectsTestClient()
    {
        Q_ASSERT(!s_current);
        s_current = this;
        m_wasActive = QAccessible::isActive();
        m_previousHandler = QAccessible::installUpdateHandler(&AccessibleObjectsTestClient::handle);
        QAccessible::setActive(true);
    }

    ~AccessibleObjectsTestClient()
    {
        QAccessible::setActive(m_wasActive);
        QAccessible::installUpdateHandler(m_previousHandler);
        s_current = nullptr;
    }

    AccessibleObjectsTestClient(const AccessibleObjectsTestClient&) = delete;
    AccessibleObjectsTestClient& operator=(const AccessibleObjectsTestClient&) = delete;

    /// The recorded events (of every object of the application, in their order)
    const std::vector<AccessibleObjectsTestEvent>& events() const { return m_events; }
    void clear() { m_events.clear(); }

    /// A reaction of the client to an event, after it was recorded (what a bridge asks at an event); empty: none
    void setReaction(std::function<void(QAccessibleEvent*)> reaction) { m_reaction = std::move(reaction); }

    /// The recorded events of a kind
    std::vector<AccessibleObjectsTestEvent> events(QAccessible::Event type) const
    {
        std::vector<AccessibleObjectsTestEvent> result;
        for (const AccessibleObjectsTestEvent& event : m_events)
        {
            if (event.type == type)
            {
                result.push_back(event);
            }
        }
        return result;
    }

private:
    static void handle(QAccessibleEvent* event)
    {
        if (!s_current || !event)
        {
            return;
        }

        AccessibleObjectsTestEvent record;
        record.type = event->type();
        record.object = event->object();
        if (event->type() != QAccessible::ObjectDestroyed)
        {
            // The interface of an object being destroyed is not asked for
            if (QAccessibleInterface* accessible = event->accessibleInterface())
            {
                record.id = QAccessible::uniqueId(accessible);
            }
        }

        switch (event->type())
        {
            case QAccessible::TextInserted:
            {
                const QAccessibleTextInsertEvent* textEvent = static_cast<const QAccessibleTextInsertEvent*>(event);
                record.text = textEvent->textInserted();
                record.position = textEvent->changePosition();
                record.cursor = textEvent->cursorPosition();
                break;
            }
            case QAccessible::TextRemoved:
            {
                const QAccessibleTextRemoveEvent* textEvent = static_cast<const QAccessibleTextRemoveEvent*>(event);
                record.removedText = textEvent->textRemoved();
                record.position = textEvent->changePosition();
                record.cursor = textEvent->cursorPosition();
                break;
            }
            case QAccessible::TextUpdated:
            {
                const QAccessibleTextUpdateEvent* textEvent = static_cast<const QAccessibleTextUpdateEvent*>(event);
                record.text = textEvent->textInserted();
                record.removedText = textEvent->textRemoved();
                record.position = textEvent->changePosition();
                record.cursor = textEvent->cursorPosition();
                break;
            }
            case QAccessible::TextCaretMoved:
                record.cursor = static_cast<const QAccessibleTextCursorEvent*>(event)->cursorPosition();
                break;
            case QAccessible::TextSelectionChanged:
            {
                const QAccessibleTextSelectionEvent* textEvent = static_cast<const QAccessibleTextSelectionEvent*>(event);
                record.position = textEvent->selectionStart();
                record.cursor = textEvent->selectionEnd();
                break;
            }
            case QAccessible::StateChanged:
                record.states = static_cast<const QAccessibleStateChangeEvent*>(event)->changedStates();
                break;
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
            case QAccessible::Announcement:
                record.text = static_cast<const QAccessibleAnnouncementEvent*>(event)->message();
                break;
#endif
            default:
                break;
        }
        s_current->m_events.push_back(record);
        if (s_current->m_reaction)
        {
            const std::function<void(QAccessibleEvent*)> reaction = s_current->m_reaction;
            reaction(event);
        }
    }

    static inline AccessibleObjectsTestClient* s_current = nullptr;

    std::vector<AccessibleObjectsTestEvent> m_events;
    std::function<void(QAccessibleEvent*)> m_reaction;
    QAccessible::UpdateHandler m_previousHandler = nullptr;
    bool m_wasActive = false;
};

/// Helpers of the rows
class AccessibleObjectsTestHelper
{
public:
    AccessibleObjectsTestHelper() = delete;

    using D = pdftest::ContentTestDocuments;

    static constexpr const char* TOOL_ID = "edit.content";

    static int timeout(int milliseconds) { return int(milliseconds * pdftest::AppDocumentFixture::getTimeoutFactor()); }

    /// A turn of the event loop: the queued requests of a client, the turn of the events and the deletion of the
    /// interfaces, which are not valid any more, have run
    static void settle() { pdftest::AppToolShellFixture::settle(); }
    static bool waitFor(const std::function<bool()>& condition) { return pdftest::AppToolShellFixture::waitFor(condition); }

    /// The content of the basic page B: the red rectangle R, the text T "AB" (Type 3: A is a square, B a bar), the
    /// image I
    static QByteArray basicContent()
    {
        return QByteArrayLiteral("1 0 0 rg 10 10 50 50 re f\n"
                                 "BT /T3 20 Tf 20 120 Td (AB) Tj ET\n"
                                 "q 20 0 0 20 120 120 cm /Im1 Do Q\n");
    }

    /// The image 2 x 2 of DeviceRGB
    static pdf::PDFObject addImage(pdf::PDFDocumentBuilder* builder)
    {
        return D::addStreamObject(builder, { { "Type", pdf::PDFObject::createName("XObject") }, { "Subtype", pdf::PDFObject::createName("Image") },
                                             { "Width", pdf::PDFObject::createInteger(2) }, { "Height", pdf::PDFObject::createInteger(2) },
                                             { "ColorSpace", pdf::PDFObject::createName("DeviceRGB") }, { "BitsPerComponent", pdf::PDFObject::createInteger(8) } },
                                  QByteArray("\xFF\x00\x00\x00\xFF\x00\x00\x00\xFF\xFF\xFF\x00", 12));
    }

    /// A page [0 0 200 200] with the content \p content and the resources of the basic page (the font /T3, the image
    /// /Im1); \p rotation is the /Rotate of the page (0, 90, 180, 270)
    static pdf::PDFDocument createDocument(const QByteArray& content, int rotation = 0)
    {
        return D::createDocumentFromObjects(
            [&content](pdf::PDFDocumentBuilder* builder) { return D::addStreamObject(builder, D::DictionaryEntries(), content); },
            [](pdf::PDFDocumentBuilder* builder)
            {
                pdf::PDFDictionaryBuilder resources;
                resources.addEntry(pdf::PDFInplaceOrMemoryString("Font"), D::createDictionaryObject({ { "T3", D::addType3FontObject(builder, D::Type3Variant::Plain) } }));
                resources.addEntry(pdf::PDFInplaceOrMemoryString("XObject"), D::createDictionaryObject({ { "Im1", addImage(builder) } }));
                return resources;
            },
            [rotation](pdf::PDFDocumentBuilder* builder, pdf::PDFObjectReference pageReference)
            {
                if (rotation != 0)
                {
                    builder->mergeTo(pageReference, D::createDictionaryObject({ { "Rotate", pdf::PDFObject::createInteger(rotation) } }));
                }
            });
    }

    /// The basic page B
    static pdf::PDFDocument createBasicDocument(int rotation = 0)
    {
        return createDocument(basicContent(), rotation);
    }

    /// The full document F: the basic page and a blue path 150 10 20 20 in the layer "Marks" (/OC /L1), a green path
    /// 70 70 20 20 tagged as the paragraph P (MCID 0), a use of the form /Fm1 (a blue square 0 0 10 10, /BBox 0 0 40
    /// 40) at 100 60, an axial shading /Sh1 painted by sh inside of the clip 150 150 40 40; \p layerName is the /Name of
    /// the layer
    static pdf::PDFDocument createFullDocument(const QByteArray& layerName = QByteArrayLiteral("Marks"))
    {
        std::shared_ptr<pdf::PDFObject> layer = std::make_shared<pdf::PDFObject>();
        const QByteArray content = basicContent() + QByteArrayLiteral("/OC /L1 BDC 0 0 1 rg 150 10 20 20 re f EMC\n"
                                                                      "/P << /MCID 0 >> BDC 0 1 0 rg 70 70 20 20 re f EMC\n"
                                                                      "q 1 0 0 1 100 60 cm /Fm1 Do Q\n"
                                                                      "q 150 150 40 40 re W n /Sh1 sh Q\n");
        return D::createDocumentFromObjects(
            [&content](pdf::PDFDocumentBuilder* builder) { return D::addStreamObject(builder, D::DictionaryEntries(), content); },
            [layer, layerName](pdf::PDFDocumentBuilder* builder)
            {
                *layer = D::addObject(builder, D::createDictionaryObject({ { "Type", pdf::PDFObject::createName("OCG") }, { "Name", pdf::PDFObject::createString(layerName) } }));
                const pdf::PDFObject form = D::addStreamObject(builder, { { "Type", pdf::PDFObject::createName("XObject") }, { "Subtype", pdf::PDFObject::createName("Form") },
                                                                          { "BBox", D::createIntegerArrayObject({ 0, 0, 40, 40 }) }, { "Resources", D::createDictionaryObject({ }) } },
                                                               QByteArrayLiteral("0 0 1 rg 0 0 10 10 re f"));
                pdf::PDFDictionaryBuilder resources;
                resources.addEntry(pdf::PDFInplaceOrMemoryString("Font"), D::createDictionaryObject({ { "T3", D::addType3FontObject(builder, D::Type3Variant::Plain) } }));
                resources.addEntry(pdf::PDFInplaceOrMemoryString("XObject"), D::createDictionaryObject({ { "Im1", addImage(builder) }, { "Fm1", form } }));
                resources.addEntry(pdf::PDFInplaceOrMemoryString("Properties"), D::createDictionaryObject({ { "L1", *layer } }));
                const pdf::PDFObject function = D::createDictionaryObject({ { "FunctionType", pdf::PDFObject::createInteger(2) }, { "Domain", D::createIntegerArrayObject({ 0, 1 }) },
                                                                            { "C0", D::createIntegerArrayObject({ 1, 0, 0 }) }, { "C1", D::createIntegerArrayObject({ 0, 0, 1 }) },
                                                                            { "N", pdf::PDFObject::createInteger(1) } });
                const pdf::PDFObject shading = D::addObject(builder, D::createDictionaryObject({ { "ShadingType", pdf::PDFObject::createInteger(2) },
                                                                                                 { "ColorSpace", pdf::PDFObject::createName("DeviceRGB") },
                                                                                                 { "Coords", D::createIntegerArrayObject({ 150, 0, 190, 0 }) },
                                                                                                 { "Function", function } }));
                resources.addEntry(pdf::PDFInplaceOrMemoryString("Shading"), D::createDictionaryObject({ { "Sh1", shading } }));
                return resources;
            },
            [layer](pdf::PDFDocumentBuilder* builder, pdf::PDFObjectReference pageReference)
            {
                // /OCProperties with the one layer on; /StructTreeRoot > P (MCID 0 of the page), /ParentTree [0 [P]]
                builder->mergeTo(builder->getCatalogReference(), D::createDictionaryObject({ { "OCProperties", D::createDictionaryObject({ { "OCGs", D::createArrayObject({ *layer }) },
                    { "D", D::createDictionaryObject({ { "Order", D::createArrayObject({ *layer }) }, { "ON", D::createArrayObject({ *layer }) } }) } }) } }));

                const pdf::PDFObject root = pdf::PDFObject::createReference(builder->addObject(pdf::PDFObject()));
                const pdf::PDFObject page = pdf::PDFObject::createReference(pageReference);
                const pdf::PDFObject paragraph = D::addObject(builder, D::createDictionaryObject({ { "Type", pdf::PDFObject::createName("StructElem") }, { "S", pdf::PDFObject::createName("P") },
                                                                                                   { "P", root }, { "Pg", page },
                                                                                                   { "K", D::createArrayObject({ pdf::PDFObject::createInteger(0) }) } }));
                const pdf::PDFObject parentTree = D::addObject(builder, D::createDictionaryObject({ { "Nums", D::createArrayObject({ pdf::PDFObject::createInteger(0), D::createArrayObject({ paragraph }) }) } }));
                builder->setObject(root.getReference(), D::createDictionaryObject({ { "Type", pdf::PDFObject::createName("StructTreeRoot") }, { "K", D::createArrayObject({ paragraph }) },
                                                                                    { "ParentTree", parentTree }, { "ParentTreeNextKey", pdf::PDFObject::createInteger(1) } }));
                builder->mergeTo(pageReference, D::createDictionaryObject({ { "StructParents", pdf::PDFObject::createInteger(0) } }));
                builder->mergeTo(builder->getCatalogReference(), D::createDictionaryObject({ { "MarkInfo", D::createDictionaryObject({ { "Marked", pdf::PDFObject::createBool(true) } }) },
                                                                                             { "StructTreeRoot", root } }));
            });
    }

    /// Writes the document into the folder of the fixture, opens it and the tool, waits for the container of the page
    static AccessibleObjectsTestOpened open(pdftest::AppToolShellFixture& fixture, pdf::PDFDocument document, const QString& name)
    {
        AccessibleObjectsTestOpened opened;
        const QString path = QDir(fixture.folder()).absoluteFilePath(name);
        if (!GUI::isContentToolRegistered() || !pdftest::AppDocumentSamples::write(document, path))
        {
            return opened;
        }

        opened.tab = fixture.open(path);
        if (!opened.tab || !waitFor([&opened]() { return opened.tab->getDocument() && opened.tab->getDocument()->isReady(); }))
        {
            return opened;
        }

        opened.shell = fixture.openTool(opened.tab, QString::fromLatin1(TOOL_ID));
        opened.gui = opened.shell ? qobject_cast<GUI*>(opened.shell->getGUI()) : nullptr;
        opened.context = opened.gui ? opened.gui->getEditContext() : nullptr;
        if (opened.context)
        {
            waitFor([&opened]() { return !opened.context || opened.context->getContainer(); });
            settle();
        }
        if (fixture.window)
        {
            fixture.window->activateWindow();
        }
        return opened;
    }

    static void close(AccessibleObjectsTestOpened& opened)
    {
        if (opened.shell)
        {
            opened.shell->close();
            waitFor([&opened]() { return !opened.shell || opened.shell->getState() == pdf::PDFDocumentToolShell::State::Closed; });
        }
        settle();
    }

    /// The objects of a kind in the edited container, in the order of the content
    static std::vector<NodeReference> nodes(const Context* context, pdf::PDFContentNodeKind kind)
    {
        return D::findNodeReferences(context->getContainer(), kind);
    }

    static NodeReference first(const Context* context, pdf::PDFContentNodeKind kind)
    {
        const std::vector<NodeReference> found = nodes(context, kind);
        return found.empty() ? NodeReference() : found.front();
    }

    /// One pixel of the screen is one point of the page, the point 100 100 of the page in the middle of the view: the
    /// edges of the objects of whole points fall on the edges of the pixels
    static void setPixelPerPoint(pdf::PDFAppEditContentView* view)
    {
        view->setZoom(72.0 / view->logicalDpiX());
        view->centerOn(QPointF(100.0, 100.0));
        settle();
    }

    /// The accessible interface of the canvas (what a bridge asks the view for); nullptr without a view
    static QAccessibleInterface* canvas(pdf::PDFAppEditContentView* view)
    {
        return view ? QAccessible::queryAccessibleInterface(view) : nullptr;
    }

    /// The children of the canvas, which are objects (the contract, 1.1): the leading children with the role
    /// ListItem, in their order. Asking creates their interfaces.
    static std::vector<QAccessibleInterface*> objectChildren(QAccessibleInterface* canvasInterface)
    {
        std::vector<QAccessibleInterface*> result;
        const int count = canvasInterface ? canvasInterface->childCount() : 0;
        for (int i = 0; i < count; ++i)
        {
            QAccessibleInterface* child = canvasInterface->child(i);
            if (!child || child->role() != QAccessible::ListItem)
            {
                break;
            }
            result.push_back(child);
        }
        return result;
    }

    /// The identifier a child gives (the contract, 2.2)
    static QString identifier(QAccessibleInterface* child)
    {
        return child ? child->text(QAccessible::Identifier) : QString();
    }
};

/// The objects R, T, I of the basic page B (the contract, 9), found in the edited container
class AccessibleObjectsTestBasic
{
public:
    NodeReference r;    ///< The red rectangle 10 10 50 50
    NodeReference t;    ///< The text "AB"
    NodeReference i;    ///< The image 2 x 2 at 120 120

    static AccessibleObjectsTestBasic of(const Context* context)
    {
        using H = AccessibleObjectsTestHelper;
        AccessibleObjectsTestBasic basic;
        basic.r = H::first(context, pdf::PDFContentNodeKind::Path);
        basic.t = H::first(context, pdf::PDFContentNodeKind::TextObject);
        basic.i = H::first(context, pdf::PDFContentNodeKind::Image);
        return basic;
    }

    bool isValid() const { return r.isValid() && t.isValid() && i.isValid(); }
};

/// Helpers of the rows of AX2 (the one source, the behavior rows of the contract's item 9)
class AccessibleObjectsTestTools
{
public:
    AccessibleObjectsTestTools() = delete;

    using H = AccessibleObjectsTestHelper;
    using Model = pdf::PDFAppEditContentObjectsModel;

    /// The model of the tab Objects
    static Model* model(const Context* context)
    {
        return context ? qobject_cast<Model*>(context->getTabState(QString::fromLatin1(pdf::PDFAppEditContentTabEntry::TAB_OBJECTS))) : nullptr;
    }

    /// The object child of a node (found by its identifier among the object children; asking creates the interfaces)
    static QAccessibleInterface* childOf(QAccessibleInterface* canvasInterface, const NodeReference& node)
    {
        const QString wanted = Objects::getIdentifier(node);
        for (QAccessibleInterface* child : H::objectChildren(canvasInterface))
        {
            if (!wanted.isEmpty() && H::identifier(child) == wanted)
            {
                return child;
            }
        }
        return nullptr;
    }

    /// The identifiers of the object children, in their order
    static QStringList identifiers(QAccessibleInterface* canvasInterface)
    {
        QStringList result;
        for (QAccessibleInterface* child : H::objectChildren(canvasInterface))
        {
            result << H::identifier(child);
        }
        return result;
    }

    /// The identifiers of nodes (the contract, 2.2)
    static QStringList identifiersOf(const std::vector<NodeReference>& nodes)
    {
        QStringList result;
        for (const NodeReference& node : nodes)
        {
            result << Objects::getIdentifier(node);
        }
        return result;
    }

    static QAccessible::Id id(QAccessibleInterface* accessible) { return accessible ? QAccessible::uniqueId(accessible) : 0; }
    static QAccessibleInterface* resolve(QAccessible::Id id) { return id ? QAccessible::accessibleInterface(id) : nullptr; }

    /// The kept Id gives an interface, which is valid
    static bool isLive(QAccessible::Id id)
    {
        QAccessibleInterface* accessible = resolve(id);
        return accessible && accessible->isValid();
    }

    /// The point of the screen, where the view shows a point of the page (the scene is the default space of the page)
    static QPoint screenPoint(const pdf::PDFAppEditContentView* view, const QPointF& pagePoint)
    {
        return view->viewport()->mapToGlobal(view->mapFromScene(pagePoint));
    }

    /// A box of the page on the screen by the contract, 3.5: the images of its four corners (each rounded to the nearest
    /// pixel by mapFromScene), their bounding rectangle, a width or a height of 0 made 1, moved by the viewport
    static QRect screenRect(const pdf::PDFAppEditContentView* view, const QRectF& pageBox)
    {
        const QPoint corners[] = { view->mapFromScene(pageBox.topLeft()), view->mapFromScene(pageBox.topRight()),
                                   view->mapFromScene(pageBox.bottomLeft()), view->mapFromScene(pageBox.bottomRight()) };
        int left = corners[0].x();
        int right = corners[0].x();
        int top = corners[0].y();
        int bottom = corners[0].y();
        for (const QPoint& corner : corners)
        {
            left = qMin(left, corner.x());
            right = qMax(right, corner.x());
            top = qMin(top, corner.y());
            bottom = qMax(bottom, corner.y());
        }
        return QRect(left, top, qMax(1, right - left), qMax(1, bottom - top)).translated(view->viewport()->mapToGlobal(QPoint(0, 0)));
    }

    /// The viewport on the screen
    static QRect viewportRect(const pdf::PDFAppEditContentView* view)
    {
        return QRect(view->viewport()->mapToGlobal(QPoint(0, 0)), view->viewport()->size());
    }

    /// The events of a kind of one interface
    static int count(const AccessibleObjectsTestClient& client, QAccessible::Event type, QAccessible::Id id)
    {
        int result = 0;
        for (const AccessibleObjectsTestEvent& event : client.events(type))
        {
            result += (id != 0 && event.id == id) ? 1 : 0;
        }
        return result;
    }

    /// The events of a kind of the children of the canvas (an event of a child has no object, only its interface)
    static std::vector<AccessibleObjectsTestEvent> childEvents(const AccessibleObjectsTestClient& client, QAccessible::Event type)
    {
        std::vector<AccessibleObjectsTestEvent> result;
        for (const AccessibleObjectsTestEvent& event : client.events(type))
        {
            if (!event.object && event.id != 0)
            {
                result.push_back(event);
            }
        }
        return result;
    }

    /// The events of the selection of the children of the canvas (SelectionAdd / SelectionRemove without an object; the
    /// tree of the tab Objects sends its own for its rows), in their order, each with its kind as "+" / "-" in front of
    /// its position in \p order (the Ids of the children)
    static QStringList selectionEvents(const AccessibleObjectsTestClient& client, const std::vector<QAccessible::Id>& order)
    {
        QStringList result;
        for (const AccessibleObjectsTestEvent& event : client.events())
        {
            if ((event.type != QAccessible::SelectionAdd && event.type != QAccessible::SelectionRemove) || event.object)
            {
                continue;
            }
            const auto it = std::find(order.cbegin(), order.cend(), event.id);
            const QString position = it != order.cend() ? QString::number(it - order.cbegin()) : QStringLiteral("?");
            result << (event.type == QAccessible::SelectionAdd ? QStringLiteral("+") : QStringLiteral("-")) + position;
        }
        return result;
    }

    /// The Ids of the object children, in their order (asking creates the interfaces)
    static std::vector<QAccessible::Id> childIds(QAccessibleInterface* canvasInterface)
    {
        std::vector<QAccessible::Id> result;
        for (QAccessibleInterface* child : H::objectChildren(canvasInterface))
        {
            result.push_back(id(child));
        }
        return result;
    }

    /// The announcements of stage E6 among the recorded events
    static int announcementEvents(const AccessibleObjectsTestClient& client)
    {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        return int(client.events(QAccessible::Announcement).size());
#else
        Q_UNUSED(client);
        return 0;
#endif
    }

    /// A page of \p count squares 2 x 2 in rows of 40, in the order of the content
    static QByteArray squares(int count)
    {
        QByteArray content;
        for (int i = 0; i < count; ++i)
        {
            content += QByteArray::number(2 + (i % 40) * 4) + ' ' + QByteArray::number(2 + (i / 40) * 3) + " 2 2 re f\n";
        }
        return content;
    }

    /// The view gets the keyboard focus (the window is active)
    static bool focusView(const AccessibleObjectsTestOpened& opened)
    {
        opened.view()->setFocus(Qt::OtherFocusReason);
        return H::waitFor([&opened]() { return !opened.view() || opened.view()->hasFocus(); }) && opened.view() && opened.view()->hasFocus();
    }

    /// Another widget of the tool than the view (the button of the tool Select) gets the keyboard focus
    static bool focusElsewhere(const AccessibleObjectsTestOpened& opened)
    {
        QAbstractButton* button = opened.gui ? opened.gui->getToolButton(QString::fromLatin1(pdf::PDFAppEditContentToolIds::SELECT)) : nullptr;
        if (!button)
        {
            return false;
        }
        button->setFocus(Qt::OtherFocusReason);
        return H::waitFor([button]() { return button->hasFocus(); }) && opened.view() && !opened.view()->hasFocus();
    }

    /// The tool enters a form, a group or a pattern cell (one level of the isolation)
    static bool enter(const AccessibleObjectsTestOpened& opened, const NodeReference& node)
    {
        opened.context->requestIsolation(node);
        const bool isEntered = H::waitFor([&opened]() { return !opened.context || !opened.context->getIsolationPath().empty(); });
        H::settle();
        return isEntered && opened.context && !opened.context->getIsolationPath().empty();
    }

    static bool leave(const AccessibleObjectsTestOpened& opened)
    {
        opened.context->requestLeaveIsolation(1);
        const bool isLeft = H::waitFor([&opened]() { return !opened.context || opened.context->getIsolationPath().empty(); });
        H::settle();
        return isLeft && opened.context && opened.context->getIsolationPath().empty();
    }

    /// The user types in the text object: pressAction of its child (the contract, 3.7) and the turns of the request
    static bool typeIn(const AccessibleObjectsTestOpened& opened, const NodeReference& text)
    {
        QAccessibleInterface* child = childOf(H::canvas(opened.view()), text);
        QAccessibleActionInterface* action = child ? child->actionInterface() : nullptr;
        if (!action)
        {
            return false;
        }
        action->doAction(QAccessibleActionInterface::pressAction());
        const bool isTyping = H::waitFor([&opened, &text]() { return !opened.scene() || opened.scene()->getTypingNode() == text; });
        H::settle();
        return isTyping && opened.scene() && opened.scene()->getTypingNode() == text;
    }

    /// A command executed by the context (one undo step)
    static bool execute(const AccessibleObjectsTestOpened& opened, const pdf::PDFContentCommandPointer& command)
    {
        return opened.context && opened.context->execute(command);
    }

    /// The parent node of a node in the edited container
    static NodeReference parentOf(const Context* context, const NodeReference& node)
    {
        const pdf::PDFContentContainerPointer container = context->getContainer();
        const pdf::PDFContentNodePointer parent = container ? container->getParent(node.node) : pdf::PDFContentNodePointer();
        return parent ? NodeReference{ node.container, parent->getId() } : NodeReference();
    }

    /// The object of the XObject a node uses (a form use)
    static pdf::PDFObjectReference xobjectOf(const Context* context, const NodeReference& node)
    {
        const pdf::PDFContentContainerPointer container = context->getContainer();
        const pdf::PDFContentNodePointer target = container ? container->getNode(node.node) : pdf::PDFContentNodePointer();
        return target ? target->getData().xobject : pdf::PDFObjectReference();
    }

    /// The tool is canceled (Cancel, Esc: the page leaves the tool, the shell and its view are retired); \returns the
    /// view was deleted after the events were processed. PDFDocumentToolShell::close alone does not end the view (the
    /// page keeps the shell until it navigates).
    static bool cancel(AccessibleObjectsTestOpened& opened)
    {
        QPointer<pdf::PDFAppEditContentView> view = opened.view();
        if (opened.shell)
        {
            opened.shell->cancel();
        }
        return H::waitFor([&view]() { return !view; });
    }

    /// The state of a view for a message of a failure: deleted, retired or alive
    static QString describe(const QPointer<pdf::PDFAppEditContentView>& view)
    {
        if (!view)
        {
            return QStringLiteral("is deleted");
        }
        return pdf::PDFDeferredDeletion::isRetired(view.data()) ? QStringLiteral("is retired, not deleted") : QStringLiteral("is alive, not retired");
    }

    /// Closes every popup menu, which is shown (the context menu of a row)
    static void closeMenus()
    {
        for (QWidget* widget : QApplication::topLevelWidgets())
        {
            if (QMenu* menu = qobject_cast<QMenu*>(widget); menu && menu->isVisible())
            {
                menu->close();
            }
        }
        H::settle();
    }

    /// The name and the description of the row of a node in the model of the tab Objects (Qt::DisplayRole,
    /// Qt::AccessibleTextRole, Qt::AccessibleDescriptionRole); the display text and the accessible text must agree
    static pdf::PDFAppEditContentObjectsModel::RowTexts rowOf(const QModelIndex& index)
    {
        pdf::PDFAppEditContentObjectsModel::RowTexts texts;
        texts.name = index.data(Qt::DisplayRole).toString();
        texts.description = index.data(Qt::AccessibleDescriptionRole).toString();
        if (index.data(Qt::AccessibleTextRole).toString() != texts.name)
        {
            texts.name = QStringLiteral("<the accessible text differs: %1>").arg(index.data(Qt::AccessibleTextRole).toString());
        }
        return texts;
    }

    /// The expected texts of a row, the one source of a node and the row of the model in one line each (a failure shows
    /// all three)
    static QString compareRow(const QString& name, const QString& description, const pdf::PDFAppEditContentObjectsModel::RowTexts& source,
                              const pdf::PDFAppEditContentObjectsModel::RowTexts& row)
    {
        if (source.name == name && source.description == description && row.name == name && row.description == description)
        {
            return QString();
        }
        return QStringLiteral("expected [%1 | %2], getRowTexts [%3 | %4], the row [%5 | %6]")
            .arg(name, description, source.name, source.description, row.name, row.description);
    }
};

/// Helpers of the rows of the fixes after the reviews (FXA)
class AccessibleObjectsTestFixes
{
public:
    AccessibleObjectsTestFixes() = delete;

    using D = pdftest::ContentTestDocuments;

    /// A document of two pages [0 0 200 200] without resources: the page 0 with a red square 10 10 50 50 and a blue
    /// square 70 70 20 20, the page 1 with a green square 100 100 30 30
    static pdf::PDFDocumentPointer createTwoPages()
    {
        pdf::PDFDocumentBuilder builder;
        for (const QByteArray& content : { QByteArrayLiteral("1 0 0 rg 10 10 50 50 re f 0 0 1 rg 70 70 20 20 re f\n"), QByteArrayLiteral("0 1 0 rg 100 100 30 30 re f\n") })
        {
            const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
            const pdf::PDFObject contents = D::addStreamObject(&builder, D::DictionaryEntries(), content);
            builder.mergeTo(page, D::createDictionaryObject({ { "Contents", contents } }));
        }
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
    }

    /// A text of UTF-16 code units (a lone surrogate, a pair, written out unit by unit)
    static QString units(std::initializer_list<char16_t> codeUnits)
    {
        QString text;
        for (const char16_t unit : codeUnits)
        {
            text += QChar(unit);
        }
        return text;
    }

    /// The difference as one line for a failure message
    static QString describe(const Objects::TextDifference& difference)
    {
        QStringList removed;
        QStringList inserted;
        for (const QChar unit : difference.removed)
        {
            removed << QString::number(unit.unicode(), 16);
        }
        for (const QChar unit : difference.inserted)
        {
            inserted << QString::number(unit.unicode(), 16);
        }
        return QStringLiteral("at %1, removed [%2], inserted [%3]").arg(difference.position).arg(removed.join(QLatin1Char(' ')), inserted.join(QLatin1Char(' ')));
    }

    /// The events a turn sends of the children of the canvas (no object; ObjectDestroyed is not counted)
    static int childEventCount(const AccessibleObjectsTestClient& client)
    {
        int count = 0;
        for (const AccessibleObjectsTestEvent& event : client.events())
        {
            count += (!event.object && event.id != 0 && event.type != QAccessible::ObjectDestroyed) ? 1 : 0;
        }
        return count;
    }
};

/// A canvas over a free context (no tab, no shell, no tool GUI), as the fixtures of tst_apptoolcontentlayerstest.cpp
/// build it: the context first - a test may connect to it before the canvas and its view exist - then the canvas in a
/// window of its own (createCanvas). The destructor retires what is left and flushes the deletions.
class AccessibleObjectsTestFree
{
public:
    explicit AccessibleObjectsTestFree(pdf::PDFDocumentPointer document)
    {
        pdf::PDFAppEditContentTools::registerParts(&registry);
        pdf::PDFAppEditContentItems::registerParts(&registry);
        context = new Context(std::move(document), pdf::PDFCMSPointer(), &registry, nullptr);
    }

    ~AccessibleObjectsTestFree()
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

    AccessibleObjectsTestFree(const AccessibleObjectsTestFree&) = delete;
    AccessibleObjectsTestFree& operator=(const AccessibleObjectsTestFree&) = delete;

    void createCanvas()
    {
        window = new QWidget();
        QVBoxLayout* layout = new QVBoxLayout(window);
        canvas = new pdf::PDFAppEditContentCanvas(context, window);
        layout->addWidget(canvas, 1);
        window->resize(400, 400);
        window->show();
    }

    /// Shows a page and waits for its container (a container, which is loaded already, is there at once)
    bool showPage(pdf::PDFInteger pageIndex)
    {
        QSignalSpy loaded(context.data(), &Context::containerChanged);
        context->setPage(pageIndex);
        if (!context->getContainer() && !loaded.wait(AccessibleObjectsTestHelper::timeout(15000)))
        {
            return false;
        }
        AccessibleObjectsTestHelper::settle();
        return context && context->getContainer();
    }

    pdf::PDFAppEditContentView* view() const { return canvas ? canvas->getView() : nullptr; }

    pdf::PDFAppEditContentRegistry registry;
    QPointer<Context> context;
    QPointer<QWidget> window;
    QPointer<pdf::PDFAppEditContentCanvas> canvas;
};

class AppToolContentAccessibleObjectsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    // The one source of the texts of a row (AX2: the model of the tab Objects and getRowTexts)
    void rowTextsOfEveryKind();
    void rowTextsOfStates();
    void rowTextsOfFormContent();
    void rowTextsOfRenamedLayer();

    // The list and the canvas
    void identifierText();
    void canvasListsObjects();
    void childBasics();
    void childNameIsRowText();
    void childIdentifierIsStable();
    void childIdentifierOfNewObject();
    void childRectFollowsView();
    void childRectOfLine();
    void childStates();
    void childStateOffscreen();
    void lockedObjectIsListedReadOnly();
    void clippingPathListedOnlyWhenShown();
    void isolationListsEditedContainer();
    void groupIsolationKeepsInterfaces();
    void previewKeepsListDisabled();
    void emptyPageHasNoObjects();
    void complexPageListsSelection();
    void complexPageListsAtMostTwoThousand();
    void interfacesCreatedOnDemand();
    void noWorkWhenInactive();
    void listIsCachedByItsKey();
    void childAtHitsTopmost();
    void focusChildIsKeyObject();
    void selectionInterfaceReads();

    // Requests
    void clientSelectIsQueued();
    void clientSelectAfterClearIsOneChange();
    void clientUnselect();
    void clientSelectAll();
    void clientClear();
    void clientRequestOfGoneObject();
    void clientRequestRefusedForForeign();
    void requestQueueIsBounded();
    void pressEditsObject();
    void pressEntersForm();
    void setFocusSelectsAndFocuses();
    void showMenuOpensContextMenu();
    void actionNamesAndKeys();
    void unknownActionDoesNothing();

    // Events (active rows)
    void tabSendsFocusNotAnnouncement();
    void inactiveTabKeepsAnnouncement();
    void multiSelectionKeepsAnnouncement();
    void selectionWithoutFocusIsAnnounced();
    void requestedTextKeepsAnnouncement();
    void clearSendsFocusOfCanvas();
    void sameKeyObjectSendsNoFocus();
    void focusInSendsFocusOfKeyObject();
    void selectionEventsAddRemove();
    void selectionEventsAboveBound();
    void commandReordersAndInvalidates();
    void moveSendsNoReorder();
    void sessionReplacedInvalidates();
    void lockSendsStateAndDescription();
    void unreadChildSendsNoNameEvents();

    // The text
    void textObjectHasText();
    void textOfTwoLines();
    void caretAndSelectionWhileTyping();
    void typingSendsTextEvents();
    void typingEndTellsNewName();
    void characterRectFollowsModel();
    void textInterfaceIsReadOnly();
    void scrollToSubstringIsQueued();
    void textIsBounded();

    // Not valid
    void invalidChildAnswersHarmless();
    void closedToolDeletesInterfaces();
    void requestAfterCloseIsDropped();

    // The fixes after the reviews RX1 / RX2 (FXA, 2026-12-12; the contract's item 9, "Rows of the fixes")
    void clientSelectOfLockedKeepsSelection();
    void clientSelectRefusedByBoundTakesBackClear();
    void setFocusKeepsMultiSelection();
    void requestBeforeReloadIsDropped();
    void commitReplacingSessionDropsAction();
    void requestOfFreeContextIsDropped();
    void selectAllRefusedOnComplexPage();
    void listReadInsideEmissionIsComputedAgain();
    void noReorderForListNobodyAsked();
    void selectedItemsAreComputedOnce();
    void turnWithoutChangeSkipsCleanup();
    void textsOfFourObjectsAreKept();
    void focusInThenClearSendsFocusOfCanvas();
    void textDifferenceKeepsSurrogatePairs();
    void offsetAtPointHitsItems();
    void rowTextsOfLongLayerName();
    void isolationTitleOfRenamedLayer();
    void requestSkippedWhenLockedAtTurn();
    void requestSkippedInPreviewButScroll();
    void unselectOfLockedObject();
    void showMenuKeepsSelectionAtViewportMiddle();
    void groupKeyObjectSendsFocusOfCanvas();
    void selectionEventsBoundaryOfTwentyOne();
    void nameCandidatesAboveBound();
    void commandSendsNameChanged();
    void complexPageInterfaceOfOverflowIsNotValid();
    void retiredCanvasAnswersEmpty();
    void viewportIsNoChild();
    void selectOfOldGenerationRefused();
    void childRectRoundsEdges();
    void pressWhileTypingInAnotherText();
    void deleteAndUndoInOneTurnKeepInterface();
    void selectOfOtherCanvasChildRefused();

    // The fixes after the control review RX3 (FXB, 2026-12-12; the contract's item 9, "Rows of the fixes after the
    // control review RX3")
    void boundRefusedPairKeepsEarlierClear();
    void typingAtRepeatedCharacterTellsCaret();
    void retiredCanvasOfFreeContextRefuses();
    void focusChildReadAfterTabKeepsFocusEvent();
    void scrollReplacingSessionDropsSelection();
    void listReadWithoutToldListIsReordered();
};

void AppToolContentAccessibleObjectsTest::initTestCase()
{
    // The style of the application, as the tool runs with it
    QApplication::setStyle(new pdf::PDFWidgetStyle());
}

void AppToolContentAccessibleObjectsTest::init()
{
    qRegisterMetaType<pdf::PDFContentNodeReference>();
}

void AppToolContentAccessibleObjectsTest::cleanup()
{
    pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);
}

// ------------------------------------------------------------------ the one source of the texts of a row

void AppToolContentAccessibleObjectsTest::rowTextsOfEveryKind()
{
    // getRowTexts and the row of the tab Objects give the same two texts for every kind of the full document; the
    // texts are written out from zadani_gui.md 4.18 and the kinds of the model (getKindText / getDescription): the kind,
    // one space, the description; a layer by its name; the badge of a tagged sequence of one object is its tag, a
    // clipping path has the word Clipping. M1400 (the name is the kind only), M1403 (no tag), M1404 (no Clipping).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    using Model = pdf::PDFAppEditContentObjectsModel;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createFullDocument(), QStringLiteral("rowkinds.pdf"));
    QVERIFY(opened.isValid());
    opened.context->getOptions()->setValue(QString::fromLatin1(pdf::PDFAppEditContentOptions::SHOW_CLIPPING_PATHS), true);
    H::settle();
    Model* model = T::model(opened.context);
    QVERIFY(model);

    // The paths in the order of the content: R, the path in the layer, the tagged path, the clipping path
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QVERIFY(basic.isValid());
    const std::vector<NodeReference> paths = H::nodes(opened.context, pdf::PDFContentNodeKind::Path);
    const std::vector<NodeReference> marked = H::nodes(opened.context, pdf::PDFContentNodeKind::MarkedContent);
    QCOMPARE(paths.size(), size_t(4));
    QCOMPARE(marked.size(), size_t(2));
    const NodeReference form = H::first(opened.context, pdf::PDFContentNodeKind::FormUse);
    const NodeReference shading = H::first(opened.context, pdf::PDFContentNodeKind::Shading);
    const NodeReference clipGroup = T::parentOf(opened.context, paths[3]);
    QVERIFY(form.isValid() && shading.isValid() && clipGroup.isValid());

    const struct
    {
        NodeReference node;
        QString name;
        QString description;
    } rows[] = {
        { basic.r, QStringLiteral("Path Rectangle"), QString() },
        { basic.t, QStringLiteral("Text “AB”"), QString() },
        { basic.i, QStringLiteral("Image 2 × 2 px"), QString() },
        { marked[0], QStringLiteral("Layer content Marks"), QString() },
        { paths[1], QStringLiteral("Path Rectangle"), QString() },
        { paths[2], QStringLiteral("Path Rectangle"), QStringLiteral("P") },
        { form, QStringLiteral("Form XObject Fm1"), QString() },
        { clipGroup, QStringLiteral("Clipping group 2 objects"), QString() },
        { paths[3], QStringLiteral("Clipping path Rectangle"), QStringLiteral("Clipping") },
        { shading, QStringLiteral("Shading Sh1"), QString() },
    };
    for (const auto& row : rows)
    {
        const QModelIndex index = model->getIndex(row.node);
        QVERIFY2(index.isValid(), qPrintable(row.name));
        const QString difference = T::compareRow(row.name, row.description, Model::getRowTexts(opened.context, row.node), T::rowOf(index));
        QVERIFY2(difference.isEmpty(), qPrintable(difference));
    }
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::rowTextsOfStates()
{
    // The description of a row: the badge (New for a node of this session), Locked, Hidden - in this order, joined by
    // " · " (U+00B7 between two spaces); the name does not change by them. Both texts are empty without a context, for
    // a reference, which is not valid, and for an unknown node. M1402 (no New), M1405 (no Locked), M1406 (no Hidden),
    // M1407 (another separator).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    using Model = pdf::PDFAppEditContentObjectsModel;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("rowstates.pdf"));
    QVERIFY(opened.isValid());
    Model* model = T::model(opened.context);
    QVERIFY(model);
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QVERIFY(basic.isValid());
    pdf::PDFContentEditSession* session = opened.context->getSession();
    const QString path = QStringLiteral("Path Rectangle");

    const auto check = [&](const NodeReference& node, const QString& name, const QString& description) -> QString
    {
        H::settle();
        const QModelIndex index = model->getIndex(node);
        if (!index.isValid())
        {
            return QStringLiteral("no row of %1").arg(name);
        }
        return T::compareRow(name, description, Model::getRowTexts(opened.context, node), T::rowOf(index));
    };

    QString difference = check(basic.r, path, QString());
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
    session->setNodeLocked(basic.r, true);
    difference = check(basic.r, path, QStringLiteral("Locked"));
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
    session->setNodeHidden(basic.r, true);
    difference = check(basic.r, path, QStringLiteral("Locked · Hidden"));
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
    session->setNodeLocked(basic.r, false);
    difference = check(basic.r, path, QStringLiteral("Hidden"));
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
    session->setNodeHidden(basic.r, false);
    session->setNodeLocked(basic.t, true);
    difference = check(basic.t, QStringLiteral("Text “AB”"), QStringLiteral("Locked"));
    QVERIFY2(difference.isEmpty(), qPrintable(difference));

    // A copy made by a command is new: its number is at least FIRST_SESSION_NODE_ID
    QVERIFY(T::execute(opened, pdf::PDFContentCommandFactory::createCopy({ basic.r }, opened.context->getEditedRoot(), -1, QTransform::fromTranslate(100.0, 0.0))));
    H::settle();
    const std::vector<NodeReference> paths = H::nodes(opened.context, pdf::PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(2));
    const NodeReference copy = paths[1];
    QVERIFY(copy.node.value >= pdf::PDFContentEditSession::FIRST_SESSION_NODE_ID);
    difference = check(copy, path, QStringLiteral("New"));
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
    session->setNodeLocked(copy, true);
    difference = check(copy, path, QStringLiteral("New · Locked"));
    QVERIFY2(difference.isEmpty(), qPrintable(difference));

    // Nothing to read
    const Model::RowTexts none = Model::getRowTexts(nullptr, basic.r);
    QVERIFY(none.name.isEmpty() && none.description.isEmpty());
    const Model::RowTexts invalid = Model::getRowTexts(opened.context, NodeReference());
    QVERIFY(invalid.name.isEmpty() && invalid.description.isEmpty());
    const Model::RowTexts unknown = Model::getRowTexts(opened.context, NodeReference{ basic.r.container, pdf::PDFContentNodeId{ 999999 } });
    QVERIFY(unknown.name.isEmpty() && unknown.description.isEmpty());
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::rowTextsOfFormContent()
{
    // A read-only row of the content of a form under the row of its use (stage E4, P44) is built by the same rule: the
    // square of the form Fm1 is "Path Rectangle" for getRowTexts (a node of the container of the form) and for its row.
    // M1400.
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    using Model = pdf::PDFAppEditContentObjectsModel;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createFullDocument(), QStringLiteral("rowform.pdf"));
    QVERIFY(opened.isValid());
    Model* model = T::model(opened.context);
    QVERIFY(model);
    const NodeReference use = H::first(opened.context, pdf::PDFContentNodeKind::FormUse);
    const pdf::PDFObjectReference formObject = T::xobjectOf(opened.context, use);
    QVERIFY(formObject.isValid());
    const pdf::PDFContentContainerPointer formContainer = opened.context->getSession()->getContainer(pdf::PDFContentContainerKey::createForm(formObject));
    QVERIFY(formContainer);
    const std::vector<NodeReference> formPaths = pdftest::ContentTestDocuments::findNodeReferences(formContainer, pdf::PDFContentNodeKind::Path);
    QCOMPARE(formPaths.size(), size_t(1));

    const QModelIndex useIndex = model->getIndex(use);
    QVERIFY(useIndex.isValid());
    model->setIndexExpanded(useIndex, true);
    QVERIFY(H::waitFor([model, &use]() { return model->rowCount(model->getIndex(use)) == 1; }));
    H::settle();
    const QModelIndex formRow = model->index(0, 0, model->getIndex(use));
    QVERIFY(model->isFormContent(formRow));
    const QString difference = T::compareRow(QStringLiteral("Path Rectangle"), QString(), Model::getRowTexts(opened.context, formPaths[0]), T::rowOf(formRow));
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::rowTextsOfRenamedLayer()
{
    // A layer content is named by the layers model of the session: after Rename (a command; the document keeps the old
    // name until the write) both texts are "Layer content Renamed". M1401 (the name of the document).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    using Model = pdf::PDFAppEditContentObjectsModel;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createFullDocument(), QStringLiteral("rowlayer.pdf"));
    QVERIFY(opened.isValid());
    Model* model = T::model(opened.context);
    QVERIFY(model);
    const NodeReference layerContent = H::first(opened.context, pdf::PDFContentNodeKind::MarkedContent);
    QVERIFY(layerContent.isValid());
    const pdf::PDFContentNodePointer layerNode = opened.context->getContainer()->getNode(layerContent.node);
    QVERIFY(layerNode && layerNode->getData().optionalContent.isValid());
    QVERIFY(T::execute(opened, pdf::PDFContentLayerCommands::createRenameLayer(layerNode->getData().optionalContent, QStringLiteral("Renamed"))));
    H::settle();

    const NodeReference renamed = H::first(opened.context, pdf::PDFContentNodeKind::MarkedContent);
    const QString difference = T::compareRow(QStringLiteral("Layer content Renamed"), QString(), Model::getRowTexts(opened.context, renamed), T::rowOf(model->getIndex(renamed)));
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
    H::close(opened);
}

// ------------------------------------------------------------------ the list and the canvas

void AppToolContentAccessibleObjectsTest::identifierText()
{
    // The contract, 2.2: "editContentObject-<container>-<node>" - a page by its index from 0, a form and a pattern
    // cell by the object number of their stream (with "g" and the generation number, when it is not 0), the node in
    // decimal; nothing for a reference, which is not valid
    using Key = pdf::PDFContentContainerKey;
    const auto reference = [](const Key& key, quint64 node) { return NodeReference{ key, pdf::PDFContentNodeId{ node } }; };

    QCOMPARE(Objects::getIdentifier(reference(Key::createPage(0, pdf::PDFObjectReference(3, 0)), 57)), QStringLiteral("editContentObject-page0-57"));
    QCOMPARE(Objects::getIdentifier(reference(Key::createPage(11, pdf::PDFObjectReference(40, 0)), Q_UINT64_C(4294967296))), QStringLiteral("editContentObject-page11-4294967296"));
    QCOMPARE(Objects::getIdentifier(reference(Key::createForm(pdf::PDFObjectReference(12, 0)), 8)), QStringLiteral("editContentObject-form12-8"));
    QCOMPARE(Objects::getIdentifier(reference(Key::createForm(pdf::PDFObjectReference(12, 1)), 8)), QStringLiteral("editContentObject-form12g1-8"));
    QCOMPARE(Objects::getIdentifier(reference(Key::createPatternCell(pdf::PDFObjectReference(15, 0)), 4)), QStringLiteral("editContentObject-pattern15-4"));
    QCOMPARE(Objects::getIdentifier(NodeReference()), QString());
    QCOMPARE(Objects::getIdentifier(reference(Key::createPage(0, pdf::PDFObjectReference(3, 0)), 0)), QString());
}

void AppToolContentAccessibleObjectsTest::canvasListsObjects()
{
    // 4.1, 1.1, 1.2: the canvas is a List named "Page canvas"; its leading children are the objects R, T, I as
    // ListItems in the order of the content, the children behind them (the scroll bars, the corner) are no ListItem
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("list.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QVERIFY(basic.isValid());
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    QCOMPARE(canvas->role(), QAccessible::List);
    QCOMPARE(canvas->text(QAccessible::Name), QStringLiteral("Page canvas"));
    QCOMPARE(T::identifiers(canvas), T::identifiersOf({ basic.r, basic.t, basic.i }));
    for (int i = 3; i < canvas->childCount(); ++i)
    {
        QVERIFY(canvas->child(i));
        QVERIFY(canvas->child(i)->role() != QAccessible::ListItem);
    }
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::childBasics()
{
    // 3.1: a child is a ListItem without an object, its parent is the canvas, it has no children; the canvas gives one
    // interface for one identity
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("basics.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    QAccessibleInterface* text = T::childOf(canvas, basic.t);
    QVERIFY(text);
    QCOMPARE(text->role(), QAccessible::ListItem);
    QCOMPARE(text->object(), nullptr);
    QCOMPARE(text->parent(), canvas);
    QCOMPARE(canvas->indexOfChild(text), 1);
    QCOMPARE(text->childCount(), 0);
    QCOMPARE(text->child(0), nullptr);
    QCOMPARE(text->window(), opened.view()->window()->windowHandle());
    QCOMPARE(canvas->child(1), text);
    QCOMPARE(canvas->child(1), canvas->child(1));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::childNameIsRowText()
{
    // 3.2, 3.3: the name and the description of a child are the texts of its row of the tab Objects
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("names.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    const std::vector<QAccessibleInterface*> children = H::objectChildren(canvas);
    QCOMPARE(children.size(), size_t(3));
    QCOMPARE(children[0]->text(QAccessible::Name), QStringLiteral("Path Rectangle"));
    QCOMPARE(children[1]->text(QAccessible::Name), QStringLiteral("Text “AB”"));
    QCOMPARE(children[2]->text(QAccessible::Name), QStringLiteral("Image 2 × 2 px"));
    for (QAccessibleInterface* child : children)
    {
        QCOMPARE(child->text(QAccessible::Description), QString());
    }

    const QAccessible::Id rectangle = T::id(children[0]);
    opened.context->getSession()->setNodeLocked(basic.r, true);
    H::settle();
    QVERIFY(T::resolve(rectangle));
    QCOMPARE(T::resolve(rectangle)->text(QAccessible::Description), QStringLiteral("Locked"));
    QCOMPARE(T::resolve(rectangle)->text(QAccessible::Name), QStringLiteral("Path Rectangle"));
    opened.context->getSession()->setNodeHidden(basic.r, true);
    H::settle();
    QVERIFY(T::resolve(rectangle));
    QCOMPARE(T::resolve(rectangle)->text(QAccessible::Description), QStringLiteral("Locked · Hidden"));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::childIdentifierIsStable()
{
    // 2.2, 2.4: the identifier is "editContentObject-page0-<node>"; a move, its undo and Preview keep the identity (the
    // same Id); a form entered and left ends it - the same identifier comes back with a new interface
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    {
        pdftest::AppToolShellFixture fixture;
        QVERIFY(fixture.window);
        AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("stable.pdf"));
        QVERIFY(opened.isValid());
        AccessibleObjectsTestClient client;
        const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
        QAccessibleInterface* canvas = H::canvas(opened.view());
        QVERIFY(canvas);
        const QString expected = QStringLiteral("editContentObject-page0-%1").arg(basic.r.node.value);
        QAccessibleInterface* rectangle = T::childOf(canvas, basic.r);
        QVERIFY(rectangle);
        QCOMPARE(H::identifier(rectangle), expected);
        const QAccessible::Id id = T::id(rectangle);

        QVERIFY(T::execute(opened, pdf::PDFContentCommandFactory::createTransform({ basic.r }, QTransform::fromTranslate(5.0, 0.0))));
        H::settle();
        QCOMPARE(T::id(T::childOf(canvas, basic.r)), id);
        QCOMPARE(H::identifier(T::resolve(id)), expected);

        QVERIFY(opened.context->getSession()->undo().has_value());
        H::settle();
        QCOMPARE(T::id(T::childOf(canvas, basic.r)), id);
        QCOMPARE(H::identifier(T::resolve(id)), expected);

        opened.context->setPreviewActive(true);
        H::settle();
        QVERIFY(opened.context->isPreviewActive());
        QCOMPARE(T::id(T::childOf(canvas, basic.r)), id);
        opened.context->setPreviewActive(false);
        H::settle();
        QCOMPARE(T::id(T::childOf(canvas, basic.r)), id);
        QCOMPARE(H::identifier(T::resolve(id)), expected);
        H::close(opened);
    }
    {
        pdftest::AppToolShellFixture fixture;
        QVERIFY(fixture.window);
        AccessibleObjectsTestOpened opened = H::open(fixture, H::createFullDocument(), QStringLiteral("stableform.pdf"));
        QVERIFY(opened.isValid());
        AccessibleObjectsTestClient client;
        const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
        QAccessibleInterface* canvas = H::canvas(opened.view());
        QVERIFY(canvas);
        QAccessibleInterface* rectangle = T::childOf(canvas, basic.r);
        QVERIFY(rectangle);
        const QString identifier = H::identifier(rectangle);
        const QAccessible::Id id = T::id(rectangle);

        QVERIFY(T::enter(opened, H::first(opened.context, pdf::PDFContentNodeKind::FormUse)));
        QVERIFY(T::leave(opened));
        QAccessibleInterface* again = T::childOf(H::canvas(opened.view()), basic.r);
        QVERIFY(again);
        QCOMPARE(H::identifier(again), identifier);
        QVERIFY(T::id(again) != id);
        QCOMPARE(T::resolve(id), nullptr);
        H::close(opened);
    }
}

void AppToolContentAccessibleObjectsTest::childIdentifierOfNewObject()
{
    // 2.2: a node made by a command has a number from 4294967296 up, its child names it
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("newobject.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QVERIFY(T::execute(opened, pdf::PDFContentCommandFactory::createCopy({ basic.r }, opened.context->getEditedRoot(), -1, QTransform::fromTranslate(100.0, 0.0))));
    H::settle();
    const std::vector<NodeReference> paths = H::nodes(opened.context, pdf::PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(2));
    const NodeReference copy = paths[1];
    QVERIFY(copy.node.value >= Q_UINT64_C(4294967296));
    QAccessibleInterface* child = T::childOf(H::canvas(opened.view()), copy);
    QVERIFY(child);
    QCOMPARE(H::identifier(child), QStringLiteral("editContentObject-page0-%1").arg(copy.node.value));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::childRectFollowsView()
{
    // 3.5: the box of R (10 10 50 50 of the page) through the transform of the view, on the screen. px = pt: 50 x 50
    // pixels whose top left corner is the image of the page point (10, 60) (y goes up on the page, down on the screen);
    // the zoom doubled: 100 x 100 at the image of that point; a scroll by 30 pixels moves it by 30 pixels the other way;
    // /Rotate 90: 50 x 50 at the minimum of the images of the four corners
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    {
        pdftest::AppToolShellFixture fixture;
        QVERIFY(fixture.window);
        AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("rect.pdf"));
        QVERIFY(opened.isValid());
        AccessibleObjectsTestClient client;
        pdf::PDFAppEditContentView* view = opened.view();
        H::setPixelPerPoint(view);
        const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
        QAccessibleInterface* rectangle = T::childOf(H::canvas(view), basic.r);
        QVERIFY(rectangle);
        QCOMPARE(rectangle->rect(), QRect(T::screenPoint(view, QPointF(10.0, 60.0)), QSize(50, 50)));

        view->setZoom(view->getZoom() * 2.0);
        H::settle();
        QCOMPARE(rectangle->rect(), QRect(T::screenPoint(view, QPointF(10.0, 60.0)), QSize(100, 100)));

        // 30 pixels to the right where the range allows it, else to the left
        const QRect before = rectangle->rect();
        QScrollBar* bar = view->horizontalScrollBar();
        QVERIFY(bar->maximum() - bar->minimum() >= 30);
        const int step = bar->value() + 30 <= bar->maximum() ? 30 : -30;
        const int value = bar->value();
        bar->setValue(value + step);
        H::settle();
        QCOMPARE(bar->value(), value + step);
        QCOMPARE(rectangle->rect(), before.translated(-step, 0));
        H::close(opened);
    }
    {
        pdftest::AppToolShellFixture fixture;
        QVERIFY(fixture.window);
        AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(90), QStringLiteral("rectrotated.pdf"));
        QVERIFY(opened.isValid());
        AccessibleObjectsTestClient client;
        pdf::PDFAppEditContentView* view = opened.view();
        H::setPixelPerPoint(view);
        const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
        QAccessibleInterface* rectangle = T::childOf(H::canvas(view), basic.r);
        QVERIFY(rectangle);
        const QPoint corners[] = { T::screenPoint(view, QPointF(10.0, 10.0)), T::screenPoint(view, QPointF(60.0, 10.0)),
                                   T::screenPoint(view, QPointF(10.0, 60.0)), T::screenPoint(view, QPointF(60.0, 60.0)) };
        QPoint topLeft = corners[0];
        for (const QPoint& corner : corners)
        {
            topLeft = QPoint(qMin(topLeft.x(), corner.x()), qMin(topLeft.y(), corner.y()));
        }
        QCOMPARE(rectangle->rect(), QRect(topLeft, QSize(50, 50)));
        H::close(opened);
    }
}

void AppToolContentAccessibleObjectsTest::childRectOfLine()
{
    // 3.5: a horizontal line 10 100 - 60 100 is 50 x 1 pixels (a height of 0 becomes 1) at the image of (10, 100)
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createDocument(H::basicContent() + QByteArrayLiteral("10 100 m 60 100 l S\n")), QStringLiteral("line.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    pdf::PDFAppEditContentView* view = opened.view();
    H::setPixelPerPoint(view);
    const std::vector<NodeReference> paths = H::nodes(opened.context, pdf::PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(2));
    QAccessibleInterface* line = T::childOf(H::canvas(view), paths[1]);
    QVERIFY(line);
    QCOMPARE(line->rect(), QRect(T::screenPoint(view, QPointF(10.0, 100.0)), QSize(50, 1)));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::childStates()
{
    // 3.6: selectable and focusable without a lock; selected = in the selection; focused = the key object while the view
    // has the focus
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("states.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    QAccessibleInterface* rectangle = T::childOf(canvas, basic.r);
    QAccessibleInterface* text = T::childOf(canvas, basic.t);
    QVERIFY(rectangle && text);
    const QAccessible::Id rectangleId = T::id(rectangle);
    const QAccessible::Id textId = T::id(text);

    QAccessible::State state = rectangle->state();
    QVERIFY(state.selectable);
    QVERIFY(state.focusable);
    QVERIFY(!state.selected);
    QVERIFY(!state.focused);
    QVERIFY(!state.readOnly);
    QVERIFY(!state.disabled);
    QVERIFY(!state.offscreen);

    opened.selection()->setNode(basic.r);
    H::settle();
    QVERIFY(T::resolve(rectangleId)->state().selected);
    QVERIFY(T::focusView(opened));
    H::settle();
    QVERIFY(T::resolve(rectangleId)->state().focused);
    QVERIFY(!T::resolve(textId)->state().focused);

    opened.selection()->setNodes({ basic.r, basic.t });
    H::settle();
    QCOMPARE(opened.selection()->getKeyNode(), basic.t);
    QVERIFY(T::resolve(rectangleId)->state().selected);
    QVERIFY(T::resolve(textId)->state().selected);
    QVERIFY(T::resolve(textId)->state().focused);
    QVERIFY(!T::resolve(rectangleId)->state().focused);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::childStateOffscreen()
{
    // 3.6, 3.5: an object out of the viewport is offscreen and keeps its whole rectangle. px = pt; the viewport is made
    // at most 200 pixels high and scrolled to the top of the scene: its bottom edge shows the page at y = 200 - h / 2 >
    // 60 (the scene has half a viewport around the page), so R (y 10 - 60) is below it
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("offscreen.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    pdf::PDFAppEditContentView* view = opened.view();
    view->setMaximumHeight(200);
    H::settle();
    H::setPixelPerPoint(view);
    view->verticalScrollBar()->setValue(view->verticalScrollBar()->minimum());
    H::settle();
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    const QRect expected(T::screenPoint(view, QPointF(10.0, 60.0)), QSize(50, 50));
    QVERIFY(!T::viewportRect(view).intersects(expected));

    QAccessibleInterface* rectangle = T::childOf(H::canvas(view), basic.r);
    QVERIFY(rectangle);
    QVERIFY(rectangle->state().offscreen);
    QCOMPARE(rectangle->rect(), expected);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::lockedObjectIsListedReadOnly()
{
    // Decision 2, 3.6, 3.7, 4.6, 5.2: a locked object is listed read only, without actions; a request on it is refused;
    // selectAll selects the objects, which are not locked. An object inside of a locked group has the same states, but
    // its description has no "Locked" (3.3: the lock of the node itself)
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    {
        pdftest::AppToolShellFixture fixture;
        QVERIFY(fixture.window);
        AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("locked.pdf"));
        QVERIFY(opened.isValid());
        AccessibleObjectsTestClient client;
        const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
        opened.context->getSession()->setNodeLocked(basic.r, true);
        H::settle();
        QAccessibleInterface* canvas = H::canvas(opened.view());
        QVERIFY(canvas);
        const std::vector<QAccessibleInterface*> children = H::objectChildren(canvas);
        QCOMPARE(children.size(), size_t(3));
        QAccessibleInterface* rectangle = children[0];
        QCOMPARE(H::identifier(rectangle), Objects::getIdentifier(basic.r));
        const QAccessible::State state = rectangle->state();
        QVERIFY(state.readOnly);
        QVERIFY(!state.selectable);
        QVERIFY(!state.focusable);
        QVERIFY(rectangle->actionInterface());
        QVERIFY(rectangle->actionInterface()->actionNames().isEmpty());

        QAccessibleSelectionInterface* selection = canvas->selectionInterface();
        QVERIFY(selection);
        QVERIFY(!selection->select(rectangle));
        QCOMPARE(opened.objects()->getPendingRequestCount(), 0);
        rectangle->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
        QCOMPARE(opened.objects()->getPendingRequestCount(), 0);
        QVERIFY(selection->selectAll());
        H::settle();
        QCOMPARE(opened.selection()->getNodes(), std::vector<NodeReference>({ basic.t, basic.i }));
        H::close(opened);
    }
    {
        pdftest::AppToolShellFixture fixture;
        QVERIFY(fixture.window);
        AccessibleObjectsTestOpened opened = H::open(fixture, H::createDocument(QByteArrayLiteral("q 1 0 0 rg 10 10 50 50 re f Q\n")), QStringLiteral("lockedgroup.pdf"));
        QVERIFY(opened.isValid());
        AccessibleObjectsTestClient client;
        const NodeReference path = H::first(opened.context, pdf::PDFContentNodeKind::Path);
        const NodeReference group = T::parentOf(opened.context, path);
        QVERIFY(group.isValid());
        opened.context->getSession()->setNodeLocked(group, true);
        H::settle();
        QAccessibleInterface* canvas = H::canvas(opened.view());
        const std::vector<QAccessibleInterface*> children = H::objectChildren(canvas);
        QCOMPARE(children.size(), size_t(1));
        QCOMPARE(H::identifier(children[0]), Objects::getIdentifier(path));
        const QAccessible::State state = children[0]->state();
        QVERIFY(state.readOnly);
        QVERIFY(!state.selectable);
        QVERIFY(!state.focusable);
        QCOMPARE(children[0]->text(QAccessible::Description), QString());
        H::close(opened);
    }
}

void AppToolContentAccessibleObjectsTest::clippingPathListedOnlyWhenShown()
{
    // 1.2, 1.5, 2.4: F has 7 objects; with View > Clipping paths 8 - the clipping path (index 6) in front of the shading;
    // off again its child is not valid
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createFullDocument(), QStringLiteral("clipping.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    QCOMPARE(H::objectChildren(canvas).size(), size_t(7));

    pdf::PDFAppEditContentOptions* options = opened.context->getOptions();
    options->setValue(QString::fromLatin1(pdf::PDFAppEditContentOptions::SHOW_CLIPPING_PATHS), true);
    H::settle();
    const std::vector<QAccessibleInterface*> children = H::objectChildren(canvas);
    QCOMPARE(children.size(), size_t(8));
    QAccessibleInterface* clip = children[6];
    QCOMPARE(clip->text(QAccessible::Name), QStringLiteral("Clipping path Rectangle"));
    QCOMPARE(clip->text(QAccessible::Description), QStringLiteral("Clipping"));
    QCOMPARE(children[7]->text(QAccessible::Name), QStringLiteral("Shading Sh1"));
    const QAccessible::Id clipId = T::id(clip);

    options->setValue(QString::fromLatin1(pdf::PDFAppEditContentOptions::SHOW_CLIPPING_PATHS), false);
    QVERIFY(!clip->isValid());
    H::settle();
    QCOMPARE(H::objectChildren(canvas).size(), size_t(7));
    QVERIFY(!T::isLive(clipId));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::isolationListsEditedContainer()
{
    // 1.3, 2.2: inside of the form the list is the content of the form (identifiers of the form); the children of the
    // page are not valid meanwhile; left again, the 7 objects of the page
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createFullDocument(), QStringLiteral("isolation.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    const std::vector<QAccessible::Id> pageIds = T::childIds(canvas);
    QCOMPARE(pageIds.size(), size_t(7));
    const NodeReference use = H::first(opened.context, pdf::PDFContentNodeKind::FormUse);
    const pdf::PDFObjectReference form = T::xobjectOf(opened.context, use);
    QVERIFY(form.isValid());
    QCOMPARE(form.generation, pdf::PDFInteger(0));

    QVERIFY(T::enter(opened, use));
    const NodeReference square = H::first(opened.context, pdf::PDFContentNodeKind::Path);
    QVERIFY(square.isValid());
    const std::vector<QAccessibleInterface*> children = H::objectChildren(canvas);
    QCOMPARE(children.size(), size_t(1));
    QCOMPARE(children[0]->text(QAccessible::Name), QStringLiteral("Path Rectangle"));
    QCOMPARE(H::identifier(children[0]), QStringLiteral("editContentObject-form%1-%2").arg(form.objectNumber).arg(square.node.value));
    for (const QAccessible::Id id : pageIds)
    {
        QVERIFY(!T::isLive(id));
    }

    QVERIFY(T::leave(opened));
    QCOMPARE(H::objectChildren(canvas).size(), size_t(7));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::groupIsolationKeepsInterfaces()
{
    // 1.3, 2.4: a group entered on a page keeps the container - the objects inside keep their interfaces and
    // identifiers; the others are not valid meanwhile
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    const QByteArray content = H::basicContent() + QByteArrayLiteral("q 0 1 0 rg 70 10 20 20 re f 100 10 20 20 re f Q\n");
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createDocument(content), QStringLiteral("group.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    const std::vector<QAccessibleInterface*> before = H::objectChildren(canvas);
    QCOMPARE(before.size(), size_t(5));
    const QAccessible::Id rectangleId = T::id(before[0]);
    const QAccessible::Id first = T::id(before[3]);
    const QAccessible::Id second = T::id(before[4]);
    const QString firstIdentifier = H::identifier(before[3]);
    const QString secondIdentifier = H::identifier(before[4]);
    const std::vector<NodeReference> paths = H::nodes(opened.context, pdf::PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(3));
    const NodeReference group = T::parentOf(opened.context, paths[1]);
    QVERIFY(group.isValid() && group != T::parentOf(opened.context, basic.r));

    QVERIFY(T::enter(opened, group));
    const std::vector<QAccessibleInterface*> inside = H::objectChildren(canvas);
    QCOMPARE(inside.size(), size_t(2));
    QCOMPARE(T::id(inside[0]), first);
    QCOMPARE(T::id(inside[1]), second);
    QCOMPARE(H::identifier(inside[0]), firstIdentifier);
    QCOMPARE(H::identifier(inside[1]), secondIdentifier);
    QVERIFY(!T::isLive(rectangleId));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::previewKeepsListDisabled()
{
    // 1.3, 3.6, 3.7, 4.4, 5.2: Preview keeps the list, every child is disabled and has no action; nothing is hit;
    // every request is refused
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("preview.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    pdf::PDFAppEditContentView* view = opened.view();
    H::setPixelPerPoint(view);
    opened.context->setPreviewActive(true);
    H::settle();
    QVERIFY(opened.context->isPreviewActive());
    QAccessibleInterface* canvas = H::canvas(view);
    QVERIFY(canvas);
    const std::vector<QAccessibleInterface*> children = H::objectChildren(canvas);
    QCOMPARE(children.size(), size_t(3));
    for (QAccessibleInterface* child : children)
    {
        QVERIFY(child->state().disabled);
        QVERIFY(child->actionInterface());
        QVERIFY(child->actionInterface()->actionNames().isEmpty());
    }
    const QPoint middle = T::screenPoint(view, QPointF(35.0, 35.0));
    QCOMPARE(canvas->childAt(middle.x(), middle.y()), nullptr);

    QAccessibleSelectionInterface* selection = canvas->selectionInterface();
    QVERIFY(selection);
    QVERIFY(!selection->select(children[1]));
    QVERIFY(!selection->unselect(children[1]));
    QVERIFY(!selection->selectAll());
    QVERIFY(!selection->clear());
    QCOMPARE(opened.objects()->getPendingRequestCount(), 0);

    const QAccessible::Id rectangleId = T::id(children[0]);
    opened.context->setPreviewActive(false);
    H::settle();
    QVERIFY(T::resolve(rectangleId));
    QVERIFY(!T::resolve(rectangleId)->state().disabled);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::emptyPageHasNoObjects()
{
    // 1.3, 4.4, 4.6: an empty page has no object child, nothing is selected or hit; selectAll is recorded and selects
    // nothing
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createDocument(QByteArray()), QStringLiteral("empty.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    QVERIFY(H::objectChildren(canvas).empty());
    QAccessibleSelectionInterface* selection = canvas->selectionInterface();
    QVERIFY(selection);
    QCOMPARE(selection->selectedItemCount(), 0);
    QVERIFY(selection->selectedItems().isEmpty());
    const QPoint middle = T::viewportRect(opened.view()).center();
    QCOMPARE(canvas->childAt(middle.x(), middle.y()), nullptr);
    QVERIFY(selection->selectAll());
    H::settle();
    QVERIFY(opened.selection()->isEmpty());
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::complexPageListsSelection()
{
    // Decision 4, 1.4, 4.2: a complex page lists the selected objects in the order of their selection; an interface made
    // before for another object is not valid; the description of the canvas ends with the sentence of 4.2
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("complex.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    QAccessibleInterface* text = T::childOf(canvas, basic.t);
    QVERIFY(text);
    const QAccessible::Id textId = T::id(text);
    const QString sentence = QStringLiteral("Only the selected objects are listed here; the Objects tab lists every object.");

    opened.scene()->setComplexPageForced(true);
    H::settle();
    QVERIFY(H::objectChildren(canvas).empty());
    opened.selection()->setNodes({ basic.i, basic.r });
    H::settle();
    QCOMPARE(T::identifiers(canvas), T::identifiersOf({ basic.i, basic.r }));
    QVERIFY(!T::isLive(textId));
    QVERIFY2(canvas->text(QAccessible::Description).endsWith(sentence), qPrintable(canvas->text(QAccessible::Description)));

    opened.scene()->setComplexPageForced(false);
    QCOMPARE(T::identifiers(canvas), T::identifiersOf({ basic.r, basic.t, basic.i }));
    opened.selection()->clear();
    H::settle();
    QVERIFY2(!canvas->text(QAccessible::Description).contains(sentence), qPrintable(canvas->text(QAccessible::Description)));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::complexPageListsAtMostTwoThousand()
{
    // 1.4: at most MAXIMUM_COMPLEX_CHILDREN (2 000) selected objects are children; the 2 001st is none
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createDocument(T::squares(2001)), QStringLiteral("complexbound.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const std::vector<NodeReference> squares = H::nodes(opened.context, pdf::PDFContentNodeKind::Path);
    QCOMPARE(squares.size(), size_t(2001));
    opened.scene()->setComplexPageForced(true);
    opened.selection()->setNodes(squares);
    H::settle();
    QCOMPARE(opened.selection()->getCount(), 2001);

    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    const std::vector<QAccessibleInterface*> children = H::objectChildren(canvas);
    QCOMPARE(children.size(), size_t(2000));
    QCOMPARE(H::identifier(children.back()), Objects::getIdentifier(squares[1999]));
    QAccessibleSelectionInterface* selection = canvas->selectionInterface();
    QVERIFY(selection);
    QCOMPARE(selection->selectedItemCount(), 2000);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::interfacesCreatedOnDemand()
{
    // 7.1, 8.2: childCount creates no interface; child(1) creates one, which stays the one
    using H = AccessibleObjectsTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("demand.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    Objects* objects = opened.objects();
    QVERIFY(objects);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    QVERIFY(canvas->childCount() >= 3);
    QCOMPARE(objects->getCreatedInterfaceCount(), 0);
    QVERIFY(canvas->child(1));
    QCOMPARE(objects->getCreatedInterfaceCount(), 1);
    QCOMPARE(objects->getLiveInterfaceCount(), 1);
    QVERIFY(canvas->child(1));
    QCOMPARE(objects->getCreatedInterfaceCount(), 1);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::noWorkWhenInactive()
{
    // 8.1: without a client nothing is created and no list is computed, whatever the user does
    using H = AccessibleObjectsTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("inactive.pdf"));
    QVERIFY(opened.isValid());
    QVERIFY(!QAccessible::isActive());
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    Objects* objects = opened.objects();
    QVERIFY(objects);

    opened.selection()->setNode(basic.r);
    H::settle();
    opened.selection()->setNodes({ basic.r, basic.t });
    H::settle();
    opened.selection()->clear();
    H::settle();
    opened.view()->setFocus(Qt::OtherFocusReason);
    H::settle();
    QTest::keyClick(opened.view(), Qt::Key_Tab);
    H::settle();
    QVERIFY(opened.context->execute(pdf::PDFContentCommandFactory::createTransform({ basic.r }, QTransform::fromTranslate(5.0, 0.0))));
    H::settle();
    QCOMPARE(objects->getCreatedInterfaceCount(), 0);
    QCOMPARE(objects->getListBuildCount(), 0);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::listIsCachedByItsKey()
{
    // 1.5: the list is computed once per key; a command changes the version of the container (a new list), a change of
    // the selection does not change the key of a page, which is not complex
    using H = AccessibleObjectsTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("cache.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    Objects* objects = opened.objects();
    QVERIFY(objects);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    for (int i = 0; i < 10; ++i)
    {
        canvas->childCount();
    }
    QCOMPARE(objects->getListBuildCount(), 1);
    QVERIFY(opened.context->execute(pdf::PDFContentCommandFactory::createTransform({ basic.r }, QTransform::fromTranslate(5.0, 0.0))));
    H::settle();
    canvas->childCount();
    QCOMPARE(objects->getListBuildCount(), 2);
    opened.selection()->setNode(basic.t);
    H::settle();
    canvas->childCount();
    QCOMPARE(objects->getListBuildCount(), 2);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::childAtHitsTopmost()
{
    // 4.4: the topmost object under the point within HIT_TOLERANCE (6) pixels of the screen. px = pt: the left edge of
    // R is the page x = 10; 4 pixels left of it R is hit, 9 pixels left nothing. A blue square 30 30 50 50 painted
    // after R covers the page point (45, 45), which lies in both
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    const QByteArray content = H::basicContent() + QByteArrayLiteral("0 0 1 rg 30 30 50 50 re f\n");
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createDocument(content), QStringLiteral("hit.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    pdf::PDFAppEditContentView* view = opened.view();
    H::setPixelPerPoint(view);
    const std::vector<NodeReference> paths = H::nodes(opened.context, pdf::PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(2));
    QAccessibleInterface* canvas = H::canvas(view);
    QVERIFY(canvas);

    const QPoint middle = T::screenPoint(view, QPointF(20.0, 20.0));
    QCOMPARE(H::identifier(canvas->childAt(middle.x(), middle.y())), Objects::getIdentifier(paths[0]));
    const QPoint edge = T::screenPoint(view, QPointF(10.0, 20.0));
    QCOMPARE(H::identifier(canvas->childAt(edge.x() - 4, edge.y())), Objects::getIdentifier(paths[0]));
    QCOMPARE(canvas->childAt(edge.x() - 9, edge.y()), nullptr);
    const QPoint both = T::screenPoint(view, QPointF(45.0, 45.0));
    QCOMPARE(H::identifier(canvas->childAt(both.x(), both.y())), Objects::getIdentifier(paths[1]));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::focusChildIsKeyObject()
{
    // 4.5: the child of the key object while the view has the focus; the canvas without a selection
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("focuschild.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QVERIFY(T::focusView(opened));
    H::settle();
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    QCOMPARE(canvas->focusChild(), canvas);
    opened.selection()->setNode(basic.t);
    H::settle();
    QCOMPARE(H::identifier(canvas->focusChild()), Objects::getIdentifier(basic.t));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::selectionInterfaceReads()
{
    // 4.6, 4.1: the selected children in the order of the list; the canvas is multiSelectable
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("selectionreads.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    opened.selection()->setNodes({ basic.i, basic.r });
    H::settle();
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    QAccessibleSelectionInterface* selection = canvas->selectionInterface();
    QVERIFY(selection);
    QCOMPARE(selection->selectedItemCount(), 2);
    QStringList selected;
    for (QAccessibleInterface* item : selection->selectedItems())
    {
        selected << H::identifier(item);
    }
    QCOMPARE(selected, T::identifiersOf({ basic.r, basic.i }));
    QCOMPARE(H::identifier(selection->selectedItem(0)), Objects::getIdentifier(basic.r));
    QCOMPARE(H::identifier(selection->selectedItem(1)), Objects::getIdentifier(basic.i));
    QCOMPARE(selection->selectedItem(2), nullptr);
    QVERIFY(selection->isSelected(T::childOf(canvas, basic.r)));
    QVERIFY(!selection->isSelected(T::childOf(canvas, basic.t)));
    QVERIFY(canvas->state().multiSelectable);
    H::close(opened);
}

// ------------------------------------------------------------------ requests

void AppToolContentAccessibleObjectsTest::clientSelectIsQueued()
{
    // 5.1, 5.3: select records a request; the selection changes in the turn
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("select.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas && canvas->selectionInterface());
    QVERIFY(canvas->selectionInterface()->select(T::childOf(canvas, basic.t)));
    QVERIFY(opened.selection()->isEmpty());
    QCOMPARE(opened.objects()->getPendingRequestCount(), 1);
    H::settle();
    QCOMPARE(opened.selection()->getNodes(), std::vector<NodeReference>({ basic.t }));
    QCOMPARE(opened.objects()->getPendingRequestCount(), 0);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::clientSelectAfterClearIsOneChange()
{
    // 5.3: clear and select of one turn (Select of UI Automation) are one setNodes: one changed, none when the
    // selection is that already
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("clearselect.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    opened.selection()->setNode(basic.r);
    H::settle();
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas && canvas->selectionInterface());
    QAccessibleSelectionInterface* selection = canvas->selectionInterface();

    QSignalSpy changed(opened.selection(), &pdf::PDFAppEditContentSelection::changed);
    QVERIFY(selection->clear());
    QVERIFY(selection->select(T::childOf(canvas, basic.t)));
    H::settle();
    QCOMPARE(opened.selection()->getNodes(), std::vector<NodeReference>({ basic.t }));
    QCOMPARE(changed.size(), 1);

    changed.clear();
    QVERIFY(selection->clear());
    QVERIFY(selection->select(T::childOf(canvas, basic.t)));
    H::settle();
    QCOMPARE(opened.selection()->getNodes(), std::vector<NodeReference>({ basic.t }));
    QCOMPARE(changed.size(), 0);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::clientUnselect()
{
    // 5.3: unselect removes the object
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("unselect.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    opened.selection()->setNodes({ basic.r, basic.t });
    H::settle();
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas && canvas->selectionInterface());
    QVERIFY(canvas->selectionInterface()->unselect(T::childOf(canvas, basic.r)));
    H::settle();
    QCOMPARE(opened.selection()->getNodes(), std::vector<NodeReference>({ basic.t }));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::clientSelectAll()
{
    // 4.6, 5.3: selectAll selects getSelectableLeaves, in the order of the content
    using H = AccessibleObjectsTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("selectall.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas && canvas->selectionInterface());
    QVERIFY(canvas->selectionInterface()->selectAll());
    H::settle();
    QCOMPARE(opened.selection()->getNodes(), std::vector<NodeReference>({ basic.r, basic.t, basic.i }));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::clientClear()
{
    // 5.3: clear selects nothing
    using H = AccessibleObjectsTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("clear.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    opened.selection()->setNode(basic.r);
    H::settle();
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas && canvas->selectionInterface());
    QVERIFY(canvas->selectionInterface()->clear());
    H::settle();
    QVERIFY(opened.selection()->isEmpty());
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::clientRequestOfGoneObject()
{
    // 5.4: a request, whose object left the list before its turn, is skipped
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("gone.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas && canvas->selectionInterface());
    QVERIFY(canvas->selectionInterface()->select(T::childOf(canvas, basic.i)));
    QVERIFY(opened.context->execute(pdf::PDFContentCommandFactory::createDelete({ basic.i })));
    H::settle();
    QVERIFY(opened.selection()->isEmpty());
    QCOMPARE(opened.objects()->getPendingRequestCount(), 0);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::clientRequestRefusedForForeign()
{
    // 5.2, 4.6: select and unselect of the canvas itself, of a child, which is no object, and of nullptr are refused
    using H = AccessibleObjectsTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("foreign.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas && canvas->selectionInterface());
    QAccessibleSelectionInterface* selection = canvas->selectionInterface();
    std::vector<QAccessibleInterface*> foreign = { canvas, nullptr };
    const size_t objectCount = H::objectChildren(canvas).size();
    if (canvas->childCount() > int(objectCount))
    {
        // A scroll bar or the corner (1.1), when the view shows one
        foreign.push_back(canvas->child(int(objectCount)));
    }
    for (QAccessibleInterface* accessible : foreign)
    {
        QVERIFY(!selection->select(accessible));
        QVERIFY(!selection->unselect(accessible));
        QVERIFY(!selection->isSelected(accessible));
    }
    QCOMPARE(opened.objects()->getPendingRequestCount(), 0);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::requestQueueIsBounded()
{
    // 5.2: MAXIMUM_REQUESTS (256) requests may wait; the 257th is refused
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("bounded.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas && canvas->selectionInterface());
    QAccessibleInterface* text = T::childOf(canvas, basic.t);
    QVERIFY(text);
    QCOMPARE(Objects::MAXIMUM_REQUESTS, 256);
    for (int i = 0; i < 256; ++i)
    {
        QVERIFY2(canvas->selectionInterface()->select(text), qPrintable(QString::number(i)));
    }
    QVERIFY(!canvas->selectionInterface()->select(text));
    QCOMPARE(opened.objects()->getPendingRequestCount(), 256);
    H::settle();
    QCOMPARE(opened.selection()->getNodes(), std::vector<NodeReference>({ basic.t }));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::pressEditsObject()
{
    // 3.7, 5.1: pressAction of a text is Enter of the tool Select on it: the user types in it after the turns, not in
    // the call
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("press.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* text = T::childOf(H::canvas(opened.view()), basic.t);
    QVERIFY(text && text->actionInterface());
    text->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
    QVERIFY(!opened.scene()->getTypingNode().isValid());
    QVERIFY(opened.selection()->isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(opened.scene() && opened.scene()->getTypingNode() == basic.t, H::timeout(5000));
    QCOMPARE(opened.selection()->getNodes(), std::vector<NodeReference>({ basic.t }));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::pressEntersForm()
{
    // 3.7: pressAction of a form use enters the form (one level of the isolation)
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createFullDocument(), QStringLiteral("pressform.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    QAccessibleInterface* use = T::childOf(H::canvas(opened.view()), H::first(opened.context, pdf::PDFContentNodeKind::FormUse));
    QVERIFY(use && use->actionInterface());
    use->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
    QVERIFY(opened.context->getIsolationPath().empty());
    QTRY_COMPARE_WITH_TIMEOUT(opened.context->getIsolationPath().size(), size_t(1), H::timeout(5000));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::setFocusSelectsAndFocuses()
{
    // 3.7: setFocusAction selects the object alone and gives the view the focus, in the turn
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("setfocus.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QVERIFY(T::focusElsewhere(opened));
    QAccessibleInterface* image = T::childOf(H::canvas(opened.view()), basic.i);
    QVERIFY(image && image->actionInterface());
    image->actionInterface()->doAction(QAccessibleActionInterface::setFocusAction());
    QVERIFY(opened.selection()->isEmpty());
    QVERIFY(!opened.view()->hasFocus());
    H::settle();
    QTRY_VERIFY_WITH_TIMEOUT(opened.view()->hasFocus(), H::timeout(5000));
    QCOMPARE(opened.selection()->getNodes(), std::vector<NodeReference>({ basic.i }));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::showMenuOpensContextMenu()
{
    // 3.7: showMenuAction selects the object and asks for the context menu at the middle of its rectangle
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("menu.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    H::setPixelPerPoint(opened.view());
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* rectangle = T::childOf(H::canvas(opened.view()), basic.r);
    QVERIFY(rectangle && rectangle->actionInterface());
    const QPoint center = rectangle->rect().center();
    QCOMPARE(center, QRect(T::screenPoint(opened.view(), QPointF(10.0, 60.0)), QSize(50, 50)).center());

    QSignalSpy menu(opened.context.data(), &Context::contextMenuRequested);
    rectangle->actionInterface()->doAction(QAccessibleActionInterface::showMenuAction());
    QCOMPARE(menu.size(), 0);
    QTRY_COMPARE_WITH_TIMEOUT(menu.size(), 1, H::timeout(5000));
    QCOMPARE(menu.first().at(0).toString(), QString::fromLatin1(pdf::PDFAppEditContentMenuIds::CONTEXT));
    QCOMPARE(menu.first().at(1).toPoint(), center);
    QCOMPARE(opened.selection()->getNodes(), std::vector<NodeReference>({ basic.r }));
    T::closeMenus();
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::actionNamesAndKeys()
{
    // 3.7: press, setFocus, showMenu - in this order, no toggle; the key bindings Return and Shift+F10
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("actions.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* rectangle = T::childOf(H::canvas(opened.view()), basic.r);
    QVERIFY(rectangle);
    QAccessibleActionInterface* actions = rectangle->actionInterface();
    QVERIFY(actions);
    using A = QAccessibleActionInterface;
    QCOMPARE(actions->actionNames(), QStringList({ A::pressAction(), A::setFocusAction(), A::showMenuAction() }));
    QVERIFY(!actions->actionNames().contains(A::toggleAction()));
    QCOMPARE(actions->keyBindingsForAction(A::pressAction()), QStringList({ QKeySequence(Qt::Key_Return).toString(QKeySequence::NativeText) }));
    QCOMPARE(actions->keyBindingsForAction(A::showMenuAction()), QStringList({ QKeySequence(Qt::SHIFT | Qt::Key_F10).toString(QKeySequence::NativeText) }));
    QVERIFY(actions->keyBindingsForAction(A::setFocusAction()).isEmpty());
    QVERIFY(actions->keyBindingsForAction(A::toggleAction()).isEmpty());
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::unknownActionDoesNothing()
{
    // 3.7: doAction of a name, which is not offered, records nothing
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("unknownaction.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* rectangle = T::childOf(H::canvas(opened.view()), basic.r);
    QVERIFY(rectangle && rectangle->actionInterface());
    rectangle->actionInterface()->doAction(QAccessibleActionInterface::toggleAction());
    rectangle->actionInterface()->doAction(QStringLiteral("x"));
    QCOMPARE(opened.objects()->getPendingRequestCount(), 0);
    H::settle();
    QVERIFY(opened.selection()->isEmpty());
    QVERIFY(!opened.scene()->getTypingNode().isValid());
    QVERIFY(opened.context->getIsolationPath().empty());
    H::close(opened);
}

// ------------------------------------------------------------------ events (active rows)

void AppToolContentAccessibleObjectsTest::tabSendsFocusNotAnnouncement()
{
    // Decision 5, 6.6 F1, 6.9: Tab with the focus in the view - one Focus of the child of the new key object, no
    // announcement
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("tab.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    pdf::PDFAppEditContentView* view = opened.view();
    QAccessibleInterface* canvas = H::canvas(view);
    QVERIFY(canvas);
    QVERIFY(T::focusView(opened));
    H::settle();
    const int announcements = view->getAnnouncementCount();

    client.clear();
    QTest::keyClick(view, Qt::Key_Tab);
    H::settle();
    QCOMPARE(opened.selection()->getKeyNode(), basic.r);
    std::vector<AccessibleObjectsTestEvent> focus = T::childEvents(client, QAccessible::Focus);
    QCOMPARE(focus.size(), size_t(1));
    QCOMPARE(focus[0].id, T::id(T::childOf(canvas, basic.r)));
    QCOMPARE(T::count(client, QAccessible::Focus, T::id(canvas)), 0);
    QCOMPARE(T::announcementEvents(client), 0);
    QCOMPARE(view->getAnnouncementCount(), announcements);

    client.clear();
    QTest::keyClick(view, Qt::Key_Tab);
    H::settle();
    QCOMPARE(opened.selection()->getKeyNode(), basic.t);
    focus = T::childEvents(client, QAccessible::Focus);
    QCOMPARE(focus.size(), size_t(1));
    QCOMPARE(focus[0].id, T::id(T::childOf(canvas, basic.t)));
    QCOMPARE(T::announcementEvents(client), 0);
    QCOMPARE(view->getAnnouncementCount(), announcements);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::inactiveTabKeepsAnnouncement()
{
    // 6.9: without a client the announcement of stage E6 stays
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("inactivetab.pdf"));
    QVERIFY(opened.isValid());
    QVERIFY(!QAccessible::isActive());
    pdf::PDFAppEditContentView* view = opened.view();
    QVERIFY(T::focusView(opened));
    H::settle();
    const int announcements = view->getAnnouncementCount();
    QTest::keyClick(view, Qt::Key_Tab);
    H::settle();
    QCOMPARE(view->getAnnouncementCount(), announcements + 1);
    QCOMPARE(view->getAnnouncementText(), QStringLiteral("Path selected. Select tool."));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::multiSelectionKeepsAnnouncement()
{
    // 6.9: a new key object of a selection of more objects - Focus of its child and the announcement
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("multi.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    pdf::PDFAppEditContentView* view = opened.view();
    QAccessibleInterface* canvas = H::canvas(view);
    QVERIFY(canvas);
    QVERIFY(T::focusView(opened));
    opened.selection()->setNode(basic.r);
    H::settle();
    const int announcements = view->getAnnouncementCount();

    client.clear();
    opened.selection()->addNode(basic.t);
    H::settle();
    const std::vector<AccessibleObjectsTestEvent> focus = T::childEvents(client, QAccessible::Focus);
    QCOMPARE(focus.size(), size_t(1));
    QCOMPARE(focus[0].id, T::id(T::childOf(canvas, basic.t)));
    QCOMPARE(view->getAnnouncementCount(), announcements + 1);
    QCOMPARE(view->getAnnouncementText(), QStringLiteral("2 objects selected. Select tool."));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::selectionWithoutFocusIsAnnounced()
{
    // 6.6, 6.9: the view without the focus - no Focus of a child, the announcement stays
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("nofocus.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    pdf::PDFAppEditContentView* view = opened.view();
    QVERIFY(H::canvas(view));
    QVERIFY(T::focusElsewhere(opened));
    H::settle();
    const int announcements = view->getAnnouncementCount();
    client.clear();
    opened.selection()->setNode(basic.r);
    H::settle();
    QVERIFY(T::childEvents(client, QAccessible::Focus).empty());
    QCOMPARE(view->getAnnouncementCount(), announcements + 1);
    QCOMPARE(view->getAnnouncementText(), QStringLiteral("Path selected. Select tool."));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::requestedTextKeepsAnnouncement()
{
    // 6.9: a text requested by announce in the same turn is announced, the Focus of the child is sent too
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("requested.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    pdf::PDFAppEditContentView* view = opened.view();
    QAccessibleInterface* canvas = H::canvas(view);
    QVERIFY(canvas);
    QVERIFY(T::focusView(opened));
    H::settle();
    const int announcements = view->getAnnouncementCount();
    client.clear();
    opened.selection()->setNode(basic.r);
    view->announce(QStringLiteral("Requested text"));
    H::settle();
    const std::vector<AccessibleObjectsTestEvent> focus = T::childEvents(client, QAccessible::Focus);
    QCOMPARE(focus.size(), size_t(1));
    QCOMPARE(focus[0].id, T::id(T::childOf(canvas, basic.r)));
    QCOMPARE(view->getAnnouncementCount(), announcements + 1);
    QCOMPARE(view->getAnnouncementText(), QStringLiteral("Requested text"));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::clearSendsFocusOfCanvas()
{
    // 6.6 F2: the selection cleared while a child had the focus - one Focus of the canvas; the announcement stays
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("clearfocus.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    pdf::PDFAppEditContentView* view = opened.view();
    QAccessibleInterface* canvas = H::canvas(view);
    QVERIFY(canvas);
    QVERIFY(T::focusView(opened));
    opened.selection()->setNode(basic.r);
    H::settle();
    const int announcements = view->getAnnouncementCount();

    client.clear();
    opened.selection()->clear();
    H::settle();
    QVERIFY(T::childEvents(client, QAccessible::Focus).empty());
    QCOMPARE(T::count(client, QAccessible::Focus, T::id(canvas)), 1);
    QCOMPARE(view->getAnnouncementCount(), announcements + 1);
    QCOMPARE(view->getAnnouncementText(), QStringLiteral("No object selected. Select tool."));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::sameKeyObjectSendsNoFocus()
{
    // 6.6, 6.9: the key object stays the focus object - no Focus; the announcement of the selection stays
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("samekey.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    pdf::PDFAppEditContentView* view = opened.view();
    QAccessibleInterface* canvas = H::canvas(view);
    QVERIFY(canvas);
    QVERIFY(T::focusView(opened));
    opened.selection()->setNodes({ basic.r, basic.t });
    H::settle();
    QCOMPARE(opened.selection()->getKeyNode(), basic.t);
    const int announcements = view->getAnnouncementCount();

    client.clear();
    opened.selection()->removeNode(basic.r);
    H::settle();
    QCOMPARE(opened.selection()->getKeyNode(), basic.t);
    QVERIFY(T::childEvents(client, QAccessible::Focus).empty());
    QCOMPARE(T::count(client, QAccessible::Focus, T::id(canvas)), 0);
    QCOMPARE(view->getAnnouncementCount(), announcements + 1);
    QCOMPARE(view->getAnnouncementText(), QStringLiteral("Text selected. Select tool."));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::focusInSendsFocusOfKeyObject()
{
    // 6.6 F1: the view got the focus - Focus of the child of the key object (Qt's own Focus of the view is not
    // counted), no announcement
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("focusin.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    pdf::PDFAppEditContentView* view = opened.view();
    QAccessibleInterface* canvas = H::canvas(view);
    QVERIFY(canvas);
    QVERIFY(T::focusElsewhere(opened));
    opened.selection()->setNode(basic.r);
    H::settle();
    const int announcements = view->getAnnouncementCount();

    client.clear();
    QVERIFY(T::focusView(opened));
    H::settle();
    const std::vector<AccessibleObjectsTestEvent> focus = T::childEvents(client, QAccessible::Focus);
    QCOMPARE(focus.size(), size_t(1));
    QCOMPARE(focus[0].id, T::id(T::childOf(canvas, basic.r)));
    QCOMPARE(T::announcementEvents(client), 0);
    QCOMPARE(view->getAnnouncementCount(), announcements);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::selectionEventsAddRemove()
{
    // 6.5: the single events of the change against the told selection - removed first, then added, each in the order of
    // the list; never SelectionWithin for a few
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("selectionevents.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    const std::vector<QAccessible::Id> order = T::childIds(canvas);
    QCOMPARE(order.size(), size_t(3));

    // The positions 0, 1, 2 are R, T, I
    client.clear();
    opened.selection()->setNode(basic.r);
    H::settle();
    QCOMPARE(T::selectionEvents(client, order), QStringList({ QStringLiteral("+0") }));
    client.clear();
    opened.selection()->addNode(basic.i);
    H::settle();
    QCOMPARE(T::selectionEvents(client, order), QStringList({ QStringLiteral("+2") }));
    client.clear();
    opened.selection()->removeNode(basic.r);
    H::settle();
    QCOMPARE(T::selectionEvents(client, order), QStringList({ QStringLiteral("-0") }));
    client.clear();
    opened.selection()->setNode(basic.t);
    H::settle();
    QCOMPARE(T::selectionEvents(client, order), QStringList({ QStringLiteral("-2"), QStringLiteral("+1") }));
    QCOMPARE(T::count(client, QAccessible::SelectionWithin, T::id(canvas)), 0);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::selectionEventsAboveBound()
{
    // 6.5: more than MAXIMUM_SINGLE_EVENTS (20) changes - one SelectionWithin of the canvas instead; 20 - 20 single
    // events in the order of the list
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    {
        pdftest::AppToolShellFixture fixture;
        QVERIFY(fixture.window);
        AccessibleObjectsTestOpened opened = H::open(fixture, H::createDocument(T::squares(25)), QStringLiteral("within.pdf"));
        QVERIFY(opened.isValid());
        AccessibleObjectsTestClient client;
        QAccessibleInterface* canvas = H::canvas(opened.view());
        QVERIFY(canvas);
        const std::vector<NodeReference> squares = H::nodes(opened.context, pdf::PDFContentNodeKind::Path);
        QCOMPARE(squares.size(), size_t(25));
        client.clear();
        opened.selection()->setNodes(squares);
        H::settle();
        QCOMPARE(T::count(client, QAccessible::SelectionWithin, T::id(canvas)), 1);
        QVERIFY(T::childEvents(client, QAccessible::SelectionAdd).empty());
        QVERIFY(T::childEvents(client, QAccessible::SelectionRemove).empty());
        H::close(opened);
    }
    {
        pdftest::AppToolShellFixture fixture;
        QVERIFY(fixture.window);
        AccessibleObjectsTestOpened opened = H::open(fixture, H::createDocument(T::squares(25)), QStringLiteral("twenty.pdf"));
        QVERIFY(opened.isValid());
        AccessibleObjectsTestClient client;
        QAccessibleInterface* canvas = H::canvas(opened.view());
        QVERIFY(canvas);
        std::vector<NodeReference> squares = H::nodes(opened.context, pdf::PDFContentNodeKind::Path);
        QCOMPARE(squares.size(), size_t(25));
        squares.resize(20);
        client.clear();
        opened.selection()->setNodes(squares);
        H::settle();
        const std::vector<QAccessible::Id> order = T::childIds(canvas);
        QStringList expected;
        for (int i = 0; i < 20; ++i)
        {
            expected << QStringLiteral("+%1").arg(i);
        }
        QCOMPARE(T::selectionEvents(client, order), expected);
        QCOMPARE(T::count(client, QAccessible::SelectionWithin, T::id(canvas)), 0);
        H::close(opened);
    }
}

void AppToolContentAccessibleObjectsTest::commandReordersAndInvalidates()
{
    // 2.4, 6.4, 7.3, 7.4: a deleted object is not valid at once; the turn sends one ObjectReorder of the canvas and
    // deletes its interface; the undo brings the identifier back with a new interface
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("reorder.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    const std::vector<QAccessibleInterface*> children = H::objectChildren(canvas);
    QCOMPARE(children.size(), size_t(3));
    const QAccessible::Id imageId = T::id(children[2]);
    const QString imageIdentifier = H::identifier(children[2]);

    client.clear();
    QVERIFY(opened.context->execute(pdf::PDFContentCommandFactory::createDelete({ basic.i })));
    QVERIFY(!children[2]->isValid());
    QVERIFY(children[0]->isValid());
    QVERIFY(children[1]->isValid());
    H::settle();
    QCOMPARE(T::count(client, QAccessible::ObjectReorder, T::id(canvas)), 1);
    QCOMPARE(T::resolve(imageId), nullptr);

    QVERIFY(opened.context->getSession()->undo().has_value());
    H::settle();
    QAccessibleInterface* again = canvas->child(2);
    QVERIFY(again);
    QCOMPARE(H::identifier(again), imageIdentifier);
    QVERIFY(T::id(again) != imageId);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::moveSendsNoReorder()
{
    // 6.4, 2.4: a move keeps the list and the interfaces
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("move.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    const std::vector<QAccessible::Id> before = T::childIds(canvas);
    QCOMPARE(before.size(), size_t(3));
    client.clear();
    QVERIFY(opened.context->execute(pdf::PDFContentCommandFactory::createTransform({ basic.r }, QTransform::fromTranslate(5.0, 0.0))));
    H::settle();
    QCOMPARE(T::count(client, QAccessible::ObjectReorder, T::id(canvas)), 0);
    QCOMPARE(T::childIds(canvas), before);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::sessionReplacedInvalidates()
{
    // 2.3, 7.6: reloadDocument raises the generation - no child of before is valid, the turn deletes them; the new
    // children have the same identifiers
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("replaced.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    const std::vector<QAccessibleInterface*> children = H::objectChildren(canvas);
    QCOMPARE(children.size(), size_t(3));
    const std::vector<QAccessible::Id> ids = T::childIds(canvas);
    const QStringList identifiers = T::identifiers(canvas);
    const quint32 generation = opened.objects()->getGeneration();

    opened.context->reloadDocument(pdf::PDFDocumentPointer(new pdf::PDFDocument(H::createBasicDocument())));
    for (QAccessibleInterface* child : children)
    {
        QVERIFY(!child->isValid());
    }
    QCOMPARE(opened.objects()->getGeneration(), generation + 1);
    QVERIFY(H::waitFor([&opened]() { return !opened.context || opened.context->getContainer(); }));
    H::settle();
    for (const QAccessible::Id id : ids)
    {
        QCOMPARE(T::resolve(id), nullptr);
    }
    QCOMPARE(T::identifiers(H::canvas(opened.view())), identifiers);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::lockSendsStateAndDescription()
{
    // 6.7: a lock of an object, whose description and state a client read, sends DescriptionChanged and a state change
    // of readOnly, selectable, focusable; nothing of an object, which did not change
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("lockevents.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    QAccessibleInterface* rectangle = T::childOf(canvas, basic.r);
    QAccessibleInterface* text = T::childOf(canvas, basic.t);
    QVERIFY(rectangle && text);
    QCOMPARE(rectangle->text(QAccessible::Description), QString());
    QVERIFY(!rectangle->state().readOnly);
    text->text(QAccessible::Description);
    text->state();
    const QAccessible::Id rectangleId = T::id(rectangle);
    const QAccessible::Id textId = T::id(text);

    client.clear();
    opened.context->getSession()->setNodeLocked(basic.r, true);
    H::settle();
    QCOMPARE(T::count(client, QAccessible::DescriptionChanged, rectangleId), 1);
    const std::vector<AccessibleObjectsTestEvent> states = client.events(QAccessible::StateChanged);
    int rectangleStates = 0;
    for (const AccessibleObjectsTestEvent& event : states)
    {
        if (event.id == rectangleId)
        {
            ++rectangleStates;
            QVERIFY(event.states.readOnly);
            QVERIFY(event.states.selectable);
            QVERIFY(event.states.focusable);
        }
        QVERIFY(event.id != textId);
    }
    QCOMPARE(rectangleStates, 1);
    QCOMPARE(T::count(client, QAccessible::DescriptionChanged, textId), 0);
    QCOMPARE(T::count(client, QAccessible::NameChanged, textId), 0);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::unreadChildSendsNoNameEvents()
{
    // 6.7: nothing for a text or a state the interface never gave
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("unread.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    QAccessibleInterface* rectangle = canvas->child(0);
    QVERIFY(rectangle);
    const QAccessible::Id rectangleId = T::id(rectangle);
    client.clear();
    opened.context->getSession()->setNodeLocked(basic.r, true);
    H::settle();
    QCOMPARE(T::count(client, QAccessible::DescriptionChanged, rectangleId), 0);
    QCOMPARE(T::count(client, QAccessible::StateChanged, rectangleId), 0);
    H::close(opened);
}

// ------------------------------------------------------------------ the text

void AppToolContentAccessibleObjectsTest::textObjectHasText()
{
    // 3.8, 3.9, 3.4: a text object has the text interface over THE TEXT "AB"; the value of another object is empty
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("text.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    QAccessibleInterface* rectangle = T::childOf(canvas, basic.r);
    QAccessibleInterface* text = T::childOf(canvas, basic.t);
    QAccessibleInterface* image = T::childOf(canvas, basic.i);
    QVERIFY(rectangle && text && image);
    QVERIFY(!rectangle->textInterface());
    QVERIFY(!image->textInterface());
    QAccessibleTextInterface* textInterface = text->textInterface();
    QVERIFY(textInterface);
    QCOMPARE(textInterface->text(0, 2), QStringLiteral("AB"));
    QCOMPARE(textInterface->characterCount(), 2);
    QCOMPARE(text->text(QAccessible::Value), QStringLiteral("AB"));
    QCOMPARE(rectangle->text(QAccessible::Value), QString());
    QCOMPARE(textInterface->cursorPosition(), 0);
    QCOMPARE(textInterface->selectionCount(), 0);
    QCOMPARE(textInterface->text(1, 0), QString());
    QCOMPARE(textInterface->text(-1, 1), QString());
    QCOMPARE(textInterface->text(0, 3), QString());
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::textOfTwoLines()
{
    // 3.9: two lines are separated by one U+000A. The expected value of characterRect(2) changed with the contract
    // (2026-12-12, fix of RX2-1 - before: QRect()): the U+000A of a line end is the caret line at the end of its line.
    // By hand, px = pt: the Type 3 font has /FontMatrix 0.01 and the widths A 60, B 80 - at 20 pt A advances
    // 60 x 0.01 x 20 = 12 pt and B 16 pt; "AB" starts at 20 120, so A is 20 .. 32 and B 32 .. 48. The font has no
    // descriptor: the boxes of getItemQuad (and the caret) run from the descent -0.2 x 20 = -4 to the ascent 0.8 x 20
    // = 16, y 116 .. 136. The caret at the end of the first line is the line x = 48, y 116 .. 136: 0 pixels wide,
    // made 1 by the least size of 3.5. The first line of a UI Automation text range is "AB\n" (0 .. 3): the union of
    // characterRect(0) and characterRect(2) is x 20 .. 49, y 116 .. 136 - not the corner of the screen (RX2-1). The
    // box of the object (3.5, rect) is the union of the cells of the Type 3 glyphs, x 20 .. 48 and y from the second
    // line's 90 - 4 = 86 to 120 + 20 = 140: the caret column of one pixel at x = 48 lies right behind its last pixel
    // column 47, so the union lies inside of rect() grown by that one pixel on the right (and not inside of rect()
    // itself - 3.5 gives every zero width one pixel to the right of its edge).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createDocument(QByteArrayLiteral("BT /T3 20 Tf 20 120 Td (AB) Tj 0 -30 Td (BA) Tj ET\n")), QStringLiteral("lines.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    pdf::PDFAppEditContentView* view = opened.view();
    H::setPixelPerPoint(view);
    QAccessibleInterface* text = T::childOf(H::canvas(view), H::first(opened.context, pdf::PDFContentNodeKind::TextObject));
    QVERIFY(text && text->textInterface());
    QAccessibleTextInterface* textInterface = text->textInterface();
    QCOMPARE(textInterface->characterCount(), 5);
    QCOMPARE(textInterface->text(0, 5), QStringLiteral("AB\nBA"));

    const QRect lineEnd = T::screenRect(view, QRectF(48.0, 116.0, 0.0, 20.0));
    QCOMPARE(lineEnd.width(), 1);
    QCOMPARE(textInterface->characterRect(2), lineEnd);
    QCOMPARE(textInterface->characterRect(0), T::screenRect(view, QRectF(20.0, 116.0, 12.0, 20.0)));
    const QRect firstLine = textInterface->characterRect(0).united(textInterface->characterRect(2));
    QCOMPARE(firstLine, T::screenRect(view, QRectF(20.0, 116.0, 28.0, 20.0)).adjusted(0, 0, 1, 0));
    QVERIFY(!firstLine.contains(QPoint(0, 0)));
    QCOMPARE(text->rect(), T::screenRect(view, QRectF(20.0, 86.0, 28.0, 54.0)));
    QVERIFY(text->rect().adjusted(0, 0, 1, 0).contains(firstLine));
    // Out of range of THE TEXT: still QRect()
    QCOMPARE(textInterface->characterRect(5), QRect());
    QCOMPARE(textInterface->characterRect(-1), QRect());
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::caretAndSelectionWhileTyping()
{
    // 3.9: while the user types, the caret and the selected characters by their offsets in THE TEXT
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("caret.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QVERIFY(T::typeIn(opened, basic.t));
    QAccessibleInterface* text = T::childOf(H::canvas(opened.view()), basic.t);
    QVERIFY(text && text->textInterface());
    const QAccessible::Id textId = T::id(text);
    QCOMPARE(text->textInterface()->cursorPosition(), 2);

    QTest::keyClick(opened.view(), Qt::Key_Home);
    H::settle();
    QVERIFY(T::isLive(textId));
    QCOMPARE(T::resolve(textId)->textInterface()->cursorPosition(), 0);

    client.clear();
    QTest::keyClick(opened.view(), Qt::Key_Right, Qt::ShiftModifier);
    H::settle();
    QAccessibleTextInterface* textInterface = T::resolve(textId)->textInterface();
    QCOMPARE(textInterface->selectionCount(), 1);
    int start = -1;
    int end = -1;
    textInterface->selection(0, &start, &end);
    QCOMPARE(start, 0);
    QCOMPARE(end, 1);
    QCOMPARE(textInterface->cursorPosition(), 1);
    start = -1;
    end = -1;
    textInterface->selection(1, &start, &end);
    QCOMPARE(start, 0);
    QCOMPARE(end, 0);

    // 6.8 (2026-12-12, RX2-14): the range began - ONE TextSelectionChanged with the offsets of the range 0 .. 1 (A
    // selected), and the caret moved from 0 to 1 - one caret event; no text event
    std::vector<AccessibleObjectsTestEvent> selected = T::childEvents(client, QAccessible::TextSelectionChanged);
    QCOMPARE(selected.size(), size_t(1));
    QCOMPARE(selected[0].id, textId);
    QCOMPARE(selected[0].position, 0);
    QCOMPARE(selected[0].cursor, 1);
    std::vector<AccessibleObjectsTestEvent> caret = T::childEvents(client, QAccessible::TextCaretMoved);
    QCOMPARE(caret.size(), size_t(1));
    QCOMPARE(caret[0].cursor, 1);
    QVERIFY(T::childEvents(client, QAccessible::TextInserted).empty());
    QVERIFY(T::childEvents(client, QAccessible::TextUpdated).empty());

    // The selected A replaced by a typed B (the font has the glyph B): THE TEXT "AB" -> "BB". The common prefix is
    // empty, the common suffix "B": ONE TextUpdated at 0 with the removed "A" and the inserted "B", the caret behind
    // the B (1); the range ended - ONE TextSelectionChanged with the caret twice (1, 1); the caret stayed at 1 - no
    // caret event; neither an insertion nor a removal
    client.clear();
    QTest::keyClick(opened.view(), 'B');
    H::settle();
    QVERIFY(T::isLive(textId));
    QCOMPARE(T::resolve(textId)->textInterface()->text(0, 2), QStringLiteral("BB"));
    const std::vector<AccessibleObjectsTestEvent> updated = T::childEvents(client, QAccessible::TextUpdated);
    QCOMPARE(updated.size(), size_t(1));
    QCOMPARE(updated[0].id, textId);
    QCOMPARE(updated[0].position, 0);
    QCOMPARE(updated[0].removedText, QStringLiteral("A"));
    QCOMPARE(updated[0].text, QStringLiteral("B"));
    QCOMPARE(updated[0].cursor, 1);
    selected = T::childEvents(client, QAccessible::TextSelectionChanged);
    QCOMPARE(selected.size(), size_t(1));
    QCOMPARE(selected[0].position, 1);
    QCOMPARE(selected[0].cursor, 1);
    QVERIFY(T::childEvents(client, QAccessible::TextCaretMoved).empty());
    QVERIFY(T::childEvents(client, QAccessible::TextInserted).empty());
    QVERIFY(T::childEvents(client, QAccessible::TextRemoved).empty());
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::typingSendsTextEvents()
{
    // 6.8: a typed key - one insertion at the old caret and one caret event; Backspace - one removal; a move of the
    // caret - only a caret event; no NameChanged while typing
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("typing.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QVERIFY(T::typeIn(opened, basic.t));
    const QAccessible::Id textId = T::id(T::childOf(H::canvas(opened.view()), basic.t));
    QVERIFY(textId != 0);

    // The key A with its text "A" (the font of the text has the glyphs A and B)
    client.clear();
    QTest::keyClick(opened.view(), 'A');
    H::settle();
    std::vector<AccessibleObjectsTestEvent> inserted = T::childEvents(client, QAccessible::TextInserted);
    QCOMPARE(inserted.size(), size_t(1));
    QCOMPARE(inserted[0].id, textId);
    QCOMPARE(inserted[0].position, 2);
    QCOMPARE(inserted[0].text, QStringLiteral("A"));
    // 6.8 (2026-12-12, RX2-14): the insertion carries the caret offset of now - behind the typed A, 3
    QCOMPARE(inserted[0].cursor, 3);
    std::vector<AccessibleObjectsTestEvent> caret = T::childEvents(client, QAccessible::TextCaretMoved);
    QCOMPARE(caret.size(), size_t(1));
    QCOMPARE(caret[0].id, textId);
    QCOMPARE(caret[0].cursor, 3);
    QCOMPARE(T::count(client, QAccessible::NameChanged, textId), 0);

    client.clear();
    QTest::keyClick(opened.view(), Qt::Key_Backspace);
    H::settle();
    const std::vector<AccessibleObjectsTestEvent> removed = T::childEvents(client, QAccessible::TextRemoved);
    QCOMPARE(removed.size(), size_t(1));
    QCOMPARE(removed[0].id, textId);
    QCOMPARE(removed[0].position, 2);
    QCOMPARE(removed[0].removedText, QStringLiteral("A"));
    // 6.8 (2026-12-12, RX2-14): the removal carries the caret offset of now - in front of the removed A, 2
    QCOMPARE(removed[0].cursor, 2);
    caret = T::childEvents(client, QAccessible::TextCaretMoved);
    QCOMPARE(caret.size(), size_t(1));
    QCOMPARE(caret[0].cursor, 2);
    QCOMPARE(T::count(client, QAccessible::NameChanged, textId), 0);

    client.clear();
    QTest::keyClick(opened.view(), Qt::Key_Left);
    H::settle();
    caret = T::childEvents(client, QAccessible::TextCaretMoved);
    QCOMPARE(caret.size(), size_t(1));
    QCOMPARE(caret[0].id, textId);
    QCOMPARE(caret[0].cursor, 1);
    QVERIFY(T::childEvents(client, QAccessible::TextInserted).empty());
    QVERIFY(T::childEvents(client, QAccessible::TextRemoved).empty());
    QVERIFY(T::childEvents(client, QAccessible::TextUpdated).empty());
    QVERIFY(T::childEvents(client, QAccessible::TextSelectionChanged).empty());
    QCOMPARE(T::count(client, QAccessible::NameChanged, textId), 0);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::typingEndTellsNewName()
{
    // 6.7: the first turn after the end of typing compares the name again - NameChanged, the name "Text “ABA”"
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("typingend.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* text = T::childOf(H::canvas(opened.view()), basic.t);
    QVERIFY(text);
    QCOMPARE(text->text(QAccessible::Name), QStringLiteral("Text “AB”"));
    const QAccessible::Id textId = T::id(text);
    QVERIFY(T::typeIn(opened, basic.t));
    QTest::keyClick(opened.view(), 'A');
    H::settle();

    client.clear();
    QTest::keyClick(opened.view(), Qt::Key_Escape);
    H::settle();
    QVERIFY(!opened.scene()->getTypingNode().isValid());
    QCOMPARE(T::count(client, QAccessible::NameChanged, textId), 1);
    QVERIFY(T::resolve(textId));
    QCOMPARE(T::resolve(textId)->text(QAccessible::Name), QStringLiteral("Text “" "ABA”"));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::characterRectFollowsModel()
{
    // 3.9: characterRect is the quad of the item of the text model through its matrix, the page and the view (3.5).
    // (2026-12-12, fix of RX2-14: the expected box is written by hand, not read from the text model, which
    // characterRect uses itself.) px = pt; "AB" of the Type 3 font (/FontMatrix 0.01, the width of A 60) at 20 pt from
    // 20 120: A advances 60 x 0.01 x 20 = 12 pt, x 20 .. 32; the font has no descriptor, so the box runs from the
    // descent -0.2 x 20 = -4 to the ascent 0.8 x 20 = 16 above the base line 120: y 116 .. 136. B follows at 32 .. 48.
    // The offset 2 is out of THE TEXT "AB": QRect().
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("charrect.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    pdf::PDFAppEditContentView* view = opened.view();
    H::setPixelPerPoint(view);
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* text = T::childOf(H::canvas(view), basic.t);
    QVERIFY(text && text->textInterface());
    QCOMPARE(text->textInterface()->characterRect(0), T::screenRect(view, QRectF(20.0, 116.0, 12.0, 20.0)));
    QCOMPARE(text->textInterface()->characterRect(1), T::screenRect(view, QRectF(32.0, 116.0, 16.0, 20.0)));
    QCOMPARE(text->textInterface()->characterRect(2), QRect());
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::textInterfaceIsReadOnly()
{
    // 3.9, 3.4, decision 6: the setters of the text interface and setText do nothing and record nothing
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("readonly.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QVERIFY(T::typeIn(opened, basic.t));
    QAccessibleInterface* text = T::childOf(H::canvas(opened.view()), basic.t);
    QVERIFY(text && text->textInterface());
    const QAccessible::Id textId = T::id(text);
    QAccessibleTextInterface* textInterface = text->textInterface();
    QCOMPARE(textInterface->cursorPosition(), 2);
    textInterface->setCursorPosition(0);
    textInterface->setSelection(0, 0, 1);
    textInterface->addSelection(0, 1);
    textInterface->removeSelection(0);
    text->setText(QAccessible::Value, QStringLiteral("X"));
    QCOMPARE(opened.objects()->getPendingRequestCount(), 0);
    H::settle();
    QVERIFY(T::isLive(textId));
    textInterface = T::resolve(textId)->textInterface();
    QCOMPARE(textInterface->cursorPosition(), 2);
    QCOMPARE(textInterface->selectionCount(), 0);
    QCOMPARE(textInterface->text(0, textInterface->characterCount()), QStringLiteral("AB"));
    // The expected value changed with the contract (2026-12-12, fix of RX2-8 - before: -1 always): offsetAtPoint
    // answers by the hit test of the text model. The page point 25 125 lies in the box of A (x 20 .. 32, y 116 ..
    // 136: the width 60 x 0.01 x 20 pt, from the descent -4 to the ascent 16 above the base line 120) - the offset 0;
    // reading it records nothing
    QCOMPARE(textInterface->offsetAtPoint(T::screenPoint(opened.view(), QPointF(25.0, 125.0))), 0);
    QCOMPARE(opened.objects()->getPendingRequestCount(), 0);
    int start = -1;
    int end = -1;
    QCOMPARE(textInterface->attributes(0, &start, &end), QString());
    QCOMPARE(start, 0);
    QCOMPARE(end, 2);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::scrollToSubstringIsQueued()
{
    // 3.9, 5.1: scrollToSubstring records a request; the turn scrolls the object into the viewport. px = pt; the viewport
    // at most 200 pixels high scrolled to the bottom of the scene shows the page up to y = h / 2 < 116 (the text lies
    // above y = 116)
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("scroll.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    pdf::PDFAppEditContentView* view = opened.view();
    view->setMaximumHeight(200);
    H::settle();
    H::setPixelPerPoint(view);
    view->verticalScrollBar()->setValue(view->verticalScrollBar()->maximum());
    H::settle();
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* text = T::childOf(H::canvas(view), basic.t);
    QVERIFY(text && text->textInterface());
    QVERIFY(!T::viewportRect(view).intersects(text->rect()));
    QVERIFY(text->state().offscreen);
    const QAccessible::Id textId = T::id(text);

    const int horizontal = view->horizontalScrollBar()->value();
    const int vertical = view->verticalScrollBar()->value();
    text->textInterface()->scrollToSubstring(0, 1);
    QCOMPARE(view->horizontalScrollBar()->value(), horizontal);
    QCOMPARE(view->verticalScrollBar()->value(), vertical);
    QCOMPARE(opened.objects()->getPendingRequestCount(), 1);
    H::settle();
    QVERIFY(T::isLive(textId));
    QVERIFY(!T::resolve(textId)->state().offscreen);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::textIsBounded()
{
    // 3.9, 3.2: THE TEXT is cut to MAXIMUM_TEXT_LENGTH (65 536) code units; the name carries at most 256 characters
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    const QByteArray content = QByteArrayLiteral("BT /T3 20 Tf 20 120 Td (") + QByteArray(70000, 'A') + QByteArrayLiteral(") Tj ET\n");
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createDocument(content), QStringLiteral("long.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    QAccessibleInterface* text = T::childOf(H::canvas(opened.view()), H::first(opened.context, pdf::PDFContentNodeKind::TextObject));
    QVERIFY(text && text->textInterface());
    QCOMPARE(Objects::MAXIMUM_TEXT_LENGTH, 65536);
    QCOMPARE(text->textInterface()->characterCount(), 65536);
    QCOMPARE(text->text(QAccessible::Value).size(), qsizetype(65536));
    const QString name = text->text(QAccessible::Name);
    const QString prefix = QStringLiteral("Text “");
    QVERIFY2(name.startsWith(prefix) && name.endsWith(QChar(0x201D)), qPrintable(name.left(20)));
    QVERIFY(name.size() - prefix.size() - 1 <= 256);
    H::close(opened);
}

// ------------------------------------------------------------------ not valid

void AppToolContentAccessibleObjectsTest::invalidChildAnswersHarmless()
{
    // 7.4: a child, whose object was deleted, answers harmlessly through every pointer a client kept, before a turn
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("invalid.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    QAccessibleInterface* rectangle = T::childOf(canvas, basic.r);
    QAccessibleInterface* text = T::childOf(canvas, basic.t);
    QAccessibleInterface* image = T::childOf(canvas, basic.i);
    QVERIFY(rectangle && text && image);
    QAccessibleTextInterface* textInterface = text->textInterface();
    QAccessibleActionInterface* imageActions = image->actionInterface();
    QVERIFY(textInterface && imageActions);

    QVERIFY(opened.context->execute(pdf::PDFContentCommandFactory::createDelete({ basic.i, basic.t })));
    QVERIFY(rectangle->isValid());
    for (QAccessibleInterface* child : { text, image })
    {
        QVERIFY(!child->isValid());
        QCOMPARE(child->object(), nullptr);
        QCOMPARE(child->window(), nullptr);
        QCOMPARE(child->parent(), nullptr);
        QCOMPARE(child->child(0), nullptr);
        QCOMPARE(child->childAt(0, 0), nullptr);
        QCOMPARE(child->focusChild(), nullptr);
        QCOMPARE(child->childCount(), 0);
        QCOMPARE(child->indexOfChild(rectangle), -1);
        QVERIFY(child->relations().isEmpty());
        for (const QAccessible::Text kind : { QAccessible::Name, QAccessible::Description, QAccessible::Value, QAccessible::Help,
                                              QAccessible::Accelerator, QAccessible::Identifier })
        {
            QCOMPARE(child->text(kind), QString());
        }
        child->setText(QAccessible::Name, QStringLiteral("X"));
        QCOMPARE(child->rect(), QRect());
        QCOMPARE(child->role(), QAccessible::ListItem);
        QAccessible::State invalidOnly;
        invalidOnly.invalid = true;
        QVERIFY(child->state() == invalidOnly);
        QVERIFY(!child->actionInterface());
        QVERIFY(!child->textInterface());
        QVERIFY(!child->selectionInterface());
        QVERIFY(!child->interface_cast(QAccessible::ValueInterface));
        QVERIFY(!child->interface_cast(QAccessible::EditableTextInterface));
    }

    // Through the action interface of I and the text interface of T kept from before
    QVERIFY(imageActions->actionNames().isEmpty());
    QVERIFY(imageActions->keyBindingsForAction(QAccessibleActionInterface::pressAction()).isEmpty());
    imageActions->doAction(QAccessibleActionInterface::pressAction());
    QCOMPARE(textInterface->text(0, 1), QString());
    QCOMPARE(textInterface->characterCount(), 0);
    QCOMPARE(textInterface->cursorPosition(), 0);
    QCOMPARE(textInterface->selectionCount(), 0);
    int start = -1;
    int end = -1;
    textInterface->selection(0, &start, &end);
    QCOMPARE(start, 0);
    QCOMPARE(end, 0);
    QCOMPARE(textInterface->characterRect(0), QRect());
    QCOMPARE(textInterface->offsetAtPoint(QPoint(0, 0)), -1);
    start = -1;
    end = -1;
    QCOMPARE(textInterface->attributes(0, &start, &end), QString());
    QCOMPARE(start, 0);
    QCOMPARE(end, 0);
    textInterface->scrollToSubstring(0, 1);
    textInterface->setCursorPosition(0);
    textInterface->setSelection(0, 0, 1);
    textInterface->addSelection(0, 1);
    textInterface->removeSelection(0);
    QCOMPARE(opened.objects()->getPendingRequestCount(), 0);
    H::settle();
    QVERIFY(opened.selection()->isEmpty());
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::closedToolDeletesInterfaces()
{
    // 7.1, 7.3: the tool closed - the interfaces of the children (the holder) and of the canvas (Qt's cache with the
    // view) are gone
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("closed.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    std::vector<QAccessible::Id> ids = T::childIds(canvas);
    QCOMPARE(ids.size(), size_t(3));
    ids.push_back(T::id(canvas));
    QPointer<pdf::PDFAppEditContentView> view = opened.view();
    QVERIFY(T::cancel(opened));
    // The events processed: the deferred deletions of the tool have run
    H::waitFor([&ids]() { return std::all_of(ids.cbegin(), ids.cend(), [](QAccessible::Id id) { return !T::resolve(id); }); });
    for (size_t i = 0; i < ids.size(); ++i)
    {
        // 0 - 2 the children R, T, I; 3 the canvas
        QVERIFY2(!T::resolve(ids[i]), qPrintable(QStringLiteral("the interface %1 lives (the view %2)").arg(i).arg(T::describe(view))));
    }
}

void AppToolContentAccessibleObjectsTest::requestAfterCloseIsDropped()
{
    // 5.3: a request, whose tool was closed before its turn, is dropped without a failure. (2026-12-12, RX2-13) What
    // the row is: a probe for ASan - after Cancel the context and its selection are deleted with the tool, so
    // "nothing selected anywhere" holds by construction, and Qt drops the queued call with the holder (its context
    // object). The drop of 5.3 / 7.6 while the world lives is requestBeforeReloadIsDropped.
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("closerequest.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas && canvas->selectionInterface());
    QVERIFY(canvas->selectionInterface()->select(T::childOf(canvas, basic.t)));
    QPointer<pdf::PDFAppEditContentSelection> selection = opened.selection();
    QPointer<pdf::PDFAppEditContentView> view = opened.view();
    QVERIFY(T::cancel(opened));
    H::settle();
    QVERIFY2(!selection || selection->isEmpty(), qPrintable(QStringLiteral("the selection lives with %1 objects, the view %2").arg(selection ? selection->getCount() : 0).arg(T::describe(view))));
}

// ------------------------------------------------------------------ the fixes after the reviews (FXA)

void AppToolContentAccessibleObjectsTest::clientSelectOfLockedKeepsSelection()
{
    // 5.2 (RX1-1 = RX2-2): Select of UI Automation is clear() and select(child) in one call of the bridge. B, R locked,
    // T and I selected: clear() is recorded, select(R) is refused by the lock and takes that clear back - nothing
    // waits, select returns false; after the turn T and I are still selected, no change of the selection, no
    // selection event. M1500 (no take-back).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("selectlocked.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    opened.context->getSession()->setNodeLocked(basic.r, true);
    opened.selection()->setNodes({ basic.t, basic.i });
    H::settle();
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas && canvas->selectionInterface());
    QAccessibleInterface* rectangle = T::childOf(canvas, basic.r);
    QVERIFY(rectangle);
    QAccessibleSelectionInterface* selection = canvas->selectionInterface();

    QSignalSpy changed(opened.selection(), &pdf::PDFAppEditContentSelection::changed);
    client.clear();
    QVERIFY(selection->clear());
    QCOMPARE(opened.objects()->getPendingRequestCount(), 1);
    QVERIFY(!selection->select(rectangle));
    QCOMPARE(opened.objects()->getPendingRequestCount(), 0);
    H::settle();
    QCOMPARE(opened.selection()->getNodes(), std::vector<NodeReference>({ basic.t, basic.i }));
    QCOMPARE(changed.size(), 0);
    QVERIFY(T::childEvents(client, QAccessible::SelectionAdd).empty());
    QVERIFY(T::childEvents(client, QAccessible::SelectionRemove).empty());
    QCOMPARE(T::count(client, QAccessible::SelectionWithin, T::id(canvas)), 0);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::clientSelectRefusedByBoundTakesBackClear()
{
    // 5.2 (RX1-1): the bound refuses the select of the pair - its clear is taken back. B, R selected: 255 times
    // select(I), clear() is the 256th request, select(T) is refused by MAXIMUM_REQUESTS: 255 wait; after the turn R
    // and I are selected (without the take-back the clear would run last: nothing selected). M1500.
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("selectbound.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    opened.selection()->setNode(basic.r);
    H::settle();
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas && canvas->selectionInterface());
    QAccessibleSelectionInterface* selection = canvas->selectionInterface();
    QAccessibleInterface* image = T::childOf(canvas, basic.i);
    QAccessibleInterface* text = T::childOf(canvas, basic.t);
    QVERIFY(image && text);
    QCOMPARE(Objects::MAXIMUM_REQUESTS, 256);
    for (int i = 0; i < 255; ++i)
    {
        QVERIFY2(selection->select(image), qPrintable(QString::number(i)));
    }
    QVERIFY(selection->clear());
    QCOMPARE(opened.objects()->getPendingRequestCount(), 256);
    QVERIFY(!selection->select(text));
    QCOMPARE(opened.objects()->getPendingRequestCount(), 255);
    H::settle();
    QCOMPARE(opened.selection()->getNodes(), std::vector<NodeReference>({ basic.r, basic.i }));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::setFocusKeepsMultiSelection()
{
    // 3.7 (RX2-3): setFocusAction of an object, which is selected already, makes it the key object and keeps the
    // selection. B, the view focused, R, T, I selected (the key object I, a turn): setFocusAction of R - nothing in the
    // call; after the turn R, T, I selected, the key object R, ONE Focus of the child R (F1), and the announcement as
    // 6.9 says for "more objects selected, the key object is new": "3 objects selected. Select tool." M1501 (setFocus
    // selects the object alone).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("setfocusmulti.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    pdf::PDFAppEditContentView* view = opened.view();
    QAccessibleInterface* canvas = H::canvas(view);
    QVERIFY(canvas);
    QVERIFY(T::focusView(opened));
    opened.selection()->setNodes({ basic.r, basic.t, basic.i });
    H::settle();
    QCOMPARE(opened.selection()->getKeyNode(), basic.i);
    QAccessibleInterface* rectangle = T::childOf(canvas, basic.r);
    QVERIFY(rectangle && rectangle->actionInterface());
    const QAccessible::Id rectangleId = T::id(rectangle);
    const int announcements = view->getAnnouncementCount();

    client.clear();
    rectangle->actionInterface()->doAction(QAccessibleActionInterface::setFocusAction());
    QCOMPARE(opened.selection()->getKeyNode(), basic.i);
    H::settle();
    QCOMPARE(opened.selection()->getNodes(), std::vector<NodeReference>({ basic.r, basic.t, basic.i }));
    QCOMPARE(opened.selection()->getKeyNode(), basic.r);
    QVERIFY(view->hasFocus());
    const std::vector<AccessibleObjectsTestEvent> focus = T::childEvents(client, QAccessible::Focus);
    QCOMPARE(focus.size(), size_t(1));
    QCOMPARE(focus[0].id, rectangleId);
    QCOMPARE(view->getAnnouncementCount(), announcements + 1);
    QCOMPARE(view->getAnnouncementText(), QStringLiteral("3 objects selected. Select tool."));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::requestBeforeReloadIsDropped()
{
    // 5.3, 7.6 (RX2-13, RX1 untested 2): requests recorded before reloadDocument are dropped at sessionReplaced (the
    // new version numbers its nodes again: node 57 of the old session may be another object of the new one). B:
    // select(T) and clear() recorded; reloadDocument with a new document of the same content - at once nothing waits
    // (M1502: onSessionReplaced does not drop them). The new session gets a selection of its own before the queued call
    // runs (R, the same number in the new version), and the queued call is delivered at once (sendPostedEvents): R
    // stays selected and nothing waits. The brief's "nothing selected in the new session" holds without that selection
    // of the new session: reloadDocument clears the selection first. M1503 (no drop and no check of the generation of
    // a request) is NOT killed by this row nor by any other: the queued call was posted before reloadDocument, so it
    // runs before the container of the new version is loaded (a worker), while the editing is not allowed - 5.4 skips
    // every request but a scroll, and the node of a scroll is in no list of the new session yet. The two guards are
    // defense in depth there; the seam sees the drop (M1502).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("reloadrequest.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas && canvas->selectionInterface());
    QVERIFY(canvas->selectionInterface()->select(T::childOf(canvas, basic.t)));
    QVERIFY(canvas->selectionInterface()->clear());
    QCOMPARE(opened.objects()->getPendingRequestCount(), 2);

    opened.context->reloadDocument(pdf::PDFDocumentPointer(new pdf::PDFDocument(H::createBasicDocument())));
    QVERIFY(opened.selection()->isEmpty());
    QCOMPARE(opened.objects()->getPendingRequestCount(), 0);
    opened.selection()->setNode(basic.r);
    QCOMPARE(opened.selection()->getNodes(), std::vector<NodeReference>({ basic.r }));
    QCoreApplication::sendPostedEvents(opened.objects(), QEvent::MetaCall);
    QCOMPARE(opened.selection()->getNodes(), std::vector<NodeReference>({ basic.r }));
    QVERIFY(H::waitFor([&opened]() { return !opened.context || opened.context->getContainer(); }));
    H::settle();
    QCOMPARE(opened.objects()->getPendingRequestCount(), 0);
    QVERIFY(!opened.selection()->contains(basic.t));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::commitReplacingSessionDropsAction()
{
    // 5.3 (RX1-4): the generation is checked again after the selection was written and before an action runs. B: a
    // slot of PDFAppEditContentSelection::changed replaces the session (reloadDocument, once); select(R) and
    // setFocusAction of I recorded: the turn writes { R } (the slot replaces the session), the action of the old
    // generation is dropped - I is not selected in the new session and the request did not give the view the focus.
    // M1504 (no check between the commit and the action): setFocusAction selects I in the new session.
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("commitreload.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QVERIFY(T::focusElsewhere(opened));
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas && canvas->selectionInterface());
    QAccessibleInterface* image = T::childOf(canvas, basic.i);
    QVERIFY(image && image->actionInterface());
    const quint32 generation = opened.objects()->getGeneration();

    QObject receiver;
    bool isReloaded = false;
    QPointer<Context> context = opened.context;
    QObject::connect(opened.selection(), &pdf::PDFAppEditContentSelection::changed, &receiver, [&isReloaded, context]()
    {
        if (!isReloaded && context)
        {
            isReloaded = true;
            context->reloadDocument(pdf::PDFDocumentPointer(new pdf::PDFDocument(AccessibleObjectsTestHelper::createBasicDocument())));
        }
    });
    QVERIFY(canvas->selectionInterface()->select(T::childOf(canvas, basic.r)));
    image->actionInterface()->doAction(QAccessibleActionInterface::setFocusAction());
    QCOMPARE(opened.objects()->getPendingRequestCount(), 2);
    H::settle();
    QVERIFY(isReloaded);
    QCOMPARE(opened.objects()->getGeneration(), generation + 1);
    QVERIFY(H::waitFor([&opened]() { return !opened.context || opened.context->getContainer(); }));
    H::settle();
    QVERIFY(!opened.selection()->contains(basic.i));
    QVERIFY(!opened.view()->hasFocus());
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::requestOfFreeContextIsDropped()
{
    // 5.3, 7.6 (RX1 answer to mutation 1360): the queued call checks that the canvas is live - the context may be gone
    // before the view with no retire of the view between. A canvas over a free context (the fixture of
    // tst_apptoolcontentlayerstest.cpp, built here: no helper of another source), select(T) recorded, the context
    // deleted synchronously (inside of PDFDeferredDeletion::SynchronousDeletionScope), the view neither retired nor
    // deleted; the events processed: nothing happens, no failure, nothing waits, the canvas lists no object. M1505
    // (no live check: the queued call asks the selection of a deleted context).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    AccessibleObjectsTestFree free(pdf::PDFDocumentPointer(new pdf::PDFDocument(H::createBasicDocument())));
    free.createCanvas();
    QVERIFY(free.showPage(0));
    AccessibleObjectsTestClient client;
    QPointer<pdf::PDFAppEditContentView> view = free.view();
    QVERIFY(view);
    QAccessibleInterface* canvas = H::canvas(view);
    QVERIFY(canvas && canvas->selectionInterface());
    const NodeReference text = H::first(free.context, pdf::PDFContentNodeKind::TextObject);
    QVERIFY(canvas->selectionInterface()->select(T::childOf(canvas, text)));
    QCOMPARE(view->getAccessibleObjects()->getPendingRequestCount(), 1);

    {
        pdf::PDFDeferredDeletion::SynchronousDeletionScope scope;
        delete free.context.data();
    }
    QVERIFY(!free.context);
    QVERIFY(view && !pdf::PDFDeferredDeletion::isRetired(view.data()));
    H::settle();
    QVERIFY(view);
    QCOMPARE(view->getAccessibleObjects()->getPendingRequestCount(), 0);
    QVERIFY(H::objectChildren(H::canvas(view)).empty());
}

void AppToolContentAccessibleObjectsTest::selectAllRefusedOnComplexPage()
{
    // 4.6 (RX2-10): selectAll is refused on a complex page - false, nothing recorded, nothing selected after a turn.
    // M1506.
    using H = AccessibleObjectsTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("selectallcomplex.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    opened.scene()->setComplexPageForced(true);
    H::settle();
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas && canvas->selectionInterface());
    QVERIFY(!canvas->selectionInterface()->selectAll());
    QCOMPARE(opened.objects()->getPendingRequestCount(), 0);
    H::settle();
    QVERIFY(opened.selection()->isEmpty());
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::listReadInsideEmissionIsComputedAgain()
{
    // 1.5 (RX1-2): a list read inside of an emission before the scene synchronized is computed again. A canvas over a
    // free context with two pages; the test connects to PDFAppEditContentContext::pageChanged BEFORE the canvas
    // exists, so its slot runs before the slots of the scene and of the holder. The pages 0 and 1 were shown (both
    // containers loaded); the page 0 is shown again and the slot reads the canvas: the scene still shows the page 1,
    // the list of the page 0 is empty then (the precondition). After the events the canvas lists the two squares of
    // the page 0 (without the fix: the empty list stays under the key of the page 0). M1507 (the slots of the holder
    // do not forget the list).
    using H = AccessibleObjectsTestHelper;
    using F = AccessibleObjectsTestFixes;
    AccessibleObjectsTestFree free(F::createTwoPages());
    QObject receiver;
    bool isArmed = false;
    int readCount = -1;
    AccessibleObjectsTestFree* freePointer = &free;
    QObject::connect(free.context.data(), &Context::pageChanged, &receiver, [&isArmed, &readCount, freePointer]()
    {
        if (isArmed)
        {
            isArmed = false;
            QAccessibleInterface* canvasInterface = AccessibleObjectsTestHelper::canvas(freePointer->view());
            readCount = canvasInterface ? int(AccessibleObjectsTestHelper::objectChildren(canvasInterface).size()) : -1;
        }
    });
    free.createCanvas();
    QVERIFY(free.showPage(0));
    QVERIFY(free.showPage(1));
    AccessibleObjectsTestClient client;
    QAccessibleInterface* canvas = H::canvas(free.view());
    QVERIFY(canvas);
    QCOMPARE(H::objectChildren(canvas).size(), size_t(1));

    isArmed = true;
    free.context->setPage(0);
    QCOMPARE(readCount, 0);
    H::settle();
    QCOMPARE(H::objectChildren(canvas).size(), size_t(2));
}

void AppToolContentAccessibleObjectsTest::noReorderForListNobodyAsked()
{
    // 6.4 (RX2-6): a list the holder computes for its own events is never told. B, an active client, which never asks
    // the canvas for a child or a count: Tab selects R (the selection and focus events compute the list), a command
    // deletes I - no ObjectReorder of the canvas. M1508 (every computed list becomes told, when none is).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("nobodyasked.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    pdf::PDFAppEditContentView* view = opened.view();
    QVERIFY(T::focusView(opened));
    H::settle();
    QTest::keyClick(view, Qt::Key_Tab);
    H::settle();
    QCOMPARE(opened.selection()->getNodes(), std::vector<NodeReference>({ basic.r }));
    QCOMPARE(T::childEvents(client, QAccessible::Focus).size(), size_t(1));

    client.clear();
    QVERIFY(T::execute(opened, pdf::PDFContentCommandFactory::createDelete({ basic.i })));
    H::settle();
    QCOMPARE(T::count(client, QAccessible::ObjectReorder, T::id(H::canvas(view))), 0);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::selectedItemsAreComputedOnce()
{
    // 4.6, 8.1 (RX1-3 b): the selected children are kept with the key of the list and the count of the changes of the
    // selection. B, I and R selected: 100 calls of selectedItem compute them once (the seam getSelectedListBuildCount);
    // a change of the selection computes them once more. M1509 (computed at every call).
    using H = AccessibleObjectsTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("selectedonce.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    opened.selection()->setNodes({ basic.i, basic.r });
    H::settle();
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas && canvas->selectionInterface());
    QAccessibleSelectionInterface* selection = canvas->selectionInterface();
    const int builds = opened.objects()->getSelectedListBuildCount();
    for (int i = 0; i < 100; ++i)
    {
        QAccessibleInterface* item = selection->selectedItem(i % 2);
        QVERIFY(item);
        // In the order of the list: R (index 0), then I (index 2)
        QCOMPARE(H::identifier(item), Objects::getIdentifier(i % 2 == 0 ? basic.r : basic.i));
    }
    QCOMPARE(opened.objects()->getSelectedListBuildCount(), builds + 1);
    QCOMPARE(selection->selectedItemCount(), 2);
    QCOMPARE(opened.objects()->getSelectedListBuildCount(), builds + 1);

    opened.selection()->setNode(basic.t);
    QCOMPARE(selection->selectedItemCount(), 1);
    QCOMPARE(H::identifier(selection->selectedItem(0)), Objects::getIdentifier(basic.t));
    QCOMPARE(opened.objects()->getSelectedListBuildCount(), builds + 2);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::turnWithoutChangeSkipsCleanup()
{
    // 7.3, 8.1 (RX1-3 a): a turn, in which nothing changed, does not walk the interfaces (the seam
    // getCleanupWalkCount); a turn after a command does, and deletes the interface of the deleted object. B, the
    // children asked, a turn (announce) - the cleanup knows the list; another turn without a change: no walk. M1510
    // (the walk at every turn).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("cleanupskip.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    pdf::PDFAppEditContentView* view = opened.view();
    const std::vector<QAccessible::Id> ids = T::childIds(H::canvas(view));
    QCOMPARE(ids.size(), size_t(3));
    view->announce(QStringLiteral("First"));
    H::settle();
    const int walks = opened.objects()->getCleanupWalkCount();

    view->announce(QStringLiteral("Second"));
    H::settle();
    QCOMPARE(view->getAnnouncementText(), QStringLiteral("Second"));
    QCOMPARE(opened.objects()->getCleanupWalkCount(), walks);

    QVERIFY(T::execute(opened, pdf::PDFContentCommandFactory::createDelete({ basic.i })));
    H::settle();
    QCOMPARE(opened.objects()->getCleanupWalkCount(), walks + 1);
    QCOMPARE(T::resolve(ids[2]), nullptr);
    QVERIFY(T::isLive(ids[0]));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::textsOfFourObjectsAreKept()
{
    // 3.9, 8.1 (RX2-12): the texts of the last four text objects asked are kept, the one asked last first. A page of
    // five texts "A" (T0 .. T4): the values of T0 .. T3 build four texts, asked again none; T4 builds one and drops
    // the one asked longest ago (T0); T3 is still kept; T0 is built again. M1511 (one text kept).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    QByteArray content;
    for (int i = 0; i < 5; ++i)
    {
        content += "BT /T3 20 Tf 10 " + QByteArray::number(10 + 30 * i) + " Td (A) Tj ET\n";
    }
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createDocument(content), QStringLiteral("fivetexts.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const std::vector<NodeReference> texts = H::nodes(opened.context, pdf::PDFContentNodeKind::TextObject);
    QCOMPARE(texts.size(), size_t(5));
    QAccessibleInterface* canvas = H::canvas(opened.view());
    std::vector<QAccessibleInterface*> children;
    for (const NodeReference& text : texts)
    {
        children.push_back(T::childOf(canvas, text));
        QVERIFY(children.back());
    }
    const int builds = opened.objects()->getTextBuildCount();
    for (int round = 0; round < 2; ++round)
    {
        for (int i = 0; i < 4; ++i)
        {
            QCOMPARE(children[size_t(i)]->text(QAccessible::Value), QStringLiteral("A"));
        }
    }
    QCOMPARE(opened.objects()->getTextBuildCount(), builds + 4);
    QCOMPARE(children[4]->text(QAccessible::Value), QStringLiteral("A"));
    QCOMPARE(opened.objects()->getTextBuildCount(), builds + 5);
    QCOMPARE(children[3]->text(QAccessible::Value), QStringLiteral("A"));
    QCOMPARE(opened.objects()->getTextBuildCount(), builds + 5);
    QCOMPARE(children[0]->text(QAccessible::Value), QStringLiteral("A"));
    QCOMPARE(opened.objects()->getTextBuildCount(), builds + 6);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::focusInThenClearSendsFocusOfCanvas()
{
    // 4.5, 6.6 (RX2-4): the child focusChild answers while the view has the focus is the focus object. B, R selected
    // while the focus is in another widget (a turn: no focus object). The view gets the focus; at Qt's own Focus
    // event of the view the client asks focusChild - the child R (as UI Automation does). Before any turn the
    // selection is cleared: the turn sends ONE Focus of the canvas (F2) and no Focus of a child; the announcement "No
    // object selected. Select tool." M1512 (the answer of focusChild is not noted).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("focusinclear.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    pdf::PDFAppEditContentView* view = opened.view();
    QAccessibleInterface* canvas = H::canvas(view);
    QVERIFY(canvas);
    QVERIFY(T::focusElsewhere(opened));
    opened.selection()->setNode(basic.r);
    H::settle();
    const int announcements = view->getAnnouncementCount();

    QString told;
    client.setReaction([view, &told](QAccessibleEvent* event)
    {
        if (event->type() == QAccessible::Focus && event->object() == view && told.isEmpty())
        {
            QAccessibleInterface* focused = AccessibleObjectsTestHelper::canvas(view)->focusChild();
            told = focused ? AccessibleObjectsTestHelper::identifier(focused) : QStringLiteral("<none>");
        }
    });
    view->setFocus(Qt::OtherFocusReason);
    client.setReaction(nullptr);
    QVERIFY(view->hasFocus());
    QCOMPARE(told, Objects::getIdentifier(basic.r));
    opened.selection()->clear();
    client.clear();
    H::settle();
    QCOMPARE(T::count(client, QAccessible::Focus, T::id(canvas)), 1);
    QVERIFY(T::childEvents(client, QAccessible::Focus).empty());
    QCOMPARE(view->getAnnouncementCount(), announcements + 1);
    QCOMPARE(view->getAnnouncementText(), QStringLiteral("No object selected. Select tool."));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::textDifferenceKeepsSurrogatePairs()
{
    // 6.8 (RX2-5): getTextDifference never splits a surrogate pair. Worked out by hand (code units in hex):
    //  - "AB" -> "AXB": the common prefix "A" (1), the common suffix "B" (1): at 1, removed "", inserted "X"
    //  - "ABC" -> "AC": prefix 1, suffix "C" (1): at 1, removed "B", inserted ""
    //  - "ABC" -> "AXC": prefix 1, suffix 1: at 1, removed "B", inserted "X"
    //  - RX2's first input, "A" + U+1F600 (D83D DE00) -> "A" + U+1F601 (D83D DE01) + U+1F600: by code units the prefix
    //    is A D83D (2) - it ends behind a high surrogate, so it is 1; the suffix of the rest: DE00 = DE00, D83D = D83D,
    //    2 (at most min(3, 5) - 1 = 2), and it begins with D83D, no low surrogate. At 1, removed "" (3 - 1 - 2 = 0
    //    units), inserted the 5 - 1 - 2 = 2 units D83D DE01: U+1F601 inserted whole. (RX2 wrote "TextInserted at 2
    //    with DE01 D83D" - what the code gave without the correction.)
    //  - RX2's second input, "A" + U+1F600 -> "A" + U+1F601: prefix 2 -> 1; the suffix DE00 / DE01 differs: 0. At 1,
    //    removed D83D DE00, inserted D83D DE01 - one whole character replaced.
    //  - the suffix side, "A" + U+1F600 (D83D DE00) -> "A" + U+1F200 (D83C DE00): prefix 1 (D83D / D83C differ); the
    //    suffix DE00 (1) begins with a low surrogate, so it is 0. At 1, removed D83D DE00, inserted D83C DE00.
    // M1513 (no correction of the prefix and of the suffix).
    using F = AccessibleObjectsTestFixes;
    struct Case
    {
        QString before;
        QString now;
        int position;
        QString removed;
        QString inserted;
    };
    const std::vector<Case> cases = {
        { QStringLiteral("AB"), QStringLiteral("AXB"), 1, QString(), QStringLiteral("X") },
        { QStringLiteral("ABC"), QStringLiteral("AC"), 1, QStringLiteral("B"), QString() },
        { QStringLiteral("ABC"), QStringLiteral("AXC"), 1, QStringLiteral("B"), QStringLiteral("X") },
        { F::units({ u'A', 0xD83D, 0xDE00 }), F::units({ u'A', 0xD83D, 0xDE01, 0xD83D, 0xDE00 }), 1, QString(), F::units({ 0xD83D, 0xDE01 }) },
        { F::units({ u'A', 0xD83D, 0xDE00 }), F::units({ u'A', 0xD83D, 0xDE01 }), 1, F::units({ 0xD83D, 0xDE00 }), F::units({ 0xD83D, 0xDE01 }) },
        { F::units({ u'A', 0xD83D, 0xDE00 }), F::units({ u'A', 0xD83C, 0xDE00 }), 1, F::units({ 0xD83D, 0xDE00 }), F::units({ 0xD83C, 0xDE00 }) },
    };
    for (size_t i = 0; i < cases.size(); ++i)
    {
        const Case& item = cases[i];
        const Objects::TextDifference difference = Objects::getTextDifference(item.before, item.now);
        const bool isRight = difference.position == item.position && difference.removed == item.removed && difference.inserted == item.inserted;
        QVERIFY2(isRight, qPrintable(QStringLiteral("case %1: %2").arg(i).arg(F::describe(difference))));
    }
}

void AppToolContentAccessibleObjectsTest::offsetAtPointHitsItems()
{
    // 3.9 (RX2-8): offsetAtPoint answers by the hit test of the text model. "AB\nBA" (the page of textOfTwoLines),
    // px = pt; by hand (the Type 3 font: /FontMatrix 0.01, A 60, B 80, 20 pt; the boxes from the descent -4 to the
    // ascent 16 above the base line): the first line at 20 120 - A x 20 .. 32, B 32 .. 48, y 116 .. 136; the second
    // line at 20 90 - B x 20 .. 36, A 36 .. 48, y 86 .. 106. The centers: A (26, 126) -> 0, B (40, 126) -> 1, the B of
    // the second line (28, 96) -> 3, its A (42, 96) -> 4. The point (30, 111) lies in rect() (x 20 .. 48, y 86 .. 140)
    // between the lines, under no item: -1; the point (100, 60) lies outside of rect(): -1. Nothing is recorded.
    // M1515 (-1 always).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createDocument(QByteArrayLiteral("BT /T3 20 Tf 20 120 Td (AB) Tj 0 -30 Td (BA) Tj ET\n")), QStringLiteral("offsetpoint.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    pdf::PDFAppEditContentView* view = opened.view();
    H::setPixelPerPoint(view);
    QAccessibleInterface* text = T::childOf(H::canvas(view), H::first(opened.context, pdf::PDFContentNodeKind::TextObject));
    QVERIFY(text && text->textInterface());
    QAccessibleTextInterface* textInterface = text->textInterface();
    QCOMPARE(textInterface->offsetAtPoint(T::screenPoint(view, QPointF(26.0, 126.0))), 0);
    QCOMPARE(textInterface->offsetAtPoint(T::screenPoint(view, QPointF(40.0, 126.0))), 1);
    QCOMPARE(textInterface->offsetAtPoint(T::screenPoint(view, QPointF(28.0, 96.0))), 3);
    QCOMPARE(textInterface->offsetAtPoint(T::screenPoint(view, QPointF(42.0, 96.0))), 4);
    QVERIFY(text->rect().contains(T::screenPoint(view, QPointF(30.0, 111.0))));
    QCOMPARE(textInterface->offsetAtPoint(T::screenPoint(view, QPointF(30.0, 111.0))), -1);
    QVERIFY(!text->rect().contains(T::screenPoint(view, QPointF(100.0, 60.0))));
    QCOMPARE(textInterface->offsetAtPoint(T::screenPoint(view, QPointF(100.0, 60.0))), -1);
    QCOMPARE(opened.objects()->getPendingRequestCount(), 0);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::rowTextsOfLongLayerName()
{
    // The one source, 3.2 (RX2 section 5 "Missing"): a text of the document in a name has the bound of the text of a
    // text object - MAXIMUM_TEXT_LENGTH (256) UTF-16 code units. F with the /Name of the layer of 5 000 characters x
    // (in the document: a command of the layers model refuses a name over PDFContentLayersModel::MAXIMUM_NAME_LENGTH,
    // 1 024): the row and getRowTexts give "Layer content " and 256 x; a name of 1 024 x set by Rename the same.
    // M1518 (no bound).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    using Model = pdf::PDFAppEditContentObjectsModel;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createFullDocument(QByteArray(5000, 'x')), QStringLiteral("longlayer.pdf"));
    QVERIFY(opened.isValid());
    Model* model = T::model(opened.context);
    QVERIFY(model);
    QCOMPARE(Model::MAXIMUM_TEXT_LENGTH, 256);
    const QString name = QStringLiteral("Layer content ") + QString(256, QLatin1Char('x'));
    const NodeReference layerContent = H::first(opened.context, pdf::PDFContentNodeKind::MarkedContent);
    QString difference = T::compareRow(name, QString(), Model::getRowTexts(opened.context, layerContent), T::rowOf(model->getIndex(layerContent)));
    QVERIFY2(difference.isEmpty(), qPrintable(difference.left(800)));

    const pdf::PDFContentNodePointer layerNode = opened.context->getContainer()->getNode(layerContent.node);
    QVERIFY(layerNode && layerNode->getData().optionalContent.isValid());
    QVERIFY(T::execute(opened, pdf::PDFContentLayerCommands::createRenameLayer(layerNode->getData().optionalContent, QString(1024, QLatin1Char('x')))));
    H::settle();
    const NodeReference renamed = H::first(opened.context, pdf::PDFContentNodeKind::MarkedContent);
    difference = T::compareRow(name, QString(), Model::getRowTexts(opened.context, renamed), T::rowOf(model->getIndex(renamed)));
    QVERIFY2(difference.isEmpty(), qPrintable(difference.left(800)));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::isolationTitleOfRenamedLayer()
{
    // RX2-11: a layer content can be the edited root (isolation enters a marked content as a group level); its name -
    // the title of the level and so the canvas description "Editing ..." - is read through the one source (the
    // layers model). F, the layer "Marks" renamed to "Renamed" by a command, the layer content entered: the title is
    // "Renamed" and the description of the canvas begins with "Editing Renamed. ". M1519 (the name of the document).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createFullDocument(), QStringLiteral("isolationlayer.pdf"));
    QVERIFY(opened.isValid());
    const NodeReference layerContent = H::first(opened.context, pdf::PDFContentNodeKind::MarkedContent);
    const pdf::PDFContentNodePointer layerNode = opened.context->getContainer()->getNode(layerContent.node);
    QVERIFY(layerNode && layerNode->getData().optionalContent.isValid());
    QVERIFY(T::execute(opened, pdf::PDFContentLayerCommands::createRenameLayer(layerNode->getData().optionalContent, QStringLiteral("Renamed"))));
    H::settle();

    QVERIFY(T::enter(opened, H::first(opened.context, pdf::PDFContentNodeKind::MarkedContent)));
    QCOMPARE(opened.context->getIsolationPath().back().title, QStringLiteral("Renamed"));
    const QString description = H::canvas(opened.view())->text(QAccessible::Description);
    QVERIFY2(description.startsWith(QStringLiteral("Editing Renamed. ")), qPrintable(description));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::requestSkippedWhenLockedAtTurn()
{
    // 5.4 (RX2 section 4, 2): select and an action are skipped, when their object is locked at the turn. B, the focus
    // in another widget: select(R) and setFocusAction of T recorded, then R and T locked before the turn: after the
    // turn nothing is selected and the view did not get the focus. M1524 (no check of the lock at the turn).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("lockedatturn.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QVERIFY(T::focusElsewhere(opened));
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas && canvas->selectionInterface());
    QAccessibleInterface* text = T::childOf(canvas, basic.t);
    QVERIFY(text && text->actionInterface());
    QVERIFY(canvas->selectionInterface()->select(T::childOf(canvas, basic.r)));
    text->actionInterface()->doAction(QAccessibleActionInterface::setFocusAction());
    QCOMPARE(opened.objects()->getPendingRequestCount(), 2);
    opened.context->getSession()->setNodeLocked(basic.r, true);
    opened.context->getSession()->setNodeLocked(basic.t, true);
    H::settle();
    QVERIFY(opened.selection()->isEmpty());
    QVERIFY(!opened.view()->hasFocus());
    QCOMPARE(opened.objects()->getPendingRequestCount(), 0);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::requestSkippedInPreviewButScroll()
{
    // 5.2, 5.4 (RX2 section 4, 2 and 3): a request recorded before Preview is skipped, when Preview is on at its turn;
    // scrollToSubstring is not refused in Preview and is applied there. B, px = pt, the viewport at most 200 pixels
    // high scrolled to the bottom (the text above y = 116 is out of it - scrollToSubstringIsQueued): select(I)
    // recorded, Preview switched on, scrollToSubstring of T recorded in Preview (2 wait); after the turn nothing is
    // selected and T is not offscreen. M1525 (the requests are not skipped in Preview).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("previewturn.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    pdf::PDFAppEditContentView* view = opened.view();
    view->setMaximumHeight(200);
    H::settle();
    H::setPixelPerPoint(view);
    view->verticalScrollBar()->setValue(view->verticalScrollBar()->maximum());
    H::settle();
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(view);
    QVERIFY(canvas && canvas->selectionInterface());
    QAccessibleInterface* text = T::childOf(canvas, basic.t);
    QVERIFY(text && text->textInterface());
    QVERIFY(text->state().offscreen);
    const QAccessible::Id textId = T::id(text);
    QVERIFY(canvas->selectionInterface()->select(T::childOf(canvas, basic.i)));

    opened.context->setPreviewActive(true);
    QVERIFY(!opened.context->isEditingAllowed());
    QVERIFY(T::isLive(textId));
    T::resolve(textId)->textInterface()->scrollToSubstring(0, 1);
    QCOMPARE(opened.objects()->getPendingRequestCount(), 2);
    H::settle();
    QVERIFY(opened.selection()->isEmpty());
    QVERIFY(T::isLive(textId));
    QVERIFY(!T::resolve(textId)->state().offscreen);
    opened.context->setPreviewActive(false);
    H::settle();
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::unselectOfLockedObject()
{
    // 5.2 (RX2 section 4, 3): unselect is not refused for a locked object. B, R and T selected, R locked: unselect(R)
    // returns true; after the turn { T }. M1526 (unselect refused for a locked object).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("unselectlocked.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    opened.selection()->setNodes({ basic.r, basic.t });
    opened.context->getSession()->setNodeLocked(basic.r, true);
    H::settle();
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas && canvas->selectionInterface());
    QVERIFY(canvas->selectionInterface()->unselect(T::childOf(canvas, basic.r)));
    H::settle();
    QCOMPARE(opened.selection()->getNodes(), std::vector<NodeReference>({ basic.t }));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::showMenuKeepsSelectionAtViewportMiddle()
{
    // 3.7 (RX2 section 4, 4): showMenuAction of an object of a multiple selection keeps the selection; of an object
    // out of the viewport the menu opens at the middle of the viewport. B, px = pt, R and T selected: showMenuAction
    // of R - { R, T } stays, the menu at the middle of rect() of R. Then the viewport at most 200 pixels high scrolled
    // to the bottom (T above y = 116 is out of it): showMenuAction of T - the menu at the middle of the viewport.
    // M1527 (showMenu selects alone), M1528 (the menu at the middle of rect() also out of the viewport).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("menumulti.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    pdf::PDFAppEditContentView* view = opened.view();
    H::setPixelPerPoint(view);
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    opened.selection()->setNodes({ basic.r, basic.t });
    H::settle();
    QAccessibleInterface* rectangle = T::childOf(H::canvas(view), basic.r);
    QVERIFY(rectangle && rectangle->actionInterface());
    const QPoint center = rectangle->rect().center();
    QSignalSpy menu(opened.context.data(), &Context::contextMenuRequested);
    rectangle->actionInterface()->doAction(QAccessibleActionInterface::showMenuAction());
    QTRY_COMPARE_WITH_TIMEOUT(menu.size(), 1, H::timeout(5000));
    QCOMPARE(menu.first().at(1).toPoint(), center);
    QCOMPARE(opened.selection()->getNodes(), std::vector<NodeReference>({ basic.r, basic.t }));
    T::closeMenus();

    view->setMaximumHeight(200);
    H::settle();
    H::setPixelPerPoint(view);
    view->verticalScrollBar()->setValue(view->verticalScrollBar()->maximum());
    H::settle();
    QAccessibleInterface* text = T::childOf(H::canvas(view), basic.t);
    QVERIFY(text && text->actionInterface());
    QVERIFY(!T::viewportRect(view).intersects(text->rect()));
    menu.clear();
    text->actionInterface()->doAction(QAccessibleActionInterface::showMenuAction());
    QTRY_COMPARE_WITH_TIMEOUT(menu.size(), 1, H::timeout(5000));
    QCOMPARE(menu.first().at(1).toPoint(), T::viewportRect(view).center());
    T::closeMenus();
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::groupKeyObjectSendsFocusOfCanvas()
{
    // 6.6 F2 (RX2 section 4, 5): the key object is no child (a group selected, as the tab Objects does) - one Focus of
    // the canvas. B and a group "q 0 1 0 rg 70 10 20 20 re f 100 10 20 20 re f Q", the view focused, R selected (a
    // turn: F1 of R), then the group selected: ONE Focus of the canvas, no Focus of a child. AX1's M1336 (F2 not
    // sent) covers the sentence.
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createDocument(H::basicContent() + QByteArrayLiteral("q 0 1 0 rg 70 10 20 20 re f 100 10 20 20 re f Q\n")),
                                                 QStringLiteral("groupfocus.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    const NodeReference group = H::first(opened.context, pdf::PDFContentNodeKind::Group);
    QVERIFY(group.isValid());
    pdf::PDFAppEditContentView* view = opened.view();
    QAccessibleInterface* canvas = H::canvas(view);
    QVERIFY(canvas);
    QVERIFY(T::focusView(opened));
    opened.selection()->setNode(basic.r);
    H::settle();
    QCOMPARE(T::childEvents(client, QAccessible::Focus).size(), size_t(1));

    client.clear();
    opened.selection()->setNode(group);
    H::settle();
    QCOMPARE(opened.selection()->getKeyNode(), group);
    QCOMPARE(T::count(client, QAccessible::Focus, T::id(canvas)), 1);
    QVERIFY(T::childEvents(client, QAccessible::Focus).empty());
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::selectionEventsBoundaryOfTwentyOne()
{
    // 6.5 (RX2 section 4, 6): 21 changes are above MAXIMUM_SINGLE_EVENTS (20) - one SelectionWithin; also 10 removed
    // and 11 added together. A page of 25 squares: 21 selected at once - one SelectionWithin, no single event; then 10
    // of them alone (a turn), then 11 others alone: 10 removed + 11 added = 21 - one SelectionWithin. AX1's M1340 (no
    // bound) covers the sentence; M1529 (the bound is 21).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createDocument(T::squares(25)), QStringLiteral("twentyone.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas);
    const std::vector<NodeReference> squares = H::nodes(opened.context, pdf::PDFContentNodeKind::Path);
    QCOMPARE(squares.size(), size_t(25));
    QCOMPARE(Objects::MAXIMUM_SINGLE_EVENTS, 20);

    client.clear();
    opened.selection()->setNodes(std::vector<NodeReference>(squares.cbegin(), squares.cbegin() + 21));
    H::settle();
    QCOMPARE(T::count(client, QAccessible::SelectionWithin, T::id(canvas)), 1);
    QVERIFY(T::childEvents(client, QAccessible::SelectionAdd).empty());
    QVERIFY(T::childEvents(client, QAccessible::SelectionRemove).empty());

    opened.selection()->setNodes(std::vector<NodeReference>(squares.cbegin(), squares.cbegin() + 10));
    H::settle();
    client.clear();
    opened.selection()->setNodes(std::vector<NodeReference>(squares.cbegin() + 10, squares.cbegin() + 21));
    H::settle();
    QCOMPARE(T::count(client, QAccessible::SelectionWithin, T::id(canvas)), 1);
    QVERIFY(T::childEvents(client, QAccessible::SelectionAdd).empty());
    QVERIFY(T::childEvents(client, QAccessible::SelectionRemove).empty());
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::nameCandidatesAboveBound()
{
    // 6.7 (RX2 section 4, 6): more than MAXIMUM_SINGLE_EVENTS (20) named nodes - the turn has no candidates but the key
    // object. A page of 25 squares, the descriptions of all read, the square 0 selected (the key object): the squares
    // 0 .. 20 locked one by one (21 nodes named by editorStateChanged) - ONE DescriptionChanged, of the square 0 ("" ->
    // "Locked"). M1530 (no bound of the candidates: 21 events).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createDocument(T::squares(25)), QStringLiteral("candidates.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const std::vector<NodeReference> squares = H::nodes(opened.context, pdf::PDFContentNodeKind::Path);
    QCOMPARE(squares.size(), size_t(25));
    QAccessibleInterface* canvas = H::canvas(opened.view());
    const std::vector<QAccessibleInterface*> children = H::objectChildren(canvas);
    QCOMPARE(children.size(), size_t(25));
    for (QAccessibleInterface* child : children)
    {
        QCOMPARE(child->text(QAccessible::Description), QString());
    }
    const QAccessible::Id firstId = T::id(children[0]);
    opened.selection()->setNode(squares[0]);
    H::settle();

    client.clear();
    for (int i = 0; i <= 20; ++i)
    {
        opened.context->getSession()->setNodeLocked(squares[size_t(i)], true);
    }
    H::settle();
    const std::vector<AccessibleObjectsTestEvent> described = T::childEvents(client, QAccessible::DescriptionChanged);
    QCOMPARE(described.size(), size_t(1));
    QCOMPARE(described[0].id, firstId);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::commandSendsNameChanged()
{
    // 6.7 (RX2 section 4, 6): a command, which changes the name of a child, whose name a client read, sends
    // NameChanged (not only the end of typing). B, the name of T read ("Text “AB”"), a command replaces the first
    // character by "B": ONE NameChanged of T, its name "Text “BB”". AX1's M1349 (NameChanged never sent) covers the
    // sentence.
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("commandname.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* text = T::childOf(H::canvas(opened.view()), basic.t);
    QVERIFY(text);
    QCOMPARE(text->text(QAccessible::Name), QStringLiteral("Text “AB”"));
    const QAccessible::Id textId = T::id(text);

    client.clear();
    QVERIFY(T::execute(opened, pdf::PDFContentTextCommands::createReplaceText(basic.t, 0, 1, QStringLiteral("B"), std::nullopt)));
    H::settle();
    QCOMPARE(T::count(client, QAccessible::NameChanged, textId), 1);
    QVERIFY(T::isLive(textId));
    QCOMPARE(T::resolve(textId)->text(QAccessible::Name), QStringLiteral("Text “BB”"));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::complexPageInterfaceOfOverflowIsNotValid()
{
    // 1.4 (RX2 section 4, 8): an interface made earlier for the 2 001st selected object is not valid on a complex
    // page. A page of 2 001 squares: the child of the last square made on the page (index 2 000), then the page forced
    // complex and all squares selected: that interface is not valid, the 2 000th is. AX1's M1314 (no bound) covers the
    // sentence.
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createDocument(T::squares(2001)), QStringLiteral("overflow.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const std::vector<NodeReference> squares = H::nodes(opened.context, pdf::PDFContentNodeKind::Path);
    QCOMPARE(squares.size(), size_t(2001));
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QAccessibleInterface* last = canvas->child(2000);
    QVERIFY(last);
    QCOMPARE(H::identifier(last), Objects::getIdentifier(squares[2000]));
    QAccessibleInterface* inBound = canvas->child(1999);
    QVERIFY(inBound);
    const QAccessible::Id lastId = T::id(last);
    const QAccessible::Id inBoundId = T::id(inBound);

    opened.scene()->setComplexPageForced(true);
    opened.selection()->setNodes(squares);
    QVERIFY(!T::isLive(lastId) || !T::resolve(lastId)->isValid());
    QVERIFY(T::isLive(inBoundId));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::retiredCanvasAnswersEmpty()
{
    // 7.5 (RX2 section 4, 11): a canvas, which is not live but not deleted (the view retired): no object child,
    // the selection interface empty and refusing, childAt and focusChild nullptr. B, the view focused, R selected, the
    // children asked; the tool canceled (no unsaved work: no question; the tab retires the tool from the event loop);
    // the client reads at PDFLifetimeNotifier::aboutToBeDeleted of the view - step 2 of PDFDeferredDeletion::retire:
    // the view is retired (step 1), nothing is deleted yet: as 7.5 says. M1531 (the canvas answers while the view is
    // retired).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("retired.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    H::setPixelPerPoint(opened.view());
    QVERIFY(T::focusView(opened));
    opened.selection()->setNode(basic.r);
    H::settle();
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas && canvas->selectionInterface());
    QAccessibleInterface* rectangle = T::childOf(canvas, basic.r);
    QVERIFY(rectangle);
    const QPoint center = rectangle->rect().center();
    const int widgetChildren = canvas->childCount() - 3;

    const QPointer<pdf::PDFAppEditContentView> view = opened.view();
    const QPointer<pdf::PDFAppEditContentAccessibleObjects> objects = opened.objects();
    QStringList answers;
    bool isRead = false;
    QObject receiver;
    QObject::connect(pdf::PDFDeferredDeletion::getNotifier(view.data()), &pdf::PDFLifetimeNotifier::aboutToBeDeleted, &receiver,
                     [&answers, &isRead, view, objects, canvas, rectangle, center, widgetChildren]()
    {
        // Reads only (the contract 7.5); each answer, which differs from 7.5, is one line of the failure
        isRead = true;
        QAccessibleSelectionInterface* selection = canvas->selectionInterface();
        const auto check = [&answers](bool isRight, const char* what)
        {
            if (!isRight)
            {
                answers << QString::fromLatin1(what);
            }
        };
        check(view && pdf::PDFDeferredDeletion::isRetired(view.data()), "the view is retired");
        check(AccessibleObjectsTestHelper::objectChildren(canvas).empty(), "no object child");
        check(canvas->childCount() <= widgetChildren, "childCount counts the scroll bars only");
        check(canvas->indexOfChild(rectangle) == -1, "indexOfChild -1");
        check(!rectangle->isValid(), "the child is not valid");
        check(canvas->childAt(center.x(), center.y()) == nullptr, "childAt nullptr");
        check(canvas->focusChild() == nullptr, "focusChild nullptr");
        check(selection && selection->selectedItemCount() == 0, "selectedItemCount 0");
        check(selection && selection->selectedItems().isEmpty(), "selectedItems empty");
        check(selection && selection->selectedItem(0) == nullptr, "selectedItem nullptr");
        check(selection && !selection->isSelected(rectangle), "isSelected false");
        check(selection && !selection->select(rectangle), "select refused");
        check(selection && !selection->unselect(rectangle), "unselect refused");
        check(selection && !selection->selectAll(), "selectAll refused");
        check(selection && !selection->clear(), "clear refused");
        check(objects && objects->getPendingRequestCount() == 0, "nothing waits");
    });
    QVERIFY(T::cancel(opened));
    QVERIFY(isRead);
    QVERIFY2(answers.isEmpty(), qPrintable(answers.join(QStringLiteral("; "))));
}

void AppToolContentAccessibleObjectsTest::viewportIsNoChild()
{
    // 1.1 (RX2 section 4, 12): the viewport is no child of the canvas - no child has it as its object and
    // indexOfChild of its interface is -1. M1532 (the viewport listed behind the objects).
    using H = AccessibleObjectsTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("viewport.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    pdf::PDFAppEditContentView* view = opened.view();
    QAccessibleInterface* canvas = H::canvas(view);
    QVERIFY(canvas);
    for (int i = 0; i < canvas->childCount(); ++i)
    {
        QAccessibleInterface* child = canvas->child(i);
        QVERIFY(child);
        QVERIFY2(child->object() != view->viewport(), qPrintable(QString::number(i)));
    }
    QCOMPARE(canvas->indexOfChild(QAccessible::queryAccessibleInterface(view->viewport())), -1);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::selectOfOldGenerationRefused()
{
    // 2.3, 5.2 (RX2 section 4, 13): a child of an older generation is not valid - select of it is refused. B, the child
    // of R kept, reloadDocument: before the next processing of the events (the turn deletes the interface of the old
    // generation then) the child is not valid, and clear() and select(the old R) are refused - the editing is not
    // allowed while the container of the new version loads (5.2 checks it before the child), so the refusal of the
    // old child itself cannot be reached by a client: until the container is there the editing refuses, then the
    // interface is gone. The branch of 5.2 for a child of this canvas, which is not valid, is reached by a deleted
    // object instead: I deleted by a command, before the turn clear() then select(the old I) - false, and the clear
    // is taken back (RX1-1): nothing waits. AX1's M1343 (the generation not raised) covers the first part; M1500 the
    // take-back.
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("oldgeneration.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas && canvas->selectionInterface());
    QAccessibleInterface* rectangle = T::childOf(canvas, basic.r);
    QVERIFY(rectangle);
    const QAccessible::Id rectangleId = T::id(rectangle);
    opened.context->reloadDocument(pdf::PDFDocumentPointer(new pdf::PDFDocument(H::createBasicDocument())));
    QVERIFY(!rectangle->isValid());
    QVERIFY(!canvas->selectionInterface()->clear());
    QVERIFY(!canvas->selectionInterface()->select(rectangle));
    QCOMPARE(opened.objects()->getPendingRequestCount(), 0);
    QVERIFY(H::waitFor([&opened]() { return !opened.context || opened.context->getContainer(); }));
    H::settle();
    QCOMPARE(T::resolve(rectangleId), nullptr);

    QAccessibleInterface* image = T::childOf(canvas, basic.i);
    QVERIFY(image);
    QVERIFY(T::execute(opened, pdf::PDFContentCommandFactory::createDelete({ basic.i })));
    QVERIFY(!image->isValid());
    QVERIFY(canvas->selectionInterface()->clear());
    QCOMPARE(opened.objects()->getPendingRequestCount(), 1);
    QVERIFY(!canvas->selectionInterface()->select(image));
    QCOMPARE(opened.objects()->getPendingRequestCount(), 0);
    H::settle();
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::childRectRoundsEdges()
{
    // 3.5 (RX2 section 4, 14): each of the four edges of the mapped box is rounded to the nearest pixel (not the
    // smallest whole rectangle around it). B, a zoom, at which the edges of R fall between pixels: rect() of R is the
    // box 10 10 50 50 mapped by viewportTransform with every edge rounded by qRound, moved by the viewport; the
    // precondition - QRectF::toAlignedRect of the same box differs (the rounding matters). M1533 (toAlignedRect).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("rounding.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    pdf::PDFAppEditContentView* view = opened.view();
    H::setPixelPerPoint(view);
    const qreal base = view->getZoom();
    QRect expected;
    QRect aligned;
    for (const qreal factor : { 1.3, 1.17, 1.43, 1.61, 1.87 })
    {
        view->setZoom(base * factor);
        H::settle();
        const QRectF mapped = view->viewportTransform().mapRect(QRectF(10.0, 10.0, 50.0, 50.0));
        const QPoint origin = view->viewport()->mapToGlobal(QPoint(0, 0));
        expected = QRect(qRound(mapped.left()), qRound(mapped.top()), qRound(mapped.right()) - qRound(mapped.left()), qRound(mapped.bottom()) - qRound(mapped.top())).translated(origin);
        aligned = mapped.toAlignedRect().translated(origin);
        if (expected != aligned)
        {
            break;
        }
    }
    QVERIFY(expected != aligned);
    QAccessibleInterface* rectangle = T::childOf(H::canvas(view), basic.r);
    QVERIFY(rectangle);
    QCOMPARE(rectangle->rect(), expected);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::pressWhileTypingInAnotherText()
{
    // 3.7, 5.6 (RX1 untested 5, RX2 section 5 "Missing"): pressAction of an object while the user types in another
    // text goes the way of the user - the tool Select becomes active (the typing ends) and Enter runs on the object.
    // B, typing in T: pressAction of R - after the turns nobody types in T and R is selected alone. AX1's M1328 (press
    // only selects) covers the sentence of 3.7.
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("presswhiletyping.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QVERIFY(T::typeIn(opened, basic.t));
    QAccessibleInterface* rectangle = T::childOf(H::canvas(opened.view()), basic.r);
    QVERIFY(rectangle && rectangle->actionInterface());
    rectangle->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
    QCOMPARE(opened.scene()->getTypingNode(), basic.t);
    H::settle();
    QVERIFY(opened.scene()->getTypingNode() != basic.t);
    QCOMPARE(opened.selection()->getNodes(), std::vector<NodeReference>({ basic.r }));
    T::closeMenus();
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::deleteAndUndoInOneTurnKeepInterface()
{
    // 2.4 (RX1 untested 6, the contract's note of 2026-12-12): a delete and its undo with no turn between leave the
    // same interface, valid again. B, the children asked: I deleted by a command - its child is not valid at once; the
    // undo before any turn - the same pointer is valid again with the same identifier; after the turn its Id still
    // gives it. No mutation of its own: the behavior is 2.1 with 7.4 (valid = the identity is in the list of now), no
    // code of its own; AX1's M1341 (the cleanup left out) and M1354 cover the two sentences it rests on.
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("deleteundo.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QAccessibleInterface* image = T::childOf(canvas, basic.i);
    QVERIFY(image);
    const QAccessible::Id imageId = T::id(image);
    const QString identifier = H::identifier(image);
    QVERIFY(T::execute(opened, pdf::PDFContentCommandFactory::createDelete({ basic.i })));
    QVERIFY(!image->isValid());
    QVERIFY(opened.context->getSession()->undo().has_value());
    QVERIFY(image->isValid());
    QCOMPARE(H::identifier(image), identifier);
    H::settle();
    QVERIFY(T::isLive(imageId));
    QCOMPARE(T::childOf(canvas, basic.i), image);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::selectOfOtherCanvasChildRefused()
{
    // 5.2, 4.6 (RX1 untested 8; RX1-1: a foreign child takes nothing back): two tools in two tabs with one client.
    // select of a child of the other canvas is refused; a clear recorded right before it stays (1 waits). AX1's M1326
    // (widened: a foreign interface records a request) covers the refusal; M1536 (a foreign child takes the clear
    // back).
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened first = H::open(fixture, H::createBasicDocument(), QStringLiteral("firsttab.pdf"));
    QVERIFY(first.isValid());
    AccessibleObjectsTestOpened second = H::open(fixture, H::createBasicDocument(), QStringLiteral("secondtab.pdf"));
    QVERIFY(second.isValid());
    QVERIFY(first.view() != second.view());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(second.context);
    QAccessibleInterface* firstCanvas = H::canvas(first.view());
    QAccessibleInterface* secondCanvas = H::canvas(second.view());
    QVERIFY(firstCanvas && firstCanvas->selectionInterface() && secondCanvas);
    QAccessibleInterface* foreign = T::childOf(secondCanvas, basic.t);
    QVERIFY(foreign && foreign->isValid());
    QAccessibleSelectionInterface* selection = firstCanvas->selectionInterface();
    QVERIFY(!selection->select(foreign));
    QVERIFY(!selection->unselect(foreign));
    QVERIFY(!selection->isSelected(foreign));
    QCOMPARE(first.objects()->getPendingRequestCount(), 0);
    QVERIFY(selection->clear());
    QVERIFY(!selection->select(foreign));
    QCOMPARE(first.objects()->getPendingRequestCount(), 1);
    QCOMPARE(second.objects()->getPendingRequestCount(), 0);
    H::settle();
    QVERIFY(second.selection()->isEmpty());
    H::close(second);
    H::close(first);
}

// ------------------------------------------------------------------ the fixes after the control review RX3 (FXB)

void AppToolContentAccessibleObjectsTest::boundRefusedPairKeepsEarlierClear()
{
    // 5.2 (RX3-1 a): only a clear(), which was recorded, opens the pair of Select of UI Automation; a clear() refused
    // by the bound opens nothing, so the clear recorded before it (a ClearSelection of AT-SPI) stays. B, R selected:
    // 255 times select(I) and clear() - 256 wait, the clear at the back. Then the pair: clear() is refused by
    // MAXIMUM_REQUESTS (false, nothing recorded) and select(T) too (false): 256 still wait. The turn applies the
    // requests in their order: { R } + I = { R, I }, then the clear - nothing selected. M1537 (the take-back ignores
    // the open pair): the earlier clear is taken back, 255 wait, R and I stay selected.
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("boundpair.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    opened.selection()->setNode(basic.r);
    H::settle();
    QAccessibleInterface* canvas = H::canvas(opened.view());
    QVERIFY(canvas && canvas->selectionInterface());
    QAccessibleSelectionInterface* selection = canvas->selectionInterface();
    QAccessibleInterface* image = T::childOf(canvas, basic.i);
    QAccessibleInterface* text = T::childOf(canvas, basic.t);
    QVERIFY(image && text);
    QCOMPARE(Objects::MAXIMUM_REQUESTS, 256);
    for (int i = 0; i < 255; ++i)
    {
        QVERIFY2(selection->select(image), qPrintable(QString::number(i)));
    }
    QVERIFY(selection->clear());
    QCOMPARE(opened.objects()->getPendingRequestCount(), 256);

    QVERIFY(!selection->clear());
    QCOMPARE(opened.objects()->getPendingRequestCount(), 256);
    QVERIFY(!selection->select(text));
    QCOMPARE(opened.objects()->getPendingRequestCount(), 256);
    H::settle();
    QVERIFY(opened.selection()->isEmpty());
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::typingAtRepeatedCharacterTellsCaret()
{
    // 6.8 (RX3-2): the text events carry the caret of the editor, which differs from Qt's own caret of the event when
    // the common prefix does not end at the caret. B, typing in T: THE TEXT "AB", the caret 2; Home: the caret 0.
    //  - The key A: THE TEXT "AAB", the caret behind the typed A: 1 (3.9: one code unit of an item in front of it).
    //    getTextDifference("AB", "AAB"): the prefix "A" (1; 'B' != 'A' stops it), the suffix of the rest "B" (1; the
    //    limit 2 - 1 stops it): ONE TextInserted at 1 with "A" and the caret 1 - Qt's own caret of an insertion is
    //    the position + the length of the text, 1 + 1 = 2 (qaccessible.h, QAccessibleTextInsertEvent). The caret moved
    //    0 -> 1: ONE caret event with 1.
    //  - Backspace (the editor deletes the character in front of the caret: deleteBackward): THE TEXT "AB", the caret
    //    0. getTextDifference("AAB", "AB"): the prefix "A" (1), the suffix "B" (1): ONE TextRemoved at 1 with "A" and
    //    the caret 0 - Qt's own caret of a removal is the position, 1 (QAccessibleTextRemoveEvent). The caret moved
    //    1 -> 0: ONE caret event with 0.
    // M1517 (no caret set on the text events): the cursors 2 and 1.
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("repeated.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QVERIFY(T::typeIn(opened, basic.t));
    const QAccessible::Id textId = T::id(T::childOf(H::canvas(opened.view()), basic.t));
    QVERIFY(textId != 0);
    QCOMPARE(T::resolve(textId)->textInterface()->cursorPosition(), 2);
    QTest::keyClick(opened.view(), Qt::Key_Home);
    H::settle();
    QVERIFY(T::isLive(textId));
    QCOMPARE(T::resolve(textId)->textInterface()->cursorPosition(), 0);

    client.clear();
    QTest::keyClick(opened.view(), 'A');
    H::settle();
    QVERIFY(T::isLive(textId));
    QAccessibleTextInterface* textInterface = T::resolve(textId)->textInterface();
    QCOMPARE(textInterface->text(0, textInterface->characterCount()), QStringLiteral("AAB"));
    QCOMPARE(textInterface->cursorPosition(), 1);
    const std::vector<AccessibleObjectsTestEvent> inserted = T::childEvents(client, QAccessible::TextInserted);
    QCOMPARE(inserted.size(), size_t(1));
    QCOMPARE(inserted[0].id, textId);
    QCOMPARE(inserted[0].position, 1);
    QCOMPARE(inserted[0].text, QStringLiteral("A"));
    QCOMPARE(inserted[0].cursor, 1);
    std::vector<AccessibleObjectsTestEvent> caret = T::childEvents(client, QAccessible::TextCaretMoved);
    QCOMPARE(caret.size(), size_t(1));
    QCOMPARE(caret[0].cursor, 1);

    client.clear();
    QTest::keyClick(opened.view(), Qt::Key_Backspace);
    H::settle();
    QVERIFY(T::isLive(textId));
    textInterface = T::resolve(textId)->textInterface();
    QCOMPARE(textInterface->text(0, textInterface->characterCount()), QStringLiteral("AB"));
    QCOMPARE(textInterface->cursorPosition(), 0);
    const std::vector<AccessibleObjectsTestEvent> removed = T::childEvents(client, QAccessible::TextRemoved);
    QCOMPARE(removed.size(), size_t(1));
    QCOMPARE(removed[0].id, textId);
    QCOMPARE(removed[0].position, 1);
    QCOMPARE(removed[0].removedText, QStringLiteral("A"));
    QCOMPARE(removed[0].cursor, 0);
    caret = T::childEvents(client, QAccessible::TextCaretMoved);
    QCOMPARE(caret.size(), size_t(1));
    QCOMPARE(caret[0].cursor, 0);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::retiredCanvasOfFreeContextRefuses()
{
    // 7.5 (RX3-3): a canvas, which is not live, refuses every request - also when its context is live and allows the
    // editing (then the gate of the canvas is the only one). A canvas over a free context (the context is no part of
    // the window), page 0 shown, a client; the window is retired: at PDFLifetimeNotifier::aboutToBeDeleted of the view
    // (step 2 of PDFDeferredDeletion::retire: the view retired at step 1, nothing deleted) clear() and selectAll() of
    // the canvas return false and nothing waits. M1531 (the canvas answers while not live): both are recorded - true,
    // true, 2 waiting.
    using H = AccessibleObjectsTestHelper;
    AccessibleObjectsTestFree free(pdf::PDFDocumentPointer(new pdf::PDFDocument(H::createBasicDocument())));
    free.createCanvas();
    QVERIFY(free.showPage(0));
    AccessibleObjectsTestClient client;
    QPointer<pdf::PDFAppEditContentView> view = free.view();
    QVERIFY(view);
    QAccessibleInterface* canvas = H::canvas(view);
    QVERIFY(canvas && canvas->selectionInterface());
    QVERIFY(free.context->isEditingAllowed());
    QCOMPARE(H::objectChildren(canvas).size(), size_t(3));

    QPointer<Objects> objects = view->getAccessibleObjects();
    QStringList answers;
    bool isRead = false;
    QObject receiver;
    QObject::connect(pdf::PDFDeferredDeletion::getNotifier(view.data()), &pdf::PDFLifetimeNotifier::aboutToBeDeleted, &receiver,
                     [&answers, &isRead, view, objects, canvas, &free]()
    {
        isRead = true;
        QAccessibleSelectionInterface* selection = canvas->selectionInterface();
        if (!view || !pdf::PDFDeferredDeletion::isRetired(view.data()))
        {
            answers << QStringLiteral("the view is not retired");
        }
        if (!free.context || pdf::PDFDeferredDeletion::isRetired(free.context.data()) || !free.context->isEditingAllowed())
        {
            answers << QStringLiteral("the context does not allow the editing (the row needs it)");
        }
        if (!selection || selection->clear())
        {
            answers << QStringLiteral("clear() is not refused");
        }
        if (!selection || selection->selectAll())
        {
            answers << QStringLiteral("selectAll() is not refused");
        }
        const int pending = objects ? objects->getPendingRequestCount() : -1;
        if (pending != 0)
        {
            answers << QStringLiteral("%1 requests wait").arg(pending);
        }
    });
    pdf::PDFDeferredDeletion::retire(free.window.data());
    QVERIFY(isRead);
    QVERIFY2(answers.isEmpty(), qPrintable(answers.join(QStringLiteral("; "))));
    H::settle();
    QVERIFY(free.context);
}

void AppToolContentAccessibleObjectsTest::focusChildReadAfterTabKeepsFocusEvent()
{
    // 4.5, 6.6 (RX3-4): the child focusChild answers is noted only between a focus-in of the view and the next turn.
    // B, an active client, the view focused and a turn passed; Tab selects R (a turn: F1 of R - R is the key and the
    // focus object). Tab selects T; before the turn the client asks the canvas for focusChild (it answers T: the view
    // has the focus, T is the key object, 4.5) - no focus-in came since the last turn, so nothing is noted. The turn
    // finds the key object T, which is not the focus object R: ONE Focus of the child T (F1) and, by the table of
    // 6.9 ("one object selected, the key object is new"), no announcement. M1538 (focusChild notes at every read): T
    // is the focus object before the turn, no F1, and the announcement "Text selected. Select tool." is sent.
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("focuspoll.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    pdf::PDFAppEditContentView* view = opened.view();
    QAccessibleInterface* canvas = H::canvas(view);
    QVERIFY(canvas);
    QVERIFY(T::focusView(opened));
    H::settle();
    QTest::keyClick(view, Qt::Key_Tab);
    H::settle();
    QCOMPARE(opened.selection()->getKeyNode(), basic.r);
    QCOMPARE(T::childEvents(client, QAccessible::Focus).size(), size_t(1));
    const int announcements = view->getAnnouncementCount();

    client.clear();
    QTest::keyClick(view, Qt::Key_Tab);
    QCOMPARE(opened.selection()->getNodes(), std::vector<NodeReference>({ basic.t }));
    QAccessibleInterface* focused = canvas->focusChild();
    QVERIFY(focused);
    QCOMPARE(H::identifier(focused), Objects::getIdentifier(basic.t));
    const QAccessible::Id textId = T::id(focused);
    H::settle();
    const std::vector<AccessibleObjectsTestEvent> focus = T::childEvents(client, QAccessible::Focus);
    QCOMPARE(focus.size(), size_t(1));
    QCOMPARE(focus[0].id, textId);
    QCOMPARE(T::count(client, QAccessible::Focus, T::id(canvas)), 0);
    QCOMPARE(T::announcementEvents(client), 0);
    QCOMPARE(view->getAnnouncementCount(), announcements);
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::scrollReplacingSessionDropsSelection()
{
    // 5.3 (RX3 "Untested behavior" 3): the generation is checked after a scroll - a slot of the scroll may replace the
    // session, and the working copy of the selection names nodes of the old version then. B, px = pt, the viewport at
    // most 200 pixels high scrolled to the bottom of the scene: T (y 116 .. 136) out of the viewport (as in
    // scrollToSubstringIsQueued). A slot of PDFAppEditContentView::viewChanged (emitted by scrollContentsBy, which the
    // scroll of the request runs synchronously) calls reloadDocument once. select(R) and scrollToSubstring of T are
    // recorded (scrollToSubstring is of the text interface: T is the object, which scrolls; R the one, which is
    // selected). The turn: select(R) puts R into the working copy; the scroll replaces the session; the check after it
    // drops the rest - the copy is never written. After the load of the new version nothing is selected. M1539 (no
    // check of the generation after the scroll): the copy { R } of the old version is written into the selection of
    // the new session.
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    AccessibleObjectsTestOpened opened = H::open(fixture, H::createBasicDocument(), QStringLiteral("scrollreload.pdf"));
    QVERIFY(opened.isValid());
    AccessibleObjectsTestClient client;
    pdf::PDFAppEditContentView* view = opened.view();
    view->setMaximumHeight(200);
    H::settle();
    H::setPixelPerPoint(view);
    view->verticalScrollBar()->setValue(view->verticalScrollBar()->maximum());
    H::settle();
    const AccessibleObjectsTestBasic basic = AccessibleObjectsTestBasic::of(opened.context);
    QAccessibleInterface* canvas = H::canvas(view);
    QVERIFY(canvas && canvas->selectionInterface());
    QAccessibleInterface* text = T::childOf(canvas, basic.t);
    QAccessibleInterface* rectangle = T::childOf(canvas, basic.r);
    QVERIFY(text && text->textInterface() && rectangle);
    QVERIFY(!T::viewportRect(view).intersects(text->rect()));
    QVERIFY(opened.selection()->isEmpty());
    const quint32 generation = opened.objects()->getGeneration();

    QObject receiver;
    bool isReloaded = false;
    QPointer<Context> context = opened.context;
    QObject::connect(view, &pdf::PDFAppEditContentView::viewChanged, &receiver, [&isReloaded, context]()
    {
        if (!isReloaded && context)
        {
            isReloaded = true;
            context->reloadDocument(pdf::PDFDocumentPointer(new pdf::PDFDocument(AccessibleObjectsTestHelper::createBasicDocument())));
        }
    });
    QVERIFY(canvas->selectionInterface()->select(rectangle));
    text->textInterface()->scrollToSubstring(0, 1);
    QCOMPARE(opened.objects()->getPendingRequestCount(), 2);
    QVERIFY(!isReloaded);
    H::settle();
    QVERIFY(isReloaded);
    QCOMPARE(opened.objects()->getGeneration(), generation + 1);
    QVERIFY(H::waitFor([&opened]() { return !opened.context || opened.context->getContainer(); }));
    H::settle();
    QVERIFY(opened.context && opened.context->getContainer());
    QVERIFY2(opened.selection()->isEmpty(), qPrintable(QStringLiteral("%1 objects selected").arg(opened.selection()->getCount())));
    H::close(opened);
}

void AppToolContentAccessibleObjectsTest::listReadWithoutToldListIsReordered()
{
    // 1.5, 6.4 (RX3 point 4, the remaining edge of RX1-2): a client, which reads the canvas inside of an earlier slot
    // of a change of the page while no list is told, makes the stale list the told one under the key of now; the
    // holder's slot forgets the list and marks the told list suspect; the next active turn compares the lists
    // themselves. A canvas over a free context with two pages (as listReadInsideEmissionIsComputedAgain); the test
    // connects to pageChanged BEFORE the canvas exists. The pages 0 and 1 were shown without a client (the turns
    // were not active: no told list). Then a client, which asks nothing; the page 0 is shown again and the slot reads
    // the canvas: the scene still shows the page 1, so the list of the page 0 is empty then (the precondition) and
    // becomes the told list. After the events: ONE ObjectReorder of the canvas (the told empty list against the two
    // squares) and the canvas lists the two squares of the page 0. M1540 (the told list never suspect): the keys are
    // equal, no ObjectReorder.
    using H = AccessibleObjectsTestHelper;
    using T = AccessibleObjectsTestTools;
    using F = AccessibleObjectsTestFixes;
    AccessibleObjectsTestFree free(F::createTwoPages());
    QObject receiver;
    bool isArmed = false;
    int readCount = -1;
    AccessibleObjectsTestFree* freePointer = &free;
    QObject::connect(free.context.data(), &Context::pageChanged, &receiver, [&isArmed, &readCount, freePointer]()
    {
        if (isArmed)
        {
            isArmed = false;
            QAccessibleInterface* canvasInterface = AccessibleObjectsTestHelper::canvas(freePointer->view());
            readCount = canvasInterface ? int(AccessibleObjectsTestHelper::objectChildren(canvasInterface).size()) : -1;
        }
    });
    free.createCanvas();
    QVERIFY(free.showPage(0));
    QVERIFY(free.showPage(1));
    QAccessibleInterface* canvas = H::canvas(free.view());
    QVERIFY(canvas);
    AccessibleObjectsTestClient client;

    isArmed = true;
    free.context->setPage(0);
    QCOMPARE(readCount, 0);
    H::settle();
    QCOMPARE(T::count(client, QAccessible::ObjectReorder, T::id(canvas)), 1);
    QCOMPARE(H::objectChildren(canvas).size(), size_t(2));
}

QTEST_MAIN(AppToolContentAccessibleObjectsTest)

#include "tst_apptoolcontentaccessibleobjectstest.moc"
