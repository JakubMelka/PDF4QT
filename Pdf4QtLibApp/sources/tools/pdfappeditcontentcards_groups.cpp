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

#include "pdfappeditcontentcards_groups.h"

#include "pdfappdocumentsearchindex.h"
#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools_shading.h"
#include "pdfcontentcommands_groups.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentgroups.h"
#include "pdfcontentnode.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocument.h"

#include "pdfapplocale.h"
#include "pdfcomponentsections.h"
#include "pdfcontentcolor.h"
#include "pdfcontentdisplay.h"
#include "pdffluentwidgets.h"
#include "pdfthemeiconengine.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QCoreApplication>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include <QPixmap>
#include <QPointer>
#include <QSize>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace pdf
{

// Edit Content, stage E4, package P43. The contract is the head of pdfappeditcontentcards_groups.h. Written so far:
// the service of the patterns (what a paint row of the card Fill and stroke asks) with the background job of the
// owners of the shared content, the action FORM_MAKE_UNIQUE, the card Shared content, the group rows of the card
// Transparency (one card row entry), the action MAKE_TRANSPARENCY_GROUP, the cards Tiling pattern and Actions. The
// card Shading and the tool Shading are in pdfappeditcontentcards_shading.* and pdfappeditcontenttools_shading.*.

/// Helpers of this file (stateless)
class PDFAppEditContentGroupCardsHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentGroupCardsHelper)

public:
    PDFAppEditContentGroupCardsHelper() = delete;

    /// The prefix of the identifier of a choice, which is a pattern of the document: "pattern:<number>:<generation>"
    static constexpr const char* CHOICE_PATTERN_PREFIX = "pattern:";

    /// The most nodes a look for an object, which takes a pattern, visits below the selected nodes (beyond it the
    /// selection is taken as one, which has such an object: the command decides)
    static constexpr int MAXIMUM_VISITED_NODES = 4096;

    /// The translated kind of a pattern (the label of a paint row); with \p number > 0 the title of a row of the
    /// choice ("Tiling pattern 2")
    static QString getKindText(const PDFContentPatternInfo& info, int number)
    {
        if (info.kind != PDFContentPatternInfo::Kind::Shading)
        {
            return number > 0 ? tr("Tiling pattern %1").arg(number) : tr("Tiling pattern");
        }

        // ISO 32000-2, 8.7.4.5: 1 function-based, 2 axial, 3 radial, 4 - 7 meshes
        switch (info.shadingType)
        {
            case 1:
                return number > 0 ? tr("Function shading %1").arg(number) : tr("Function shading");
            case 2:
                return number > 0 ? tr("Axial shading %1").arg(number) : tr("Axial shading");
            case 3:
                return number > 0 ? tr("Radial shading %1").arg(number) : tr("Radial shading");
            default:
                break;
        }
        return number > 0 ? tr("Mesh shading %1").arg(number) : tr("Mesh shading");
    }

    /// The kinds, which are numbered together in the choice: the tiling patterns, and the shadings by their type (the
    /// four meshes together)
    static int getKindGroup(const PDFContentPatternInfo& info)
    {
        if (info.kind != PDFContentPatternInfo::Kind::Shading)
        {
            return 0;
        }
        return info.shadingType >= 4 ? 4 : info.shadingType;
    }

    /// The identifier of the choice of a pattern; empty for a pattern, which is no indirect object (a command names
    /// a pattern by its reference)
    static QString getChoiceId(const PDFObject& pattern)
    {
        if (!pattern.isReference())
        {
            return QString();
        }

        const PDFObjectReference reference = pattern.getReference();
        return QStringLiteral("%1%2:%3").arg(QLatin1String(CHOICE_PATTERN_PREFIX)).arg(reference.objectNumber).arg(reference.generation);
    }

    /// The pattern of the identifier of a choice; not valid for another text
    static PDFObjectReference getChoicePattern(const QString& choiceId)
    {
        if (!choiceId.startsWith(QLatin1String(CHOICE_PATTERN_PREFIX)))
        {
            return PDFObjectReference();
        }

        const QStringList parts = choiceId.mid(qsizetype(qstrlen(CHOICE_PATTERN_PREFIX))).split(QLatin1Char(':'));
        bool isNumberValid = false;
        bool isGenerationValid = false;
        const PDFInteger objectNumber = parts.size() == 2 ? parts[0].toLongLong(&isNumberValid) : 0;
        const PDFInteger generation = parts.size() == 2 ? parts[1].toLongLong(&isGenerationValid) : 0;
        if (!isNumberValid || !isGenerationValid || objectNumber <= 0 || generation < 0)
        {
            return PDFObjectReference();
        }
        return PDFObjectReference(objectNumber, generation);
    }

    /// A path or a text object stands at or below the node (through groups and marked contents): something takes
    /// a pattern. The walk is bounded by \p budget nodes and by the depth of a container.
    static bool hasPaintLeaf(const PDFContentNodePointer& node, int depth, int* budget)
    {
        if (!node)
        {
            return false;
        }

        if (--*budget < 0 || depth > PDFContentContainer::MAXIMUM_DEPTH + 2)
        {
            // Not known: the command decides
            return true;
        }

        const PDFContentNodeKind kind = node->getKind();
        if (kind == PDFContentNodeKind::Path || kind == PDFContentNodeKind::TextObject)
        {
            return true;
        }
        if (kind != PDFContentNodeKind::Group && kind != PDFContentNodeKind::MarkedContent)
        {
            return false;
        }

        for (const PDFContentNodePointer& child : node->getChildren())
        {
            if (hasPaintLeaf(child, depth + 1, budget))
            {
                return true;
            }
        }
        return false;
    }
};

/// The service of the patterns and shadings (PDFAppEditContentServiceIds::PATTERNS): what a paint row of the card
/// Fill and stroke asks (pdfappeditcontentcontext.h).
///
/// Ownership: a child of the context (the service entry); it holds the context by QPointer and keeps nothing of the
/// session - every answer is read at the moment of the call. Its connections to the context and to the session go
/// through PDFDeferredDeletion::connect; the session is connected again at sessionReplaced. choicesChanged is the
/// only signal it emits, always as the last statement of a slot.
class PDFAppEditContentPatterns : public PDFAppEditContentPatternService
{
public:
    using CardsHelper = PDFAppEditContentGroupCardsHelper;

    /// The identifiers of the two choices of a new shading (the last two rows of the choice)
    static constexpr const char* CHOICE_NEW_AXIAL = "new:axial";
    static constexpr const char* CHOICE_NEW_RADIAL = "new:radial";

