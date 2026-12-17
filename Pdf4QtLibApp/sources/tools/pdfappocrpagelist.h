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
#include "pdffluentwidgets.h"
#include "pdfglobal.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QWidget>

namespace pdf
{

class PDFAppOcrWorkspace;

/// THE PAGES OF THE HELD REVISION AS A LIST MODEL (frame convert-ocr, left panel, item 4): one row
/// per page, never a widget per page. The model reads the state of the document
/// (PDFOCRDocumentState) and, from stage O2, the facts of the page pass (PDFOCRPagePass::
/// getPageFacts) - it keeps nothing of its own but the count of the rows.
///
/// O1: the title of a row ("Page 12") and the index of its page. Stage O2 (the feature
/// PageDetails) ADDS roles - the check state (Qt::CheckStateRole over PDFOCRDocumentState::
/// getCheckedPages), the thumbnail, the detail line, the pill, the own-settings tag - and the
/// delegate that draws them; the roles of O1 stay.
///
/// A new revision resets the model; a change of one page (PDFOCRDocumentState::pageChanged) is a
/// dataChanged of its row, a bulk change (pagesChanged) one dataChanged of all rows. data() is
/// constant in the page count.
///
/// The state is outside of the subtree of the model (a child of the workspace): its signals are
/// connected by PDFDeferredDeletion::connect.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPageListModel : public QAbstractListModel
{
    Q_OBJECT

private:
    using BaseClass = QAbstractListModel;

public:
    enum Role
    {
        PageIndexRole = Qt::UserRole + 1    ///< qlonglong, the index of the page from 0
    };

    explicit PDFAppOcrPageListModel(PDFAppOcrWorkspace* workspace, QObject* parent);
    virtual ~PDFAppOcrPageListModel() override;

    virtual int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    virtual QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;

    /// The row of a page; invalid for a page the revision does not have
    QModelIndex getIndex(PDFInteger pageIndex) const;

    /// The page of a row; -1 for an invalid index
    PDFInteger getPageIndex(const QModelIndex& index) const;

    /// "Page 12" (the number by PDFAppLocale)
    static QString getPageText(PDFInteger pageIndex);

private:
    void onRevisionChanged();
    void onPageChanged(qint64 pageIndex);
    void onPagesChanged();

    QPointer<PDFAppOcrWorkspace> m_workspace;
    int m_rowCount = 0;
};

/// THE LEFT PANEL OF RECOGNIZE TEXT (a part of the page; frame convert-ocr, sidebar-left).
///
/// O1 builds: the list of the pages (PDFAppOcrPageListModel in a PDFListView). The current row is
/// the current page of the workspace, both ways (the choice of a row reaches the workspace from
/// the event loop: PDFAppItemViewSignalRelay). The context menu of a row is the menu point
/// PDFAppOcrMenuPoint::PageRow (PDFAppOcrWorkspace::openMenu; no contribution = no menu).
///
/// Places of later stages (each an empty widget with a vertical layout, hidden by
/// PDFAppOcrFeatures::apply until its feature is built; the stage fills it from its own file,
/// reached by the getter):
///  - getSelectionSlot(): the page selection "Pages" (All · Current · Selected · Range, "Only",
///    the status line), "Check Pages" and the filter chips - the feature PageSelection, stage O2;
///  - getFooterSlot(): the footer of the list ("… 38 more pages", "3 of 48 pages will be
///    skipped") - the feature PageSelection, stage O2.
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

    /// Declares the features this part builds (PDFAppOcrFeature::PageList)
    static void registerPart();

    PDFAppOcrPageListModel* getModel() const { return m_model; }
    PDFListView* getView() const { return m_view.data(); }
    QWidget* getSelectionSlot() const { return m_selectionSlot.data(); }
    QWidget* getFooterSlot() const { return m_footerSlot.data(); }

private:
    void onCurrentRowChanged();
    void onCurrentPageChanged();
    void onContextMenuRequested(const QPoint& position);

    QPointer<PDFAppOcrWorkspace> m_workspace;
    PDFAppOcrPageListModel* m_model = nullptr;      ///< A child
    QPointer<PDFListView> m_view;
    QPointer<QWidget> m_selectionSlot;
    QPointer<QWidget> m_footerSlot;
};

}   // namespace pdf

#endif // PDFAPPOCRPAGELIST_H
