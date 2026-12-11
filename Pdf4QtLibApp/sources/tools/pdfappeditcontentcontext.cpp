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

#include "pdfappeditcontentcontext.h"

#include "pdfappeditcontentpreview.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontentview.h"
#include "pdfappdocument.h"
#include "pdfapptoolhost.h"
#include "pdfdeferreddeletion.h"
#include "pdfapptoolparametermodel.h"
#include "pdfdocumenttoolgui.h"

#include "pdfcatalog.h"
#include "pdfcontentdisplay.h"
#include "pdfcontentundostack.h"

#include <QCoreApplication>
#include <QMetaObject>

#include <algorithm>
#include <utility>

namespace pdf
{

// ---------------------------------------------------------------- PDFAppEditContentOptions

PDFAppEditContentOptions::PDFAppEditContentOptions(QObject* parent) :
    BaseClass(parent)
{

}

PDFAppEditContentOptions::~PDFAppEditContentOptions() = default;

void PDFAppEditContentOptions::setModel(PDFAppToolParameterModel* model)
{
    if (m_model == model)
    {
        return;
    }

    if (m_model)
    {
        m_model->disconnect(this);
    }
    m_model = model;
    if (model)
    {
        // The model belongs to the shell (outside of the subtree of the context): cut by retire of the context
        PDFDeferredDeletion::connect(model, &PDFAppToolParameterModel::changed, this, &PDFAppEditContentOptions::onModelChanged);
    }
}

bool PDFAppEditContentOptions::hasModelParameter(const QString& name) const
{
    if (!m_model)
    {
        return false;
    }
    for (const PDFDocumentToolParameterDefinition& definition : m_model->getDefinitions())
    {
        if (definition.getName() == name)
        {
            return true;
        }
    }
    return false;
}

QVariant PDFAppEditContentOptions::getValue(const QString& name) const
{
    if (hasModelParameter(name))
    {
        return m_model->getValue(name);
    }

    const auto it = m_values.constFind(name);
    if (it != m_values.constEnd())
    {
        return it.value();
    }
    return getDefaultValue(name);
}

bool PDFAppEditContentOptions::getBool(const QString& name) const
{
    return getValue(name).toBool();
}

void PDFAppEditContentOptions::setValue(const QString& name, const QVariant& value)
{
    if (name.isEmpty() || getValue(name) == value)
    {
        return;
    }

    if (hasModelParameter(name))
    {
        // A value without an undo step of the parameters (zadani_gui.md 4.26: a change of a setting is no Undo
        // step); the model emits changed, which onModelChanged passes on - the last call
        const QString error = m_model->setFollowingValue(name, value);
        if (!error.isEmpty())
        {
            qWarning("PDFAppEditContentOptions: the value of '%s' was refused: %s", qPrintable(name), qPrintable(error));
        }
        return;
    }

    m_values.insert(name, value);
    Q_EMIT changed(name);
}

QVariant PDFAppEditContentOptions::getDefaultValue(const QString& name)
{
    // zadani_gui.md 4.26; the frames -menus-view (checked rows) and -grid-rulers (grid 36 pt, origin bottom left)
    // Stage E3: the guides snap by an option of their own; the next shape is stroked (the frame -menus-shape); the
    // next image is smoothed (the frame -image-place)
    const QLatin1StringView enabled[] = { QLatin1StringView(SHOW_GUIDES), QLatin1StringView(SHOW_ANNOTATIONS), QLatin1StringView(SNAP_TO_OBJECTS),
                                          QLatin1StringView(SNAP_TO_GRID), QLatin1StringView(PREVIEW_OVERPRINT), QLatin1StringView(PREVIEW_ANNOTATIONS),
                                          QLatin1StringView(SNAP_TO_GUIDES), QLatin1StringView(NEXT_SHAPE_STROKE), QLatin1StringView(IMAGE_SMOOTH) };
    for (const QLatin1StringView& item : enabled)
    {
        if (name == item)
        {
            return true;
        }
    }

    const QLatin1StringView disabled[] = { QLatin1StringView(SHOW_RULERS), QLatin1StringView(SHOW_GRID), QLatin1StringView(SHOW_CLIPPING_PATHS),
                                           QLatin1StringView(SHOW_INVISIBLE_TEXT), QLatin1StringView(SHOW_READING_ORDER),
                                           QLatin1StringView(NEXT_SHAPE_FILL), QLatin1StringView(CLIPPING_EVEN_ODD) };
    for (const QLatin1StringView& item : disabled)
    {
        if (name == item)
        {
            return false;
        }
    }

    if (name == QLatin1StringView(UNITS))
    {
        return QStringLiteral("pt");
    }
    if (name == QLatin1StringView(GRID_SPACING))
    {
        return 36.0;
    }
    if (name == QLatin1StringView(GRID_ORIGIN))
    {
        return QStringLiteral("bottom-left");
    }
    if (name == QLatin1StringView(PREVIEW_PAPER_COLOR))
    {
        return QStringLiteral("#ffffff");
    }
    if (name == QLatin1StringView(LEFT_TAB))
    {
        return QStringLiteral("objects");
    }

    // Stage E3: the appearance of the next shape (the frame -menus-shape: no fill, a black stroke of DeviceCMYK,
    // 1 pt, solid; the defaults of the graphics state for the cap, the join and the miter limit - ISO 32000-2,
    // 8.4.1, Table 51) and the options kept for the session
    if (name == QLatin1StringView(NEXT_SHAPE_FILL_COLOR))
    {
        return QStringLiteral("{\"space\":\"DeviceCMYK\",\"values\":[0,0,0,0]}");
    }
    if (name == QLatin1StringView(NEXT_SHAPE_STROKE_COLOR))
    {
        return QStringLiteral("{\"space\":\"DeviceCMYK\",\"values\":[0,0,0,1]}");
    }
    if (name == QLatin1StringView(NEXT_SHAPE_LINE_WIDTH))
    {
        return 1.0;
    }
    if (name == QLatin1StringView(NEXT_SHAPE_DASH))
    {
        return QString();
    }
    if (name == QLatin1StringView(NEXT_SHAPE_LINE_CAP) || name == QLatin1StringView(NEXT_SHAPE_LINE_JOIN))
    {
        return 0;
    }
    if (name == QLatin1StringView(NEXT_SHAPE_MITER_LIMIT))
    {
        return 10.0;
    }
    if (name == QLatin1StringView(LAST_SHAPE))
    {
        return QStringLiteral("shape.rectangle");
    }
    if (name == QLatin1StringView(CLIPPING_SHAPE))
    {
        return QStringLiteral("rectangle");
    }
    if (name == QLatin1StringView(STRUCTURE_SCOPE))
    {
        return QStringLiteral("page");
    }
    return QVariant();
}

void PDFAppEditContentOptions::onModelChanged(const QString& name)
{
    Q_EMIT changed(name);
}

// ---------------------------------------------------------------- PDFAppEditContentPatternService

PDFAppEditContentPatternService::PDFAppEditContentPatternService(QObject* parent) :
    BaseClass(parent)
{
}

PDFAppEditContentPatternService::~PDFAppEditContentPatternService() = default;

// ---------------------------------------------------------------- the structure (stage E5)

PDFAppEditContentStructureSelection PDFAppEditContentStructureSelection::createElements(std::vector<PDFContentStructureElementId> elements)
{
    PDFAppEditContentStructureSelection selection;
    if (!elements.empty())
    {
        selection.kind = Kind::Elements;
        selection.elements = std::move(elements);
    }
    return selection;
}

PDFAppEditContentStructureSelection PDFAppEditContentStructureSelection::createArtifacts()
{
    PDFAppEditContentStructureSelection selection;
    selection.kind = Kind::Artifacts;
    return selection;
}

PDFAppEditContentStructureService::PDFAppEditContentStructureService(QObject* parent) :
    BaseClass(parent)
{
}

PDFAppEditContentStructureService::~PDFAppEditContentStructureService() = default;

PDFContentTaggedPagePointer PDFAppEditContentStructureService::getPageContentOf(const PDFAppEditContentContext* context)
{
    if (!context)
    {
        return nullptr;
    }

    if (const auto* service = qobject_cast<const PDFAppEditContentStructureService*>(context->getService(PDFAppEditContentServiceIds::STRUCTURE)))
    {
        if (PDFContentTaggedPagePointer content = service->getPageContent())
        {
            return content;
        }
    }

    return PDFContentTagging::classifyLoaded(context->getSession(), context->getContainerKey());
}

// ---------------------------------------------------------------- PDFAppEditContentContext

PDFAppEditContentContext::PDFAppEditContentContext(PDFDocumentPointer document, PDFCMSPointer cms, const PDFAppEditContentRegistry* registry, QObject* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_registry(registry ? registry : &PDFAppEditContentRegistry::getInstance()),
    m_document(document),
    m_cms(cms)
{
    // The destructor deletes the children in the reverse order of this creation: the tab states, the preview, the
    // controller and the selection go before the session they read
    m_session = new PDFContentEditSession(std::move(document), std::move(cms), this);
    m_options = new PDFAppEditContentOptions(this);
    m_selection = new PDFAppEditContentSelection(this, this);
    m_toolController = new PDFAppEditContentToolController(this, this);
    m_preview = new PDFAppEditContentPreview(this, this);

    connectSession();
    connect(m_selection, &PDFAppEditContentSelection::changed, this, &PDFAppEditContentContext::onObjectSelectionChanged);

    for (const PDFAppEditContentTabEntry* tab : m_registry->getTabs())
    {
        if (QObject* state = tab->createState(this, this))
        {
            state->setParent(this);
            m_tabStates[tab->getId()] = state;
        }
    }

    // The services of the packages (PDFAppEditContentServiceEntry, stage E2) in the order of the registration of
    // their entries: after the tab states, before the tools
    for (const PDFAppEditContentServiceEntry* entry : m_registry->getServices())
    {
        if (QObject* service = entry->createService(this, this))
        {
            service->setParent(this);
            m_services.emplace_back(entry->getId(), service);
        }
    }

    // The last step (R3-8): a tool finds every child of the context in its constructor
    m_toolController->createTools();
}

PDFAppEditContentContext::~PDFAppEditContentContext()
{
    // The children in the reverse order of their creation, while the context is whole (R3-3; Qt would delete them in
    // the order of the creation, the session first): each child may still read the children created before it. A
    // child deleted here leaves the list of the children of the context, ~QObject does not see it again.

    // The services of the packages first, the one created last first. A service leaves the list before its
    // destructor runs: getService does not return an object, whose destruction has begun.
    while (!m_services.empty())
    {
        const QPointer<QObject> service = m_services.back().second;
        m_services.pop_back();
        delete service.data();
    }

    const std::vector<const PDFAppEditContentTabEntry*> tabs = m_registry->getTabs();
    for (auto it = tabs.crbegin(); it != tabs.crend(); ++it)
    {
        const auto state = m_tabStates.find((*it)->getId());
        if (state != m_tabStates.end())
        {
            delete state->second.data();
            m_tabStates.erase(state);
        }
    }
    // A state of a tab, which the registry does not have any more (a test registry changed meanwhile)
    for (auto& state : m_tabStates)
    {
        delete state.second.data();
    }
    m_tabStates.clear();

    delete m_preview;
    m_preview = nullptr;
    delete m_toolController;
    m_toolController = nullptr;
    delete m_selection;
    m_selection = nullptr;
    delete m_options;
    m_options = nullptr;
    delete m_session;
    m_session = nullptr;
}

QObject* PDFAppEditContentContext::getTabState(const QString& tabId) const
{
    const auto it = m_tabStates.find(tabId);
    return it != m_tabStates.cend() ? it->second.data() : nullptr;
}

QObject* PDFAppEditContentContext::getService(const QString& serviceId) const
{
    // A handful of services (one per package file at most): a linear search
    for (const std::pair<QString, QPointer<QObject>>& service : m_services)
    {
        if (service.first == serviceId)
        {
            return service.second.data();
        }
    }
    return nullptr;
}

void PDFAppEditContentContext::setGUI(PDFDocumentToolGUI* gui)
{
    m_gui = gui;
    m_options->setModel(gui ? gui->getModel() : nullptr);

    // isEditingAllowed reads the operations of the document of the tab (a foreign sender: PDFDeferredDeletion::connect)
    if (PDFAppDocument* document = gui ? gui->getDocument() : nullptr)
    {
        PDFDeferredDeletion::connect(document, &PDFAppDocument::operationsChanged, this, &PDFAppEditContentContext::onDocumentOperationsChanged);
    }
}

void PDFAppEditContentContext::onDocumentOperationsChanged()
{
    // Emitted last: the parts read isEditingAllowed in their slots
    if (!PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT editingAllowedChanged();
    }
}

QWidget* PDFAppEditContentContext::getDialogParent() const
{
    const PDFAppToolHost* host = m_gui ? m_gui->getHost() : nullptr;
    return host ? host->getKeyWidget() : nullptr;
}

void PDFAppEditContentContext::setCanvas(PDFAppEditContentCanvas* canvas)
{
    m_canvas = canvas;
}

PDFAppEditContentScene* PDFAppEditContentContext::getScene() const
{
    return m_canvas ? m_canvas->getScene() : nullptr;
}

PDFAppEditContentView* PDFAppEditContentContext::getView() const
{
    return m_canvas ? m_canvas->getView() : nullptr;
}

PDFInteger PDFAppEditContentContext::getPageCount() const
{
    const PDFDocument* document = m_session->getDocument();
    return document ? PDFInteger(document->getCatalog()->getPageCount()) : 0;
}

PDFContentContainerKey PDFAppEditContentContext::getPageKey() const
{
    return m_pageIndex >= 0 ? m_session->getPageKey(m_pageIndex) : PDFContentContainerKey();
}

PDFContentContainerKey PDFAppEditContentContext::getContainerKey() const
{
    if (!m_isolationPath.empty())
    {
        return m_isolationPath.back().root.container;
    }
    return getPageKey();
}

PDFContentContainerPointer PDFAppEditContentContext::getContainer() const
{
    const PDFContentContainerKey key = getContainerKey();
    return key.isValid() ? m_session->getContainer(key) : PDFContentContainerPointer();
}

PDFContentNodeReference PDFAppEditContentContext::getEditedRoot() const
{
    if (!m_isolationPath.empty())
    {
        return m_isolationPath.back().root;
    }

    PDFContentNodeReference root;
    root.container = getPageKey();
    if (const PDFContentContainerPointer container = getContainer(); container && container->getRoot())
    {
        root.node = container->getRoot()->getId();
    }
    return root;
}

void PDFAppEditContentContext::requestPage(PDFInteger pageIndex)
{
    if (pageIndex < 0 || pageIndex >= getPageCount())
    {
        return;
    }
    Q_EMIT pageRequested(pageIndex);
}

void PDFAppEditContentContext::setPage(PDFInteger pageIndex)
{
    if (pageIndex == m_pageIndex || pageIndex < 0 || pageIndex >= getPageCount())
    {
        return;
    }

    m_pageIndex = pageIndex;
    m_isolationPath.clear();

    // The container of the page is built in a worker; containerLoaded follows from the event loop (also for a
    // container, which is loaded already - onContainerLoaded then tells nothing new). The session emits nothing
    // inside of the request.
    const PDFContentContainerKey key = getPageKey();
    if (key.isValid() && !m_session->getContainer(key))
    {
        m_session->requestContainer(key);
    }

    // The slots may close the tool: the two emissions are guarded
    QPointer<PDFAppEditContentContext> guard(this);
    Q_EMIT pageChanged(pageIndex);
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT editingAllowedChanged();
    }
}

void PDFAppEditContentContext::setIsolationPath(std::vector<PDFAppEditContentIsolationLevel> path)
{
    if (m_isolationPath == path)
    {
        return;
    }

    m_isolationPath = std::move(path);
    const PDFContentContainerKey key = getContainerKey();
    if (key.isValid() && !m_session->getContainer(key))
    {
        m_session->requestContainer(key);
    }

    QPointer<PDFAppEditContentContext> guard(this);
    Q_EMIT containerChanged();
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT editingAllowedChanged();
    }
}

