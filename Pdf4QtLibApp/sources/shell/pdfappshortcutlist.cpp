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

#include "pdfappshortcutlist.h"

#include "pdfappcommand.h"
#include "pdfappcommandavailability.h"
#include "pdfappcontext.h"
#include "pdfappdocumentpanel.h"
#include "pdfappdocumenttab.h"
#include "pdfappdocumentview.h"
#include "pdfappmainwindow.h"
#include "pdfapppagenotfound.h"
#include "pdfapptab.h"
#include "pdfapptoolkeys.h"
#include "pdfapptoolpresentation.h"
#include "pdfdocumenttoolcatalog.h"
#include "pdfdocumenttoolshell.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <map>

namespace pdf
{

/// Helper of the list of the shortcuts
class PDFAppShortcutListHelper
{
public:
    PDFAppShortcutListHelper() = delete;

    /// The groups of the commands in the order of the dialog
    enum GroupIndex
    {
        GroupDocument,
        GroupView,
        GroupPage,
        GroupAnnotations,
        GroupWindow,
        GroupOutline,
        GroupCount
    };

    struct Row
    {
        PDFAppShortcutItem item;
        int rank = 0;
    };

    static bool isArrow(Qt::Key key)
    {
        return key == Qt::Key_Left || key == Qt::Key_Right || key == Qt::Key_Up || key == Qt::Key_Down;
    }

    /// Return and Enter do the same everywhere: the dialog knows the key Enter
    static QKeySequence normalized(const QKeySequence& sequence)
    {
        std::array<QKeyCombination, 4> combinations = { QKeyCombination(Qt::Key(0)), QKeyCombination(Qt::Key(0)), QKeyCombination(Qt::Key(0)), QKeyCombination(Qt::Key(0)) };
        const int count = qMin(sequence.count(), int(combinations.size()));
        for (int i = 0; i < count; ++i)
        {
            const QKeyCombination combination = sequence[uint(i)];
            combinations[size_t(i)] = combination.key() == Qt::Key_Return ? QKeyCombination(combination.keyboardModifiers(), Qt::Key_Enter) : combination;
        }
        return QKeySequence(combinations[0], combinations[1], combinations[2], combinations[3]);
    }

    /// The names, by which the search finds a key: its cap, its portable name and the words of the keyboard
    static QStringList getNames(QKeyCombination combination, const QString& capText)
    {
        QStringList names = { capText.toLower() };
        const Qt::Key key = combination.key();
        if (key != Qt::Key(0) && key != Qt::Key_unknown)
        {
            names << QKeySequence(key).toString(QKeySequence::PortableText).toLower() << QKeySequence(key).toString(QKeySequence::NativeText).toLower();
        }
        switch (key)
        {
            case Qt::Key_Escape:
                names << QStringLiteral("escape");
                break;
            case Qt::Key_Enter:
                names << QStringLiteral("return");
                break;
            case Qt::Key_Delete:
                names << QStringLiteral("delete");
                break;
            case Qt::Key_Insert:
                names << QStringLiteral("insert");
                break;
            case Qt::Key_PageUp:
                names << QStringLiteral("page up") << QStringLiteral("pageup");
                break;
            case Qt::Key_PageDown:
                names << QStringLiteral("page down") << QStringLiteral("pagedown");
                break;
            case Qt::Key_Plus:
                names << QStringLiteral("plus");
                break;
            case Qt::Key_Minus:
                names << QStringLiteral("minus");
                break;
            case Qt::Key_Left:
            case Qt::Key_Right:
            case Qt::Key_Up:
            case Qt::Key_Down:
                names << QStringLiteral("arrows");
                break;
            default:
                break;
        }
        names.removeAll(QString());
        names.removeDuplicates();
        return names;
    }