    explicit PDFAppEditContentPatterns(PDFAppEditContentContext* context, QObject* parent) :
        PDFAppEditContentPatternService(parent),
        m_context(context)
    {
        setObjectName(QStringLiteral("editContentPatterns"));
        if (!context)
        {
            return;
        }

        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::sessionReplaced, this, &PDFAppEditContentPatterns::onSessionReplaced);
        connectSession();
        startOwners();
    }

    virtual ~PDFAppEditContentPatterns() override
    {
        // The job is told to end; it holds its own document, nobody waits for it
        cancelOwners();
    }

    /// The owners of the document collected so far (nullptr: none yet - the uses count the loaded containers only)
    const PDFContentSharedOwners* getOwners() const { return m_owners.get(); }

    /// R20-18: the uses of a shared object (PDFContentSharedContent::getUses walks every loaded container) are kept
    /// while nothing they depend on changes - the session, the loaded containers and their versions, the owners and the
    /// table of the replaced objects (checked at every call, so a part asking inside of a slot of modelChanged before
    /// this service never gets an old answer); at most MAXIMUM_CACHED_USES objects
    PDFContentSharedUses getCachedUses(PDFObjectReference object) const
    {
        const PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr;
        if (!session)
        {
            return PDFContentSharedUses();
        }

        std::vector<std::pair<PDFContentContainerKey, quint64>> state;
        for (const PDFContentContainerKey& key : session->getContainerKeys())
        {
            if (const PDFContentContainerPointer container = session->getContainer(key))
            {
                state.emplace_back(key, container->getVersion());
            }
        }
        const quint64 revision = session->getReplacedObjectsRevision();
        if (session != m_usesSession || state != m_usesState || m_owners.get() != m_usesOwners || revision != m_usesRevision)
        {
            m_uses.clear();
            m_usesSession = session;
            m_usesState = std::move(state);
            m_usesOwners = m_owners.get();
            m_usesRevision = revision;
        }

        const auto it = m_uses.find(object);
        if (it != m_uses.cend())
        {
            return it->second;
        }
        if (m_uses.size() >= MAXIMUM_CACHED_USES)
        {
            m_uses.clear();
        }
        return m_uses[object] = PDFContentSharedContent::getUses(session, m_owners.get(), object);
    }

    virtual std::vector<PDFAppEditContentPatternChoice> getChoices(bool isStroking) const override
    {
        std::vector<PDFAppEditContentPatternChoice> choices;

        const PDFAppEditContentContext* context = m_context.data();
        const PDFContentEditSession* session = context ? context->getSession() : nullptr;
        if (!session || !hasPaintObject())
        {
            return choices;
        }

        // The pattern the key object has now
        PDFObject current;
        if (const PDFAppEditContentSelection* selection = context->getSelection())
        {
            const PDFContentNodeReference keyNode = selection->getKeyNode();
            if (keyNode.isValid())
            {
                current = PDFContentPatterns::getPatternOfNode(session, keyNode.container, keyNode.node, isStroking);
            }
        }

        std::map<int, int> numbers;
        for (const PDFContentPatternInfo& info : PDFContentPatterns::list(session, nullptr))
        {
            // The number counts every pattern of its kind, so a pattern keeps its title, whether it can be chosen or not
            const int number = ++numbers[CardsHelper::getKindGroup(info)];

            PDFAppEditContentPatternChoice choice;
            choice.id = CardsHelper::getChoiceId(info.object);
            if (choice.id.isEmpty())
            {
                continue;
            }

            choice.title = CardsHelper::getKindText(info, number);
            choice.isCurrent = !current.isNull() && current == info.object;
            choices.push_back(std::move(choice));
        }

        // Then the two new shadings (zadani.md KE.27; contract 11: "then the two rows of the new shadings"), after a
        // separator
        PDFAppEditContentPatternChoice axial;
        axial.id = QLatin1String(CHOICE_NEW_AXIAL);
        axial.title = tr("New axial shading");
        axial.isSeparated = true;
        choices.push_back(std::move(axial));

        PDFAppEditContentPatternChoice radial;
        radial.id = QLatin1String(CHOICE_NEW_RADIAL);
        radial.title = tr("New radial shading");
        choices.push_back(std::move(radial));
        return choices;
    }

    virtual void choose(const QString& choiceId, bool isStroking) override
    {
        PDFAppEditContentContext* context = m_context.data();
        if (context && (choiceId == QLatin1String(CHOICE_NEW_AXIAL) || choiceId == QLatin1String(CHOICE_NEW_RADIAL)))
        {
            // A new shading per object from its own box and fill color (PDFShadingWriter::createNew); one command, the
            // last statement
            const PDFContentGroupCommands::NewShading kind = choiceId == QLatin1String(CHOICE_NEW_RADIAL) ? PDFContentGroupCommands::NewShading::Radial
                                                                                                           : PDFContentGroupCommands::NewShading::Axial;
            context->execute(PDFContentGroupCommands::createSetNewShadingFill(context->getChangeableSelection(), isStroking, kind));
            return;
        }

        const PDFObjectReference pattern = CardsHelper::getChoicePattern(choiceId);
        if (!context || !pattern.isValid())
        {
            return;
        }

        // One command for what the user may change of the selection; the last statement (a slot of the session may
        // close the tool)
        context->execute(PDFContentGroupCommands::createSetPatternFill(context->getChangeableSelection(), isStroking, pattern, std::nullopt));
    }

    virtual QString getPaintLabel(const PDFContentNodeReference& node, bool isStroking) const override
    {
        const PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr;
        if (!session || !node.isValid())
        {
            return QString();
        }

        const PDFObject pattern = PDFContentPatterns::getPatternOfNode(session, node.container, node.node, isStroking);
        const std::optional<PDFContentPatternInfo> info = pattern.isNull() ? std::nullopt : PDFContentPatterns::describe(session, pattern);
        return info ? CardsHelper::getKindText(*info, 0) : QString();
    }

    virtual QPixmap getPaintSwatch(const PDFContentNodeReference& node, bool isStroking, const QSize& size, qreal devicePixelRatio) const override
    {
        // The picture of an axial or a radial shading of the paint; a tiling pattern, a mesh and a shading, which
        // cannot be read, have none (the row draws its placeholder)
        const PDFAppEditContentContext* context = m_context.data();
        const PDFContentEditSession* session = context ? context->getSession() : nullptr;
        const PDFContentContainerPointer container = session && node.isValid() ? session->getContainer(node.container) : PDFContentContainerPointer();
        const PDFContentNodePointer pointer = container ? container->getNode(node.node) : PDFContentNodePointer();
        if (!pointer)
        {
            return QPixmap();
        }

        const PDFObject pattern = PDFContentPatterns::getPatternOfNode(session, node.container, node.node, isStroking);
        const std::optional<PDFContentPatternInfo> info = pattern.isNull() ? std::nullopt : PDFContentPatterns::describe(session, pattern);
        const PDFObject dereferenced = info && info->kind == PDFContentPatternInfo::Kind::Shading ? session->getObject(pattern) : PDFObject();
        const PDFDictionary* dictionary = dereferenced.isDictionary() ? dereferenced.getDictionary() : nullptr;
        const std::optional<PDFContentShadingModel> model = dictionary ? PDFShadingWriter::read(session, dictionary->get("Shading"), nullptr) : std::nullopt;
        if (!model)
        {
            return QPixmap();
        }

        return PDFAppEditContentShadingModels::createSwatch(session, *model, PDFAppEditContentShadingModels::getNodeIntent(*pointer), size, devicePixelRatio);
    }