void PDFAppEditContentContext::requestIsolation(const PDFContentNodeReference& node)
{
    if (node.isValid())
    {
        Q_EMIT isolationRequested(node);
    }
}

void PDFAppEditContentContext::requestLeaveIsolation(int levelCount)
{
    if (levelCount > 0 && !m_isolationPath.empty())
    {
        Q_EMIT leaveIsolationRequested(levelCount);
    }
}

void PDFAppEditContentContext::setPartStatusText(const QString& partId, const QString& text, bool isShownOverTools)
{
    if (partId.isEmpty())
    {
        return;
    }

    auto it = m_partStatuses.begin();
    while (it != m_partStatuses.end() && it->partId != partId)
    {
        ++it;
    }

    if (it != m_partStatuses.end())
    {
        if (it->text == text && it->isShownOverTools == isShownOverTools)
        {
            return;
        }

        // The part, which sets its text, becomes the last one
        m_partStatuses.erase(it);
    }
    else if (text.isEmpty())
    {
        return;
    }

    if (!text.isEmpty())
    {
        m_partStatuses.push_back(PartStatus{ partId, text, isShownOverTools });
    }

    // Emitted last: the status bar is foreign code
    Q_EMIT partStatusTextChanged();
}

QString PDFAppEditContentContext::getPartStatusText(bool isSelectIdle) const
{
    for (auto it = m_partStatuses.crbegin(); it != m_partStatuses.crend(); ++it)
    {
        if (it->isShownOverTools || isSelectIdle)
        {
            return it->text;
        }
    }

    return QString();
}

