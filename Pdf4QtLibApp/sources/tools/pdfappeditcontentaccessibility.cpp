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

#include "pdfappeditcontentaccessibility.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfdeferreddeletion.h"

#include "pdfcontenteditsession.h"

#include <QAbstractButton>
#include <QAccessible>
#include <QAction>
#include <QKeySequence>
#include <QToolButton>
#include <QWidget>

namespace pdf
{

/// Helpers of the accessibility of the tool (static functions only)
class PDFAppEditContentAccessibilityHelper
{
public:
    PDFAppEditContentAccessibilityHelper() = delete;

    /// The dynamic property of a button, which holds the accessible name applyButtonNames gave it (R34-10: such a name
    /// is made again by the next walk; a name the code set itself has no property and is never touched)
    static constexpr const char* GIVEN_NAME_PROPERTY = "editContentGivenAccessibleName";

    /// The tooltip of the tool without its key: the first line ("Rectangle (R)" - the title and the key, as
    /// PDFAppToolGUIContent::createToolActions writes it - then the description on the second line), whose trailing
    /// " (key)" is removed only when the part in the parentheses is a key sequence (a title may end by parentheses)
    static QString stripShortcut(const QString& toolTip)
    {
        QString name = toolTip.section(QLatin1Char('\n'), 0, 0).trimmed();
        if (name.endsWith(QLatin1Char(')')))
        {
            const qsizetype open = name.lastIndexOf(QLatin1String(" ("));
            if (open > 0)
            {
                const QString key = name.mid(open + 2, name.size() - open - 3);
                const QKeySequence sequence = QKeySequence::fromString(key, QKeySequence::NativeText);
                if (!key.isEmpty() && !sequence.isEmpty() && sequence.toString(QKeySequence::NativeText) == key)
                {
                    name = name.left(open).trimmed();
                }
            }
        }
        return name;
    }

    /// The text of an action without the marks of a menu: a single & of a mnemonic goes, && is &, a trailing ellipsis
    /// ("…" or "...") goes
    static QString stripMenuMarks(const QString& actionText)
    {
        QString text;
        text.reserve(actionText.size());
        for (qsizetype i = 0; i < actionText.size(); ++i)
        {
            const QChar character = actionText.at(i);
            if (character == QLatin1Char('&'))
            {
                if (i + 1 < actionText.size() && actionText.at(i + 1) == QLatin1Char('&'))
                {
                    text += character;
                    ++i;
                }
                continue;
            }
            text += character;
        }

        text = text.trimmed();
        if (text.endsWith(QChar(0x2026)))
        {
            text.chop(1);
        }
        else if (text.endsWith(QLatin1String("...")))
        {
            text.chop(3);
        }
        return text.trimmed();
    }

    /// The button lies in a retired part (a card or a row, which the deferred deletion takes away): such a button is
    /// not named any more and not reported
    static bool isInRetiredPart(const QWidget* widget, const QWidget* root)
    {
        for (const QWidget* current = widget; current; current = current->parentWidget())
        {
            if (PDFDeferredDeletion::isRetired(current))
            {
                return true;
            }
            if (current == root)
            {
                break;
            }
        }
        return false;
    }

    /// The object name of a button; a button without one by the object name of its nearest named parent and its class
    /// ("editContentTextAlignment/QToolButton")
    static QString getButtonPath(const QAbstractButton* button)
    {
        if (!button->objectName().isEmpty())
        {
            return button->objectName();
        }
        const QWidget* parent = button->parentWidget();
        while (parent && parent->objectName().isEmpty())
        {
            parent = parent->parentWidget();
        }
        const QString className = QString::fromLatin1(button->metaObject()->className());
        return parent ? parent->objectName() + QLatin1Char('/') + className : className;
    }