private:
    /// The selection the user may change has a path or a text (also inside of a group)
    bool hasPaintObject() const
    {
        const PDFAppEditContentContext* context = m_context.data();
        const PDFContentEditSession* session = context ? context->getSession() : nullptr;
        if (!session)
        {
            return false;
        }

        int budget = CardsHelper::MAXIMUM_VISITED_NODES;
        for (const PDFContentNodeReference& reference : context->getChangeableSelection())
        {
            const PDFContentContainerPointer container = session->getContainer(reference.container);
            if (container && CardsHelper::hasPaintLeaf(container->getNode(reference.node), 0, &budget))
            {
                return true;
            }
        }
        return false;
    }

    void connectSession()
    {
        if (PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr)
        {
            PDFDeferredDeletion::connect(session, &PDFContentEditSession::containerLoaded, this, &PDFAppEditContentPatterns::onContainerLoaded, Qt::UniqueConnection);
            PDFDeferredDeletion::connect(session, &PDFContentEditSession::modelChanged, this, &PDFAppEditContentPatterns::onModelChanged, Qt::UniqueConnection);
        }
    }

    // ---- the owners of the document (contract 8 of pdfcontentgroups.h, "The number of uses"): ONE background job
    //      per session, started when the tool opens and again when the table of the replaced objects changes. One
    //      asynchronous job may be QtConcurrent::run (CLAUDE.md, owner 2026-11-09); it reads only the immutable
    //      document it holds by a shared pointer, so nobody waits for it: a job, which is not wanted any more, is
    //      canceled by its flag and its result is dropped. One job at a time (R20-18): a change while a job runs
    //      cancels it and marks the restart - the job of the newest table starts when the canceled one has ended (a
    //      burst of commands never runs more jobs side by side).

    /// The job (a worker thread)
    static PDFContentSharedOwnersPointer collectOwners(PDFDocumentPointer document, quint64 revision, std::shared_ptr<PDFAppCancelFlag> cancelFlag)
    {
        return PDFContentSharedContent::collectOwners(document.data(), revision, cancelFlag.get());
    }

    /// The running job is told to end (its watcher stays until it has ended: one job at a time)
    void cancelOwners()
    {
        if (m_ownersCancel)
        {
            m_ownersCancel->cancel();
        }
    }

    void startOwners()
    {
        const PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr;
        if (!session || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }

        const quint64 revision = session->getReplacedObjectsRevision();
        if (m_isOwnersRequested && revision == m_ownersRevision && !m_isOwnersRestartPending)
        {
            // Running or done for this table of the replaced objects
            return;
        }

        if (m_ownersWatcher)
        {
            // A job of an older table (or session) runs: it is canceled, the next one starts when it has ended
            cancelOwners();
            m_isOwnersRestartPending = true;
            return;
        }

        m_isOwnersRestartPending = false;
        m_isOwnersRequested = true;
        m_ownersRevision = revision;
        m_ownersCancel = std::make_shared<PDFAppCancelFlag>();

        QFutureWatcher<PDFContentSharedOwnersPointer>* watcher = new QFutureWatcher<PDFContentSharedOwnersPointer>(this);
        m_ownersWatcher = watcher;
        connect(watcher, &QFutureWatcherBase::finished, this, &PDFAppEditContentPatterns::onOwnersFinished);
        watcher->setFuture(QtConcurrent::run(&PDFAppEditContentPatterns::collectOwners, session->getDocumentWithReplacedObjects(), revision, m_ownersCancel));
    }

    void onOwnersFinished()
    {
        // The watcher of a job, which was replaced meanwhile, only goes
        QFutureWatcher<PDFContentSharedOwnersPointer>* watcher = static_cast<QFutureWatcher<PDFContentSharedOwnersPointer>*>(sender());
        if (!watcher)
        {
            return;
        }

        const bool isCurrent = watcher == m_ownersWatcher.data();
        PDFContentSharedOwnersPointer owners = watcher->result();
        watcher->deleteLater();
        if (!isCurrent)
        {
            return;
        }

        m_ownersWatcher = nullptr;
        m_ownersCancel.reset();
        if (m_isOwnersRestartPending)
        {
            // The result of a job, which was canceled for a newer table or session, is dropped; the next job starts
            startOwners();
            return;
        }
        if (!owners)
        {
            return;
        }

        m_owners = std::move(owners);
        Q_EMIT choicesChanged();
    }

    void onSessionReplaced()
    {
        // The owners of the old document say nothing about the new one
        cancelOwners();
        m_owners.reset();
        m_isOwnersRequested = false;
        m_isOwnersRestartPending = m_ownersWatcher != nullptr;
        connectSession();
        startOwners();
        Q_EMIT choicesChanged();
    }

    void onContainerLoaded(const PDFContentContainerKey& key)
    {
        Q_UNUSED(key);
        Q_EMIT choicesChanged();
    }

    void onModelChanged(const PDFContentChange& change)
    {
        Q_UNUSED(change);
        startOwners();
        Q_EMIT choicesChanged();
    }

    QPointer<PDFAppEditContentContext> m_context;
    PDFContentSharedOwnersPointer m_owners;                 ///< The owners collected last (nullptr: none yet)
    std::shared_ptr<PDFAppCancelFlag> m_ownersCancel;       ///< The flag of the running job
    QPointer<QObject> m_ownersWatcher;                      ///< The watcher of the running job (a child)
    quint64 m_ownersRevision = 0;                           ///< The revision of the replaced objects the last job was started for
    bool m_isOwnersRequested = false;
    bool m_isOwnersRestartPending = false;                  ///< The running job was canceled: the next one starts at its end

    // getCachedUses: the answers and what they were computed for
    static constexpr size_t MAXIMUM_CACHED_USES = 256;
    mutable std::map<PDFObjectReference, PDFContentSharedUses> m_uses;
    mutable const PDFContentEditSession* m_usesSession = nullptr;      ///< Compared only
    mutable std::vector<std::pair<PDFContentContainerKey, quint64>> m_usesState;
    mutable const PDFContentSharedOwners* m_usesOwners = nullptr;      ///< Compared only
    mutable quint64 m_usesRevision = 0;
};

/// The entry of the service PATTERNS
class PDFAppEditContentPatternsEntry : public PDFAppEditContentServiceEntry
{
public:
    virtual QString getId() const override { return QString::fromLatin1(PDFAppEditContentServiceIds::PATTERNS); }
    virtual QObject* createService(PDFAppEditContentContext* context, QObject* parent) const override { return new PDFAppEditContentPatterns(context, parent); }
};

/// Make this use unique (the second radio button of the card Shared content): the one selected use of a form, which
/// has more uses, gets its own copy of the form by one MakeFormUnique command (contract 8)
class PDFAppEditContentFormMakeUniqueEntry : public PDFAppEditContentDescribedActionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentFormMakeUniqueEntry)

public:
    PDFAppEditContentFormMakeUniqueEntry() :
        PDFAppEditContentDescribedActionEntry({ .id = PDFAppEditContentActionIds::FORM_MAKE_UNIQUE, .translate = &PDFAppEditContentFormMakeUniqueEntry::tr,
                                                .title = QT_TR_NOOP("Make this use unique") })
    {
    }

    /// The one selected node, when it is a use of a form with more uses (a number, which is not exact yet, is "at
    /// least": the form may be shared, the action is offered); not valid otherwise
    static PDFContentNodeReference getSharedUse(const PDFAppEditContentContext* context)
    {
        const PDFAppEditContentSelection* selection = context ? context->getSelection() : nullptr;
        const PDFContentContainerPointer container = context ? context->getContainer() : nullptr;
        if (!selection || !container || selection->getCount() != 1)
        {
            return PDFContentNodeReference();
        }

        const PDFContentNodeReference use = selection->getKeyNode();
        const PDFContentNodePointer node = use.container == container->getKey() ? container->getNode(use.node) : nullptr;
        if (!node || node->getKind() != PDFContentNodeKind::FormUse || !node->getData().xobject.isValid())
        {
            return PDFContentNodeReference();
        }

        const PDFContentSharedUses uses = PDFAppEditContentGroupCards::getUses(context, node->getData().xobject);
        return uses.count > 1 || !uses.isExact ? use : PDFContentNodeReference();
    }

    virtual bool isVisible(const PDFAppEditContentContext* context) const override { return getSharedUse(context).isValid(); }

    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        // A use, which cannot be changed (a locked layer, a read-only container, the preview), keeps the shared form
        const PDFContentNodeReference use = getSharedUse(context);
        if (!use.isValid() || !context->isEditingAllowed())
        {
            return false;
        }

        const std::vector<PDFContentNodeReference> changeable = context->getChangeableSelection();
        return changeable.size() == 1 && changeable.front() == use;
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        // A refusal of the command is shown by the context (its notice); the use stays selected
        if (isEnabled(context))
        {
            context->execute(PDFContentGroupCommands::createMakeFormUnique(getSharedUse(context)));
        }
    }
};