bool PDFAppEditContentContext::isEditingAllowed() const
{
    if (m_isPreviewActive || m_isRunning || PDFDeferredDeletion::isRetired(this) || m_session->isExecuting())
    {
        return false;
    }

    // An operation, which blocks changes of the document of the tab (the write of an assistant's overwrite, a run of a
    // tool, the marking of search results; a save never blocks), is about to commit or keep a version: work started
    // now could not be applied to it (R32-1, R36-6, N6 of pdfappmcpcontenttool.h); refreshed by
    // onDocumentOperationsChanged
    const PDFAppDocument* document = m_gui ? m_gui->getDocument() : nullptr;
    if (document && document->isBlockedByOperation())
    {
        return false;
    }
    const PDFContentContainerPointer container = getContainer();
    return container && !container->isReadOnly();
}

std::vector<PDFContentNodeReference> PDFAppEditContentContext::getChangeableSelection() const
{
    std::vector<PDFContentNodeReference> result;
    if (!m_selection || m_selection->isEmpty())
    {
        return result;
    }

    result.reserve(m_selection->getNodes().size());
    for (const PDFContentNodeReference& node : m_selection->getNodes())
    {
        if (isNodeChangeable(node))
        {
            result.push_back(node);
        }
    }
    return result;
}

bool PDFAppEditContentContext::isNodeChangeable(const PDFContentNodeReference& node) const
{
    const PDFContentContainerPointer container = getContainer();
    if (!container || !node.isValid() || node.container != container->getKey())
    {
        return false;
    }

    const PDFContentNodePointer target = container->getNode(node.node);
    const PDFContentNodeReference root = getEditedRoot();
    if (!target || target->getKind() == PDFContentNodeKind::Opaque || node.node == root.node)
    {
        return false;
    }

    // Up to the edited root: the node and every ancestor unlocked; the root must be reached (a node outside of the
    // edited group is not the user's to change). The depth of a tree of the core is bounded by MAXIMUM_DEPTH.
    PDFContentNodeId current = node.node;
    for (int depth = 0; depth <= PDFContentContainer::MAXIMUM_DEPTH + 2 && current.isValid(); ++depth)
    {
        if (current == root.node)
        {
            return true;
        }
        if (m_session->isNodeLocked(PDFContentNodeReference{ node.container, current }))
        {
            return false;
        }
        const PDFContentNodePointer parent = container->getParent(current);
        current = parent ? parent->getId() : PDFContentNodeId();
    }
    return false;
}

