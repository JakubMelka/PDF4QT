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

#include "pdfappeditcontentisolation.h"

#include "pdfappeditcontentcards_groups.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentpanels_objects.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontentview.h"
#include "pdfapplocale.h"
#include "pdfcomponentbadges.h"
#include "pdfcomponentbuttons.h"
#include "pdfcomponentsections.h"
#include "pdfcontentcommands_groups.h"
#include "pdfcontentcommands_shapes.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentgroups.h"
#include "pdfcontentnode.h"
#include "pdfdeferreddeletion.h"
#include "pdfpainterutils.h"
#include "pdfthemecolors.h"
#include "pdfthemefonts.h"
#include "pdfthememanager.h"

#include <QCoreApplication>
#include <QFontMetricsF>
#include <QGraphicsItem>
#include <QHBoxLayout>
#include <QPaintEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QStringList>

#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <vector>

namespace pdf
{

// Edit Content, stage E4, package P43. The contract is the head of pdfappeditcontentisolation.h (contract 12). The
// file holds the controller of the isolation (the service ISOLATION: the one caller of
// PDFAppEditContentContext::setIsolationPath), the bar above the page, the actions Enter Group, Leave and Edit Pattern
// Cell and the status text of a level. Nothing here keeps a level: the path is read from the context at every use.

/// What the controller, the bar and the actions ask about a node and a level (static functions only)
class PDFAppEditContentIsolationHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentIsolationHelper)

