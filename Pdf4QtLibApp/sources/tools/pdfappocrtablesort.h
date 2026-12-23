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

#ifndef PDFAPPOCRTABLESORT_H
#define PDFAPPOCRTABLESORT_H

#include "pdfappglobal.h"

#include <QObject>
#include <QPointer>

class QKeyEvent;
class QTreeView;

namespace pdf
{

/// THE SORT OF A TABLE OF THE OCR TOOLS WITHOUT A MOUSE (stage O7): the header of a view is not reached by the keyboard
/// and no client hears that the rows changed their order. A child of the table:
///
///  - with a key modifier, the arrows with it sort: left and right go to the column before and after (in the direction of
///    the layout; the first column when nothing is sorted), up is ascending, down descending. A table that takes the
///    keys itself (the table of Prepare Scanned Pages: not while a cell is edited) calls sortByKey and gives none;
///  - a changed sort is announced ("Sorted by State, descending", PDFAppOcrAnnouncer).
///
/// Made after the first setSortIndicator of the table: only a change is told.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrTableSort : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppOcrTableSort(QTreeView* table, Qt::KeyboardModifier modifier);
    virtual ~PDFAppOcrTableSort() override;

    /// Sorts the table by an arrow key (its modifiers are the caller's). \returns false for another key (nothing done)
    static bool sortByKey(QTreeView* table, const QKeyEvent* event);

    /// "Sorted by State, descending"; empty when nothing is sorted
    static QString getSortText(const QTreeView* table);

protected:
    virtual bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void onSortChanged();

    QPointer<QTreeView> m_table;
    Qt::KeyboardModifier m_modifier = Qt::NoModifier;
};

}   // namespace pdf

#endif // PDFAPPOCRTABLESORT_H