bool PDFAppEditContentContext::isComplexPage(const PDFContentDisplayCounts& counts)
{
    return counts.nodeCount > PDFAppEditContentScene::COMPLEX_PAGE_OBJECTS || counts.pathSegmentCount > PDFAppEditContentScene::COMPLEX_PAGE_PATH_SEGMENTS;
}

void PDFAppEditContentContext::connectSession()
{
    connect(m_session, &PDFContentEditSession::containerLoaded, this, &PDFAppEditContentContext::onContainerLoaded);
    connect(m_session, &PDFContentEditSession::containerFailed, this, &PDFAppEditContentContext::onContainerFailed);

    // Stage E5: the structure selection follows the structure model of the session
    connect(m_session, &PDFContentEditSession::modelChanged, this, &PDFAppEditContentContext::onSessionModelChanged);
    connect(m_session, &PDFContentEditSession::structureLoaded, this, &PDFAppEditContentContext::onSessionStructureLoaded);
}

void PDFAppEditContentContext::reloadDocument(PDFDocumentPointer document)
{
    if (PDFDeferredDeletion::isRetired(this) || !document || document == m_document)
    {
        return;
    }

    // Nothing of the old version runs any more: the queued commands and actions name its nodes
    m_queuedCommands.clear();
    m_queuedActions.clear();
    while (m_macroDepth > 0)
    {
        --m_macroDepth;
        m_session->getUndoStack()->endMacro();
    }
    m_lastRefusalText.clear();
    m_isolationPath.clear();
    m_partStatuses.clear();

    // The selection and the mode of the canvas end over the old session (their slots read it, and may close the
    // tool: guarded)
    QPointer<PDFAppEditContentContext> guard(this);
    m_selection->clear();
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    setLockedClickNode(PDFContentNodeReference());
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    applyStructureSelection(PDFAppEditContentStructureSelection());    // Its elements are numbers of the old model
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    m_toolController->cancel();
    m_toolController->activateSelectTool();
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The new session; the old one is cut off at once and deleted from the event loop (a caller up the stack may
    // still be inside of one of its functions). Its workers hold their own data; their queued results reach the old
    // session only and die with it.
    PDFContentEditSession* oldSession = m_session;
    oldSession->disconnect();
    m_document = document;
    m_session = new PDFContentEditSession(std::move(document), m_cms, this);
    connectSession();
    oldSession->deleteLater();

    // The page stays (clamped to the new version), its container is requested again
    const PDFInteger pageCount = getPageCount();
    if (m_pageIndex >= pageCount)
    {
        m_pageIndex = pageCount - 1;
    }
    const PDFContentContainerKey key = getPageKey();
    if (key.isValid() && !m_session->getContainer(key))
    {
        m_session->requestContainer(key);
    }

    Q_EMIT sessionReplaced();
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    Q_EMIT pageChanged(m_pageIndex);
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    Q_EMIT editingAllowedChanged();
}

bool PDFAppEditContentContext::execute(const PDFContentCommandPointer& command)
{
    if (!command || !isEditingAllowed())
    {
        // Nothing is told: the caller has asked at a moment, when its control should have been disabled
        return false;
    }

    // The slots of modelChanged run inside (the tool may be closed by them): the context is guarded
    QPointer<PDFAppEditContentContext> guard(this);
    QString errorText;
    const bool isExecuted = m_session->execute(command, &errorText);
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return isExecuted;
    }

    if (isExecuted)
    {
        m_lastRefusalText.clear();
        return true;
    }

    m_lastRefusalText = errorText;
    Q_EMIT commandRefused(errorText);
    return false;
}