public:
    PDFAppEditContentIsolationHelper() = delete;

    using Level = PDFAppEditContentIsolationLevel;

    /// The identifier of the status text of the isolation (PDFAppEditContentContext::setPartStatusText) and of the
    /// notice of a container, which cannot be loaded
    static constexpr const char* PART_ID = "isolation";
    static constexpr const char* NOTICE_ID = "isolation-failed";

    /// The measures of the bar (the frame -isolation, `isolation-bar`): 54 px high, 12 px from the edges of the view
    /// and 10 px from its top, radius 8, padding 8 / 12, gap 8
    static constexpr int BAR_HEIGHT = 54;
    static constexpr int BAR_MARGIN_SIDE = 12;
    static constexpr int BAR_MARGIN_TOP = 10;
    static constexpr int BAR_PADDING_VERTICAL = 8;
    static constexpr int BAR_PADDING_HORIZONTAL = 12;
    static constexpr int BAR_GAP = 8;
    static constexpr qreal BAR_RADIUS = 8.0;
    static constexpr int BAR_ICON = 16;

    /// What a node is entered as
    enum class Target
    {
        None,   ///< It cannot be entered
        Group,  ///< A Group or a MarkedContent: a level of the same container
        Form,   ///< A use of a form: the container of the form
        Cell    ///< An object with a tiling pattern: the container of the cell
    };

    /// The answer of resolve
    struct Resolved
    {
        Target target = Target::None;
        PDFContentContainerKey key;     ///< Form, Cell: the container of the level
        QString title;                  ///< The name of the segment of the bar
    };

    static PDFContentNodePointer getNode(const PDFContentEditSession* session, const PDFContentNodeReference& reference)
    {
        const PDFContentContainerPointer container = session && reference.isValid() ? session->getContainer(reference.container) : PDFContentContainerPointer();
        return container ? container->getNode(reference.node) : PDFContentNodePointer();
    }

    /// The name the tab Objects shows for a node, which has one: the name of the resource of a form, the name of the
    /// layer or the tag of a marked content - read through the one source of the row (a layer by the layers model of
    /// the session: a rename is a command, the document keeps the old name until the write). Empty for a group (its
    /// row shows the number of its objects, no name).
    static QString getName(const PDFContentNode& node, const PDFContentEditSession* session)
    {
        switch (node.getKind())
        {
            case PDFContentNodeKind::FormUse:
            case PDFContentNodeKind::MarkedContent:
                return PDFAppEditContentObjectsModel::getRowDetail(node, session);

            default:
                break;
        }
        return QString();
    }

    /// The tiling pattern of the fill of the node, else of its stroke; not valid for a node without one
    static PDFObjectReference getTilingPattern(const PDFContentEditSession* session, const PDFContentNodeReference& reference)
    {
        for (const bool isStroking : { false, true })
        {
            const PDFObject pattern = PDFContentPatterns::getPatternOfNode(session, reference.container, reference.node, isStroking);
            if (!pattern.isReference())
            {
                continue;
            }

            const std::optional<PDFContentPatternInfo> info = PDFContentPatterns::describe(session, pattern);
            if (info && info->kind != PDFContentPatternInfo::Kind::Shading)
            {
                return pattern.getReference();
            }
        }
        return PDFObjectReference();
    }

    /// The node is a descendant of the edited root (not the root itself). Up by the parents, bounded by the depth
    /// of the tree.
    static bool isInsideEditedRoot(const PDFAppEditContentContext* context, const PDFContentContainer& container, PDFContentNodeId node)
    {
        const PDFContentNodeReference root = context->getEditedRoot();
        if (root.container != container.getKey() || !root.node.isValid() || node == root.node)
        {
            return false;
        }

        PDFContentNodeId current = node;
        for (int depth = 0; depth <= PDFContentContainer::MAXIMUM_DEPTH + 2; ++depth)
        {
            const PDFContentNodePointer parent = container.getParent(current);
            if (!parent)
            {
                return false;
            }
            if (parent->getId() == root.node)
            {
                return true;
            }
            current = parent->getId();
        }
        return false;
    }

    /// The container is a level of the path already (a form, which draws itself; a pattern used in its own cell)
    static bool hasContainer(const std::vector<Level>& path, const PDFContentContainerKey& key)
    {
        for (const Level& level : path)
        {
            if (level.root.container == key)
            {
                return true;
            }
        }
        return false;
    }

    /// What the node is entered as now (contract 12, "What can be entered"); Target::None for everything else
    static Resolved resolve(const PDFAppEditContentContext* context, const PDFContentNodeReference& reference)
    {
        Resolved resolved;
        const PDFContentEditSession* session = context ? context->getSession() : nullptr;
        const std::vector<Level>& path = context ? context->getIsolationPath() : std::vector<Level>();
        const PDFContentContainerPointer container = session && reference.isValid() && reference.container == context->getContainerKey() ? session->getContainer(reference.container)
                                                                                                                                         : PDFContentContainerPointer();
        const PDFContentNodePointer node = container ? container->getNode(reference.node) : PDFContentNodePointer();
        if (!node || int(path.size()) >= PDFContentEditSession::MAXIMUM_CONTAINER_NESTING || !isInsideEditedRoot(context, *container, reference.node))
        {
            return resolved;
        }

        const PDFDocument* document = session->getDocument();
        switch (node->getKind())
        {
            case PDFContentNodeKind::Group:
            case PDFContentNodeKind::MarkedContent:
                resolved.target = Target::Group;
                break;

            case PDFContentNodeKind::FormUse:
            {
                const PDFContentContainerKey key = PDFContentContainerKey::createForm(node->getData().xobject);
                if (!key.isValid() || hasContainer(path, key))
                {
                    return resolved;
                }
                resolved.target = Target::Form;
                resolved.key = key;
                break;
            }

            case PDFContentNodeKind::Path:
            case PDFContentNodeKind::TextObject:
            {
                const PDFContentContainerKey key = PDFContentContainerKey::createPatternCell(getTilingPattern(session, reference));
                if (!key.isValid() || key == reference.container || hasContainer(path, key))
                {
                    return resolved;
                }
                resolved.target = Target::Cell;
                resolved.key = key;
                resolved.title = tr("Tiling pattern");
                return resolved;
            }

            default:
                return resolved;
        }

        resolved.title = getName(*node, session);
        if (resolved.title.isEmpty())
        {
            resolved.title = PDFAppEditContentObjectsModel::getKindText(*node, document);
        }
        return resolved;
    }

    /// The level of a resolved node; no value, while the container of a form or of a cell is not loaded
    static std::optional<Level> createLevel(const PDFContentEditSession* session, const PDFContentNodeReference& reference, const Resolved& resolved)
    {
        Level level;
        level.title = resolved.title;
        switch (resolved.target)
        {
            case Target::Group:
                level.root = reference;
                return level;

            case Target::Form:
            case Target::Cell:
            {
                const PDFContentContainerPointer container = session ? session->getContainer(resolved.key) : PDFContentContainerPointer();
                if (!container || !container->getRoot())
                {
                    return std::nullopt;
                }
                level.root = PDFContentNodeReference{ resolved.key, container->getRoot()->getId() };
                level.entry = reference;
                return level;
            }

            case Target::None:
                break;
        }
        return std::nullopt;
    }

    /// The level is valid (contract 12, "What leaves": Undo, Redo, any command): its root exists in its loaded
    /// container, and its entry - when it has one - exists and still leads to the container of the root
    static bool isLevelValid(const PDFContentEditSession* session, const Level& level)
    {
        const PDFContentNodePointer root = getNode(session, level.root);
        if (!root)
        {
            return false;
        }

        if (!level.entry.isValid())
        {
            return root->getKind() == PDFContentNodeKind::Group || root->getKind() == PDFContentNodeKind::MarkedContent;
        }

        const PDFContentNodePointer entry = getNode(session, level.entry);
        if (!entry)
        {
            return false;
        }

        switch (entry->getKind())
        {
            case PDFContentNodeKind::FormUse:
                return PDFContentContainerKey::createForm(entry->getData().xobject) == level.root.container;

            case PDFContentNodeKind::Path:
            case PDFContentNodeKind::TextObject:
            {
                // The fill or the stroke still has the pattern of the cell
                for (const bool isStroking : { false, true })
                {
                    const PDFObject pattern = PDFContentPatterns::getPatternOfNode(session, level.entry.container, level.entry.node, isStroking);
                    if (pattern.isReference() && PDFContentContainerKey::createPatternCell(pattern.getReference()) == level.root.container)
                    {
                        return true;
                    }
                }
                return false;
            }

            default:
                break;
        }
        return false;
    }

    /// The one selected node, when it can be entered as a group or as a form (Enter Group); not valid otherwise
    static PDFContentNodeReference getEnterableSelection(const PDFAppEditContentContext* context)
    {
        const PDFAppEditContentSelection* selection = context ? context->getSelection() : nullptr;
        if (!selection || selection->getCount() != 1)
        {
            return PDFContentNodeReference();
        }

        const PDFContentNodeReference node = selection->getKeyNode();
        const Target target = resolve(context, node).target;
        return target == Target::Group || target == Target::Form ? node : PDFContentNodeReference();
    }

    /// The one selected object, whose fill (else stroke) is a tiling pattern with a cell, which can be entered (Edit
    /// Pattern Cell); not valid otherwise
    static PDFContentNodeReference getCellSelection(const PDFAppEditContentContext* context)
    {
        const PDFAppEditContentSelection* selection = context ? context->getSelection() : nullptr;
        if (!selection || selection->getCount() != 1)
        {
            return PDFContentNodeReference();
        }

        const PDFContentNodeReference node = selection->getKeyNode();
        return resolve(context, node).target == Target::Cell ? node : PDFContentNodeReference();
    }

    /// The number of the uses of the content of a level, which is shared (a form, a pattern cell); 0 for a level of a
    /// group and for a level, whose uses are not known
    static PDFInteger getUseCount(const PDFAppEditContentContext* context, const Level& level)
    {
        if (!level.entry.isValid() || level.root.container.kind == PDFContentContainerKey::Kind::Page)
        {
            return 0;
        }
        return PDFAppEditContentGroupCards::getUses(context, level.root.container.reference).count;
    }

    /// The status text of the innermost level (the frames -isolation and -group-isolation); empty on the page
    static QString getStatusText(const PDFAppEditContentContext* context)
    {
        const PDFContentEditSession* session = context ? context->getSession() : nullptr;
        if (!session || context->getIsolationPath().empty())
        {
            return QString();
        }

        const Level& level = context->getIsolationPath().back();
        QString text;
        if (level.entry.isValid() && level.root.container.kind == PDFContentContainerKey::Kind::PatternCell)
        {
            text = tr("Inside the cell of the tiling pattern");
        }
        else if (level.entry.isValid())
        {
            const PDFContentNodePointer entry = getNode(session, level.entry);
            const QString name = entry ? getName(*entry, session) : QString();
            if (PDFContentTransparencyGroups::isGroup(session, level.entry.container, level.entry.node))
            {
                text = name.isEmpty() ? tr("Inside the transparency group") : tr("Inside the transparency group “%1”").arg(name);
            }
            else
            {
                text = name.isEmpty() ? tr("Inside the form XObject") : tr("Inside the form XObject “%1”").arg(name);
            }
        }
        else
        {
            const PDFContentNodePointer root = getNode(session, level.root);
            const QString name = root ? getName(*root, session) : QString();
            if (root && root->getKind() == PDFContentNodeKind::MarkedContent)
            {
                text = name.isEmpty() ? tr("Inside the marked content") : tr("Inside the marked content “%1”").arg(name);
            }
            else if (root && PDFAppEditContentObjectsModel::isClippingGroup(*root))
            {
                text = tr("Inside the clipping group");
            }
            else
            {
                text = tr("Inside the group");
            }
        }

        QStringList parts{ text, tr("the rest of the page is dimmed"), tr("Esc leaves") };

        // A read-only level says why (the issue of the container: a new object of the session can be changed after
        // the changes are applied)
        const PDFContentContainerPointer container = session->getContainer(level.root.container);
        if (container && container->isReadOnly())
        {
            bool isNewObject = false;
            for (const PDFContentIssue& issue : container->getIssues())
            {
                isNewObject = isNewObject || issue.kind == PDFContentIssue::Kind::PastedForm;
            }
            parts << (isNewObject ? tr("it can be changed after the changes are applied") : tr("it cannot be read completely and cannot be changed"));
        }
        return parts.join(QStringLiteral(" · "));
    }
};

