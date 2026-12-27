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

#ifndef EDITCONTENTKEYCHECK_H
#define EDITCONTENTKEYCHECK_H

#include "pdfappeditcontentregistry.h"

#include <QKeySequence>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <map>
#include <utility>
#include <vector>

namespace pdftest
{

/// The rules of the keys of Edit Content (PDFAppEditContentKeyTable::getRows). Empty = valid
class EditContentKeyCheck
{
public:
    EditContentKeyCheck() = delete;

    /// Unmodified keys of the canvas, which the view and the active tool handle themselves and no
    /// entry may take (P of Preview is an action; the arrows, Enter,
    /// Delete, Backspace, Tab belong to the tools)
    static std::vector<QKeySequence> getReservedCanvasKeys()
    {
        return { QKeySequence(Qt::Key_Left), QKeySequence(Qt::Key_Right), QKeySequence(Qt::Key_Up), QKeySequence(Qt::Key_Down),
                 QKeySequence(Qt::SHIFT | Qt::Key_Left), QKeySequence(Qt::SHIFT | Qt::Key_Right), QKeySequence(Qt::SHIFT | Qt::Key_Up), QKeySequence(Qt::SHIFT | Qt::Key_Down),
                 QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter), QKeySequence(Qt::Key_Delete), QKeySequence(Qt::Key_Backspace),
                 QKeySequence(Qt::Key_Tab), QKeySequence(Qt::SHIFT | Qt::Key_Tab), QKeySequence(Qt::Key_Backtab), QKeySequence(Qt::SHIFT | Qt::Key_Backtab),
                 QKeySequence(Qt::Key_Escape), QKeySequence(Qt::Key_Space) };
    }

    /// Shortcuts, which the shell handles while the tool is open, and no entry may take: Esc,
    /// Ctrl+Return and Ctrl+Enter (PDFDocumentToolShell)
    static std::vector<QKeySequence> getShellKeys()
    {
        // PDFDocumentToolShell::enter: toolEscape, toolConfirm, toolConfirmKeypad
        return { QKeySequence(Qt::Key_Escape), QKeySequence(Qt::CTRL | Qt::Key_Return), QKeySequence(Qt::CTRL | Qt::Key_Enter) };
    }

    /// The problems of the rows: an empty key, a key of more than one combination, a key used
    /// twice in one scope, a key of the scope Canvas with a modifier other than Shift or a
    /// reserved canvas key, a key of the scope Tool without Ctrl or Alt (except the function
    /// keys), a key of getShellKeys or of \p applicationShortcuts (the default shortcuts of the
    /// commands of the application, which act in the whole window: pdf::PDFAppCommandRegistry).
    /// Empty = the table is valid. The texts are for a test log (English, not translated).
    static QStringList check(const std::vector<pdf::PDFAppEditContentKeyRow>& rows, const std::vector<QKeySequence>& applicationShortcuts)
    {
        QStringList problems;
        const std::vector<QKeySequence> reservedCanvasKeys = getReservedCanvasKeys();
        const std::vector<QKeySequence> shellKeys = getShellKeys();

        for (size_t i = 0; i < rows.size(); ++i)
        {
            const pdf::PDFAppEditContentKeyRow& row = rows[i];
            const QString name = row.toolId.isEmpty() ? QStringLiteral("action '%1'").arg(row.actionId) : QStringLiteral("tool '%1'").arg(row.toolId);
            const QString keyText = getKeyText(row.sequence);

            if (row.sequence.isEmpty())
            {
                problems << QStringLiteral("%1 has an empty key").arg(name);
                continue;
            }
            if (row.sequence.count() != 1)
            {
                problems << QStringLiteral("%1: the key '%2' is a chord of more combinations").arg(name, keyText);
                continue;
            }

            const QKeyCombination combination = row.sequence[0];
            const Qt::KeyboardModifiers modifiers = combination.keyboardModifiers();
            const Qt::Key key = combination.key();
            if (row.scope == pdf::PDFAppEditContentKeyScope::Canvas)
            {
                if (modifiers & ~Qt::KeyboardModifiers(Qt::ShiftModifier))
                {
                    problems << QStringLiteral("%1: the canvas key '%2' has a modifier other than Shift").arg(name, keyText);
                }
                if (containsKey(reservedCanvasKeys, row.sequence))
                {
                    problems << QStringLiteral("%1: the canvas key '%2' belongs to the tools of the canvas").arg(name, keyText);
                }
            }
            else
            {
                const bool isFunctionKey = key >= Qt::Key_F1 && key <= Qt::Key_F35;
                if (!isFunctionKey && !(modifiers & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)))
                {
                    problems << QStringLiteral("%1: the shortcut '%2' of the whole tool has neither Ctrl nor Alt").arg(name, keyText);
                }
            }

            if (containsKey(shellKeys, row.sequence))
            {
                problems << QStringLiteral("%1: the key '%2' is a key of the tool shell").arg(name, keyText);
            }
            if (containsKey(applicationShortcuts, row.sequence))
            {
                problems << QStringLiteral("%1: the key '%2' is a shortcut of a command of the application").arg(name, keyText);
            }

            for (size_t j = 0; j < i; ++j)
            {
                if (rows[j].scope == row.scope && rows[j].sequence == row.sequence)
                {
                    problems << QStringLiteral("%1: the key '%2' is used twice in the scope %3").arg(name, keyText, getScopeText(row.scope));
                    break;
                }
            }
        }

