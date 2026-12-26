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

#ifndef PDFAPPPREPARETABLE_H
#define PDFAPPPREPARETABLE_H

#include "pdfappglobal.h"
#include "pdffluentwidgets.h"
#include "pdfglobal.h"
#include "pdfscanpreparationsession.h"

#include <QAbstractTableModel>
#include <QPointer>
#include <QString>
#include <QWidget>

#include <vector>

namespace pdf
{

class PDFAppItemViewSignalRelay;

/// THE ROWS OF THE TABLE VIEW OF PREPARE SCANNED PAGES (frame convert-prepare-scans-table, r1.2): one row
/// per page of the session, the columns "Page · Class · Detected skew · Applied skew · Split · Crop ·
/// Warnings" with the values and "–" of the frame.
///
/// THE COST: the model keeps two vectors of the pages (the order of the rows and the row of every page:
/// 12 bytes per page) and nothing else; data() reads the facts and the settings of the ONE page of the
/// asked cell (the session keeps them per page), so the view asks only for its visible rows. A
/// pageChanged repaints the row of its page (one dataChanged, the row found by the kept vector - O(1));
/// pagesChanged repaints the rows (one dataChanged; the view reads its visible ones). Neither walks the
/// pages nor sorts.
///
/// THE SORT: by any column (sort, the header of the view), ascending or descending, the page as the
/// last key - the order is stable and the same for the same values. A sort is ONE pass over the facts
/// of the pages (getPageFacts and getPageSettings once per page) and a sort of the keys: O(n log n),
/// for 2 000 pages a few milliseconds. It runs when the user asks (the header, the keys of the table
/// view) and when the revision changes - never on pageChanged: a changed row keeps its place (it is
/// repainted where it is) until the next sort, so the row under the pointer or the editor never jumps.
///
/// THE EDIT: the applied skew is edited in its cell (EditRole: the angle in degrees). setData checks
/// the value by PDFScanPreparationSession::checkPageSettings and writes it by setPageSettings (the
/// switch "Straighten the page" goes on with it); a refused value is not written and its reason is
/// emitted by editRefused. A value of another revision than the rows (the editor of an old revision)
/// is never written; a new revision resets the model, which closes an open editor without its commit.
///
/// The session is outside of the subtree: connected by PDFDeferredDeletion::connect and held by a
/// QPointer (a session deleted before the model leaves the rows empty). GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPrepareTableModel : public QAbstractTableModel
{
    Q_OBJECT

private:
    using BaseClass = QAbstractTableModel;

public:
    enum Column
    {
        PageColumn = 0,
        ClassColumn,
        DetectedSkewColumn,
        AppliedSkewColumn,
        SplitColumn,
        CropColumn,
        WarningsColumn,
        ColumnCount
    };

    enum Role
    {
        PageIndexRole = Qt::UserRole + 1    ///< qlonglong, the page of the row (from 0)
    };

    explicit PDFAppPrepareTableModel(PDFScanPreparationSession* session, QObject* parent);
    virtual ~PDFAppPrepareTableModel() override;

    virtual int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    virtual int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    virtual QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    virtual QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
    virtual Qt::ItemFlags flags(const QModelIndex& index) const override;
    virtual bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override;
    virtual void sort(int column, Qt::SortOrder order = Qt::AscendingOrder) override;

    /// The page of a row (-1 for an invalid row) and the row of a page (-1 for a page without one)
    PDFInteger getPage(int row) const;
    int getRow(PDFInteger pageIndex) const;

    int getSortColumn() const { return m_sortColumn; }
    Qt::SortOrder getSortOrder() const { return m_sortOrder; }

    /// The revision of the rows (the session's at the last reset)
    quint64 getRevision() const { return m_revision; }

    /// The sorts made since the creation (tests: no sort per pageChanged)
    int getSortCount() const { return m_sortCount; }

    /// The lock of the detection (PDFAppPrepareTableView::setEditLocked): no cell is editable, setData refuses with
    /// \p reason (editResult)
    void setEditLocked(bool isLocked, const QString& reason);
    bool isEditLocked() const { return m_isEditLocked; }

    /// The texts of a cell of the frame (pure: from the values of the page)
    static QString getCellText(Column column, PDFInteger pageIndex, const PDFScanPreparationPageFacts& facts, const PDFScanPreparationPageSettings& settings);

    /// The cell for a screen reader: its text, a cell with a dash or without a text says its state in words ("not
    /// detected yet", "no detected skew", "not straightened", "no warnings")
    static QString getCellAccessibleText(Column column, PDFInteger pageIndex, const PDFScanPreparationPageFacts& facts, const PDFScanPreparationPageSettings& settings);

    /// "1.21°" (two decimals, PDFAppLocale)
    static QString formatAngle(double angle);

    /// The class of a page: "scan", "text", "other", "–" before the detection
    static QString getClassText(const PDFScanPreparationPageFacts& facts);

    /// The warnings of a page in the order of PDFScanPreparationWarning, joined by "; "
    static QString getWarningsText(quint32 warnings);

    /// The cell and the tooltip of the column Warnings: the warnings of the page and, last, the sentence of its detection
    /// (PDFScanPreparationPageFacts::detectionNote, R13a-14), joined by "; "
    static QString getPageWarningsText(const PDFScanPreparationPageFacts& facts);

    /// The title of a column ("Detected skew") and its name in the status ("detected skew")
    static QString getColumnTitle(Column column);
    static QString getColumnStatusName(Column column);

Q_SIGNALS:
    /// A value of the applied skew was refused (\p reason: the text of the outcome of the session); empty = the
    /// last edit was written
    void editResult(const QString& reason);

    /// The rows were sorted again (by the user or by a new revision)
    void sorted();

private:
    void onRevisionChanged();
    void onPageChanged(qint64 pageIndex);
    void onPagesChanged();

    /// The identity order of the pages of the session
    void resetRows();

    /// Sorts m_order by the sort column (one pass over the pages) and makes m_rows again
    void sortRows();

    QPointer<PDFScanPreparationSession> m_session;
    std::vector<PDFInteger> m_order;    ///< The page of every row
    std::vector<int> m_rows;            ///< The row of every page
    quint64 m_revision = 0;
    int m_sortColumn = PageColumn;
    Qt::SortOrder m_sortOrder = Qt::AscendingOrder;
    int m_sortCount = 0;
    bool m_isEditLocked = false;
    QString m_lockReason;
};

/// The tree of the table: F2 (the edit key) edits the applied skew of the current row whatever cell is
/// current (the rows are selected whole); Ctrl+Left / Ctrl+Right sort by the previous / next column,
/// Ctrl+Up / Ctrl+Down ascending / descending (the header is not reached by the keyboard)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPrepareTableTree : public PDFTreeView
{
    Q_OBJECT

private:
    using BaseClass = PDFTreeView;

public:
    explicit PDFAppPrepareTableTree(QWidget* parent);
    virtual ~PDFAppPrepareTableTree() override;

    using BaseClass::edit;

    /// The open editor of the applied skew commits what the user typed (as Enter: the write of the model, a refusal is
    /// its editResult) and closes; nothing without an open editor (R13c-3: "Prepare Pages" runs with the typed value).
    /// The write runs foreign code: the caller re-reads its state after the call.
    void commitOpenEditor();

protected:
    virtual bool edit(const QModelIndex& index, EditTrigger trigger, QEvent* event) override;
    virtual void keyPressEvent(QKeyEvent* event) override;
};

/// THE TABLE VIEW OF PREPARE SCANNED PAGES (frame convert-prepare-scans-table, r1.2): the table of the
/// pages (PDFAppPrepareTableModel in PDFAppPrepareTableTree) and the note under it ("Sort by any
/// column; the applied skew can be edited in the table. Checked pages share the settings via Copy to
/// checked."), the reason of a refused edit under the note. A self-contained piece: constructed with a
/// session, shown in any parent, retired at any moment; it knows nothing of the page of the tool.
///
/// THE CURRENT PAGE: the selected row. getCurrentPage / setCurrentPage / currentPageChanged - the
/// package WIRE binds them to the current page of the tool page. A change by the user (mouse,
/// keyboard) is read from the event loop (PDFAppItemViewSignalRelay) and emitted by currentPageChanged
/// (emitted last); setCurrentPage selects the row and emits nothing. A new revision keeps the current
/// page when the revision still has it.
///
/// THE STATUS: getStatusText "Table view · sorted by detected skew"; statusTextChanged from the event
/// loop after a sort. The keyboard reaches everything: the rows by the arrows, the edit by F2 (Enter
/// commits, Esc cancels), the sort by Ctrl and the arrows. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPrepareTableView : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppPrepareTableView(PDFScanPreparationSession* session, QWidget* parent);
    virtual ~PDFAppPrepareTableView() override;