void PDFAppEditContentContext::requestExecute(const PDFContentCommandPointer& command)
{
    if (!command || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    m_queuedCommands.push_back(command);
    if (!m_isCommandsQueued)
    {
        m_isCommandsQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppEditContentContext::onQueuedCommands, Qt::QueuedConnection);
    }
}

void PDFAppEditContentContext::onQueuedCommands()
{
    m_isCommandsQueued = false;

    // The commands requested until now, in their order; a command requested by a slot of these runs in the next turn
    std::vector<PDFContentCommandPointer> commands;
    commands.swap(m_queuedCommands);

    QPointer<PDFAppEditContentContext> guard(this);
    for (const PDFContentCommandPointer& command : commands)
    {
        execute(command);
        if (!guard || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }
    }
}

void PDFAppEditContentContext::beginMacro(const QString& text)
{
    ++m_macroDepth;
    m_session->getUndoStack()->beginMacro(text);
}

void PDFAppEditContentContext::endMacro()
{
    if (m_macroDepth > 0)
    {
        --m_macroDepth;
        m_session->getUndoStack()->endMacro();
    }
}

void PDFAppEditContentContext::commitPendingEdits()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT pendingEditsCommitRequested();
    }
}

void PDFAppEditContentContext::discardPendingEdits()
{
    Q_EMIT pendingEditsDiscardRequested();
}

