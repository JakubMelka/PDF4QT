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

#ifndef PDFAPPSHORTCUTLIST_H
#define PDFAPPSHORTCUTLIST_H

#include "pdfaccenthue.h"
#include "pdfappglobal.h"

#include <QCoreApplication>
#include <QKeySequence>
#include <QList>
#include <QString>
#include <QStringList>

#include <vector>

namespace pdf
{

class PDFAppTab;

/// A key cap of a shortcut ("Ctrl", "S", "←") with the names, by which the search finds it. A value.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppShortcutCap
{
public:
    QString text;           ///< The text of the cap
    QStringList names;      ///< Lowercase names of the key ("pgup", "page up", "pageup")

    bool operator==(const PDFAppShortcutCap&) const = default;
};

/// One way to press a shortcut: the caps of its combination. A shortcut of more combinations (Ctrl+K, Ctrl+D recorded in
/// Settings) has more strokes. Arrows with the same modifiers are one way ("Shift ← →", all four "Arrows"). A value.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppShortcutKeys
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppShortcutKeys)

public:
    std::vector<std::vector<PDFAppShortcutCap>> strokes;

    /// "Ctrl+Shift+S", "Shift+Left or Shift+Right", "Arrows" - for assistive technologies and tooltips
    QString text;

    /// The ways of the sequences: the arrows with the same modifiers together, Return and Enter are one key (Enter)
    static std::vector<PDFAppShortcutKeys> create(const QList<QKeySequence>& sequences);

    /// The texts of the ways joined by "or" ("F2 or Alt+Enter")
    static QString getText(const std::vector<PDFAppShortcutKeys>& keys);

    bool operator==(const PDFAppShortcutKeys&) const = default;
};

/// The search in the actions and their keys (the dialog Keyboard shortcuts and the filter of Settings › Shortcuts):
/// a text in the title of the action, or whole keys - "Ctrl+S" finds what has Ctrl and S (Save, Save as…), not every
/// text with these letters. The order of the keys, the case and spaces do not matter; "Ctrl S" is the same as
/// "Ctrl+S". A word being typed after "+" finds the keys it begins ("Ctrl+Sh"); a single letter is always a whole key.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppShortcutMatcher
{
public:
    explicit PDFAppShortcutMatcher(const QString& text);

    /// Everything matches
    bool isEmpty() const { return m_text.isEmpty(); }

    /// The searched text is in the title of an action
    bool matchesText(const QString& text) const;

    /// All searched keys are in one combination of the shortcut
    bool matchesKeys(const PDFAppShortcutKeys& keys) const;
    bool matchesStroke(const std::vector<PDFAppShortcutCap>& stroke) const;

    /// The cap is one of the searched keys (it is highlighted in a stroke that matches)
    bool matchesCap(const PDFAppShortcutCap& cap) const;

    /// One of the texts or of the shortcuts matches (an empty search: always)
    bool matches(const QStringList& texts, const QList<QKeySequence>& sequences) const;

private:
    static bool isKeyMatched(const PDFAppShortcutCap& cap, const QString& key);

    QString m_text;
    QStringList m_keys;     ///< Lowercase names of the searched keys, empty = the text names no keys
};

/// A row of the list: an action and its keys. A value.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppShortcutItem
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppShortcutItem)

public:
    QString commandId;                      ///< Empty for a fixed key of a tool
    QString title;                          ///< Translated title of the action
    QStringList searchTexts;                ///< Further texts of the search (the English title)
    QList<QKeySequence> sequences;          ///< The keys, which really run the action
    std::vector<PDFAppShortcutKeys> keys;   ///< The same for the caps
    bool isChanged = false;                 ///< The user has changed the shortcut in Settings
    QString defaultText;                    ///< The default shortcut of a changed one, empty = it had none
    bool isAvailable = true;                ///< False = the row is gray
    QString reason;                         ///< Why the action cannot run now
    bool isReasonInNote = false;            ///< The reason stands once, in the note of the group

    /// "Changed by you. Default: F11", empty for an unchanged shortcut
    QString getChangedText() const;

    /// "Copy, Ctrl+C, unavailable: Select text or an annotation first"
    QString getAccessibleName() const;

    bool matches(const PDFAppShortcutMatcher& matcher) const;

    bool operator==(const PDFAppShortcutItem&) const = default;
};

/// A group of the rows. A value.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppShortcutGroup
{
public:
    QString title;
    QString note;       ///< Where the keys work ("Click the page first") or the reason of the whole group
    std::vector<PDFAppShortcutItem> items;

    bool operator==(const PDFAppShortcutGroup&) const = default;
};

/// The content of the dialog Keyboard shortcuts without its widgets: the shortcuts, which work in the current content of
/// a tab, with the keys of the user (Settings › Shortcuts) and with what can run at this moment.
///
/// What is listed: every command of the registry, which has an active key (PDFAppCommandRegistry::getActiveShortcuts)
/// and which can run in this content (PDFAppTab::getCommandAvailability is not NeverHere); in an open tool the fixed
/// keys of the tool first (PDFDocumentToolShell::getKeyGroups), in a document the fixed keys of what is selected or
/// active on its page (PDFAppTab::getCanvasKeyGroups). A fixed key working everywhere in the tool or on its canvas wins
/// over a command with the same key, which is not listed with it then; a key, which types a character now, leaves its
/// command gray (PDFDocumentToolShell::getCommandKeyReason). A value.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppShortcutList
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppShortcutList)

public:
    /// The current list of the tab (nullptr gives an empty one). GUI thread.
    static PDFAppShortcutList create(const PDFAppTab* tab);

    /// The rows, which the search finds, in their groups (the empty ones are left out)
    PDFAppShortcutList filtered(const PDFAppShortcutMatcher& matcher) const;

    /// The number of the rows
    int getCount() const;

    /// A shortcut of the list was changed by the user
    bool hasChangedShortcut() const;

    QString title;                                      ///< "Document" or the title of the tool
    bool isTool = false;                                ///< A tool is open
    QString toolIconName;
    PDFAccentHue toolHue = PDFAccentHue::Neutral;
    std::vector<PDFAppShortcutGroup> toolGroups;        ///< The fixed keys of the tool
    std::vector<PDFAppShortcutGroup> groups;            ///< The shortcuts of the commands

    bool operator==(const PDFAppShortcutList&) const = default;
};

}   // namespace pdf

#endif // PDFAPPSHORTCUTLIST_H
