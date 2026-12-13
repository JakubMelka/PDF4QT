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

// Edit Content, stage E6, package P62c: the lifetime scenario of the accessibility pass (the contract 9 of
// pdfappeditcontentaccessibility.h, "Lifetime"): contentaccessibility - an announcement queued by a change of the
// selection and of the mode (the victims of the sweep are deleted while it waits in the event loop), typing with the
// input method asked for the rectangle of the caret, then Cancel (the tool closed while typing), a card rebuilt by a
// change of the selection while the focus is in one of its fields, F6 and Shift+F6 while the right panel is hidden in
// the same event, a notice, which appears and is announced. A step, whose part is gone, ends without a failure.
//
// Stage E6.5 (the accessible objects of the canvas; the contract 10 of pdfappeditcontentaccessibleobjects.h): the
// scenarios contentaccessibleobjects, contentaccessibleobjectsrequests and contentaccessibleobjectstyping. Each step
// is a client of the accessibility: it switches QAccessible active for its time and reads the interfaces as a bridge
// of an assistive technology does - also from its handler of the events. A client keeps a child over a return to the
// event loop only by its QAccessible::Id (the pointer of a child is used only until the next call into the tool: the
// sweep deletes the victim inside of a signal of that call, and the interfaces with it). A step fails (the run
// without a victim), when an Id of an object, which is gone, still gives an interface after a turn, when a kept Id
// of a live object gives none, or when the tool does something inside of a call of the client.

#include "appdocumentfixture.h"
#include "apptoolpageslifetime.h"
#include "contenttestdocuments.h"

#include "pdfappeditcontentaccessibleobjects.h"
#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttextedit.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontentview.h"
#include "pdfapptoolgui_content.h"
#include "pdfapptoolpanelparts.h"
#include "pdfapptooltoolbar.h"
#include "pdfdocumenttoolshell.h"

#include "pdfcontentcommands.h"
#include "pdfcontenteditsession.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool_content.h"

#include <QAbstractSpinBox>
#include <QAccessible>
#include <QApplication>
#include <QDir>
#include <QMouseEvent>
#include <QPointer>
#include <QTimer>
#include <QtTest>

#include <functional>
#include <memory>

/// The steps of the scenario contentaccessibility
class ContentAccessibilityLifetimeHelper : public ToolPagesLifetimeContentSteps
{
public:
    ContentAccessibilityLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;

    static pdf::PDFAppEditContentView* view(const ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        return current ? current->getView() : nullptr;
    }

    /// The document: three pages [0 0 200 200], each with a red rectangle and the text "AB"
    /// of the Type 3 font of the test documents (no system font is asked for)
    static pdf::PDFAppDocumentTab* openDocument(pdftest::AppToolShellFixture& fixture)
    {
        if (!enableTool(fixture))
        {
            return nullptr;
        }

        using D = pdftest::ContentTestDocuments;
        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObject font = D::addType3FontObject(&builder, D::Type3Variant::Plain);
        for (int i = 0; i < 3; ++i)
        {
            const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
            const pdf::PDFObject contents = D::addStreamObject(&builder, D::DictionaryEntries(), QByteArrayLiteral("1 0 0 rg 10 10 50 50 re f BT /T3 20 Tf 20 120 Td (AB) Tj ET\n"));
            builder.mergeTo(page, D::createDictionaryObject({ { "Resources", D::createDictionaryObject({ { "Font", D::createDictionaryObject({ { "T3", font } }) } }) },
                                                              { "Contents", contents } }));
        }
        pdf::PDFDocument document = builder.build();
        static int s_documentCounter = 0;
        const QString path = QDir(fixture.folder()).absoluteFilePath(QStringLiteral("ContentAccessibility-%1.pdf").arg(++s_documentCounter));
        if (!pdftest::AppDocumentSamples::write(document, path))
        {
            return nullptr;
        }
        return fixture.open(path);
    }

    /// The first object of the kind on the shown page (not valid = none)
    static pdf::PDFContentNodeReference find(const ToolPagesLifetimeRun& run, pdf::PDFContentNodeKind kind)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        const std::vector<pdf::PDFContentNodeReference> nodes = current ? pdftest::ContentTestDocuments::findNodeReferences(current->getContainer(), kind) : std::vector<pdf::PDFContentNodeReference>();
        return nodes.empty() ? pdf::PDFContentNodeReference() : nodes.front();
    }

    /// A change of the selection and of the tool in one event: the announcement waits in the event loop
    static bool queueAnnouncement(ToolPagesLifetimeRun& run)
    {
        const pdf::PDFContentNodeReference rectangle = find(run, pdf::PDFContentNodeKind::Path);
        if (pdf::PDFAppEditContentContext* current = context(run); current && rectangle.isValid())
        {
            current->getSelection()->setNode(rectangle);
        }
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->getToolController()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::TEXT));
        }
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->getToolController()->activateSelectTool();
        }
        Steps::settle();
        return true;
    }

    /// Typing in the text, the rectangle of the caret asked (the input method), a move of the caret
    static bool typeAndAskCaret(ToolPagesLifetimeRun& run)
    {
        const pdf::PDFContentNodeReference text = find(run, pdf::PDFContentNodeKind::TextObject);
        pdf::PDFAppEditContentContext* current = context(run);
        if (!current || !text.isValid())
        {
            return true;
        }
        current->getSelection()->setNode(text);
        if (pdf::PDFAppEditContentView* canvas = view(run))
        {
            canvas->setFocus();
        }
        current = context(run);
        if (current)
        {
            current->getToolController()->activateEditorTool(text);
        }
        Steps::settle();
        if (pdf::PDFAppEditContentView* canvas = view(run))
        {
            canvas->inputMethodQuery(Qt::ImCursorRectangle);
            Steps::key(canvas, Qt::Key_Right);
        }
        if (pdf::PDFAppEditContentView* canvas = view(run))
        {
            canvas->inputMethodQuery(Qt::ImEnabled);
        }
        Steps::settle();
        return true;
    }

    /// The focus in a field of a card, then another selection rebuilds the cards from the event loop
    static bool rebuildCardWithFocus(ToolPagesLifetimeRun& run)
    {
        const pdf::PDFContentNodeReference rectangle = find(run, pdf::PDFContentNodeKind::Path);
        const pdf::PDFContentNodeReference text = find(run, pdf::PDFContentNodeKind::TextObject);
        if (pdf::PDFAppEditContentContext* current = context(run); current && rectangle.isValid())
        {
            current->getSelection()->setNode(rectangle);
        }
        Steps::settle();
        pdf::PDFAppToolGUIContent* tool = gui(run);
        QWidget* stack = tool ? tool->getCardStack() : nullptr;
        const QList<QAbstractSpinBox*> fields = stack ? stack->findChildren<QAbstractSpinBox*>() : QList<QAbstractSpinBox*>();
        for (QAbstractSpinBox* field : fields)
        {
            if (field->isVisible() && field->isEnabled())
            {
                field->setFocus(Qt::TabFocusReason);
                break;
            }
        }
        if (pdf::PDFAppEditContentContext* current = context(run); current && text.isValid())
        {
            current->getSelection()->setNode(text);
        }
        if (QWidget* focus = QApplication::focusWidget())
        {
            Steps::key(focus, Qt::Key_Tab);
        }
        Steps::settle();
        return true;
    }

    /// F6 and Shift+F6 while the right panel is hidden in the same event, then shown again
    static bool regionsWhileHiding(ToolPagesLifetimeRun& run)
    {
        pdf::PDFDocumentToolShell* shell = Steps::shell(run);
        QPointer<pdf::PDFAppToolSidePanel> panel = shell ? shell->getRightPanel() : nullptr;
        if (pdf::PDFAppEditContentView* canvas = view(run))
        {
            canvas->setFocus();
        }
        if (panel)
        {
            panel->hide();
        }
        if (QWidget* focus = QApplication::focusWidget())
        {
            Steps::key(focus, Qt::Key_F6);
        }
        if (QWidget* focus = QApplication::focusWidget())
        {
            Steps::key(focus, Qt::Key_F6, Qt::ShiftModifier);
        }
        if (panel)
        {
            panel->show();
        }
        Steps::settle();
        return true;
    }

    /// A notice, which appears (announced through the view), then Preview on and off (the announced mode)
    static bool noticeAndPreview(ToolPagesLifetimeRun& run)
    {
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            pdf::PDFAppEditContentNoticeRequest request;
            request.id = QStringLiteral("lifetime-notice");
            request.kind = pdf::PDFAppEditContentNoticeRequest::Kind::Event;
            request.title = QStringLiteral("Title");
            request.text = QStringLiteral("Text");
            current->showNotice(request);
        }
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->setPreviewActive(true);
        }
        Steps::settle();
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->setPreviewActive(false);
        }
        Steps::settle();
        return true;
    }
};