    static QStringList getModifierNames(Qt::KeyboardModifier modifier)
    {
        switch (modifier)
        {
            case Qt::ControlModifier:
                return { QStringLiteral("ctrl"), QStringLiteral("control"), QStringLiteral("cmd"), QStringLiteral("command") };
            case Qt::AltModifier:
                return { QStringLiteral("alt"), QStringLiteral("option") };
            case Qt::ShiftModifier:
                return { QStringLiteral("shift") };
            case Qt::MetaModifier:
                return { QStringLiteral("meta"), QStringLiteral("win") };
            default:
                break;
        }
        return QStringList();
    }

    /// The caps of the modifiers in the order of PDFAppKeyCap::getKeyNames, which gives their texts of the platform
    static std::vector<PDFAppShortcutCap> getModifierCaps(Qt::KeyboardModifiers modifiers)
    {
        std::vector<PDFAppShortcutCap> caps;
#if defined(Q_OS_MACOS)
        constexpr std::array ORDER = { Qt::MetaModifier, Qt::AltModifier, Qt::ShiftModifier, Qt::ControlModifier };
#else
        constexpr std::array ORDER = { Qt::ControlModifier, Qt::AltModifier, Qt::ShiftModifier, Qt::MetaModifier };
#endif
        for (const Qt::KeyboardModifier modifier : ORDER)
        {
            if (!modifiers.testFlag(modifier))
            {
                continue;
            }

            // The name of the modifier is the first one of the combination with a key
            PDFAppShortcutCap cap;
            cap.text = PDFAppKeyCap::getKeyNames(QKeySequence(QKeyCombination(modifier, Qt::Key_A))).value(0);
            cap.names = QStringList(cap.text.toLower()) + getModifierNames(modifier);
            cap.names.removeDuplicates();
            caps.push_back(std::move(cap));
        }
        return caps;
    }

    static PDFAppShortcutCap getKeyCap(Qt::Key key)
    {
        PDFAppShortcutCap cap;
        cap.text = PDFAppKeyCap::getKeyNames(QKeySequence(QKeyCombination(Qt::NoModifier, key))).value(0);
        cap.names = getNames(QKeyCombination(Qt::NoModifier, key), cap.text);
        return cap;
    }

    static PDFAppShortcutKeys getKeys(const QKeySequence& sequence)
    {
        PDFAppShortcutKeys keys;
        for (int i = 0; i < sequence.count(); ++i)
        {
            const QKeyCombination combination = sequence[uint(i)];
            std::vector<PDFAppShortcutCap> stroke = getModifierCaps(combination.keyboardModifiers());
            stroke.push_back(getKeyCap(combination.key()));
            keys.strokes.push_back(std::move(stroke));
        }
        keys.text = sequence.toString(QKeySequence::NativeText);
        return keys;
    }

    /// Where a command of the registry stands
    static GroupIndex getGroup(const PDFAppCommand& command)
    {
        using C = PDFAppCommands;

        if (command.scope == PDFAppCommandScope::Canvas)
        {
            return GroupPage;
        }

        const QString& id = command.id;
        if (id == C::renderingIssues() || id == C::outlineNewItem())
        {
            return GroupDocument;
        }
        if (id == C::open() || id.startsWith(QLatin1String("window.")) || id.startsWith(QLatin1String("navigation.")) || id.startsWith(QLatin1String("help.")))
        {
            return GroupWindow;
        }
        if (id.startsWith(QLatin1String("view.")))
        {
            return GroupView;
        }
        if (id.startsWith(QLatin1String("annotate.")) || id.startsWith(QLatin1String("insert.")) || id.startsWith(QLatin1String("annotation.")))
        {
            return GroupAnnotations;
        }
        if (id.startsWith(QLatin1String("outline.")))
        {
            return GroupOutline;
        }
        return GroupDocument;
    }