/// The controller of the isolation (the service ISOLATION; contract 12): the one listener of isolationRequested and
/// leaveIsolationRequested of the context and the one caller of setIsolationPath. A child of the context; it keeps
/// only the ONE request, which waits for its container. No signal of its own: every function ends with the call,
/// which emits (setIsolationPath, the selection, the status text, a notice), and after each step, which emits, it
/// checks that it is alive.
class PDFAppEditContentIsolationController : public QObject
{
public:
    using Helper = PDFAppEditContentIsolationHelper;
    using Level = PDFAppEditContentIsolationLevel;

    explicit PDFAppEditContentIsolationController(PDFAppEditContentContext* context, QObject* parent) :
        QObject(parent),
        m_context(context)
    {
        setObjectName(QStringLiteral("editContentIsolation"));
        if (!context)
        {
            return;
        }

        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::isolationRequested, this, &PDFAppEditContentIsolationController::onIsolationRequested);
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::leaveIsolationRequested, this, &PDFAppEditContentIsolationController::onLeaveRequested);
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::sessionReplaced, this, &PDFAppEditContentIsolationController::onSessionReplaced);
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::pageChanged, this, &PDFAppEditContentIsolationController::onPageChanged);
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::containerChanged, this, &PDFAppEditContentIsolationController::onContainerChanged);
        connectSession();
    }

