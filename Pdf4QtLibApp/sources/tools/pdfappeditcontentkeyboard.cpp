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

#include "pdfappeditcontentkeyboard.h"

#include "pdfappcommand.h"
#include "pdfappcommandavailability.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentitems.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttextedit.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontentview.h"
#include "pdfapptoolgui_content.h"
#include "pdfapptoolhost.h"
#include "pdfapptooltoolbar.h"

#include <QAction>
#include <QApplication>
#include <QKeyEvent>

#include <functional>
#include <limits>
#include <map>
#include <optional>

namespace pdf
{

// ---------------------------------------------------------------- the entries of this file (registerParts)

/// The toggle Preview (zadani_gui.md 4.15; the key P of the canvas; the toolbar after View): the exact picture of
/// the page, the editing paused. It acts also while Preview is on (to end it) - not during a run.
class PDFAppEditContentPreviewEntry : public PDFAppEditContentDescribedActionEntry
{
public:
    using D = PDFAppEditContentActionDescriptor;

    // The texts are of PDFAppEditContentKeyboard (its tr): QT_TRANSLATE_NOOP with that context
    PDFAppEditContentPreviewEntry() :
        PDFAppEditContentDescribedActionEntry({ .id = PDFAppEditContentActionIds::PREVIEW, .translate = &PDFAppEditContentKeyboard::tr,
                                                .title = QT_TRANSLATE_NOOP("pdf::PDFAppEditContentKeyboard", "Preview"), .iconName = "preview-exact",
                                                .keys = { D::key(Qt::Key_P, PDFAppEditContentKeyScope::Canvas) },
                                                .placements = { D::placement(PDFAppEditContentMenuIds::TOOLBAR,
                                                                             PDFAppEditContentMenuIds::GROUP_TOOLBAR_VIEW, 200) },
                                                .isCheckable = true })
    {
    }

    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        // A page with its content: the preview writes the snapshot of the loaded page
        return context && !context->isRunning() && (context->isPreviewActive() || context->getContainer() != nullptr);
    }

    virtual bool isChecked(const PDFAppEditContentContext* context) const override { return context && context->isPreviewActive(); }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        // A value typed into a card belongs to the picture (zadani_gui.md 4.19); its command may close the tool
        QPointer<PDFAppEditContentContext> guard(context);
        context->commitPendingEdits();
        if (guard && !PDFDeferredDeletion::isRetired(guard.data()))
        {
            guard->setPreviewActive(!guard->isPreviewActive());
        }
    }
};

/// View > Keyboard Shortcuts (zadani.md KE.22): the dialog Keyboard shortcuts of the application. No key of its own:
/// Ctrl+/ is the command help.shortcuts of the window, PDFAppEditContentMenus::getShownKey shows its key in the menu.
class PDFAppEditContentKeyboardShortcutsEntry : public PDFAppEditContentDescribedActionEntry
{
public:
    using D = PDFAppEditContentActionDescriptor;

    // The texts are of PDFAppEditContentKeyboard (its tr): QT_TRANSLATE_NOOP with that context
    PDFAppEditContentKeyboardShortcutsEntry() :
        PDFAppEditContentDescribedActionEntry({ .id = PDFAppEditContentActionIds::VIEW_KEYBOARD, .translate = &PDFAppEditContentKeyboard::tr,
                                                .title = QT_TRANSLATE_NOOP("pdf::PDFAppEditContentKeyboard", "Keyboard Shortcuts"), .iconName = "keyboard",
                                                .placements = { D::placement(PDFAppEditContentMenuIds::VIEW, PDFAppEditContentMenuIds::GROUP_SETTINGS, 200) } })
    {
    }

    /// The list of the keys is no editing: also in Preview and during a run
    virtual bool isEnabled(const PDFAppEditContentContext* context) const override { return context != nullptr; }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        // A request of the host (from the event loop); without a host (a test of the context alone) nothing
        PDFDocumentToolGUI* gui = context->getGUI();
        if (PDFAppToolHost* host = gui ? gui->getHost() : nullptr)
        {
            host->requestCommand(PDFAppCommands::shortcuts());
        }
    }
};

/// Clear Page of the toolbar (zadani_gui.md 4.21): the confirmation edit-content-v2-clear-confirm, then ClearPage
class PDFAppEditContentClearPageEntry : public PDFAppEditContentDescribedActionEntry
{
public:
    using D = PDFAppEditContentActionDescriptor;