/// Stage E6.5: a client of the accessibility for the time of one step - QAccessible is active and the handler of the
/// events reads the interface of every event of the canvas and of its objects, as a bridge does
class ContentAccessibleObjectsLifetimeClient
{
public:
    ContentAccessibleObjectsLifetimeClient()
    {
        QAccessible::setActive(true);
        m_previous = QAccessible::installUpdateHandler(&ContentAccessibleObjectsLifetimeClient::handle);
    }

    ~ContentAccessibleObjectsLifetimeClient()
    {
        QAccessible::installUpdateHandler(m_previous);
        QAccessible::setActive(false);
    }

    ContentAccessibleObjectsLifetimeClient(const ContentAccessibleObjectsLifetimeClient&) = delete;
    ContentAccessibleObjectsLifetimeClient& operator=(const ContentAccessibleObjectsLifetimeClient&) = delete;

    /// Every method of the text interface (the contract 3.9)
    static void readText(QAccessibleTextInterface* text)
    {
        if (!text)
        {
            return;
        }
        int start = 0;
        int end = 0;
        const int count = text->characterCount();
        text->text(0, count);
        text->text(0, count + 1);
        text->cursorPosition();
        text->selectionCount();
        text->selection(0, &start, &end);
        text->characterRect(0);
        text->characterRect(count);
        text->offsetAtPoint(QPoint(0, 0));
        text->attributes(0, &start, &end);
        text->textAtOffset(0, QAccessible::CharBoundary, &start, &end);
        text->textBeforeOffset(count, QAccessible::WordBoundary, &start, &end);
        text->textAfterOffset(0, QAccessible::LineBoundary, &start, &end);
        // The setters do nothing
        text->setCursorPosition(0);
        text->setSelection(0, 0, 1);
        text->addSelection(0, 1);
        text->removeSelection(0);
    }

    /// Every reading method of a child (the contract 3); the text interface also of a child, which is not valid any
    /// more (the pointer the client got before: the object of the interface is the same)
    static void readChild(QAccessibleInterface* accessible)
    {
        if (!accessible)
        {
            return;
        }
        accessible->isValid();
        accessible->object();
        accessible->window();
        accessible->parent();
        accessible->childCount();
        accessible->child(0);
        accessible->childAt(0, 0);
        accessible->focusChild();
        accessible->indexOfChild(accessible);
        accessible->relations();
        for (const QAccessible::Text text : { QAccessible::Name, QAccessible::Description, QAccessible::Value, QAccessible::Help, QAccessible::Accelerator, QAccessible::Identifier })
        {
            accessible->text(text);
        }
        accessible->rect();
        accessible->state();
        if (accessible->role() != QAccessible::ListItem)
        {
            // A scroll bar of the canvas: Qt's interface, only read
            return;
        }
        accessible->setText(QAccessible::Value, QStringLiteral("X"));
        if (QAccessibleActionInterface* action = accessible->actionInterface())
        {
            const QStringList names = action->actionNames();
            for (const QString& name : names)
            {
                action->keyBindingsForAction(name);
                action->localizedActionName(name);
                action->localizedActionDescription(name);
            }
            // An action, which is not offered, does nothing
            action->doAction(QAccessibleActionInterface::toggleAction());
        }
        readText(dynamic_cast<QAccessibleTextInterface*>(accessible));
    }

    /// The reading methods of the canvas, which make no interface (the handler of the event of a deleted interface
    /// may use only these: the cache of Qt is in the middle of its removal there)
    static void readCanvasWithoutChildren(QAccessibleInterface* canvas)
    {
        if (!canvas)
        {
            return;
        }
        canvas->isValid();
        canvas->role();
        canvas->state();
        canvas->rect();
        canvas->text(QAccessible::Name);
        canvas->text(QAccessible::Description);
        canvas->childCount();
        if (QAccessibleSelectionInterface* selection = canvas->selectionInterface())
        {
            selection->selectedItemCount();
        }
    }

    /// The interface is a child of the canvas made for an object of the page: no QObject, a list item with the action
    /// and the text interface in one object (a cell of an item view of Qt has no text interface). The interfaces of
    /// the other widgets are Qt's - the handler does not read them (Qt sends the event of the destruction of a widget
    /// from ~QWidget, with the Id only: its interface must not be asked for anything there).
    static bool isObjectChild(QAccessibleInterface* accessible)
    {
        return accessible && !accessible->object() && dynamic_cast<QAccessibleActionInterface*>(accessible) && dynamic_cast<QAccessibleTextInterface*>(accessible) &&
               accessible->role() == QAccessible::ListItem;
    }

    /// A reaction of a step to an event (it may close the tool, replace the session or record a request), called
    /// before the reading of the client; empty: none. The step clears it before it ends (ReactionScope).
    static inline std::function<void(QAccessibleEvent*)> s_reaction;

    /// The reaction of a step for its time
    class ReactionScope
    {
    public:
        explicit ReactionScope(std::function<void(QAccessibleEvent*)> reaction) { s_reaction = std::move(reaction); }
        ~ReactionScope() { s_reaction = nullptr; }

        ReactionScope(const ReactionScope&) = delete;
        ReactionScope& operator=(const ReactionScope&) = delete;
    };

private:
    static void handle(QAccessibleEvent* event)
    {
        if (s_reaction)
        {
            // The reaction may close the tool - and the sweep may delete the victim synchronously inside of a signal of
            // that close: the object of the event may be gone afterwards (an interface is looked up by its Id)
            const QPointer<QObject> eventObject = event->object();
            const bool hasObject = eventObject != nullptr;
            const std::function<void(QAccessibleEvent*)> reaction = s_reaction;
            reaction(event);
            if (hasObject && !eventObject)
            {
                return;
            }
        }

        // Only the canvas and its objects
        QObject* object = event->object();
        if (object && !qobject_cast<pdf::PDFAppEditContentView*>(object))
        {
            return;
        }

        QAccessibleInterface* accessible = event->accessibleInterface();
        if (!accessible || (!object && !isObjectChild(accessible)))
        {
            return;
        }
        if (object)
        {
            // The canvas, whose interface exists now (the handler of a deleted child may read it: E3 below)
            s_view = qobject_cast<pdf::PDFAppEditContentView*>(object);
        }
        if (event->type() == QAccessible::ObjectDestroyed)
        {
            // The interface of an object is being deleted: it answers as a child, which is not valid. No interface is
            // made here (the cache of Qt holds a position of its table over this event); the canvas is read by the
            // methods, which make none (the contract 7.3: the handler may read the canvas) - its interface exists,
            // the view was the object of an event before
            readChild(accessible);
            if (s_view)
            {
                readCanvasWithoutChildren(QAccessible::queryAccessibleInterface(s_view.data()));
            }
            return;
        }

        if (object)
        {
            readCanvasWithoutChildren(accessible);
            accessible->focusChild();
            accessible->child(0);
            if (QAccessibleSelectionInterface* selection = accessible->selectionInterface())
            {
                selection->selectedItems();
            }
        }
        else
        {
            readChild(accessible);
            if (QAccessibleInterface* parent = accessible->parent())
            {
                parent->indexOfChild(accessible);
                parent->focusChild();
            }
        }
    }

    static inline QPointer<pdf::PDFAppEditContentView> s_view;

    QAccessible::UpdateHandler m_previous = nullptr;
};

/// Stage E6.5 (the fixes of RX1-6): a reaction, which closes the tool (Cancel) at an event of the turn, and then counts
/// what the turn still sends - the events of the canvas, which only the turn sends (the announcement, the selection,
/// the list, the description), every event of a child but its deletion, and the deletion of a child by a turn (while
/// the view still has its holder: the destructor of the view takes the holder away before it deletes the children)
class ContentAccessibleObjectsLifetimeCloser
{
public:
    /// The event, at which the tool is closed
    enum class Trigger
    {
        SelectionAdd,           ///< The first SelectionAdd of a child (6.5)
        DescriptionChanged,     ///< The DescriptionChanged of the canvas (QWidget::setAccessibleDescription of the turn)
        Announcement            ///< The announcement of stage E6 (6.9)
    };

    ContentAccessibleObjectsLifetimeCloser(Trigger trigger, pdf::PDFAppEditContentView* view, std::function<bool()> close) :
        m_trigger(trigger),
        m_view(view),
        m_close(std::move(close))
    {

    }

    bool isClosed() const { return m_isClosed; }
    int getLateEventCount() const { return m_lateEvents; }