/// The card Shared content (the frame -form-xobject; coordinator's item 17; contract 8): the one selected use of a form.
/// A form with more uses (or a number of uses, which is not exact yet - "at least N"): the radio button "Edit all N
/// uses" is the state (checked), choosing "Make this use unique" triggers the action FORM_MAKE_UNIQUE (one MakeFormUnique
/// command, from the event loop), each with its note; a form with one use: no radio buttons. Always the button Enter
/// Group (the action ENTER_GROUP). A form, which is read-only (a new object of the session: the issue PastedForm of its
/// container - never the command, which made it), has its note. The numbers come from PDFAppEditContentGroupCards::getUses
/// and are read again when the owners of the document arrive (choicesChanged of the service PATTERNS).
///
/// Lifetime: a part of the stack (retired by it); the buttons are its children (plain connections); the service is a
/// foreign sender (PDFDeferredDeletion::connect). The card never executes a command itself: both buttons trigger an
/// action, which runs from the event loop.
class PDFAppEditContentSharedContentCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentSharedContentCard)

public:
    explicit PDFAppEditContentSharedContentCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::SHARED_CONTENT), parent)
    {
        m_section = addSection(tr("Shared content"));
        QVBoxLayout* layout = nullptr;
        QWidget* content = PDFAppEditContentCardTools::createColumn(m_section, &layout);
        m_editAll = new QRadioButton(content);
        m_editAll->setObjectName(QStringLiteral("editContentSharedEditAll"));
        m_editAllNote = PDFAppEditContentCardTools::createNote(QString(), content);
        m_editAllNote->setObjectName(QStringLiteral("editContentSharedEditAllNote"));
        m_makeUnique = new QRadioButton(tr("Make this use unique"), content);
        m_makeUnique->setObjectName(QStringLiteral("editContentSharedMakeUnique"));
        m_makeUniqueNote = PDFAppEditContentCardTools::createNote(QString(), content);
        m_makeUniqueNote->setObjectName(QStringLiteral("editContentSharedMakeUniqueNote"));
        m_readOnlyNote = PDFAppEditContentCardTools::createNote(tr("The form is new in this editing: its content can be changed after the changes are applied."), content);
        m_readOnlyNote->setObjectName(QStringLiteral("editContentSharedReadOnlyNote"));
        m_enter = new QPushButton(PDFThemeIcons::getIcon(QStringLiteral("group-enter")), tr("Enter Group"), content);
        m_enter->setObjectName(QStringLiteral("editContentSharedEnter"));

        // The two radio buttons are one choice. An arrow key only moves the focus between them (eventFilter): Qt clicks
        // the neighbor of a checked button of an exclusive group, which would issue the command by a navigation key
        // (the owner's rule of 2026-12-05 for the swatches); the command comes by Space or a click.
        QButtonGroup* group = new QButtonGroup(this);
        group->addButton(m_editAll);
        group->addButton(m_makeUnique);
        m_editAll->installEventFilter(this);
        m_makeUnique->installEventFilter(this);

        layout->addWidget(m_editAll);
        layout->addWidget(m_editAllNote);
        layout->addWidget(m_makeUnique);
        layout->addWidget(m_makeUniqueNote);
        layout->addWidget(m_readOnlyNote);
        layout->addWidget(m_enter, 0, Qt::AlignLeft);
        m_section->setContentWidget(content);

        connect(m_makeUnique, &QRadioButton::clicked, this, &PDFAppEditContentSharedContentCard::onMakeUniqueClicked);
        connect(m_enter, &QPushButton::clicked, this, &PDFAppEditContentSharedContentCard::onEnterClicked);
        if (PDFAppEditContentPatternService* patterns = context ? qobject_cast<PDFAppEditContentPatternService*>(context->getService(QString::fromLatin1(PDFAppEditContentServiceIds::PATTERNS))) : nullptr)
        {
            PDFDeferredDeletion::connect(patterns, &PDFAppEditContentPatternService::choicesChanged, this, &PDFAppEditContentSharedContentCard::onUsesChanged);
        }
    }

    /// The one selected use of a form in the edited container; not valid otherwise
    static PDFContentNodeReference getUse(const PDFAppEditContentContext* context)
    {
        const PDFAppEditContentSelection* selection = context ? context->getSelection() : nullptr;
        const PDFContentContainerPointer container = context ? context->getContainer() : PDFContentContainerPointer();
        if (!selection || !container || selection->getCount() != 1)
        {
            return PDFContentNodeReference();
        }

        const PDFContentNodeReference use = selection->getKeyNode();
        const PDFContentNodePointer node = use.container == container->getKey() ? container->getNode(use.node) : PDFContentNodePointer();
        return node && node->getKind() == PDFContentNodeKind::FormUse && node->getData().xobject.isValid() ? use : PDFContentNodeReference();
    }

    /// "3", "3 and 41", "3, 7 and 41" (the pages from 1)
    static QString getPageList(const std::vector<PDFInteger>& pages)
    {
        QStringList numbers;
        for (const PDFInteger page : pages)
        {
            numbers << PDFAppLocale::formatNumber(page + 1);
        }
        if (numbers.size() < 2)
        {
            return numbers.join(QString());
        }
        const QString last = numbers.takeLast();
        return tr("%1 and %2").arg(numbers.join(QStringLiteral(", ")), last);
    }

    virtual void updateCard() override
    {
        const PDFAppEditContentContext* context = getContext();
        const PDFContentNodeReference use = getUse(context);
        if (!use.isValid())
        {
            return;
        }

        const PDFContentEditSession* session = context->getSession();
        const PDFObjectReference form = session->getContainer(use.container)->getNode(use.node)->getData().xobject;
        const PDFContentSharedUses uses = PDFAppEditContentGroupCards::getUses(context, form);
        const bool isShared = uses.count > 1 || !uses.isExact;
        const int count = int(std::clamp<PDFInteger>(uses.count, 0, std::numeric_limits<int>::max()));

        // The radio buttons (contract 8: "N" or "at least N"); "Edit all" is the state
        m_editAll->setText(uses.isExact ? tr("Edit all %Ln uses", nullptr, count) : tr("Edit all uses (at least %Ln)", nullptr, count));
        m_editAll->setChecked(true);
        m_editAllNote->setText(uses.pages.size() == 1 ? tr("Changes inside appear on page %1.").arg(getPageList(uses.pages))
                                                      : tr("Changes inside appear on pages %1.").arg(getPageList(uses.pages)));
        if (uses.pages.empty())
        {
            // FX28 (L4): no page is known for the uses (inside of a pattern cell, contract 8 counts no page of its own for
            // it, until the owners of the document are collected)
            m_editAllNote->setText(tr("Changes inside appear at every use of the form."));
        }

        // The pages, which keep the original: the pages of the uses but the shown one
        std::vector<PDFInteger> others;
        for (const PDFInteger page : uses.pages)
        {
            if (page != context->getPageIndex())
            {
                others.push_back(page);
            }
        }
        if (others.empty())
        {
            m_makeUniqueNote->setText(tr("This use gets its own copy; the other uses keep the original."));
        }
        else if (others.size() == 1)
        {
            m_makeUniqueNote->setText(tr("This use gets its own copy; page %1 keeps the original.").arg(getPageList(others)));
        }
        else
        {
            m_makeUniqueNote->setText(tr("This use gets its own copy; pages %1 keep the original.").arg(getPageList(others)));
        }

        for (QWidget* widget : std::initializer_list<QWidget*>{ m_editAll, m_editAllNote, m_makeUnique, m_makeUniqueNote })
        {
            widget->setVisible(isShared);
        }
        const PDFAppEditContentRegistry* registry = context->getRegistry();
        const PDFAppEditContentActionEntry* makeUnique = registry ? registry->findAction(QString::fromLatin1(PDFAppEditContentActionIds::FORM_MAKE_UNIQUE)) : nullptr;
        const PDFAppEditContentActionEntry* enter = registry ? registry->findAction(QString::fromLatin1(PDFAppEditContentActionIds::ENTER_GROUP)) : nullptr;
        m_makeUnique->setEnabled(makeUnique && makeUnique->isEnabled(context));
        m_enter->setEnabled(enter && enter->isEnabled(context));

        // A read-only form (the issue of its container, owner 2026-12-05)
        bool isNew = false;
        if (const PDFContentContainerPointer container = session->getContainer(PDFContentContainerKey::createForm(form)))
        {
            for (const PDFContentIssue& issue : container->getIssues())
            {
                isNew = isNew || (container->isReadOnly() && issue.kind == PDFContentIssue::Kind::PastedForm);
            }
        }
        m_readOnlyNote->setVisible(isNew);
    }

