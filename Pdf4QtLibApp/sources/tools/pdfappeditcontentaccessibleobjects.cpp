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

#include "pdfappeditcontentaccessibleobjects.h"

#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentitems.h"
#include "pdfappeditcontentpanels_objects.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttextedit.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontentview.h"
#include "pdfdeferreddeletion.h"

#include "pdfcontenteditsession.h"
#include "pdfcontenttext.h"

#include <QAbstractScrollArea>
#include <QCoreApplication>
#include <QKeyEvent>
#include <QKeySequence>
#include <QPolygonF>
#include <QScrollBar>
#include <QTransform>
#include <QWindow>
#include <QtGui/qtguiglobal.h>

#if QT_CONFIG(accessibility)
#include <QAccessible>
#include <QAccessibleWidget>
#endif

#include <algorithm>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace pdf
{

// The accessible objects of the canvas (the contract of the header; the numbers in the comments are its items). The
// holder keeps the list, the table identity -> interface, the requests of the clients and what the events told; the
// two interfaces - of the canvas and of one object - only read through it. Bounds: the list is one walk of the
// scene (each node once) or the first MAXIMUM_COMPLEX_CHILDREN selected objects; the requests of one turn are at most
// MAXIMUM_REQUESTS; the single events of one turn at most MAXIMUM_SINGLE_EVENTS of a kind; the text of a text object
// is cut to MAXIMUM_TEXT_LENGTH code units.

#if QT_CONFIG(accessibility)

/// The identity of a child (2.1): the generation of the canvas and the node
class PDFAppEditContentAccessibleIdentity
{
public:
    quint32 generation = 0;
    PDFContentNodeReference node;

    bool isValid() const { return generation != 0 && node.isValid(); }
    auto operator<=>(const PDFAppEditContentAccessibleIdentity&) const = default;
};

/// A request of a client, which waits for its turn (5)
class PDFAppEditContentAccessibleRequest
{
public:
    enum class Kind
    {
        Clear,
        SelectAll,
        Select,
        Unselect,
        Press,
        SetFocus,
        ShowMenu,
        Scroll
    };

    Kind kind = Kind::Clear;
    PDFContentNodeReference node;   ///< The object of the request (not valid for Clear and SelectAll)
    quint32 generation = 0;         ///< The generation of the canvas at the recording (5.3)

    bool hasNode() const { return kind != Kind::Clear && kind != Kind::SelectAll; }
    bool isAction() const { return kind == Kind::Press || kind == Kind::SetFocus || kind == Kind::ShowMenu; }
};

/// The state of the holder, which the header does not show: the list with its key, the table of the interfaces, the
/// requests, the flags of the signals and what the events told. Its functions are the whole logic of the holder; the
/// interfaces call them. Not a QObject; owned by the holder, which outlives every call into it.
class PDFAppEditContentAccessibleObjectsData
{
public:
    using Identity = PDFAppEditContentAccessibleIdentity;
    using Request = PDFAppEditContentAccessibleRequest;

    /// The key of the list (1.5)
    struct ListKey
    {
        quint32 generation = 0;
        PDFContentNodeReference editedRoot;
        quint64 version = 0;
        bool isClippingPathShown = false;
        bool isComplexPage = false;
        quint64 selectionRevision = 0;      ///< Of a complex page only

        bool operator==(const ListKey&) const = default;
    };

    /// An interface of a child and what it told
    struct Record
    {
        QAccessible::Id id = 0;
        std::optional<QString> toldName;
        std::optional<QString> toldDescription;
        std::optional<bool> toldLocked;
    };

    /// The texts of the text objects asked last kept at most (3.9, 8.1): a client, which alternates between a few
    /// objects, does not build their texts again
    static constexpr size_t MAXIMUM_TEXT_CACHES = 4;

    /// The text of a text object asked lately (3.9)
    struct TextCache
    {
        Identity identity;
        quint64 version = 0;
        QString text;                   ///< THE TEXT
        std::vector<size_t> items;      ///< The item of each code unit of the text
        PDFContentTextModel model;
    };

    /// What the events of typing told (6.8)
    struct TypedState
    {
        Identity identity;
        QString text;
        int caret = 0;
        int selectionStart = -1;        ///< -1: no selected characters
        int selectionEnd = -1;
    };

    explicit PDFAppEditContentAccessibleObjectsData(PDFAppEditContentAccessibleObjects* holder) :
        m_holder(holder)
    {

    }

    // ---- The canvas

    /// The canvas is live (the head of the contract): the view exists and is not retired, the context exists, the
    /// destructor of the holder does not run
    bool isLive() const
    {
        return !m_holder->m_isDestroying && m_holder->m_view && m_holder->m_context && !PDFDeferredDeletion::isRetired(m_holder->m_view.data());
    }

    PDFAppEditContentView* getView() const { return m_holder->m_view.data(); }
    PDFAppEditContentContext* getContext() const { return m_holder->m_context.data(); }
    PDFAppEditContentScene* getScene() const { return m_holder->m_view ? m_holder->m_view->getContentScene() : nullptr; }
    PDFAppEditContentSelection* getSelection() const { return m_holder->m_context ? m_holder->m_context->getSelection() : nullptr; }
    quint32 getGeneration() const { return m_holder->m_generation; }
    Identity getIdentity(const PDFContentNodeReference& node) const { return Identity{ m_holder->m_generation, node }; }

    // ---- The list (1)

    ListKey getListKey() const
    {
        ListKey key;
        const PDFAppEditContentContext* context = getContext();
        const PDFAppEditContentScene* scene = getScene();
        const PDFContentContainerPointer container = context->getContainer();
        key.generation = getGeneration();
        key.editedRoot = context->getEditedRoot();
        key.version = container ? container->getVersion() : 0;
        key.isClippingPathShown = scene && scene->isClippingPathShown();
        key.isComplexPage = scene && scene->isComplexPage();
        key.selectionRevision = key.isComplexPage ? m_selectionRevision : 0;
        return key;
    }

    /// Who needs the list (6.4): a client, which is given it (it becomes the told list, when none is told), or the
    /// holder for its own work (the cleanup, the selection events, the focus event, the candidates, the requests) - a
    /// list the holder computes for itself is never told
    enum class Use
    {
        Client,
        Holder
    };

    /// The list of now (1.5): computed again only when its key differs or a signal said that it may have changed.
    /// Empty for a canvas, which is not live.
    const std::vector<PDFContentNodeReference>& getList(Use use)
    {
        static const std::vector<PDFContentNodeReference> s_empty;
        if (!isLive())
        {
            return s_empty;
        }

        const ListKey key = getListKey();
        if (!m_isListKnown || key != m_listKey)
        {
            buildList(key);
        }
        if (!m_isListTold && use == Use::Client)
        {
            // 6.4: the first list given to a client while none is told is the told one; later only an active turn
            // replaces it (a client, which reads between a change and its turn, refreshes the list of now and never
            // the told one)
            m_isListTold = true;
            m_toldListKey = m_listKey;
            m_toldList = m_list;
        }
        return m_list;
    }

    /// The list of the key is computed (one walk of the scene, or the selection of a complex page)
    void buildList(const ListKey& key)
    {
        ++m_holder->m_listBuildCount;
        m_isListKnown = true;
        m_listKey = key;
        m_list.clear();
        m_listIndex.clear();

        const PDFAppEditContentScene* scene = getScene();
        if (scene && key.isComplexPage)
        {
            // 1.4: the selected objects in the order of their selection, the first MAXIMUM_COMPLEX_CHILDREN; the page
            // is not walked
            for (const PDFContentNodeReference& node : getSelection()->getNodes())
            {
                if (int(m_list.size()) >= PDFAppEditContentAccessibleObjects::MAXIMUM_COMPLEX_CHILDREN)
                {
                    break;
                }
                if (scene->isObjectLeaf(node))
                {
                    m_list.push_back(node);
                }
            }
        }
        else if (scene)
        {
            m_list = scene->getObjectLeaves();
        }

        for (size_t i = 0; i < m_list.size(); ++i)
        {
            m_listIndex.emplace(m_list[i], int(i));
        }
    }

    /// The index of the node in the list of now; -1 = it is no child
    int getIndex(const PDFContentNodeReference& node, Use use)
    {
        getList(use);
        if (!isLive())
        {
            return -1;
        }
        const auto it = m_listIndex.find(node);
        return it != m_listIndex.cend() ? it->second : -1;
    }

    /// 7.4: the identity is valid now
    bool isValid(const Identity& identity, Use use)
    {
        return isLive() && identity.generation == getGeneration() && getIndex(identity.node, use) >= 0;
    }

    /// 4.6: the selected children in the order of the list - kept with the key of the list, its computation and the
    /// number of the changes of the selection (a client, which reads them one by one, computes them once)
    const std::vector<PDFContentNodeReference>& getSelectedChildren()
    {
        static const std::vector<PDFContentNodeReference> s_empty;
        getList(Use::Client);
        if (!isLive())
        {
            return s_empty;
        }

        if (m_isSelectedKnown && m_selectedListKey == m_listKey && m_selectedListBuild == m_holder->m_listBuildCount && m_selectedRevision == m_selectionRevision)
        {
            return m_selected;
        }

        ++m_holder->m_selectedListBuildCount;
        std::vector<std::pair<int, PDFContentNodeReference>> indexed;
        for (const PDFContentNodeReference& node : getSelection()->getNodes())
        {
            const auto it = m_listIndex.find(node);
            if (it != m_listIndex.cend())
            {
                indexed.emplace_back(it->second, node);
            }
        }
        std::sort(indexed.begin(), indexed.end());
        m_selected.clear();
        m_selected.reserve(indexed.size());
        for (const auto& item : indexed)
        {
            m_selected.push_back(item.second);
        }
        m_isSelectedKnown = true;
        m_selectedListKey = m_listKey;
        m_selectedListBuild = m_holder->m_listBuildCount;
        m_selectedRevision = m_selectionRevision;
        return m_selected;
    }

    // ---- The interfaces of the children (7)

    /// The interface of an object of the list; created and registered at the first call (7.1). Defined below the
    /// class of the interface.
    QAccessibleInterface* getChild(const PDFContentNodeReference& node);

    int getLiveInterfaceCount() const { return int(m_records.size()); }

    /// 7.3, the end of a turn: the interfaces, whose identities are not valid, are deleted. The list is asked once and
    /// each record is tested against it; the walk is left out, when the list, its key and the interfaces are those of
    /// the last cleanup (nothing can have died). Qt tells the deletion of each interface to the assistive technology
    /// (QAccessible::ObjectDestroyed, synchronously); its handler may ask the canvas again and may delete the view:
    /// the table is changed first, nothing of this object is touched afterwards.
    void deleteDeadInterfaces()
    {
        if (m_records.empty())
        {
            return;
        }

        getList(Use::Holder);
        const bool isLiveNow = isLive();
        if (isLiveNow && m_isCleanupKnown && m_cleanupListKey == m_listKey && m_cleanupListBuild == m_holder->m_listBuildCount &&
            m_cleanupCreatedCount == m_holder->m_createdInterfaceCount)
        {
            return;
        }

        ++m_holder->m_cleanupWalkCount;
        const quint32 generation = getGeneration();
        std::vector<QAccessible::Id> dead;
        for (auto it = m_records.begin(); it != m_records.end();)
        {
            if (!isLiveNow || it->first.generation != generation || m_listIndex.find(it->first.node) == m_listIndex.cend())
            {
                dead.push_back(it->second.id);
                it = m_records.erase(it);
            }
            else
            {
                ++it;
            }
        }
        m_isCleanupKnown = isLiveNow;
        m_cleanupListKey = m_listKey;
        m_cleanupListBuild = m_holder->m_listBuildCount;
        m_cleanupCreatedCount = m_holder->m_createdInterfaceCount;
        deleteInterfaces(dead);
    }

    /// The destructor of the holder: every interface goes
    void deleteAllInterfaces()
    {
        std::vector<QAccessible::Id> dead;
        dead.reserve(m_records.size());
        for (const auto& record : m_records)
        {
            dead.push_back(record.second.id);
        }
        m_records.clear();
        deleteInterfaces(dead);
    }

    static void deleteInterfaces(const std::vector<QAccessible::Id>& ids)
    {
        for (const QAccessible::Id id : ids)
        {
            QAccessible::deleteAccessibleInterface(id);
        }
    }

    // ---- One object (3); the node is a valid child

    PDFContentNodePointer getNode(const PDFContentNodeReference& node) const
    {
        const PDFContentEditSession* session = getContext()->getSession();
        const PDFContentContainerPointer container = session ? session->getContainer(node.container) : PDFContentContainerPointer();
        return container ? container->getNode(node.node) : PDFContentNodePointer();
    }

    bool isTextObject(const PDFContentNodeReference& node) const
    {
        const PDFContentNodePointer target = getNode(node);
        return target && target->getKind() == PDFContentNodeKind::TextObject;
    }

    bool isLocked(const PDFContentNodeReference& node) const
    {
        const PDFAppEditContentScene* scene = getScene();
        return scene && scene->getLockingNode(node).isValid();
    }

    /// 3.5: a polygon of the default space of the page on the screen - the edges of its bounding rectangle rounded to
    /// the nearest pixel, at least one pixel wide and high. The coordinates are bounded before they are rounded (a
    /// coordinate of 10^12 of a hostile document does not overflow an int).
    QRect getScreenRectangle(const QPolygonF& pagePolygon) const
    {
        constexpr qreal LIMIT = 1.0e9;
        const PDFAppEditContentView* view = getView();
        const QRectF mapped = view->viewportTransform().map(pagePolygon).boundingRect();
        const int left = qRound(qBound(-LIMIT, mapped.left(), LIMIT));
        const int top = qRound(qBound(-LIMIT, mapped.top(), LIMIT));
        const int right = qRound(qBound(-LIMIT, mapped.right(), LIMIT));
        const int bottom = qRound(qBound(-LIMIT, mapped.bottom(), LIMIT));
        const QPoint origin = view->viewport()->mapToGlobal(QPoint(0, 0));
        return QRect(left + origin.x(), top + origin.y(), qMax(1, right - left), qMax(1, bottom - top));
    }

    QRect getObjectRectangle(const PDFContentNodeReference& node) const
    {
        const QRectF box = PDFAppEditContentGeometryHelper::getPageBoundingBox(getContext(), node);
        return box.isNull() ? QRect() : getScreenRectangle(QPolygonF(box));
    }

    /// The rectangle of the viewport on the screen
    QRect getViewportRectangle() const
    {
        const QWidget* viewport = getView()->viewport();
        return QRect(viewport->mapToGlobal(QPoint(0, 0)), viewport->size());
    }

    /// 3.9: THE TEXT of a text object with the item of each of its code units; nullptr for a node, which is no text
    /// object of a loaded container. The texts of the last MAXIMUM_TEXT_CACHES identities are kept, each for the
    /// version of its container (the one asked last first). The pointer is valid until the next call.
    const TextCache* getText(const PDFContentNodeReference& node)
    {
        const PDFContentEditSession* session = getContext()->getSession();
        const PDFContentContainerPointer container = session ? session->getContainer(node.container) : PDFContentContainerPointer();
        if (!container)
        {
            return nullptr;
        }

        const Identity identity = getIdentity(node);
        for (auto it = m_textCaches.begin(); it != m_textCaches.end(); ++it)
        {
            if ((*it)->identity == identity && (*it)->version == container->getVersion())
            {
                std::rotate(m_textCaches.begin(), it, std::next(it));
                return m_textCaches.front().get();
            }
        }

        // The model is built from the container always - also while the user types: the model of the text editor is
        // not of the version of the container after a change of another node (the editor ends typing from the event
        // loop then), and the text is kept under that version (3.9, 8.1)
        PDFContentTextModel model = PDFContentTextModel::create(*container, node.node);
        if (!model.isValid())
        {
            return nullptr;
        }
        ++m_holder->m_textBuildCount;

        std::unique_ptr<TextCache> cache = std::make_unique<TextCache>();
        cache->identity = identity;
        cache->version = container->getVersion();
        cache->text = model.getText();
        cache->items = model.getTextItems();
        cache->model = std::move(model);

        // The bound of the text: MAXIMUM_TEXT_LENGTH code units, one less when the cut would split a surrogate pair
        qsizetype length = qMin(cache->text.size(), qsizetype(cache->items.size()));
        if (length > PDFAppEditContentAccessibleObjects::MAXIMUM_TEXT_LENGTH)
        {
            length = PDFAppEditContentAccessibleObjects::MAXIMUM_TEXT_LENGTH;
            if (cache->text.at(length - 1).isHighSurrogate())
            {
                --length;
            }
        }
        cache->text.truncate(length);
        cache->items.resize(size_t(length));

        // The kept text and items have the size of the bound, not the capacity of the whole text (8.1: the whole text
        // model of the object is kept with them - the core cannot build a model up to a bound)
        cache->text.squeeze();
        cache->items.shrink_to_fit();
        if (m_textCaches.size() >= MAXIMUM_TEXT_CACHES)
        {
            m_textCaches.pop_back();
        }
        m_textCaches.insert(m_textCaches.begin(), std::move(cache));
        return m_textCaches.front().get();
    }

    /// The offset of a position of the text model (a caret) in THE TEXT (3.9, cursorPosition)
    static int getOffset(const TextCache& cache, size_t position, bool isLineStart)
    {
        qsizetype offset = std::lower_bound(cache.items.cbegin(), cache.items.cend(), position) - cache.items.cbegin();
        if (isLineStart && offset < cache.text.size() && cache.text.at(offset) == QChar(u'\n'))
        {
            ++offset;
        }
        return int(offset);
    }

    /// The text editor, while the user types in the node; nullptr otherwise
    const PDFAppEditContentTextEditor* getTypingEditor(const PDFContentNodeReference& node) const
    {
        const PDFAppEditContentScene* scene = getScene();
        if (!scene || !scene->isTyping() || scene->getTypingNode() != node)
        {
            return nullptr;
        }
        const PDFAppEditContentTextEditor* editor = PDFAppEditContentTextEditor::get(getContext());
        return editor && editor->isTyping() && editor->getTextNode() == node ? editor : nullptr;
    }

    /// The typing state of the node as the text interface gives it; false = nobody types in it or it has no text
    bool getTypedState(const PDFContentNodeReference& node, TypedState* state)
    {
        const PDFAppEditContentTextEditor* editor = getTypingEditor(node);
        const TextCache* cache = editor ? getText(node) : nullptr;
        if (!cache)
        {
            return false;
        }

        state->identity = getIdentity(node);
        state->text = cache->text;
        state->caret = getOffset(*cache, editor->getCaret(), editor->isCaretAtLineStart());
        state->selectionStart = -1;
        state->selectionEnd = -1;
        if (editor->hasSelection())
        {
            // A range, which begins at the start of a line, begins behind the line end; it ends in front of one
            state->selectionStart = getOffset(*cache, qMin(editor->getCaret(), editor->getAnchor()), true);
            state->selectionEnd = qMax(state->selectionStart, getOffset(*cache, qMax(editor->getCaret(), editor->getAnchor()), false));
        }
        return true;
    }

    /// What an interface gave (6.7): remembered for the events
    void tellName(const Identity& identity, const QString& name)
    {
        const auto it = m_records.find(identity);
        if (it != m_records.end())
        {
            it->second.toldName = name;
        }
    }

    void tellDescription(const Identity& identity, const QString& description)
    {
        const auto it = m_records.find(identity);
        if (it != m_records.end())
        {
            it->second.toldDescription = description;
        }
    }

    void tellLocked(const Identity& identity, bool isLocked)
    {
        const auto it = m_records.find(identity);
        if (it != m_records.end())
        {
            it->second.toldLocked = isLocked;
        }
    }

    // ---- The requests (5)

    int getPendingRequestCount() const { return int(m_requests.size()); }

    /// Records a request, which passed the checks of 5.2 but the bound. \returns false, when MAXIMUM_REQUESTS wait
    bool recordRequest(Request::Kind kind, const PDFContentNodeReference& node)
    {
        if (int(m_requests.size()) >= PDFAppEditContentAccessibleObjects::MAXIMUM_REQUESTS)
        {
            // 5.2: a clear() refused by the bound begins a pair, whose clear is not in the queue - the pair a clear
            // recorded before it opened is closed, so that clear stays
            if (kind == Request::Kind::Clear)
            {
                m_isClearPairOpen = false;
            }
            return false;
        }

        m_requests.push_back(Request{ kind, node, getGeneration() });

        // 5.2: a recorded clear() opens the pair of Select of UI Automation; any other recording closes it
        m_isClearPairOpen = kind == Request::Kind::Clear;
        if (!m_isRequestsQueued)
        {
            // The holder is the context object of the queued call: a view deleted meanwhile drops it
            m_isRequestsQueued = true;
            QMetaObject::invokeMethod(m_holder, &PDFAppEditContentAccessibleObjects::onRequestsQueued, Qt::QueuedConnection);
        }
        return true;
    }

    /// 5.2: select of a child of this canvas was refused - the Clear of the pair is taken back (Select of UI
    /// Automation is clear() and select(child) in one call of the bridge; the pair must not empty the selection of
    /// the user). Only while the pair is open: the last recorded request is a Clear, which clear() recorded, nothing
    /// was recorded after it and no turn has taken the queue. A clear() refused by the bound closes the pair (its own
    /// clear is not in the queue), so a Clear recorded before it (a ClearSelection of AT-SPI) stays.
    void takeBackClear()
    {
        if (m_isClearPairOpen && !m_requests.empty() && m_requests.back().kind == Request::Kind::Clear)
        {
            m_requests.pop_back();
        }
        m_isClearPairOpen = false;
    }

    void dropRequests()
    {
        m_requests.clear();
        m_isClearPairOpen = false;
    }

    /// 5.3: the working copy of the selection is written, when it differs. \returns the canvas is still live
    bool commitSelection(const std::vector<PDFContentNodeReference>& nodes, const QPointer<PDFAppEditContentAccessibleObjects>& guard)
    {
        PDFAppEditContentSelection* selection = getSelection();
        if (selection && selection->getNodes() != nodes)
        {
            // The slots of the change may close the tool
            selection->setNodes(nodes);
        }
        return guard && isLive();
    }

    /// 3.7: one action of a child, each step guarded (5.5). \returns the canvas is still live
    bool runAction(const Request& request, const QPointer<PDFAppEditContentAccessibleObjects>& guard)
    {
        PDFAppEditContentContext* context = getContext();
        PDFAppEditContentSelection* selection = getSelection();
        PDFAppEditContentToolController* controller = context->getToolController();

        if (request.kind == Request::Kind::Press && controller && controller->getActiveToolId() != QLatin1String(PDFAppEditContentToolIds::SELECT))
        {
            // Enter of the tool Select
            controller->activateSelectTool();
            if (!guard || !isLive())
            {
                return false;
            }
        }

        if ((request.kind == Request::Kind::ShowMenu || request.kind == Request::Kind::SetFocus) && selection->contains(request.node))
        {
            // 3.7: an object of the selection - the selection stays; setFocusAction makes the object the key object
            // (what a click on an object of a multiple selection does)
            if (request.kind == Request::Kind::SetFocus)
            {
                selection->setKeyNode(request.node);
                if (!guard || !isLive())
                {
                    return false;
                }
            }
        }
        else
        {
            selection->setNode(request.node);
            if (!guard || !isLive())
            {
                return false;
            }
        }

        getView()->setFocus(Qt::OtherFocusReason);
        if (!guard || !isLive())
        {
            return false;
        }

        if (request.kind == Request::Kind::Press)
        {
            QKeyEvent key(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            if (PDFAppEditContentToolController* current = getContext()->getToolController())
            {
                current->keyPress(&key);
            }
        }
        else if (request.kind == Request::Kind::ShowMenu)
        {
            // At the middle of the visible part of the object; at the middle of the viewport, when none is visible
            const QRect viewport = getViewportRectangle();
            const QRect visible = getObjectRectangle(request.node).intersected(viewport);
            const QPoint point = visible.isEmpty() ? viewport.center() : visible.center();
            getContext()->requestContextMenu(QString::fromLatin1(PDFAppEditContentMenuIds::CONTEXT), point);
        }
        return guard && isLive();
    }

    /// 5.3 - 5.5: the queued call of the requests
    void applyRequests()
    {
        m_isRequestsQueued = false;
        m_isClearPairOpen = false;
        std::vector<Request> requests;
        requests.swap(m_requests);
        if (requests.empty() || !isLive())
        {
            return;
        }

        const QPointer<PDFAppEditContentAccessibleObjects> guard(m_holder);
        const quint32 generation = getGeneration();
        std::vector<PDFContentNodeReference> nodes = getSelection()->getNodes();
        for (const Request& request : requests)
        {
            // 5.3: a request recorded for another generation (an older session) names a node of another version
            if (request.generation != generation)
            {
                continue;
            }

            // 5.4: what is skipped at its turn
            if (request.kind != Request::Kind::Scroll && !getContext()->isEditingAllowed())
            {
                continue;
            }
            if (request.hasNode() && getIndex(request.node, Use::Holder) < 0)
            {
                continue;
            }
            if ((request.kind == Request::Kind::Select || request.isAction()) && isLocked(request.node))
            {
                continue;
            }

            switch (request.kind)
            {
                case Request::Kind::Clear:
                    nodes.clear();
                    break;

                case Request::Kind::SelectAll:
                    nodes = getScene() ? getScene()->getSelectableLeaves() : std::vector<PDFContentNodeReference>();
                    break;

                case Request::Kind::Select:
                    if (std::find(nodes.cbegin(), nodes.cend(), request.node) == nodes.cend())
                    {
                        nodes.push_back(request.node);
                    }
                    break;

                case Request::Kind::Unselect:
                    nodes.erase(std::remove(nodes.begin(), nodes.end(), request.node), nodes.end());
                    break;

                case Request::Kind::Press:
                case Request::Kind::SetFocus:
                case Request::Kind::ShowMenu:
                    // The selection first, then the action; the rest is dropped, when a slot closed the tool or
                    // replaced the session (a slot of the change of the selection may do it before the action)
                    if (!commitSelection(nodes, guard) || getGeneration() != generation || !runAction(request, guard) || getGeneration() != generation)
                    {
                        return;
                    }
                    nodes = getSelection()->getNodes();
                    break;

                case Request::Kind::Scroll:
                {
                    // The selection is not touched (the working copy waits for the next action or for the end)
                    const QRectF box = PDFAppEditContentGeometryHelper::getPageBoundingBox(getContext(), request.node);
                    if (!box.isNull())
                    {
                        // The view emits viewChanged: guarded as an action
                        getView()->ensureVisible(box);
                        if (!guard || !isLive() || getGeneration() != generation)
                        {
                            return;
                        }
                    }
                    break;
                }
            }
        }
        commitSelection(nodes, guard);
    }

    // ---- The signals (6.1): flags only

    /// The list may have changed: the turn compares it (6.4) and deletes the dead interfaces (7.3). The turn is
    /// queued only with a client, with an interface to delete, or when the complex page began or ended (4.2).
    void noteListSourceChanged()
    {
        // 1.5: the list of now is forgotten (a flag; the next read computes it again). The scene synchronizes in its
        // slots of the same signals, which run before this one; a list read inside of an earlier slot of the emission
        // was computed from the scene before its synchronization and stored under the key of now. The told list stays;
        // when it is that list (told under the key of now), the key cannot tell the next turn that it is stale: the
        // turn compares the lists themselves then (6.4)
        if (m_isListTold && m_isListKnown && m_toldListKey == m_listKey)
        {
            m_isToldListSuspect = true;
        }
        m_isListKnown = false;

        const PDFAppEditContentScene* scene = getScene();
        const bool isComplexPage = scene && scene->isComplexPage();
        const bool isComplexPageChanged = isComplexPage != m_wasComplexPage;
        m_wasComplexPage = isComplexPage;
        if (isComplexPageChanged || !m_records.empty() || QAccessible::isActive())
        {
            requestTurn();
        }
    }

    /// The candidates of the names are collected: a client is there, an interface exists and the bound was not passed
    bool isCandidateWanted() const
    {
        return !m_isCandidatesOverflow && !m_records.empty() && QAccessible::isActive();
    }

    /// A node, whose name or state may have changed (6.7): a candidate of the next turn. More than
    /// MAXIMUM_SINGLE_EVENTS of them are none.
    void noteCandidate(const PDFContentNodeReference& node)
    {
        if (!isCandidateWanted())
        {
            return;
        }
        if (!node.isValid() || int(m_candidates.size()) >= PDFAppEditContentAccessibleObjects::MAXIMUM_SINGLE_EVENTS)
        {
            m_candidates.clear();
            m_isCandidatesOverflow = true;
            return;
        }
        if (std::find(m_candidates.cbegin(), m_candidates.cend(), node) == m_candidates.cend())
        {
            m_candidates.push_back(node);
        }
    }

    void noteSelectionChanged()
    {
        // The count of the changes is a part of the key of the list of a complex page (1.5) and of the selected
        // children (4.6): a read inside of an earlier slot of the emission is computed again at the next read. On a
        // complex page the list of now is forgotten too; on another page the selection is no source of the list.
        ++m_selectionRevision;
        const PDFAppEditContentScene* scene = getScene();
        if (scene && scene->isComplexPage())
        {
            m_isListKnown = false;
        }
    }

    void noteFocusArrived(bool hasFocus)
    {
        m_isFocusArrived = hasFocus;
    }

    /// 6.6: the child focusChild answers between a focus-in of the view and the next turn is the focus object - a
    /// bridge tells it to the client as the focused element (UI Automation asks focusChild at Qt's Focus event of the
    /// view, which Qt sends after the FocusIn of the widget). A read at another time (a client asks the window for its
    /// focus between Tab and the turn) notes nothing: the turn then tells the new key object by its Focus event.
    void noteFocusChild(const PDFContentNodeReference& node)
    {
        if (!m_isFocusArrived)
        {
            return;
        }
        m_focusObject = getIdentity(node);
    }

    void requestTurn()
    {
        if (PDFAppEditContentView* view = getView())
        {
            view->requestAccessibleTurn();
        }
    }

    // ---- The events of a turn (6)

    /// Sends an event; \returns the canvas is still live (a handler may delete the view)
    bool send(QAccessibleEvent* event, const QPointer<PDFAppEditContentAccessibleObjects>& guard)
    {
        QAccessible::updateAccessibility(event);
        return guard && isLive();
    }

    /// 6.2: the events of a turn but the announcement. \returns F1 was sent.
    bool sendEvents(bool isSelectionChanged)
    {
        std::vector<PDFContentNodeReference> candidates;
        candidates.swap(m_candidates);
        m_isCandidatesOverflow = false;
        const bool isFocusArrived = std::exchange(m_isFocusArrived, false);

        if (!isLive() || !QAccessible::isActive())
        {
            // 6.1, 6.3: nobody is told, what was told is forgotten; no list is computed here (the end of the turn
            // computes one only to delete the interfaces, which exist: deleteDeadInterfaces)
            m_toldSelection.clear();
            m_focusObject = Identity();
            m_typed.reset();
            m_isListTold = false;
            m_isToldListSuspect = false;
            m_toldList.clear();
            return false;
        }

        const QPointer<PDFAppEditContentAccessibleObjects> guard(m_holder);
        return sendListEvent(guard) &&
               (!isSelectionChanged || sendSelectionEvents(guard)) &&
               sendNameEvents(candidates, guard) &&
               sendTypingEvents(guard) &&
               sendFocusEvent(isFocusArrived, guard);
    }

    /// 6.4. \returns the canvas is still live
    bool sendListEvent(const QPointer<PDFAppEditContentAccessibleObjects>& guard)
    {
        // The told list against the list of now (not against the list computed last: a client may have read the new
        // list before this turn). Nothing for a list nobody was given; the key says cheaply that nothing changed -
        // unless the told list is suspect (told under the key of now and forgotten since: computed from a scene, which
        // had not synchronized yet), then the lists themselves are compared.
        if (!m_isListTold || (!m_isToldListSuspect && getListKey() == m_toldListKey))
        {
            return true;
        }

        // The comparison of an active turn replaces the told list (6.4)
        const std::vector<PDFContentNodeReference>& list = getList(Use::Holder);
        const bool isDifferent = m_toldListKey.generation != m_listKey.generation || m_toldList != list;
        m_isToldListSuspect = false;
        m_toldListKey = m_listKey;
        m_toldList = list;
        if (!isDifferent)
        {
            return true;
        }

        QAccessibleEvent event(getView(), QAccessible::ObjectReorder);
        return send(&event, guard);
    }

    /// 6.5. \returns the canvas is still live
    bool sendSelectionEvents(const QPointer<PDFAppEditContentAccessibleObjects>& guard)
    {
        // The selected children of now (sorted, for the differences)
        std::vector<PDFContentNodeReference> selected;
        for (const PDFContentNodeReference& node : getSelection()->getNodes())
        {
            if (getIndex(node, Use::Holder) >= 0)
            {
                selected.push_back(node);
            }
        }
        std::sort(selected.begin(), selected.end());

        std::vector<PDFContentNodeReference> added;
        std::vector<PDFContentNodeReference> removed;
        std::set_difference(selected.cbegin(), selected.cend(), m_toldSelection.cbegin(), m_toldSelection.cend(), std::back_inserter(added));
        for (const PDFContentNodeReference& node : m_toldSelection)
        {
            if (!std::binary_search(selected.cbegin(), selected.cend(), node) && getIndex(node, Use::Holder) >= 0)
            {
                removed.push_back(node);
            }
        }
        m_toldSelection = std::move(selected);

        if (added.empty() && removed.empty())
        {
            return true;
        }
        if (int(added.size() + removed.size()) > PDFAppEditContentAccessibleObjects::MAXIMUM_SINGLE_EVENTS)
        {
            QAccessibleEvent event(getView(), QAccessible::SelectionWithin);
            return send(&event, guard);
        }

        // In the order of the list: the removed ones, then the added ones
        sortByIndex(&removed);
        sortByIndex(&added);
        for (const PDFContentNodeReference& node : removed)
        {
            if (!sendChildEvent(node, QAccessible::SelectionRemove, guard))
            {
                return false;
            }
        }
        for (const PDFContentNodeReference& node : added)
        {
            if (!sendChildEvent(node, QAccessible::SelectionAdd, guard))
            {
                return false;
            }
        }
        return true;
    }

    /// The nodes in the order of the list (the nodes are children)
    void sortByIndex(std::vector<PDFContentNodeReference>* nodes)
    {
        std::vector<std::pair<int, PDFContentNodeReference>> indexed;
        indexed.reserve(nodes->size());
        for (const PDFContentNodeReference& node : *nodes)
        {
            indexed.emplace_back(getIndex(node, Use::Holder), node);
        }
        std::sort(indexed.begin(), indexed.end());
        nodes->clear();
        for (const auto& item : indexed)
        {
            nodes->push_back(item.second);
        }
    }

    /// An event of a child, which is in the list now (its interface is created). \returns the canvas is still live
    bool sendChildEvent(const PDFContentNodeReference& node, QAccessible::Event type, const QPointer<PDFAppEditContentAccessibleObjects>& guard)
    {
        if (getIndex(node, Use::Holder) < 0)
        {
            return true;
        }
        QAccessibleEvent event(getChild(node), type);
        return send(&event, guard);
    }

    /// 6.7. \returns the canvas is still live
    bool sendNameEvents(std::vector<PDFContentNodeReference> candidates, const QPointer<PDFAppEditContentAccessibleObjects>& guard)
    {
        const PDFContentNodeReference keyNode = getSelection()->getKeyNode();
        if (keyNode.isValid() && std::find(candidates.cbegin(), candidates.cend(), keyNode) == candidates.cend())
        {
            candidates.push_back(keyNode);
        }

        const PDFAppEditContentScene* scene = getScene();
        const PDFContentNodeReference typingNode = scene && scene->isTyping() ? scene->getTypingNode() : PDFContentNodeReference();
        for (const PDFContentNodeReference& node : candidates)
        {
            const Identity identity = getIdentity(node);
            if (m_records.find(identity) == m_records.cend() || !isValid(identity, Use::Holder))
            {
                continue;
            }

            // What changed against what the interface gave last; the record is written before an event is sent (a
            // handler may ask the canvas and change the table)
            const PDFAppEditContentObjectsModel::RowTexts texts = PDFAppEditContentObjectsModel::getRowTexts(getContext(), node);
            const bool isLockedNow = isLocked(node);
            Record& record = m_records[identity];
            const bool isNameChanged = node != typingNode && record.toldName && *record.toldName != texts.name;
            const bool isDescriptionChanged = record.toldDescription && *record.toldDescription != texts.description;
            const bool isLockChanged = record.toldLocked && *record.toldLocked != isLockedNow;
            if (isNameChanged)
            {
                record.toldName = texts.name;
            }
            if (isDescriptionChanged)
            {
                record.toldDescription = texts.description;
            }
            if (isLockChanged)
            {
                record.toldLocked = isLockedNow;
            }

            if (isNameChanged && !sendChildEvent(node, QAccessible::NameChanged, guard))
            {
                return false;
            }
            if (isDescriptionChanged && !sendChildEvent(node, QAccessible::DescriptionChanged, guard))
            {
                return false;
            }
            if (isLockChanged && getIndex(node, Use::Holder) >= 0)
            {
                QAccessible::State changed;
                changed.readOnly = true;
                changed.selectable = true;
                changed.focusable = true;
                QAccessibleStateChangeEvent event(getChild(node), changed);
                if (!send(&event, guard))
                {
                    return false;
                }
            }
        }
        return true;
    }

    /// 6.8. \returns the canvas is still live
    bool sendTypingEvents(const QPointer<PDFAppEditContentAccessibleObjects>& guard)
    {
        const PDFAppEditContentScene* scene = getScene();
        const PDFContentNodeReference node = scene && scene->isTyping() ? scene->getTypingNode() : PDFContentNodeReference();
        TypedState now;
        const bool isChild = node.isValid() && getIndex(node, Use::Holder) >= 0;
        const bool isTold = isChild && (m_records.find(getIdentity(node)) != m_records.cend() || getSelection()->getKeyNode() == node);
        if (!isTold || !getTypedState(node, &now))
        {
            m_typed.reset();
            return true;
        }

        if (!m_typed || m_typed->identity != now.identity)
        {
            // The first turn of typing in the object: the caret is told, the rest remembered
            m_typed = now;
            QAccessibleTextCursorEvent event(getChild(node), now.caret);
            return send(&event, guard);
        }

        const TypedState before = std::exchange(*m_typed, now);
        if (before.text != now.text)
        {
            // One insertion, removal or replacement between the common prefix and the common suffix
            const PDFAppEditContentAccessibleObjects::TextDifference difference = PDFAppEditContentAccessibleObjects::getTextDifference(before.text, now.text);
            if (difference.removed.isEmpty())
            {
                QAccessibleTextInsertEvent event(getChild(node), difference.position, difference.inserted);
                event.setCursorPosition(now.caret);
                if (!send(&event, guard))
                {
                    return false;
                }
            }
            else if (difference.inserted.isEmpty())
            {
                QAccessibleTextRemoveEvent event(getChild(node), difference.position, difference.removed);
                event.setCursorPosition(now.caret);
                if (!send(&event, guard))
                {
                    return false;
                }
            }
            else
            {
                QAccessibleTextUpdateEvent event(getChild(node), difference.position, difference.removed, difference.inserted);
                event.setCursorPosition(now.caret);
                if (!send(&event, guard))
                {
                    return false;
                }
            }
        }

        if (getIndex(node, Use::Holder) >= 0 && (before.selectionStart != now.selectionStart || before.selectionEnd != now.selectionEnd))
        {
            const bool hasRange = now.selectionStart >= 0;
            QAccessibleTextSelectionEvent event(getChild(node), hasRange ? now.selectionStart : now.caret, hasRange ? now.selectionEnd : now.caret);
            event.setCursorPosition(now.caret);
            if (!send(&event, guard))
            {
                return false;
            }
        }

        if (getIndex(node, Use::Holder) >= 0 && before.caret != now.caret)
        {
            QAccessibleTextCursorEvent event(getChild(node), now.caret);
            if (!send(&event, guard))
            {
                return false;
            }
        }
        return true;
    }

    /// 6.6. \returns F1 was sent and the canvas is still live
    bool sendFocusEvent(bool isFocusArrived, const QPointer<PDFAppEditContentAccessibleObjects>& guard)
    {
        PDFAppEditContentView* view = getView();
        if (!view->hasFocus())
        {
            m_focusObject = Identity();
            return false;
        }

        const PDFContentNodeReference keyNode = getSelection()->getKeyNode();
        if (keyNode.isValid() && getIndex(keyNode, Use::Holder) >= 0)
        {
            // F1
            const Identity identity = getIdentity(keyNode);
            if (identity == m_focusObject && !isFocusArrived)
            {
                return false;
            }
            m_focusObject = identity;
            QAccessibleEvent event(getChild(keyNode), QAccessible::Focus);
            return send(&event, guard);
        }

        if (m_focusObject.isValid())
        {
            // F2
            m_focusObject = Identity();
            QAccessibleEvent event(view, QAccessible::Focus);
            send(&event, guard);
        }
        return false;
    }

private:
    PDFAppEditContentAccessibleObjects* m_holder = nullptr;

    bool m_isListKnown = false;
    ListKey m_listKey;
    std::vector<PDFContentNodeReference> m_list;
    std::map<PDFContentNodeReference, int> m_listIndex;
    bool m_isListTold = false;                              ///< 6.4: a list was given to a client or told by a turn
    bool m_isToldListSuspect = false;                       ///< 6.4: the told list was forgotten under its own key
    ListKey m_toldListKey;
    std::vector<PDFContentNodeReference> m_toldList;
    quint64 m_selectionRevision = 0;
    bool m_wasComplexPage = false;

    bool m_isSelectedKnown = false;                         ///< 4.6: the selected children are known for the key below
    ListKey m_selectedListKey;
    int m_selectedListBuild = 0;
    quint64 m_selectedRevision = 0;
    std::vector<PDFContentNodeReference> m_selected;        ///< In the order of the list

    bool m_isCleanupKnown = false;                          ///< 7.3: what the last cleanup walked over
    ListKey m_cleanupListKey;
    int m_cleanupListBuild = 0;
    int m_cleanupCreatedCount = 0;

    std::map<Identity, Record> m_records;
    std::vector<std::unique_ptr<TextCache>> m_textCaches;   ///< The one asked last first; at most MAXIMUM_TEXT_CACHES

    std::vector<Request> m_requests;
    bool m_isRequestsQueued = false;
    bool m_isClearPairOpen = false;                         ///< 5.2: the last request is a Clear of clear(), not taken yet

    std::vector<PDFContentNodeReference> m_candidates;
    bool m_isCandidatesOverflow = false;
    bool m_isFocusArrived = false;

    std::vector<PDFContentNodeReference> m_toldSelection;   ///< Sorted
    Identity m_focusObject;
    std::optional<TypedState> m_typed;
};

/// The accessible interface of one object of the page (3): no QObject - it belongs to the cache of Qt after its
/// registration and is deleted only by the holder (7.3). It holds the holder by a QPointer and its identity; every
/// method asks the holder, whether the identity is still valid, and answers as 7.4 says, when it is not.
class PDFAppEditContentAccessibleObject : public QAccessibleInterface, public QAccessibleActionInterface, public QAccessibleTextInterface
{
public:
    using Data = PDFAppEditContentAccessibleObjectsData;
    using Identity = PDFAppEditContentAccessibleIdentity;
    using Request = PDFAppEditContentAccessibleRequest;

    explicit PDFAppEditContentAccessibleObject(PDFAppEditContentAccessibleObjects* holder, const Identity& identity) :
        m_holder(holder),
        m_identity(identity)
    {

    }

    PDFAppEditContentAccessibleObjects* getHolder() const { return m_holder.data(); }
    const PDFContentNodeReference& getNode() const { return m_identity.node; }

    // ---- QAccessibleInterface

    virtual bool isValid() const override { return data() != nullptr; }
    virtual QObject* object() const override { return nullptr; }

    virtual QWindow* window() const override
    {
        const Data* current = data();
        const QWidget* topLevel = current ? current->getView()->window() : nullptr;
        return topLevel ? topLevel->windowHandle() : nullptr;
    }

    virtual QAccessibleInterface* childAt(int x, int y) const override
    {
        Q_UNUSED(x);
        Q_UNUSED(y);
        return nullptr;
    }

    virtual QAccessibleInterface* parent() const override
    {
        const Data* current = data();
        return current ? QAccessible::queryAccessibleInterface(current->getView()) : nullptr;
    }

    virtual QAccessibleInterface* child(int index) const override
    {
        Q_UNUSED(index);
        return nullptr;
    }

    virtual int childCount() const override { return 0; }

    virtual int indexOfChild(const QAccessibleInterface* child) const override
    {
        Q_UNUSED(child);
        return -1;
    }

    virtual QString text(QAccessible::Text textType) const override
    {
        Data* current = data();
        if (!current)
        {
            return QString();
        }

        switch (textType)
        {
            case QAccessible::Name:
            {
                const QString name = PDFAppEditContentObjectsModel::getRowTexts(current->getContext(), m_identity.node).name;
                current->tellName(m_identity, name);
                return name;
            }

            case QAccessible::Description:
            {
                const QString description = PDFAppEditContentObjectsModel::getRowTexts(current->getContext(), m_identity.node).description;
                current->tellDescription(m_identity, description);
                return description;
            }

            case QAccessible::Identifier:
                return PDFAppEditContentAccessibleObjects::getIdentifier(m_identity.node);

            case QAccessible::Value:
            {
                const Data::TextCache* cache = current->isTextObject(m_identity.node) ? current->getText(m_identity.node) : nullptr;
                return cache ? cache->text : QString();
            }

            default:
                break;
        }
        return QString();
    }

    virtual void setText(QAccessible::Text textType, const QString& text) override
    {
        // 3.4: read only
        Q_UNUSED(textType);
        Q_UNUSED(text);
    }

    virtual QRect rect() const override
    {
        const Data* current = data();
        return current ? current->getObjectRectangle(m_identity.node) : QRect();
    }

    virtual QAccessible::Role role() const override { return QAccessible::ListItem; }

    virtual QAccessible::State state() const override
    {
        QAccessible::State state;
        Data* current = data();
        if (!current)
        {
            state.invalid = true;
            return state;
        }

        // 3.6
        const PDFAppEditContentView* view = current->getView();
        const PDFAppEditContentSelection* selection = current->getSelection();
        const bool isLocked = current->isLocked(m_identity.node);
        const QRect rectangle = current->getObjectRectangle(m_identity.node);
        current->tellLocked(m_identity, isLocked);
        state.selectable = !isLocked;
        state.focusable = !isLocked;
        state.readOnly = isLocked;
        state.selected = selection->contains(m_identity.node);
        state.focused = view->hasFocus() && selection->getKeyNode() == m_identity.node;
        state.disabled = !current->getContext()->isEditingAllowed();
        state.invisible = !view->isVisible();
        state.offscreen = rectangle.isNull() || !view->isVisible() || !rectangle.intersects(current->getViewportRectangle());
        return state;
    }

    virtual void* interface_cast(QAccessible::InterfaceType type) override
    {
        // 3.8
        Data* current = data();
        if (!current)
        {
            return nullptr;
        }
        switch (type)
        {
            case QAccessible::ActionInterface:
                return static_cast<QAccessibleActionInterface*>(this);
            case QAccessible::TextInterface:
                return current->isTextObject(m_identity.node) ? static_cast<QAccessibleTextInterface*>(this) : nullptr;
            default:
                break;
        }
        return nullptr;
    }

    // ---- QAccessibleActionInterface (3.7)

    virtual QStringList actionNames() const override
    {
        const Data* current = data();
        if (!current || current->isLocked(m_identity.node) || !current->getContext()->isEditingAllowed())
        {
            return QStringList();
        }
        return QStringList{ pressAction(), setFocusAction(), showMenuAction() };
    }

    virtual void doAction(const QString& actionName) override
    {
        // 5.1: the action is only recorded; nothing for a name, which is not offered now
        Data* current = data();
        if (!current || !actionNames().contains(actionName))
        {
            return;
        }

        Request::Kind kind = Request::Kind::Press;
        if (actionName == setFocusAction())
        {
            kind = Request::Kind::SetFocus;
        }
        else if (actionName == showMenuAction())
        {
            kind = Request::Kind::ShowMenu;
        }
        current->recordRequest(kind, m_identity.node);
    }

    virtual QStringList keyBindingsForAction(const QString& actionName) const override
    {
        if (!data())
        {
            return QStringList();
        }
        if (actionName == pressAction())
        {
            return QStringList{ QKeySequence(Qt::Key_Return).toString(QKeySequence::NativeText) };
        }
        if (actionName == showMenuAction())
        {
            return QStringList{ QKeySequence(Qt::SHIFT | Qt::Key_F10).toString(QKeySequence::NativeText) };
        }
        return QStringList();
    }

    // ---- QAccessibleTextInterface (3.9)

    virtual void selection(int selectionIndex, int* startOffset, int* endOffset) const override
    {
        *startOffset = 0;
        *endOffset = 0;
        Data::TypedState typed;
        Data* current = data();
        if (current && selectionIndex == 0 && current->getTypedState(m_identity.node, &typed) && typed.selectionStart >= 0)
        {
            *startOffset = typed.selectionStart;
            *endOffset = typed.selectionEnd;
        }
    }

    virtual int selectionCount() const override
    {
        Data::TypedState typed;
        Data* current = data();
        return current && current->getTypedState(m_identity.node, &typed) && typed.selectionStart >= 0 ? 1 : 0;
    }

    virtual void addSelection(int startOffset, int endOffset) override
    {
        Q_UNUSED(startOffset);
        Q_UNUSED(endOffset);
    }

    virtual void removeSelection(int selectionIndex) override
    {
        Q_UNUSED(selectionIndex);
    }

    virtual void setSelection(int selectionIndex, int startOffset, int endOffset) override
    {
        Q_UNUSED(selectionIndex);
        Q_UNUSED(startOffset);
        Q_UNUSED(endOffset);
    }

    virtual int cursorPosition() const override
    {
        Data::TypedState typed;
        Data* current = data();
        return current && current->getTypedState(m_identity.node, &typed) ? typed.caret : 0;
    }

    virtual void setCursorPosition(int position) override
    {
        Q_UNUSED(position);
    }

    virtual QString text(int startOffset, int endOffset) const override
    {
        const Data::TextCache* cache = textCache();
        if (!cache || startOffset < 0 || startOffset > endOffset || endOffset > cache->text.size())
        {
            return QString();
        }
        return cache->text.mid(startOffset, endOffset - startOffset);
    }

    virtual int characterCount() const override
    {
        const Data::TextCache* cache = textCache();
        return cache ? int(cache->text.size()) : 0;
    }

    virtual QRect characterRect(int offset) const override
    {
        Data* current = data();
        const Data::TextCache* cache = textCache();
        if (!cache || offset < 0 || offset >= cache->text.size())
        {
            return QRect();
        }

        // The box of the item in the object space -> the container -> the page (the isolation path) -> the screen
        const std::optional<QTransform> objectToPage = getObjectToPageMatrix(current, *cache);
        if (!objectToPage)
        {
            return QRect();
        }

        const size_t item = cache->items[size_t(offset)];
        if (cache->text.at(offset) == QChar(u'\n'))
        {
            // The U+000A of a line end: the caret at the end of its line (the item of the code unit is the first item
            // of the next line; the position in front of it, which ends the line, as the end of the line) - a line of
            // no width, one pixel wide by the least size of 3.5
            const QLineF caret = cache->model.getCaretLine(item, false);
            if (caret.isNull())
            {
                return QRect();
            }
            return current->getScreenRectangle(objectToPage->map(QPolygonF({ caret.p1(), caret.p2() })));
        }

        const QPolygonF quad = cache->model.getItemQuad(item);
        if (quad.isEmpty())
        {
            return QRect();
        }
        return current->getScreenRectangle(objectToPage->map(quad));
    }

    virtual int offsetAtPoint(const QPoint& point) const override
    {
        // 3.9: the item under the point by the hit test of the text model; -1 outside of rect(), without an item there
        Data* current = data();
        const Data::TextCache* cache = textCache();
        if (!cache || !current->getObjectRectangle(m_identity.node).contains(point))
        {
            return -1;
        }

        // The point of the screen -> the page (the scene) -> the container -> the object space
        const std::optional<QTransform> objectToPage = getObjectToPageMatrix(current, *cache);
        if (!objectToPage || !objectToPage->isInvertible())
        {
            return -1;
        }
        const PDFAppEditContentView* view = current->getView();
        const QPointF pagePoint = view->mapToScene(view->viewport()->mapFromGlobal(point));
        const std::optional<size_t> item = cache->model.getItemAt(objectToPage->inverted().map(pagePoint));
        if (!item)
        {
            return -1;
        }

        // The first code unit of the item (a glyph of several code units: its first one), which is not the U+000A in
        // front of the first item of a line (that code unit has the item of the next line, getTextItems); an item
        // without a code unit of THE TEXT (behind the bound) gives -1
        auto it = std::lower_bound(cache->items.cbegin(), cache->items.cend(), *item);
        if (it != cache->items.cend() && cache->text.at(it - cache->items.cbegin()) == QChar(u'\n') && std::next(it) != cache->items.cend() && *std::next(it) == *item)
        {
            ++it;
        }
        return it != cache->items.cend() && *it == *item ? int(it - cache->items.cbegin()) : -1;
    }

    virtual void scrollToSubstring(int startIndex, int endIndex) override
    {
        // A request (5): the whole object is scrolled into the view
        Q_UNUSED(startIndex);
        Q_UNUSED(endIndex);
        if (Data* current = data())
        {
            current->recordRequest(Request::Kind::Scroll, m_identity.node);
        }
    }

    virtual QString attributes(int offset, int* startOffset, int* endOffset) const override
    {
        Q_UNUSED(offset);
        *startOffset = 0;
        *endOffset = characterCount();
        return QString();
    }

private:
    /// The state of the holder, when this child is valid (7.4); nullptr otherwise - then nothing is touched
    Data* data() const
    {
        PDFAppEditContentAccessibleObjects* holder = m_holder.data();
        Data* current = holder ? holder->m_data.get() : nullptr;
        return current && current->isValid(m_identity, Data::Use::Client) ? current : nullptr;
    }

    /// The matrix from the object space of the text model to the default space of the page: the matrix of the model,
    /// then the container through the isolation path (3.9); no value, when a matrix on the way is not known
    std::optional<QTransform> getObjectToPageMatrix(const Data* current, const Data::TextCache& cache) const
    {
        const PDFAppEditContentContext* context = current->getContext();
        const std::optional<QTransform> containerToPage = PDFAppEditContentGeometryHelper::getContainerToPageMatrix(*context->getSession(), m_identity.node.container, context->getIsolationPath());
        if (!containerToPage)
        {
            return std::nullopt;
        }
        return cache.model.getMatrix() * *containerToPage;
    }

    /// THE TEXT of a valid text object, nullptr otherwise
    const Data::TextCache* textCache() const
    {
        Data* current = data();
        return current && current->isTextObject(m_identity.node) ? current->getText(m_identity.node) : nullptr;
    }

    QPointer<PDFAppEditContentAccessibleObjects> m_holder;
    Identity m_identity;
};

QAccessibleInterface* PDFAppEditContentAccessibleObjectsData::getChild(const PDFContentNodeReference& node)
{
    const Identity identity = getIdentity(node);
    const auto it = m_records.find(identity);
    if (it != m_records.cend())
    {
        if (QAccessibleInterface* accessible = QAccessible::accessibleInterface(it->second.id))
        {
            return accessible;
        }
    }

    // 7.1: created at the first question, registered - the cache of Qt owns it from now on
    QAccessibleInterface* accessible = new PDFAppEditContentAccessibleObject(m_holder, identity);
    Record record;
    record.id = QAccessible::registerAccessibleInterface(accessible);
    m_records[identity] = record;
    ++m_holder->m_createdInterfaceCount;
    return accessible;
}

/// The accessible interface of the canvas (4): Qt's interface of the widget with the objects of the page as its
/// children and the selection interface. The view and its holder are looked up at every call (qobject_cast fails for
/// a view inside of its destructor, the holder is nullptr before the view made it and after it deleted it): the
/// canvas is then not live and answers as 7.5 says.
class PDFAppEditContentAccessibleCanvas : public QAccessibleWidgetV2, public QAccessibleSelectionInterface
{
public:
    using Data = PDFAppEditContentAccessibleObjectsData;
    using Request = PDFAppEditContentAccessibleRequest;

    explicit PDFAppEditContentAccessibleCanvas(PDFAppEditContentView* view) :
        QAccessibleWidgetV2(view, QAccessible::List)
    {

    }

    virtual QAccessible::State state() const override
    {
        QAccessible::State state = QAccessibleWidgetV2::state();
        state.multiSelectable = true;
        state.extSelectable = true;
        return state;
    }

    virtual int childCount() const override
    {
        Data* current = data();
        return (current ? int(current->getList(Data::Use::Client).size()) : 0) + int(getWidgetChildren().size());
    }

    virtual QAccessibleInterface* child(int index) const override
    {
        Data* current = data();
        const int objectCount = current ? int(current->getList(Data::Use::Client).size()) : 0;
        if (index >= 0 && index < objectCount)
        {
            return current->getChild(current->getList(Data::Use::Client)[size_t(index)]);
        }

        const QWidgetList widgets = getWidgetChildren();
        const int widgetIndex = index - objectCount;
        return widgetIndex >= 0 && widgetIndex < widgets.size() ? QAccessible::queryAccessibleInterface(widgets.at(widgetIndex)) : nullptr;
    }

    virtual int indexOfChild(const QAccessibleInterface* child) const override
    {
        Data* current = data();
        if (const PDFAppEditContentAccessibleObject* object = getObject(current, child))
        {
            return current->getIndex(object->getNode(), Data::Use::Client);
        }
        if (!child || dynamic_cast<const PDFAppEditContentAccessibleObject*>(child))
        {
            return -1;
        }

        const int widgetIndex = int(getWidgetChildren().indexOf(qobject_cast<QWidget*>(child->object())));
        return widgetIndex >= 0 ? (current ? int(current->getList(Data::Use::Client).size()) : 0) + widgetIndex : -1;
    }

    virtual QAccessibleInterface* childAt(int x, int y) const override
    {
        // 4.4
        Data* current = data();
        PDFAppEditContentView* view = current ? current->getView() : nullptr;
        if (!view || !view->isVisible())
        {
            return nullptr;
        }

        const QPoint point(x, y);
        const QWidgetList widgets = getWidgetChildren();
        for (QWidget* widget : widgets)
        {
            if (QRect(widget->mapToGlobal(QPoint(0, 0)), widget->size()).contains(point))
            {
                return QAccessible::queryAccessibleInterface(widget);
            }
        }

        const QPoint position = view->viewport()->mapFromGlobal(point);
        const PDFAppEditContentScene* scene = view->getContentScene();
        if (!scene || !view->viewport()->rect().contains(position))
        {
            return nullptr;
        }

        const QPointF scenePoint = view->mapToScene(position);
        if (const PDFAppEditContentTypingItem* typingItem = scene->isTyping() ? scene->getTypingItem() : nullptr)
        {
            // The typed text is drawn by the typing item (its own item is hidden)
            if (typingItem->isTypingHit(scenePoint) && current->getIndex(scene->getTypingNode(), Data::Use::Client) >= 0)
            {
                return current->getChild(scene->getTypingNode());
            }
        }

        const std::vector<PDFContentNodeReference> nodes = scene->getNodesAt(scenePoint, PDFAppEditContentAccessibleObjects::HIT_TOLERANCE * view->getPixelSize(), true);
        for (const PDFContentNodeReference& node : nodes)
        {
            if (current->getIndex(node, Data::Use::Client) >= 0)
            {
                return current->getChild(node);
            }
        }
        return nullptr;
    }

    virtual QAccessibleInterface* focusChild() const override
    {
        // 4.5; 7.5: nullptr, when the canvas is not live (the widget may be inside of its destructor)
        Data* current = data();
        if (!current)
        {
            return nullptr;
        }

        const PDFContentNodeReference keyNode = current->getSelection()->getKeyNode();
        if (current->getView()->hasFocus() && keyNode.isValid() && current->getIndex(keyNode, Data::Use::Client) >= 0)
        {
            // 6.6: the child told as the focused element is the focus object (F2 tells its end)
            current->noteFocusChild(keyNode);
            return current->getChild(keyNode);
        }
        return QAccessibleWidgetV2::focusChild();
    }

    virtual void* interface_cast(QAccessible::InterfaceType type) override
    {
        if (type == QAccessible::SelectionInterface)
        {
            return static_cast<QAccessibleSelectionInterface*>(this);
        }
        return QAccessibleWidgetV2::interface_cast(type);
    }

    // ---- QAccessibleSelectionInterface (4.6)

    virtual int selectedItemCount() const override
    {
        Data* current = data();
        return current ? int(current->getSelectedChildren().size()) : 0;
    }

    virtual QList<QAccessibleInterface*> selectedItems() const override
    {
        QList<QAccessibleInterface*> items;
        Data* current = data();
        if (!current)
        {
            return items;
        }

        // A copy: creating the interfaces changes nothing of the list, but the loop does not depend on it
        const std::vector<PDFContentNodeReference> nodes = current->getSelectedChildren();
        for (const PDFContentNodeReference& node : nodes)
        {
            items.append(current->getChild(node));
        }
        return items;
    }

    virtual QAccessibleInterface* selectedItem(int selectionIndex) const override
    {
        Data* current = data();
        if (!current)
        {
            return nullptr;
        }

        const std::vector<PDFContentNodeReference>& nodes = current->getSelectedChildren();
        if (selectionIndex < 0 || selectionIndex >= int(nodes.size()))
        {
            return nullptr;
        }
        const PDFContentNodeReference node = nodes[size_t(selectionIndex)];
        return current->getChild(node);
    }

    virtual bool isSelected(QAccessibleInterface* childItem) const override
    {
        // A valid child is an object of the list: the selection says, whether it is a selected child (a set, no walk)
        Data* current = data();
        const PDFAppEditContentAccessibleObject* object = getObject(current, childItem);
        return object && current->getSelection()->contains(object->getNode());
    }

    virtual bool select(QAccessibleInterface* childItem) override
    {
        // 5.2: live, the editing allowed, a valid child of this canvas, not locked, the bound
        Data* current = data();
        if (!isRequestAllowed(current))
        {
            return false;
        }

        const PDFAppEditContentAccessibleObject* own = getOwnChild(current, childItem);
        if (!own)
        {
            // Not a child of this canvas (another canvas, the canvas itself, a scroll bar, nullptr): nothing changes
            return false;
        }
        if (own->isValid() && !current->isLocked(own->getNode()) && current->recordRequest(Request::Kind::Select, own->getNode()))
        {
            return true;
        }

        // 5.2: refused for a child of this canvas (not valid, locked, the bound) - Select of UI Automation is clear()
        // and select(child) in one call of the bridge: its Clear is taken back
        current->takeBackClear();
        return false;
    }

    virtual bool unselect(QAccessibleInterface* childItem) override
    {
        Data* current = data();
        const PDFAppEditContentAccessibleObject* object = isRequestAllowed(current) ? getObject(current, childItem) : nullptr;
        return object && current->recordRequest(Request::Kind::Unselect, object->getNode());
    }

    virtual bool selectAll() override
    {
        // 4.6: refused on a complex page (its children are the selected objects; the page is not walked)
        Data* current = data();
        const PDFAppEditContentScene* scene = current ? current->getScene() : nullptr;
        return isRequestAllowed(current) && !(scene && scene->isComplexPage()) && current->recordRequest(Request::Kind::SelectAll, PDFContentNodeReference());
    }

    virtual bool clear() override
    {
        Data* current = data();
        return isRequestAllowed(current) && current->recordRequest(Request::Kind::Clear, PDFContentNodeReference());
    }

    /// The factory of the interface (QAccessible::installFactory)
    static QAccessibleInterface* create(const QString& className, QObject* object)
    {
        if (className != QLatin1String(PDFAppEditContentView::staticMetaObject.className()))
        {
            return nullptr;
        }

        // A view inside of the constructor or the destructor of a base class is no view yet / any more
        PDFAppEditContentView* view = qobject_cast<PDFAppEditContentView*>(object);
        return view ? new PDFAppEditContentAccessibleCanvas(view) : nullptr;
    }

private:
    /// The state of the holder of the view, when the canvas is live (7.5); nullptr otherwise
    Data* data() const
    {
        const PDFAppEditContentView* view = qobject_cast<const PDFAppEditContentView*>(object());
        const PDFAppEditContentAccessibleObjects* holder = view ? view->getAccessibleObjects() : nullptr;
        Data* current = holder ? holder->m_data.get() : nullptr;
        return current && current->isLive() ? current : nullptr;
    }

    static bool isRequestAllowed(const Data* current)
    {
        return current && current->getContext()->isEditingAllowed();
    }

    /// The interface is an object child made by this canvas (valid or not); nullptr otherwise
    static const PDFAppEditContentAccessibleObject* getOwnChild(const Data* current, const QAccessibleInterface* child)
    {
        const PDFAppEditContentAccessibleObject* object = current && child ? dynamic_cast<const PDFAppEditContentAccessibleObject*>(child) : nullptr;
        return object && object->getHolder() && object->getHolder()->m_data.get() == current ? object : nullptr;
    }

    /// The interface is a valid object child of this canvas; nullptr otherwise
    static const PDFAppEditContentAccessibleObject* getObject(const Data* current, const QAccessibleInterface* child)
    {
        const PDFAppEditContentAccessibleObject* object = getOwnChild(current, child);
        return object && object->isValid() ? object : nullptr;
    }

    /// 1.1: the widgets Qt's interface of a scroll area lists after the viewport (the containers of the visible
    /// scroll bars, the visible corner widget)
    QWidgetList getWidgetChildren() const
    {
        QWidgetList children;
        const QAbstractScrollArea* area = qobject_cast<const QAbstractScrollArea*>(object());
        if (!area)
        {
            return children;
        }

        const QScrollBar* horizontalScrollBar = area->horizontalScrollBar();
        QWidget* horizontalContainer = horizontalScrollBar && horizontalScrollBar->isVisible() ? horizontalScrollBar->parentWidget() : nullptr;
        if (horizontalContainer && horizontalContainer->objectName() == QLatin1String("qt_scrollarea_hcontainer"))
        {
            children.append(horizontalContainer);
        }

        const QScrollBar* verticalScrollBar = area->verticalScrollBar();
        QWidget* verticalContainer = verticalScrollBar && verticalScrollBar->isVisible() ? verticalScrollBar->parentWidget() : nullptr;
        if (verticalContainer && verticalContainer->objectName() == QLatin1String("qt_scrollarea_vcontainer"))
        {
            children.append(verticalContainer);
        }

        QWidget* cornerWidget = area->cornerWidget();
        if (cornerWidget && cornerWidget->isVisible())
        {
            children.append(cornerWidget);
        }
        return children;
    }
};

/// The registration of the factory of the canvas: installed once, removed when the library is unloaded while the
/// application still runs
class PDFAppEditContentAccessibleObjectsRegistration
{
public:
    PDFAppEditContentAccessibleObjectsRegistration()
    {
        QAccessible::installFactory(&PDFAppEditContentAccessibleCanvas::create);
    }

    ~PDFAppEditContentAccessibleObjectsRegistration()
    {
        if (QCoreApplication::instance())
        {
            QAccessible::removeFactory(&PDFAppEditContentAccessibleCanvas::create);
        }
    }

    PDFAppEditContentAccessibleObjectsRegistration(const PDFAppEditContentAccessibleObjectsRegistration&) = delete;
    PDFAppEditContentAccessibleObjectsRegistration& operator=(const PDFAppEditContentAccessibleObjectsRegistration&) = delete;
};

// ---------------------------------------------------------------- PDFAppEditContentAccessibleObjects

PDFAppEditContentAccessibleObjects::PDFAppEditContentAccessibleObjects(PDFAppEditContentView* view, PDFAppEditContentContext* context) :
    BaseClass(view),
    m_view(view),
    m_context(context),
    m_data(std::make_unique<PDFAppEditContentAccessibleObjectsData>(this))
{
    setObjectName(QStringLiteral("editContentAccessibleObjects"));

    if (context)
    {
        // The context, its session, its options, its selection and its services live longer than the view; the slots
        // set flags only (6.1)
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::pageChanged, this, &PDFAppEditContentAccessibleObjects::onListSourceChanged);
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::containerChanged, this, &PDFAppEditContentAccessibleObjects::onListSourceChanged);
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::sessionReplaced, this, &PDFAppEditContentAccessibleObjects::onSessionReplaced);
        PDFDeferredDeletion::connect(context->getOptions(), &PDFAppEditContentOptions::changed, this, &PDFAppEditContentAccessibleObjects::onOptionChanged);
        PDFDeferredDeletion::connect(context->getSelection(), &PDFAppEditContentSelection::changed, this, &PDFAppEditContentAccessibleObjects::onSelectionChanged);
        if (PDFAppEditContentTextEditor* editor = PDFAppEditContentTextEditor::get(context))
        {
            PDFDeferredDeletion::connect(editor, &PDFAppEditContentTextEditor::stateChanged, this, &PDFAppEditContentAccessibleObjects::onTypingStateChanged);
        }
        connectSession();
    }
}