    // The texts are of PDFAppEditContentKeyboard (its tr): QT_TRANSLATE_NOOP with that context
    PDFAppEditContentClearPageEntry() :
        PDFAppEditContentDescribedActionEntry({ .id = PDFAppEditContentActionIds::CLEAR_PAGE, .translate = &PDFAppEditContentKeyboard::tr,
                                                .title = QT_TRANSLATE_NOOP("pdf::PDFAppEditContentKeyboard", "Clear Page"), .iconName = "eraser",
                                                .placements = { D::placement(PDFAppEditContentMenuIds::TOOLBAR,
                                                                             PDFAppEditContentMenuIds::GROUP_TOOLBAR_PAGE, 100) } })
    {
    }

    /// The page can be edited and has an object (a ClearPage of a page without objects changes nothing, R8-10): the
    /// container of the page, also while a group is entered (R8-4: the page is cleared, not the edited root)
    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        if (!context || !context->isEditingAllowed())
        {
            return false;
        }
        const PDFContentContainerKey pageKey = context->getPageKey();
        const PDFContentContainerPointer container = pageKey.isValid() ? context->getSession()->getContainer(pageKey) : PDFContentContainerPointer();
        return container && PDFAppToolGUIContent::hasObjects(*container);
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        // The question belongs to the GUI (its dialogs are owned by it)
        if (PDFAppToolGUIContent* gui = qobject_cast<PDFAppToolGUIContent*>(context->getGUI()))
        {
            gui->openClearPageQuestion();
        }
    }
};

/// A command of the application, which acts on the canvas of the tool (zadani_gui.md 4.20, way 2): the zoom and the
/// fits of the paper. Visible only with a view (the canvas of the package P11); it acts also in Preview (4.15: a
/// change of the zoom renders the preview again).
class PDFAppEditContentViewCommandEntry : public PDFAppEditContentActionEntry
{
public:
    explicit PDFAppEditContentViewCommandEntry(QString commandId) : m_commandId(std::move(commandId)) { }

    virtual QString getId() const override { return PDFAppEditContentKeyboard::getCommandActionId(m_commandId); }
    virtual QString getTitle(const PDFAppEditContentContext* context) const override { Q_UNUSED(context); return m_commandId; }
    virtual QStringList getApplicationCommandIds() const override { return { m_commandId }; }
    virtual bool isVisible(const PDFAppEditContentContext* context) const override { return context && context->getView() != nullptr; }
    virtual bool isEnabled(const PDFAppEditContentContext* context) const override { return context && context->getView() != nullptr && !context->isRunning(); }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        using C = PDFAppCommands;
        PDFAppEditContentView* view = context->getView();
        if (!view)
        {
            return;
        }

        if (m_commandId == C::zoomIn())
        {
            view->zoomIn();
        }
        else if (m_commandId == C::zoomOut())
        {
            view->zoomOut();
        }
        else if (m_commandId == C::actualSize())
        {
            view->zoomActualSize();
        }
        else if (m_commandId == C::fitPage())
        {
            view->fitPage();
        }
        else if (m_commandId == C::fitWidth())
        {
            view->fitWidth();
        }
        else if (m_commandId == C::fitHeight())
        {
            view->fitHeight();
        }
    }

private:
    QString m_commandId;
};

/// A command of the application, which switches the page of the tool (zadani_gui.md 4.20, way 2; 4.27): the first,
/// the previous, the next, the last page. The switch is a request: the GUI applies the rules of a switch.
class PDFAppEditContentPageCommandEntry : public PDFAppEditContentActionEntry
{
public:
    explicit PDFAppEditContentPageCommandEntry(QString commandId) : m_commandId(std::move(commandId)) { }

    virtual QString getId() const override { return PDFAppEditContentKeyboard::getCommandActionId(m_commandId); }
    virtual QString getTitle(const PDFAppEditContentContext* context) const override { Q_UNUSED(context); return m_commandId; }
    virtual QStringList getApplicationCommandIds() const override { return { m_commandId }; }

    /// The target page exists and is another page; never during a run
    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        if (!context || context->isRunning())
        {
            return false;
        }
        const PDFInteger target = getTargetPage(context);
        return target >= 0 && target < context->getPageCount() && target != context->getPageIndex();
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        context->requestPage(getTargetPage(context));
    }