protected:
    virtual bool eventFilter(QObject* watched, QEvent* event) override
    {
        // An arrow key on a radio button (with any modifier) moves the focus - Up / Left to the first one, Down / Right
        // to the second one (they stand one below the other) - and clicks nothing
        if (event->type() == QEvent::KeyPress && (watched == m_editAll || watched == m_makeUnique))
        {
            switch (static_cast<QKeyEvent*>(event)->key())
            {
                case Qt::Key_Left:
                case Qt::Key_Right:
                case Qt::Key_Up:
                case Qt::Key_Down:
                {
                    const int key = static_cast<QKeyEvent*>(event)->key();
                    QRadioButton* target = key == Qt::Key_Left || key == Qt::Key_Up ? m_editAll : m_makeUnique;
                    if (target != watched && target->isVisible() && target->isEnabled())
                    {
                        target->setFocus(Qt::OtherFocusReason);
                    }
                    return true;
                }

                default:
                    break;
            }
        }
        return PDFAppEditContentCard::eventFilter(watched, event);
    }

private:
    void onUsesChanged()
    {
        if (!PDFDeferredDeletion::isRetired(this))
        {
            updateCard();
        }
    }

    void onMakeUniqueClicked()
    {
        // "Edit all" stays the state: the command changes the use, the stack updates the card; a refusal leaves it so
        m_editAll->setChecked(true);
        if (PDFAppEditContentContext* context = getContext())
        {
            // From the event loop (the action), the last call
            context->triggerAction(QString::fromLatin1(PDFAppEditContentActionIds::FORM_MAKE_UNIQUE));
        }
    }

    void onEnterClicked()
    {
        if (PDFAppEditContentContext* context = getContext())
        {
            context->triggerAction(QString::fromLatin1(PDFAppEditContentActionIds::ENTER_GROUP));
        }
    }

    PDFExpanderCard* m_section = nullptr;
    QRadioButton* m_editAll = nullptr;
    PDFLabel* m_editAllNote = nullptr;
    QRadioButton* m_makeUnique = nullptr;
    PDFLabel* m_makeUniqueNote = nullptr;
    PDFLabel* m_readOnlyNote = nullptr;
    QPushButton* m_enter = nullptr;
};

/// The entry of the card Shared content: one use of a form is selected (the cards of the selection are shown)
class PDFAppEditContentSharedContentCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentCardIds::SHARED_CONTENT); }

    virtual bool isShown(const PDFAppEditContentContext* context) const override
    {
        return PDFAppEditContentCardTools::isSelectionStateShown(context) && PDFAppEditContentSharedContentCard::getUse(context).isValid();
    }

    /// Enter Group changes nothing of the model (it works for a read-only container); Make this use unique asks its
    /// action, whether it can run
    virtual bool isChangingModel() const override { return false; }

    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentSharedContentCard(context, parent); }
};

/// The rows Isolated group, Knockout group and Blending space of the card Transparency (the frame -transparency-group;
/// contract 9): ONE row widget of a card row entry, shown while the selection is one use of a transparency group. Each
/// change is one SetTransparencyGroup command of that use; the combo is disabled while Isolated is unchecked (11.6.6: a
/// group, which is not isolated, blends in the space of its parent). The choices: None (no /CS), the device spaces, the
/// profiles of the document, which are blending spaces (PDFContentColorSpaces::list, PDFContentColorSpace::isBlendSpace).
///
/// Lifetime: a child of the card (the card hides, shows and retires it); its controls are its children (plain
/// connections); the context, the selection and the session are foreign senders (PDFDeferredDeletion::connect), the
/// session connected again at sessionReplaced. It executes a command only in a slot of a click of the user, as the last
/// statement.
class PDFAppEditContentGroupRows : public QWidget
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentGroupRows)

public:
    /// The width of the combo Blending space (the frame: 150)
    static constexpr int COMBO_WIDTH = 150;

    explicit PDFAppEditContentGroupRows(PDFAppEditContentContext* context, QWidget* parent) :
        QWidget(parent),
        m_context(context)
    {
        setObjectName(QStringLiteral("editContentGroupRows"));
        QVBoxLayout* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(8);
        m_isolated = new QCheckBox(tr("Isolated group"), this);
        m_isolated->setObjectName(QStringLiteral("editContentGroupIsolated"));
        m_knockout = new QCheckBox(tr("Knockout group"), this);
        m_knockout->setObjectName(QStringLiteral("editContentGroupKnockout"));
        m_space = new PDFComboBox(this);
        m_space->setObjectName(QStringLiteral("editContentGroupSpace"));
        m_space->setAccessibleName(tr("Blending space"));
        m_space->setCompact(true);
        layout->addWidget(m_isolated);
        layout->addWidget(m_knockout);
        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Blending space"), m_space, this, COMBO_WIDTH));

        // R21-11: the note of the frame -transparency-group (what the canvas draws of a group)
        PDFLabel* note = PDFAppEditContentCardTools::createNote(tr("The editing view draws the group with simple opacity. Isolated, knockout and blend modes without a simple equivalent are exact only in Preview."), this);
        note->setObjectName(QStringLiteral("editContentGroupNote"));
        layout->addWidget(note);

        connect(m_isolated, &QCheckBox::clicked, this, &PDFAppEditContentGroupRows::onIsolatedClicked);
        connect(m_knockout, &QCheckBox::clicked, this, &PDFAppEditContentGroupRows::onKnockoutClicked);
        connect(m_space, &PDFComboBox::activated, this, &PDFAppEditContentGroupRows::onSpaceActivated);
        if (context)
        {
            PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::sessionReplaced, this, &PDFAppEditContentGroupRows::onSessionReplaced);
            if (PDFAppEditContentSelection* selection = context->getSelection())
            {
                PDFDeferredDeletion::connect(selection, &PDFAppEditContentSelection::changed, this, &PDFAppEditContentGroupRows::onChanged);
            }
        }
        connectSession();
        updateRows();
    }

    /// The one selected use of a transparency group in the edited container; not valid otherwise
    static PDFContentNodeReference getGroupUse(const PDFAppEditContentContext* context)
    {
        const PDFContentNodeReference use = PDFAppEditContentSharedContentCard::getUse(context);
        return use.isValid() && PDFContentTransparencyGroups::isGroup(context->getSession(), use.container, use.node) ? use : PDFContentNodeReference();
    }