private:
    bool isAlive() const
    {
        return m_context && !PDFDeferredDeletion::isRetired(this);
    }

    void connectSession()
    {
        PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr;
        if (!session)
        {
            return;
        }

        PDFDeferredDeletion::connect(session, &PDFContentEditSession::containerLoaded, this, &PDFAppEditContentIsolationController::onContainerLoaded, Qt::UniqueConnection);
        PDFDeferredDeletion::connect(session, &PDFContentEditSession::containerFailed, this, &PDFAppEditContentIsolationController::onContainerFailed, Qt::UniqueConnection);
        PDFDeferredDeletion::connect(session, &PDFContentEditSession::modelChanged, this, &PDFAppEditContentIsolationController::onModelChanged, Qt::UniqueConnection);
    }

    void forgetPending()
    {
        m_pendingNode = PDFContentNodeReference();
        m_pendingKey = PDFContentContainerKey();
    }

    /// The steps 1 - 3 of an enter and of a leave: the pending values of the cards are committed for the old
    /// selection, the tool Select takes over, the selection is cleared. \returns false, when the controller or the
    /// context is gone, or (\p isToolRequired) a tool cannot be ended.
    bool prepare(bool isToolRequired)
    {
        QPointer<PDFAppEditContentIsolationController> guard(this);
        m_context->commitPendingEdits();
        if (!guard || !isAlive())
        {
            return false;
        }

        // A drag of the active tool - of the tool Select too, which is not switched - ends without a command: its nodes
        // and its matrix are of the container, which changes now (a press while a cell loads, Ctrl+Z with the button
        // held inside of a level)
        QPointer<PDFAppEditContentToolController> tools = m_context->getToolController();
        if (tools && tools->isDragActive())
        {
            tools->cancel();
            if (!guard || !isAlive())
            {
                return false;
            }
        }

        // The tool Select itself is not started again: it asks from its own event (a double click, Enter)
        const QString selectId = QString::fromLatin1(PDFAppEditContentToolIds::SELECT);
        if (tools && !tools->getActiveToolId().isEmpty() && tools->getActiveToolId() != selectId)
        {
            tools->activateSelectTool();
            if (!guard || !isAlive())
            {
                return false;
            }
            if (isToolRequired && (!tools || tools->getActiveToolId() != selectId))
            {
                return false;
            }
        }

        if (PDFAppEditContentSelection* selection = m_context->getSelection())
        {
            selection->clear();
        }
        return guard && isAlive();
    }

    /// The order of an enter (contract 12): commit, Select, the empty selection, the path - last
    void enter(const PDFContentNodeReference& node)
    {
        if (!isAlive() || Helper::resolve(m_context.data(), node).target == Helper::Target::None || !prepare(true))
        {
            return;
        }

        // The steps above ran foreign code (a committed value is a command): the node is asked again
        const Helper::Resolved resolved = Helper::resolve(m_context.data(), node);
        const std::optional<Level> level = Helper::createLevel(m_context->getSession(), node, resolved);
        if (!level)
        {
            return;
        }

        std::vector<Level> path = m_context->getIsolationPath();
        path.push_back(*level);
        m_context->setIsolationPath(std::move(path));
    }

    /// The order of a leave of \p levelCount levels (contract 12): commit, Select, the empty selection, the shorter
    /// path, and last the selection of the node, through which the outermost left level was entered
    void leave(int levelCount)
    {
        if (!isAlive() || levelCount <= 0 || m_context->getIsolationPath().empty() || !prepare(false))
        {
            return;
        }

        std::vector<Level> path = m_context->getIsolationPath();
        const size_t count = qMin(size_t(levelCount), path.size());
        if (count == 0)
        {
            return;
        }

        const Level left = path[path.size() - count];
        path.resize(path.size() - count);

        QPointer<PDFAppEditContentIsolationController> guard(this);
        m_context->setIsolationPath(std::move(path));
        if (!guard || !isAlive())
        {
            return;
        }

        // The user sees what he has just left: the use of the form, the object with the pattern, the group - when it
        // still exists and is of the container edited now
        const PDFContentNodeReference entry = left.entry.isValid() ? left.entry : left.root;
        PDFAppEditContentSelection* selection = m_context->getSelection();
        if (selection && entry.container == m_context->getContainerKey() && Helper::getNode(m_context->getSession(), entry))
        {
            selection->setNode(entry);
        }
    }

    void updateStatus()
    {
        if (isAlive())
        {
            // The last call: it emits partStatusTextChanged
            m_context->setPartStatusText(QString::fromLatin1(Helper::PART_ID), Helper::getStatusText(m_context.data()), false);
        }
    }

    void onIsolationRequested(const PDFContentNodeReference& node)
    {
        // Any request forgets the one, which waits for its container
        forgetPending();
        if (!isAlive())
        {
            return;
        }

        const Helper::Resolved resolved = Helper::resolve(m_context.data(), node);
        if (resolved.target == Helper::Target::None)
        {
            return;
        }

        PDFContentEditSession* session = m_context->getSession();
        if (resolved.target != Helper::Target::Group && !session->getContainer(resolved.key))
        {
            // containerLoaded or containerFailed follows from the event loop
            m_pendingNode = node;
            m_pendingKey = resolved.key;
            session->requestContainer(resolved.key);
            return;
        }

        enter(node);
    }

    void onLeaveRequested(int levelCount)
    {
        forgetPending();
        leave(levelCount);
    }

    void onContainerLoaded(const PDFContentContainerKey& key)
    {
        if (!m_pendingNode.isValid() || key != m_pendingKey || !isAlive())
        {
            return;
        }

        // The request is still the pending one: entered, when the node still exists and still leads to the container
        const PDFContentNodeReference node = m_pendingNode;
        forgetPending();
        if (Helper::resolve(m_context.data(), node).key == key)
        {
            enter(node);
        }
    }

    void onContainerFailed(const PDFContentContainerKey& key, const QString& errorText)
    {
        if (!m_pendingNode.isValid() || key != m_pendingKey || !isAlive())
        {
            return;
        }

        forgetPending();

        PDFAppEditContentNoticeRequest request;
        request.id = QString::fromLatin1(Helper::NOTICE_ID);
        request.kind = PDFAppEditContentNoticeRequest::Kind::Event;
        request.severity = PDFAppEditContentNoticeRequest::Severity::Warning;
        request.title = Helper::tr("The content cannot be opened");
        request.text = errorText.isEmpty() ? Helper::tr("The content of the object cannot be read.") : errorText;
        m_context->showNotice(request);
    }

    void onModelChanged(const PDFContentChange& change)
    {
        Q_UNUSED(change);

        // The path is checked from the event loop, one check pending at a time: the other listeners of modelChanged
        // must see one consistent state (contract 12)
        if (m_isValidationQueued || !isAlive() || (m_context->getIsolationPath().empty() && !m_pendingNode.isValid()))
        {
            return;
        }

        m_isValidationQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppEditContentIsolationController::onValidatePath, Qt::QueuedConnection);
    }

    void onValidatePath()
    {
        // Undo and Redo never enter a level (contract 12): the selection takes only the nodes of the edited root of a
        // selection request of the session (PDFAppEditContentSelection::onSelectionChangeRequested), so a step made
        // inside of a form and undone on the page selects nothing here
        m_isValidationQueued = false;
        if (!isAlive())
        {
            return;
        }

        const PDFContentEditSession* session = m_context->getSession();
        if (m_pendingNode.isValid() && !Helper::getNode(session, m_pendingNode))
        {
            forgetPending();
        }

        // The path is cut in front of the first level, which is not valid (at most MAXIMUM_CONTAINER_NESTING levels)
        const std::vector<Level>& path = m_context->getIsolationPath();
        size_t valid = 0;
        while (valid < path.size() && Helper::isLevelValid(session, path[valid]))
        {
            ++valid;
        }

        if (valid < path.size())
        {
            leave(int(path.size() - valid));
        }
    }

    void onSessionReplaced()
    {
        forgetPending();
        connectSession();
        updateStatus();
    }

    void onPageChanged(PDFInteger pageIndex)
    {
        Q_UNUSED(pageIndex);
        forgetPending();
        updateStatus();
    }

    void onContainerChanged()
    {
        updateStatus();
    }

    QPointer<PDFAppEditContentContext> m_context;
    PDFContentNodeReference m_pendingNode;      ///< The one request, which waits for its container (not valid: none)
    PDFContentContainerKey m_pendingKey;        ///< The container it waits for
    bool m_isValidationQueued = false;
};