void PDFAppEditContentContext::notifyEditingAboutToStop()
{
    if (isEditingAllowed() && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT editingAboutToStop();
    }
}

void PDFAppEditContentContext::setPreviewActive(bool isActive)
{
    if (m_isPreviewActive == isActive)
    {
        return;
    }

    // The parts finish their edits while the editing is still allowed (a typed text left empty is deleted); a slot may
    // close the tool or change the mode itself
    QPointer<PDFAppEditContentContext> guard(this);
    if (isActive)
    {
        notifyEditingAboutToStop();
        if (!guard || PDFDeferredDeletion::isRetired(this) || m_isPreviewActive == isActive)
        {
            return;
        }
    }

    m_isPreviewActive = isActive;
    Q_EMIT previewActiveChanged(isActive);
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT editingAllowedChanged();
    }
}

void PDFAppEditContentContext::setRunning(bool isRunning)
{
    if (m_isRunning == isRunning)
    {
        return;
    }

    if (isRunning)
    {
        QPointer<PDFAppEditContentContext> guard(this);
        notifyEditingAboutToStop();
        if (!guard || PDFDeferredDeletion::isRetired(this) || m_isRunning == isRunning)
        {
            return;
        }
    }

    m_isRunning = isRunning;
    Q_EMIT editingAllowedChanged();
}

void PDFAppEditContentContext::setCardRequested(const QString& cardId, bool isRequested)
{
    if (cardId.isEmpty() || m_requestedCards.contains(cardId) == isRequested)
    {
        return;
    }

    if (isRequested)
    {
        m_requestedCards.insert(cardId);
    }
    else
    {
        m_requestedCards.remove(cardId);
    }
    Q_EMIT cardsChanged();
}

void PDFAppEditContentContext::setSectionExpanded(const QString& sectionId, bool isExpanded)
{
    if (isExpanded)
    {
        m_expandedSections.insert(sectionId);
    }
    else
    {
        m_expandedSections.remove(sectionId);
    }
}

void PDFAppEditContentContext::setLockedClickNode(const PDFContentNodeReference& node)
{
    if (m_lockedClickNode == node)
    {
        return;
    }

    m_lockedClickNode = node;
    Q_EMIT cardsChanged();
}

// ---------------------------------------------------------------- the selection of the tab Structure (stage E5)

PDFAppEditContentStructureSelection PDFAppEditContentContext::getValidStructureSelection(const PDFAppEditContentStructureSelection& selection) const
{
    if (!selection.isElements())
    {
        return selection.isArtifacts() ? PDFAppEditContentStructureSelection::createArtifacts() : PDFAppEditContentStructureSelection();
    }

    const PDFContentStructureModelPointer model = m_session->getStructure();
    std::vector<PDFContentStructureElementId> elements;
    for (const PDFContentStructureElementId id : selection.elements)
    {
        const PDFContentStructureElement* element = (model && id > 0) ? model->getElement(id) : nullptr;
        if (element && !element->isRemoved && std::find(elements.cbegin(), elements.cend(), id) == elements.cend())
        {
            elements.push_back(id);
        }
    }

    return PDFAppEditContentStructureSelection::createElements(std::move(elements));
}

void PDFAppEditContentContext::applyStructureSelection(PDFAppEditContentStructureSelection selection)
{
    if (m_structureSelection == selection)
    {
        return;
    }

    m_structureSelection = std::move(selection);

    QPointer<PDFAppEditContentContext> guard(this);
    Q_EMIT structureSelectionChanged();
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    Q_EMIT cardsChanged();
}

void PDFAppEditContentContext::setStructureSelection(const PDFAppEditContentStructureSelection& selection)
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    PDFAppEditContentStructureSelection valid = getValidStructureSelection(selection);
    if (m_structureSelection == valid)
    {
        return;
    }

    if (!valid.isEmpty() && !m_selection->isEmpty())
    {
        // The cards of the tag stand instead of the cards of the selection: the objects are deselected first (the
        // slots of the selection run foreign code and may close the tool)
        QPointer<PDFAppEditContentContext> guard(this);
        m_selection->clear();
        if (!guard || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }

        // A slot of the selection may have changed the model: the elements are checked again
        valid = getValidStructureSelection(valid);
    }

    applyStructureSelection(std::move(valid));
}

bool PDFAppEditContentContext::isNodesDropTargetAt(const QPoint& globalPosition) const
{
    for (const PDFAppEditContentTabEntry* tab : m_registry->getTabs())
    {
        if (tab->isNodesDropTargetAt(this, globalPosition))
        {
            return true;
        }
    }

    return false;
}

