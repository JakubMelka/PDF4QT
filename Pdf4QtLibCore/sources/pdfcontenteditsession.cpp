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

// Edit Content, stage E0, package P03 (session, undo, basic commands): the editing session.
// Plan: GUI_overhaul/edit_tool/zadani_jadro.md 4.6, zadani_overeni.md 6.1, 6.3, zadani.md 12.7.
//
// Who owns what and in which order it dies:
//  - The session owns its Impl (the containers, the structure model, the undo stack with its
//    commands, the state of the editor). They die with the session, in its thread.
//  - PDFContentEditSessionShared is co-owned by the session and by every running task of a worker
//    (std::shared_ptr): it holds the results on their way to the session, the cancel flag and the
//    pointer to the session, which the destructor of the session clears under the mutex. A task
//    posts its queued call under the same mutex, so it never posts to a session being destroyed,
//    and the events posted before are dropped by Qt with the session.
//  - PDFContentEditSessionCaches (the font cache) is co-owned the same way; a task also co-owns
//    the document and the color management. Whoever drops the last reference destroys them: none
//    of them is a QObject, none belongs to a thread.
//  - A worker never touches the session and nothing the session changes: it gets plain values and
//    shared pointers of immutable data.

#include "pdfcontenteditsession.h"

#include "pdfcolorspaces.h"
#include "pdfcontentfonts.h"
#include "pdfcontenttextlayout.h"
#include "pdfcontenttreebuilder.h"
#include "pdfexception.h"
#include "pdfexecutionpolicy.h"
#include "pdffont.h"
#include "pdfoperationcontrol.h"
#include "pdfthreadannotations.h"

#include <QMutex>
#include <QMutexLocker>
#include <QPointer>
#include <QThreadPool>

#include <algorithm>
#include <atomic>
#include <map>
#include <memory>
#include <set>
#include <utility>
#include <vector>

namespace pdf
{

/// The cancel flag of the builds of the workers of one session (set by the destructor of the
/// session). Thread-safe: one atomic flag, which only ever changes from false to true.
class PDFContentEditSessionControl : public PDFOperationControl
{
public:
    PDFContentEditSessionControl() = default;

    virtual bool isOperationCanceled() const override { return m_isCanceled.load(); }

    void cancel() { m_isCanceled.store(true); }

private:
    std::atomic_bool m_isCanceled = false;
};

/// What the session and its workers share. Ownership: std::shared_ptr of the session and of every
/// running task. Everything except the control is guarded by the mutex.
class PDFContentEditSessionShared
{
public:
    QMutex mutex;
    PDFContentEditSession* session = nullptr;                                   ///< Cleared by the destructor of the session
    std::map<quint64, PDFContentBuildResult> containerResults;                  ///< Request -> result, until the session takes it
    std::map<quint64, PDFContentStructureModelPointer> structureResults;        ///< Request -> model (nullptr: canceled)
    PDFContentEditSessionControl control;
};

/// The caches of the builds of one session. Ownership: std::shared_ptr of the session and of
/// every running task. The font cache locks itself; its shrinking is switched off (a font may be
/// deleted from a shrinking cache while another thread uses the cache), so it holds every font
/// the loaded contents use - the containers co-own the same fonts anyway.
class PDFContentEditSessionCaches
{
public:
    static constexpr size_t FONT_CACHE_LIMIT = 256;
    static constexpr size_t REALIZED_FONT_CACHE_LIMIT = 1024;

    explicit PDFContentEditSessionCaches() :
        fontCache(FONT_CACHE_LIMIT, REALIZED_FONT_CACHE_LIMIT)
    {
        fontCache.setCacheShrinkEnabled(this, false);
    }

    PDFFontCache fontCache;
};

/// The state of a session.
///
/// Ownership: owned by its session and destroyed with it; it co-owns the document, the color
/// management, the caches and the data shared with the workers (shared pointers) and owns the
/// undo stack, whose commands die with it.
class PDFContentEditSession::Impl
{
public:
    /// What the session knows about a form or a cell of a tiling pattern from the loaded
    /// content, which names it first (the builder needs it)
    struct UseInfo
    {
        PDFInteger pageIndex = -1;                  ///< The page of the content, which names it first
        PDFObject callerResources;                  ///< PDFContentBuildResult::nestedCallerResources of that content (PDFContentBuildContext::callerResources)
        PDFContentResolvedStatePointer state;       ///< The state of the place of the first use of a form (nullptr: the default state)
        int depth = 0;                              ///< Nesting: 1 for a form of a page
        std::vector<size_t> order;                  ///< The place of the use in the document: the page index, then the index of each use in its content from the page down (registerUses)
    };

    /// A request of a container, whose answer comes from the event loop
    struct Request
    {
        PDFContentContainerKey key;
        bool isBuilding = false;    ///< A worker builds the container
        QString errorText;          ///< No worker: the reason of the failure (empty: the container is loaded)
    };

    explicit Impl(PDFDocumentPointer sessionDocument, PDFCMSPointer sessionCms) :
        document(std::move(sessionDocument)),
        cms(std::move(sessionCms)),
        caches(std::make_shared<PDFContentEditSessionCaches>()),
        shared(std::make_shared<PDFContentEditSessionShared>())
    {
        if (!cms)
        {
            cms = PDFCMSPointer(new PDFCMSGeneric());
        }

        if (document)
        {
            caches->fontCache.setDocument(PDFModifiedDocument(document, nullptr));
        }
    }

    /// Builds a container (the session thread and the workers): reentrant, reads its arguments only
    static PDFContentBuildResult build(const PDFDocument* buildDocument,
                                       const PDFCMS* buildCms,
                                       const PDFFontCache* fontCache,
                                       const PDFContentContainerKey& key,
                                       const PDFContentResolvedStatePointer& initialState,
                                       PDFInteger pageIndex,
                                       const PDFObject& callerResources,
                                       const PDFOperationControl* control)
    {
        // The profile cache lives for one build: the container co-owns what it takes from it
        PDFICCProfileCache iccProfileCache;
        iccProfileCache.setDocument(buildDocument);

        PDFContentBuildContext context;
        context.fontCache = fontCache;
        context.iccProfileCache = &iccProfileCache;
        context.cms = buildCms;
        context.pageIndex = pageIndex;
        context.callerResources = callerResources;

        return PDFContentTreeBuilder::build(buildDocument, key, initialState, context, PDFContentBuildOptions(), control, nullptr);
    }

    /// The reason of a missing container
    static QString getFailureText(const PDFContentBuildResult& result)
    {
        if (result.isCanceled)
        {
            return PDFContentEditSession::tr("The loading of the content was canceled.");
        }

        for (const PDFContentIssue& issue : result.issues)
        {
            if (issue.kind == PDFContentIssue::Kind::InvalidContainer && !issue.text.isEmpty())
            {
                return issue.text;
            }
        }

        return PDFContentEditSession::tr("The content cannot be loaded.");
    }

    /// The form XObjects the nodes of a container use, each once, in the order of the tree, with
    /// the node of the first use. One walk without recursion (the depth of a tree is bounded by
    /// PDFContentContainer::MAXIMUM_DEPTH, the walk does not rely on it).
    static std::vector<std::pair<PDFContentContainerKey, PDFContentNodePointer>> getFormUses(const PDFContentContainer& container)
    {
        std::vector<std::pair<PDFContentContainerKey, PDFContentNodePointer>> result;
        std::set<PDFObjectReference> visited;

        std::vector<PDFContentNodePointer> stack;
        if (container.getRoot())
        {
            stack.push_back(container.getRoot());
        }

        while (!stack.empty())
        {
            const PDFContentNodePointer node = std::move(stack.back());
            stack.pop_back();

            if (node->getKind() == PDFContentNodeKind::FormUse)
            {
                const PDFObjectReference reference = node->getData().xobject;
                if (reference.isValid() && visited.insert(reference).second)
                {
                    result.emplace_back(PDFContentContainerKey::createForm(reference), node);
                }
            }

            const std::vector<PDFContentNodePointer>& children = node->getChildren();
            for (auto it = children.rbegin(); it != children.rend(); ++it)
            {
                stack.push_back(*it);
            }
        }

        return result;
    }