    void react(QAccessibleEvent* event)
    {
        const QAccessible::Event type = event->type();
        QObject* object = event->object();
        const bool isCanvas = object && object == m_view.data();
        if (m_isClosed)
        {
            const bool isTurnEventOfCanvas = isCanvas && (type == QAccessible::SelectionWithin || type == QAccessible::ObjectReorder || type == QAccessible::DescriptionChanged ||
                                                          isAnnouncement(type));
            const bool isChildEvent = !object && type != QAccessible::ObjectDestroyed && isChild(event);
            const bool isChildDeletedByTurn = !object && type == QAccessible::ObjectDestroyed && m_view && m_view->getAccessibleObjects() != nullptr;
            m_lateEvents += (isTurnEventOfCanvas || isChildEvent || isChildDeletedByTurn) ? 1 : 0;
            return;
        }

        bool isTrigger = false;
        switch (m_trigger)
        {
            case Trigger::SelectionAdd:
                isTrigger = !object && type == QAccessible::SelectionAdd;
                break;
            case Trigger::DescriptionChanged:
                isTrigger = isCanvas && type == QAccessible::DescriptionChanged;
                break;
            case Trigger::Announcement:
                isTrigger = isCanvas && isAnnouncement(type);
                break;
        }
        if (isTrigger)
        {
            m_isClosed = m_close();
        }
    }

private:
    static bool isAnnouncement(QAccessible::Event type)
    {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        return type == QAccessible::Announcement;
#else
        Q_UNUSED(type);
        return false;
#endif
    }

    /// The interface of the event is a child of the canvas (a list item without an object)
    static bool isChild(QAccessibleEvent* event)
    {
        QAccessibleInterface* accessible = event->accessibleInterface();
        return accessible && ContentAccessibleObjectsLifetimeClient::isObjectChild(accessible);
    }

    Trigger m_trigger;
    QPointer<pdf::PDFAppEditContentView> m_view;
    std::function<bool()> m_close;
    bool m_isClosed = false;
    int m_lateEvents = 0;
};

/// The steps of the scenarios contentaccessibleobjects* (stage E6.5)
class ContentAccessibleObjectsLifetimeHelper : public ToolPagesLifetimeContentSteps
{
public:
    ContentAccessibleObjectsLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;
    using Client = ContentAccessibleObjectsLifetimeClient;
    using D = pdftest::ContentTestDocuments;
    using Kind = pdf::PDFContentNodeKind;
    using Node = pdf::PDFContentNodeReference;

    /// A child the client keeps over a return to the event loop: its Id and its identifier
    struct Kept
    {
        QAccessible::Id id = 0;
        QString identifier;
    };

    /// The children a client reads at most (the pages of the scenarios have five objects)
    static constexpr int MAXIMUM_CHILDREN = 64;

    /// The document: three pages [0 0 200 200], each with a red rectangle, the text "AB" of the Type 3 font of the
    /// test documents, a use of the form /Fm1 (a blue square) and a group of two green squares
    static pdf::PDFAppDocumentTab* openDocument(pdftest::AppToolShellFixture& fixture)
    {
        if (!enableTool(fixture))
        {
            return nullptr;
        }

        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObject font = D::addType3FontObject(&builder, D::Type3Variant::Plain);
        const pdf::PDFObject form = D::addStreamObject(&builder, { { "Type", pdf::PDFObject::createName("XObject") },
                                                                   { "Subtype", pdf::PDFObject::createName("Form") },
                                                                   { "BBox", D::createIntegerArrayObject({ 0, 0, 20, 20 }) },
                                                                   { "Matrix", D::createIntegerArrayObject({ 1, 0, 0, 1, 100, 60 }) },
                                                                   { "Resources", D::createDictionaryObject({ }) } }, QByteArrayLiteral("0 0 1 rg 0 0 10 10 re f"));
        for (int i = 0; i < 3; ++i)
        {
            const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
            const pdf::PDFObject contents = D::addStreamObject(&builder, D::DictionaryEntries(), QByteArrayLiteral("1 0 0 rg 10 10 50 50 re f BT /T3 20 Tf 20 120 Td (AB) Tj ET /Fm1 Do "
                                                                                                                   "q 0 1 0 rg 70 10 20 20 re f 100 10 20 20 re f Q\n"));
            builder.mergeTo(page, D::createDictionaryObject({ { "Resources", D::createDictionaryObject({ { "Font", D::createDictionaryObject({ { "T3", font } }) },
                                                                                                         { "XObject", D::createDictionaryObject({ { "Fm1", form } }) } }) },
                                                              { "Contents", contents } }));
        }
        pdf::PDFDocument document = builder.build();
        static int s_documentCounter = 0;
        const QString path = QDir(fixture.folder()).absoluteFilePath(QStringLiteral("ContentAccessibleObjects-%1.pdf").arg(++s_documentCounter));
        if (!pdftest::AppDocumentSamples::write(document, path))
        {
            return nullptr;
        }
        return fixture.open(path);
    }

    static pdf::PDFAppEditContentView* view(const ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        return current ? current->getView() : nullptr;
    }

    /// The tool is open with its canvas (the victim of the sweep did not take them): the checks of a step hold only then
    static bool isOpen(const ToolPagesLifetimeRun& run)
    {
        const pdf::PDFAppEditContentContext* current = context(run);
        return run.window && run.tab && gui(run) && current && current->getView() && QAccessible::isActive();
    }

    /// The tool is open and its page is loaded
    static bool isLive(const ToolPagesLifetimeRun& run)
    {
        return isOpen(run) && context(run)->getContainer();
    }

    static pdf::PDFAppEditContentAccessibleObjects* holder(const ToolPagesLifetimeRun& run)
    {
        const pdf::PDFAppEditContentView* canvas = view(run);
        return canvas ? canvas->getAccessibleObjects() : nullptr;
    }

    static QAccessibleInterface* canvasInterface(const ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentView* canvas = view(run);
        return canvas ? QAccessible::queryAccessibleInterface(canvas) : nullptr;
    }

