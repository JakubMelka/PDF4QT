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

#ifndef PDFAPPSCANLIST_H
#define PDFAPPSCANLIST_H

#include "pdfappglobal.h"
#include "pdfappscanedits.h"
#include "pdfappscanworkspace.h"
#include "pdfapptooldragsource.h"
#include "pdfapptoolmergemodel.h"
#include "pdfapptoolmergeview.h"
#include "pdfapptoolpanelparts.h"
#include "pdfappworkspace.h"

#include "pdfcomponentdelegates.h"
#include "pdffluentwidgets.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QPushButton>
#include <QRect>
#include <QSize>
#include <QWidget>

#include <optional>
#include <vector>

class QMenu;
class QTimer;

namespace pdf
{

/// The scanned pages as a list model: a row per page, a value of the workspace (copies share the thumbnails). A change of
/// the pages is told as what it is - removed rows, another order, new rows - so the view keeps its place, its focus and
/// its selection. Behind the pages may be one row more, the page the scanner works on (it is no page yet: it cannot be
/// selected).
///
/// Roles: Qt::DisplayRole the number of the page, Qt::AccessibleTextRole "Page 3 of 12, blank",
/// PDFComponentRoles::PixmapRole the thumbnail with the turn of the user in the size of the slot (kept in QPixmapCache),
/// TagTextRole and WorkRole. Bounds: every function is at most n log n in the pages. GUI thread only.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanPageModel : public QAbstractListModel
{
    Q_OBJECT

private:
    using BaseClass = QAbstractListModel;

public:
    enum Role
    {
        TagTextRole = PDFComponentRoles::LastRole + 0x200,  ///< QString: the badge in the middle of the page ("Blank", "Scanning"), empty = none
        WorkRole                                            ///< bool: the scanner works on this page (it is drawn muted)
    };

    explicit PDFAppScanPageModel(QObject* parent);
    virtual ~PDFAppScanPageModel() override;

    void setPages(const std::vector<PDFAppScanPageItem>& pages);
    int getPageCount() const { return int(m_pages.size()); }

    /// The page of the row, 0 for the page in work and an invalid row; the row of the page, -1 = none
    quint64 getPageId(int row) const;
    int getRow(quint64 pageId) const;

    /// What the scanner works on: a new page behind the last one (\p isNewPage) or the page it replaces (0 = none)
    void setWork(bool isNewPage, quint64 replacedPageId);
    bool hasNewPage() const { return m_hasNewPage; }

    /// The size of the thumbnails in logical pixels and the device pixel ratio of the view
    void setPictureSize(const QSize& size, qreal devicePixelRatio);

    virtual int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    virtual QVariant data(const QModelIndex& index, int role) const override;
    virtual Qt::ItemFlags flags(const QModelIndex& index) const override;

private:
    /// Tells that the numbers, the texts and the pictures of all rows may have changed
    void emitAllChanged();

    QString getAccessibleText(int row) const;
    QPixmap getPicture(const PDFAppScanPageItem& item) const;

    std::vector<PDFAppScanPageItem> m_pages;
    QSize m_pictureSize = QSize(108, 148);
    qreal m_devicePixelRatio = 1.0;
    quint64 m_replacedPageId = 0;
    bool m_hasNewPage = false;
};

/// A page of the list (convert-scan-scanned): the Thumbnail item of the design (124 x 183) and, in the middle of the page,
/// the badge of TagTextRole (convert-scan-blank-pages); the page in work is muted
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanPageDelegate : public PDFThumbnailDelegate
{
    Q_OBJECT

private:
    using BaseClass = PDFThumbnailDelegate;

public:
    /// Least distance of the badge from the edges of the page
    static constexpr int TAG_INSET = 4;

    /// The veil over the page in work, in the color of the panel
    static constexpr double WORK_OPACITY = 0.65;

    explicit PDFAppScanPageDelegate(QObject* parent);
    virtual ~PDFAppScanPageDelegate() override;

    /// The badge of the page in the rectangle of the item, empty = none
    QRectF getTagRect(const QRectF& itemRect, const QModelIndex& index) const;

protected:
    virtual void paintItem(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index, const PDFComponentPainter::State& state) const override;
};

/// The grid of the pages: PDFListView in the icon mode, the tiles 8 / 6 apart from the leading edge. The selection is the
/// one of Qt (a click, Ctrl, Shift, the arrows, Home, End, Page Up / Down); the view adds
///  - the drag of the selected pages: a line at the target, the scroll at the edge, Esc ends it (IPDFAppToolDragSource),
///  - the keys of PDFAppScanEdits::getKeyGroups before the shortcuts of the window,
///  - its height for the hint below the pages (contentHeightChanged).
///
/// The signals say what the user wants, from the event loop: a slot may delete the view. The scroll bar has its own strip
/// behind the tiles, whether it is shown or not: the columns do not change by it.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanPageView : public PDFListView, public IPDFAppToolDragSource
{
    Q_OBJECT

private:
    using BaseClass = PDFListView;

public:
    /// Gaps of the tiles (convert-scan-scanned)
    static constexpr int GAP_X = 8;
    static constexpr int GAP_Y = 6;

    /// The line of the target of a drag
    static constexpr int DROP_LINE = 2;

    /// Distance from the edge, where a drag scrolls, the step and the interval of the scroll (ms)
    static constexpr int AUTO_SCROLL_MARGIN = 24;
    static constexpr int AUTO_SCROLL_STEP = 16;
    static constexpr int AUTO_SCROLL_INTERVAL = 30;

    explicit PDFAppScanPageView(PDFAppScanEdits* edits, QWidget* parent);
    virtual ~PDFAppScanPageView() override;

    /// Size of a tile (the grid adds the gaps)
    void setTileSize(const QSize& size);

    /// The number of the rows, which are pages (a drop goes at most behind them)
    void setPageCount(int count) { m_pageCount = count; }

    /// The pages can be moved (false ends a drag)
    void setEditable(bool isEditable);

    /// The selected rows are exactly these (sorted)
    bool isSelection(const std::vector<int>& rows) const;
    std::vector<int> getSelectedRows() const;

    /// Selects the rows (sorted); the current item stays
    void selectRows(const std::vector<int>& rows);

    /// The place of a drop at the position of the viewport: the pages go before the row (the number of the pages = the
    /// end); the line is where it is shown
    struct DropTarget
    {
        int row = 0;
        QRect line;
    };
    DropTarget getDropTarget(const QPoint& position) const;

    /// The last row is in the view (true without a row): the user looks at the end of the pages
    bool isEndVisible() const;

    /// Lays the tiles out now, so the scroll bar has its range
    void layoutNow() { executeDelayedItemsLayout(); }

    virtual bool isToolDragActive() const override { return m_gesture.isDragging(); }
    virtual void cancelToolDrag() override;

Q_SIGNALS:
    /// A key of a command (PDFAppScanEdits::Command)
    void commandRequested(int command);

    /// The selected pages are dropped before the row
    void moveRequested(int targetRow);

    /// The menu of the selected pages at the global position
    void contextMenuRequested(const QPoint& globalPosition);

    void contentHeightChanged(int height);

protected:
    virtual bool event(QEvent* event) override;
    virtual void paintEvent(QPaintEvent* event) override;
    virtual void hideEvent(QHideEvent* event) override;
    virtual void changeEvent(QEvent* event) override;
    virtual void mousePressEvent(QMouseEvent* event) override;
    virtual void mouseMoveEvent(QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QMouseEvent* event) override;
    virtual void keyPressEvent(QKeyEvent* event) override;
    virtual void contextMenuEvent(QContextMenuEvent* event) override;
    virtual void updateGeometries() override;

    /// Left and Right are mirrored in a right-to-left layout, the page in work is no target
    virtual QModelIndex moveCursor(CursorAction cursorAction, Qt::KeyboardModifiers modifiers) override;

private:
    void emitCommand(int command);
    void emitMove(int targetRow);
    void emitContextMenu(const QPoint& globalPosition);
    void emitContentHeight();
    void onAutoScroll();
    void updateDrag(const QPoint& position);
    void updateScrollBarPlace();

    /// The key of the group of the edits (id -1 = of Qt); std::nullopt = none
    std::optional<PDFAppToolKey> findKey(const QKeyEvent* event) const;

    QPointer<PDFAppScanEdits> m_edits;
    QPointer<QTimer> m_autoScrollTimer;
    PDFAppToolMergeDragGesture m_gesture;
    QPoint m_dragPosition;
    QSize m_tileSize;
    int m_pageCount = 0;
    int m_autoScrollDelta = 0;
    int m_contentHeight = -1;               ///< The last one, which was told
    bool m_isContentHeightQueued = false;
    bool m_isEditable = false;
};

/// THE LEFT PANEL "Scanned pages" of Scan to PDF (package S4; the frames convert-scan-scanned, -scanning, -blank-pages,
/// -page): the thumbnails in a grid with their numbers, the selection, the drag, the keys and the menu of a page.
///
/// It reads PDFAppScanWorkspace (getPages, the selection) and follows pagesChanged, selectionChanged and stateChanged;
/// a click calls setSelection, a command PDFAppScanEdits. It is made again after a change of the language, so it keeps
/// nothing of the user itself.
///
/// The workspace has always a current page, which is selected: a click beside the pages leaves it selected, the focus of
/// the view (Ctrl + an arrow) may be on another page.
///
/// The scroll position: a command and Undo show the current page; the pages of a scan scroll only when the user looks at
/// the end of the list, their selection never.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanPageList : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppScanPageList(PDFAppScanWorkspace* workspace, PDFAppScanEdits* edits, QWidget* parent);
    virtual ~PDFAppScanPageList() override;