    static constexpr int PAGE_COLUMN_WIDTH = 100;
    static constexpr int VALUE_COLUMN_WIDTH = 110;
    static constexpr double EDITOR_RANGE = 90.0;    ///< The bound of the editor (the session checks the angle)

    PDFInteger getCurrentPage() const { return m_currentPage; }
    void setCurrentPage(PDFInteger pageIndex);

    /// "Table view · sorted by detected skew" (frame r1.2)
    QString getStatusText() const;

    /// The note under the table (frame r1.2)
    static QString getNoteText();

    PDFAppPrepareTableModel* getModel() const { return m_model.data(); }
    PDFAppPrepareTableTree* getTree() const { return m_tree.data(); }

    /// The reason of the last refused edit (empty = none)
    QString getRefusalText() const;

    /// An open editor of the applied skew commits (PDFAppPrepareTableTree::commitOpenEditor; R13c-3)
    void commitOpenEditor();

    /// THE LOCK OF THE DETECTION of the page of the tool (R13c-10, PDFAppToolGUIPrepareScans::isOwnRunActive, given by
    /// the GUI at every detectionStateChanged): while locked the applied skew is not editable (no editor opens) and a
    /// value of an editor opened before is refused with \p reason (the refusal under the table). Unlocked by default.
    void setEditLocked(bool isLocked, const QString& reason);

Q_SIGNALS:
    /// The user selected another page (from the event loop)
    void currentPageChanged(qint64 pageIndex);

    /// getStatusText changed (from the event loop)
    void statusTextChanged();

private:
    void onCurrentChanged();
    void onModelReset();
    void onSorted();
    void onStatusQueued();
    void onEditResult(const QString& reason);

    /// Selects the row of the current page (no emission)
    void selectCurrentRow();

    QPointer<PDFAppPrepareTableModel> m_model;
    QPointer<PDFAppPrepareTableTree> m_tree;
    QPointer<PDFAppItemViewSignalRelay> m_relay;
    QPointer<PDFLabel> m_noteLabel;
    QPointer<PDFLabel> m_refusalLabel;
    PDFInteger m_currentPage = -1;
    bool m_isStatusQueued = false;
};

}   // namespace pdf

#endif // PDFAPPPREPARETABLE_H