PDFAppEditContentAccessibleObjects::~PDFAppEditContentAccessibleObjects()
{
    // 7.6: the canvas is not live from the first statement; then the interfaces of the children are deleted (a handler
    // of their events finds a canvas, which answers nothing)
    m_isDestroying = true;
    m_data->dropRequests();
    m_data->deleteAllInterfaces();
}

void PDFAppEditContentAccessibleObjects::installFactory()
{
    static PDFAppEditContentAccessibleObjectsRegistration registration;
    Q_UNUSED(registration);
}

int PDFAppEditContentAccessibleObjects::getLiveInterfaceCount() const
{
    return m_data->getLiveInterfaceCount();
}

int PDFAppEditContentAccessibleObjects::getPendingRequestCount() const
{
    return m_data->getPendingRequestCount();
}

bool PDFAppEditContentAccessibleObjects::viewFocusChanged(bool hasFocus)
{
    m_data->noteFocusArrived(hasFocus);
    return hasFocus && QAccessible::isActive();
}

bool PDFAppEditContentAccessibleObjects::sendEvents(bool isSelectionChanged)
{
    return m_data->sendEvents(isSelectionChanged);
}

void PDFAppEditContentAccessibleObjects::deleteDeadInterfaces()
{
    m_data->deleteDeadInterfaces();
}