    /// The commands of a group, whose order is not that of the registry (which registers the packages of the document
    /// one after another); the others follow in the order of the registry
    static const QStringList& getOrder()
    {
        using C = PDFAppCommands;
        static const QStringList order =
        {
            // Document
            C::save(), C::saveAs(), C::print(), C::properties(), C::undo(), C::redo(), C::find(), C::findNext(), C::findPrevious(),
            C::goToPage(), C::handTool(), C::addBookmark(), C::nextBookmark(), C::previousBookmark(), C::outlineNewItem(), C::renderingIssues(),
            // Page
            C::copy(), C::cut(), C::paste(), C::pasteInPlace(), C::deleteSelection(), C::annotationProperties(), C::selectAll(),
            C::firstPage(), C::lastPage(), C::nextPage(), C::previousPage(), C::nextLine(), C::previousLine(), C::fitPage(), C::fitWidth(), C::fitHeight(),
            // Window and navigation
            C::newTab(), C::closeTab(), C::nextTab(), C::previousTab(), C::reopenTab(), C::quit(), C::open(), C::back(), C::forward(), C::search(), C::help(), C::shortcuts()
        };
        return order;
    }

    static QString getGroupTitle(int group)
    {
        switch (group)
        {
            case GroupDocument:
                return PDFAppShortcutList::tr("Document");
            case GroupView:
                return PDFAppShortcutList::tr("View");
            case GroupPage:
                return PDFAppShortcutList::tr("Page");
            case GroupAnnotations:
                return PDFAppShortcutList::tr("Annotations");
            case GroupWindow:
                return PDFAppShortcutList::tr("Window and navigation");
            case GroupOutline:
                return PDFAppShortcutList::tr("Outline");
            default:
                break;
        }
        return QString();
    }

    /// A command of the tab: the state of the actions of the window without a state (Back, Forward) and the keys of a
    /// panel, which is not shown, belong to the dialog - the commands themselves stay enabled there
    static PDFAppCommandAvailability getAvailability(const PDFAppTab* tab, const PDFAppCommand& command)
    {
        using C = PDFAppCommands;

        if (command.scope == PDFAppCommandScope::Window)
        {
            if (command.id == C::back() && !tab->getHistory().canGoBack())
            {
                return PDFAppCommandAvailability::unavailable(PDFAppShortcutList::tr("No previous page in this tab"));
            }
            if (command.id == C::forward() && !tab->getHistory().canGoForward())
            {
                return PDFAppCommandAvailability::unavailable(PDFAppShortcutList::tr("No next page in this tab"));
            }
            const PDFAppMainWindow* window = command.id == C::reopenTab() ? qobject_cast<const PDFAppMainWindow*>(tab->window()) : nullptr;
            if (window && !window->hasClosedTab())
            {
                return PDFAppCommandAvailability::unavailable(PDFAppShortcutList::tr("No tab has been closed"));
            }
            return PDFAppCommandAvailability::available();
        }

        const PDFAppCommandAvailability availability = tab->getCommandAvailability(command.id);
        if (command.scope == PDFAppCommandScope::Panel && !availability.isNeverHere())
        {
            const PDFAppDocumentTab* documentTab = qobject_cast<const PDFAppDocumentTab*>(tab);
            const PDFAppDocumentView* view = documentTab ? documentTab->getView() : nullptr;
            if (!view || !view->isSidebarVisible() || view->getCurrentPanelId() != PDFAppDocumentPanelIds::outline())
            {
                return PDFAppCommandAvailability::unavailable(PDFAppShortcutList::tr("Open the Outline panel first"));
            }
        }
        return availability;
    }

    /// The note of a group and the reason, which its rows have in common: it stands once, in the note
    static void finishGroup(PDFAppShortcutGroup& group)
    {
        const QString reason = group.items.empty() ? QString() : group.items.front().reason;
        for (const PDFAppShortcutItem& item : group.items)
        {
            if (item.isAvailable || item.reason != reason)
            {
                return;
            }
        }

        if (!reason.isEmpty())
        {
            group.note = reason;
            for (PDFAppShortcutItem& item : group.items)
            {
                item.isReasonInNote = true;
            }
        }
    }