    /// The page and the nesting of a loaded container, or of a container the loaded ones name
    bool getPlace(const PDFContentContainerKey& key, PDFInteger* pageIndex, int* depth) const
    {
        if (key.kind == PDFContentContainerKey::Kind::Page)
        {
            *pageIndex = key.pageIndex;
            *depth = 0;
            return true;
        }

        auto it = uses.find(key);
        if (it == uses.end())
        {
            return false;
        }

        *pageIndex = it->second.pageIndex;
        *depth = it->second.depth;
        return true;
    }

    /// The use of \p key with the place \p order may be registered: the key has none yet, or the
    /// one it has comes later in the document and the key is not built nor being built (a built
    /// container is never replaced, review R2-2)
    bool isUseRegistered(const PDFContentContainerKey& key, const std::vector<size_t>& order) const
    {
        auto it = uses.find(key);
        return it == uses.cend() || (order < it->second.order && !containers.count(key) && !buildingKeys.count(key));
    }

    /// Remembers the forms and the cells of patterns a loaded container names: each key gets the
    /// page, the state and the caller of its first use in the order of the document - the page
    /// index, then the order of the uses in each content from the page down (usedForms, then
    /// usedPatternCells) - not the order in which asynchronous builds finish. A use, which comes
    /// earlier, replaces a registered one as long as the key is not built nor being built; then
    /// the container stays as it was built (the document writer checks every other place, which
    /// draws it, before it writes a change of it).
    void registerUses(const PDFContentContainer& container, const PDFContentBuildResult& result)
    {
        PDFInteger pageIndex = -1;
        int depth = 0;
        if (!getPlace(container.getKey(), &pageIndex, &depth))
        {
            return;
        }

        std::vector<size_t> order;
        if (container.getKey().kind == PDFContentContainerKey::Kind::Page)
        {
            order.push_back(size_t(pageIndex));
        }
        else
        {
            order = uses.at(container.getKey()).order;
        }

        // The node of the first use of each form, looked up by its key: a content may draw
        // a hundred thousand forms, so no search over all of them for each one
        std::map<PDFContentContainerKey, PDFContentNodePointer> formUses;
        for (auto& use : getFormUses(container))
        {
            formUses.emplace(use.first, std::move(use.second));
        }

        for (size_t i = 0; i < result.usedForms.size(); ++i)
        {
            const PDFContentContainerKey& formKey = result.usedForms[i];
            std::vector<size_t> useOrder = order;
            useOrder.push_back(i);
            if (!formKey.isValid() || !isUseRegistered(formKey, useOrder))
            {
                continue;
            }

            UseInfo info;
            info.pageIndex = pageIndex;
            info.callerResources = result.nestedCallerResources;
            info.depth = depth + 1;
            info.order = std::move(useOrder);

            // A form used only inside of an opaque span has no node: it starts in the default state
            auto it = formUses.find(formKey);
            if (it != formUses.cend())
            {
                info.state = it->second->getState();
            }

            uses[formKey] = std::move(info);
        }

        for (size_t i = 0; i < result.usedPatternCells.size(); ++i)
        {
            const PDFContentContainerKey& patternKey = result.usedPatternCells[i];
            std::vector<size_t> useOrder = order;
            useOrder.push_back(result.usedForms.size() + i);
            if (!patternKey.isValid() || !isUseRegistered(patternKey, useOrder))
            {
                continue;
            }

            UseInfo info;
            info.pageIndex = pageIndex;
            info.callerResources = result.nestedCallerResources;
            info.depth = depth + 1;
            info.order = std::move(useOrder);
            uses[patternKey] = std::move(info);
        }
    }

    /// What a build of a container needs; false with the reason for a key, which cannot be built
    bool getBuildInput(const PDFContentContainerKey& key, PDFContentResolvedStatePointer* initialState, PDFInteger* pageIndex, PDFObject* callerResources, QString* errorText) const
    {
        *initialState = nullptr;
        *pageIndex = -1;
        *callerResources = PDFObject();

        if (!document)
        {
            *errorText = PDFContentEditSession::tr("The session has no document.");
            return false;
        }

        if (!key.isValid())
        {
            *errorText = PDFContentEditSession::tr("The content to load is not valid.");
            return false;
        }

        if (key.kind == PDFContentContainerKey::Kind::Page)
        {
            return true;
        }

        auto it = uses.find(key);
        if (it == uses.end())
        {
            *errorText = PDFContentEditSession::tr("The form or the pattern is not used by a loaded content: load the page, which uses it, first.");
            return false;
        }

        if (it->second.depth > PDFContentEditSession::MAXIMUM_CONTAINER_NESTING)
        {
            *errorText = PDFContentEditSession::tr("The forms are nested too deep.");
            return false;
        }

        *initialState = it->second.state;
        *pageIndex = it->second.pageIndex;
        *callerResources = it->second.callerResources;
        return true;
    }

    /// The containers, which differ from the content of the document
    std::set<PDFContentContainerKey> getChangedKeys() const
    {
        // R12-8: isUnchanged walks the whole tree; it is asked once per version of a container (the dirty pages are
        // asked after every command, and most containers keep their version)
        std::set<PDFContentContainerKey> result;
        for (const auto& item : containers)
        {
            if (!item.second || item.second->isReadOnly())
            {
                continue;
            }

            auto it = unchangedContainers.find(item.first);
            if (it == unchangedContainers.end() || it->second.first != item.second->getVersion())
            {
                it = unchangedContainers.insert_or_assign(item.first, std::make_pair(item.second->getVersion(), item.second->isUnchanged())).first;
            }
            if (!it->second.second)
            {
                result.insert(item.first);
            }
        }
        return result;
    }

    /// The pages with a changed container of their own, and the loaded pages, which use a changed
    /// form or pattern (through the loaded containers only).
    ///
    /// One walk for all the pages: every loaded container is read once for the forms and the
    /// patterns it uses, then the walk goes from the changed forms and patterns against the uses
    /// (who uses it, who uses that one ...) with one visited set and the depth limit of the
    /// session - a form shared by a thousand pages is walked once, a form using itself ends
    /// the walk.
    std::vector<PDFInteger> getDirtyPages(const std::set<PDFContentContainerKey>& changedKeys) const
    {
        std::set<PDFInteger> dirtyPages;
        std::vector<std::pair<PDFContentContainerKey, int>> queue;

        for (const PDFContentContainerKey& key : changedKeys)
        {
            if (key.kind == PDFContentContainerKey::Kind::Page)
            {
                dirtyPages.insert(key.pageIndex);
            }
            else
            {
                queue.emplace_back(key, 0);
            }
        }

        if (!queue.empty())
        {
            // Used container -> the loaded containers, which use it
            std::map<PDFContentContainerKey, std::vector<PDFContentContainerKey>> users;
            for (const auto& item : containers)
            {
                if (!item.second)
                {
                    continue;
                }

                for (const auto& use : getFormUses(*item.second))
                {
                    users[use.first].push_back(item.first);
                }

                auto itPatterns = usedPatterns.find(item.first);
                if (itPatterns != usedPatterns.end())
                {
                    for (const PDFContentContainerKey& patternKey : itPatterns->second)
                    {
                        users[patternKey].push_back(item.first);
                    }
                }
            }

            // Breadth first, so the depth of a container is its shortest way to a changed one
            std::set<PDFContentContainerKey> visited;
            for (const auto& item : queue)
            {
                visited.insert(item.first);
            }

            for (size_t i = 0; i < queue.size(); ++i)
            {
                const std::pair<PDFContentContainerKey, int> current = queue[i];
                if (current.second >= PDFContentEditSession::MAXIMUM_CONTAINER_NESTING)
                {
                    continue;
                }

                auto itUsers = users.find(current.first);
                if (itUsers == users.end())
                {
                    continue;
                }

                for (const PDFContentContainerKey& userKey : itUsers->second)
                {
                    if (!visited.insert(userKey).second)
                    {
                        continue;
                    }

                    if (userKey.kind == PDFContentContainerKey::Kind::Page)
                    {
                        // A page is used by nothing
                        dirtyPages.insert(userKey.pageIndex);
                    }
                    else
                    {
                        queue.emplace_back(userKey, current.second + 1);
                    }
                }
            }
        }

        return std::vector<PDFInteger>(dirtyPages.cbegin(), dirtyPages.cend());
    }