private:
    PDFInteger getTargetPage(const PDFAppEditContentContext* context) const
    {
        using C = PDFAppCommands;
        const PDFInteger current = context->getPageIndex();
        const PDFInteger count = context->getPageCount();
        if (current < 0 || count <= 0)
        {
            return -1;
        }
        if (m_commandId == C::firstPage())
        {
            return 0;
        }
        if (m_commandId == C::lastPage())
        {
            return count - 1;
        }
        if (m_commandId == C::nextPage())
        {
            return current + 1;
        }
        if (m_commandId == C::previousPage())
        {
            return current - 1;
        }
        return -1;
    }

    QString m_commandId;
};

/// Go to page… of the application (Ctrl+G; zadani_gui.md 4.20): the question of the page number of the GUI
class PDFAppEditContentGoToPageEntry : public PDFAppEditContentActionEntry
{
public:
    virtual QString getId() const override { return PDFAppEditContentKeyboard::getCommandActionId(PDFAppCommands::goToPage()); }
    virtual QString getTitle(const PDFAppEditContentContext* context) const override { Q_UNUSED(context); return PDFAppEditContentKeyboard::tr("Go to Page"); }
    virtual QStringList getApplicationCommandIds() const override { return { PDFAppCommands::goToPage() }; }
    virtual bool isEnabled(const PDFAppEditContentContext* context) const override { return context && !context->isRunning() && context->getPageCount() > 1; }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        if (PDFAppToolGUIContent* gui = qobject_cast<PDFAppToolGUIContent*>(context->getGUI()))
        {
            gui->openGoToPage();
        }
    }
};

/// What the keyboard needs besides the entries
class PDFAppEditContentKeyboardHelper
{
public:
    PDFAppEditContentKeyboardHelper() = delete;

    /// Ids of the keys of the regions
    enum RegionKey
    {
        NextRegion,
        PreviousRegion
    };

    /// The rows of the key table, the tools in the order of the buttons of the toolbar (the shapes at the menu Shape)
    static std::vector<PDFAppEditContentKeyRow> getRowsOfToolbar(const PDFAppEditContentRegistry& registry)
    {
        std::multimap<int, PDFAppEditContentKeyRow> rows;
        for (PDFAppEditContentKeyRow& row : PDFAppEditContentKeyTable::getRows(registry))
        {
            const PDFAppEditContentToolEntry* tool = row.actionId.isEmpty() ? registry.findTool(row.toolId) : nullptr;
            const bool isShape = tool && tool->getPlace() == PDFAppEditContentToolEntry::Place::ShapeMenu;
            const int order = tool ? (isShape ? int(PDFAppEditContentToolEntry::SHAPE_MENU_ORDER) : tool->getOrder()) : std::numeric_limits<int>::max();
            rows.emplace(order, std::move(row));
        }

        std::vector<PDFAppEditContentKeyRow> result;
        for (auto& [order, row] : rows)
        {
            result.push_back(std::move(row));
        }
        return result;
    }

    /// The edited root has an object
    static bool hasObject(const PDFAppEditContentContext* context)
    {
        const PDFContentContainerPointer container = context->getContainer();
        const PDFContentNodePointer root = container ? container->getNode(context->getEditedRoot().node) : PDFContentNodePointer();
        return root && !root->getChildren().empty();
    }

    /// The letters write characters now
    static bool isTyping(const PDFAppEditContentContext* context)
    {
        const PDFAppEditContentTextEditor* editor = PDFAppEditContentTextEditor::get(context);
        return editor && (editor->isTyping() || editor->isNewTextPending());
    }

    /// Why the selection cannot be changed: nothing is selected, or only locked objects
    static QString getSelectionReason(const PDFAppEditContentContext* context)
    {
        const PDFAppEditContentSelection* selection = context->getSelection();
        return !selection || selection->isEmpty() ? PDFAppEditContentKeyboard::tr("Select an object first") : PDFAppEditContentKeyboard::tr("The selected object is locked");
    }

    /// Adds the row of an action entry with its state of now
    static void addAction(PDFAppToolKeyGroup& group, const PDFAppEditContentContext* context, const PDFAppEditContentKeyRow& row)
    {
        const PDFAppEditContentActionEntry* entry = context->getRegistry()->findAction(row.actionId);
        if (entry)
        {
            const bool isAvailable = entry->isVisible(context) && entry->isEnabled(context);
            group.add(entry->getTitle(context), row.sequence).setAvailable(isAvailable, isAvailable ? QString() : PDFAppEditContentKeyboard::getRefusalReason(context, *entry));
        }
    }

