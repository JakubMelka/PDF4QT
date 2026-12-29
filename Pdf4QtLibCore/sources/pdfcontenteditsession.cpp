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
#include "pdfcontentcommands_layers.h"
#include "pdfcontentcommands_structure.h"
#include "pdfcontentfonts.h"
#include "pdfcontentfragment.h"
#include "pdfcontentfragmenttranslator.h"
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
#include <limits>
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
    std::map<quint64, PDFContentLayersModelPointer> layersResults;              ///< Stage E4: request -> layers model (nullptr: canceled)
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

    struct ReadingDocument;

    /// A request of a container, whose answer comes from the event loop
    struct Request
    {
        PDFContentContainerKey key;
        bool isBuilding = false;    ///< A worker builds the container
        QString errorText;          ///< No worker: the reason of the failure (empty: the container is loaded)
        std::shared_ptr<const ReadingDocument> reading;     ///< CLF2: a worker builds a container of a new object from this reading document (onContainerBuilt translates its references back)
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

    /// The containers, which differ from the content of the document (a read-only container never does). The
    /// reference is valid until the next call and the next change of a container.
    const std::set<PDFContentContainerKey>& getChangedKeys() const
    {
        // R12-8: isUnchanged walks the whole tree; it is asked once per version of a container (the dirty pages are
        // asked after every command, and most containers keep their version). PF: the set is kept, and a call
        // looks only at the containers stored, replaced or dropped since the last one (markContainerChanged) - not
        // at every loaded container.
        for (const PDFContentContainerKey& key : changedDirtyKeys)
        {
            ++containerScanCount;

            auto itContainer = containers.find(key);
            if (itContainer == containers.end() || !itContainer->second || itContainer->second->isReadOnly())
            {
                changedKeySet.erase(key);
                continue;
            }

            const PDFContentContainer& container = *itContainer->second;
            auto it = unchangedContainers.find(key);
            if (it == unchangedContainers.end() || it->second.first != container.getVersion())
            {
                it = unchangedContainers.insert_or_assign(key, std::make_pair(container.getVersion(), container.isUnchanged())).first;
            }

            if (it->second.second)
            {
                changedKeySet.erase(key);
            }
            else
            {
                changedKeySet.insert(key);
            }
        }
        changedDirtyKeys.clear();

        return changedKeySet;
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
            // Used container -> the loaded containers, which use it (PF: kept for the form uses as they are - the
            // trees of the loaded containers are not walked for every call)
            const std::map<PDFContentContainerKey, std::vector<PDFContentContainerKey>>& users = getContainerUsers();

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
        markContainerChanged(key);
        registerUses(*result.container, result);
    }

    // ---- PF (stage E2, the cost of a command): the form uses of the loaded containers ----
    //
    // Who draws a form is asked after every command: by the command itself (getFormPath: its place for the undo
    // step and for the identifiers of a script) and by the views (getDirtyPages: the pages of a changed form). Both
    // walked the trees of the loaded containers for it, so a command in a form cost the nodes of the whole session.
    // The form uses of a container are kept for its version instead (one walk of a tree per version asked about),
    // and what is computed from the uses of all containers - the paths and the users - is kept as long as no
    // container was loaded or dropped and no version has other uses than the one before. The set of the changed
    // containers (getChangedKeys) is kept the same way.
    //
    // Everything here is a cache of the thread of the session (the session has one thread); the containers are
    // changed at four places only (storeContainer, setContainer and the two places of execute), each of which
    // names the key by markContainerChanged.

    /// The forms a loaded container draws, for one version of it
    struct FormUseList
    {
        quint64 version = 0;                                                        ///< PDFContentContainer::getVersion of the container the list was read from
        std::vector<std::pair<PDFContentContainerKey, PDFContentNodeId>> uses;      ///< getFormUses: each form once, in the order of the tree, with the node of its first use
    };

    /// The container of a key was stored, replaced or dropped: its form uses are read again by updateFormUses,
    /// and getChangedKeys asks again, whether it differs from the document
    void markContainerChanged(const PDFContentContainerKey& key)
    {
        formUseDirtyKeys.insert(key);
        changedDirtyKeys.insert(key);
    }

    /// Brings formUseLists to the loaded containers as they are now: the tree of a marked container is walked,
    /// when its version is another one than the version of its list (one number, one content). What was computed
    /// from the uses (the paths, the users) is forgotten, when a container has come or gone or the new version of
    /// one draws other forms, or the same ones by other nodes or in another order.
    void updateFormUses() const
    {
        if (formUseDirtyKeys.empty())
        {
            return;
        }

        bool isChanged = false;
        for (const PDFContentContainerKey& key : formUseDirtyKeys)
        {
            ++containerScanCount;

            auto itContainer = containers.find(key);
            auto itList = formUseLists.find(key);
            if (itContainer == containers.end() || !itContainer->second)
            {
                if (itList != formUseLists.end())
                {
                    formUseLists.erase(itList);
                    isChanged = true;
                }
                continue;
            }

            const PDFContentContainer& container = *itContainer->second;
            if (itList != formUseLists.end() && itList->second.version == container.getVersion())
            {
                continue;
            }

            FormUseList list;
            list.version = container.getVersion();
            for (const auto& use : getFormUses(container))
            {
                list.uses.emplace_back(use.first, use.second->getId());
            }

            if (itList == formUseLists.end())
            {
                formUseLists.emplace(key, std::move(list));
                isChanged = true;
            }
            else
            {
                isChanged = isChanged || itList->second.uses != list.uses;
                itList->second = std::move(list);
            }
        }
        formUseDirtyKeys.clear();

        if (isChanged)
        {
            formPaths.clear();
            containerUsers.clear();
            isContainerUsersValid = false;
        }
    }

    /// Used container -> the loaded containers, which use it: the forms by the nodes of the containers as they are
    /// now, the cells of the tiling patterns as they were used, when the container was loaded (usedPatterns). In
    /// the order of the keys of the users; kept until the form uses change (updateFormUses).
    const std::map<PDFContentContainerKey, std::vector<PDFContentContainerKey>>& getContainerUsers() const
    {
        updateFormUses();

        if (!isContainerUsersValid)
        {
            containerUsers.clear();
            for (const auto& item : formUseLists)
            {
                // A read of a kept list counts as a look (getContainerScanCount)
                ++containerScanCount;

                for (const auto& use : item.second.uses)
                {
                    containerUsers[use.first].push_back(item.first);
                }

                auto itPatterns = usedPatterns.find(item.first);
                if (itPatterns != usedPatterns.end())
                {
                    for (const PDFContentContainerKey& patternKey : itPatterns->second)
                    {
                        containerUsers[patternKey].push_back(item.first);
                    }
                }
            }
            isContainerUsersValid = true;
        }

        return containerUsers;
    }

    /// The key of a page of the document (PDFContentEditSession::getPageKey)
    PDFContentContainerKey getPageKey(PDFInteger pageIndex) const
    {
        if (!document || pageIndex < 0 || pageIndex >= PDFInteger(document->getCatalog()->getPageCount()))
        {
            return PDFContentContainerKey();
        }

        return PDFContentContainerKey::createPage(pageIndex, document->getCatalog()->getPage(size_t(pageIndex))->getPageReference());
    }

    /// PDFContentEditSession::getFormPath: the answer kept for the form uses as they are, else computed by
    /// findFormPath and kept (also the answer "no page reaches it")
    bool getFormPath(const PDFContentContainerKey& key, PDFInteger* pageIndex, std::vector<PDFContentNodeId>* path) const
    {
        updateFormUses();

        auto it = formPaths.find(key);
        if (it == formPaths.end())
        {
            std::pair<PDFInteger, std::vector<PDFContentNodeId>> found(-1, std::vector<PDFContentNodeId>());
            if (!findFormPath(key, &found.first, &found.second))
            {
                found.first = -1;
                found.second.clear();
            }
            it = formPaths.emplace(key, std::move(found)).first;
        }

        *pageIndex = it->second.first;
        *path = it->second.second;
        return it->second.first >= 0;
    }

    /// The page and the path of the form uses, which lead to a form, through the form uses of the loaded
    /// containers (formUseLists, brought up to date by the caller): the first loaded page (by its index), which
    /// reaches the form within the depth limit of the session, with the shortest path from that page (the first
    /// one in the order of the content).
    ///
    /// Each page is walked breadth first, so a form is first reached at its smallest depth from that page. One
    /// map for the whole walk keeps the smallest depth a form was entered with: a form is entered again only from
    /// a smaller depth (another page may reach it at a smaller depth than the one, where an earlier page met the
    /// limit of the nesting - it is found from that page then). So a form is entered at most
    /// MAXIMUM_CONTAINER_NESTING times, and the work is bounded by that number times the form uses of the loaded
    /// containers; the result does not depend on the order, in which the pages reach a form. A form drawing
    /// itself is entered once from each depth at most (the map), a form drawn by two pages belongs to the first.
    bool findFormPath(const PDFContentContainerKey& key, PDFInteger* pageIndex, std::vector<PDFContentNodeId>* path) const
    {
        struct Item
        {
            PDFContentContainerKey key;
            std::vector<PDFContentNodeId> path;
        };

        // The smallest depth (the length of the path) each form was entered with
        std::map<PDFContentContainerKey, size_t> enteredDepths;

        // The loaded pages in the order of their indices: the keys of the kind Page come first in the order of
        // the keys, by their page index (a container kept under another key than the one of its page is no page
        // of the walk)
        for (auto itPage = formUseLists.cbegin(); itPage != formUseLists.cend() && itPage->first.kind == PDFContentContainerKey::Kind::Page; ++itPage)
        {
            const PDFContentContainerKey& pageKey = itPage->first;
            if (pageKey != getPageKey(pageKey.pageIndex))
            {
                continue;
            }

            // Breadth first: the items in the order of their depth
            std::vector<Item> queue = { Item{ pageKey, { } } };
            for (size_t head = 0; head < queue.size(); ++head)
            {
                const Item item = std::move(queue[head]);

                auto itList = formUseLists.find(item.key);
                if (itList == formUseLists.cend() || item.path.size() >= size_t(PDFContentEditSession::MAXIMUM_CONTAINER_NESTING))
                {
                    continue;
                }

                // A read of a kept list counts as a look (getContainerScanCount)
                ++containerScanCount;

                for (const auto& use : itList->second.uses)
                {
                    const PDFContentContainerKey& formKey = use.first;
                    const size_t depth = item.path.size() + 1;
                    auto it = enteredDepths.find(formKey);
                    if (it != enteredDepths.end() && it->second <= depth)
                    {
                        continue;
                    }
                    enteredDepths[formKey] = depth;

                    Item next{ formKey, item.path };
                    next.path.push_back(use.second);

                    if (formKey == key)
                    {
                        *pageIndex = pageKey.pageIndex;
                        *path = std::move(next.path);
                        return true;
                    }

                    queue.push_back(std::move(next));
                }
            }
        }

        return false;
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
    PDFContentLayersModelPointer layers;                                                ///< Stage E4: the layers model (nullptr, until it was read)

    /// Stage E4: the layer, which hides a node in the editor (PDFContentEditSession::getHidingLayer) - of the node or
    /// of its nearest ancestor, which is a marked content of a layer hidden in the editor (\p isLockingOnly false) or
    /// deleted with its content. Not deeper than the depth limit of a container.
    PDFObjectReference getHidingLayer(const PDFContentNodeReference& node, bool isLockingOnly) const;

    std::map<quint64, Request> requests;                        ///< The requests waiting for their answer
    std::map<PDFContentContainerKey, quint64> buildingKeys;     ///< Key -> the request, whose worker builds it
    quint64 structureRequest = 0;                               ///< The request of the structure, 0 = none
    quint64 layersRequest = 0;                                  ///< Stage E4: the request of the layers, 0 = none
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

    // ---- PF: the form uses of the loaded containers (updateFormUses) ----
    mutable std::map<PDFContentContainerKey, FormUseList> formUseLists;    ///< The form uses of every loaded container, after updateFormUses
    mutable std::set<PDFContentContainerKey> formUseDirtyKeys;             ///< The keys, whose container was stored, replaced or dropped since the last updateFormUses (markContainerChanged)
    mutable std::set<PDFContentContainerKey> changedKeySet;                ///< getChangedKeys: the containers, which differ from the document, as the last call left them
    mutable std::set<PDFContentContainerKey> changedDirtyKeys;             ///< The keys, whose container was stored, replaced or dropped since the last getChangedKeys (markContainerChanged)
    mutable quint64 containerScanCount = 0;                                ///< PDFContentEditSession::getContainerScanCount

    /// The answers of getFormPath for the form uses as they are (a page index -1: no loaded page reaches the form);
    /// cleared with every change of the form uses
    mutable std::map<PDFContentContainerKey, std::pair<PDFInteger, std::vector<PDFContentNodeId>>> formPaths;

    /// getContainerUsers for the form uses as they are
    mutable std::map<PDFContentContainerKey, std::vector<PDFContentContainerKey>> containerUsers;
    mutable bool isContainerUsersValid = false;

    quint64 replacedObjectsRevision = 0;                       ///< getReplacedObjectsRevision

    // ---- CLF (FX12 A.7, form half): the containers of the forms, which are new objects of the session ----

    /// A copy of the document with the replaced objects (getDocumentWithReplacedObjects), in which the new objects
    /// reachable from some forms are the objects (firstNumber + i, PDFContentEditSessionReadingHelper::READING_GENERATION)
    /// (provisional [i]), their values renumbered so: the builder reads a form of the session there (a provisional
    /// number is a number of the document too, so the new objects cannot be put there at their own references).
    /// Immutable once made (made in the thread of the session, read by the workers through a shared pointer).
    struct ReadingDocument
    {
        PDFDocumentPointer document;
        PDFInteger firstNumber = 0;
        std::vector<PDFObjectReference> provisional;
        std::map<PDFObjectReference, size_t> indices;      ///< A provisional reference -> its index in provisional
        quint64 newObjectsRevision = 0;
        quint64 replacedObjectsRevision = 0;
    };

    /// CLF2: what the build of a container of a new object needs - a plain value made in the thread of the session, which
    /// a worker reads only: the reading document, the key and the resources of the caller in its numbers
    struct NewBuildInput
    {
        std::shared_ptr<const ReadingDocument> reading;
        PDFContentContainerKey readingKey;
        PDFContentResolvedStatePointer initialState;
        PDFInteger pageIndex = -1;
        PDFObject callerResources;
    };

    quint64 newObjectsRevision = 0;                         ///< Changed with every change of newObjects
    std::shared_ptr<const ReadingDocument> readingDocument; ///< The last one made, for the revisions it was made for
    bool isNewFormLoadingEnabled = true;                    ///< CLF2 (RC3-2): loadNewForms requests the forms (off in the scratch session of PDFContentFragment::create)

    /// A form or a pattern cell, which is a new object of the session (a provisional reference)
    static bool isNewContainerKey(const PDFContentContainerKey& key)
    {
        return key.kind != PDFContentContainerKey::Kind::Page && key.reference.generation == PDFContentEditSession::NEW_OBJECT_GENERATION;
    }

    /// The reading document, in which every root (a provisional reference of an object of the session) is; the one
    /// made last, when the revisions of the new and of the replaced objects are those it was made for and it has
    /// every root, else a new one. nullptr, when a root is no object of the session or a limit is exceeded.
    std::shared_ptr<const ReadingDocument> getReadingDocument(const PDFContentEditSession* session, const std::vector<PDFObjectReference>& roots);

    /// CLF2: the input of the build of the container of a new object (isNewContainerKey); false with the reason. The use
    /// of the key must be registered (getBuildInput). The thread of the session.
    bool getNewBuildInput(const PDFContentEditSession* session, const PDFContentContainerKey& key, NewBuildInput* input, QString* errorText);

    /// CLF2: builds the container of a new object from its input, in the numbers of the reading document, with a font
    /// cache of its own (its numbers are not those of the document of the session). Any thread: reads its arguments only.
    static PDFContentBuildResult buildNew(const NewBuildInput& input, const PDFCMS* buildCms, const PDFOperationControl* control);

    /// CLF2: the result of buildNew with the provisional references back (PDFContentFragmentTranslator) and the key
    /// \p key, read-only with the issue PastedForm: shown, never changed, never written (the writer writes the new object
    /// itself). The result without a container, when the build has none.
    static PDFContentBuildResult translateNewResult(const PDFContentContainerKey& key, const ReadingDocument& reading, const PDFContentBuildResult& built);

    /// Registers the use \p use (a FormUse of \p container) of the form \p formKey, as registerUses does for a built one
    void registerNewUse(const PDFContentEditSession* session, const PDFContentContainer& container, const PDFContentNode& use, const PDFContentContainerKey& formKey);

    /// After a command: the forms, which are new objects named by a FormUse in the nodes of the change (added, changed,
    /// removed - the ones, which exist now), are registered and requested (each key once); the forms they use are
    /// queued by onContainerBuilt, as for a form of the document
    void loadNewForms(PDFContentEditSession* session, const PDFContentChange& change);

    /// CLF2: a worker hands its result to the session (under the mutex; nothing, when the session is gone): the queued
    /// call onContainerBuilt follows from the event loop of the session
    static void postContainerResult(PDFContentEditSessionShared* sharedData, quint64 requestId, PDFContentBuildResult result);

    std::set<PDFContentNodeReference> lockedNodes;
    std::set<PDFContentNodeReference> hiddenNodes;
    std::set<PDFObjectReference> hiddenLayers;      ///< Stage E4: the layers hidden in the editor (setLayerHidden)

    /// Fix wave E4 (FX28): every object an applied AssignLayer moved to another layer (PDFContentLayerCommands::
    /// getMovedObjects) -> the number of the applied commands, which moved it (PDFContentEditSnapshot::objectsMovedToLayers)
    std::map<PDFContentNodeReference, PDFInteger> movedToLayers;

    /// The objects of an applied (\p delta 1) or reverted (\p delta -1) command in movedToLayers
    void countMovedToLayers(const PDFContentCommandPointer& command, PDFInteger delta)
    {
        for (const PDFContentNodeReference& node : PDFContentLayerCommands::getMovedObjects(command))
        {
            PDFInteger& count = movedToLayers[node];
            count += delta;
            if (count <= 0)
            {
                movedToLayers.erase(node);
            }
        }
    }

    /// Stage E5 (pdfcontentcommands_structure.h, contract 1, "The facts of a run"): every element an applied MoveTag
    /// moved / an applied SetTagProperties changed, and every object an applied MarkArtifact marked -> the number of
    /// the applied commands, which did it (PDFContentEditSnapshot::tagsMoved, tagsChanged, objectsMarkedAsArtifacts)
    std::map<PDFContentStructureElementId, PDFInteger> movedTags;
    std::map<PDFContentStructureElementId, PDFInteger> changedTags;
    std::map<PDFContentNodeReference, PDFInteger> artifactObjects;

    /// The items of an applied (\p delta 1) or reverted (\p delta -1) command in one of the maps above
    template<typename Key>
    static void countItems(std::map<Key, PDFInteger>& counts, const std::vector<Key>& items, PDFInteger delta)
    {
        for (const Key& item : items)
        {
            PDFInteger& count = counts[item];
            count += delta;
            if (count <= 0)
            {
                counts.erase(item);
            }
        }
    }

    /// What an applied (\p delta 1) or reverted (\p delta -1) structure command did, in the maps above. Asked after
    /// the command was applied or reverted: it answers for the change it has made.
    void countStructureFacts(const PDFContentCommandPointer& command, PDFInteger delta)
    {
        countItems(movedTags, PDFContentStructureCommands::getMovedTags(command), delta);
        countItems(changedTags, PDFContentStructureCommands::getChangedTags(command), delta);
        countItems(artifactObjects, PDFContentStructureCommands::getArtifactObjects(command), delta);
    }

    /// The elements of \p counts, which are elements of the document in the model now: an element the session has
    /// added counts as added only, a removed one as removed only (contract 1)
    PDFInteger countDocumentElements(const std::map<PDFContentStructureElementId, PDFInteger>& counts) const
    {
        PDFInteger count = 0;
        for (const auto& item : counts)
        {
            const PDFContentStructureElement* element = structure ? structure->getElement(item.first) : nullptr;
            if (element && element->reference.isValid() && !element->isRemoved)
            {
                ++count;
            }
        }
        return count;
    }

    std::map<QString, PDFContentNodeReference> scriptNames;
    std::vector<QByteArray> scriptFiles;    ///< Stage E3: the files of a replayed script (setScriptFiles)

    // ---- a change in progress ----

    bool isChanging = false;    ///< A command is being applied or reverted
    bool isEmitting = false;    ///< modelChanged is being emitted

    /// The versions the model had before the command being applied changed them (execute puts
    /// them back, when the command is refused)
    std::vector<std::pair<PDFContentContainerKey, PDFContentContainerPointer>> containerJournal;
    PDFContentStructureModelPointer structureBefore;
    bool isStructureJournaled = false;
    PDFContentLayersModelPointer layersBefore;      ///< Stage E4: as structureBefore
    bool isLayersJournaled = false;
    quint64 nodeIdCounterBefore = 0;

    /// Forgets the journal of the structure and of the layers (the beginning and the end of a change)
    void clearModelJournal()
    {
        isStructureJournaled = false;
        structureBefore = nullptr;
        isLayersJournaled = false;
        layersBefore = nullptr;
    }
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

/// CLF (FX12 A.7, form half): the new objects of the session renumbered for a reading document
/// (PDFContentEditSession::Impl::ReadingDocument). A pasted fragment is hostile input: the walk has one visited map
/// for the whole walk, a depth limit, a limit of the values, of the objects and of the data of the streams it reaches.
///
/// Threads and ownership: static functions of the thread of the session; they read the session and return new values.
class PDFContentEditSessionReadingHelper
{
public:
    PDFContentEditSessionReadingHelper() = delete;

    /// Limits of one reading document: its new objects as the replaced objects of a session have them; the nesting
    /// and the count of the values renumbered as a fragment has them (PDFContentFragment::MAXIMUM_DEPTH,
    /// MAXIMUM_VALUES). CLF2 (RC3-1): the data of the streams the walk reaches, together, as a fragment has them
    /// (PDFContentFragment::MAXIMUM_DATA_SIZE: the new objects come from fragments) - the bytes are shared, not copied.
    static constexpr size_t MAXIMUM_OBJECTS = PDFContentEditSession::MAXIMUM_REPLACED_OBJECTS;
    static constexpr qsizetype MAXIMUM_DATA_SIZE = PDFContentFragment::MAXIMUM_DATA_SIZE;
    static constexpr int MAXIMUM_DEPTH = 256;
    static constexpr size_t MAXIMUM_VALUES = 2000000;

    /// CLF2 (RC3-3 a): the generation of the fresh objects of a reading document; only a reference of it is translated
    /// back (the rule in pdfcontentfragmenttranslator.h). Not NEW_OBJECT_GENERATION: a fresh reference, which is left in
    /// a loaded object (the resources of a Type 3 font), is then no provisional reference for the session either.
    static constexpr PDFInteger READING_GENERATION = 65534;

    /// One walk: the new objects met so far in the order of their meeting (the index i is the fresh reference
    /// (firstNumber + i, READING_GENERATION)), the visited map, the count of the values and of the data of the streams
    struct Walk
    {
        const PDFContentEditSession* session = nullptr;
        PDFInteger firstNumber = 0;
        std::vector<PDFObjectReference> provisional;
        std::map<PDFObjectReference, size_t> indices;
        size_t valueCount = 0;
        qsizetype dataSize = 0;
        bool isFailed = false;
    };

    /// The value with every reference of a new object of the session replaced by its fresh reference (an object met
    /// for the first time is added to the walk: an object, which names itself, is added once); a provisional reference,
    /// which names no object of the session, becomes null (its number names an object of the document). A reference of
    /// the document stays.
    static PDFObject renumber(const PDFObject& value, int depth, Walk* walk)
    {
        if (walk->isFailed || depth > MAXIMUM_DEPTH || ++walk->valueCount > MAXIMUM_VALUES)
        {
            walk->isFailed = true;
            return PDFObject();
        }

        switch (value.getType())
        {
            case PDFObject::Type::Reference:
            {
                const PDFObjectReference reference = value.getReference();
                if (reference.generation != PDFContentEditSession::NEW_OBJECT_GENERATION)
                {
                    return value;
                }

                auto it = walk->indices.find(reference);
                if (it == walk->indices.end())
                {
                    if (walk->session->getObjectByReference(reference).isNull())
                    {
                        return PDFObject();
                    }
                    if (walk->provisional.size() >= MAXIMUM_OBJECTS)
                    {
                        walk->isFailed = true;
                        return PDFObject();
                    }
                    it = walk->indices.emplace(reference, walk->provisional.size()).first;
                    walk->provisional.push_back(reference);
                }
                return PDFObject::createReference(PDFObjectReference(walk->firstNumber + PDFInteger(it->second), READING_GENERATION));
            }

            case PDFObject::Type::Array:
            {
                const PDFArray* array = value.getArray();
                PDFArrayBuilder builder;
                for (size_t i = 0; i < array->getCount(); ++i)
                {
                    builder.appendItem(renumber(array->getItem(i), depth + 1, walk));
                }
                return PDFObject::createArray(std::move(builder));
            }

            case PDFObject::Type::Dictionary:
            case PDFObject::Type::Stream:
            {
                const PDFDictionary* dictionary = value.isDictionary() ? value.getDictionary() : value.getStream()->getDictionary();
                if (value.isStream())
                {
                    walk->dataSize += value.getStream()->getContent()->size();
                    if (walk->dataSize > MAXIMUM_DATA_SIZE)
                    {
                        walk->isFailed = true;
                        return PDFObject();
                    }
                }

                PDFDictionaryBuilder builder;
                for (size_t i = 0; i < dictionary->getCount(); ++i)
                {
                    builder.addEntry(dictionary->getKey(i), renumber(dictionary->getValue(i), depth + 1, walk));
                }
                if (value.isDictionary())
                {
                    return PDFObject::createDictionary(std::move(builder));
                }
                return PDFObject::createStream(PDFStream(std::move(builder), QByteArray(*value.getStream()->getContent())));
            }

            default:
                return value;
        }
    }
};

std::shared_ptr<const PDFContentEditSession::Impl::ReadingDocument> PDFContentEditSession::Impl::getReadingDocument(const PDFContentEditSession* session, const std::vector<PDFObjectReference>& roots)
{
    using Helper = PDFContentEditSessionReadingHelper;

    if (readingDocument && readingDocument->newObjectsRevision == newObjectsRevision && readingDocument->replacedObjectsRevision == replacedObjectsRevision)
    {
        bool hasRoots = true;
        for (const PDFObjectReference& root : roots)
        {
            hasRoots = hasRoots && readingDocument->indices.count(root) > 0;
        }
        if (hasRoots)
        {
            return readingDocument;
        }
    }

    const PDFDocumentPointer base = session->getDocumentWithReplacedObjects();
    if (!base)
    {
        return nullptr;
    }

    try
    {
        // The objects of the document at their numbers, the new objects behind them; every object is walked once
        PDFObjectStorage storage(base->getStorage());
        Helper::Walk walk;
        walk.session = session;
        walk.firstNumber = PDFInteger(storage.getObjects().size());

        // The new objects have a generation of their own, no reference of the document can lead to them:
        // they are numbered without a gap
        storage.reserveObjectNumbers({ });
        for (const PDFObjectReference& root : roots)
        {
            Helper::renumber(PDFObject::createReference(root), 0, &walk);
            if (!walk.indices.count(root))
            {
                return nullptr;
            }
        }

        for (size_t i = 0; i < walk.provisional.size() && !walk.isFailed; ++i)
        {
            const PDFObject value = Helper::renumber(session->getObjectByReference(walk.provisional[i]), 0, &walk);
            const PDFObjectReference added = storage.addObject(PDFObject());
            if (walk.isFailed || added.objectNumber != walk.firstNumber + PDFInteger(i))
            {
                return nullptr;
            }
            storage.setObject(PDFObjectReference(added.objectNumber, Helper::READING_GENERATION), value);
        }
        if (walk.isFailed)
        {
            return nullptr;
        }

        std::shared_ptr<ReadingDocument> result = std::make_shared<ReadingDocument>();
        result->document = PDFDocumentPointer(new PDFDocument(std::move(storage), base->getInfo()->version, QByteArray()));
        result->firstNumber = walk.firstNumber;
        result->provisional = std::move(walk.provisional);
        result->indices = std::move(walk.indices);
        result->newObjectsRevision = newObjectsRevision;
        result->replacedObjectsRevision = replacedObjectsRevision;
        readingDocument = result;
        return result;
    }
    catch (const PDFException&)
    {
        return nullptr;
    }
}

bool PDFContentEditSession::Impl::getNewBuildInput(const PDFContentEditSession* session, const PDFContentContainerKey& key, NewBuildInput* input, QString* errorText)
{
    using Helper = PDFContentEditSessionReadingHelper;

    *input = NewBuildInput();
    PDFContentResolvedStatePointer initialState;
    PDFInteger pageIndex = -1;
    PDFObject callerResources;
    if (!isNewContainerKey(key) || !getBuildInput(key, &initialState, &pageIndex, &callerResources, errorText))
    {
        return false;
    }

    // The roots: the container and the new objects the resources of its caller name
    Helper::Walk probe;
    probe.session = session;
    Helper::renumber(callerResources, 0, &probe);
    std::vector<PDFObjectReference> roots = { key.reference };
    roots.insert(roots.end(), probe.provisional.cbegin(), probe.provisional.cend());

    const std::shared_ptr<const ReadingDocument> reading = probe.isFailed ? nullptr : getReadingDocument(session, roots);
    if (!reading)
    {
        *errorText = PDFContentEditSession::tr("The content cannot be loaded.");
        return false;
    }

    Helper::Walk walk;
    walk.session = session;
    walk.firstNumber = reading->firstNumber;
    walk.provisional = reading->provisional;
    walk.indices = reading->indices;
    const PDFObject readingCallerResources = Helper::renumber(callerResources, 0, &walk);
    if (walk.isFailed || walk.provisional.size() != reading->provisional.size())
    {
        // The roots hold every new object the resources of the caller reach: nothing may be added here
        *errorText = PDFContentEditSession::tr("The content cannot be loaded.");
        return false;
    }

    input->reading = reading;
    input->readingKey = PDFContentContainerKey{ key.kind, key.pageIndex, PDFObjectReference(reading->firstNumber + PDFInteger(reading->indices.at(key.reference)), Helper::READING_GENERATION) };
    input->initialState = std::move(initialState);
    input->pageIndex = pageIndex;
    input->callerResources = readingCallerResources;
    return true;
}

PDFContentBuildResult PDFContentEditSession::Impl::buildNew(const NewBuildInput& input, const PDFCMS* buildCms, const PDFOperationControl* control)
{
    // A font cache of the reading document (its numbers are not those of the document of the session), of this build
    PDFFontCache fontCache(64, 256);
    fontCache.setDocument(PDFModifiedDocument(input.reading->document, nullptr));
    fontCache.setCacheShrinkEnabled(&fontCache, false);
    PDFICCProfileCache iccProfileCache;
    iccProfileCache.setDocument(input.reading->document.data());

    PDFContentBuildContext context;
    context.fontCache = &fontCache;
    context.iccProfileCache = &iccProfileCache;
    context.cms = buildCms;
    context.pageIndex = input.pageIndex;
    context.callerResources = input.callerResources;

    return PDFContentTreeBuilder::build(input.reading->document.data(), input.readingKey, input.initialState, context, PDFContentBuildOptions(), control, nullptr);
}

PDFContentBuildResult PDFContentEditSession::Impl::translateNewResult(const PDFContentContainerKey& key, const ReadingDocument& reading, const PDFContentBuildResult& built)
{
    if (!built.container)
    {
        return built;
    }

    // The provisional references back; read-only (the new object is what the writer writes), with the reason (RC3-8)
    PDFContentFragmentTranslator translator(reading.provisional, reading.firstNumber, PDFContentEditSessionReadingHelper::READING_GENERATION);
    PDFContentContainer::Data data = translator.translate(*built.container, reading.document.data())->getData();
    data.key = key;
    data.isReadOnly = true;
    PDFContentIssue issue;
    issue.kind = PDFContentIssue::Kind::PastedForm;
    issue.text = PDFContentEditSession::tr("The content of a pasted form can be changed after the changes are applied.");
    data.issues.push_back(std::move(issue));

    PDFContentBuildResult result;
    result.container = std::make_shared<const PDFContentContainer>(std::move(data));
    result.issues = built.issues;
    result.isCanceled = built.isCanceled;
    for (const PDFContentContainerKey& form : built.usedForms)
    {
        result.usedForms.push_back(translator.translate(form));
    }
    for (const PDFContentContainerKey& pattern : built.usedPatternCells)
    {
        result.usedPatternCells.push_back(translator.translate(pattern));
    }
    result.nestedCallerResources = translator.translate(built.nestedCallerResources);
    return result;
}

void PDFContentEditSession::Impl::postContainerResult(PDFContentEditSessionShared* sharedData, quint64 requestId, PDFContentBuildResult result)
{
    QMutexLocker locker(&sharedData->mutex);
    if (sharedData->session)
    {
        sharedData->containerResults[requestId] = std::move(result);

        // Posted event: the session cannot be destroyed while the mutex is held, a destroyed session drops its posted
        // events
        PDFThreadAnnotations::happensBefore(sharedData);
        PDFThreadAnnotations::TransportScope transportScope;
        QMetaObject::invokeMethod(sharedData->session, "onContainerBuilt", Qt::QueuedConnection, Q_ARG(quint64, requestId));
    }
}

void PDFContentEditSession::Impl::registerNewUse(const PDFContentEditSession* session, const PDFContentContainer& container, const PDFContentNode& use, const PDFContentContainerKey& formKey)
{
    PDFInteger pageIndex = -1;
    int depth = 0;
    if (!getPlace(container.getKey(), &pageIndex, &depth))
    {
        return;
    }

    // After every use the builds of the content registered (a use of a command has no index in the content)
    std::vector<size_t> order;
    if (container.getKey().kind == PDFContentContainerKey::Kind::Page)
    {
        order.push_back(size_t(pageIndex));
    }
    else
    {
        order = uses.at(container.getKey()).order;
    }
    order.push_back(std::numeric_limits<size_t>::max());
    if (!isUseRegistered(formKey, order))
    {
        return;
    }

    UseInfo info;
    info.pageIndex = pageIndex;
    info.depth = depth + 1;
    info.order = std::move(order);
    info.state = use.getState();

    // The caller of a form drawn by a form or a pattern cell (PDFContentBuildResult::nestedCallerResources): its own
    // /Resources, else the resources it was built with; null for a page
    if (container.getKey().kind != PDFContentContainerKey::Kind::Page)
    {
        const PDFObject object = session->getObjectByReference(container.getKey().reference);
        const PDFObject resources = object.isStream() ? object.getStream()->getDictionary()->get("Resources") : PDFObject();
        info.callerResources = !resources.isNull() ? resources : container.getInheritedResources();
    }
    uses[formKey] = std::move(info);
}

void PDFContentEditSession::Impl::loadNewForms(PDFContentEditSession* session, const PDFContentChange& change)
{
    if (newObjects.empty() || !isNewFormLoadingEnabled)
    {
        return;
    }

    // The uses in the subtrees of the nodes of the change: every node is entered once (a node listed twice, a child of
    // a listed node); a stack of its own
    std::vector<PDFContentContainerKey> queue;
    std::set<PDFContentContainerKey> queued;
    std::set<PDFContentNodeReference> visited;
    for (const std::vector<PDFContentNodeReference>* nodes : { &change.addedNodes, &change.changedNodes, &change.removedNodes })
    {
        for (const PDFContentNodeReference& reference : *nodes)
        {
            auto itContainer = containers.find(reference.container);
            const PDFContentNodePointer start = itContainer != containers.end() && itContainer->second ? itContainer->second->getNode(reference.node) : PDFContentNodePointer();
            if (!start)
            {
                continue;
            }

            const PDFContentContainer& container = *itContainer->second;
            std::vector<const PDFContentNode*> stack = { start.get() };
            while (!stack.empty())
            {
                const PDFContentNode* node = stack.back();
                stack.pop_back();
                if (!visited.insert(PDFContentNodeReference{ container.getKey(), node->getId() }).second)
                {
                    continue;
                }

                const PDFObjectReference xobject = node->getData().xobject;
                if (node->getKind() == PDFContentNodeKind::FormUse && xobject.generation == PDFContentEditSession::NEW_OBJECT_GENERATION)
                {
                    const PDFContentContainerKey formKey = PDFContentContainerKey::createForm(xobject);
                    if (!containers.count(formKey) && queued.insert(formKey).second)
                    {
                        registerNewUse(session, container, *node, formKey);
                        queue.push_back(formKey);
                    }
                }

                for (const PDFContentNodePointer& child : node->getChildren())
                {
                    if (child)
                    {
                        stack.push_back(child.get());
                    }
                }
            }
        }
    }

    // CLF2 (RC3-7 a): each form is requested as a form of the document is - built by a worker, answered from the event
    // loop; the forms it uses are queued by onContainerBuilt (each key once, the nesting bounded there and by
    // getBuildInput). A form, which cannot be built, keeps the outline of its box. No signal inside of the request.
    for (const PDFContentContainerKey& formKey : queue)
    {
        session->requestContainer(formKey);
    }
}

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
    return m_impl->getPageKey(pageIndex);
}

bool PDFContentEditSession::getFormPath(const PDFContentContainerKey& key, PDFInteger* pageIndex, std::vector<PDFContentNodeId>* path) const
{
    path->clear();
    *pageIndex = -1;

    if (key.kind != PDFContentContainerKey::Kind::Form || !m_impl->document)
    {
        return false;
    }

    return m_impl->getFormPath(key, pageIndex, path);
}

bool PDFContentEditSession::getBuildPlace(const PDFContentContainerKey& key, PDFInteger* pageIndex, PDFObject* callerResources) const
{
    PDFContentResolvedStatePointer initialState;
    QString errorText;
    if (!m_impl->getBuildInput(key, &initialState, pageIndex, callerResources, &errorText))
    {
        return false;
    }

    if (key.kind == PDFContentContainerKey::Kind::Page)
    {
        // The builder takes the page of a page from its key
        *pageIndex = key.pageIndex;
    }
    return true;
}

quint64 PDFContentEditSession::getContainerScanCount() const
{
    return m_impl->containerScanCount;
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

    if (Impl::isNewContainerKey(key))
    {
        // CLF2 (RC3-7 a): a container of a new object is built by a worker too, from a reading document made here (an
        // immutable value; never from the document: a provisional number is a number of the document too)
        Impl::NewBuildInput input;
        if (!impl->containers.count(key) && impl->getNewBuildInput(this, key, &input, &request.errorText))
        {
            request.isBuilding = true;
            request.reading = input.reading;
            impl->requests[requestId] = std::move(request);
            impl->buildingKeys[key] = requestId;

            // See below: the task co-owns what it reads (the input holds the reading document) and never touches the
            // session; the references are translated back in onContainerBuilt
            auto newTask = [shared = impl->shared, cms = impl->cms, input = std::move(input), requestId]() mutable
            {
                Impl::postContainerResult(shared.get(), requestId, Impl::buildNew(input, cms.data(), &shared->control));

                // The co-owned data die before the task ends
                input = Impl::NewBuildInput();
                cms.clear();
                shared.reset();
            };

            PDFExecutionPolicy::startTask(QThreadPool::globalInstance(), std::move(newTask));
            return;
        }

        // No worker is needed: the container is loaded, or it cannot be built (answered below)
        impl->requests[requestId] = std::move(request);
        QMetaObject::invokeMethod(this, "onContainerBuilt", Qt::QueuedConnection, Q_ARG(quint64, requestId));
        return;
    }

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
            Impl::postContainerResult(shared.get(), requestId, std::move(result));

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

    if (Impl::isNewContainerKey(key))
    {
        // CLF: a form or a pattern cell, which is a new object of the session, from a reading document (in this thread)
        Impl::NewBuildInput input;
        if (impl->getNewBuildInput(this, key, &input, &text))
        {
            const PDFContentBuildResult result = Impl::translateNewResult(key, *input.reading, Impl::buildNew(input, impl->cms.data(), control));
            if (result.container)
            {
                impl->storeContainer(result);
                return true;
            }
            text = Impl::getFailureText(result);
        }
    }
    else if (impl->getBuildInput(key, &initialState, &pageIndex, &callerResources, &text))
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
    impl->clearModelJournal();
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
        ++impl->newObjectsRevision;
        if (impl->fontProvider)
        {
            // The fonts forget the dropped versions before a number is given again (contract 3, pdfcontentfonts.h)
            impl->fontProvider->forgetDroppedVersions(this);
        }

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
            impl->markContainerChanged(it->first);
        }
        if (impl->isStructureJournaled)
        {
            impl->structure = impl->structureBefore;
        }
        if (impl->isLayersJournaled)
        {
            impl->layers = impl->layersBefore;
        }
        impl->nodeIdCounter = impl->nodeIdCounterBefore;
    }

    if (!isApplied)
    {
        impl->containerJournal.clear();
        impl->clearModelJournal();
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
    impl->countMovedToLayers(command, 1);
    impl->countStructureFacts(command, 1);

    impl->containerJournal.clear();
    impl->clearModelJournal();

    // The new objects of the undone commands the push has dropped: nothing refers to them
    for (const PDFObjectReference& reference : impl->undoStack.takeDroppedNewObjects())
    {
        impl->newObjects.erase(reference);
        ++impl->newObjectsRevision;

        // CLF2 (RC3-7 c): the container of a dropped new object (a pasted form or pattern cell, whose paste was undone
        // and dropped), its use and the patterns it used go with it - nothing names them any more, and the number is
        // never given again. A worker still building it is answered by onContainerBuilt (the revision is changed).
        for (const PDFContentContainerKey& key : { PDFContentContainerKey::createForm(reference), PDFContentContainerKey::createPatternCell(reference) })
        {
            impl->containers.erase(key);
            impl->uses.erase(key);
            impl->usedPatterns.erase(key);
            impl->unchangedContainers.erase(key);
            impl->fontShowingContainers.erase(key);
            impl->markContainerChanged(key);
        }
    }

    // The model is in its new state: the signals are the last thing done (CLF2: before them, the requests of the
    // containers of the forms, which are new objects named by the change - a pasted form is drawn when it arrives)
    const PDFContentChange change = command->getChange();
    impl->loadNewForms(this, change);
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
        impl->countMovedToLayers(*it, -1);
        impl->countStructureFacts(*it, -1);
    }

    // The journal is for a refused command only: the versions the step has replaced are let go
    // (a command keeps the difference of a version, the session must not keep the version)
    impl->containerJournal.clear();
    impl->clearModelJournal();

    impl->undoStack.moveToPreviousStep();

    // CLF2 (RC3-5): no loadNewForms here nor in redo - a container of a new object is erased only with the object (the
    // dropped objects of execute, which no step can bring back), so the forms of the nodes a step restores were
    // requested by the execute, which made them, and their containers are kept (or failed the same way)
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
            impl->countMovedToLayers(command, 1);
            impl->countStructureFacts(command, 1);
        }
    }

    // As in undo: the versions the step has replaced are let go
    impl->containerJournal.clear();
    impl->clearModelJournal();

    impl->undoStack.moveToNextStep();

    // No loadNewForms (see undo)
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