    /// "10 pages, 3 blank · 300 dpi, color"; what differs among the pages is left out
    static QString getSummaryText(const std::vector<PDFAppScanPageItem>& pages);

    /// The menu of the selected pages (it deletes itself, when it closes)
    QMenu* createContextMenu();

    PDFAppScanPageView* getView() const { return m_view.data(); }
    PDFAppScanPageModel* getModel() const { return m_model.data(); }
    PDFAppScanPageDelegate* getDelegate() const { return m_delegate.data(); }
    PDFAppToolPanelHeader* getHeader() const { return m_header.data(); }
    QPushButton* getRemoveBlankPagesButton() const { return m_removeBlankPagesButton.data(); }
    PDFAppParagraph* getHint() const { return m_hint.data(); }

protected:
    virtual bool event(QEvent* event) override;
    virtual void resizeEvent(QResizeEvent* event) override;

private:
    void fitRemoveBlankPagesButton();
    void onPagesChanged();
    void onSelectionChanged();
    void onStateChanged();
    void onViewSelectionChanged();
    void onRemoveBlankPagesClicked();
    void onMenuTriggered(QAction* action);
    void onMoveRequested(int targetRow);
    void onContextMenuRequested(const QPoint& globalPosition);
    void onContentHeightChanged(int height);
    void executeCommand(int command);

    void updateTexts();
    void updateWork();

    /// The view shows the selection of the workspace, its focus goes to the current page
    void selectInView();
    void updatePictureSize();

    QPointer<PDFAppScanWorkspace> m_workspace;
    QPointer<PDFAppScanEdits> m_edits;
    QPointer<PDFAppToolPanelHeader> m_header;
    QPointer<QPushButton> m_removeBlankPagesButton;
    QPointer<PDFAppScanPageModel> m_model;
    QPointer<PDFAppScanPageView> m_view;
    QPointer<PDFAppScanPageDelegate> m_delegate;
    QPointer<PDFAppParagraph> m_hint;
    bool m_isSelectedByView = false;        ///< The workspace is taking the selection of the view
};

}   // namespace pdf

#endif // PDFAPPSCANLIST_H