void PDFAppEditContentContext::onObjectSelectionChanged()
{
    if (!m_selection->isEmpty() && !m_structureSelection.isEmpty())
    {
        applyStructureSelection(PDFAppEditContentStructureSelection());
    }
}

void PDFAppEditContentContext::onSessionModelChanged(const PDFContentChange& change)
{
    if (change.isStructureChanged && !m_structureSelection.isEmpty())
    {
        applyStructureSelection(getValidStructureSelection(m_structureSelection));
    }
}

void PDFAppEditContentContext::onSessionStructureLoaded()
{
    if (!m_structureSelection.isEmpty())
    {
        applyStructureSelection(getValidStructureSelection(m_structureSelection));
    }
}

void PDFAppEditContentContext::showNotice(const PDFAppEditContentNoticeRequest& request)
{
    if (request.isValid() && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT noticeRequested(request);
    }
}

void PDFAppEditContentContext::hideNotice(const QString& noticeId)
{
    if (!noticeId.isEmpty() && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT noticeHideRequested(noticeId);
    }
}

void PDFAppEditContentContext::requestContextMenu(const QString& menuId, const QPoint& globalPosition)
{
    if (!menuId.isEmpty() && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT contextMenuRequested(menuId, globalPosition);
    }
}

bool PDFAppEditContentContext::triggerAction(const QString& actionId, const QString& choiceId)
{
    if (PDFDeferredDeletion::isRetired(this) || !m_registry->findAction(actionId))
    {
        return false;
    }

    m_queuedActions.push_back(QueuedAction{ actionId, choiceId });
    if (!m_isActionsQueued)
    {
        m_isActionsQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppEditContentContext::onQueuedActions, Qt::QueuedConnection);
    }
    return true;
}

void PDFAppEditContentContext::onQueuedActions()
{
    m_isActionsQueued = false;

    std::vector<QueuedAction> actions;
    actions.swap(m_queuedActions);

    QPointer<PDFAppEditContentContext> guard(this);
    for (const QueuedAction& action : actions)
    {
        if (action.isApplicationCommand)
        {
            // The tool or the entry may close the tool
            runApplicationCommand(action.actionId);
            if (!guard || PDFDeferredDeletion::isRetired(this))
            {
                return;
            }
            continue;
        }

        // The state is read again now: the action may not apply any more (the selection changed, Preview is on)
        const PDFAppEditContentActionEntry* entry = m_registry->findAction(action.actionId);
        if (!entry || !entry->isVisible(this) || !entry->isEnabled(this))
        {
            continue;
        }

        // The entry is foreign code: it may close the tool
        if (action.choiceId.isEmpty())
        {
            entry->trigger(this);
        }
        else
        {
            entry->triggerChoice(this, action.choiceId);
        }
        if (!guard || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }
    }
}

PDFAppToolCommandState PDFAppEditContentContext::getApplicationCommandState(const QString& commandId) const
{
    // Undo, Redo, Save and Save As are the shell's (its own undo target, the save question)
    if (commandId.isEmpty() || PDFAppEditContentKeyTable::getShellCommandIds().contains(commandId))
    {
        return PDFAppToolCommandState::NotHandled;
    }

    // The active tool first (typing answers the clipboard commands for its characters)
    if (const PDFAppEditContentTool* tool = m_toolController ? m_toolController->getActiveTool() : nullptr)
    {
        const PDFAppToolCommandState state = tool->getApplicationCommandState(commandId);
        if (state != PDFAppToolCommandState::NotHandled)
        {
            return isEditingAllowed() ? state : PDFAppToolCommandState::Disabled;
        }
    }

    // Then the action entry, which answers the command; none = not the tool's ("hidden, not disabled")
    const PDFAppEditContentActionEntry* entry = m_registry->findActionByApplicationCommand(commandId);
    if (!entry)
    {
        return PDFAppToolCommandState::NotHandled;
    }
    if (PDFDeferredDeletion::isRetired(this))
    {
        return PDFAppToolCommandState::Disabled;
    }
    return entry->isVisible(this) && entry->isEnabled(this) ? PDFAppToolCommandState::Enabled : PDFAppToolCommandState::Disabled;
}

bool PDFAppEditContentContext::handleApplicationCommand(const QString& commandId)
{
    if (PDFDeferredDeletion::isRetired(this) || getApplicationCommandState(commandId) != PDFAppToolCommandState::Enabled)
    {
        return false;
    }

    // From the event loop as every action (the caller may be a slot of QMenu::triggered or a key event)
    m_queuedActions.push_back(QueuedAction{ commandId, QString(), true });
    if (!m_isActionsQueued)
    {
        m_isActionsQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppEditContentContext::onQueuedActions, Qt::QueuedConnection);
    }
    return true;
}

