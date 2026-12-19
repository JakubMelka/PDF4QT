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

#include "pdfappocrreviewfield.h"

#include <QAction>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>

namespace pdf
{

/// Helpers of the field
class PDFAppOcrReviewFieldHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrReviewField)

public:
    PDFAppOcrReviewFieldHelper() = delete;

    /// The key gives the text of the field away (Copy, Cut)
    static bool isCopyKey(const QKeyEvent* event)
    {
        return event && (event->matches(QKeySequence::Copy) || event->matches(QKeySequence::Cut));
    }
};

PDFAppOcrReviewField::PDFAppOcrReviewField(QWidget* parent) :
    BaseClass(parent)
{
    setDragEnabled(false);
}

PDFAppOcrReviewField::~PDFAppOcrReviewField()
{

}

void PDFAppOcrReviewField::setCopyRefusal(const QString& reason)
{
    m_copyRefusal = reason;
    setDragEnabled(false);
}

QString PDFAppOcrReviewField::getRefusedItemText(const QString& item, const QString& reason)
{
    // The pattern of the drawn tooltips (frame convert-ocr-review-popup): "<item> – not available: <reason>"
    return PDFAppOcrReviewFieldHelper::tr("%1 – not available: %2").arg(item, reason);
}

bool PDFAppOcrReviewField::event(QEvent* event)
{
    // Copy and Cut stay with the field (no shortcut of the window gets them) and do nothing there while refused
    if (event->type() == QEvent::ShortcutOverride && !isCopyAllowed() && PDFAppOcrReviewFieldHelper::isCopyKey(static_cast<QKeyEvent*>(event)))
    {
        event->accept();
        return true;
    }
    return BaseClass::event(event);
}

void PDFAppOcrReviewField::keyPressEvent(QKeyEvent* event)
{
    if (!isCopyAllowed() && PDFAppOcrReviewFieldHelper::isCopyKey(event))
    {
        event->accept();
        return;
    }

    BaseClass::keyPressEvent(event);
    clearSelectionClipboard();
}

void PDFAppOcrReviewField::mouseReleaseEvent(QMouseEvent* event)
{
    BaseClass::mouseReleaseEvent(event);
    clearSelectionClipboard();
}

void PDFAppOcrReviewField::mouseDoubleClickEvent(QMouseEvent* event)
{
    BaseClass::mouseDoubleClickEvent(event);
    clearSelectionClipboard();
}

void PDFAppOcrReviewField::clearSelectionClipboard()
{
    QClipboard* clipboard = QGuiApplication::clipboard();
    if (isCopyAllowed() || !clipboard || !clipboard->supportsSelection() || !hasSelectedText())
    {
        return;
    }

    // Only the text the field has just put there
    if (clipboard->text(QClipboard::Selection) == selectedText())
    {
        clipboard->clear(QClipboard::Selection);
    }
}

void PDFAppOcrReviewField::contextMenuEvent(QContextMenuEvent* event)
{
    // The standard menu of the field (a child of the field, shown by popup), its Copy and Cut disabled with the
    // reason while copying is refused
    QMenu* menu = createStandardContextMenu();
    if (!menu)
    {
        return;
    }

    if (!isCopyAllowed())
    {
        menu->setToolTipsVisible(true);
        const QList<QAction*> actions = menu->actions();
        for (QAction* action : actions)
        {
            if (action->objectName() == QLatin1String("edit-copy") || action->objectName() == QLatin1String("edit-cut"))
            {
                action->setEnabled(false);
                action->setToolTip(getRefusedItemText(action->text().remove(QChar('&')), m_copyRefusal));
            }
        }
    }

    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->popup(event->globalPos());
    event->accept();
}

}   // namespace pdf

#include "moc_pdfappocrreviewfield.cpp"
