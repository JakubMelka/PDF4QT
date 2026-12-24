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

#include "pdfapptoolkeys.h"

#include "pdfappcommandavailability.h"

#include <QKeyEvent>

namespace pdf
{

PDFAppToolKey& PDFAppToolKey::setAvailable(bool isKeyAvailable, const QString& reasonText)
{
    isAvailable = isKeyAvailable;
    reason = isKeyAvailable ? QString() : (reasonText.isEmpty() ? PDFAppCommandReasons::notAvailableNow() : reasonText);
    return *this;
}

QList<QKeySequence> PDFAppToolKey::getArrows(Qt::KeyboardModifiers modifiers)
{
    return getHorizontalArrows(modifiers) + getVerticalArrows(modifiers);
}

QList<QKeySequence> PDFAppToolKey::getHorizontalArrows(Qt::KeyboardModifiers modifiers)
{
    return { QKeySequence(QKeyCombination(modifiers, Qt::Key_Left)), QKeySequence(QKeyCombination(modifiers, Qt::Key_Right)) };
}

QList<QKeySequence> PDFAppToolKey::getVerticalArrows(Qt::KeyboardModifiers modifiers)
{
    return { QKeySequence(QKeyCombination(modifiers, Qt::Key_Up)), QKeySequence(QKeyCombination(modifiers, Qt::Key_Down)) };
}

PDFAppToolKeyGroup::PDFAppToolKeyGroup(QString groupTitle, QString groupNote, Place groupPlace) :
    title(std::move(groupTitle)),
    note(std::move(groupNote)),
    place(groupPlace)
{

}

PDFAppToolKeyGroup PDFAppToolKeyGroup::createToolGroup()
{
    PDFAppToolKeyGroup group(tr("In the tool"), QString(), Place::Tool);
    group.m_isToolGroup = true;
    return group;
}

PDFAppToolKey& PDFAppToolKeyGroup::add(int id, const QString& keyTitle, const QList<QKeySequence>& sequences)
{
    PDFAppToolKey key;
    key.id = id;
    key.title = keyTitle;
    key.sequences = sequences;
    keys.push_back(std::move(key));
    return keys.back();
}

const PDFAppToolKey* PDFAppToolKeyGroup::findKey(const QKeyEvent* event) const
{
    const Qt::KeyboardModifiers modifiers = event->modifiers() & ~Qt::KeypadModifier;
    return event->key() == Qt::Key_Backtab ? findKey(QKeySequence(QKeyCombination(modifiers | Qt::ShiftModifier, Qt::Key_Tab)))
                                           : findKey(QKeySequence(QKeyCombination(modifiers, Qt::Key(event->key()))));
}

const PDFAppToolKey* PDFAppToolKeyGroup::findKey(const QKeySequence& sequence) const
{
    for (const PDFAppToolKey& key : keys)
    {
        if (key.sequences.contains(sequence))
        {
            return &key;
        }
    }
    return nullptr;
}

void PDFAppToolKeyGroup::setUnavailable(const QString& reason)
{
    for (PDFAppToolKey& key : keys)
    {
        key.setAvailable(false, reason);
    }
}

}   // namespace pdf