    /// Keeps a built container (unless the key has one already: a loaded container may hold
    /// work, it is never replaced by a build)
    void storeContainer(const PDFContentBuildResult& result)
    {
        if (!result.container)
        {
            return;
        }

        const PDFContentContainerKey key = result.container->getKey();
        if (containers.count(key))
        {
            return;
        }

        containers[key] = result.container;
        usedPatterns[key] = result.usedPatternCells;
        registerUses(*result.container, result);
    }

    /// Adds the change of one command to the change of a step
    static void addChange(PDFContentChange* target, const PDFContentChange& change);

    /// Tells a change of the model, when the model is in its new state: modelChanged, then the
    /// request of a selection. The last thing a function of the session does: a slot may delete
    /// the session, so nothing of it is touched after an emission without a check.
    /// \param session The session
    /// \param change The change
    /// \param isStep Undo or redo: the changed objects of the step are selected too
    static void emitModelChanged(PDFContentEditSession* session, const PDFContentChange& change, bool isStep);

    PDFDocumentPointer document;
    PDFCMSPointer cms;
    PDFContentUndoStack undoStack;
    std::shared_ptr<PDFContentEditSessionCaches> caches;
    std::shared_ptr<PDFContentEditSessionShared> shared;

    std::map<PDFContentContainerKey, PDFContentContainerPointer> containers;            ///< The current versions of the loaded containers
    std::map<PDFContentContainerKey, UseInfo> uses;                                     ///< Forms and cells of patterns named by the loaded containers
    std::map<PDFContentContainerKey, std::vector<PDFContentContainerKey>> usedPatterns; ///< Container -> the tiling patterns it used, when it was loaded
    PDFContentStructureModelPointer structure;

    std::map<quint64, Request> requests;                        ///< The requests waiting for their answer
    std::map<PDFContentContainerKey, quint64> buildingKeys;     ///< Key -> the request, whose worker builds it
    quint64 structureRequest = 0;                               ///< The request of the structure, 0 = none
    quint64 nextRequestId = 1;

    quint64 nodeIdCounter = PDFContentEditSession::FIRST_SESSION_NODE_ID;
    PDFInteger nextObjectNumber = 1;
    std::map<PDFObjectReference, PDFObject> newObjects;
    quint64 snapshotRevision = 0;
    std::unique_ptr<PDFContentFontProvider> fontProvider;   ///< The fallback fonts (stage E2, P21; getFontProvider creates it)

    // ---- FX10: the replaced objects ----
    std::map<PDFObjectReference, PDFObject> replacedObjects;    ///< Reference -> the object, which replaces it (setReplacedObject)

    /// The fonts made again by createRefreshedContainer for the table as it is: the old font -> (the old font, held so
    /// that its address is not given to another one; the new font, nullptr = not changed by the table). Cleared by
    /// every change of the table.
    mutable std::map<const PDFFont*, std::pair<PDFFontPointer, PDFFontPointer>> refreshedFonts;

    /// R12-8: which loaded container shows a font of the table (PDFContentEditSessionReplacedHelper::showsChangedFont),
    /// for the version of the container it was computed for (PDFContentContainer::getVersion: one number, one content);
    /// getDirtyPages walks a container again only for a new version. Cleared with every change of the table.
    mutable std::map<PDFContentContainerKey, std::pair<quint64, bool>> fontShowingContainers;

    /// R12-8: PDFContentContainer::isUnchanged of each loaded container for the version it was computed for:
    /// getChangedKeys walks a container once per version
    mutable std::map<PDFContentContainerKey, std::pair<quint64, bool>> unchangedContainers;

    quint64 replacedObjectsRevision = 0;                       ///< getReplacedObjectsRevision

    std::set<PDFContentNodeReference> lockedNodes;
    std::set<PDFContentNodeReference> hiddenNodes;
    std::map<QString, PDFContentNodeReference> scriptNames;

    // ---- a change in progress ----

    bool isChanging = false;    ///< A command is being applied or reverted
    bool isEmitting = false;    ///< modelChanged is being emitted

    /// The versions the model had before the command being applied changed them (execute puts
    /// them back, when the command is refused)
    std::vector<std::pair<PDFContentContainerKey, PDFContentContainerPointer>> containerJournal;
    PDFContentStructureModelPointer structureBefore;
    bool isStructureJournaled = false;
    quint64 nodeIdCounterBefore = 0;
};

/// FX10: the replaced objects - the fonts of the loaded containers decoded again through the table.
///
/// Threads and ownership: static functions of the thread of the session; they read the session and
/// immutable containers and return new values.
class PDFContentEditSessionReplacedHelper
{
public:
    PDFContentEditSessionReplacedHelper() = delete;

    /// Limits of the copy of a font dictionary with its replaced and new objects inlined
    static constexpr int MAXIMUM_INLINE_DEPTH = 32;
    static constexpr size_t MAXIMUM_INLINE_VALUES = 100000;

    /// The state of one copy: one visited map for the whole walk (a reference is inlined once and
    /// the copy is used again by every path to it; a reference met again inside of its own copy - a
    /// cycle - stays a reference), the number of the values copied
    struct InlineState
    {
        std::map<PDFObjectReference, PDFObject> visited;
        std::set<PDFObjectReference> entered;
        size_t valueCount = 0;
    };

    /// A copy of \p object, in which every reference of a replaced or of a new object of the
    /// session is replaced by a copy of that object (PDFFont::createFont reads the references of
    /// the document only). A reference of the document, which is not replaced, stays.
    static PDFObject inlineObjects(const PDFContentEditSession* session, const PDFObject& object, int depth, InlineState* state)
    {
        if (depth > MAXIMUM_INLINE_DEPTH || ++state->valueCount > MAXIMUM_INLINE_VALUES)
        {
            return object;
        }

        switch (object.getType())
        {
            case PDFObject::Type::Reference:
            {
                const PDFObjectReference reference = object.getReference();
                const bool isSessionObject = !session->getReplacedObject(reference).isNull() || !session->getNewObject(reference).isNull();
                if (!isSessionObject || state->entered.count(reference))
                {
                    return object;
                }

                auto it = state->visited.find(reference);
                if (it != state->visited.end())
                {
                    return it->second;
                }

                state->entered.insert(reference);
                const PDFObject copy = inlineObjects(session, session->getObjectByReference(reference), depth + 1, state);
                state->entered.erase(reference);
                state->visited[reference] = copy;
                return copy;
            }

            case PDFObject::Type::Array:
            {
                const PDFArray* array = object.getArray();
                PDFArrayBuilder builder;
                for (size_t i = 0; i < array->getCount(); ++i)
                {
                    builder.appendItem(inlineObjects(session, array->getItem(i), depth + 1, state));
                }
                return PDFObject::createArray(std::move(builder));
            }

            case PDFObject::Type::Dictionary:
            case PDFObject::Type::Stream:
            {
                const PDFDictionary* dictionary = object.isDictionary() ? object.getDictionary() : object.getStream()->getDictionary();
                PDFDictionaryBuilder builder;
                for (size_t i = 0; i < dictionary->getCount(); ++i)
                {
                    builder.addEntry(dictionary->getKey(i), inlineObjects(session, dictionary->getValue(i), depth + 1, state));
                }

                if (object.isDictionary())
                {
                    return PDFObject::createDictionary(std::move(builder));
                }
                return PDFObject::createStream(PDFStream(std::move(builder), QByteArray(*object.getStream()->getContent())));
            }

            default:
                return object;
        }
    }