private:
    void connectSession()
    {
        if (PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr)
        {
            PDFDeferredDeletion::connect(session, &PDFContentEditSession::modelChanged, this, &PDFAppEditContentGroupRows::onModelChanged, Qt::UniqueConnection);
        }
    }

    /// The values of the group of the selected use, the choices of the spaces
    void updateRows()
    {
        const PDFAppEditContentContext* context = m_context.data();
        const PDFContentNodeReference use = getGroupUse(context);
        const std::optional<PDFContentTransparencyGroup> group = use.isValid() ? PDFContentTransparencyGroups::getGroup(context->getSession(), use.container, use.node) : std::nullopt;
        if (!group)
        {
            return;
        }

        // The spaces: None, the device spaces, the blending spaces of the document; the space of the group, when the list
        // does not have it
        m_spaces.clear();
        m_spaces.push_back(PDFContentColorSpace());
        const PDFContentColorSpaceList list = PDFContentColorSpaces::list(context->getSession());
        for (const std::vector<PDFContentColorSpace>* spaces : { &list.device, &list.profiles })
        {
            for (const PDFContentColorSpace& space : *spaces)
            {
                if (space.isBlendSpace())
                {
                    m_spaces.push_back(space);
                }
            }
        }
        int current = 0;
        for (size_t i = 1; group->space && i < m_spaces.size(); ++i)
        {
            current = m_spaces[i].isEqual(*group->space) ? int(i) : current;
        }
        if (group->space && current == 0)
        {
            m_spaces.push_back(*group->space);
            current = int(m_spaces.size() - 1);
        }

        const QSignalBlocker blocker(m_space);
        m_space->clear();
        for (size_t i = 0; i < m_spaces.size(); ++i)
        {
            m_space->addItem(i == 0 ? tr("None") : m_spaces[i].label, int(i));
        }
        m_space->setCurrentIndex(current);

        const std::vector<PDFContentNodeReference> changeable = context->getChangeableSelection();
        const bool isChangeable = context->isEditingAllowed() && changeable.size() == 1 && changeable.front() == use;
        m_isolated->setChecked(group->isIsolated);
        m_knockout->setChecked(group->isKnockout);
        m_isolated->setEnabled(isChangeable);
        m_knockout->setEnabled(isChangeable);
        m_space->setEnabled(isChangeable && group->isIsolated);
    }

    /// One SetTransparencyGroup of the selected use; the last call of a slot. A refused command (the notice of the
    /// context says why) changes nothing in the document, so no modelChanged updates the rows: they show the document
    /// again from the event loop (the check box or the combo would stay as the user clicked it).
    void execute(std::optional<bool> isIsolated, std::optional<bool> isKnockout, std::optional<PDFContentColorSpace> space)
    {
        PDFAppEditContentContext* context = m_context.data();
        const PDFContentNodeReference use = getGroupUse(context);
        QPointer<PDFAppEditContentGroupRows> guard(this);
        if (use.isValid() && !context->execute(PDFContentGroupCommands::createSetTransparencyGroup(use, isIsolated, isKnockout, std::move(space))) && guard)
        {
            onChanged();
        }
    }

    void onIsolatedClicked(bool isChecked) { execute(isChecked, std::nullopt, std::nullopt); }
    void onKnockoutClicked(bool isChecked) { execute(std::nullopt, isChecked, std::nullopt); }

    void onSpaceActivated(int index)
    {
        // None is a space, which is not valid (the factory removes /CS)
        if (index >= 0 && size_t(index) < m_spaces.size())
        {
            execute(std::nullopt, std::nullopt, m_spaces[size_t(index)]);
        }
    }

    void onChanged()
    {
        // From the event loop, once per turn: a change comes inside of the command of a click of this row (the context
        // does not allow editing while it executes), and the state after the command is what the row shows
        if (!m_isUpdateQueued && !PDFDeferredDeletion::isRetired(this))
        {
            m_isUpdateQueued = true;
            QMetaObject::invokeMethod(this, &PDFAppEditContentGroupRows::onQueuedUpdate, Qt::QueuedConnection);
        }
    }

    void onQueuedUpdate()
    {
        m_isUpdateQueued = false;
        if (!PDFDeferredDeletion::isRetired(this))
        {
            updateRows();
        }
    }

    void onModelChanged(const PDFContentChange& change)
    {
        Q_UNUSED(change);
        onChanged();
    }

    void onSessionReplaced()
    {
        connectSession();
        onChanged();
    }

    QPointer<PDFAppEditContentContext> m_context;
    QCheckBox* m_isolated = nullptr;
    QCheckBox* m_knockout = nullptr;
    PDFComboBox* m_space = nullptr;
    std::vector<PDFContentColorSpace> m_spaces;     ///< By the index of the combo; 0 = None
    bool m_isUpdateQueued = false;                  ///< onQueuedUpdate is posted
};

/// The card row entry of the group rows (the card Transparency)
class PDFAppEditContentGroupRowsEntry : public PDFAppEditContentCardRowEntry
{
public:
    virtual QString getId() const override { return QStringLiteral("transparency-group"); }
    virtual QString getCardId() const override { return QLatin1String(PDFAppEditContentCardIds::TRANSPARENCY); }
    virtual int getOrder() const override { return 100; }
    virtual bool isShown(const PDFAppEditContentContext* context) const override { return PDFAppEditContentGroupRows::getGroupUse(context).isValid(); }
    virtual QWidget* createRow(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentGroupRows(context, parent); }
};

/// Make Transparency Group (contract 9; coordinator's item 19 - no frame): a row of the context menu after Make Clipping
/// Group; one MakeTransparencyGroup command of what the user may change of the selection
class PDFAppEditContentMakeTransparencyGroupEntry : public PDFAppEditContentDescribedActionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentMakeTransparencyGroupEntry)

public:
    using D = PDFAppEditContentActionDescriptor;

    PDFAppEditContentMakeTransparencyGroupEntry() :
        PDFAppEditContentDescribedActionEntry({ .id = PDFAppEditContentActionIds::MAKE_TRANSPARENCY_GROUP, .translate = &PDFAppEditContentMakeTransparencyGroupEntry::tr,
                                                .title = QT_TR_NOOP("Make Transparency Group"), .iconName = "transparency-group",
                                                .placements = { D::placement(PDFAppEditContentMenuIds::CONTEXT, PDFAppEditContentMenuIds::GROUP_GROUPING, 400) } })
    {
    }

    virtual bool isVisible(const PDFAppEditContentContext* context) const override
    {
        return context && context->getSelection() && !context->getSelection()->isEmpty();
    }

    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        return isVisible(context) && context->isEditingAllowed() && !context->getChangeableSelection().empty();
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        // A refusal (objects, which do not follow each other; tagged content) is the notice of the context
        if (isEnabled(context))
        {
            context->execute(PDFContentGroupCommands::createMakeTransparencyGroup(context->getChangeableSelection()));
        }
    }
};

