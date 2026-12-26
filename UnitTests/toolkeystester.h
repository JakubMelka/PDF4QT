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

#ifndef TOOLKEYSTESTER_H
#define TOOLKEYSTESTER_H

#include "pdfappshortcutlist.h"
#include "pdfapptoolkeys.h"

#include <QtTest>
#include <QApplication>
#include <QKeySequence>
#include <QString>
#include <QStringList>
#include <QWidget>

#include <functional>
#include <map>
#include <utility>
#include <vector>

namespace pdftest
{

/// The keys of a tool in the dialog Keyboard shortcuts against the real tool: "each listed key does what its title says".
/// The test gives a check for every title of the list; the check prepares the tool, sends the key to the widget the user
/// has in the focus and verifies the effect by QCOMPARE / QVERIFY:
///
///     std::map<QString, pdftest::ToolKeysTester::Check> checks;
///     checks[QStringLiteral("Move the line")] = [&](const QKeySequence& sequence) { ... };
///     const QString error = pdftest::ToolKeysTester::run(shell->getKeyGroups(), checks);
///     QVERIFY2(error.isEmpty(), qPrintable(error));
///
/// A key without a check and a check without a key are errors, so a new key cannot be listed without its test.
class ToolKeysTester
{
public:
    ToolKeysTester() = delete;

    using Check = std::function<void(const QKeySequence&)>;

    /// The rows of the group with the title: "Move the line | Left or Right", of a gray key with its reason
    /// "Cut the pages | Ctrl+X | Select a page first"; a message in place of a missing group
    static inline QStringList getRows(const std::vector<pdf::PDFAppToolKeyGroup>& groups, const QString& groupTitle)
    {
        for (const pdf::PDFAppToolKeyGroup& group : groups)
        {
            if (group.title != groupTitle)
            {
                continue;
            }
            QStringList rows;
            for (const pdf::PDFAppToolKey& key : group.keys)
            {
                QStringList parts = { key.title, pdf::PDFAppShortcutKeys::getText(pdf::PDFAppShortcutKeys::create(key.sequences)) };
                if (!key.isAvailable)
                {
                    parts << key.reason;
                }
                rows << parts.join(QStringLiteral(" | "));
            }
            return rows;
        }
        return QStringList(QStringLiteral("no group ") + groupTitle);
    }

    static inline QStringList getGroupTitles(const std::vector<pdf::PDFAppToolKeyGroup>& groups)
    {
        QStringList titles;
        for (const pdf::PDFAppToolKeyGroup& group : groups)
        {
            titles << group.title;
        }
        return titles;
    }

    /// The keys of the tool itself: without Ctrl+Enter and Close the tool / Stop, which the shell adds to every tool
    /// (PDFDocumentToolShell::getKeyGroups; UnitTestsAppShortcuts compressKeys sends them)
    static inline std::vector<pdf::PDFAppToolKeyGroup> withoutShellKeys(std::vector<pdf::PDFAppToolKeyGroup> groups)
    {
        for (pdf::PDFAppToolKeyGroup& group : groups)
        {
            std::erase_if(group.keys, [&group](const pdf::PDFAppToolKey& key)
            {
                const bool isEscape = key.sequences.contains(QKeySequence(Qt::Key_Escape)) && QStringList({ "Close the tool", "One step back", "Stop" }).contains(key.title);
                return group.isToolGroup() && (isEscape || key.sequences.contains(QKeySequence(Qt::CTRL | Qt::Key_Return)));
            });
        }
        return groups;
    }

    /// The widget gets the keyboard in the active window; the offscreen platform activates no window by itself
    static inline bool focus(QWidget* widget)
    {
        widget->window()->activateWindow();
        widget->setFocus(Qt::OtherFocusReason);
        return QTest::qWaitFor([widget]() { return QApplication::focusWidget() == widget; });
    }

    /// Sends the key to the widget with the shortcuts of the window, as a key of the user
    static inline void press(QWidget* widget, const QKeySequence& sequence)
    {
        QTest::keyClick(widget, sequence[0].key(), sequence[0].keyboardModifiers());
    }

    /// \param groups The list of the tool (PDFDocumentToolShell::getKeyGroups, in the state in which the keys work)
    /// \param checks Title of the key -> its check, called for each of its sequences
    /// \param lastTitles These keys come last in this order (the confirm button, Close the tool)
    /// \param skippedGroups Groups tested elsewhere (say where in a comment)
    /// \returns what went wrong, empty = every key does what it says
    static inline QString run(const std::vector<pdf::PDFAppToolKeyGroup>& groups, const std::map<QString, Check>& checks,
                              const QStringList& lastTitles = QStringList(), const QStringList& skippedGroups = QStringList())
    {
        std::vector<std::pair<QString, QKeySequence>> keys;
        std::map<QString, std::vector<std::pair<QString, QKeySequence>>> lastKeys;
        QStringList titles;
        for (const pdf::PDFAppToolKeyGroup& group : groups)
        {
            if (skippedGroups.contains(group.title))
            {
                continue;
            }
            for (const pdf::PDFAppToolKey& key : group.keys)
            {
                titles << key.title;
                for (const QKeySequence& sequence : key.sequences)
                {
                    (lastTitles.contains(key.title) ? lastKeys[key.title] : keys).emplace_back(key.title, sequence);
                }
            }
        }
        for (const QString& title : titles)
        {
            if (checks.count(title) == 0)
            {
                return QStringLiteral("no check of the listed key \"%1\"").arg(title);
            }
        }
        for (const auto& [title, check] : checks)
        {
            if (!titles.contains(title))
            {
                return QStringLiteral("the key \"%1\" is not listed").arg(title);
            }
        }

        for (const QString& title : lastTitles)
        {
            keys.insert(keys.end(), lastKeys[title].begin(), lastKeys[title].end());
        }
        for (const auto& [title, sequence] : keys)
        {
            checks.at(title)(sequence);
            if (QTest::currentTestFailed())
            {
                return QStringLiteral("%1 | %2").arg(title, sequence.toString(QKeySequence::PortableText));
            }
        }
        return QString();
    }
};

}   // namespace pdftest

#endif // TOOLKEYSTESTER_H