/// The bar above the page (the frames -isolation and -group-isolation; contract 12): the path by names, the tag
/// "Editing all N uses" of a shared content, the button Leave. A part built by the canvas (the place TopBar); it reads
/// the path from the context at every change and keeps nothing of it. An empty path: an empty size hint and hidden -
/// the canvas places it by its Show / Hide events.
class PDFAppEditContentIsolationBar : public QWidget
{
public:
    using Helper = PDFAppEditContentIsolationHelper;
    using Level = PDFAppEditContentIsolationLevel;

    explicit PDFAppEditContentIsolationBar(PDFAppEditContentContext* context, QWidget* parent) :
        QWidget(parent),
        m_context(context)
    {
        setObjectName(QStringLiteral("editContentIsolationBar"));

        QHBoxLayout* layout = new QHBoxLayout(this);
        layout->setContentsMargins(Helper::BAR_MARGIN_SIDE + Helper::BAR_PADDING_HORIZONTAL, Helper::BAR_MARGIN_TOP + Helper::BAR_PADDING_VERTICAL,
                                   Helper::BAR_MARGIN_SIDE + Helper::BAR_PADDING_HORIZONTAL, Helper::BAR_PADDING_VERTICAL);
        layout->setSpacing(Helper::BAR_GAP);

        PDFIconBadge* icon = new PDFIconBadge(QStringLiteral("group-enter"), Helper::BAR_ICON, Helper::BAR_ICON, this);
        icon->setColors(std::nullopt, PDFThemeColors::IconDefault);
        layout->addWidget(icon);

        m_path = new PDFPathBar(this);
        m_path->setObjectName(QStringLiteral("editContentIsolationPath"));
        layout->addWidget(m_path);

        m_tag = new PDFTag(this);
        m_tag->setObjectName(QStringLiteral("editContentIsolationTag"));
        layout->addWidget(m_tag);
        layout->addStretch(1);

        m_leave = new QPushButton(Helper::tr("Leave"), this);
        m_leave->setObjectName(QStringLiteral("editContentIsolationLeave"));
        layout->addWidget(m_leave);

        // The children are of the bar: plain connections with the bar as the context object
        connect(m_path, &PDFPathBar::segmentActivated, this, &PDFAppEditContentIsolationBar::onSegmentActivated);
        connect(m_leave, &QPushButton::clicked, this, &PDFAppEditContentIsolationBar::onLeaveClicked);

        if (context)
        {
            PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::containerChanged, this, &PDFAppEditContentIsolationBar::onPathChanged);
            PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::pageChanged, this, &PDFAppEditContentIsolationBar::onPathChanged);
            PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::sessionReplaced, this, &PDFAppEditContentIsolationBar::onPathChanged);
            if (PDFAppEditContentPatternService* patterns = qobject_cast<PDFAppEditContentPatternService*>(context->getService(QString::fromLatin1(PDFAppEditContentServiceIds::PATTERNS))))
            {
                // The number of the uses may have changed (the owners of the document have arrived, a command)
                PDFDeferredDeletion::connect(patterns, &PDFAppEditContentPatternService::choicesChanged, this, &PDFAppEditContentIsolationBar::onPathChanged);
            }
        }

        updateContent();
    }

    virtual QSize sizeHint() const override
    {
        // Hidden by the canvas, when the hint is empty
        if (!m_context || m_context->getIsolationPath().empty())
        {
            return QSize();
        }
        return QSize(QWidget::sizeHint().width(), Helper::BAR_MARGIN_TOP + Helper::BAR_HEIGHT);
    }

    virtual QSize minimumSizeHint() const override
    {
        return QSize(0, sizeHint().height());
    }