void PDFAppEditContentAccessibleObjects::connectSession()
{
    // The signals of the session of the context (reloadDocument replaces it: the old one is disconnected here)
    PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr;
    if (session == m_session.data())
    {
        return;
    }
    if (m_session)
    {
        disconnect(m_session.data(), nullptr, this, nullptr);
    }

    m_session = session;
    if (session)
    {
        PDFDeferredDeletion::connect(session, &PDFContentEditSession::modelChanged, this, &PDFAppEditContentAccessibleObjects::onModelChanged);
        PDFDeferredDeletion::connect(session, &PDFContentEditSession::editorStateChanged, this, &PDFAppEditContentAccessibleObjects::onEditorStateChanged);
    }
}

void PDFAppEditContentAccessibleObjects::onSessionReplaced()
{
    // 2.3, 7.6: the nodes of the new version are numbered again - no child of the old generation is valid any more
    ++m_generation;
    m_data->dropRequests();
    connectSession();
    m_data->noteListSourceChanged();
}

void PDFAppEditContentAccessibleObjects::onListSourceChanged()
{
    m_data->noteListSourceChanged();
}

void PDFAppEditContentAccessibleObjects::onModelChanged(const PDFContentChange& change)
{
    // 6.7: the changed nodes are the candidates of the names; bounded by MAXIMUM_SINGLE_EVENTS (more: none)
    for (auto it = change.changedNodes.cbegin(); it != change.changedNodes.cend() && m_data->isCandidateWanted(); ++it)
    {
        m_data->noteCandidate(*it);
    }
    m_data->noteListSourceChanged();
}

