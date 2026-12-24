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

#ifndef TOOLPAGEKEYSTESTER_H
#define TOOLPAGEKEYSTESTER_H

#include "appdocumentfixture.h"
#include "toolkeystester.h"

#include "pdfappfiledrop.h"
#include "pdfapptoolinputlist.h"
#include "pdfapptoolinputrow.h"

#include <QAbstractItemView>
#include <QItemSelectionModel>
#include <QPointer>

#include <cmath>
#include <functional>
#include <map>
#include <set>
#include <vector>

namespace pdftest
{

/// Checks of the listed keys of the shared views of the tools (ToolKeysTester): the grid of the pages, the cards of
/// Merge, Manage, Split and Insert, the table Details, the rows of the files, the box over a page. Every key goes to the focused view as a key of the user; what has
/// to come is read from the places of the tiles on the screen. The document needs several lines of tiles around the first
/// row given to the checks.
class ToolPageKeysTester
{
public:
    ToolPageKeysTester() = delete;

    using Checks = std::map<QString, ToolKeysTester::Check>;

    /// The item is the neighbor in the direction of the arrow: the same line or the same column, at most one tile away
    static inline bool isNeighbor(const QRect& from, const QRect& to, Qt::Key key)
    {
        switch (key)
        {
            case Qt::Key_Left:
                return to.top() == from.top() && to.right() < from.left() && from.left() - to.right() < from.width();
            case Qt::Key_Right:
                return to.top() == from.top() && to.left() > from.right() && to.left() - from.right() < from.width();
            case Qt::Key_Up:
                return to.left() == from.left() && to.bottom() < from.top() && from.top() - to.bottom() < from.height();
            case Qt::Key_Down:
                return to.left() == from.left() && to.top() > from.bottom() && to.top() - from.bottom() < from.height();
            default:
                return false;
        }
    }

    static inline Qt::Key getKey(const QKeySequence& sequence) { return sequence[0].key(); }

    /// The item is one step or a screen away in the direction of Page Up / Page Down, in the same column
    static inline bool isScreenAway(const QAbstractItemView* view, const QRect& from, const QRect& to, Qt::Key key)
    {
        const int distance = key == Qt::Key_PageDown ? to.top() - from.top() : from.top() - to.top();
        const int height = view->viewport()->height();
        return to.left() == from.left() && distance > height / 2 && distance <= height;
    }

    static inline std::vector<int> getSelectedRows(const QAbstractItemView* view)
    {
        std::set<int> rows;
        for (const QModelIndex& index : view->selectionModel()->selectedIndexes())
        {
            rows.insert(index.row());
        }
        return std::vector<int>(rows.cbegin(), rows.cend());
    }

    /// Clicks the row as the user does before the keys
    static inline void click(QAbstractItemView* view, int row)
    {
        QVERIFY(ToolKeysTester::focus(view));
        const QModelIndex index = view->model()->index(row, 0);
        view->scrollTo(index, QAbstractItemView::PositionAtCenter);
        AppDocumentFixture::settle();
        QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, view->visualRect(index).center());
        AppDocumentFixture::settle();
        QCOMPARE(view->currentIndex().row(), row);
    }

    static inline void press(QWidget* widget, const QKeySequence& sequence)
    {
        ToolKeysTester::press(widget, sequence);
        AppDocumentFixture::settle();
    }

    /// The first tile from \p row on with a tile at each side in its line
    static inline int getInnerRow(const QAbstractItemView* view, int row)
    {
        const auto getTop = [view](int tileRow) { return view->visualRect(view->model()->index(tileRow, 0)).top(); };
        while (row + 1 < view->model()->rowCount() && (getTop(row - 1) != getTop(row) || getTop(row + 1) != getTop(row)))
        {
            ++row;
        }
        return row;
    }