protected:
    virtual void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);

        // The surface of the bar: bg/surface, the border 1 px border/default, radius 8; the strip around it shows the
        // view below
        PDFThemeManager* theme = PDFThemeManager::getInstance();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF frame = QRectF(rect()).adjusted(Helper::BAR_MARGIN_SIDE + 0.5, Helper::BAR_MARGIN_TOP + 0.5, -Helper::BAR_MARGIN_SIDE - 0.5, -0.5);
        painter.setPen(QPen(theme->getColor(PDFThemeColors::BorderDefault), 1.0));
        painter.setBrush(theme->getColor(PDFThemeColors::BgSurface));
        painter.drawRoundedRect(frame, Helper::BAR_RADIUS, Helper::BAR_RADIUS);
    }

    virtual void changeEvent(QEvent* event) override
    {
        QWidget::changeEvent(event);
        if (event->type() != QEvent::LanguageChange)
        {
            return;
        }

        // R20-16: the bar and the status text of the level in the new language (the controller, a child of the context,
        // survives the change of the language and gets no event of it; the bar, a widget of the canvas, gets it)
        m_leave->setText(Helper::tr("Leave"));
        updateContent();
        if (m_context && !PDFDeferredDeletion::isRetired(this))
        {
            // The last call: it emits partStatusTextChanged
            m_context->setPartStatusText(QString::fromLatin1(Helper::PART_ID), Helper::getStatusText(m_context.data()), false);
        }
    }

private:
    void updateContent()
    {
        const PDFAppEditContentContext* context = m_context.data();
        const std::vector<Level>& path = context ? context->getIsolationPath() : std::vector<Level>();

        QStringList segments;
        if (!path.empty())
        {
            segments << Helper::tr("Page %1").arg(PDFAppLocale::formatNumber(context->getPageIndex() + 1));
            for (const Level& level : path)
            {
                segments << level.title;
            }
        }
        m_path->setSegments(segments);

        const PDFInteger uses = path.empty() ? 0 : Helper::getUseCount(context, path.back());
        m_tag->setText(uses > 1 ? Helper::tr("Editing all %Ln uses", nullptr, int(qMin<PDFInteger>(uses, std::numeric_limits<int>::max()))) : QString());
        m_tag->setVisible(uses > 1);

        // The canvas places the bar again at a Show / Hide event of it
        updateGeometry();
        setVisible(!path.empty());
        update();
    }

    void onPathChanged()
    {
        updateContent();
    }

    void onSegmentActivated(int index)
    {
        // A segment leaves to its level: the levels behind it go (the segment 0 is the page)
        PDFAppEditContentContext* context = m_context.data();
        const int levelCount = context ? int(context->getIsolationPath().size()) - index : 0;
        if (context && index >= 0 && levelCount > 0)
        {
            // The last call: the controller changes the path, the bar is updated by containerChanged
            context->requestLeaveIsolation(levelCount);
        }
    }

    void onLeaveClicked()
    {
        if (PDFAppEditContentContext* context = m_context.data())
        {
            // From the event loop, as every action (the click of the button returns first)
            context->triggerAction(QString::fromLatin1(PDFAppEditContentActionIds::LEAVE_GROUP));
        }
    }

    QPointer<PDFAppEditContentContext> m_context;
    PDFPathBar* m_path = nullptr;
    PDFTag* m_tag = nullptr;
    QPushButton* m_leave = nullptr;
};

/// The frame of the isolated content (the frames -isolation and -group-isolation): a permanent overlay of the layer
/// Markers, which accepts no events. Inside of a form or of a pattern cell: a 1 px border/separator frame around the box
/// of the object, through which the level was entered; inside of a plain group: around the group; inside of a clipping
/// group: in place of the frame the dashed outline of its clipping path (1.5 px bg/accent) with the label "Clipping
/// path" 2 px above it, left-aligned. Nothing on the page. The item reads the path of the context at refresh (its link
/// calls it at every change of the container, of the model and of the session) and keeps only the box it draws; the
/// tests read the box from data(DATA_BOX) and the kind from data(DATA_IS_CLIP).
class PDFAppEditContentIsolationFrameItem : public QGraphicsItem
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentIsolationFrameItem)