PDFContentLayersModelPointer PDFContentEditSession::getLayers() const
{
    return m_impl->layers;
}

void PDFContentEditSession::requestLayers()
{
    Impl* impl = m_impl.get();

    if (impl->layersRequest != 0)
    {
        // The one answer of the running request is the answer of this one too
        return;
    }

    const quint64 requestId = impl->nextRequestId++;
    impl->layersRequest = requestId;

    if (impl->layers || !impl->document)
    {
        // Nothing to read: the answer still comes from the event loop
        QMetaObject::invokeMethod(this, "onLayersRead", Qt::QueuedConnection, Q_ARG(quint64, requestId));
        return;
    }

    // See requestContainer: the task co-owns what it reads and never touches the session
    auto task = [shared = impl->shared, document = impl->document, requestId]() mutable
    {
        PDFContentLayersModelPointer model = PDFContentLayersModel::read(document.data(), &shared->control);

        {
            QMutexLocker locker(&shared->mutex);
            if (shared->session)
            {
                shared->layersResults[requestId] = std::move(model);

                PDFThreadAnnotations::happensBefore(shared.get());
                PDFThreadAnnotations::TransportScope transportScope;
                QMetaObject::invokeMethod(shared->session, "onLayersRead", Qt::QueuedConnection, Q_ARG(quint64, requestId));
            }
        }

        model.reset();
        document.clear();
        shared.reset();
    };

    PDFExecutionPolicy::startTask(QThreadPool::globalInstance(), std::move(task));
}