void PDFAppEditContentAccessibleObjects::onEditorStateChanged(const PDFContentNodeReference& node)
{
    // A lock or "hidden" of a node (a node, which is not valid: any node of its container - no single candidate)
    m_data->noteCandidate(node.node.isValid() ? node : PDFContentNodeReference());
    m_data->noteListSourceChanged();
}

void PDFAppEditContentAccessibleObjects::onOptionChanged(const QString& name)
{
    if (name == QLatin1String(PDFAppEditContentOptions::SHOW_CLIPPING_PATHS))
    {
        m_data->noteListSourceChanged();
    }
}

void PDFAppEditContentAccessibleObjects::onSelectionChanged()
{
    // The view queues the turn of a change of the selection itself
    m_data->noteSelectionChanged();
}

void PDFAppEditContentAccessibleObjects::onTypingStateChanged()
{
    // 6.8: the turn compares the text and the caret with what was told
    if (QAccessible::isActive())
    {
        m_data->requestTurn();
    }
}

void PDFAppEditContentAccessibleObjects::onRequestsQueued()
{
    m_data->applyRequests();
}

#else   // QT_CONFIG(accessibility)

/// A Qt built without accessibility: the holder exists and does nothing
class PDFAppEditContentAccessibleObjectsData
{
public:
};