    /// The text of the action a button was made from (the default action of a tool button); empty = none
    static QString getActionText(const QAbstractButton* button)
    {
        const QToolButton* toolButton = qobject_cast<const QToolButton*>(button);
        const QAction* action = toolButton ? toolButton->defaultAction() : nullptr;
        return action ? action->text() : QString();
    }
};

QString PDFAppEditContentAccessibility::getButtonName(const QString& toolTip, const QString& actionText)
{
    // Item 6 (decision 20): the tooltip of the frame, else the text of the action; nothing invented
    const QString name = PDFAppEditContentAccessibilityHelper::stripShortcut(toolTip);
    if (!name.isEmpty())
    {
        return name;
    }
    return PDFAppEditContentAccessibilityHelper::stripMenuMarks(actionText);
}

QStringList PDFAppEditContentAccessibility::applyButtonNames(QWidget* root)
{
    using Helper = PDFAppEditContentAccessibilityHelper;

    QStringList unnamed;
    if (!root)
    {
        return unnamed;
    }

    // The walk visits the children of the root once (findChildren: no object graph of a document, a bound by the
    // widgets of the tool); a retired part is skipped - it never shows again
    QList<QAbstractButton*> buttons = root->findChildren<QAbstractButton*>();
    if (QAbstractButton* rootButton = qobject_cast<QAbstractButton*>(root))
    {
        buttons.prepend(rootButton);
    }

    for (QAbstractButton* button : buttons)
    {
        // R34-10: a name this walk gave earlier (marked by the property) is made again from the tooltip or the action
        // as they are now - a tooltip, which changed with the state of the button or with the language, renames it; a
        // name the code gave itself is never touched
        const QString givenName = button->property(Helper::GIVEN_NAME_PROPERTY).toString();
        const bool isGivenName = !givenName.isEmpty() && button->accessibleName() == givenName;
        if (!button->text().isEmpty() || (!button->accessibleName().isEmpty() && !isGivenName) || Helper::isInRetiredPart(button, root))
        {
            continue;
        }

        // A component of the style may name itself (a color swatch by its color - the owner, 2026-12-04): its accessible
        // interface says the name, nothing is put over it
        const QAccessibleInterface* accessible = isGivenName ? nullptr : QAccessible::queryAccessibleInterface(button);
        if (accessible && !accessible->text(QAccessible::Name).isEmpty())
        {
            continue;
        }

        const QString name = getButtonName(button->toolTip(), Helper::getActionText(button));
        if (name.isEmpty())
        {
            if (isGivenName)
            {
                button->setAccessibleName(QString());
                button->setProperty(Helper::GIVEN_NAME_PROPERTY, QVariant());
            }

            // A hidden button (an empty badge, a part not shown now) is read by nothing: it is reported, when it shows
            if (button->isVisibleTo(root))
            {
                unnamed << Helper::getButtonPath(button);
            }
            continue;
        }
        button->setAccessibleName(name);
        button->setProperty(Helper::GIVEN_NAME_PROPERTY, name);
    }
    return unnamed;
}

QString PDFAppEditContentAccessibility::getSelectionDescription(const PDFAppEditContentContext* context)
{
    if (!context)
    {
        return QString();
    }

    QStringList sentences;

    // The edited container first, by the name of its segment of the bar of the group
    const std::vector<PDFAppEditContentIsolationLevel>& isolationPath = context->getIsolationPath();
    if (!isolationPath.empty() && !isolationPath.back().title.isEmpty())
    {
        sentences << tr("Editing %1.").arg(isolationPath.back().title);
    }

    // The selection: the kind of one object as the tab Objects names it (the title of the card Selection, which takes
    // it from the tree), the count of more objects
    const PDFAppEditContentSelection* selection = context->getSelection();
    if (!selection || selection->isEmpty())
    {
        sentences << tr("No object selected.");
    }
    else if (selection->getCount() == 1)
    {
        const PDFContentNodeReference node = selection->getKeyNode();
        const PDFContentEditSession* session = context->getSession();
        const PDFContentContainerPointer container = session ? session->getContainer(node.container) : PDFContentContainerPointer();
        const PDFContentNodePointer target = container ? container->getNode(node.node) : PDFContentNodePointer();
        sentences << (target ? tr("%1 selected.").arg(PDFAppEditContentCardTools::getKindTitle(*target, session->getDocument())) : tr("1 object selected."));
    }
    else
    {
        sentences << tr("%Ln objects selected.", nullptr, selection->getCount());
    }

    // The active tool by its title (the name of its button)
    const PDFAppEditContentToolController* controller = context->getToolController();
    const PDFAppEditContentToolEntry* tool = controller ? controller->getActiveToolEntry() : nullptr;
    if (tool && !tool->getTitle().isEmpty())
    {
        sentences << tr("%1 tool.").arg(tool->getTitle());
    }

    return sentences.join(QLatin1Char(' '));
}

QString PDFAppEditContentAccessibility::getComplexPageSentence()
{
    return tr("Only the selected objects are listed here; the Objects tab lists every object.");
}

QString PDFAppEditContentAccessibility::getCanvasDescription(const PDFAppEditContentContext* context)
{
    return getCanvasDescription(context, getSelectionDescription(context));
}

QString PDFAppEditContentAccessibility::getCanvasDescription(const PDFAppEditContentContext* context, const QString& selectionDescription)
{
    QString description = selectionDescription;
    const PDFAppEditContentScene* scene = context ? context->getScene() : nullptr;
    if (scene && scene->isComplexPage())
    {
        description += QLatin1Char(' ') + getComplexPageSentence();
    }
    return description;
}

}   // namespace pdf