/// The cards Tiling pattern and Actions (the frame -tiling-pattern; coordinator's items 5, 26; contract 11): the one
/// selected path or text, whose fill (else stroke) is a tiling pattern. Key value rows: Cell (the /BBox), Step (/XStep,
/// /YStep), Paint (Colored, Uncolored), Used by (PDFAppEditContentGroupCards::getUses: "N objects" or "at least N
/// objects"), for an uncolored pattern the base color of the object (the components of scn). The section Actions: Edit
/// Pattern Cell (the action EDIT_PATTERN_CELL) and its note; a pattern, which is a new object of the session (a copy of
/// R-5), has the note of its read-only cell (the issue of the cell container). No command: the card only shows.
class PDFAppEditContentTilingPatternCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentTilingPatternCard)

public:
    /// The key value row of the frame: the width of the key 120, the height 28, the gap 12
    static constexpr int KEY_WIDTH = 120;
    static constexpr int KEY_VALUE_ROW_HEIGHT = 28;
    static constexpr int KEY_VALUE_GAP = 12;

    explicit PDFAppEditContentTilingPatternCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::TILING_PATTERN), parent)
    {
        m_section = addSection(tr("Tiling pattern"));
        QVBoxLayout* layout = nullptr;
        QWidget* facts = PDFAppEditContentCardTools::createColumn(m_section, &layout);
        m_cell = addFactRow(facts, layout, tr("Cell"), "editContentTilingCell", nullptr);
        m_step = addFactRow(facts, layout, tr("Step"), "editContentTilingStep", nullptr);
        m_paint = addFactRow(facts, layout, tr("Paint"), "editContentTilingPaint", nullptr);
        m_usedBy = addFactRow(facts, layout, tr("Used by"), "editContentTilingUsedBy", nullptr);
        m_base = addFactRow(facts, layout, tr("Base color"), "editContentTilingBase", &m_baseRow);
        m_section->setContentWidget(facts);

        m_actions = addSection(tr("Actions"), QStringLiteral("actions"));
        QVBoxLayout* actionLayout = nullptr;
        QWidget* actions = PDFAppEditContentCardTools::createColumn(m_actions, &actionLayout);
        m_edit = new QPushButton(PDFThemeIcons::getIcon(QStringLiteral("group-enter")), tr("Edit Pattern Cell"), actions);
        m_edit->setObjectName(QStringLiteral("editContentTilingEdit"));
        m_note = PDFAppEditContentCardTools::createNote(tr("The cell is edited like a group. Every object filled with this pattern changes with it."), actions);
        m_note->setObjectName(QStringLiteral("editContentTilingNote"));
        m_readOnlyNote = PDFAppEditContentCardTools::createNote(tr("The pattern is new in this editing: its cell can be changed after the changes are applied."), actions);
        m_readOnlyNote->setObjectName(QStringLiteral("editContentTilingReadOnlyNote"));
        actionLayout->addWidget(m_edit, 0, Qt::AlignLeft);
        actionLayout->addWidget(m_note);
        actionLayout->addWidget(m_readOnlyNote);
        m_actions->setContentWidget(actions);

        connect(m_edit, &QPushButton::clicked, this, &PDFAppEditContentTilingPatternCard::onEditClicked);
        if (PDFAppEditContentPatternService* patterns = context ? qobject_cast<PDFAppEditContentPatternService*>(context->getService(QString::fromLatin1(PDFAppEditContentServiceIds::PATTERNS))) : nullptr)
        {
            PDFDeferredDeletion::connect(patterns, &PDFAppEditContentPatternService::choicesChanged, this, &PDFAppEditContentTilingPatternCard::onUsesChanged);
        }
    }

    /// The tiling pattern of the fill (else of the stroke) of the one selected path or text of the edited container; \p
    /// node gets the object; not valid otherwise
    static PDFObjectReference getPattern(const PDFAppEditContentContext* context, PDFContentNodeReference* node, PDFContentDisplayColor* color)
    {
        const PDFAppEditContentSelection* selection = context ? context->getSelection() : nullptr;
        const PDFContentContainerPointer container = context ? context->getContainer() : PDFContentContainerPointer();
        if (!selection || !container || selection->getCount() != 1)
        {
            return PDFObjectReference();
        }

        const PDFContentNodeReference key = selection->getKeyNode();
        const PDFContentNodePointer object = key.container == container->getKey() ? container->getNode(key.node) : PDFContentNodePointer();
        if (!object || (object->getKind() != PDFContentNodeKind::Path && object->getKind() != PDFContentNodeKind::TextObject))
        {
            return PDFObjectReference();
        }

        for (const bool isStroking : { false, true })
        {
            const PDFObject pattern = PDFContentPatterns::getPatternOfNode(context->getSession(), key.container, key.node, isStroking);
            const std::optional<PDFContentPatternInfo> info = pattern.isReference() ? PDFContentPatterns::describe(context->getSession(), pattern) : std::nullopt;
            if (info && info->kind != PDFContentPatternInfo::Kind::Shading)
            {
                if (node)
                {
                    *node = key;
                }
                if (color && object->getKind() == PDFContentNodeKind::Path)
                {
                    // The base color of an uncolored pattern (the display state of the path; a text shows no base color)
                    const std::optional<PDFContentDisplayState> state = PDFContentDisplay::getDisplayState(*container, key.node, PDFAppEditContentCardTools::getDisplayContext(context));
                    *color = state ? (isStroking ? state->strokeColor : state->fillColor) : PDFContentDisplayColor();
                }
                return pattern.getReference();
            }
        }
        return PDFObjectReference();
    }

    virtual void updateCard() override
    {
        const PDFAppEditContentContext* context = getContext();
        PDFContentDisplayColor color;
        const PDFObjectReference pattern = getPattern(context, nullptr, &color);
        const PDFContentEditSession* session = context ? context->getSession() : nullptr;
        const PDFObject object = pattern.isValid() ? session->getObjectByReference(pattern) : PDFObject();
        if (!object.isStream())
        {
            return;
        }

        // The facts of the pattern dictionary (ISO 32000-2, 8.7.3.3, the table of a tiling pattern)
        const PDFDictionary* dictionary = object.getStream()->getDictionary();
        const PDFObject bbox = session->getObject(dictionary->get("BBox"));
        const std::optional<PDFReal> xStep = getNumber(session, dictionary->get("XStep"));
        const std::optional<PDFReal> yStep = getNumber(session, dictionary->get("YStep"));
        const std::optional<PDFReal> paintType = getNumber(session, dictionary->get("PaintType"));
        std::optional<PDFReal> width;
        std::optional<PDFReal> height;
        if (bbox.isArray() && bbox.getArray()->getCount() == 4)
        {
            const std::optional<PDFReal> x0 = getNumber(session, bbox.getArray()->getItem(0));
            const std::optional<PDFReal> y0 = getNumber(session, bbox.getArray()->getItem(1));
            const std::optional<PDFReal> x1 = getNumber(session, bbox.getArray()->getItem(2));
            const std::optional<PDFReal> y1 = getNumber(session, bbox.getArray()->getItem(3));
            if (x0 && y0 && x1 && y1)
            {
                width = qAbs(*x1 - *x0);
                height = qAbs(*y1 - *y0);
            }
        }

        m_cell->setText(width && height ? getSizeText(*width, *height) : QString());
        m_step->setText(xStep && yStep ? getSizeText(qAbs(*xStep), qAbs(*yStep)) : QString());
        const bool isUncolored = paintType && *paintType == 2.0;
        m_paint->setText(isUncolored ? tr("Uncolored") : tr("Colored"));

        const PDFContentSharedUses uses = PDFAppEditContentGroupCards::getUses(context, pattern);
        const int count = int(std::clamp<PDFInteger>(uses.count, 0, std::numeric_limits<int>::max()));
        if (uses.isExact)
        {
            m_usedBy->setText(count == 1 ? tr("1 object") : tr("%Ln objects", nullptr, count));
        }
        else
        {
            m_usedBy->setText(count == 1 ? tr("at least 1 object") : tr("at least %Ln objects", nullptr, count));
        }

        // The base color of an uncolored pattern: the components of scn
        QStringList components;
        for (const PDFReal component : color.value.components)
        {
            components << PDFAppEditContentCardTools::formatReal(component, 2);
        }
        m_base->setText(components.join(QStringLiteral(" · ")));
        m_baseRow->setVisible(isUncolored && !components.isEmpty());

        // A new pattern (a copy of R-5): its cell is read-only until the changes are applied (the issue of the cell)
        bool isNew = false;
        if (const PDFContentContainerPointer cell = session->getContainer(PDFContentContainerKey::createPatternCell(pattern)))
        {
            for (const PDFContentIssue& issue : cell->getIssues())
            {
                isNew = isNew || (cell->isReadOnly() && issue.kind == PDFContentIssue::Kind::PastedForm);
            }
        }
        m_readOnlyNote->setVisible(isNew);

        const PDFAppEditContentRegistry* registry = context->getRegistry();
        const PDFAppEditContentActionEntry* edit = registry ? registry->findAction(QString::fromLatin1(PDFAppEditContentActionIds::EDIT_PATTERN_CELL)) : nullptr;
        m_edit->setEnabled(edit && edit->isEnabled(context));
    }