    /// The font object, as a content names it, is changed by the references: it is one of them, or
    /// its dictionary (as the session resolves it) names one of them as /ToUnicode
    static bool isChangedFont(const PDFContentEditSession* session, const PDFObject& fontObject, const std::set<PDFObjectReference>& references)
    {
        if (fontObject.isReference() && references.count(fontObject.getReference()))
        {
            return true;
        }

        const PDFObject font = session->getObject(fontObject);
        if (!font.isDictionary())
        {
            return false;
        }

        const PDFObject& toUnicode = font.getDictionary()->get("ToUnicode");
        return toUnicode.isReference() && references.count(toUnicode.getReference());
    }

    /// The container may show a changed font: its /Font resources name one, or it has no resources
    /// of its own (a form or a cell of a pattern takes the names of the content drawing it)
    static bool isCandidate(const PDFContentEditSession* session, const PDFContentContainer& container, const std::set<PDFObjectReference>& references)
    {
        if (container.getInheritedResourcesPageIndex() >= 0 || !container.getInheritedResources().isNull())
        {
            return true;
        }

        for (const PDFContentResources::Entry& entry : container.getResources().getEntries(PDFContentResourceCategory::Font))
        {
            if (isChangedFont(session, entry.object, references))
            {
                return true;
            }
        }
        return false;
    }

    /// The font of a show decoded through the table: made again from the dictionary the session
    /// resolves, with the replaced and new objects it reaches inlined; nullptr, when it cannot be read
    static PDFFontPointer createFont(const PDFContentEditSession* session, const PDFObject& fontObject, const PDFFont* oldFont)
    {
        const PDFObject font = session->getObject(fontObject);
        if (!font.isDictionary() || !session->getDocument())
        {
            return PDFFontPointer();
        }

        InlineState state;
        const PDFObject inlined = inlineObjects(session, font, 0, &state);
        try
        {
            return PDFFont::createFont(inlined, oldFont->getFontId() + "-unicode", session->getDocument());
        }
        catch (const PDFException&)
        {
            return PDFFontPointer();
        }
    }

    /// The source of the font of a show (the object the content names by Tf)
    static PDFObject getFontObject(const PDFContentNode::Data& data)
    {
        return data.symbolicState ? data.symbolicState->getSource(PDFContentStateProperty::Font).object : PDFObject();
    }

    /// The container shows a font, which the references change (its /Font resources name one; a container without
    /// resources of its own: a show of its nodes uses one - one pass over the nodes)
    static bool showsChangedFont(const PDFContentEditSession* session, const PDFContentContainer& container, const std::set<PDFObjectReference>& references)
    {
        if (!isCandidate(session, container, references))
        {
            return false;
        }

        if (container.getInheritedResourcesPageIndex() < 0 && container.getInheritedResources().isNull())
        {
            return true;
        }

        std::vector<const PDFContentNode*> stack;
        if (container.getRoot())
        {
            stack.push_back(container.getRoot().get());
        }
        while (!stack.empty())
        {
            const PDFContentNode* node = stack.back();
            stack.pop_back();
            if (node->getKind() == PDFContentNodeKind::TextShow && isChangedFont(session, getFontObject(node->getData()), references))
            {
                return true;
            }
            for (const PDFContentNodePointer& child : node->getChildren())
            {
                if (child)
                {
                    stack.push_back(child.get());
                }
            }
        }
        return false;
    }

