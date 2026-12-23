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

#include "pdfappocrtablesort.h"
#include "pdfappocrannouncer.h"
#include "pdfdeferreddeletion.h"

#include <QHeaderView>
#include <QKeyEvent>
#include <QTreeView>

namespace pdf
{

PDFAppOcrTableSort::PDFAppOcrTableSort(QTreeView* table, Qt::KeyboardModifier modifier) :
    BaseClass(table),
    m_table(table),
    m_modifier(modifier)
{
    setObjectName(QStringLiteral("ocrTableSort"));

    // The table is the parent, its header a child of it: plain connections
    if (m_modifier != Qt::NoModifier)
    {
        table->installEventFilter(this);
    }
    connect(table->header(), &QHeaderView::sortIndicatorChanged, this, &PDFAppOcrTableSort::onSortChanged);
}

PDFAppOcrTableSort::~PDFAppOcrTableSort()
{

}

bool PDFAppOcrTableSort::sortByKey(QTreeView* table, const QKeyEvent* event)
{
    QHeaderView* header = table ? table->header() : nullptr;
    if (!header || !event || !table->isSortingEnabled() || header->count() <= 0)
    {
        return false;
    }

    // Nothing is sorted: the first key sorts by the first column
    const int column = header->sortIndicatorSection();
    const Qt::SortOrder order = header->sortIndicatorOrder();
    const bool isRightToLeft = table->layoutDirection() == Qt::RightToLeft;
    int newColumn = qBound(0, column, header->count() - 1);
    Qt::SortOrder newOrder = order;
    switch (event->key())
    {
        case Qt::Key_Left:
        case Qt::Key_Right:
        {
            const bool isNext = (event->key() == Qt::Key_Right) != isRightToLeft;
            newColumn = qBound(0, column + (isNext ? 1 : -1), header->count() - 1);
            break;
        }

        case Qt::Key_Up:
            newOrder = Qt::AscendingOrder;
            break;

        case Qt::Key_Down:
            newOrder = Qt::DescendingOrder;
            break;

        default:
            return false;
    }

    // The last call: the sort runs the slots of the header
    if (newColumn != column || newOrder != order)
    {
        header->setSortIndicator(newColumn, newOrder);
    }
    return true;
}

QString PDFAppOcrTableSort::getSortText(const QTreeView* table)
{
    const QHeaderView* header = table ? table->header() : nullptr;
    const QAbstractItemModel* model = table ? table->model() : nullptr;
    const int column = header ? header->sortIndicatorSection() : -1;
    if (!model || column < 0 || column >= model->columnCount())
    {
        return QString();
    }

    const QString title = model->headerData(column, Qt::Horizontal, Qt::DisplayRole).toString();
    return header->sortIndicatorOrder() == Qt::AscendingOrder ? tr("Sorted by %1, ascending").arg(title) : tr("Sorted by %1, descending").arg(title);
}

bool PDFAppOcrTableSort::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::KeyPress && watched == m_table.data() && !PDFDeferredDeletion::isRetired(this))
    {
        const QKeyEvent* keyEvent = static_cast<const QKeyEvent*>(event);
        if ((keyEvent->modifiers() & ~Qt::KeypadModifier) == Qt::KeyboardModifiers(m_modifier) && sortByKey(m_table.data(), keyEvent))
        {
            return true;
        }
    }
    return BaseClass::eventFilter(watched, event);
}

void PDFAppOcrTableSort::onSortChanged()
{
    PDFAppOcrAnnouncer* announcer = PDFAppOcrAnnouncer::get(m_table.data());
    if (announcer && announcer->isWorkWanted())
    {
        announcer->announce(getSortText(m_table.data()));
    }
}

}   // namespace pdf

#include "moc_pdfappocrtablesort.cpp"