    /// The keys of a text, which is being typed (PDFAppEditContentTextEditor::keyPress)
    static std::vector<PDFAppToolKey> getTypingPageKeys()
    {
        using K = PDFAppEditContentKeyboard;
        PDFAppToolKeyGroup group;
        group.add(-1, K::tr("Move the caret"), PDFAppToolKey::getArrows());
        group.add(-1, K::tr("Move the caret by a word"), PDFAppToolKey::getHorizontalArrows(Qt::ControlModifier));
        group.add(-1, K::tr("Start or end of the line"), { QKeySequence(Qt::Key_Home), QKeySequence(Qt::Key_End) });
        group.add(-1, K::tr("Start or end of the text"), { QKeySequence(Qt::Key_PageUp), QKeySequence(Qt::Key_PageDown) });
        group.add(-1, K::tr("Select characters"), PDFAppToolKey::getArrows(Qt::ShiftModifier));
        group.add(-1, K::tr("Start a new line"), { QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter) });
        return group.keys;
    }

    /// The keys, which the tool Select handles on the canvas
    static PDFAppToolKeyGroup getPageGroup(const PDFAppEditContentContext* context)
    {
        using K = PDFAppEditContentKeyboard;

        PDFAppToolKeyGroup group(K::tr("On the page"), K::tr("Click the page first"), PDFAppToolKeyGroup::Place::Canvas);
        const PDFAppEditContentToolController* controller = context->getToolController();
        const PDFAppEditContentTool* tool = controller ? controller->getActiveTool() : nullptr;
        const PDFAppEditContentSelection* selection = context->getSelection();
        const int count = selection ? int(selection->getCount()) : 0;

        // The walk works in every tool but in a mode, which walks its own parts
        QString editingReason = K::getEditingRefusalReason(context);
        if (editingReason.isEmpty() && isTyping(context))
        {
            editingReason = K::tr("Finish typing first");
        }
        QString walkReason = editingReason;
        if (walkReason.isEmpty() && tool && tool->hasOwnTabWalk())
        {
            walkReason = K::tr("Choose the tool Select first");
        }
        if (walkReason.isEmpty() && !hasObject(context))
        {
            walkReason = K::tr("No objects on the page");
        }
        group.add(K::tr("Next object"), QKeySequence(Qt::Key_Tab)).setAvailable(walkReason.isEmpty(), walkReason);
        group.add(K::tr("Previous object"), QKeySequence(Qt::SHIFT | Qt::Key_Tab)).setAvailable(walkReason.isEmpty(), walkReason);

        QString toolReason = editingReason;
        if (toolReason.isEmpty() && controller && controller->getActiveToolId() != QLatin1String(PDFAppEditContentToolIds::SELECT))
        {
            toolReason = K::tr("Choose the tool Select first");
        }
        QString moveReason = toolReason;
        if (moveReason.isEmpty() && context->getChangeableSelection().empty())
        {
            moveReason = getSelectionReason(context);
        }
        group.add(-1, K::tr("Move by 1 pt"), PDFAppToolKey::getArrows()).setAvailable(moveReason.isEmpty(), moveReason);
        group.add(-1, K::tr("Move by 10 pt"), PDFAppToolKey::getArrows(Qt::ShiftModifier)).setAvailable(moveReason.isEmpty(), moveReason);

        QString editReason = toolReason;
        if (editReason.isEmpty() && count != 1)
        {
            editReason = count == 0 ? K::tr("Select an object first") : K::tr("Select one object");
        }
        group.add(-1, K::tr("Edit the object"), { QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter) }).setAvailable(editReason.isEmpty(), editReason);

        // Esc with nothing to finish leaves the tool: the shell lists it then (Close the tool, Stop during a run)
        const PDFDocumentToolGUI* gui = context->getGUI();
        if (!context->isRunning() && gui && !gui->getEscapeModeHint().isEmpty())
        {
            group.add(K::tr("Finish · deselect"), QKeySequence(Qt::Key_Escape));
        }
        // Also while a text is typed (PDFAppEditContentView::contextMenuEvent)
        const QString menuReason = K::getEditingRefusalReason(context);
        group.add(K::tr("Open the menu of the selection"), QKeySequence(Qt::SHIFT | Qt::Key_F10)).setAvailable(menuReason.isEmpty(), menuReason);

        // The own keys of the active tool first; the tool takes them before the work of Select by the same key. While a
        // text is typed, its keys come in the place of those of the tool
        const PDFAppEditContentTextEditor* editor = PDFAppEditContentTextEditor::get(context);
        const bool isInText = editor && editor->isTyping() && context->isEditingAllowed();
        std::vector<PDFAppToolKey> ownKeys = isInText ? getTypingPageKeys() : (tool ? tool->getPageKeys() : std::vector<PDFAppToolKey>());
        if (isInText)
        {
            // A click on the page would end the typing
            group.note.clear();
        }
        for (PDFAppToolKey& ownKey : ownKeys)
        {
            if (!isInText && !editingReason.isEmpty())
            {
                ownKey.setAvailable(false, editingReason);
            }
            for (const QKeySequence& sequence : ownKey.sequences)
            {
                for (PDFAppToolKey& key : group.keys)
                {
                    key.sequences.removeAll(sequence);
                }
            }
        }
        for (PDFAppToolKey& key : group.keys)
        {
            if (!key.sequences.isEmpty())
            {
                ownKeys.push_back(std::move(key));
            }
        }
        group.keys = std::move(ownKeys);
        return group;
    }

    /// The property of an installed action, which names its action entry
    static constexpr const char* ACTION_ID_PROPERTY = "pdf4qtEditContentActionId";

    /// The commands of the application of the zoom and of the fits (the view of the tool)
    static QStringList getViewCommands()
    {
        using C = PDFAppCommands;
        return { C::zoomIn(), C::zoomOut(), C::actualSize(), C::fitPage(), C::fitWidth(), C::fitHeight() };
    }

    /// The commands of the application of the pages
    static QStringList getPageCommands()
    {
        using C = PDFAppCommands;
        return { C::firstPage(), C::previousPage(), C::nextPage(), C::lastPage() };
    }

    /// The widget of a region gets the focus: its first child, which takes the focus by Tab (the widget itself
    /// otherwise). \returns the focus was moved.
    static bool focusRegion(QWidget* region)
    {
        if (!region || !region->isVisible() || !region->isEnabled())
        {
            return false;
        }

        for (QWidget* child : region->findChildren<QWidget*>())
        {
            if (child->isVisible() && child->isEnabled() && (child->focusPolicy() & Qt::TabFocus) == Qt::TabFocus)
            {
                child->setFocus(Qt::TabFocusReason);
                return true;
            }
        }

        if ((region->focusPolicy() & Qt::TabFocus) == Qt::TabFocus)
        {
            region->setFocus(Qt::TabFocusReason);
            return true;
        }
        return false;
    }
};