        return problems;
    }

    /// The problems of the application commands answered by the action entries of the registry
    /// (pdf::PDFAppEditContentActionEntry::getApplicationCommandIds): a command, which is not in
    /// \p commandShortcuts (the shortcuts of every command of the application, of every scope:
    /// pdf::PDFAppCommandRegistry, the default and the alternate ones), a command answered by two entries,
    /// a command of the shell (edit.undo, edit.redo, file.save, file.saveAs), and a key of an entry
    /// (of either scope), which is a shortcut of a command the entry answers. Empty = valid. English
    /// texts for a test log.
    static QStringList checkApplicationCommands(const pdf::PDFAppEditContentRegistry& registry, const std::map<QString, std::vector<QKeySequence>>& commandShortcuts)
    {
        QStringList problems;
        const QStringList shellCommandIds = pdf::PDFAppEditContentKeyTable::getShellCommandIds();
        std::map<QString, QString> owners;     // command -> the first action, which answers it

        for (const pdf::PDFAppEditContentActionEntry* action : registry.getActions())
        {
            const QString actionId = action->getId();
            const std::vector<pdf::PDFAppEditContentActionEntry::Key> keys = action->getKeys();
            for (const QString& commandId : action->getApplicationCommandIds())
            {
                const auto shortcuts = commandShortcuts.find(commandId);
                if (shortcuts == commandShortcuts.cend())
                {
                    problems << QStringLiteral("action '%1' answers the command '%2', which the application does not have").arg(actionId, commandId);
                    continue;
                }
                if (shellCommandIds.contains(commandId))
                {
                    problems << QStringLiteral("action '%1' answers the command '%2', which the shell of the tool answers").arg(actionId, commandId);
                }

                const auto [owner, isFirst] = owners.emplace(commandId, actionId);
                if (!isFirst)
                {
                    problems << QStringLiteral("action '%1' answers the command '%2', which the action '%3' answers already").arg(actionId, commandId, owner->second);
                }

                // The key of the command comes from the application (Window / Document) or from the view of the tool
                // (Canvas): the entry never takes it as a key of its own
                for (const pdf::PDFAppEditContentActionEntry::Key& key : keys)
                {
                    if (containsKey(shortcuts->second, key.sequence))
                    {
                        problems << QStringLiteral("action '%1' takes the key '%2' of the command '%3', which it answers").arg(actionId, getKeyText(key.sequence), commandId);
                    }
                }
            }
        }

        return problems;
    }

    /// The canvas keys of the registry (the keys of the tool entries and the keys of the scope
    /// Canvas of the action entries), which equal a shortcut of the scope Canvas of a command of
    /// the application, which an action entry of the registry answers (R6-6): on the canvas of
    /// the tool the key of the registry wins (the view asks the keys of the tool entries and the
    /// canvas keys of the registry before the Canvas-scope commands of the application), so the
    /// command is reachable there only by the menu, the status bar and MCP. Every such key is
    /// reported; a test accepts only the ones the plan decided (P = Preview over view.fitPage).
    /// \p canvasCommandShortcuts are the shortcuts of the commands of
    /// the scope Canvas (default and alternate ones, pdf::PDFAppCommandRegistry); a command no entry
    /// answers is no conflict (its key never reaches the tool canvas). English texts for a test log.
    static QStringList checkCanvasKeys(const pdf::PDFAppEditContentRegistry& registry, const std::map<QString, std::vector<QKeySequence>>& canvasCommandShortcuts)
    {
        QStringList problems;
        for (const pdf::PDFAppEditContentKeyRow& row : pdf::PDFAppEditContentKeyTable::getRows(registry))
        {
            if (row.scope != pdf::PDFAppEditContentKeyScope::Canvas || row.sequence.isEmpty())
            {
                continue;
            }

            const QString name = row.toolId.isEmpty() ? QStringLiteral("action '%1'").arg(row.actionId) : QStringLiteral("tool '%1'").arg(row.toolId);
            for (const auto& [commandId, shortcuts] : canvasCommandShortcuts)
            {
                const pdf::PDFAppEditContentActionEntry* owner = registry.findActionByApplicationCommand(commandId);
                if (owner && containsKey(shortcuts, row.sequence))
                {
                    problems << QStringLiteral("%1: the canvas key '%2' is the Canvas shortcut of the command '%3', which the action '%4' answers")
                                    .arg(name, getKeyText(row.sequence), commandId, owner->getId());
                }
            }
        }
        return problems;
    }

private:
    /// The text of a key for a log
    static QString getKeyText(const QKeySequence& sequence)
    {
        return sequence.toString(QKeySequence::PortableText);
    }

    static QString getScopeText(pdf::PDFAppEditContentKeyScope scope)
    {
        return scope == pdf::PDFAppEditContentKeyScope::Canvas ? QStringLiteral("Canvas") : QStringLiteral("Tool");
    }

    static bool containsKey(const std::vector<QKeySequence>& keys, const QKeySequence& key)
    {
        return std::find(keys.cbegin(), keys.cend(), key) != keys.cend();
    }
};

}   // namespace pdftest

#endif // EDITCONTENTKEYCHECK_H