    /// "Go to another page" of a grid (PDFAppToolPageGridView): the arrow goes to the neighbor, the page is shown
    static inline void addGridChecks(Checks& checks, QAbstractItemView* view, int firstRow)
    {
        const int row = getInnerRow(view, firstRow);
        checks[QStringLiteral("Go to another page")] = [view, row](const QKeySequence& sequence)
        {
            goTo(view, row);
            press(view, sequence);
            verifyNeighbor(view, row, getKey(sequence));
        };
    }

    /// The cards, which only show the pages (PDFAppToolMergePageView::getKeyGroup(false))
    static inline void addViewChecks(Checks& checks, QAbstractItemView* view, int firstRow)
    {
        const int row = getInnerRow(view, firstRow);
        addGridChecks(checks, view, row);
        checks[QStringLiteral("Go to the first or the last page")] = [view, row](const QKeySequence& sequence)
        {
            goTo(view, row);
            press(view, sequence);
            QCOMPARE(view->currentIndex().row(), getKey(sequence) == Qt::Key_Home ? 0 : view->model()->rowCount() - 1);
        };
        checks[QStringLiteral("Go up or down by a screen")] = [view, row](const QKeySequence& sequence)
        {
            goTo(view, row);
            press(view, sequence);
            QVERIFY(isScreenAway(view, view->visualRect(view->model()->index(row, 0)), view->visualRect(view->currentIndex()), getKey(sequence)));
        };
    }

    /// The cards, whose pages are selected, moved and removed (PDFAppToolMergePageView::getKeyGroup(true))
    /// \param getPages The names of the pages of the result in their order
    /// \param undo Takes the last change of the pages back
    static inline void addEditableChecks(Checks& checks, QAbstractItemView* view, int firstRow, const std::function<QStringList()>& getPages, const std::function<void()>& undo)
    {
        const int row = getInnerRow(view, firstRow);
        checks[QStringLiteral("Select the next page in this direction")] = [view, row](const QKeySequence& sequence)
        {
            click(view, row);
            press(view, sequence);
            verifyNeighbor(view, row, getKey(sequence));
            QCOMPARE(getSelectedRows(view), std::vector<int>({ view->currentIndex().row() }));
        };
        checks[QStringLiteral("Select the first or the last page")] = [view, row](const QKeySequence& sequence)
        {
            click(view, row);
            press(view, sequence);
            QCOMPARE(getSelectedRows(view), std::vector<int>({ getKey(sequence) == Qt::Key_Home ? 0 : view->model()->rowCount() - 1 }));
        };
        checks[QStringLiteral("Select a page a screen up or down")] = [view, row](const QKeySequence& sequence)
        {
            click(view, row);
            press(view, sequence);
            QVERIFY(isScreenAway(view, view->visualRect(view->model()->index(row, 0)), view->visualRect(view->currentIndex()), getKey(sequence)));
            QCOMPARE(getSelectedRows(view), std::vector<int>({ view->currentIndex().row() }));
        };
        checks[QStringLiteral("Select more pages")] = [view, row](const QKeySequence& sequence)
        {
            click(view, row);
            press(view, sequence);
            verifyNeighbor(view, row, getKey(sequence));
            QCOMPARE(getSelectedRows(view), getRange(row, view->currentIndex().row()));
        };
        checks[QStringLiteral("Select to the start or end")] = [view, row](const QKeySequence& sequence)
        {
            click(view, row);
            press(view, sequence);
            QCOMPARE(getSelectedRows(view), getRange(row, getKey(sequence) == Qt::Key_Home ? 0 : view->model()->rowCount() - 1));
        };
        addFocusChecks(checks, view, row, QStringLiteral("Select the page with the focus or take it out"));
        checks[QStringLiteral("Select the page with the focus or take it out")] = [view, row, toggle = checks[QStringLiteral("Select the page with the focus or take it out")]](const QKeySequence& sequence)
        {
            toggle(sequence);

            // The keys, which select more pages, go on from the page chosen by it
            click(view, row);
            press(view, QKeySequence(Qt::CTRL | Qt::Key_Down));
            const int focusRow = view->currentIndex().row();
            press(view, sequence);
            press(view, QKeySequence(Qt::SHIFT | Qt::Key_Right));
            QCOMPARE(getSelectedRows(view), std::vector<int>({ focusRow, focusRow + 1 }));
        };
        addEditChecks(checks, view, row, getPages, undo);
    }

