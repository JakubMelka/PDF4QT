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

#ifndef PDFAPPOCRPAGELIST_H
#define PDFAPPOCRPAGELIST_H

#include "pdfappglobal.h"
#include "pdfappocrpagedelegate.h"
#include "pdfappocrpageselection.h"
#include "pdffluentwidgets.h"
#include "pdfglobal.h"
#include "pdfocrrunplanner.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QSize>
#include <QWidget>

#include <map>
#include <set>
#include <vector>

namespace pdf
{

class PDFAppOcrWorkspace;

/// THE PAGES OF THE HELD REVISION AS A LIST MODEL (frame convert-ocr, left panel, item 4): one row
/// per page, never a widget per page. The model reads the state of the document
/// (PDFOCRDocumentState) and the facts of the page pass (PDFOCRPagePass::getPageFacts) - it keeps
/// nothing of a page but what its rows need now: the count of the rows, the pages of a filter, the
/// forecast of the pages the plan skips and the counts of the chips.
///
/// O1: the title of a row ("Page 12") and the index of its page. O2 (the feature PageDetails) adds
/// the row of PDFAppOcrPageTexts (RowRole) - the check state (Qt::CheckStateRole over
/// PDFOCRDocumentState::getCheckedPages, written back by setData), the thumbnail
/// (PDFComponentRoles::PixmapRole, asked only for the visible rows: setVisibleRows), the tooltip, the
/// accessible text with the page, its state and its check. The roles of O1 stay.
///
/// THE FILTER (the chips, frame 9): under a chip other than All the rows are only the pages of the
/// chip; the pages of the chips and their counts are computed at most once per turn of the event loop
/// (the workspace's changed()), linear in the pages; a list whose rows have not changed is not reset.
///
/// THE FORECAST: the kept plan of the checked pages of the workspace (PDFAppOcrWorkspace::getRunPlan -
/// the one planning of the tool, W03, the plan the confirm button starts; the model plans nothing)
/// says which pages will be skipped and why - the detail "Skipped · visible text" and the chip "Will
/// be skipped". An unchecked page is not in the plan: it has no forecast and the chip does not count
/// it (unlike frame 8: one plan wins over the count of the frame).
///
/// A new revision resets the model; a change of one page (PDFOCRDocumentState::pageChanged, the page
/// pass's pageReady / thumbnailReady) is a dataChanged of its row, a bulk change one dataChanged of all
/// rows. data() is constant in the page count; nothing of it is created per page in advance.
///
/// The state, the page pass and the workspace are outside of the subtree of the model (children of the
/// workspace): their signals are connected by PDFDeferredDeletion::connect.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPageListModel : public QAbstractListModel
{
    Q_OBJECT

private:
    using BaseClass = QAbstractListModel;

public:
    enum Role
    {
        PageIndexRole = Qt::UserRole + 1,   ///< qlonglong, the index of the page from 0
        RowRole = Qt::UserRole + 2          ///< PDFAppOcrPageRow, what the delegate draws
    };

    /// The counts of the chips and of the status line
    struct Counts
    {
        int skipped = 0;        ///< Pages the plan skips ("Will be skipped")
        int attention = 0;      ///< Skipped, without text, failed or outdated pages ("Attention")
        int toReview = 0;       ///< Pages with words to review
        int done = 0;           ///< Pages with a result Done or No text ("45 done")

        bool operator==(const Counts&) const = default;
    };

    explicit PDFAppOcrPageListModel(PDFAppOcrWorkspace* workspace, QObject* parent);
    virtual ~PDFAppOcrPageListModel() override;

    virtual int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    virtual QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    virtual bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override;
    virtual Qt::ItemFlags flags(const QModelIndex& index) const override;

    /// The row of a page; invalid for a page the revision does not have (or the filter leaves out)
    QModelIndex getIndex(PDFInteger pageIndex) const;

    /// The page of a row; -1 for an invalid index
    PDFInteger getPageIndex(const QModelIndex& index) const;

    /// "Page 12" (the number by PDFAppLocale)
    static QString getPageText(PDFInteger pageIndex);

    /// The row of the page (what the delegate draws), built from the facts now
    PDFAppOcrPageRow getRow(PDFInteger pageIndex) const;

    /// Checks or unchecks the pages by hand (Space on the list, a check box): one change of the state;
    /// pages that cannot be checked now (in work, the apply runs) are left out. Emits checkedByHand last.
    void setPagesChecked(const std::vector<PDFInteger>& pages, bool isChecked);

    /// The page can be checked or unchecked now (not in work, the apply does not run)
    bool isPageCheckable(PDFInteger pageIndex) const;

    /// The forecast of the page in the plan over all pages (nullptr = the plan says nothing special)
    const PDFOCRRunPagePlan* getForecast(PDFInteger pageIndex) const;

    /// The pages of a chip (computed with the counts); All = none listed
    const std::vector<PDFInteger>& getChipPages(PDFAppOcrPageSelectionData::ListFilter filter) const;

    const Counts& getCounts() const { return m_counts; }

    /// The filter of the rows (the chips); the list is reset when its rows change
    PDFAppOcrPageSelectionData::ListFilter getListFilter() const { return m_listFilter; }
    void setListFilter(PDFAppOcrPageSelectionData::ListFilter filter);

    /// The rows the view shows now (inclusive; -1 = none) and the size of a thumbnail in device pixels:
    /// the page pass computes thumbnails only for their pages (PDFOCRPagePass::setVisiblePages)
    void setVisibleRows(int firstRow, int lastRow, QSize thumbnailSize);
    const std::vector<PDFInteger>& getVisiblePages() const { return m_visiblePages; }

    /// The counts and the pages of the chips again now (normally once per turn of the event loop)
    void updateFacts();

    /// How many rows were built (RowRole, the tooltip, the accessible text, the check state) - the
    /// bound of the list of 2 000 pages: one viewport reads the rows it shows, not the document
    quint64 getRowReadCount() const { return m_rowReadCount; }

    /// How many result pages updateFacts read since the model was made (R11a-4: only the pages
    /// changed since the last update are read; their words never - the words to review are the
    /// counts of the cursor)
    quint64 getFactsPageReadCount() const { return m_factsPageReadCount; }

Q_SIGNALS:
    /// The counts or the pages of the chips have changed
    void countsChanged();

    /// Pages were checked or unchecked by hand (setData, setPagesChecked); emitted after the state
    void checkedByHand(qint64 firstPage, int count, bool isChecked);

private:
    void onRevisionChanged();
    void onPageChanged(qint64 pageIndex);
    void onPagesChanged();
    void onStatePageChanged(qint64 pageIndex);
    void onStatePagesChanged();
    void onCurrentPageChanged();
    void onWorkspaceChanged();
    void onRunProgressChanged();

    /// The rows of the filter (identity under All)
    std::vector<PDFInteger> computeRows() const;

    /// Two entries of the forecast say the same to a row
    static bool isSameForecast(const std::pair<const PDFInteger, PDFOCRRunPagePlan>& left, const std::pair<const PDFInteger, PDFOCRRunPagePlan>& right);

    void updateRows();
    void emitAllChanged();

    QPointer<PDFAppOcrWorkspace> m_workspace;
    int m_rowCount = 0;
    PDFInteger m_pageCount = 0;
    bool m_isFiltered = false;
    std::vector<PDFInteger> m_rows;                         ///< The pages of the rows under a filter, ascending
    PDFAppOcrPageSelectionData::ListFilter m_listFilter = PDFAppOcrPageSelectionData::ListFilter::All;
    std::map<PDFInteger, PDFOCRRunPagePlan> m_forecast;     ///< Pages the plan skips, reduces or recognizes for export only (at most the pages)
    std::set<PDFInteger> m_conflictPages;                   ///< Pages the plan names with overlapping regions (stage O4, frame 45)
    std::vector<PDFInteger> m_chipPages[4];                 ///< The pages of the chips by ListFilter (All empty)
    Counts m_counts;
    std::vector<PDFInteger> m_visiblePages;
    QSize m_thumbnailSize;
    PDFInteger m_currentPage = -1;
    mutable quint64 m_rowReadCount = 0;

    /// The facts of the result pages the chips need, kept between the updates: a page is read
    /// again only when the state says it changed (bounded by the result pages)
    std::set<PDFInteger> m_donePages;
    std::set<PDFInteger> m_resultAttentionPages;
    std::set<PDFInteger> m_oldResultPages;
    bool m_areAllResultsOld = true;
    quint64 m_factsPageReadCount = 0;
};

/// THE LEFT PANEL OF RECOGNIZE TEXT (a part of the page; frame convert-ocr, sidebar-left).
///
/// O1 builds: the list of the pages (PDFAppOcrPageListModel in a PDFListView). The current row is
/// the current page of the workspace, both ways (the choice of a row reaches the workspace from
/// the event loop: PDFAppItemViewSignalRelay). The context menu of a row is the menu point
/// PDFAppOcrMenuPoint::PageRow (PDFAppOcrWorkspace::openMenu; no contribution = no menu).
///
/// O2 builds (features PageSelection, PageDetails; frames 0, 7 - 11, 50 - 58, 117):
///  - getSelectionSlot() holds PDFAppOcrPageSelection (the page selection, Check Pages, the chips);
///  - getFooterSlot() holds the footer label ("3 of 48 pages will be skipped" under a chip);
///  - the rows are drawn by PDFAppOcrPageDelegate (thumbnail, check box, pill, detail, "…" button) in a
///    PDFAppOcrPageListView with extended selection (Shift / Ctrl as an item view; Space toggles the
///    checks of the selected rows, the menu key opens the row menu); the selected rows are the pages of
///    the mode Selected; the visible rows ask the page pass for their thumbnails (once per turn of the
///    event loop after a scroll or a resize);
///  - the row menu gets the O2 entries (pdfappocrpagemenu.h), the "…" button of a row opens it.
///
/// The widget fills the side panel (a vertical stretch, as PDFAppToolSidePanel::setContent reads
/// it).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPageListPart : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppOcrPageListPart(PDFAppOcrWorkspace* workspace, QWidget* parent);
    virtual ~PDFAppOcrPageListPart() override;