    /// A container built from the document, decoded through the whole table before it is stored (the built version is
    /// never seen: a container loaded after a change of a Unicode value shows the new value)
    static void refreshBuiltContainer(const PDFContentEditSession* session, PDFContentBuildResult* result)
    {
        if (!result->container || session->getReplacedObjectCount() == 0)
        {
            return;
        }

        const std::set<PDFObjectReference> references = session->getReplacedReferences();
        if (PDFContentContainerPointer refreshed = session->createRefreshedContainer(result->container, references, nullptr))
        {
            result->container = std::move(refreshed);
        }
    }
};

PDFObject PDFContentEditSession::getObject(const PDFObject& object) const
{
    return object.isReference() ? getObjectByReference(object.getReference()) : object;
}

PDFObject PDFContentEditSession::getObjectByReference(PDFObjectReference reference) const
{
    auto itReplaced = m_impl->replacedObjects.find(reference);
    if (itReplaced != m_impl->replacedObjects.end())
    {
        return itReplaced->second;
    }

    if (reference.generation == NEW_OBJECT_GENERATION)
    {
        auto itNew = m_impl->newObjects.find(reference);
        if (itNew != m_impl->newObjects.end())
        {
            return itNew->second;
        }
    }

    return m_impl->document ? m_impl->document->getObjectByReference(reference) : PDFObject();
}

PDFObject PDFContentEditSession::getReplacedObject(PDFObjectReference reference) const
{
    auto it = m_impl->replacedObjects.find(reference);
    return it != m_impl->replacedObjects.end() ? it->second : PDFObject();
}

size_t PDFContentEditSession::getReplacedObjectCount() const
{
    return m_impl->replacedObjects.size();
}

std::set<PDFObjectReference> PDFContentEditSession::getReplacedReferences() const
{
    std::set<PDFObjectReference> result;
    for (const auto& item : m_impl->replacedObjects)
    {
        result.insert(item.first);
    }
    return result;
}

bool PDFContentEditSession::isReplaceable(PDFObjectReference reference) const
{
    if (!reference.isValid())
    {
        return false;
    }

    if (reference.generation == NEW_OBJECT_GENERATION)
    {
        // A new object of the session; a reference of the document never has this generation (7.5.4)
        return m_impl->newObjects.count(reference) > 0;
    }

    return m_impl->document && !m_impl->document->getObjectByReference(reference).isNull();
}

void PDFContentEditSession::setReplacedObject(PDFObjectReference reference, const PDFObject& object)
{
    Impl* impl = m_impl.get();

    // Only a command inside of apply or revert changes the table
    Q_ASSERT(impl->isChanging);
    if (!impl->isChanging || !reference.isValid())
    {
        return;
    }

    if (object.isNull())
    {
        impl->replacedObjects.erase(reference);
    }
    else
    {
        impl->replacedObjects[reference] = object;
    }

    // The fonts made for the old table are not the fonts of the new one, nor the containers showing them
    impl->refreshedFonts.clear();
    impl->fontShowingContainers.clear();
    ++impl->replacedObjectsRevision;
}

quint64 PDFContentEditSession::getReplacedObjectsRevision() const
{
    return m_impl->replacedObjectsRevision;
}

PDFDocumentPointer PDFContentEditSession::getDocumentWithReplacedObjects() const
{
    const PDFDocumentPointer& document = m_impl->document;
    if (!document || m_impl->replacedObjects.empty())
    {
        return document;
    }

    try
    {
        // A replaced object of the document at its reference, its values of the session copied in (a new object has a
        // provisional reference, whose number is a number of the document too: it cannot stay a reference there). A
        // replaced new object is reached through such a value only, so it is copied with it.
        PDFObjectStorage storage(document->getStorage());
        for (const auto& item : m_impl->replacedObjects)
        {
            if (item.first.generation == NEW_OBJECT_GENERATION)
            {
                continue;
            }
            PDFContentEditSessionReplacedHelper::InlineState state;
            storage.setObject(item.first, PDFContentEditSessionReplacedHelper::inlineObjects(this, item.second, 0, &state));
        }
        return PDFDocumentPointer(new PDFDocument(std::move(storage), document->getInfo()->version, QByteArray()));
    }
    catch (const PDFException&)
    {
        return document;
    }
}

std::vector<PDFContentContainerKey> PDFContentEditSession::getContainerKeys() const
{
    std::vector<PDFContentContainerKey> result;
    result.reserve(m_impl->containers.size());
    for (const auto& item : m_impl->containers)
    {
        if (item.second)
        {
            result.push_back(item.first);
        }
    }
    return result;
}

PDFContentContainerPointer PDFContentEditSession::createRefreshedContainer(const PDFContentContainerPointer& container,
                                                                           const std::set<PDFObjectReference>& references,
                                                                           std::vector<PDFContentNodeId>* textObjects) const
{
    using Helper = PDFContentEditSessionReplacedHelper;

    if (!container || !container->getRoot() || references.empty() || !Helper::isCandidate(this, *container, references))
    {
        return nullptr;
    }

    // One pass over the nodes (a stack of its own; every node is entered once): the shows of a changed font get the
    // font decoded through the table and the Unicode value of every glyph read from it
    std::vector<std::pair<PDFContentNodeId, PDFContentNode::Data>> changedShows;
    std::vector<PDFContentNodeId> changedTexts;
    std::vector<std::pair<const PDFContentNode*, PDFContentNodeId>> stack;
    stack.emplace_back(container->getRoot().get(), PDFContentNodeId());

    while (!stack.empty())
    {
        const PDFContentNode* node = stack.back().first;
        const PDFContentNodeId textObject = node->getKind() == PDFContentNodeKind::TextObject ? node->getId() : stack.back().second;
        stack.pop_back();

        const PDFContentNode::Data& data = node->getData();
        if (node->getKind() == PDFContentNodeKind::TextShow && data.textState.font)
        {
            const PDFFont* oldFont = data.textState.font.data();
            auto it = m_impl->refreshedFonts.find(oldFont);
            if (it == m_impl->refreshedFonts.end())
            {
                const PDFObject fontObject = Helper::getFontObject(data);
                const PDFFontPointer newFont = Helper::isChangedFont(this, fontObject, references) ? Helper::createFont(this, fontObject, oldFont) : PDFFontPointer();
                it = m_impl->refreshedFonts.emplace(oldFont, std::make_pair(data.textState.font, newFont)).first;
            }

            const PDFFontPointer& newFont = it->second.second;
            if (newFont)
            {
                PDFContentNode::Data newData = data;
                newData.textState.font = newFont;
                for (PDFContentTextItem& item : newData.textItems)
                {
                    if (item.kind == PDFContentTextItem::Kind::Glyph)
                    {
                        PDFContentTextLayout::Code code;
                        code.bytes = item.codeBytes;
                        code.code = item.code;
                        code.cid = item.cid;
                        item.unicode = PDFContentTextLayout::getUnicode(newFont.data(), code);
                    }
                }

                changedShows.emplace_back(node->getId(), std::move(newData));
                if (textObject.isValid() && (changedTexts.empty() || changedTexts.back() != textObject))
                {
                    changedTexts.push_back(textObject);
                }
            }
        }

        const std::vector<PDFContentNodePointer>& children = node->getChildren();
        for (auto it = children.rbegin(); it != children.rend(); ++it)
        {
            if (*it)
            {
                stack.emplace_back(it->get(), textObject);
            }
        }
    }

    if (changedShows.empty())
    {
        return nullptr;
    }

    PDFContentContainerEditor editor(container);
    for (auto& item : changedShows)
    {
        editor.setNodeData(item.first, std::move(item.second));
    }

    if (textObjects)
    {
        // The shows of a text object are consecutive in the order of the tree: each text object is listed once
        textObjects->insert(textObjects->end(), changedTexts.cbegin(), changedTexts.cend());
    }
    return editor.build();
}

void PDFContentEditSession::Impl::addChange(PDFContentChange* target, const PDFContentChange& change)
{
    for (const PDFContentContainerKey& key : change.containers)
    {
        if (std::find(target->containers.cbegin(), target->containers.cend(), key) == target->containers.cend())
        {
            target->containers.push_back(key);
        }
    }

    target->addedNodes.insert(target->addedNodes.end(), change.addedNodes.cbegin(), change.addedNodes.cend());
    target->removedNodes.insert(target->removedNodes.end(), change.removedNodes.cbegin(), change.removedNodes.cend());
    target->changedNodes.insert(target->changedNodes.end(), change.changedNodes.cbegin(), change.changedNodes.cend());
    target->isLayersChanged = target->isLayersChanged || change.isLayersChanged;
    target->isStructureChanged = target->isStructureChanged || change.isStructureChanged;
}

void PDFContentEditSession::Impl::emitModelChanged(PDFContentEditSession* session, const PDFContentChange& change, bool isStep)
{
    Impl* impl = session->m_impl.get();

    // The nodes the views are asked to select: the objects a command added (the copies after
    // Duplicate, a new group); after undo and redo the objects of the step, which exist now.
    // State runs are no objects.
    QList<PDFContentNodeReference> selection;
    std::set<PDFContentNodeReference> selected;

    auto addToSelection = [impl, &selection, &selected](const std::vector<PDFContentNodeReference>& nodes)
    {
        for (const PDFContentNodeReference& reference : nodes)
        {
            auto it = impl->containers.find(reference.container);
            if (it == impl->containers.end() || !it->second)
            {
                continue;
            }

            const PDFContentNodePointer node = it->second->getNode(reference.node);
            if (node && node->getKind() != PDFContentNodeKind::StateRun && selected.insert(reference).second)
            {
                selection.push_back(reference);
            }
        }
    };

    addToSelection(change.addedNodes);
    if (isStep)
    {
        addToSelection(change.changedNodes);
    }

    // No command runs while the change is being told (isExecuting)
    impl->isChanging = false;
    impl->isEmitting = true;

    QPointer<PDFContentEditSession> self(session);
    Q_EMIT session->modelChanged(change);

    if (!self)
    {
        // A slot has deleted the session
        return;
    }

    impl->isEmitting = false;

    if (!selection.isEmpty())
    {
        // Emitted last: a slot may delete the session
        Q_EMIT session->selectionChangeRequested(selection);
    }
}

PDFContentEditSession::PDFContentEditSession(PDFDocumentPointer document, PDFCMSPointer cms, QObject* parent) :
    QObject(parent),
    m_impl(std::make_unique<Impl>(std::move(document), std::move(cms)))
{
    QMutexLocker locker(&m_impl->shared->mutex);
    m_impl->shared->session = this;
}

PDFContentEditSession::~PDFContentEditSession()
{
    // The running builds are canceled and not waited for. No task posts to this object any more:
    // the pointer is cleared under the mutex a task holds while it posts.
    m_impl->shared->control.cancel();

    QMutexLocker locker(&m_impl->shared->mutex);
    m_impl->shared->session = nullptr;
}

const PDFDocument* PDFContentEditSession::getDocument() const
{
    return m_impl->document.data();
}

PDFContentContainerPointer PDFContentEditSession::getContainer(const PDFContentContainerKey& key) const
{
    auto it = m_impl->containers.find(key);
    return it != m_impl->containers.end() ? it->second : PDFContentContainerPointer();
}

PDFContentContainerKey PDFContentEditSession::getPageKey(PDFInteger pageIndex) const
{
    const PDFDocument* document = m_impl->document.data();
    if (!document || pageIndex < 0 || pageIndex >= PDFInteger(document->getCatalog()->getPageCount()))
    {
        return PDFContentContainerKey();
    }

    return PDFContentContainerKey::createPage(pageIndex, document->getCatalog()->getPage(size_t(pageIndex))->getPageReference());
}

void PDFContentEditSession::requestContainer(const PDFContentContainerKey& key)
{
    Impl* impl = m_impl.get();

    if (impl->buildingKeys.count(key))
    {
        // A worker builds it already: its one answer is the answer of this request too
        return;
    }

    const quint64 requestId = impl->nextRequestId++;

    Impl::Request request;
    request.key = key;

    PDFContentResolvedStatePointer initialState;
    PDFInteger pageIndex = -1;
    PDFObject callerResources;

    if (!impl->containers.count(key) && impl->getBuildInput(key, &initialState, &pageIndex, &callerResources, &request.errorText))
    {
        request.isBuilding = true;
        impl->requests[requestId] = std::move(request);
        impl->buildingKeys[key] = requestId;

        // The task co-owns everything it reads; it never touches the session. A lambda: the
        // body of a task of a thread pool; its "context object" is the shared data, whose
        // pointer to the session is cleared by the destructor of the session.
        auto task = [shared = impl->shared, caches = impl->caches, document = impl->document, cms = impl->cms, key, initialState, pageIndex, callerResources, requestId]() mutable
        {
            PDFContentBuildResult result = Impl::build(document.data(), cms.data(), &caches->fontCache, key, initialState, pageIndex, callerResources, &shared->control);

            {
                QMutexLocker locker(&shared->mutex);
                if (shared->session)
                {
                    shared->containerResults[requestId] = std::move(result);

                    // Posted event: the session cannot be destroyed while the mutex is held,
                    // a destroyed session drops its posted events
                    PDFThreadAnnotations::happensBefore(shared.get());
                    PDFThreadAnnotations::TransportScope transportScope;
                    QMetaObject::invokeMethod(shared->session, "onContainerBuilt", Qt::QueuedConnection, Q_ARG(quint64, requestId));
                }
            }

            // The result (when nobody took it) and the co-owned data die before the task ends
            result = PDFContentBuildResult();
            initialState.reset();
            callerResources = PDFObject();
            document.clear();
            cms.clear();
            caches.reset();
            shared.reset();
        };

        PDFExecutionPolicy::startTask(QThreadPool::globalInstance(), std::move(task));
        return;
    }

    // No worker is needed: the container is loaded (no error text), or it cannot be built. The
    // answer still comes from the event loop.
    impl->requests[requestId] = std::move(request);
    QMetaObject::invokeMethod(this, "onContainerBuilt", Qt::QueuedConnection, Q_ARG(quint64, requestId));
}

bool PDFContentEditSession::loadContainer(const PDFContentContainerKey& key, const PDFOperationControl* control, QString* errorText)
{
    Impl* impl = m_impl.get();

    if (impl->containers.count(key))
    {
        return true;
    }

    PDFContentResolvedStatePointer initialState;
    PDFInteger pageIndex = -1;
    PDFObject callerResources;
    QString text;

    if (impl->getBuildInput(key, &initialState, &pageIndex, &callerResources, &text))
    {
        PDFContentBuildResult result = Impl::build(impl->document.data(), impl->cms.data(), &impl->caches->fontCache, key, initialState, pageIndex, callerResources, control);
        if (result.container)
        {
            // FX10: the text is decoded through the replaced objects before the container is stored
            PDFContentEditSessionReplacedHelper::refreshBuiltContainer(this, &result);
            impl->storeContainer(result);
            return true;
        }

        text = Impl::getFailureText(result);
    }

    if (errorText)
    {
        *errorText = text;
    }
    return false;
}

bool PDFContentEditSession::execute(const PDFContentCommandPointer& command, QString* errorText)
{
    Impl* impl = m_impl.get();

    if (!command)
    {
        if (errorText)
        {
            *errorText = tr("There is no change to apply.");
        }
        return false;
    }

    if (isExecuting())
    {
        if (errorText)
        {
            *errorText = tr("Another change of the content is in progress.");
        }
        return false;
    }

    impl->isChanging = true;
    impl->containerJournal.clear();
    impl->isStructureJournaled = false;
    impl->structureBefore = nullptr;
    impl->nodeIdCounterBefore = impl->nodeIdCounter;
    const PDFInteger nextObjectNumberBefore = impl->nextObjectNumber;

    QString text;
    const bool isApplied = command->apply(this, &text);

    if (!isApplied)
    {
        // The new objects of a refused command go with it: nothing of the model refers to them
        // (the versions it computed are dropped), and their numbers are given again
        for (PDFInteger objectNumber = nextObjectNumberBefore; objectNumber < impl->nextObjectNumber; ++objectNumber)
        {
            impl->newObjects.erase(PDFObjectReference(objectNumber, NEW_OBJECT_GENERATION));
        }
        impl->nextObjectNumber = nextObjectNumberBefore;

        // A refused command leaves the model unchanged; whatever it has set nevertheless is put back
        for (auto it = impl->containerJournal.rbegin(); it != impl->containerJournal.rend(); ++it)
        {
            if (it->second)
            {
                impl->containers[it->first] = it->second;
            }
            else
            {
                impl->containers.erase(it->first);
            }
        }
        if (impl->isStructureJournaled)
        {
            impl->structure = impl->structureBefore;
        }
        impl->nodeIdCounter = impl->nodeIdCounterBefore;
    }

    if (!isApplied)
    {
        impl->containerJournal.clear();
        impl->isStructureJournaled = false;
        impl->structureBefore = nullptr;
        impl->isChanging = false;

        if (errorText)
        {
            *errorText = !text.isEmpty() ? text : tr("The change was refused.");
        }
        return false;
    }

    // The versions the command has replaced are still held by the journal here: a command, which
    // is merged into the previous one by the push, finds the version between the two alive
    // (the commands keep differences and weak pointers, never the versions themselves)
    impl->undoStack.push(command);

    impl->containerJournal.clear();
    impl->isStructureJournaled = false;
    impl->structureBefore = nullptr;

    // The new objects of the undone commands the push has dropped: nothing refers to them
    for (const PDFObjectReference& reference : impl->undoStack.takeDroppedNewObjects())
    {
        impl->newObjects.erase(reference);
    }

    // The model is in its new state: the signals are the last thing done
    const PDFContentChange change = command->getChange();
    Impl::emitModelChanged(this, change, false);
    return true;
}

std::optional<PDFInteger> PDFContentEditSession::undo()
{
    Impl* impl = m_impl.get();

    if (isExecuting())
    {
        return std::nullopt;
    }

    const PDFContentUndoStack::Step* step = impl->undoStack.getUndoStep();
    if (!step || step->commands.empty())
    {
        return std::nullopt;
    }

    // The commands are co-owned for the time of the change
    const std::vector<PDFContentCommandPointer> commands = step->commands;
    const PDFInteger pageIndex = commands.front()->getPageIndex();

    impl->isChanging = true;

    PDFContentChange change;
    for (auto it = commands.rbegin(); it != commands.rend(); ++it)
    {
        (*it)->revert(this);
        Impl::addChange(&change, (*it)->getChange());
    }

    // The journal is for a refused command only: the versions the step has replaced are let go
    // (a command keeps the difference of a version, the session must not keep the version)
    impl->containerJournal.clear();
    impl->isStructureJournaled = false;
    impl->structureBefore = nullptr;

    impl->undoStack.moveToPreviousStep();

    Impl::emitModelChanged(this, change, true);
    return pageIndex;
}

std::optional<PDFInteger> PDFContentEditSession::redo()
{
    Impl* impl = m_impl.get();

    if (isExecuting())
    {
        return std::nullopt;
    }

    const PDFContentUndoStack::Step* step = impl->undoStack.getRedoStep();
    if (!step || step->commands.empty())
    {
        return std::nullopt;
    }

    const std::vector<PDFContentCommandPointer> commands = step->commands;
    const PDFInteger pageIndex = commands.front()->getPageIndex();

    impl->isChanging = true;

    PDFContentChange change;
    for (const PDFContentCommandPointer& command : commands)
    {
        // The model is in the state the command was applied to first, so it cannot refuse
        QString text;
        if (command->apply(this, &text))
        {
            Impl::addChange(&change, command->getChange());
        }
    }

    // As in undo: the versions the step has replaced are let go
    impl->containerJournal.clear();
    impl->isStructureJournaled = false;
    impl->structureBefore = nullptr;

    impl->undoStack.moveToNextStep();

    Impl::emitModelChanged(this, change, true);
    return pageIndex;
}

bool PDFContentEditSession::isExecuting() const
{
    return m_impl->isChanging || m_impl->isEmitting;
}

PDFContentUndoStack* PDFContentEditSession::getUndoStack()
{
    return &m_impl->undoStack;
}

const PDFContentUndoStack* PDFContentEditSession::getUndoStack() const
{
    return &m_impl->undoStack;
}

PDFContentStructureModelPointer PDFContentEditSession::getStructure() const
{
    return m_impl->structure;
}

void PDFContentEditSession::requestStructure()
{
    Impl* impl = m_impl.get();

    if (impl->structureRequest != 0)
    {
        // The one answer of the running request is the answer of this one too
        return;
    }

    const quint64 requestId = impl->nextRequestId++;
    impl->structureRequest = requestId;

    if (impl->structure || !impl->document)
    {
        // Nothing to read: the answer still comes from the event loop
        QMetaObject::invokeMethod(this, "onStructureRead", Qt::QueuedConnection, Q_ARG(quint64, requestId));
        return;
    }

    // See requestContainer: the task co-owns what it reads and never touches the session
    auto task = [shared = impl->shared, document = impl->document, requestId]() mutable
    {
        PDFContentStructureModelPointer model = PDFContentStructureModel::read(document.data(), &shared->control);

        {
            QMutexLocker locker(&shared->mutex);
            if (shared->session)
            {
                shared->structureResults[requestId] = std::move(model);

                PDFThreadAnnotations::happensBefore(shared.get());
                PDFThreadAnnotations::TransportScope transportScope;
                QMetaObject::invokeMethod(shared->session, "onStructureRead", Qt::QueuedConnection, Q_ARG(quint64, requestId));
            }
        }

        model.reset();
        document.clear();
        shared.reset();
    };

    PDFExecutionPolicy::startTask(QThreadPool::globalInstance(), std::move(task));
}

bool PDFContentEditSession::loadStructure(const PDFOperationControl* control)
{
    Impl* impl = m_impl.get();

    if (impl->structure)
    {
        // A loaded model may hold work: it is never replaced by a reading
        return true;
    }

    PDFContentStructureModelPointer model = PDFContentStructureModel::read(impl->document.data(), control);
    if (!model)
    {
        return false;
    }

    impl->structure = std::move(model);
    return true;
}

PDFContentEditSnapshotPointer PDFContentEditSession::createSnapshot()
{
    Impl* impl = m_impl.get();

    std::shared_ptr<PDFContentEditSnapshot> snapshot = std::make_shared<PDFContentEditSnapshot>();
    snapshot->revision = ++impl->snapshotRevision;

    const std::set<PDFContentContainerKey> changedKeys = impl->getChangedKeys();
    for (const PDFContentContainerKey& key : changedKeys)
    {
        snapshot->containers[key] = impl->containers[key];
    }

    if (impl->structure && impl->structure->isModified())
    {
        snapshot->structure = impl->structure;
    }

    snapshot->dirtyPages = getDirtyPages();
    snapshot->newObjects = impl->newObjects;

    // FX10: the replaced objects - of the document with the object of the document they replace (the writer checks
    // it), a replaced new object as the new object it is now
    for (const auto& item : impl->replacedObjects)
    {
        if (item.first.generation == NEW_OBJECT_GENERATION)
        {
            auto it = snapshot->newObjects.find(item.first);
            if (it != snapshot->newObjects.end())
            {
                it->second = item.second;
            }
        }
        else if (impl->document)
        {
            snapshot->replacedObjects[item.first] = PDFContentReplacedObject{ item.second, impl->document->getObjectByReference(item.first) };
        }
    }

    // FX10 (R9-16): one font object per fallback font - every older version, which the session still has, is written
    // as its newest version (the provider is not created for a session, which never typed)
    if (impl->fontProvider)
    {
        for (const auto& item : impl->fontProvider->getVersionMap(this))
        {
            if (snapshot->newObjects.count(item.first) && snapshot->newObjects.count(item.second))
            {
                snapshot->fontVersions[item.first] = item.second;
            }
        }
    }
    return snapshot;
}

std::vector<PDFInteger> PDFContentEditSession::getDirtyPages() const
{
    std::set<PDFContentContainerKey> keys = m_impl->getChangedKeys();
    if (!m_impl->replacedObjects.empty())
    {
        // FX10: the loaded containers, which show a font of the table, are changed by it (the page of a form through
        // the walk of getDirtyPages)
        // the walk of getDirtyPages). R12-8: a container is walked once per version of it and of the table.
        std::optional<std::set<PDFObjectReference>> references;
        std::map<PDFContentContainerKey, std::pair<quint64, bool>>& cache = m_impl->fontShowingContainers;
        for (const auto& item : m_impl->containers)
        {
            if (!item.second || keys.count(item.first))
            {
                continue;
            }

            auto it = cache.find(item.first);
            if (it == cache.end() || it->second.first != item.second->getVersion())
            {
                if (!references)
                {
                    references = getReplacedReferences();
                }
                const bool isShowing = PDFContentEditSessionReplacedHelper::showsChangedFont(this, *item.second, *references);
                it = cache.insert_or_assign(item.first, std::make_pair(item.second->getVersion(), isShowing)).first;
            }
            if (it->second.second)
            {
                keys.insert(item.first);
            }
        }
    }
    return m_impl->getDirtyPages(keys);
}

void PDFContentEditSession::setContainer(const PDFContentContainerPointer& container)
{
    Impl* impl = m_impl.get();

    // Only a command inside of apply or revert changes the model
    Q_ASSERT(impl->isChanging);
    if (!container || !impl->isChanging)
    {
        return;
    }

    const PDFContentContainerKey key = container->getKey();
    auto it = impl->containers.find(key);
    impl->containerJournal.emplace_back(key, it != impl->containers.end() ? it->second : PDFContentContainerPointer());
    impl->containers[key] = container;
}

void PDFContentEditSession::setStructure(const PDFContentStructureModelPointer& structure)
{
    Impl* impl = m_impl.get();

    Q_ASSERT(impl->isChanging);
    if (!impl->isChanging)
    {
        return;
    }

    if (!impl->isStructureJournaled)
    {
        impl->isStructureJournaled = true;
        impl->structureBefore = impl->structure;
    }

    impl->structure = structure;
}

PDFContentNodeId PDFContentEditSession::allocateNodeId()
{
    return PDFContentNodeId{ m_impl->nodeIdCounter++ };
}

quint64 PDFContentEditSession::getNodeIdCounter() const
{
    return m_impl->nodeIdCounter;
}

void PDFContentEditSession::setNodeIdCounter(quint64 counter)
{
    // The identifiers of the session never go below their first one (the builder's are below)
    m_impl->nodeIdCounter = qMax(counter, FIRST_SESSION_NODE_ID);
}

PDFObjectReference PDFContentEditSession::addNewObject(const PDFObject& object)
{
    // The reserved generation: no reference of the document, also not one to an object, which
    // does not exist, can be taken for a new object of the session
    const PDFObjectReference reference(m_impl->nextObjectNumber++, NEW_OBJECT_GENERATION);
    m_impl->newObjects[reference] = object;
    return reference;
}

PDFObject PDFContentEditSession::getNewObject(PDFObjectReference reference) const
{
    auto it = m_impl->newObjects.find(reference);
    return it != m_impl->newObjects.end() ? it->second : PDFObject();
}

PDFInteger PDFContentEditSession::getNextNewObjectNumber() const
{
    return m_impl->nextObjectNumber;
}

void PDFContentEditSession::removeNewObject(PDFObjectReference reference)
{
    // The number is never given again: a snapshot made earlier may still name the object
    m_impl->newObjects.erase(reference);
}

PDFContentFontProvider* PDFContentEditSession::getFontProvider() const
{
    // Stage E2, P21: created at the first use (a session, which never types, needs no system font)
    if (!m_impl->fontProvider)
    {
        m_impl->fontProvider = std::make_unique<PDFContentFontProvider>(m_impl->document.data());
    }
    return m_impl->fontProvider.get();
}

void PDFContentEditSession::setScriptName(const QString& name, const PDFContentNodeReference& node)
{
    m_impl->scriptNames[name] = node;
}

PDFContentNodeReference PDFContentEditSession::getScriptName(const QString& name) const
{
    auto it = m_impl->scriptNames.find(name);
    return it != m_impl->scriptNames.end() ? it->second : PDFContentNodeReference();
}

void PDFContentEditSession::clearScriptNames()
{
    m_impl->scriptNames.clear();
}

bool PDFContentEditSession::isNodeLocked(const PDFContentNodeReference& node) const
{
    return m_impl->lockedNodes.count(node) > 0;
}

void PDFContentEditSession::setNodeLocked(const PDFContentNodeReference& node, bool locked)
{
    if (!node.isValid())
    {
        return;
    }

    const bool isChanged = locked ? m_impl->lockedNodes.insert(node).second : m_impl->lockedNodes.erase(node) > 0;
    if (isChanged)
    {
        // Emitted last: a slot may delete the session
        Q_EMIT editorStateChanged(node);
    }
}

bool PDFContentEditSession::isNodeHidden(const PDFContentNodeReference& node) const
{
    return m_impl->hiddenNodes.count(node) > 0;
}

void PDFContentEditSession::setNodeHidden(const PDFContentNodeReference& node, bool hidden)
{
    if (!node.isValid())
    {
        return;
    }

    const bool isChanged = hidden ? m_impl->hiddenNodes.insert(node).second : m_impl->hiddenNodes.erase(node) > 0;
    if (isChanged)
    {
        // Emitted last: a slot may delete the session
        Q_EMIT editorStateChanged(node);
    }
}

/// The batch calls of the state of the editor (setNodesLocked, setNodesHidden)
class PDFContentEditSessionStateHelper
{
public:
    PDFContentEditSessionStateHelper() = delete;