PDFAppEditContentAccessibleObjects::PDFAppEditContentAccessibleObjects(PDFAppEditContentView* view, PDFAppEditContentContext* context) :
    BaseClass(view),
    m_view(view),
    m_context(context),
    m_data(std::make_unique<PDFAppEditContentAccessibleObjectsData>())
{
    setObjectName(QStringLiteral("editContentAccessibleObjects"));
}

PDFAppEditContentAccessibleObjects::~PDFAppEditContentAccessibleObjects()
{
    m_isDestroying = true;
}

void PDFAppEditContentAccessibleObjects::installFactory()
{
}

int PDFAppEditContentAccessibleObjects::getLiveInterfaceCount() const
{
    return 0;
}

int PDFAppEditContentAccessibleObjects::getPendingRequestCount() const
{
    return 0;
}

bool PDFAppEditContentAccessibleObjects::viewFocusChanged(bool hasFocus)
{
    Q_UNUSED(hasFocus);
    return false;
}

bool PDFAppEditContentAccessibleObjects::sendEvents(bool isSelectionChanged)
{
    Q_UNUSED(isSelectionChanged);
    return false;
}

void PDFAppEditContentAccessibleObjects::deleteDeadInterfaces()
{
}

void PDFAppEditContentAccessibleObjects::connectSession()
{
}