    /// The table Details (PDFAppToolMergeDetailsView::getKeyGroup); a row under another one is its neighbor
    static inline void addTableChecks(Checks& checks, QAbstractItemView* view, int row, const std::function<QStringList()>& getPages, const std::function<void()>& undo)
    {
        checks[QStringLiteral("Select the row above or below")] = [view, row](const QKeySequence& sequence)
        {
            click(view, row);
            press(view, sequence);
            QCOMPARE(getSelectedRows(view), std::vector<int>({ getNextRow(row, sequence) }));
        };
        checks[QStringLiteral("Select the first or the last row")] = [view, row](const QKeySequence& sequence)
        {
            click(view, row);
            press(view, sequence);
            QCOMPARE(getSelectedRows(view), std::vector<int>({ getKey(sequence) == Qt::Key_Home ? 0 : view->model()->rowCount() - 1 }));
        };
        checks[QStringLiteral("Select more rows")] = [view, row](const QKeySequence& sequence)
        {
            click(view, row);
            press(view, sequence);
            QCOMPARE(getSelectedRows(view), getRange(row, getNextRow(row, sequence)));
        };
        addFocusChecks(checks, view, row, QStringLiteral("Select the row with the focus or take it out"));
        addEditChecks(checks, view, row, getPages, undo);
    }

    /// The rows of the files of a tool (PDFAppToolInputRow::getKeyGroup): the second of three files and more
    static inline void addFileRowChecks(Checks& checks, const pdf::PDFAppToolInputFilesPanel* panel, const pdf::PDFAppToolInputList* list, const std::function<void()>& undo)
    {
        checks[QStringLiteral("Move the file up or down")] = [panel, list, undo](const QKeySequence& sequence)
        {
            const QStringList before = list->getInputIds();
            QWidget* row = panel->findRow(before[1]);
            QVERIFY(row && ToolKeysTester::focus(row));
            ToolKeysTester::press(row, sequence);
            AppDocumentFixture::settle();
            QStringList expected = before;
            expected.swapItemsAt(1, getKey(sequence) == Qt::Key_Up ? 0 : 2);
            QCOMPARE(list->getInputIds(), expected);
            undo();
            AppDocumentFixture::settle();
            QCOMPARE(list->getInputIds(), before);
        };
        checks[QStringLiteral("Remove the file from the list")] = [panel, list, undo](const QKeySequence& sequence)
        {
            const QStringList before = list->getInputIds();
            QWidget* row = panel->findRow(before[1]);
            QVERIFY(row && ToolKeysTester::focus(row));
            ToolKeysTester::press(row, sequence);
            AppDocumentFixture::settle();
            QStringList expected = before;
            expected.removeAt(1);
            QCOMPARE(list->getInputIds(), expected);
            undo();
            AppDocumentFixture::settle();
            QCOMPARE(list->getInputIds(), before);
        };
    }