// ---------------------------------------------------------------- PDFAppEditContentKeyboard

PDFAppEditContentKeyboard::PDFAppEditContentKeyboard(PDFAppEditContentContext* context, QObject* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_context(context)
{

}

PDFAppEditContentKeyboard::~PDFAppEditContentKeyboard()
{
    uninstall();
}

void PDFAppEditContentKeyboard::install(QWidget* keyWidget)
{
    uninstall();
    if (!keyWidget || !m_context || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Way 3 of zadani_gui.md 4.20: the shortcuts of the scope Tool of the action entries, on the key widget of the
    // host (the whole tool, also the panels)
    m_keyWidget = keyWidget;
    for (const PDFAppEditContentKeyRow& row : PDFAppEditContentKeyTable::getRows(*m_context->getRegistry()))
    {
        if (row.scope != PDFAppEditContentKeyScope::Tool || row.actionId.isEmpty() || row.sequence.isEmpty())
        {
            continue;
        }

        QAction* action = new QAction(this);
        action->setObjectName(QStringLiteral("editContentKey-") + row.actionId);
        action->setShortcut(row.sequence);
        action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        action->setProperty(PDFAppEditContentKeyboardHelper::ACTION_ID_PROPERTY, row.actionId);
        connect(action, &QAction::triggered, this, &PDFAppEditContentKeyboard::onActionTriggered);
        keyWidget->addAction(action);
        m_actions.push_back(action);
    }

    // F6 / Shift+F6: the regions of the window (zadani_gui.md 4.23); no command of the application uses them
    for (const PDFAppToolKey& key : getRegionKeys())
    {
        const bool isNext = key.id == PDFAppEditContentKeyboardHelper::NextRegion;
        QAction* action = new QAction(this);
        action->setObjectName(isNext ? QStringLiteral("editContentNextRegion") : QStringLiteral("editContentPreviousRegion"));
        action->setShortcuts(key.sequences);
        action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        connect(action, &QAction::triggered, this, isNext ? &PDFAppEditContentKeyboard::onNextRegion : &PDFAppEditContentKeyboard::onPreviousRegion);
        keyWidget->addAction(action);
        m_actions.push_back(action);
    }
}

void PDFAppEditContentKeyboard::uninstall()
{
    // The key widget is foreign (the view of the document): the actions leave it, they are deleted with this object
    QWidget* keyWidget = m_keyWidget.data();
    for (const QPointer<QAction>& action : m_actions)
    {
        if (action && keyWidget)
        {
            keyWidget->removeAction(action.data());
        }
    }
    for (const QPointer<QAction>& action : m_actions)
    {
        delete action.data();
    }
    m_actions.clear();
    m_keyWidget = nullptr;
}

std::vector<QAction*> PDFAppEditContentKeyboard::getActions() const
{
    std::vector<QAction*> actions;
    for (const QPointer<QAction>& action : m_actions)
    {
        if (action)
        {
            actions.push_back(action.data());
        }
    }
    return actions;
}

QString PDFAppEditContentKeyboard::getCommandActionId(const QString& commandId)
{
    return QStringLiteral("command.") + commandId;
}

void PDFAppEditContentKeyboard::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addAction(std::make_unique<PDFAppEditContentPreviewEntry>());
    registry->addAction(std::make_unique<PDFAppEditContentKeyboardShortcutsEntry>());
    registry->addAction(std::make_unique<PDFAppEditContentClearPageEntry>());

    // The commands of the application routed to the tool (zadani_gui.md 4.20, way 2; pe1_packages.md P14)
    for (const QString& commandId : PDFAppEditContentKeyboardHelper::getViewCommands())
    {
        registry->addAction(std::make_unique<PDFAppEditContentViewCommandEntry>(commandId));
    }
    for (const QString& commandId : PDFAppEditContentKeyboardHelper::getPageCommands())
    {
        registry->addAction(std::make_unique<PDFAppEditContentPageCommandEntry>(commandId));
    }
    registry->addAction(std::make_unique<PDFAppEditContentGoToPageEntry>());
}

QString PDFAppEditContentKeyboard::getEditingRefusalReason(const PDFAppEditContentContext* context)
{
    if (!context || context->isEditingAllowed())
    {
        return QString();
    }
    if (context->isPreviewActive())
    {
        return tr("Turn off Preview first");
    }
    const PDFContentContainerPointer container = context->getContainer();
    return !container || container->isReadOnly() ? tr("Page not editable") : PDFAppCommandReasons::operationRunning();
}

QString PDFAppEditContentKeyboard::getRefusalReason(const PDFAppEditContentContext* context, const PDFAppEditContentActionEntry& entry)
{
    using Ids = PDFAppEditContentActionIds;
    using C = PDFAppCommands;

    if (!context)
    {
        return QString();
    }

    const QString id = entry.getId();
    const bool isPageCommand = id == getCommandActionId(C::firstPage()) || id == getCommandActionId(C::previousPage()) ||
                               id == getCommandActionId(C::nextPage()) || id == getCommandActionId(C::lastPage()) || id == getCommandActionId(C::goToPage());

    // Copy and the change of the page work in Preview and on a read-only page too, not during a run
    const QString editingReason = getEditingRefusalReason(context);
    if (isPageCommand || id == QLatin1String(Ids::COPY))
    {
        if (context->isRunning())
        {
            return PDFAppCommandReasons::operationRunning();
        }
    }
    else if (!editingReason.isEmpty())
    {
        return editingReason;
    }

    if (id == getCommandActionId(C::goToPage()))
    {
        return tr("The document has one page");
    }
    if (isPageCommand)
    {
        const bool isBackward = id == getCommandActionId(C::firstPage()) || id == getCommandActionId(C::previousPage());
        return isBackward ? tr("This is the first page") : tr("This is the last page");
    }
    if (id == QLatin1String(Ids::GROUP))
    {
        return tr("Select two or more objects");
    }
    if (id == QLatin1String(Ids::UNGROUP))
    {
        return tr("Select a group first");
    }
    if (id == QLatin1String(Ids::PASTE) || id == QLatin1String(Ids::PASTE_IN_PLACE))
    {
        return tr("Nothing to paste");
    }
    if (id == QLatin1String(Ids::SELECT_ALL))
    {
        return tr("No objects on the page");
    }
    if ((id == QLatin1String(Ids::ORDER_BRING_TO_FRONT) || id == QLatin1String(Ids::ORDER_BRING_FORWARD)) && !context->getChangeableSelection().empty())
    {
        return tr("Already in front");
    }
    if ((id == QLatin1String(Ids::ORDER_SEND_BACKWARD) || id == QLatin1String(Ids::ORDER_SEND_TO_BACK)) && !context->getChangeableSelection().empty())
    {
        return tr("Already at the back");
    }
    return PDFAppEditContentKeyboardHelper::getSelectionReason(context);
}

QString PDFAppEditContentKeyboard::getCommandRefusalReason(const PDFAppEditContentContext* context, const QString& commandId)
{
    if (!context)
    {
        return QString();
    }

    // The active tool answers a command before the action entries (the characters of typing, the points of a path)
    const PDFAppEditContentToolController* controller = context->getToolController();
    const PDFAppEditContentTool* tool = controller ? controller->getActiveTool() : nullptr;
    if (tool && tool->getApplicationCommandState(commandId) != PDFAppToolCommandState::NotHandled)
    {
        const QString editingReason = getEditingRefusalReason(context);
        if (!editingReason.isEmpty())
        {
            return editingReason;
        }
        const bool isPaste = commandId == PDFAppCommands::paste() || commandId == PDFAppCommands::pasteInPlace();
        return isPaste ? tr("Nothing to paste") : tr("Nothing is selected");
    }

    const PDFAppEditContentActionEntry* entry = context->getRegistry()->findActionByApplicationCommand(commandId);
    return entry ? getRefusalReason(context, *entry) : QString();
}

QString PDFAppEditContentKeyboard::getCommandKeyReason(const PDFAppEditContentContext* context, const QString& commandId, const QKeySequence& sequence)
{
    if (!context || sequence.count() != 1 || !PDFAppEditContentKeyboardHelper::isTyping(context))
    {
        return QString();
    }

    // The characters of the typed text answer Select all, Copy, Cut, Paste and Delete themselves
    const PDFAppEditContentToolController* controller = context->getToolController();
    const PDFAppEditContentTool* tool = controller ? controller->getActiveTool() : nullptr;
    if (tool && tool->getApplicationCommandState(commandId) != PDFAppToolCommandState::NotHandled)
    {
        return QString();
    }

    // The key as the item of the typing gets it (PDFAppEditContentTypingItem::isTypingKey); before the first character of
    // a new text only the characters are typed
    const QKeyCombination combination = sequence[0];
    const QString text = combination.key() >= Qt::Key_Space && combination.key() < Qt::Key_Escape ? QString(QChar(ushort(combination.key()))) : QString();
    const QKeyEvent event(QEvent::KeyPress, combination.key(), combination.keyboardModifiers(), text);
    const PDFAppEditContentTextEditor* editor = PDFAppEditContentTextEditor::get(context);
    const bool isTaken = PDFAppEditContentTypingItem::isTypingKey(&event) && (editor->isTyping() || !text.isEmpty());
    return isTaken ? tr("Finish typing first") : QString();
}

std::vector<PDFAppToolKey> PDFAppEditContentKeyboard::getRegionKeys()
{
    PDFAppToolKeyGroup group;
    group.add(PDFAppEditContentKeyboardHelper::NextRegion, tr("Next pane"), { QKeySequence(Qt::Key_F6) });
    group.add(PDFAppEditContentKeyboardHelper::PreviousRegion, tr("Previous pane"), { QKeySequence(Qt::SHIFT | Qt::Key_F6) });
    return group.keys;
}

std::vector<PDFAppToolKeyGroup> PDFAppEditContentKeyboard::getKeyGroups(const PDFAppEditContentContext* context)
{
    using Helper = PDFAppEditContentKeyboardHelper;

    const PDFAppEditContentRegistry* registry = context ? context->getRegistry() : nullptr;
    if (!registry)
    {
        return std::vector<PDFAppToolKeyGroup>();
    }

    PDFAppToolKeyGroup tools(tr("Tools"), tr("Click the page first"), PDFAppToolKeyGroup::Place::Canvas);
    PDFAppToolKeyGroup arrange(tr("Arrange"), QString(), PDFAppToolKeyGroup::Place::Tool);
    PDFAppToolKeyGroup toolGroup = PDFAppToolKeyGroup::createToolGroup();
    toolGroup.keys = getRegionKeys();

    QString toolReason = getEditingRefusalReason(context);
    if (toolReason.isEmpty() && Helper::isTyping(context))
    {
        toolReason = tr("Finish typing first");
    }
    for (const PDFAppEditContentKeyRow& row : Helper::getRowsOfToolbar(*registry))
    {
        if (row.actionId.isEmpty())
        {
            tools.add(row.title, row.sequence).setAvailable(toolReason.isEmpty(), toolReason);
            continue;
        }

        // The rows of the menu View (Rulers, Grid) act on the display, the others arrange the objects
        const PDFAppEditContentActionEntry* entry = registry->findAction(row.actionId);
        const bool isViewAction = entry && PDFAppEditContentRegistry::findPlacement(entry->getPlacements(), QString::fromLatin1(PDFAppEditContentMenuIds::VIEW)).has_value();
        const bool isCanvasKey = row.scope == PDFAppEditContentKeyScope::Canvas;
        Helper::addAction(isCanvasKey ? tools : (isViewAction ? toolGroup : arrange), context, row);
        if (entry && isCanvasKey && Helper::isTyping(context))
        {
            // The letter of the action is typed (Preview)
            tools.keys.back().setAvailable(false, tr("Finish typing first"));
        }
    }

    std::vector<PDFAppToolKeyGroup> groups;
    groups.push_back(std::move(tools));
    if (registry->findTool(QString::fromLatin1(PDFAppEditContentToolIds::SELECT)))
    {
        groups.push_back(Helper::getPageGroup(context));
    }
    groups.push_back(std::move(arrange));
    groups.push_back(std::move(toolGroup));

    // Stage E5 (FX32): the keys of the views of the tabs (the tab Structure), in the order of the tabs
    for (const PDFAppEditContentTabEntry* tab : registry->getTabs())
    {
        if (std::optional<PDFAppToolKeyGroup> group = tab->getKeyGroup(context))
        {
            groups.push_back(std::move(*group));
        }
    }
    std::erase_if(groups, std::mem_fn(&PDFAppToolKeyGroup::isEmpty));
    return groups;
}

std::vector<QWidget*> PDFAppEditContentKeyboard::getRegions() const
{
    std::vector<QWidget*> regions;
    const PDFAppToolGUIContent* gui = m_context ? qobject_cast<const PDFAppToolGUIContent*>(m_context->getGUI()) : nullptr;
    if (!gui)
    {
        return regions;
    }

    // The toolbar of the tool, the left panel, the canvas, the right panel (zadani_gui.md 4.23)
    QWidget* candidates[] = { gui->getToolbar(), gui->getLeftPanelWidget(), gui->getCanvas(), gui->getCardStack() };
    for (QWidget* region : candidates)
    {
        if (region)
        {
            regions.push_back(region);
        }
    }
    return regions;
}

void PDFAppEditContentKeyboard::retire()
{
    // The actions leave the key widget at once (the view of the document outlives the tool)
    uninstall();
}

void PDFAppEditContentKeyboard::onActionTriggered()
{
    const QAction* action = qobject_cast<const QAction*>(sender());
    if (action && m_context && !PDFDeferredDeletion::isRetired(this))
    {
        // The work runs from the event loop (the context queues it): nothing is touched after the call
        m_context->triggerAction(action->property(PDFAppEditContentKeyboardHelper::ACTION_ID_PROPERTY).toString());
    }
}

void PDFAppEditContentKeyboard::onNextRegion()
{
    moveToRegion(1);
}

void PDFAppEditContentKeyboard::onPreviousRegion()
{
    moveToRegion(-1);
}

void PDFAppEditContentKeyboard::moveToRegion(int step)
{
    const std::vector<QWidget*> regions = getRegions();
    if (regions.empty())
    {
        return;
    }

    // The region of the focus (none: the first one for F6, the last one for Shift+F6)
    const int count = int(regions.size());
    int current = step > 0 ? -1 : count;
    const QWidget* focus = QApplication::focusWidget();
    for (int i = 0; i < count; ++i)
    {
        if (focus && (focus == regions[i] || regions[i]->isAncestorOf(focus)))
        {
            current = i;
            break;
        }
    }

    // The next region, which can take the focus (a hidden or a disabled one is skipped); each region once
    for (int i = 1; i <= count; ++i)
    {
        const int index = ((current + step * i) % count + count) % count;
        if (PDFAppEditContentKeyboardHelper::focusRegion(regions[index]))
        {
            return;
        }
    }
}

}   // namespace pdf

#include "moc_pdfappeditcontentkeyboard.cpp"