void PDFAppEditContentAccessibleObjects::onSessionReplaced()
{
}

void PDFAppEditContentAccessibleObjects::onListSourceChanged()
{
}

void PDFAppEditContentAccessibleObjects::onModelChanged(const PDFContentChange& change)
{
    Q_UNUSED(change);
}

void PDFAppEditContentAccessibleObjects::onEditorStateChanged(const PDFContentNodeReference& node)
{
    Q_UNUSED(node);
}

void PDFAppEditContentAccessibleObjects::onOptionChanged(const QString& name)
{
    Q_UNUSED(name);
}

void PDFAppEditContentAccessibleObjects::onSelectionChanged()
{
}

void PDFAppEditContentAccessibleObjects::onTypingStateChanged()
{
}

void PDFAppEditContentAccessibleObjects::onRequestsQueued()
{
}

#endif  // QT_CONFIG(accessibility)

QString PDFAppEditContentAccessibleObjects::getIdentifier(const PDFContentNodeReference& node)
{
    if (!node.isValid())
    {
        return QString();
    }

    // 2.2: "editContentObject-<container>-<node>"
    QString container;
    switch (node.container.kind)
    {
        case PDFContentContainerKey::Kind::Page:
            container = QStringLiteral("page%1").arg(node.container.pageIndex);
            break;

        case PDFContentContainerKey::Kind::Form:
        case PDFContentContainerKey::Kind::PatternCell:
        {
            container = (node.container.kind == PDFContentContainerKey::Kind::Form ? QStringLiteral("form%1") : QStringLiteral("pattern%1")).arg(node.container.reference.objectNumber);
            if (node.container.reference.generation != 0)
            {
                container += QStringLiteral("g%1").arg(node.container.reference.generation);
            }
            break;
        }
    }
    return QStringLiteral("editContentObject-%1-%2").arg(container).arg(node.node.value);
}