public:
    using Level = PDFAppEditContentIsolationLevel;

    static constexpr int DATA_ID = 0;           ///< "editContentIsolationFrame"
    static constexpr int DATA_BOX = 1;          ///< The box of the frame in the default space of the page (null: none)
    static constexpr int DATA_IS_CLIP = 2;      ///< The frame is the dashed outline of a clipping path

    /// The measures of the label (the frame -group-isolation: Inter Medium 10, padding 2 / 5, radius 4, 2 px above)
    static constexpr int LABEL_FONT_SIZE = 10;
    static constexpr qreal LABEL_PADDING_X = 5.0;
    static constexpr qreal LABEL_PADDING_Y = 2.0;
    static constexpr qreal LABEL_RADIUS = 4.0;
    static constexpr qreal LABEL_GAP = 2.0;

    /// The room around the box, which the label may take, in pixels of the view
    static constexpr qreal MARGIN_PIXELS = 48.0;

    explicit PDFAppEditContentIsolationFrameItem(PDFAppEditContentContext* context, PDFAppEditContentScene* scene) :
        m_context(context),
        m_scene(scene)
    {
        setAcceptedMouseButtons(Qt::NoButton);
        setAcceptHoverEvents(false);
        setFlag(QGraphicsItem::ItemIsFocusable, false);
        setData(DATA_ID, QStringLiteral("editContentIsolationFrame"));
    }

    virtual ~PDFAppEditContentIsolationFrameItem() override;

    virtual QRectF boundingRect() const override { return m_boundingRect; }

    virtual void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override
    {
        Q_UNUSED(option);
        Q_UNUSED(widget);
        if (m_box.isNull())
        {
            return;
        }

        // In the coordinates of the device: a frame of 1 px stays 1 px at every zoom, the label is not mirrored
        PDFThemeManager* theme = PDFThemeManager::getInstance();
        const QRectF device = painter->worldTransform().mapRect(m_box);
        PDFPainterStateGuard guard(painter);
        painter->resetTransform();
        painter->setRenderHint(QPainter::Antialiasing, m_isClip);
        painter->setBrush(Qt::NoBrush);
        if (!m_isClip)
        {
            QPen pen(theme->getColor(PDFThemeColors::BorderSeparator), 1.0);
            painter->setPen(pen);
            painter->drawRect(QRectF(std::floor(device.left()) + 0.5, std::floor(device.top()) + 0.5, std::round(device.width()), std::round(device.height())));
            return;
        }

        QPen pen(theme->getColor(PDFThemeColors::BgAccent), 1.5);
        pen.setStyle(Qt::DashLine);
        painter->setPen(pen);
        painter->drawRect(device);

        const QString text = tr("Clipping path");
        const QFont font = PDFThemeFonts::getFont(QFont::Medium, LABEL_FONT_SIZE);
        const QFontMetricsF metrics(font);
        const QSizeF size(metrics.horizontalAdvance(text) + 2.0 * LABEL_PADDING_X, metrics.height() + 2.0 * LABEL_PADDING_Y);
        const QRectF label(QPointF(device.left(), device.top() - LABEL_GAP - size.height()), size);
        painter->setPen(Qt::NoPen);
        painter->setBrush(theme->getColor(PDFThemeColors::BgAccent));
        painter->drawRoundedRect(label, LABEL_RADIUS, LABEL_RADIUS);
        painter->setFont(font);
        painter->setPen(theme->getColor(PDFThemeColors::IconOnAccent));
        painter->drawText(label, Qt::AlignCenter, text);
    }

    /// The box of the frame of the innermost level and whether it is a clipping outline; a null box on the page
    static QRectF getFrameBox(const PDFAppEditContentContext* context, bool* isClip)
    {
        *isClip = false;
        const PDFContentEditSession* session = context ? context->getSession() : nullptr;
        if (!session || context->getIsolationPath().empty())
        {
            return QRectF();
        }

        const Level& level = context->getIsolationPath().back();
        if (level.entry.isValid())
        {
            // A form, a pattern cell: the object, through which it was entered (a node of the level above)
            return PDFAppEditContentGeometryHelper::getPageBoundingBox(context, level.entry);
        }

        const PDFContentContainerPointer container = session->getContainer(level.root.container);
        const PDFContentNodePointer root = container ? container->getNode(level.root.node) : PDFContentNodePointer();
        if (root && root->getKind() == PDFContentNodeKind::Group && PDFAppEditContentObjectsModel::isClippingGroup(*root))
        {
            const PDFContentNodeId clip = PDFContentShapeCommands::getClippingPath(*container, root->getId());
            if (clip.isValid())
            {
                *isClip = true;
                return PDFAppEditContentGeometryHelper::getPageBoundingBox(context, PDFContentNodeReference{ level.root.container, clip });
            }
        }
        return PDFAppEditContentGeometryHelper::getPageBoundingBox(context, level.root);
    }

    /// Reads the path of the context again (the link calls it at every change)
    void refresh()
    {
        bool isClip = false;
        const QRectF box = getFrameBox(m_context.data(), &isClip);
        const qreal margin = MARGIN_PIXELS * (m_scene ? m_scene->getPixelSize() : 1.0);

        prepareGeometryChange();
        m_box = box;
        m_isClip = isClip;
        m_boundingRect = box.isNull() ? QRectF() : box.adjusted(-margin, -margin, margin, margin);
        setData(DATA_BOX, m_box);
        setData(DATA_IS_CLIP, m_isClip);
        update();
    }

    /// The link, which refreshes the item (a child of the scene); the item forgets it in its destructor
    QPointer<QObject> m_link;

private:
    QPointer<PDFAppEditContentContext> m_context;
    QPointer<PDFAppEditContentScene> m_scene;
    QRectF m_box;
    QRectF m_boundingRect;
    bool m_isClip = false;
};

/// The link of the frame to the context and to the session: a QObject child of the scene, which forwards their
/// signals to the item (the item is no QObject, zadani_gui.md 4.14). The scene deletes its items before its children:
/// the item clears the pointer in its destructor.
class PDFAppEditContentIsolationFrameLink : public QObject
{
public:
    explicit PDFAppEditContentIsolationFrameLink(PDFAppEditContentIsolationFrameItem* item, PDFAppEditContentContext* context, QObject* parent) :
        QObject(parent),
        m_item(item),
        m_context(context)
    {
        if (context)
        {
            PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::containerChanged, this, &PDFAppEditContentIsolationFrameLink::onChanged);
            PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::sessionReplaced, this, &PDFAppEditContentIsolationFrameLink::onSessionReplaced);
        }
        connectSession();
    }

    void forgetItem() { m_item = nullptr; }

private:
    void connectSession()
    {
        if (PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr)
        {
            PDFDeferredDeletion::connect(session, &PDFContentEditSession::modelChanged, this, &PDFAppEditContentIsolationFrameLink::onModelChanged, Qt::UniqueConnection);
        }
    }

    void onChanged()
    {
        if (m_item)
        {
            m_item->refresh();
        }
    }

    void onModelChanged(const PDFContentChange& change)
    {
        // The box follows the content; between the change and the check of the path a node of a level may be gone - the
        // geometry helper answers a null box then
        Q_UNUSED(change);
        onChanged();
    }

    void onSessionReplaced()
    {
        connectSession();
        onChanged();
    }

    PDFAppEditContentIsolationFrameItem* m_item = nullptr;
    QPointer<PDFAppEditContentContext> m_context;
};