private:
    /// A "Key value row" of the frame (R21-15; pe4_figma_texts.md, the components: 28 px, the key Regular 12
    /// text/tertiary 120 px, the value Medium 12 text/primary right-aligned over the rest, gap 12 - as the card Content
    /// of the layer); \returns the value label, \p row gets the row
    static PDFLabel* addFactRow(QWidget* facts, QVBoxLayout* layout, const QString& key, const char* objectName, QWidget** row)
    {
        QWidget* rowWidget = new QWidget(facts);
        rowWidget->setMinimumHeight(KEY_VALUE_ROW_HEIGHT);
        QHBoxLayout* rowLayout = new QHBoxLayout(rowWidget);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(KEY_VALUE_GAP);
        PDFLabel* keyLabel = PDFAppEditContentCardTools::createLabel(key, PDFThemeFonts::Role::Small, PDFThemeColors::TextTertiary, rowWidget);
        keyLabel->setFixedWidth(KEY_WIDTH);
        PDFLabel* value = PDFAppEditContentCardTools::createLabel(QString(), PDFThemeFonts::Role::SmallMedium, PDFThemeColors::TextPrimary, rowWidget);
        value->setObjectName(QLatin1String(objectName));
        value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        value->setWordWrap(false);
        rowLayout->addWidget(keyLabel);
        rowLayout->addWidget(value, 1);
        layout->addWidget(rowWidget);
        if (row)
        {
            *row = rowWidget;
        }
        return value;
    }

    static std::optional<PDFReal> getNumber(const PDFContentEditSession* session, const PDFObject& value)
    {
        const PDFObject object = session->getObject(value);
        if (object.isInt())
        {
            return PDFReal(object.getInteger());
        }
        if (object.isReal())
        {
            return object.getReal();
        }
        return std::nullopt;
    }

    /// "12 × 12 pt" (the unit of the option UNITS)
    QString getSizeText(PDFReal width, PDFReal height) const
    {
        const PDFAppEditContentContext* context = getContext();
        const double factor = PDFAppEditContentCardTools::getUnitFactor(context);
        return tr("%1 × %2 %3").arg(PDFAppEditContentCardTools::formatReal(width / factor, 1), PDFAppEditContentCardTools::formatReal(height / factor, 1),
                                     PDFAppEditContentCardTools::getUnitSuffix(context));
    }

    void onUsesChanged()
    {
        if (!PDFDeferredDeletion::isRetired(this))
        {
            updateCard();
        }
    }

    void onEditClicked()
    {
        if (PDFAppEditContentContext* context = getContext())
        {
            context->triggerAction(QString::fromLatin1(PDFAppEditContentActionIds::EDIT_PATTERN_CELL));
        }
    }

    PDFExpanderCard* m_section = nullptr;
    PDFExpanderCard* m_actions = nullptr;
    PDFLabel* m_cell = nullptr;
    PDFLabel* m_step = nullptr;
    PDFLabel* m_paint = nullptr;
    PDFLabel* m_usedBy = nullptr;
    QWidget* m_baseRow = nullptr;
    PDFLabel* m_base = nullptr;
    QPushButton* m_edit = nullptr;
    PDFLabel* m_note = nullptr;
    PDFLabel* m_readOnlyNote = nullptr;
};

/// The entry of the card Tiling pattern: one path or text with a tiling pattern is selected
class PDFAppEditContentTilingPatternCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentCardIds::TILING_PATTERN); }

    virtual bool isShown(const PDFAppEditContentContext* context) const override
    {
        return PDFAppEditContentCardTools::isSelectionStateShown(context) && PDFAppEditContentTilingPatternCard::getPattern(context, nullptr, nullptr).isValid();
    }

    /// The card only shows; Edit Pattern Cell enters a read-only cell too
    virtual bool isChangingModel() const override { return false; }

    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentTilingPatternCard(context, parent); }
};

void PDFAppEditContentGroupCards::registerParts(PDFAppEditContentRegistry* registry)
{
    if (!registry)
    {
        return;
    }

    registry->addService(std::make_unique<PDFAppEditContentPatternsEntry>());
    registry->addAction(std::make_unique<PDFAppEditContentFormMakeUniqueEntry>());
    registry->addCard(std::make_unique<PDFAppEditContentSharedContentCardEntry>());
    registry->addCardRow(std::make_unique<PDFAppEditContentGroupRowsEntry>());
    registry->addAction(std::make_unique<PDFAppEditContentMakeTransparencyGroupEntry>());
    registry->addCard(std::make_unique<PDFAppEditContentTilingPatternCardEntry>());
}

PDFContentSharedUses PDFAppEditContentGroupCards::getUses(const PDFAppEditContentContext* context, PDFObjectReference object)
{
    const PDFContentEditSession* session = context ? context->getSession() : nullptr;
    if (!session || !object.isValid())
    {
        return PDFContentSharedUses();
    }

    const PDFAppEditContentPatterns* service = dynamic_cast<const PDFAppEditContentPatterns*>(context->getService(QString::fromLatin1(PDFAppEditContentServiceIds::PATTERNS)));
    return service ? service->getCachedUses(object) : PDFContentSharedContent::getUses(session, nullptr, object);
}

}   // namespace pdf