    /// Gives the nodes the state (inserts them into / erases them from \p nodesWithState) and
    /// returns what editorStateChanged tells: per container with a changed node the node itself,
    /// when it is the only one, else the container with a node, which is not valid. Cost: one
    /// operation on the set per node, one on the map of the containers per changed node.
    static std::vector<PDFContentNodeReference> setState(std::set<PDFContentNodeReference>& nodesWithState, const std::vector<PDFContentNodeReference>& nodes, bool state)
    {
        std::map<PDFContentContainerKey, std::pair<size_t, PDFContentNodeReference>> changed;
        for (const PDFContentNodeReference& node : nodes)
        {
            if (!node.isValid())
            {
                continue;
            }

            const bool isChanged = state ? nodesWithState.insert(node).second : nodesWithState.erase(node) > 0;
            if (isChanged)
            {
                std::pair<size_t, PDFContentNodeReference>& item = changed[node.container];
                if (item.first++ == 0)
                {
                    item.second = node;
                }
            }
        }

        std::vector<PDFContentNodeReference> result;
        result.reserve(changed.size());
        for (const auto& item : changed)
        {
            result.push_back(item.second.first == 1 ? item.second.second : PDFContentNodeReference{ item.first, PDFContentNodeId() });
        }
        return result;
    }
};

void PDFContentEditSession::setNodesLocked(const std::vector<PDFContentNodeReference>& nodes, bool locked)
{
    const std::vector<PDFContentNodeReference> told = PDFContentEditSessionStateHelper::setState(m_impl->lockedNodes, nodes, locked);

    // Emitted last, once per container: a slot may delete the session
    const QPointer<PDFContentEditSession> guard(this);
    for (const PDFContentNodeReference& reference : told)
    {
        if (!guard)
        {
            break;
        }
        Q_EMIT editorStateChanged(reference);
    }
}

void PDFContentEditSession::setNodesHidden(const std::vector<PDFContentNodeReference>& nodes, bool hidden)
{
    const std::vector<PDFContentNodeReference> told = PDFContentEditSessionStateHelper::setState(m_impl->hiddenNodes, nodes, hidden);

    // Emitted last, once per container: a slot may delete the session
    const QPointer<PDFContentEditSession> guard(this);
    for (const PDFContentNodeReference& reference : told)
    {
        if (!guard)
        {
            break;
        }
        Q_EMIT editorStateChanged(reference);
    }
}

void PDFContentEditSession::onContainerBuilt(quint64 requestId)
{
    Impl* impl = m_impl.get();

    auto itRequest = impl->requests.find(requestId);
    if (itRequest == impl->requests.end())
    {
        // An outdated answer
        return;
    }

    const Impl::Request request = std::move(itRequest->second);
    impl->requests.erase(itRequest);

    QString errorText = request.errorText;
    std::vector<PDFContentContainerKey> nestedForms;

    if (request.isBuilding)
    {
        impl->buildingKeys.erase(request.key);

        PDFContentBuildResult result;
        {
            QMutexLocker locker(&impl->shared->mutex);
            PDFThreadAnnotations::happensAfter(impl->shared.get());

            auto itResult = impl->shared->containerResults.find(requestId);
            if (itResult != impl->shared->containerResults.end())
            {
                result = std::move(itResult->second);
                impl->shared->containerResults.erase(itResult);
            }
        }

        if (result.container)
        {
            // FX10: the text is decoded through the replaced objects before the container is stored
            if (!impl->containers.count(request.key))
            {
                PDFContentEditSessionReplacedHelper::refreshBuiltContainer(this, &result);
            }

            // A container loaded in this thread meanwhile stays (it may hold work)
            impl->storeContainer(result);
            nestedForms = result.usedForms;
        }
        else if (!impl->containers.count(request.key))
        {
            errorText = Impl::getFailureText(result);
        }
    }

    const bool isLoaded = impl->containers.count(request.key) > 0;

    if (isLoaded)
    {
        // The forms of the container are queued too, each once (a form, which is loaded, being
        // built or too deep, is not)
        for (const PDFContentContainerKey& formKey : nestedForms)
        {
            PDFInteger pageIndex = -1;
            int depth = 0;
            if (!impl->containers.count(formKey) && !impl->buildingKeys.count(formKey) &&
                impl->getPlace(formKey, &pageIndex, &depth) && depth <= MAXIMUM_CONTAINER_NESTING)
            {
                requestContainer(formKey);
            }
        }
    }

    // Emitted last: a slot may delete the session
    if (isLoaded)
    {
        Q_EMIT containerLoaded(request.key);
    }
    else
    {
        Q_EMIT containerFailed(request.key, !errorText.isEmpty() ? errorText : tr("The content cannot be loaded."));
    }
}

void PDFContentEditSession::onStructureRead(quint64 requestId)
{
    Impl* impl = m_impl.get();

    if (impl->structureRequest != requestId)
    {
        // An outdated answer
        return;
    }
    impl->structureRequest = 0;

    PDFContentStructureModelPointer model;
    {
        QMutexLocker locker(&impl->shared->mutex);
        PDFThreadAnnotations::happensAfter(impl->shared.get());

        auto itResult = impl->shared->structureResults.find(requestId);
        if (itResult != impl->shared->structureResults.end())
        {
            model = std::move(itResult->second);
            impl->shared->structureResults.erase(itResult);
        }
    }

    // A model loaded in this thread meanwhile stays (it may hold work)
    if (!impl->structure && model)
    {
        impl->structure = std::move(model);
    }

    if (impl->structure)
    {
        // Emitted last: a slot may delete the session
        Q_EMIT structureLoaded();
    }
}

}   // namespace pdf

#include "moc_pdfcontenteditsession.cpp"