    /// The first object of the kind in the edited container (not valid = none)
    static Node find(const ToolPagesLifetimeRun& run, Kind kind)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        const pdf::PDFContentContainerPointer container = current ? current->getContainer() : nullptr;
        const std::vector<Node> nodes = container ? D::findNodeReferences(container, kind) : std::vector<Node>();
        return nodes.empty() ? Node() : nodes.front();
    }

    /// The child of the node (asked through the canvas, as a client finds it), nullptr = none
    static QAccessibleInterface* childOf(const ToolPagesLifetimeRun& run, const Node& node)
    {
        QAccessibleInterface* canvas = node.isValid() ? canvasInterface(run) : nullptr;
        const QString identifier = pdf::PDFAppEditContentAccessibleObjects::getIdentifier(node);
        for (int i = 0, count = canvas ? qMin(canvas->childCount(), MAXIMUM_CHILDREN) : 0; i < count; ++i)
        {
            QAccessibleInterface* child = canvas->child(i);
            if (child && child->role() == QAccessible::ListItem && child->text(QAccessible::Identifier) == identifier)
            {
                return child;
            }
        }
        return nullptr;
    }

    static Kept keep(QAccessibleInterface* accessible)
    {
        return accessible ? Kept{ QAccessible::uniqueId(accessible), accessible->text(QAccessible::Identifier) } : Kept();
    }

    /// The client reads the canvas and every child of it (every method), the point of each child, the focus and the
    /// selection. \returns the objects (the children with the role ListItem) to keep.
    static std::vector<Kept> readCanvas(const ToolPagesLifetimeRun& run)
    {
        std::vector<Kept> kept;
        QAccessibleInterface* canvas = canvasInterface(run);
        if (!canvas)
        {
            return kept;
        }

        Client::readCanvasWithoutChildren(canvas);
        canvas->child(-1);
        canvas->indexOfChild(nullptr);
        canvas->indexOfChild(canvas);
        const int count = qMin(canvas->childCount(), MAXIMUM_CHILDREN);
        canvas->child(count);
        for (int i = 0; i < count; ++i)
        {
            QAccessibleInterface* child = canvas->child(i);
            Client::readChild(child);
            if (!child)
            {
                continue;
            }
            canvas->indexOfChild(child);
            const QPoint center = child->rect().center();
            canvas->childAt(center.x(), center.y());
            if (child->role() == QAccessible::ListItem)
            {
                kept.push_back(keep(child));
            }
        }
        canvas->childAt(-100000, -100000);
        canvas->focusChild();
        if (QAccessibleSelectionInterface* selection = canvas->selectionInterface())
        {
            const QList<QAccessibleInterface*> selected = selection->selectedItems();
            selection->selectedItem(0);
            selection->selectedItem(int(selected.size()));
            selection->isSelected(canvas->child(0));
            selection->isSelected(canvas);
            selection->isSelected(nullptr);
            // Refused: no child of the canvas
            selection->select(canvas);
            selection->unselect(nullptr);
        }
        return kept;
    }

    /// Every kept child of a live object is there: the same interface by its Id, valid, with its identifier
    static bool checkKept(const ToolPagesLifetimeRun& run, const std::vector<Kept>& kept)
    {
        if (!isLive(run))
        {
            return true;
        }
        for (const Kept& child : kept)
        {
            QAccessibleInterface* accessible = QAccessible::accessibleInterface(child.id);
            if (!accessible || !accessible->isValid() || accessible->text(QAccessible::Identifier) != child.identifier)
            {
                return false;
            }
        }
        return true;
    }

    /// After a turn: no Id of an object, which is gone, gives an interface (while the tool is open; a canvas, which is
    /// closing, may still have the interface - then it is not valid)
    static bool checkGone(const ToolPagesLifetimeRun& run, const std::vector<Kept>& gone)
    {
        for (const Kept& child : gone)
        {
            QAccessibleInterface* accessible = QAccessible::accessibleInterface(child.id);
            if (accessible && (accessible->isValid() || isOpen(run)))
            {
                return false;
            }
        }
        return true;
    }

    /// Before a turn: a child of an object, which is gone, is still there and answers as the contract 7.4 says
    static bool checkInvalid(const ToolPagesLifetimeRun& run, const std::vector<Kept>& gone)
    {
        bool isOk = true;
        for (const Kept& child : gone)
        {
            QAccessibleInterface* accessible = QAccessible::accessibleInterface(child.id);
            Client::readChild(accessible);
            if (!isOpen(run))
            {
                continue;
            }
            QAccessibleTextInterface* text = accessible ? dynamic_cast<QAccessibleTextInterface*>(accessible) : nullptr;
            isOk = isOk && accessible && !accessible->isValid() && accessible->state().invalid && accessible->rect().isNull() &&
                   accessible->text(QAccessible::Name).isEmpty() && accessible->text(QAccessible::Identifier).isEmpty() &&
                   !accessible->parent() && !accessible->actionInterface() && !accessible->textInterface() &&
                   text && text->characterCount() == 0 && text->text(0, 1).isEmpty() && text->characterRect(0).isNull();
        }
        return isOk;
    }

    // ------------------------------------------------------------- contentaccessibleobjects

    /// The client reads every child and keeps the Ids over a turn
    static bool readAll(ToolPagesLifetimeRun& run)
    {
        const Client client;
        const std::vector<Kept> kept = readCanvas(run);
        const pdf::PDFAppEditContentAccessibleObjects* objects = holder(run);
        const bool isCounted = !isLive(run) || (objects && kept.size() == 5 && objects->getLiveInterfaceCount() == 5);
        Steps::settle();
        return isCounted && checkKept(run, kept);
    }

    /// A command deletes an object, whose child is kept; its undo brings the object back with a new interface
    static bool deleteAndUndo(ToolPagesLifetimeRun& run)
    {
        const Client client;
        const std::vector<Kept> all = readCanvas(run);
        const Node rectangle = find(run, Kind::Path);
        const Kept kept = keep(childOf(run, rectangle));
        pdf::PDFAppEditContentContext* current = context(run);
        if (!current || !kept.id)
        {
            return !isLive(run);
        }

        current->execute(pdf::PDFContentCommandFactory::createDelete({ rectangle }));
        // Before the turn: the child is not valid at once; the others are
        bool isOk = checkInvalid(run, { kept });
        if (isLive(run))
        {
            int valid = 0;
            for (const Kept& child : all)
            {
                QAccessibleInterface* accessible = QAccessible::accessibleInterface(child.id);
                valid += accessible && accessible->isValid() ? 1 : 0;
            }
            isOk = isOk && valid == int(all.size()) - 1;
        }
        readCanvas(run);
        Steps::settle();
        isOk = isOk && checkGone(run, { kept });

        current = context(run);
        if (current && current->getSession())
        {
            current->getSession()->undo();
        }
        Steps::settle();
        if (isLive(run))
        {
            const Kept again = keep(childOf(run, rectangle));
            isOk = isOk && again.id && again.id != kept.id && again.identifier == kept.identifier;
        }
        readCanvas(run);
        return isOk;
    }

    /// The contract 6.1 with 7.3: the client reads every child and leaves (QAccessible is not active any more); a
    /// command deletes an object - the turn, which is not active, deletes its interface (no event) and keeps the others
    static bool inactiveTurnDeletes(ToolPagesLifetimeRun& run)
    {
        std::vector<Kept> all;
        Kept kept;
        Node rectangle;
        {
            const Client client;
            all = readCanvas(run);
            rectangle = find(run, Kind::Path);
            kept = keep(childOf(run, rectangle));
            if (!kept.id)
            {
                return !isLive(run);
            }
        }

        pdf::PDFAppEditContentContext* current = context(run);
        if (!current || QAccessible::isActive())
        {
            return current == nullptr;
        }
        current->execute(pdf::PDFContentCommandFactory::createDelete({ rectangle }));
        Steps::settle();

        bool isOk = true;
        current = context(run);
        const pdf::PDFAppEditContentAccessibleObjects* objects = holder(run);
        if (run.window && run.tab && gui(run) && current && current->getContainer() && objects && !current->getContainer()->getNode(rectangle.node))
        {
            int valid = 0;
            for (const Kept& child : all)
            {
                QAccessibleInterface* accessible = QAccessible::accessibleInterface(child.id);
                valid += accessible && accessible->isValid() ? 1 : 0;
            }
            isOk = !QAccessible::accessibleInterface(kept.id) && valid == int(all.size()) - 1 && objects->getLiveInterfaceCount() == int(all.size()) - 1;
        }

        current = context(run);
        if (current && current->getSession())
        {
            current->getSession()->undo();
        }
        Steps::settle();
        return isOk;
    }

    /// The form of the page is loaded (the session loads it with the page)
    static void waitForForm(ToolPagesLifetimeRun& run)
    {
        Steps::wait(run, [&run]()
        {
            pdf::PDFAppEditContentContext* current = context(run);
            const pdf::PDFContentContainerPointer container = current ? current->getContainer() : nullptr;
            if (!container || !current->getSession())
            {
                return !current;
            }
            for (const Node& use : D::findNodeReferences(container, Kind::FormUse))
            {
                const pdf::PDFContentNodePointer node = container->getNode(use.node);
                if (node && !current->getSession()->getContainer(pdf::PDFContentContainerKey::createForm(node->getData().xobject)))
                {
                    return false;
                }
            }
            return true;
        });
        Steps::settle();
    }

    /// A form is entered and left with the children of the page and of the form kept
    static bool enterAndLeaveForm(ToolPagesLifetimeRun& run)
    {
        const Client client;
        waitForForm(run);
        const std::vector<Kept> page = readCanvas(run);
        const Node use = find(run, Kind::FormUse);
        pdf::PDFAppEditContentContext* current = context(run);
        if (!current || !use.isValid())
        {
            return !isLive(run);
        }

        current->requestIsolation(use);
        Steps::settle();
        current = context(run);
        const bool isInside = current && !current->getIsolationPath().empty();
        if (isLive(run) && !isInside)
        {
            return false;
        }
        const std::vector<Kept> inside = readCanvas(run);
        bool isOk = !isInside || !isLive(run) || (checkGone(run, page) && inside.size() == 1 && inside.front().identifier.startsWith(QStringLiteral("editContentObject-form")));

        current = context(run);
        if (current)
        {
            current->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::LEAVE_GROUP));
        }
        Steps::settle();
        current = context(run);
        if (isInside && isLive(run) && current->getIsolationPath().empty())
        {
            isOk = isOk && checkGone(run, inside) && readCanvas(run).size() == page.size();
        }
        return isOk;
    }

    /// Preview on and off: the children stay (the same Ids), disabled meanwhile
    static bool previewOnOff(ToolPagesLifetimeRun& run)
    {
        const Client client;
        const std::vector<Kept> kept = readCanvas(run);
        bool isOk = true;
        for (const bool isPreview : { true, false })
        {
            if (pdf::PDFAppEditContentContext* current = context(run))
            {
                current->setPreviewActive(isPreview);
            }
            Steps::settle();
            isOk = isOk && checkKept(run, kept);
            if (isLive(run) && context(run)->isPreviewActive() == isPreview)
            {
                for (const Kept& child : kept)
                {
                    QAccessibleInterface* accessible = QAccessible::accessibleInterface(child.id);
                    QAccessibleActionInterface* action = accessible ? accessible->actionInterface() : nullptr;
                    isOk = isOk && action && accessible->state().disabled == isPreview && action->actionNames().isEmpty() == isPreview;
                }
            }
            readCanvas(run);
        }
        return isOk;
    }

    /// Another page and back: the children of the page, which is not shown any more, go in the turn
    static bool changePage(ToolPagesLifetimeRun& run)
    {
        const Client client;
        bool isOk = true;
        for (const pdf::PDFInteger pageIndex : { pdf::PDFInteger(1), pdf::PDFInteger(0) })
        {
            const std::vector<Kept> kept = readCanvas(run);
            if (pdf::PDFAppEditContentContext* current = context(run))
            {
                current->requestPage(pageIndex);
            }
            // Before the turn of the change the client asks again
            readCanvas(run);
            Steps::settle();
            if (!waitForContainer(run))
            {
                return false;
            }
            Steps::settle();
            const pdf::PDFAppEditContentContext* current = context(run);
            if (current && current->getPageIndex() == pageIndex)
            {
                isOk = isOk && checkGone(run, kept);
            }
        }
        return isOk && (!isLive(run) || readCanvas(run).size() == 5);
    }

    /// A new version of the document (the session is replaced) with the Ids kept
    static bool reloadWithIds(ToolPagesLifetimeRun& run)
    {
        const Client client;
        const std::vector<Kept> kept = readCanvas(run);
        pdf::PDFAppEditContentContext* current = context(run);
        const pdf::PDFAppEditContentAccessibleObjects* objects = holder(run);
        const pdf::PDFDocument* document = current && current->getSession() ? current->getSession()->getDocument() : nullptr;
        if (!document || !objects)
        {
            return !isLive(run);
        }

        const quint32 generation = objects->getGeneration();
        current->reloadDocument(pdf::PDFDocumentPointer(new pdf::PDFDocument(*document)));
        // At once: no child of the old session is valid
        bool isOk = true;
        objects = holder(run);
        if (objects && isOpen(run))
        {
            isOk = objects->getGeneration() == generation + 1;
        }
        isOk = isOk && checkInvalid(run, kept);
        Steps::settle();
        if (!waitForContainer(run))
        {
            return false;
        }
        Steps::settle();
        isOk = isOk && checkGone(run, kept);
        if (isLive(run))
        {
            // The same identifiers name the objects of the new session
            const std::vector<Kept> again = readCanvas(run);
            isOk = isOk && again.size() == kept.size();
            for (size_t i = 0; isOk && i < again.size(); ++i)
            {
                isOk = again[i].identifier == kept[i].identifier && again[i].id != kept[i].id;
            }
        }
        return isOk;
    }

    /// The tool is canceled with the interfaces registered (the holder deletes them) and opened again
    static bool cancelWithInterfaces(ToolPagesLifetimeRun& run)
    {
        const Client client;
        const std::vector<Kept> kept = readCanvas(run);
        const QPointer<pdf::PDFAppEditContentView> canvas = view(run);
        const bool isOpen = isLive(run);
        cancelAndReopen(run);
        Steps::settle();
        bool isOk = true;
        if (isOpen && !canvas)
        {
            // The view is gone: every Id gives nullptr
            for (const Kept& child : kept)
            {
                isOk = isOk && !QAccessible::accessibleInterface(child.id);
            }
        }
        return waitForContainer(run) && isOk && (!run.window || !run.tab || !isOpen || !canvas);
    }

    // ------------------------------------------------------------- contentaccessibleobjects: the fixes of RX1-6, E5

    /// The contract 6.2 (RX1-6 b): a reaction of the client closes the tool (Cancel) at an event of the turn - R and T
    /// selected at once (two SelectionAdd, a new description of the canvas, the announcement "2 objects selected. ...");
    /// nothing of the turn is sent after the close (the checks after every event of the holder and the three of the
    /// view's turn); the tool opens again. ASan finds a use of the closed tool.
    static bool closeAtEvent(ToolPagesLifetimeRun& run, ContentAccessibleObjectsLifetimeCloser::Trigger trigger)
    {
        const Client client;
        readCanvas(run);
        const Node textNode = find(run, Kind::TextObject);
        const Node rectangleNode = find(run, Kind::Path);
        pdf::PDFAppEditContentContext* current = context(run);
        if (!current || !textNode.isValid() || !rectangleNode.isValid())
        {
            return !isLive(run);
        }
        current->getSelection()->clear();
        Steps::settle();
        current = context(run);
        if (!current)
        {
            return !isLive(run);
        }

        const bool isOpen = isLive(run);
        const QPointer<pdf::PDFAppEditContentView> canvas = view(run);
        ContentAccessibleObjectsLifetimeCloser closer(trigger, canvas.data(), [&run]()
        {
            pdf::PDFAppToolToolbar* toolbar = Steps::toolbar(run);
            return Steps::click(toolbar ? toolbar->getCancelButton() : nullptr);
        });
        {
            const Client::ReactionScope scope([&closer](QAccessibleEvent* event) { closer.react(event); });
            current->getSelection()->setNodes({ rectangleNode, textNode });
            Steps::settle();
            Steps::wait(run, [&run]() { return gui(run) == nullptr; });
            Steps::settle();
        }
        const bool isOk = !isOpen || !run.window || !run.tab || (closer.isClosed() && closer.getLateEventCount() == 0 && !canvas);
        if (run.tab && !gui(run))
        {
            Steps::openTool(run);
        }
        return waitForContainer(run) && isOk;
    }

    static bool closeAtSelectionAdd(ToolPagesLifetimeRun& run) { return closeAtEvent(run, ContentAccessibleObjectsLifetimeCloser::Trigger::SelectionAdd); }
    static bool closeAtDescription(ToolPagesLifetimeRun& run) { return closeAtEvent(run, ContentAccessibleObjectsLifetimeCloser::Trigger::DescriptionChanged); }
    static bool closeAtAnnouncement(ToolPagesLifetimeRun& run) { return closeAtEvent(run, ContentAccessibleObjectsLifetimeCloser::Trigger::Announcement); }

    /// RX1-6 b: a reaction replaces the session (reloadDocument, as Apply does) at the first SelectionAdd of the turn;
    /// the rest of the turn runs over the new session (the generation is one more, the children of before are gone, the
    /// new ones are there); ASan finds a use of the old one
    static bool reloadAtEvent(ToolPagesLifetimeRun& run)
    {
        const Client client;
        readCanvas(run);
        const Node textNode = find(run, Kind::TextObject);
        const Node rectangleNode = find(run, Kind::Path);
        pdf::PDFAppEditContentContext* current = context(run);
        const pdf::PDFAppEditContentAccessibleObjects* objects = holder(run);
        if (!current || !objects || !textNode.isValid() || !rectangleNode.isValid())
        {
            return !isLive(run);
        }
        current->getSelection()->clear();
        Steps::settle();
        current = context(run);
        objects = holder(run);
        if (!current || !objects)
        {
            return !isLive(run);
        }

        const bool isOpen = isLive(run);
        const quint32 generation = objects->getGeneration();
        const std::vector<Kept> before = readCanvas(run);
        bool isReloaded = false;
        const QPointer<pdf::PDFAppEditContentContext> target = current;
        {
            const Client::ReactionScope scope([&isReloaded, target](QAccessibleEvent* event)
            {
                if (!isReloaded && target && target->getSession() && !event->object() && event->type() == QAccessible::SelectionAdd)
                {
                    isReloaded = true;
                    target->reloadDocument(pdf::PDFDocumentPointer(new pdf::PDFDocument(*target->getSession()->getDocument())));
                }
            });
            current->getSelection()->setNodes({ rectangleNode, textNode });
            Steps::settle();
        }
        if (!waitForContainer(run))
        {
            return false;
        }
        Steps::settle();
        objects = holder(run);
        bool isOk = true;
        if (isOpen && isLive(run) && objects)
        {
            isOk = isReloaded && objects->getGeneration() == generation + 1 && checkGone(run, before) && readCanvas(run).size() == 5;
        }
        return isOk;
    }

    /// RX1-6 b, 5.1: a reaction records a request (select of T) at the SelectionAdd of R - it is applied in the next
    /// queued call: R and T selected afterwards
    static bool requestAtEvent(ToolPagesLifetimeRun& run)
    {
        const Client client;
        readCanvas(run);
        const Node textNode = find(run, Kind::TextObject);
        const Node rectangleNode = find(run, Kind::Path);
        pdf::PDFAppEditContentContext* current = context(run);
        if (!current || !textNode.isValid() || !rectangleNode.isValid())
        {
            return !isLive(run);
        }
        current->getSelection()->clear();
        Steps::settle();
        current = context(run);
        if (!current)
        {
            return !isLive(run);
        }

        const bool isOpen = isLive(run);
        bool isRecorded = false;
        {
            const Client::ReactionScope scope([&isRecorded, &run, textNode](QAccessibleEvent* event)
            {
                if (isRecorded || event->object() || event->type() != QAccessible::SelectionAdd)
                {
                    return;
                }
                // A client calls the canvas from its handler (not of an ObjectDestroyed: new interfaces are allowed)
                QAccessibleInterface* canvas = canvasInterface(run);
                QAccessibleInterface* text = childOf(run, textNode);
                QAccessibleSelectionInterface* selection = canvas ? canvas->selectionInterface() : nullptr;
                isRecorded = selection && text && selection->select(text);
            });
            current->getSelection()->setNode(rectangleNode);
            Steps::settle();
        }
        Steps::settle();
        current = context(run);
        bool isOk = true;
        if (isOpen && isLive(run))
        {
            isOk = isRecorded && current->getSelection()->getNodes() == std::vector<Node>({ rectangleNode, textNode });
        }
        current = context(run);
        if (current)
        {
            current->getSelection()->clear();
        }
        Steps::settle();
        return isOk;
    }

    /// E5 (RX1 untested 7): a complex page (forced), whose selection changes while a client reads - the children are the
    /// selected objects; the child of an object, which left the selection, is gone after the turn
    static bool complexPageReads(ToolPagesLifetimeRun& run)
    {
        const Client client;
        const Node textNode = find(run, Kind::TextObject);
        const Node rectangleNode = find(run, Kind::Path);
        pdf::PDFAppEditContentView* canvas = view(run);
        pdf::PDFAppEditContentContext* current = context(run);
        if (!canvas || !current || !textNode.isValid() || !rectangleNode.isValid())
        {
            return !isLive(run);
        }
        canvas->getContentScene()->setComplexPageForced(true);
        current->getSelection()->setNode(rectangleNode);
        Steps::settle();

        bool isOk = true;
        const std::vector<Kept> first = readCanvas(run);
        const Kept rectangle = keep(childOf(run, rectangleNode));
        if (isLive(run))
        {
            isOk = first.size() == 1 && rectangle.id != 0;
        }
        current = context(run);
        if (current)
        {
            current->getSelection()->setNodes({ textNode, rectangleNode });
        }
        readCanvas(run);
        Steps::settle();
        isOk = checkKept(run, { rectangle }) && isOk;
        current = context(run);
        if (current)
        {
            current->getSelection()->setNode(textNode);
        }
        readCanvas(run);
        Steps::settle();
        readCanvas(run);
        isOk = checkGone(run, { rectangle }) && isOk;
        if (isLive(run))
        {
            isOk = isOk && keep(childOf(run, textNode)).id != 0;
        }

        canvas = view(run);
        if (canvas)
        {
            canvas->getContentScene()->setComplexPageForced(false);
        }
        current = context(run);
        if (current)
        {
            current->getSelection()->clear();
        }
        Steps::settle();
        readCanvas(run);
        return isOk;
    }

    // ------------------------------------------------------------- contentaccessibleobjectsrequests

    /// The requests of the selection interface: recorded, read before their turn, applied in the turn
    static bool selectionRequests(ToolPagesLifetimeRun& run)
    {
        const Client client;
        readCanvas(run);
        const Node textNode = find(run, Kind::TextObject);
        const Node rectangleNode = find(run, Kind::Path);
        pdf::PDFAppEditContentContext* current = context(run);
        if (current)
        {
            current->getSelection()->clear();
        }
        Steps::settle();

        QAccessibleInterface* canvas = canvasInterface(run);
        QAccessibleSelectionInterface* selection = canvas ? canvas->selectionInterface() : nullptr;
        QAccessibleInterface* text = childOf(run, textNode);
        QAccessibleInterface* rectangle = childOf(run, rectangleNode);
        current = context(run);
        const pdf::PDFAppEditContentAccessibleObjects* objects = holder(run);
        if (!current || !objects || !selection || !text || !rectangle)
        {
            return !isLive(run);
        }

        // No call into the tool between the calls of the client: the pointers of the children hold
        const bool isRecorded = selection->select(text) && selection->clear() && selection->selectAll() && selection->unselect(rectangle) &&
                                selection->select(rectangle) && selection->unselect(text);
        // Inside of the calls nothing was selected
        bool isOk = isRecorded && current->getSelection()->getNodes().empty() && objects->getPendingRequestCount() == 6;
        // The client reads before the turn
        readCanvas(run);
        Steps::settle();
        current = context(run);
        objects = holder(run);
        if (isLive(run) && objects)
        {
            // Every object, the rectangle removed and added again (the last one), the text removed
            const std::vector<Node> nodes = current->getSelection()->getNodes();
            isOk = isOk && objects->getPendingRequestCount() == 0 && nodes.size() == 4 && nodes.back() == rectangleNode && !current->getSelection()->contains(textNode);
        }
        readCanvas(run);
        return isOk;
    }

    static void doAction(const ToolPagesLifetimeRun& run, const Node& node, const QString& actionName)
    {
        QAccessibleInterface* accessible = childOf(run, node);
        if (QAccessibleActionInterface* action = accessible ? accessible->actionInterface() : nullptr)
        {
            action->doAction(actionName);
        }
    }

    /// The three actions of a child and scrollToSubstring: recorded, read before their turn, run in the turn
    static bool actionRequests(ToolPagesLifetimeRun& run)
    {
        const Client client;
        const Node textNode = find(run, Kind::TextObject);
        const Node rectangleNode = find(run, Kind::Path);
        if (!textNode.isValid() || !rectangleNode.isValid())
        {
            return !isLive(run);
        }

        // setFocusAction: an object, which is not selected, is selected alone (2026-12-12, the contract 3.7 after RX2-3:
        // an object of the selection becomes the key object and the selection stays - so the step starts from an empty
        // selection; selectionRequests before it left four objects selected)
        if (pdf::PDFAppEditContentContext* clearing = context(run))
        {
            clearing->getSelection()->clear();
        }
        Steps::settle();
        doAction(run, rectangleNode, QAccessibleActionInterface::setFocusAction());
        const pdf::PDFAppEditContentContext* current = context(run);
        bool isOk = !isLive(run) || !current->getSelection()->contains(rectangleNode) || current->getSelection()->getNodes().size() != 1;
        readCanvas(run);
        Steps::settle();
        current = context(run);
        if (isLive(run))
        {
            isOk = isOk && current->getSelection()->getNodes() == std::vector<Node>{ rectangleNode };
        }

        // showMenuAction: the context menu of the object (closed again)
        doAction(run, textNode, QAccessibleActionInterface::showMenuAction());
        readCanvas(run);
        Steps::settle();
        current = context(run);
        if (isLive(run))
        {
            isOk = isOk && current->getSelection()->getNodes() == std::vector<Node>{ textNode };
        }
        if (QWidget* popup = QApplication::activePopupWidget())
        {
            popup->close();
        }
        Steps::settle();

        // scrollToSubstring: the view is not scrolled inside of the call
        QAccessibleInterface* text = childOf(run, textNode);
        if (QAccessibleTextInterface* textInterface = text ? text->textInterface() : nullptr)
        {
            textInterface->scrollToSubstring(0, 1);
            const pdf::PDFAppEditContentAccessibleObjects* objects = holder(run);
            isOk = isOk && (!isLive(run) || (objects && objects->getPendingRequestCount() == 1));
        }
        else
        {
            isOk = isOk && !isLive(run);
        }
        readCanvas(run);
        Steps::settle();

        // pressAction: Enter of the tool Select - typing in the text begins in the turn, not inside of the call
        doAction(run, textNode, QAccessibleActionInterface::pressAction());
        pdf::PDFAppEditContentView* canvas = view(run);
        isOk = isOk && (!isLive(run) || !canvas->getContentScene()->isTyping());
        readCanvas(run);
        Steps::settle();
        canvas = view(run);
        if (isLive(run))
        {
            isOk = isOk && canvas->getContentScene()->isTyping() && canvas->getContentScene()->getTypingNode() == textNode;
        }
        readCanvas(run);
        Steps::key(view(run), Qt::Key_Escape);
        Steps::settle();
        return isOk;
    }

    /// A slot of the change of the selection cancels the tool inside of the turn of the requests (a request of an
    /// action waits behind it); the tool opens again
    static bool cancelInsideTurn(ToolPagesLifetimeRun& run)
    {
        const Client client;
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->getSelection()->clear();
        }
        Steps::settle();
        readCanvas(run);

        const Node textNode = find(run, Kind::TextObject);
        const Node rectangleNode = find(run, Kind::Path);
        pdf::PDFAppEditContentContext* current = context(run);
        if (!current || !textNode.isValid() || !rectangleNode.isValid())
        {
            return !isLive(run);
        }
        const bool isOpen = isLive(run);
        const QPointer<pdf::PDFAppEditContentView> canvas = view(run);

        // When does Cancel close (RX1-6 a; found by a print of the state of the view right after the click, removed
        // again - 2026-12-12, FXA): the tool has no unsaved work (only the selection changes), so Cancel asks no
        // question and the timer below answers nothing; the click requests the close inside of this slot, which runs
        // inside of the turn of the requests. Under the sweep the view and the tool GUI were gone when the click
        // returned, in every run (the victim deleted inside of the signals of the close takes them). (Corrected
        // 2026-12-12, FXB: "without a victim the tab retires the tool from the event loop" was read in the fixture of
        // UnitTestsAppToolContentAccessibleObjects - PDFDocumentToolShell::cancel called directly, the row
        // retiredCanvasAnswersEmpty - and does not hold for this step, see below.) The timer stays as a guard of the
        // step.
        // In which runs the assertions of 5.5 below hold (RX3-6; a probe of 2026-12-12, FXB, printed the state of the
        // view right after the click and was removed again): in all 275 runs of the 12 rows of
        // contentaccessibleobjectsrequests - the discovery run of each row (no victim) and every replay - the view was
        // DELETED when the click of Cancel in this slot returned; so the guard of the turn (5.5: the canvas is not live)
        // drops the rest of the requests, and the assertions hold in every run, in which the window and the tab live
        // (they are skipped by !run.window || !run.tab only after the victim "tab" or "window" died). The test asserts the
        // result of a step only in the discovery run (tst_apptoolpageslifetimetest.cpp, runScenario: QVERIFY2(isOk) in
        // Mode::Discover); a replay computes it and goes on. A close, which retires the tool from the event loop, is NOT
        // covered here: 5.5 lets the rest of the requests run on the tool until that retire (the contract's 5.5).
        QPointer<QTimer> answer = Steps::answerToolQuestionLater(run, QStringLiteral("toolCloseAction"));
        bool isCanceled = false;
        // The writes of the selection by the turn: the first is { T } (select(T) before the first action); a write of
        // { R } would be pressAction run after the close (the close itself may clear the selection - not counted)
        const std::shared_ptr<int> writes = std::make_shared<int>(0);
        const std::shared_ptr<bool> isPressRun = std::make_shared<bool>(false);
        const QPointer<pdf::PDFAppEditContentSelection> watched = current->getSelection();
        const QMetaObject::Connection counting = QObject::connect(current->getSelection(), &pdf::PDFAppEditContentSelection::changed, current->getSelection(), [writes, isPressRun, watched, textNode, rectangleNode]()
        {
            if (!watched)
            {
                return;
            }
            const std::vector<Node>& nodes = watched->getNodes();
            *writes += nodes == std::vector<Node>{ textNode } ? 1 : 0;
            *isPressRun = *isPressRun || nodes == std::vector<Node>{ rectangleNode };
        });
        const QMetaObject::Connection connection = QObject::connect(current->getSelection(), &pdf::PDFAppEditContentSelection::changed, current->getSelection(), [&run, &isCanceled]()
        {
            pdf::PDFAppToolToolbar* toolbar = Steps::toolbar(run);
            isCanceled = Steps::click(toolbar ? toolbar->getCancelButton() : nullptr);
        }, Qt::SingleShotConnection);

        QAccessibleInterface* accessibleCanvas = canvasInterface(run);
        QAccessibleSelectionInterface* selection = accessibleCanvas ? accessibleCanvas->selectionInterface() : nullptr;
        QAccessibleInterface* text = childOf(run, textNode);
        if (selection && text)
        {
            selection->select(text);
        }
        doAction(run, rectangleNode, QAccessibleActionInterface::pressAction());
        doAction(run, textNode, QAccessibleActionInterface::showMenuAction());

        Steps::settle();
        Steps::wait(run, [&run]() { return gui(run) == nullptr; });
        Steps::settle();
        QObject::disconnect(connection);
        QObject::disconnect(counting);
        delete answer.data();

        // 5.5 (RX1-6 a): the rest of the requests was dropped - the selection was written once (select(T) before the
        // first action), no menu was opened (showMenuAction), nobody types (pressAction) after the close
        const bool isPopup = QApplication::activePopupWidget() != nullptr;
        if (QWidget* popup = QApplication::activePopupWidget())
        {
            popup->close();
        }
        const bool isTyping = canvas && canvas->getContentScene() && canvas->getContentScene()->isTyping();
        const bool isOk = !isOpen || !run.window || !run.tab || (isCanceled && !gui(run) && !canvas && *writes == 1 && !*isPressRun && !isPopup && !isTyping);
        if (run.tab && !gui(run))
        {
            Steps::openTool(run);
        }
        return waitForContainer(run) && isOk;
    }

    /// Requests are recorded and the tool is canceled before their turn: they are dropped with the canvas
    static bool requestThenCancel(ToolPagesLifetimeRun& run)
    {
        const Client client;
        readCanvas(run);
        const Node textNode = find(run, Kind::TextObject);
        QAccessibleInterface* accessibleCanvas = canvasInterface(run);
        QAccessibleSelectionInterface* selection = accessibleCanvas ? accessibleCanvas->selectionInterface() : nullptr;
        QAccessibleInterface* text = childOf(run, textNode);
        const bool isOpen = isLive(run);
        if (selection && text)
        {
            selection->select(text);
        }
        doAction(run, textNode, QAccessibleActionInterface::pressAction());
        if (QAccessibleInterface* again = childOf(run, textNode))
        {
            if (QAccessibleTextInterface* textInterface = again->textInterface())
            {
                textInterface->scrollToSubstring(0, 2);
            }
        }
        const pdf::PDFAppEditContentAccessibleObjects* objects = holder(run);
        bool isOk = !isOpen || (objects && objects->getPendingRequestCount() == 3);

        cancelAndReopen(run);
        Steps::settle();
        if (!waitForContainer(run))
        {
            return false;
        }
        Steps::settle();
        const pdf::PDFAppEditContentContext* current = context(run);
        objects = holder(run);
        if (isOpen && isLive(run) && objects)
        {
            // The new tool has nothing selected and nothing waits
            isOk = isOk && current->getSelection()->getNodes().empty() && objects->getPendingRequestCount() == 0 && !current->getView()->getContentScene()->isTyping();
        }
        return isOk;
    }

    // ------------------------------------------------------------- contentaccessibleobjectstyping

    /// The client asks the child of the typed text, its text interface, the canvas at the point of the text and the
    /// focus. \returns the answers hold together (true, when nobody types).
    static bool askTyped(const ToolPagesLifetimeRun& run, const Node& textNode)
    {
        QAccessibleInterface* canvas = canvasInterface(run);
        QAccessibleInterface* child = childOf(run, textNode);
        Client::readChild(child);
        if (!canvas || !child)
        {
            return !isLive(run) || !view(run)->getContentScene()->isTyping();
        }

        const QPoint center = child->rect().center();
        canvas->childAt(center.x(), center.y());
        canvas->focusChild();
        child->state();
        QAccessibleTextInterface* text = child->textInterface();
        if (!text)
        {
            return false;
        }
        int start = 0;
        int end = 0;
        const int count = text->characterCount();
        const int caret = text->cursorPosition();
        text->selection(0, &start, &end);
        text->characterRect(qMax(0, caret - 1));
        const bool isRange = text->selectionCount() == 1;
        return caret >= 0 && caret <= count && text->text(0, count).size() == count && (isRange ? (0 <= start && start <= end && end <= count) : (start == 0 && end == 0));
    }

    /// Typing in the text: the client asks after every key, before the turn and after it
    static bool typeAndAsk(ToolPagesLifetimeRun& run)
    {
        const Client client;
        readCanvas(run);
        const Node textNode = find(run, Kind::TextObject);
        pdf::PDFAppEditContentContext* current = context(run);
        if (!current || !textNode.isValid())
        {
            return !isLive(run);
        }
        current->getSelection()->setNode(textNode);
        if (pdf::PDFAppEditContentView* canvas = view(run))
        {
            canvas->setFocus();
        }
        current = context(run);
        if (current)
        {
            current->getToolController()->activateEditorTool(textNode);
        }
        Steps::settle();
        bool isOk = !isLive(run) || view(run)->getContentScene()->isTyping();

        const std::vector<std::pair<int, Qt::KeyboardModifiers>> keys = { { Qt::Key_A, Qt::NoModifier }, { Qt::Key_B, Qt::NoModifier }, { Qt::Key_Left, Qt::NoModifier },
                                                                          { Qt::Key_Left, Qt::ShiftModifier }, { Qt::Key_Backspace, Qt::NoModifier }, { Qt::Key_Home, Qt::NoModifier },
                                                                          { Qt::Key_Right, Qt::ShiftModifier }, { Qt::Key_End, Qt::NoModifier }, { Qt::Key_Return, Qt::NoModifier },
                                                                          { Qt::Key_A, Qt::NoModifier }, { Qt::Key_Home, Qt::NoModifier }, { Qt::Key_A, Qt::ControlModifier } };
        for (const auto& key : keys)
        {
            Steps::key(view(run), key.first, key.second);
            isOk = askTyped(run, textNode) && isOk;
            Steps::settle();
            isOk = askTyped(run, textNode) && isOk;
        }
        if (isLive(run) && view(run)->getContentScene()->isTyping())
        {
            // Two glyphs typed, one removed, a line break and one glyph more, the whole text selected: the text interface
            // gives the text of the model with the line end and the selected range
            QAccessibleInterface* child = childOf(run, textNode);
            QAccessibleTextInterface* text = child ? child->textInterface() : nullptr;
            isOk = isOk && text && text->characterCount() >= 5 && text->text(0, text->characterCount()).contains(QLatin1Char('\n')) && text->selectionCount() == 1;
        }
        return isOk;
    }

    /// A mouse event at a point of the page on the viewport of the canvas (nothing, when the view is gone)
    static void sendMouse(const ToolPagesLifetimeRun& run, QEvent::Type type, const QPointF& pagePoint, Qt::MouseButton button, Qt::MouseButtons buttons)
    {
        pdf::PDFAppEditContentView* canvas = view(run);
        if (!canvas)
        {
            return;
        }
        QWidget* viewport = canvas->viewport();
        const QPoint position = canvas->mapFromScene(pagePoint);
        QMouseEvent event(type, QPointF(position), viewport->mapToGlobal(QPointF(position)), button, buttons, Qt::NoModifier);
        QApplication::sendEvent(viewport, &event);
    }

    /// Typing ends; a drag of the rectangle by the tool Select: the client asks between the press, the moves and the
    /// release
    static bool dragAndAsk(ToolPagesLifetimeRun& run)
    {
        const Client client;
        Steps::key(view(run), Qt::Key_Escape);
        Steps::settle();
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->getToolController()->activateSelectTool();
        }
        Steps::settle();
        const std::vector<Kept> kept = readCanvas(run);

        const QPointF from(30, 30);
        const QPointF to(60, 50);
        sendMouse(run, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        readCanvas(run);
        for (int i = 1; i <= 4; ++i)
        {
            sendMouse(run, QEvent::MouseMove, from + (to - from) * i / 4.0, Qt::NoButton, Qt::LeftButton);
            readCanvas(run);
        }
        sendMouse(run, QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
        readCanvas(run);
        Steps::settle();
        readCanvas(run);
        // A move changes no identity: the same interfaces
        return checkKept(run, kept);
    }

    /// A copy of the text is made by a command and typed in, its child is kept; an undo deletes the text object the
    /// user types in (a new text of the tool Text needs a font of the system, which the test machines do not have)
    static bool undoTypedWhileKept(ToolPagesLifetimeRun& run)
    {
        const Client client;
        const Node textNode = find(run, Kind::TextObject);
        pdf::PDFAppEditContentContext* current = context(run);
        pdf::PDFContentContainerPointer container = current ? current->getContainer() : nullptr;
        if (!container || !textNode.isValid())
        {
            return !isLive(run);
        }
        current->execute(pdf::PDFContentCommandFactory::createCopy({ textNode }, Node{ container->getKey(), container->getRoot()->getId() }, -1, QTransform::fromTranslate(0.0, 40.0)));
        Steps::settle();

        // The copy is the last text object of the page
        current = context(run);
        container = current ? current->getContainer() : nullptr;
        const std::vector<Node> texts = container ? D::findNodeReferences(container, Kind::TextObject) : std::vector<Node>();
        const Node created = texts.size() >= 2 ? texts.back() : Node();
        if (!created.isValid() || created == textNode)
        {
            return !isLive(run);
        }
        current->getSelection()->setNode(created);
        current = context(run);
        if (current)
        {
            current->getToolController()->activateEditorTool(created);
        }
        Steps::settle();
        const Kept kept = keep(childOf(run, created));
        const pdf::PDFAppEditContentView* canvas = view(run);
        if (!kept.id || !canvas || !canvas->getContentScene()->isTyping())
        {
            // The run without a victim must type in the copy
            return !isLive(run);
        }
        bool isOk = askTyped(run, created);

        // The undo of the copy: the object is gone while the user types in it and its interface is kept
        current = context(run);
        if (current && current->getSession())
        {
            current->getSession()->undo();
        }
        current = context(run);
        container = current ? current->getContainer() : nullptr;
        const bool isGone = container && !container->getNode(created.node);
        if (isLive(run) && !isGone)
        {
            return false;
        }
        if (isGone)
        {
            isOk = checkInvalid(run, { kept }) && isOk;
            readCanvas(run);
            Steps::settle();
            isOk = isOk && checkGone(run, { kept });
        }

        Steps::key(view(run), Qt::Key_Escape);
        Steps::settle();
        if (pdf::PDFAppEditContentContext* last = context(run))
        {
            last->getToolController()->activateSelectTool();
        }
        Steps::settle();
        readCanvas(run);
        return isOk;
    }
};