    /// Declares the features this part builds (PageList; O2: PageSelection, PageDetails) and adds the
    /// entries of the row menu
    static void registerPart();

    PDFAppOcrPageListModel* getModel() const { return m_model; }
    PDFListView* getView() const { return m_view.data(); }
    QWidget* getSelectionSlot() const { return m_selectionSlot.data(); }
    QWidget* getFooterSlot() const { return m_footerSlot.data(); }

    /// The controls of O2 (nullptr while PageSelection is not built)
    PDFAppOcrPageSelection* getSelection() const { return m_selection.data(); }
    PDFLabel* getFooter() const { return m_footer.data(); }
    PDFAppOcrPageDelegate* getDelegate() const { return m_delegate.data(); }

    /// The pages of the selected rows, ascending
    std::vector<PDFInteger> getSelectedPages() const;

    /// Commits what the user has typed and not confirmed yet (the range field of the page selection,
    /// PDFAppOcrPageSelection::commitPendingValues). The checks of the state are the last thing
    /// changed: the caller re-checks itself afterwards.
    void commitPendingValues();

protected:
    virtual void resizeEvent(QResizeEvent* event) override;
    virtual void showEvent(QShowEvent* event) override;

private:
    void onCurrentRowChanged();
    void onSelectionChanged();
    void onCurrentPageChanged();
    void onModelReset();

