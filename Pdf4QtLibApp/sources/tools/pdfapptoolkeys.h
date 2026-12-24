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

#ifndef PDFAPPTOOLKEYS_H
#define PDFAPPTOOLKEYS_H

#include "pdfappglobal.h"

#include <QCoreApplication>
#include <QKeySequence>
#include <QList>
#include <QString>

#include <vector>

class QKeyEvent;

namespace pdf
{

// The fixed keys of the tools: what the dialog Keyboard shortcuts lists in the card of an open tool and what the
// handlers of the keys read, so the list and the code do not drift apart.
//
// A tool gives its keys by PDFDocumentToolGUI::getKeyGroups. The shell adds the keys of every tool to the group In
// the tool (PDFAppToolKeyGroup::createToolGroup): Ctrl+Enter with the text of the confirm button and Esc. A part,
// which more tools use (the line before / after, the grid of the pages, the frame of a crop, the rows of the inputs),
// has a static function getKeyGroup, which the GUIs of those tools take over.
//
// One table for the handler and for the list: the static function builds the group and gives each key an id; the
// handler asks the same group, PDFAppToolKeyGroup::findKey(event), and switches by the id:
//
//     PDFAppToolKeyGroup PDFAppMyPart::getKeyGroup()
//     {
//         PDFAppToolKeyGroup group(tr("On the frame"), tr("Click the frame first"), PDFAppToolKeyGroup::Place::Part);
//         group.add(KeyMove, tr("Move the frame"), PDFAppToolKey::getArrows());
//         return group;
//     }
//
// Where that is not possible (a table of the tool already exists, a key of a list of Qt), the gate
// UnitTests/tool_keys.py holds the two together: each Qt::Key_ of a handler in sources/tools is a key of the list of
// its tool, or it stands in the reviewed table of the gate with the reason.

/// A key of a tool: what it does and the key sequences, which do it. A value.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolKey
{
public:
    /// Id for the handler (PDFAppToolKeyGroup::findKey); -1 = the key is only listed
    int id = -1;

    /// What the key does, translated, in the words of the manual ("Move the line")
    QString title;

    /// The sequences, each of one combination. More of them do the same (Delete, Backspace) or the same in their
    /// directions (Left, Right): the dialog writes arrows with the same modifiers together ("Shift ← →", all four
    /// "Arrows") and the others with "or".
    QList<QKeySequence> sequences;

    /// The key does something now; false = its row is gray with the reason
    bool isAvailable = true;
    QString reason;

    /// The state of the key now; \p reasonText is read only while \p isKeyAvailable is false (empty = the general reason)
    PDFAppToolKey& setAvailable(bool isKeyAvailable, const QString& reasonText);

    /// The four arrows with the modifiers; the horizontal and the vertical two
    static QList<QKeySequence> getArrows(Qt::KeyboardModifiers modifiers = Qt::NoModifier);
    static QList<QKeySequence> getHorizontalArrows(Qt::KeyboardModifiers modifiers = Qt::NoModifier);
    static QList<QKeySequence> getVerticalArrows(Qt::KeyboardModifiers modifiers = Qt::NoModifier);

    bool operator==(const PDFAppToolKey&) const = default;
};

/// A group of keys of a tool with one place, where they work. A value.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolKeyGroup
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppToolKeyGroup)

public:
    /// Where the keys work. It decides, which other shortcuts with the same key the dialog hides (a key is listed
    /// only at the action it really runs) and which ones the window gives up while the tool is open.
    enum class Place
    {
        Tool,       ///< Everywhere in the tool (an action of its key widget): the key wins over every command, the
                    ///< window and the canvas give the same shortcut of a command up while the tool is open
        Canvas,     ///< The canvas of the tool has the keyboard focus: the key wins over every command there
        Part        ///< A part of the tool has the focus (a handle, a list, a panel): the same key elsewhere stays
                    ///< with its command, both are listed - the note says where
    };

    PDFAppToolKeyGroup() = default;

    /// \param title Translated title ("On the page")
    /// \param note Where the keys work ("Click the page first"), empty = no note
    /// \param place Where the keys work
    explicit PDFAppToolKeyGroup(QString title, QString note, Place place);

    /// The group In the tool of a tool, which has more keys working everywhere than Ctrl+Enter and Esc: the shell
    /// writes its keys into this group (Ctrl+Enter first, Esc last) at its place in the list of the groups. Without
    /// it the shell makes the group itself, the first one.
    static PDFAppToolKeyGroup createToolGroup();

    /// Adds a key. \returns the key (for setAvailable)
    PDFAppToolKey& add(int id, const QString& keyTitle, const QList<QKeySequence>& sequences);
    PDFAppToolKey& add(const QString& keyTitle, const QKeySequence& sequence) { return add(-1, keyTitle, { sequence }); }

    /// The key of the key event (Shift+Tab also as Key_Backtab), nullptr = none of the group (the keypad is no other key)
    const PDFAppToolKey* findKey(const QKeyEvent* event) const;
    const PDFAppToolKey* findKey(const QKeySequence& sequence) const;

    /// Every key of the group is unavailable for one reason (the dialog writes it once, instead of the note)
    void setUnavailable(const QString& reason);

    bool isEmpty() const { return keys.empty(); }
    bool isToolGroup() const { return m_isToolGroup; }

    QString title;
    QString note;
    Place place = Place::Tool;
    std::vector<PDFAppToolKey> keys;

    bool operator==(const PDFAppToolKeyGroup&) const = default;

private:
    bool m_isToolGroup = false;
};

}   // namespace pdf

#endif // PDFAPPTOOLKEYS_H