bool PDFContentEditSession::loadLayers(const PDFOperationControl* control)
{
    Impl* impl = m_impl.get();

    if (impl->layers)
    {
        // A loaded model may hold work: it is never replaced by a reading
        return true;
    }

    PDFContentLayersModelPointer model = PDFContentLayersModel::read(impl->document.data(), control);
    if (!model)
    {
        return false;
    }

    impl->layers = std::move(model);
    return true;
}

const PDFCMSPointer& PDFContentEditSession::getCms() const
{
    return m_impl->cms;
}

PDFContentEditSnapshotPointer PDFContentEditSession::createSnapshot()
{
    Impl* impl = m_impl.get();

    std::shared_ptr<PDFContentEditSnapshot> snapshot = std::make_shared<PDFContentEditSnapshot>();
    snapshot->revision = ++impl->snapshotRevision;

    const std::set<PDFContentContainerKey> changedKeys = impl->getChangedKeys();
    for (const PDFContentContainerKey& key : changedKeys)
    {
        // The kept set names only loaded containers (getChangedKeys drops a key without one); a key, which has
        // none, is skipped as there - never a null container inserted into the session and given to the writer
        auto it = impl->containers.find(key);
        if (it != impl->containers.end() && it->second)
        {
            snapshot->containers[key] = it->second;
        }
    }

    if (impl->structure && impl->structure->isModified())
    {
        snapshot->structure = impl->structure;
    }

    if (impl->layers && impl->layers->isModified())
    {
        snapshot->layers = impl->layers;
    }
    snapshot->objectsMovedToLayers = PDFInteger(impl->movedToLayers.size());

    // Stage E5: the facts of the structure commands (contract 1 of pdfcontentcommands_structure.h)
    snapshot->tagsMoved = impl->countDocumentElements(impl->movedTags);
    snapshot->tagsChanged = impl->countDocumentElements(impl->changedTags);
    snapshot->objectsMarkedAsArtifacts = PDFInteger(impl->artifactObjects.size());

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

        // Stage E7 (pdfcontentfontembedding.h, contract 4): the versions of the embedded fonts, which the snapshot has
        // as new objects
        for (const auto& item : impl->fontProvider->getEmbeddedFonts(this))
        {
            if (item.second && snapshot->newObjects.count(item.first))
            {
                snapshot->embeddedFonts.insert(item);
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
    impl->markContainerChanged(key);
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

void PDFContentEditSession::setLayers(const PDFContentLayersModelPointer& layers)
{
    Impl* impl = m_impl.get();

    Q_ASSERT(impl->isChanging);
    if (!layers || !impl->isChanging)
    {
        return;
    }

    if (!impl->isLayersJournaled)
    {
        impl->isLayersJournaled = true;
        impl->layersBefore = impl->layers;
    }

    impl->layers = layers;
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
    ++m_impl->newObjectsRevision;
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
    ++m_impl->newObjectsRevision;
}

void PDFContentEditSession::setNewFormLoadingEnabled(bool isEnabled)
{
    m_impl->isNewFormLoadingEnabled = isEnabled;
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

void PDFContentEditSession::setScriptFiles(std::vector<QByteArray> files)
{
    m_impl->scriptFiles = std::move(files);
}

QByteArray PDFContentEditSession::getScriptFile(PDFInteger index) const
{
    // An index of a script: out of range is "no file", never an access behind the list
    if (index < 0 || index >= PDFInteger(m_impl->scriptFiles.size()))
    {
        return QByteArray();
    }
    return m_impl->scriptFiles[size_t(index)];
}

PDFInteger PDFContentEditSession::getScriptFileCount() const
{
    return PDFInteger(m_impl->scriptFiles.size());
}

PDFObjectReference PDFContentEditSession::Impl::getHidingLayer(const PDFContentNodeReference& node, bool isLockingOnly) const
{
    // The layers, which count: deleted with their content (hidden and locked), and - for hiding - hidden in the editor
    const std::map<PDFObjectReference, PDFContentLayerContentMode>* deletedLayers = layers ? &layers->getDeletedLayers() : nullptr;
    const bool hasDeletedLayers = deletedLayers && !deletedLayers->empty();
    if (!hasDeletedLayers && (isLockingOnly || hiddenLayers.empty()))
    {
        return PDFObjectReference();
    }

    auto itContainer = containers.find(node.container);
    if (itContainer == containers.end() || !itContainer->second)
    {
        return PDFObjectReference();
    }

    const PDFContentContainer& container = *itContainer->second;
    PDFContentNodePointer current = container.getNode(node.node);
    for (int depth = 0; current && depth <= PDFContentContainer::MAXIMUM_DEPTH + 2; ++depth)
    {
        PDFObjectReference layer = current->getKind() == PDFContentNodeKind::MarkedContent ? current->getData().optionalContent : PDFObjectReference();
        if ((current->getKind() == PDFContentNodeKind::Image || current->getKind() == PDFContentNodeKind::FormUse) && current->getData().xobject.isValid())
        {
            // An image or a use of a form, whose XObject names a layer by /OC (ISO 32000-2, 8.11.3.3), is in that layer
            // as the content of a marked content of it (DeleteLayer deletes it with the content of its layer)
            const PDFObjectReference xobject = current->getData().xobject;
            auto itReplaced = replacedObjects.find(xobject);
            auto itNew = newObjects.find(xobject);
            const PDFObject object = itReplaced != replacedObjects.end() ? itReplaced->second
                                                                         : (itNew != newObjects.end() ? itNew->second : (document ? document->getObjectByReference(xobject) : PDFObject()));
            const PDFObject oc = object.isStream() ? object.getStream()->getDictionary()->get("OC") : PDFObject();
            layer = oc.isReference() ? oc.getReference() : PDFObjectReference();
        }

        if (layer.isValid())
        {
            if (hasDeletedLayers)
            {
                auto itDeleted = deletedLayers->find(layer);
                if (itDeleted != deletedLayers->end() && itDeleted->second == PDFContentLayerContentMode::DeleteContent)
                {
                    return layer;
                }
            }

            if (!isLockingOnly && hiddenLayers.count(layer) > 0)
            {
                return layer;
            }
        }

        current = current->getParentId().isValid() ? container.getNode(current->getParentId()) : PDFContentNodePointer();
    }

    return PDFObjectReference();
}

bool PDFContentEditSession::isLayerHidden(PDFObjectReference layer) const
{
    return m_impl->hiddenLayers.count(layer) > 0;
}

void PDFContentEditSession::setLayerHidden(PDFObjectReference layer, bool hidden)
{
    if (!layer.isValid())
    {
        return;
    }

    const bool isChanged = hidden ? m_impl->hiddenLayers.insert(layer).second : m_impl->hiddenLayers.erase(layer) > 0;
    if (isChanged)
    {
        // Emitted last: a slot may delete the session
        Q_EMIT layerVisibilityChanged(layer);
    }
}

const std::set<PDFObjectReference>& PDFContentEditSession::getHiddenLayers() const
{
    return m_impl->hiddenLayers;
}

PDFObjectReference PDFContentEditSession::getHidingLayer(const PDFContentNodeReference& node) const
{
    return m_impl->getHidingLayer(node, false);
}

bool PDFContentEditSession::isNodeLocked(const PDFContentNodeReference& node) const
{
    return m_impl->lockedNodes.count(node) > 0 || m_impl->getHidingLayer(node, true).isValid();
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
    return m_impl->hiddenNodes.count(node) > 0 || m_impl->getHidingLayer(node, false).isValid();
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

        if (request.reading)
        {
            // CLF2 (RC3-7 a): a container of a new object, built for the revisions of the new and of the replaced objects
            // of its reading document; a result for older ones is dropped and the key requested again - the answer of
            // that request is the answer of this one (a container loaded in this thread meanwhile stays)
            const bool isCurrent = request.reading->newObjectsRevision == impl->newObjectsRevision && request.reading->replacedObjectsRevision == impl->replacedObjectsRevision;
            if (!isCurrent && !impl->containers.count(request.key))
            {
                requestContainer(request.key);
                return;
            }
            if (isCurrent)
            {
                result = Impl::translateNewResult(request.key, *request.reading, result);
            }
            else
            {
                result = PDFContentBuildResult();
            }
        }

        if (result.container)
        {
            // FX10: the text is decoded through the replaced objects before the container is stored (a container of a
            // new object is built from them already)
            if (!impl->containers.count(request.key) && !request.reading)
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

void PDFContentEditSession::onLayersRead(quint64 requestId)
{
    Impl* impl = m_impl.get();

    if (impl->layersRequest != requestId)
    {
        // An outdated answer
        return;
    }
    impl->layersRequest = 0;

    PDFContentLayersModelPointer model;
    {
        QMutexLocker locker(&impl->shared->mutex);
        PDFThreadAnnotations::happensAfter(impl->shared.get());

        auto itResult = impl->shared->layersResults.find(requestId);
        if (itResult != impl->shared->layersResults.end())
        {
            model = std::move(itResult->second);
            impl->shared->layersResults.erase(itResult);
        }
    }

    // A model loaded in this thread or set by a command meanwhile stays (it may hold work)
    if (!impl->layers && model)
    {
        impl->layers = std::move(model);
    }

    if (impl->layers)
    {
        // Emitted last: a slot may delete the session
        Q_EMIT layersLoaded();
    }
}

}   // namespace pdf

#include "moc_pdfcontenteditsession.cpp"