    /// A key, which adds a file by the dialog of the files (\p file) or the picture of the clipboard (empty \p file)
    /// \param widget Has the focus: the pages or a row of the list
    static inline void addSourceCheck(Checks& checks, const QString& title, pdf::PDFAppToolInputKind kind, const QString& file, const pdf::PDFAppToolInputList* list, QWidget* widget, const std::function<void()>& undo)
    {
        checks[title] = [kind, file, list, widget = QPointer<QWidget>(widget), undo](const QKeySequence& sequence)
        {
            pdf::PDFAppFileDialogs::setOpenFilesHandler([file](QWidget*, const QString&) { return QStringList(file); });
            const QStringList before = list->getInputIds();
            QVERIFY(widget && ToolKeysTester::focus(widget));
            press(widget, sequence);
            QVERIFY(QTest::qWaitFor([list]() { return list->getLoadingCount() == 0; }, 15000));
            AppDocumentFixture::settle();
            QCOMPARE(list->getCount(), int(before.size()) + 1);
            QCOMPARE(list->getInput(list->getCount() - 1)->kind, kind);
            undo();
            AppDocumentFixture::settle();
            QCOMPARE(list->getInputIds(), before);
            pdf::PDFAppFileDialogs::setOpenFilesHandler(nullptr);
        };
    }

    /// The box over a page or a picture (PDFAppCropOverlay::getKeyGroup and the same list of the box of the page numbers):
    /// a step of one unit, with Ctrl ten units; with Shift the right and the lower side move
    /// \param getOverlay The overlay now (a change of the tool may make a new one)
    /// \param getRect Its box in the units of the page, the vertical axis down
    static inline void addBoxChecks(Checks& checks, const std::function<QWidget*()>& getOverlay, const std::function<QRectF()>& getRect)
    {
        const auto add = [&checks, getOverlay, getRect](const QString& title, double step, bool isResize)
        {
            checks[title] = [getOverlay, getRect, step, isResize](const QKeySequence& sequence)
            {
                QVERIFY(ToolKeysTester::focus(getOverlay()));
                const QRectF before = getRect();
                ToolKeysTester::press(getOverlay(), sequence);
                AppDocumentFixture::settle();
                const Qt::Key key = getKey(sequence);
                const QPointF delta(key == Qt::Key_Left ? -step : (key == Qt::Key_Right ? step : 0.0), key == Qt::Key_Up ? -step : (key == Qt::Key_Down ? step : 0.0));
                const QRectF expected = isResize ? before.adjusted(0.0, 0.0, delta.x(), delta.y()) : before.translated(delta);
                const QRectF rect = getRect();
                QVERIFY2(std::abs(rect.left() - expected.left()) < 0.1 && std::abs(rect.top() - expected.top()) < 0.1 &&
                         std::abs(rect.width() - expected.width()) < 0.1 && std::abs(rect.height() - expected.height()) < 0.1,
                         qPrintable(QStringLiteral("%1 %2 %3 x %4, expected %5 %6 %7 x %8").arg(rect.left()).arg(rect.top()).arg(rect.width()).arg(rect.height())
                                    .arg(expected.left()).arg(expected.top()).arg(expected.width()).arg(expected.height())));
            };
        };
        add(QStringLiteral("Move the box"), 1.0, false);
        add(QStringLiteral("Move the box by ten times larger steps"), 10.0, false);
        add(QStringLiteral("Change the width and the height"), 1.0, true);
        add(QStringLiteral("Change the size by larger steps"), 10.0, true);
    }

    /// The rows of the list of a box, in the order of the dialog; \p reason why it is gray, empty = it works
    static inline QStringList getBoxRows(const QString& reason = QString())
    {
        QStringList rows = { QStringLiteral("Move the box | Arrows"), QStringLiteral("Move the box by ten times larger steps | Ctrl+Arrows"),
                             QStringLiteral("Change the width and the height | Shift+Arrows"), QStringLiteral("Change the size by larger steps | Ctrl+Shift+Arrows") };
        return getRowsWithReason(rows, reason);
    }

    static inline QStringList getFileRows(const QString& reason = QString())
    {
        return getRowsWithReason({ QStringLiteral("Move the file up or down | Alt+Up or Alt+Down"), QStringLiteral("Remove the file from the list | Del or Backspace") }, reason);
    }