    /// The rows of the selection of the list (PDFAppOcrPageSelectionData::listSelection) selected again in the view
    /// after a reset of the model, with the signals of the selection model blocked (the relay reports no change: the
    /// selection of the user is the same, the visible selection and the checks agree); a page without a row (a
    /// chip, the filtered rows) stays in the selection of the list
    void reselectListSelection();
    void onContextMenuRequested(const QPoint& position);
    void onDelegateAction(const QModelIndex& index, int action);
    void onCheckToggleRequested();
    void onCheckedByHand(qint64 firstPage, int count, bool isChecked);
    void onViewportChanged();
    void onVisibleRowsQueued();

    QPointer<PDFAppOcrWorkspace> m_workspace;
    PDFAppOcrPageListModel* m_model = nullptr;      ///< A child
    QPointer<PDFListView> m_view;
    QPointer<QWidget> m_selectionSlot;
    QPointer<QWidget> m_footerSlot;
    QPointer<PDFAppOcrPageSelection> m_selection;
    QPointer<PDFLabel> m_footer;
    QPointer<PDFAppOcrPageDelegate> m_delegate;
    quint64 m_shownRevision = 0;                    ///< The revision whose rows the view shows (a reset of another revision is not a filter)
    bool m_isVisibleRowsQueued = false;
};

}   // namespace pdf

#endif // PDFAPPOCRPAGELIST_H