PDFAppEditContentIsolationFrameItem::~PDFAppEditContentIsolationFrameItem()
{
    if (PDFAppEditContentIsolationFrameLink* link = static_cast<PDFAppEditContentIsolationFrameLink*>(m_link.data()))
    {
        link->forgetItem();
    }
}

/// The frame of the isolated content
class PDFAppEditContentIsolationFrameEntry : public PDFAppEditContentOverlayEntry
{
public:
    virtual QString getId() const override { return QStringLiteral("isolation-frame"); }
    virtual PDFAppEditContentSceneLayer getLayer() const override { return PDFAppEditContentSceneLayer::Markers; }

    virtual QGraphicsItem* createOverlay(PDFAppEditContentContext* context, PDFAppEditContentScene* scene) const override
    {
        PDFAppEditContentIsolationFrameItem* item = new PDFAppEditContentIsolationFrameItem(context, scene);
        item->m_link = new PDFAppEditContentIsolationFrameLink(item, context, scene);
        item->refresh();
        return item;
    }
};

class PDFAppEditContentIsolationServiceEntry : public PDFAppEditContentServiceEntry
{
public:
    virtual QString getId() const override { return QString::fromLatin1(PDFAppEditContentServiceIds::ISOLATION); }
    virtual QObject* createService(PDFAppEditContentContext* context, QObject* parent) const override { return new PDFAppEditContentIsolationController(context, parent); }
};

class PDFAppEditContentIsolationBarEntry : public PDFAppEditContentCanvasWidgetEntry
{
public:
    virtual QString getId() const override { return QStringLiteral("isolation-bar"); }
    virtual Place getPlace() const override { return Place::TopBar; }
    virtual QWidget* createWidget(PDFAppEditContentContext* context, PDFAppEditContentCanvas* canvas) const override { return new PDFAppEditContentIsolationBar(context, canvas); }
};

/// Enter Group (the button of the card Shared content; the menu): the isolation of the one selected group or form
class PDFAppEditContentEnterGroupEntry : public PDFAppEditContentDescribedActionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentEnterGroupEntry)

public:
    PDFAppEditContentEnterGroupEntry() :
        PDFAppEditContentDescribedActionEntry({ .id = PDFAppEditContentActionIds::ENTER_GROUP, .translate = &PDFAppEditContentEnterGroupEntry::tr,
                                                .title = QT_TR_NOOP("Enter Group"), .iconName = "group-enter" })
    {
    }

    // Entering changes nothing of the model: it works for a read-only container too (the content is shown)
    virtual bool isVisible(const PDFAppEditContentContext* context) const override { return PDFAppEditContentIsolationHelper::getEnterableSelection(context).isValid(); }
    virtual bool isEnabled(const PDFAppEditContentContext* context) const override { return isVisible(context); }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        const PDFContentNodeReference node = PDFAppEditContentIsolationHelper::getEnterableSelection(context);
        if (node.isValid())
        {
            context->requestIsolation(node);
        }
    }
};

/// Leave (the button of the bar of the isolation): one level
class PDFAppEditContentLeaveGroupEntry : public PDFAppEditContentDescribedActionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentLeaveGroupEntry)

public:
    PDFAppEditContentLeaveGroupEntry() :
        PDFAppEditContentDescribedActionEntry({ .id = PDFAppEditContentActionIds::LEAVE_GROUP, .translate = &PDFAppEditContentLeaveGroupEntry::tr,
                                                .title = QT_TR_NOOP("Leave Group") })
    {
    }

    virtual bool isVisible(const PDFAppEditContentContext* context) const override { return context && !context->getIsolationPath().empty(); }
    virtual bool isEnabled(const PDFAppEditContentContext* context) const override { return isVisible(context); }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        context->requestLeaveIsolation(1);
    }
};

/// Edit Pattern Cell (the button of the card Tiling pattern): the isolation of the cell of the fill pattern of the
/// selected object, else of its stroke pattern
class PDFAppEditContentEditPatternCellEntry : public PDFAppEditContentDescribedActionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentEditPatternCellEntry)

public:
    PDFAppEditContentEditPatternCellEntry() :
        PDFAppEditContentDescribedActionEntry({ .id = PDFAppEditContentActionIds::EDIT_PATTERN_CELL, .translate = &PDFAppEditContentEditPatternCellEntry::tr,
                                                .title = QT_TR_NOOP("Edit Pattern Cell"), .iconName = "group-enter" })
    {
    }

    virtual bool isVisible(const PDFAppEditContentContext* context) const override { return PDFAppEditContentIsolationHelper::getCellSelection(context).isValid(); }
    virtual bool isEnabled(const PDFAppEditContentContext* context) const override { return isVisible(context); }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        const PDFContentNodeReference node = PDFAppEditContentIsolationHelper::getCellSelection(context);
        if (node.isValid())
        {
            context->requestIsolation(node);
        }
    }
};

void PDFAppEditContentIsolation::registerParts(PDFAppEditContentRegistry* registry)
{
    if (!registry)
    {
        return;
    }

    registry->addService(std::make_unique<PDFAppEditContentIsolationServiceEntry>());
    registry->addCanvasWidget(std::make_unique<PDFAppEditContentIsolationBarEntry>());
    registry->addOverlay(std::make_unique<PDFAppEditContentIsolationFrameEntry>());
    registry->addAction(std::make_unique<PDFAppEditContentEnterGroupEntry>());
    registry->addAction(std::make_unique<PDFAppEditContentLeaveGroupEntry>());
    registry->addAction(std::make_unique<PDFAppEditContentEditPatternCellEntry>());
}

}   // namespace pdf