/// The scenario contentaccessibility
class ContentAccessibilityLifetimeScenarios
{
public:
    ContentAccessibilityLifetimeScenarios() = delete;

    /// Stage E6.5: the scenarios contentaccessibleobjects*
    static void addAccessibleObjects(std::vector<ToolPagesLifetimeScenario>* scenarios)
    {
        using H = ContentAccessibleObjectsLifetimeHelper;
        using Steps = ToolPagesLifetimeSteps;

        ToolPagesLifetimeScenario objects;
        objects.name = QStringLiteral("contentaccessibleobjects");
        objects.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        objects.openDocument = &H::openDocument;
        objects.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::readAll);
            steps->push_back(&H::deleteAndUndo);
            steps->push_back(&H::inactiveTurnDeletes);
            steps->push_back(&H::enterAndLeaveForm);
            steps->push_back(&H::previewOnOff);
            steps->push_back(&H::changePage);
            steps->push_back(&H::reloadWithIds);
            // Stage E6.5, the fixes of RX1-6 and E5: reactions of the client inside of the turn, a complex page
            steps->push_back(&H::requestAtEvent);
            steps->push_back(&H::reloadAtEvent);
            steps->push_back(&H::complexPageReads);
            steps->push_back(&H::closeAtSelectionAdd);
            steps->push_back(&H::closeAtDescription);
            steps->push_back(&H::closeAtAnnouncement);
            // The tool closed with the interfaces registered
            steps->push_back(&H::cancelWithInterfaces);
            steps->push_back(&H::readAll);
        };
        scenarios->push_back(objects);

        ToolPagesLifetimeScenario requests;
        requests.name = QStringLiteral("contentaccessibleobjectsrequests");
        requests.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        requests.openDocument = &H::openDocument;
        requests.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::selectionRequests);
            steps->push_back(&H::actionRequests);
            // The tool canceled by a slot inside of the turn of the requests
            steps->push_back(&H::cancelInsideTurn);
            // The tool canceled before the turn of the requests
            steps->push_back(&H::requestThenCancel);
            steps->push_back(&H::selectionRequests);
        };
        scenarios->push_back(requests);

        ToolPagesLifetimeScenario typing;
        typing.name = QStringLiteral("contentaccessibleobjectstyping");
        typing.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        typing.openDocument = &H::openDocument;
        typing.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::typeAndAsk);
            steps->push_back(&H::dragAndAsk);
            steps->push_back(&H::undoTypedWhileKept);
            // The tool closed while a child of a typed text may be kept
            steps->push_back(&H::typeAndAsk);
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
        };
        scenarios->push_back(typing);
    }

    static void add(std::vector<ToolPagesLifetimeScenario>* scenarios)
    {
        using H = ContentAccessibilityLifetimeHelper;
        using Steps = ToolPagesLifetimeSteps;

        ToolPagesLifetimeScenario accessibility;
        accessibility.name = QStringLiteral("contentaccessibility");
        accessibility.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        accessibility.openDocument = &H::openDocument;
        accessibility.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::queueAnnouncement);
            steps->push_back(&H::typeAndAskCaret);
            // The tool closed while typing (the input method was asked)
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::rebuildCardWithFocus);
            steps->push_back(&H::regionsWhileHiding);
            steps->push_back(&H::noticeAndPreview);
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
        };
        scenarios->push_back(accessibility);

        addAccessibleObjects(scenarios);
    }
};

void ToolPagesLifetimePackages::registerContentAccessibilityScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    ContentAccessibilityLifetimeScenarios::add(scenarios);
}