    /// The group of fixed keys as a group of the list; its sequences are added to \p takenSequences, unless they work
    /// only in a part of the tool
    static PDFAppShortcutGroup createGroup(const PDFAppToolKeyGroup& keyGroup, QList<QKeySequence>& takenSequences)
    {
        PDFAppShortcutGroup group;
        group.title = keyGroup.title;
        group.note = keyGroup.note;
        for (const PDFAppToolKey& key : keyGroup.keys)
        {
            PDFAppShortcutItem item;
            item.title = key.title;
            item.sequences = key.sequences;
            item.keys = PDFAppShortcutKeys::create(key.sequences);
            item.isAvailable = key.isAvailable;
            item.reason = key.reason;
            group.items.push_back(std::move(item));
            if (keyGroup.place != PDFAppToolKeyGroup::Place::Part)
            {
                takenSequences << key.sequences;
            }
        }
        finishGroup(group);
        return group;
    }

    static std::vector<PDFAppShortcutGroup> filterGroups(const std::vector<PDFAppShortcutGroup>& groups, const PDFAppShortcutMatcher& matcher)
    {
        std::vector<PDFAppShortcutGroup> result;
        for (const PDFAppShortcutGroup& group : groups)
        {
            PDFAppShortcutGroup filteredGroup;
            filteredGroup.title = group.title;
            filteredGroup.note = group.note;
            for (const PDFAppShortcutItem& item : group.items)
            {
                if (item.matches(matcher))
                {
                    filteredGroup.items.push_back(item);
                }
            }
            if (!filteredGroup.items.empty())
            {
                result.push_back(std::move(filteredGroup));
            }
        }
        return result;
    }
};

std::vector<PDFAppShortcutKeys> PDFAppShortcutKeys::create(const QList<QKeySequence>& sequences)
{
    using Helper = PDFAppShortcutListHelper;

    // The arrows of the single combinations by their modifiers
    std::map<int, QList<Qt::Key>> arrows;
    QList<QKeySequence> normalizedSequences;
    for (const QKeySequence& sequence : sequences)
    {
        const QKeySequence normalizedSequence = Helper::normalized(sequence);
        if (normalizedSequence.isEmpty() || normalizedSequences.contains(normalizedSequence))
        {
            continue;
        }
        normalizedSequences << normalizedSequence;
        if (normalizedSequence.count() == 1 && Helper::isArrow(normalizedSequence[0].key()))
        {
            arrows[normalizedSequence[0].keyboardModifiers().toInt()] << normalizedSequence[0].key();
        }
    }

    std::vector<PDFAppShortcutKeys> result;
    for (const QKeySequence& sequence : normalizedSequences)
    {
        if (sequence.count() != 1 || !Helper::isArrow(sequence[0].key()))
        {
            result.push_back(Helper::getKeys(sequence));
            continue;
        }

        // The first arrow writes all of its modifiers, the others are in it
        auto it = arrows.find(sequence[0].keyboardModifiers().toInt());
        if (it == arrows.end())
        {
            continue;
        }

        const QList<Qt::Key> arrowKeys = it->second;
        arrows.erase(it);
        if (arrowKeys.size() == 1)
        {
            result.push_back(Helper::getKeys(sequence));
            continue;
        }

        PDFAppShortcutKeys keys;
        std::vector<PDFAppShortcutCap> stroke = Helper::getModifierCaps(sequence[0].keyboardModifiers());
        QStringList texts;
        PDFAppShortcutCap allArrows;
        allArrows.text = tr("Arrows");
        allArrows.names << allArrows.text.toLower();
        for (const Qt::Key key : arrowKeys)
        {
            PDFAppShortcutCap cap = Helper::getKeyCap(key);
            allArrows.names << cap.names;
            texts << QKeySequence(QKeyCombination(sequence[0].keyboardModifiers(), key)).toString(QKeySequence::NativeText);
            if (arrowKeys.size() < 4)
            {
                stroke.push_back(std::move(cap));
            }
        }
        if (arrowKeys.size() == 4)
        {
            // The text of the modifiers is what stands before the name of the arrow
            const QString arrowText = QKeySequence(arrowKeys.front()).toString(QKeySequence::NativeText);
            const QString firstText = texts.front();
            keys.text = firstText.endsWith(arrowText) ? firstText.left(firstText.size() - arrowText.size()) + allArrows.text : allArrows.text;
            allArrows.names.removeDuplicates();
            stroke.push_back(std::move(allArrows));
        }
        else
        {
            keys.text = texts.front();
            for (int i = 1; i < texts.size(); ++i)
            {
                keys.text = tr("%1 or %2", "two shortcuts of one action").arg(keys.text, texts[i]);
            }
        }
        keys.strokes.push_back(std::move(stroke));
        result.push_back(std::move(keys));
    }
    return result;
}

QString PDFAppShortcutKeys::getText(const std::vector<PDFAppShortcutKeys>& keys)
{
    QString text;
    for (const PDFAppShortcutKeys& key : keys)
    {
        text = text.isEmpty() ? key.text : tr("%1 or %2", "two shortcuts of one action").arg(text, key.text);
    }
    return text;
}

PDFAppShortcutMatcher::PDFAppShortcutMatcher(const QString& text) :
    m_text(text.simplified())
{
    if (m_text.isEmpty())
    {
        return;
    }

    if (m_text.contains(QLatin1Char('+')))
    {
        // "Ctrl++" and "+" name the key plus, "Ctrl+" is a combination being typed
        const QStringList parts = m_text.toLower().split(QLatin1Char('+'));
        for (const QString& part : parts)
        {
            const QString key = part.trimmed();
            if (!key.isEmpty())
            {
                m_keys << key;
            }
        }
        if (parts.size() >= 2 && parts.back().trimmed().isEmpty() && parts[parts.size() - 2].trimmed().isEmpty())
        {
            m_keys << QStringLiteral("+");
        }
        return;
    }

    // "Ctrl S": a modifier and further words
    const QStringList words = m_text.toLower().split(QLatin1Char(' '));
    bool isModifierFirst = false;
    for (const PDFAppShortcutCap& cap : PDFAppShortcutListHelper::getModifierCaps(Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier | Qt::MetaModifier))
    {
        isModifierFirst = isModifierFirst || cap.names.contains(words.front());
    }
    m_keys = isModifierFirst ? words : QStringList(m_text.toLower());
}

bool PDFAppShortcutMatcher::matchesText(const QString& text) const
{
    return m_text.isEmpty() || text.contains(m_text, Qt::CaseInsensitive);
}

bool PDFAppShortcutMatcher::isKeyMatched(const PDFAppShortcutCap& cap, const QString& key)
{
    if (cap.names.contains(key))
    {
        return true;
    }

    // A word being typed ("sh" of Shift, "pg" of PgUp), never a letter or a function key ("F1" is not F11)
    if (key.size() < 2)
    {
        return false;
    }
    for (const QChar character : key)
    {
        if (!character.isLetter())
        {
            return false;
        }
    }
    for (const QString& name : cap.names)
    {
        if (name.startsWith(key))
        {
            return true;
        }
    }
    return false;
}

bool PDFAppShortcutMatcher::matchesCap(const PDFAppShortcutCap& cap) const
{
    for (const QString& key : m_keys)
    {
        if (isKeyMatched(cap, key))
        {
            return true;
        }
    }
    return false;
}

bool PDFAppShortcutMatcher::matchesStroke(const std::vector<PDFAppShortcutCap>& stroke) const
{
    for (const QString& key : m_keys)
    {
        bool isFound = false;
        for (const PDFAppShortcutCap& cap : stroke)
        {
            isFound = isFound || isKeyMatched(cap, key);
        }
        if (!isFound)
        {
            return false;
        }
    }
    return !m_keys.isEmpty();
}

bool PDFAppShortcutMatcher::matchesKeys(const PDFAppShortcutKeys& keys) const
{
    for (const std::vector<PDFAppShortcutCap>& stroke : keys.strokes)
    {
        if (matchesStroke(stroke))
        {
            return true;
        }
    }
    return false;
}

bool PDFAppShortcutMatcher::matches(const QStringList& texts, const QList<QKeySequence>& sequences) const
{
    if (isEmpty())
    {
        return true;
    }
    for (const QString& text : texts)
    {
        if (matchesText(text))
        {
            return true;
        }
    }
    for (const PDFAppShortcutKeys& keys : PDFAppShortcutKeys::create(sequences))
    {
        if (matchesKeys(keys))
        {
            return true;
        }
    }
    return false;
}

QString PDFAppShortcutItem::getChangedText() const
{
    if (!isChanged)
    {
        return QString();
    }
    return defaultText.isEmpty() ? tr("Changed by you. It has no default shortcut.") : tr("Changed by you. Default: %1").arg(defaultText);
}

QString PDFAppShortcutItem::getAccessibleName() const
{
    const QString keysText = PDFAppShortcutKeys::getText(keys);
    QString name = isAvailable ? tr("%1, %2", "action, its keys").arg(title, keysText) : tr("%1, %2, unavailable: %3", "action, its keys, the reason").arg(title, keysText, reason);
    if (isChanged)
    {
        name = tr("%1. %2", "action with its keys, changed by the user").arg(name, getChangedText());
    }
    return name;
}

bool PDFAppShortcutItem::matches(const PDFAppShortcutMatcher& matcher) const
{
    if (matcher.isEmpty() || matcher.matchesText(title))
    {
        return true;
    }
    for (const QString& text : searchTexts)
    {
        if (matcher.matchesText(text))
        {
            return true;
        }
    }
    for (const PDFAppShortcutKeys& key : keys)
    {
        if (matcher.matchesKeys(key))
        {
            return true;
        }
    }
    return false;
}

PDFAppShortcutList PDFAppShortcutList::create(const PDFAppTab* tab)
{
    using Helper = PDFAppShortcutListHelper;

    PDFAppShortcutList list;
    list.title = tr("Document");
    if (!tab)
    {
        return list;
    }

    // The fixed keys of the open tool first; those working everywhere in it and on its canvas win over the commands
    QList<QKeySequence> toolSequences;
    const PDFDocumentToolShell* toolShell = tab->getToolShell();
    if (toolShell)
    {
        const std::vector<PDFAppToolKeyGroup> keyGroups = toolShell->getKeyGroups();
        if (!keyGroups.empty())
        {
            list.isTool = true;
            if (const PDFDocumentToolCatalogEntry* entry = toolShell->getCatalogEntry())
            {
                list.title = entry->getTitle();
                list.toolIconName = entry->getIconName();
                list.toolHue = PDFAppToolPresentation::getHue(entry->getHue());
            }
        }
        for (const PDFAppToolKeyGroup& keyGroup : keyGroups)
        {
            if (!keyGroup.isEmpty())
            {
                list.toolGroups.push_back(Helper::createGroup(keyGroup, toolSequences));
            }
        }
    }

    // The keys the page of the document takes now (a selected annotation): they win over the commands too
    std::vector<PDFAppShortcutGroup> canvasGroups;
    for (const PDFAppToolKeyGroup& keyGroup : tab->getCanvasKeyGroups())
    {
        canvasGroups.push_back(Helper::createGroup(keyGroup, toolSequences));
    }

    const PDFAppContext* context = tab->getContext();
    const PDFAppCommandRegistry* registry = context ? context->getCommandRegistry() : nullptr;
    if (!registry)
    {
        return list;
    }

    const PDFAppCommandRegistry::UserShortcuts userShortcuts = context->getDatabase() ? context->getShortcuts().getShortcuts() : PDFAppCommandRegistry::UserShortcuts();
    const std::map<QString, QList<QKeySequence>> activeShortcuts = registry->getActiveShortcuts(userShortcuts);

    std::array<std::vector<Helper::Row>, Helper::GroupCount> rows;
    int registryIndex = int(Helper::getOrder().size());
    for (const PDFAppCommand* command : registry->getCommands())
    {
        ++registryIndex;
        const auto it = activeShortcuts.find(command->id);
        if (it == activeShortcuts.end())
        {
            continue;
        }

        QList<QKeySequence> sequences;
        for (const QKeySequence& sequence : it->second)
        {
            bool isTakenByTool = false;
            for (const QKeySequence& toolSequence : toolSequences)
            {
                isTakenByTool = isTakenByTool || PDFAppCommandRegistry::isConflict(toolSequence, sequence);
            }
            if (!isTakenByTool)
            {
                sequences << sequence;
            }
        }
        PDFAppCommandAvailability availability = sequences.isEmpty() ? PDFAppCommandAvailability::neverHere() : Helper::getAvailability(tab, *command);
        if (availability.isNeverHere())
        {
            continue;
        }

        // The command could run, but its key writes a character now (typing in a text of Edit Content)
        const QString keyReason = availability.isAvailable() && toolShell ? toolShell->getCommandKeyReason(command->id, sequences.front()) : QString();
        if (!keyReason.isEmpty())
        {
            availability = PDFAppCommandAvailability::unavailable(keyReason);
        }

        const QList<QKeySequence> defaultShortcuts = registry->getShortcuts(command->id, PDFAppCommandRegistry::UserShortcuts());
        Helper::Row row;
        row.item.commandId = command->id;
        row.item.title = command->getTitle();
        row.item.searchTexts = QStringList(QString::fromUtf8(command->title));
        row.item.sequences = sequences;
        row.item.keys = PDFAppShortcutKeys::create(sequences);
        row.item.isChanged = registry->getShortcuts(command->id, userShortcuts) != defaultShortcuts;
        if (row.item.isChanged)
        {
            row.item.defaultText = PDFAppShortcutKeys::getText(PDFAppShortcutKeys::create(defaultShortcuts));
        }
        row.item.isAvailable = availability.isAvailable();
        row.item.reason = availability.getReason();
        const qsizetype order = Helper::getOrder().indexOf(command->id);
        row.rank = order >= 0 ? int(order) : registryIndex;
        rows[size_t(Helper::getGroup(*command))].push_back(std::move(row));
    }

    for (int i = 0; i < Helper::GroupCount; ++i)
    {
        if (i == Helper::GroupPage + 1)
        {
            std::ranges::move(canvasGroups, std::back_inserter(list.groups));
        }
        std::vector<Helper::Row>& groupRows = rows[size_t(i)];
        if (groupRows.empty())
        {
            continue;
        }

        std::ranges::stable_sort(groupRows, std::less<>(), &Helper::Row::rank);
        PDFAppShortcutGroup group;
        group.title = Helper::getGroupTitle(i);
        if (i == Helper::GroupPage)
        {
            group.note = tr("Click the page first");
        }
        for (Helper::Row& row : groupRows)
        {
            group.items.push_back(std::move(row.item));
        }
        if (i == Helper::GroupOutline)
        {
            // F2 works only in its panel, the other keys while the panel is shown
            group.note = tr("For the item selected in the Outline panel");
        }
        Helper::finishGroup(group);
        list.groups.push_back(std::move(group));
    }
    return list;
}

PDFAppShortcutList PDFAppShortcutList::filtered(const PDFAppShortcutMatcher& matcher) const
{
    PDFAppShortcutList list;
    list.title = title;
    list.isTool = isTool;
    list.toolIconName = toolIconName;
    list.toolHue = toolHue;
    list.toolGroups = PDFAppShortcutListHelper::filterGroups(toolGroups, matcher);
    list.groups = PDFAppShortcutListHelper::filterGroups(groups, matcher);
    return list;
}

int PDFAppShortcutList::getCount() const
{
    size_t count = 0;
    for (const std::vector<PDFAppShortcutGroup>* part : { &toolGroups, &groups })
    {
        for (const PDFAppShortcutGroup& group : *part)
        {
            count += group.items.size();
        }
    }
    return int(count);
}

bool PDFAppShortcutList::hasChangedShortcut() const
{
    for (const PDFAppShortcutGroup& group : groups)
    {
        for (const PDFAppShortcutItem& item : group.items)
        {
            if (item.isChanged)
            {
                return true;
            }
        }
    }
    return false;
}

}   // namespace pdf