void PDFAppEditContentContext::runApplicationCommand(const QString& commandId)
{
    // The state is read again now (the selection, the tool, Preview may have changed since the request)
    if (getApplicationCommandState(commandId) != PDFAppToolCommandState::Enabled)
    {
        return;
    }

    PDFAppEditContentTool* tool = m_toolController ? m_toolController->getActiveTool() : nullptr;
    if (tool && tool->getApplicationCommandState(commandId) == PDFAppToolCommandState::Enabled)
    {
        tool->handleApplicationCommand(commandId);
        return;
    }

    if (const PDFAppEditContentActionEntry* entry = m_registry->findActionByApplicationCommand(commandId))
    {
        entry->trigger(this);
    }
}

void PDFAppEditContentContext::onContainerLoaded(const PDFContentContainerKey& key)
{
    if (key == getContainerKey())
    {
        QPointer<PDFAppEditContentContext> guard(this);
        Q_EMIT containerChanged();
        if (guard && !PDFDeferredDeletion::isRetired(this))
        {
            Q_EMIT editingAllowedChanged();
        }
    }
}

void PDFAppEditContentContext::onContainerFailed(const PDFContentContainerKey& key, const QString& errorText)
{
    Q_UNUSED(errorText);
    if (key == getContainerKey())
    {
        Q_EMIT containerChanged();
    }
}

void PDFAppEditContentContext::retire()
{
    // Nothing queued runs any more (the queued slots find the lists empty; the gate of the retired objects drops
    // them anyway); an open macro is closed so that the undo stack stays consistent for a run, which may still
    // read a snapshot. No signal.
    m_queuedCommands.clear();
    m_queuedActions.clear();
    while (m_macroDepth > 0)
    {
        --m_macroDepth;
        m_session->getUndoStack()->endMacro();
    }
}

// ---------------------------------------------------------------- PDFAppEditContentGeometryHelper

QRectF PDFAppEditContentGeometryHelper::getNodeBoundingBox(const PDFContentContainer& container, PDFContentNodeId nodeId)
{
    // R12-4: the box of a node under its effective override is computed in one place - the core (the covering check of
    // Merge Texts uses it too); nothing of the GUI needs more than that
    return container.getDrawnBoundingBox(nodeId);
}

std::optional<QTransform> PDFAppEditContentGeometryHelper::getContainerToPageMatrix(const PDFContentEditSession& session,
                                                                                    const PDFContentContainerKey& key,
                                                                                    const std::vector<PDFAppEditContentIsolationLevel>& isolationPath)
{
    QTransform matrix;
    PDFContentContainerKey current = key;

    // From the innermost level outward, each level once
    for (auto it = isolationPath.crbegin(); it != isolationPath.crend() && current.kind != PDFContentContainerKey::Kind::Page; ++it)
    {
        const PDFAppEditContentIsolationLevel& level = *it;
        if (level.root.container != current || !level.entry.isValid() || level.entry.container == current)
        {
            // A group of the same container, or a level of another container (an outer one, reached later)
            continue;
        }

        const PDFContentContainerPointer container = session.getContainer(current);
        if (!container)
        {
            return std::nullopt;
        }

        if (current.kind == PDFContentContainerKey::Kind::PatternCell)
        {
            // Pattern space -> the default space of the content, which uses the pattern (ISO 32000-2, 8.7.3.1)
            matrix = matrix * container->getMatrix();
        }
        else
        {
            // Form space -> the space of its use by /Matrix, then as the content draws the use
            const PDFContentContainerPointer entryContainer = session.getContainer(level.entry.container);
            const PDFContentNodePointer entry = entryContainer ? entryContainer->getNode(level.entry.node) : PDFContentNodePointer();
            if (!entry)
            {
                return std::nullopt;
            }

            QTransform useMatrix = entry->getState() ? entry->getState()->getCurrentTransformationMatrix() : QTransform();
            const std::optional<PDFContentStateOverride> override = entryContainer->getEffectiveOverride(entry->getId());
            if (override)
            {
                useMatrix = override->transform * useMatrix;
            }
            matrix = matrix * container->getMatrix() * useMatrix;
        }
        current = level.entry.container;
    }

    if (current.kind != PDFContentContainerKey::Kind::Page)
    {
        return std::nullopt;
    }
    return matrix;
}

QRectF PDFAppEditContentGeometryHelper::getPageBoundingBox(const PDFAppEditContentContext* context, const PDFContentNodeReference& node)
{
    const PDFContentEditSession* session = context ? context->getSession() : nullptr;
    const PDFContentContainerPointer container = session && node.isValid() ? session->getContainer(node.container) : PDFContentContainerPointer();
    if (!container)
    {
        return QRectF();
    }

    const QRectF box = getNodeBoundingBox(*container, node.node);
    if (box.isNull() || node.container.kind == PDFContentContainerKey::Kind::Page)
    {
        return box;
    }

    const std::optional<QTransform> matrix = getContainerToPageMatrix(*session, node.container, context->getIsolationPath());
    return matrix ? matrix->mapRect(box) : QRectF();
}

}   // namespace pdf

#include "moc_pdfappeditcontentcontext.cpp"