PDFAppEditContentAccessibleObjects::TextDifference PDFAppEditContentAccessibleObjects::getTextDifference(const QString& before, const QString& now)
{
    // The common prefix, then the common suffix of the rest (6.8). A prefix, which ends behind a high surrogate, and a
    // suffix, which begins with a low surrogate, would cut a pair: each gives that unit back to the change.
    const qsizetype limit = qMin(before.size(), now.size());
    qsizetype prefix = 0;
    while (prefix < limit && before.at(prefix) == now.at(prefix))
    {
        ++prefix;
    }
    if (prefix > 0 && before.at(prefix - 1).isHighSurrogate())
    {
        --prefix;
    }

    qsizetype suffix = 0;
    while (suffix < limit - prefix && before.at(before.size() - 1 - suffix) == now.at(now.size() - 1 - suffix))
    {
        ++suffix;
    }
    if (suffix > 0 && before.at(before.size() - suffix).isLowSurrogate())
    {
        --suffix;
    }

    TextDifference difference;
    difference.position = int(prefix);
    difference.removed = before.mid(prefix, before.size() - prefix - suffix);
    difference.inserted = now.mid(prefix, now.size() - prefix - suffix);
    return difference;
}

}   // namespace pdf

#include "moc_pdfappeditcontentaccessibleobjects.cpp"