    static inline QStringList getRowsWithReason(QStringList rows, const QString& reason)
    {
        for (QString& row : rows)
        {
            row += reason.isEmpty() ? QString() : QStringLiteral(" | ") + reason;
        }
        return rows;
    }

private:
    /// The current page without a click (a click may do something in the tool)
    static inline void goTo(QAbstractItemView* view, int row)
    {
        QVERIFY(ToolKeysTester::focus(view));
        view->selectionModel()->setCurrentIndex(view->model()->index(row, 0), QItemSelectionModel::NoUpdate);
        AppDocumentFixture::settle();
        QCOMPARE(view->currentIndex().row(), row);
    }

    static inline void verifyNeighbor(QAbstractItemView* view, int row, Qt::Key key)
    {
        const QRect from = view->visualRect(view->model()->index(row, 0));
        const QRect to = view->visualRect(view->currentIndex());
        QVERIFY2(isNeighbor(from, to, key), qPrintable(QStringLiteral("row %1, now %2").arg(row).arg(view->currentIndex().row())));
        QVERIFY(view->viewport()->rect().contains(to.center()));
    }

    static inline int getNextRow(int row, const QKeySequence& sequence)
    {
        const Qt::Key key = getKey(sequence);
        return key == Qt::Key_Up || key == Qt::Key_Left ? row - 1 : row + 1;
    }

    static inline std::vector<int> getRange(int first, int last)
    {
        std::vector<int> rows;
        for (int row = qMin(first, last); row <= qMax(first, last); ++row)
        {
            rows.push_back(row);
        }
        return rows;
    }

    static inline void addFocusChecks(Checks& checks, QAbstractItemView* view, int row, const QString& toggleTitle)
    {
        checks[QStringLiteral("Move only the focus")] = [view, row](const QKeySequence& sequence)
        {
            click(view, row);
            press(view, sequence);
            QVERIFY(view->currentIndex().row() != row);
            verifyNeighborOfView(view, row, getKey(sequence));
            QCOMPARE(getSelectedRows(view), std::vector<int>({ row }));
        };
        checks[toggleTitle] = [view, row](const QKeySequence& sequence)
        {
            click(view, row);
            press(view, QKeySequence(Qt::CTRL | Qt::Key_Down));
            const int focusRow = view->currentIndex().row();
            QVERIFY(focusRow > row);
            press(view, sequence);
            QCOMPARE(getSelectedRows(view), std::vector<int>({ row, focusRow }));
            press(view, sequence);
            QCOMPARE(getSelectedRows(view), std::vector<int>({ row }));
        };
    }

    /// The rows of a table touch each other
    static inline void verifyNeighborOfView(QAbstractItemView* view, int row, Qt::Key key)
    {
        const QRect from = view->visualRect(view->model()->index(row, 0));
        const QRect to = view->visualRect(view->currentIndex());
        QVERIFY(isNeighbor(from, to, key) || (view->currentIndex().row() == getNextRow(row, QKeySequence(key)) && to.left() == from.left()));
    }

    static inline void addEditChecks(Checks& checks, QAbstractItemView* view, int row, const std::function<QStringList()>& getPages, const std::function<void()>& undo)
    {
        checks[QStringLiteral("Move the pages one place")] = [view, row, getPages, undo](const QKeySequence& sequence)
        {
            click(view, row);
            const QStringList before = getPages();
            press(view, sequence);
            QStringList expected = before;
            expected.swapItemsAt(row, getNextRow(row, sequence));
            QCOMPARE(getPages(), expected);
            undo();
            AppDocumentFixture::settle();
            QCOMPARE(getPages(), before);
        };
        checks[QStringLiteral("Remove the pages")] = [view, row, getPages, undo](const QKeySequence& sequence)
        {
            click(view, row);
            const QStringList before = getPages();
            press(view, sequence);
            QStringList expected = before;
            expected.removeAt(row);
            QCOMPARE(getPages(), expected);
            undo();
            AppDocumentFixture::settle();
            QCOMPARE(getPages(), before);
        };
    }
};

}   // namespace pdftest

#endif // TOOLPAGEKEYSTESTER_H
