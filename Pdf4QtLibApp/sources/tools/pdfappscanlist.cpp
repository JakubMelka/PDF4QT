// pdfappscanlist.cpp | Pdf4QtLibApp/sources/tools/pdfappscanlist.cpp | rev 1.8.0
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

#include "pdfappscanlist.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfapplocale.h"
#include "pdfapppagelayout.h"
#include "pdfappscanstates.h"
#include "pdfappscantexts.h"
#include "pdfdeferreddeletion.h"
#include "pdfimagescaling.h"
#include "pdfpainterutils.h"
#include "pdfstylepainter.h"
#include "pdfthemefonts.h"
#include "pdfthemeiconengine.h"
#include "pdfthememanager.h"
#include "pdfwidgetstyleproperties.h"

#include <QAction>
#include <QContextMenuEvent>
#include <QItemSelection>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmapCache>
#include <QScrollBar>
#include <QTimer>
#include <QTransform>
#include <QWidgetItem>
#include <QVBoxLayout>

#include <algorithm>
#include <map>
#include <set>

namespace pdf
{

/// The place of the grid in the layout of the list. Qt puts a tile in the middle of its cell and leaves the gap of the
/// lines also below the last one: the grid is larger than its place by these gaps, so the first tile begins at the
/// leading edge and the hint follows the last tile. At the trailing side the grid reaches to the edge of the list.
class PDFAppScanPageViewItem : public QWidgetItem
{
private:
    using BaseClass = QWidgetItem;

public:
    explicit PDFAppScanPageViewItem(QWidget* widget) : BaseClass(widget) { }

    static constexpr int LEADING = PDFAppScanPageView::GAP_X / 2;
    static constexpr int TRAILING = 2;      ///< The margin of the list
    static constexpr int BOTTOM = PDFAppScanPageView::GAP_Y;

    virtual QSize sizeHint() const override { return getCellSize(BaseClass::sizeHint()); }
    virtual QSize minimumSize() const override { return getCellSize(BaseClass::minimumSize()); }
    virtual QSize maximumSize() const override { return getCellSize(BaseClass::maximumSize()); }

    virtual void setGeometry(const QRect& rect) override
    {
        // Not by the base class: it would put a widget larger than the cell into its middle
        if (isEmpty())
        {
            return;
        }
        const bool isRightToLeft = wid->layoutDirection() == Qt::RightToLeft;
        wid->setGeometry(rect.adjusted(isRightToLeft ? -TRAILING : -LEADING, 0, isRightToLeft ? LEADING : TRAILING, BOTTOM));
    }

private:
    static QSize getCellSize(const QSize& size)
    {
        return QSize(qMax(0, size.width() - LEADING - TRAILING), qMax(0, size.height() - BOTTOM));
    }
};

// -------------------------------------------------------------- PDFAppScanPageModel

PDFAppScanPageModel::PDFAppScanPageModel(QObject* parent) :
    BaseClass(parent)
{

}

PDFAppScanPageModel::~PDFAppScanPageModel() = default;

void PDFAppScanPageModel::setPages(const std::vector<PDFAppScanPageItem>& pages)
{
    if (pages == m_pages)
    {
        return;
    }

    std::map<quint64, int> newRows;
    for (int i = 0; i < int(pages.size()); ++i)
    {
        newRows[pages[size_t(i)].id] = i;
    }

    // The pages which are gone, in runs from the end
    for (int last = int(m_pages.size()) - 1; last >= 0;)
    {
        if (newRows.contains(m_pages[size_t(last)].id))
        {
            --last;
            continue;
        }
        int first = last;
        while (first > 0 && !newRows.contains(m_pages[size_t(first - 1)].id))
        {
            --first;
        }
        beginRemoveRows(QModelIndex(), first, last);
        m_pages.erase(m_pages.begin() + first, m_pages.begin() + last + 1);
        endRemoveRows();
        last = first - 1;
    }

    // The pages which stay, in their new order
    std::vector<int> order;                 // The old row of each new row
    std::vector<std::pair<int, int>> keys;  // The place in the new list, the old row
    for (int i = 0; i < int(m_pages.size()); ++i)
    {
        keys.emplace_back(newRows[m_pages[size_t(i)].id], i);
    }
    if (!std::is_sorted(keys.cbegin(), keys.cend()))
    {
        std::sort(keys.begin(), keys.end());
        Q_EMIT layoutAboutToBeChanged();
        std::vector<PDFAppScanPageItem> ordered;
        std::vector<int> rowsOfOld(m_pages.size(), -1);
        for (const std::pair<int, int>& key : keys)
        {
            rowsOfOld[size_t(key.second)] = int(ordered.size());
            ordered.push_back(m_pages[size_t(key.second)]);
        }
        m_pages = std::move(ordered);
        const QModelIndexList oldIndexes = persistentIndexList();
        QModelIndexList newIndexes;
        for (const QModelIndex& oldIndex : oldIndexes)
        {
            // The page in work stays the last row
            newIndexes << (size_t(oldIndex.row()) < rowsOfOld.size() ? index(rowsOfOld[size_t(oldIndex.row())]) : oldIndex);
        }
        changePersistentIndexList(oldIndexes, newIndexes);
        Q_EMIT layoutChanged();
    }

    // The new pages, in runs
    for (int first = 0; first < int(pages.size());)
    {
        if (size_t(first) < m_pages.size() && m_pages[size_t(first)].id == pages[size_t(first)].id)
        {
            ++first;
            continue;
        }
        const quint64 nextPageId = size_t(first) < m_pages.size() ? m_pages[size_t(first)].id : 0;
        int last = first;
        while (last + 1 < int(pages.size()) && pages[size_t(last + 1)].id != nextPageId)
        {
            ++last;
        }
        beginInsertRows(QModelIndex(), first, last);
        m_pages.insert(m_pages.begin() + first, pages.cbegin() + first, pages.cbegin() + last + 1);
        endInsertRows();
        first = last + 1;
    }

    // The turned and the replaced ones
    m_pages = pages;
    emitAllChanged();
}

void PDFAppScanPageModel::emitAllChanged()
{
    const int count = rowCount();
    if (count > 0)
    {
        Q_EMIT dataChanged(index(0), index(count - 1));
    }
}

quint64 PDFAppScanPageModel::getPageId(int row) const
{
    return row >= 0 && size_t(row) < m_pages.size() ? m_pages[size_t(row)].id : 0;
}

int PDFAppScanPageModel::getRow(quint64 pageId) const
{
    for (size_t i = 0; i < m_pages.size(); ++i)
    {
        if (m_pages[i].id == pageId)
        {
            return int(i);
        }
    }
    return -1;
}

void PDFAppScanPageModel::setWork(bool isNewPage, quint64 replacedPageId)
{
    if (isNewPage != m_hasNewPage)
    {
        const int row = int(m_pages.size());
        if (isNewPage)
        {
            beginInsertRows(QModelIndex(), row, row);
            m_hasNewPage = true;
            endInsertRows();
        }
        else
        {
            beginRemoveRows(QModelIndex(), row, row);
            m_hasNewPage = false;
            endRemoveRows();
        }
    }
    if (replacedPageId != m_replacedPageId)
    {
        m_replacedPageId = replacedPageId;
        emitAllChanged();
    }
}

void PDFAppScanPageModel::setPictureSize(const QSize& size, qreal devicePixelRatio)
{
    if (size != m_pictureSize || devicePixelRatio != m_devicePixelRatio)
    {
        m_pictureSize = size;
        m_devicePixelRatio = devicePixelRatio;
        emitAllChanged();
    }
}

int PDFAppScanPageModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : int(m_pages.size()) + (m_hasNewPage ? 1 : 0);
}

QVariant PDFAppScanPageModel::data(const QModelIndex& index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
    {
        return QVariant();
    }

    const size_t row = size_t(index.row());
    const bool isPage = row < m_pages.size();
    const bool isInWork = !isPage || m_pages[row].id == m_replacedPageId;
    switch (role)
    {
        case Qt::DisplayRole:
            return PDFAppLocale::formatNumber(index.row() + 1);

        case Qt::AccessibleTextRole:
            return getAccessibleText(index.row());

        case PDFComponentRoles::PixmapRole:
            return isPage ? QVariant(getPicture(m_pages[row])) : QVariant();

        case TagTextRole:
            if (isInWork)
            {
                return tr("Scanning");
            }
            return m_pages[row].page.isBlank() ? tr("Blank") : QString();

        case WorkRole:
            return isInWork;

        default:
            break;
    }
    return QVariant();
}

Qt::ItemFlags PDFAppScanPageModel::flags(const QModelIndex& index) const
{
    if (!index.isValid() || size_t(index.row()) >= m_pages.size())
    {
        return Qt::NoItemFlags;
    }
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemNeverHasChildren;
}

QString PDFAppScanPageModel::getAccessibleText(int row) const
{
    const QString number = PDFAppLocale::formatNumber(row + 1);
    if (size_t(row) >= m_pages.size())
    {
        return tr("Page %1 is being scanned").arg(number);
    }

    // The selection is the state of the item, a screen reader says it itself
    const PDFAppScanPageItem& item = m_pages[size_t(row)];
    QStringList parts = { tr("Page %1 of %2").arg(number, PDFAppLocale::formatNumber(qint64(m_pages.size()))) };
    if (item.page.isBlank())
    {
        parts << tr("blank");
    }
    switch (item.turn)
    {
        case PageRotation::None:
            break;
        case PageRotation::Rotate90:
            parts << tr("turned right");
            break;
        case PageRotation::Rotate180:
            parts << tr("turned upside down");
            break;
        case PageRotation::Rotate270:
            parts << tr("turned left");
            break;
    }
    if (item.id == m_replacedPageId)
    {
        parts << tr("a new scan replaces it");
    }
    return parts.join(tr(", "));
}

QPixmap PDFAppScanPageModel::getPicture(const PDFAppScanPageItem& item) const
{
    const QImage thumbnail = item.page.getThumbnail();
    if (thumbnail.isNull())
    {
        return QPixmap();
    }

    // The proportions are those of the page: the resolutions of a scanner may differ in x and y
    QSizeF pageSize = item.page.getPageSize();
    if (pageSize.isEmpty())
    {
        pageSize = thumbnail.size();
    }
    if (item.turn == PageRotation::Rotate90 || item.turn == PageRotation::Rotate270)
    {
        pageSize.transpose();
    }
    const QSizeF size = pageSize.scaled(QSizeF(m_pictureSize) * m_devicePixelRatio, Qt::KeepAspectRatio);
    const QSize pixels(qMax(1, qRound(size.width())), qMax(1, qRound(size.height())));

    const QString key = QStringLiteral("scannedPage/%1/%2/%3x%4/%5").arg(thumbnail.cacheKey()).arg(int(item.turn)).arg(pixels.width()).arg(pixels.height()).arg(m_devicePixelRatio);
    QPixmap pixmap;
    if (!QPixmapCache::find(key, &pixmap))
    {
        const QImage turned = item.turn == PageRotation::None ? thumbnail : thumbnail.transformed(QTransform().rotate(90.0 * int(item.turn)));
        pixmap = QPixmap::fromImage(PDFImageScaling::resize(turned, pixels));
        pixmap.setDevicePixelRatio(m_devicePixelRatio);
        QPixmapCache::insert(key, pixmap);
    }
    return pixmap;
}

// ----------------------------------------------------------- PDFAppScanPageDelegate

PDFAppScanPageDelegate::PDFAppScanPageDelegate(QObject* parent) :
    BaseClass(parent)
{

}

PDFAppScanPageDelegate::~PDFAppScanPageDelegate() = default;

QRectF PDFAppScanPageDelegate::getTagRect(const QRectF& itemRect, const QModelIndex& index) const
{
    const QString text = index.data(PDFAppScanPageModel::TagTextRole).toString();
    if (text.isEmpty())
    {
        return QRectF();
    }

    // In the middle of the page; a narrow page elides the text
    const QRectF page = PDFComponentPainter::getThumbnailItemPageRect(itemRect, getContent(index));
    const QSize size = PDFComponentPainter::getTagSize(PDFComponentPainter::Tag{ text });
    const qreal width = qMin<qreal>(size.width(), qMax<qreal>(0.0, page.width() - 2 * TAG_INSET));
    return QRectF(qRound(page.center().x() - width / 2.0), qRound(page.center().y() - size.height() / 2.0), width, size.height());
}

void PDFAppScanPageDelegate::paintItem(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index, const PDFComponentPainter::State& state) const
{
    BaseClass::paintItem(painter, option, index, state);

    const QRectF tag = getTagRect(option.rect, index);
    if (tag.isEmpty())
    {
        return;
    }

    const PDFPainterStateGuard guard(painter);
    painter->setRenderHint(QPainter::Antialiasing, true);
    if (index.data(PDFAppScanPageModel::WorkRole).toBool())
    {
        QColor veil = PDFThemeManager::getInstance()->getColor(PDFThemeColors::BgSidebar);
        veil.setAlphaF(float(WORK_OPACITY));
        painter->fillRect(PDFComponentPainter::getThumbnailItemPageRect(option.rect, getContent(index)), veil);
    }

    // The Tag of the design in its rest state: the tile is the control, not the tag
    const PDFComponentPainter::State tagState(QStyle::State_Enabled, option.direction);
    PDFComponentPainter::paintTag(painter, tag, PDFComponentPainter::Tag{ index.data(PDFAppScanPageModel::TagTextRole).toString() }, tagState);
}

// --------------------------------------------------------------- PDFAppScanPageView

PDFAppScanPageView::PDFAppScanPageView(PDFAppScanEdits* edits, QWidget* parent) :
    BaseClass(parent),
    m_edits(edits)
{
    PDFAppPanelWidgets::prepareView(this);
    setViewMode(QListView::IconMode);
    setMovement(QListView::Static);
    setFlow(QListView::LeftToRight);
    setWrapping(true);
    setResizeMode(QListView::Adjust);
    setLayoutMode(QListView::SinglePass);
    setUniformItemSizes(true);
    setSpacing(0);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setSelectionRectVisible(false);
    setDragEnabled(false);
    setAcceptDrops(false);

    // A move without the button ends a drag, whose release was lost
    setMouseTracking(true);
    viewport()->setMouseTracking(true);

    // The bar lies over a margin of the view of its extent
    PDFWidgetStyleProperties::set(this, PDFWidgetStyleProperties::OVERLAY_SCROLL_BARS);
    updateScrollBarPlace();

    m_autoScrollTimer = new QTimer(this);
    m_autoScrollTimer->setInterval(AUTO_SCROLL_INTERVAL);
    connect(m_autoScrollTimer.data(), &QTimer::timeout, this, &PDFAppScanPageView::onAutoScroll);
}

PDFAppScanPageView::~PDFAppScanPageView() = default;

void PDFAppScanPageView::updateScrollBarPlace()
{
    // The margins are not mirrored by Qt
    const int extent = PDFAppPanelWidgets::SCROLL_BAR_EXTENT;
    const bool isRightToLeft = layoutDirection() == Qt::RightToLeft;
    setViewportMargins(isRightToLeft ? extent : 0, 0, isRightToLeft ? 0 : extent, 0);
}

void PDFAppScanPageView::setTileSize(const QSize& size)
{
    m_tileSize = size;
    setGridSize(size + QSize(GAP_X, GAP_Y));
}

void PDFAppScanPageView::setEditable(bool isEditable)
{
    m_isEditable = isEditable;
    if (!isEditable)
    {
        cancelToolDrag();
    }
}

std::vector<int> PDFAppScanPageView::getSelectedRows() const
{
    std::vector<int> rows;
    if (const QItemSelectionModel* selection = selectionModel())
    {
        for (const QItemSelectionRange& range : selection->selection())
        {
            for (int row = range.top(); row <= qMin(range.bottom(), m_pageCount - 1); ++row)
            {
                rows.push_back(row);
            }
        }
    }
    std::sort(rows.begin(), rows.end());
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
    return rows;
}

bool PDFAppScanPageView::isSelection(const std::vector<int>& rows) const
{
    return getSelectedRows() == rows;
}

void PDFAppScanPageView::selectRows(const std::vector<int>& rows)
{
    if (!model() || !selectionModel())
    {
        return;
    }

    // One range for each run of rows
    QItemSelection selection;
    for (size_t i = 0; i < rows.size();)
    {
        size_t last = i;
        while (last + 1 < rows.size() && rows[last + 1] == rows[last] + 1)
        {
            ++last;
        }
        selection.append(QItemSelectionRange(model()->index(rows[i], 0), model()->index(rows[last], 0)));
        i = last + 1;
    }
    selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect);
}

PDFAppScanPageView::DropTarget PDFAppScanPageView::getDropTarget(const QPoint& position) const
{
    DropTarget target;
    if (!model() || m_pageCount == 0 || gridSize().isEmpty())
    {
        return target;
    }

    // The grid from the leading edge of the first tile; the first line gives the number of the columns
    const bool isRightToLeft = layoutDirection() == Qt::RightToLeft;
    const QRect first = visualRect(model()->index(0, 0));
    int columns = 1;
    while (columns < m_pageCount && visualRect(model()->index(columns, 0)).top() == first.top())
    {
        ++columns;
    }
    const int lines = (m_pageCount + columns - 1) / columns;
    const int x = isRightToLeft ? first.right() - position.x() : position.x() - first.left();
    const int y = position.y() - first.top();
    int line = 0;
    int column = 0;
    if (y >= 0)
    {
        // The leading half of a tile puts the pages before it, the other half after it; below the last line is the end
        line = y / gridSize().height();
        column = line < lines ? qBound(0, (x + gridSize().width() - m_tileSize.width() / 2) / gridSize().width(), columns) : columns;
        line = qMin(line, lines - 1);
    }
    column = qMin(column, m_pageCount - line * columns);
    target.row = line * columns + column;

    // The line in the gap before the tile (after the last one of the line)
    const int leading = qMax(-DROP_LINE, column * gridSize().width() - (GAP_X + DROP_LINE) / 2);
    const int left = isRightToLeft ? first.right() + 1 - leading - DROP_LINE : first.left() + leading;
    target.line = QRect(left, first.top() + line * gridSize().height(), DROP_LINE, m_tileSize.height());
    return target;
}

bool PDFAppScanPageView::isEndVisible() const
{
    const int count = model() ? model()->rowCount() : 0;
    return count == 0 || visualRect(model()->index(count - 1, 0)).intersects(viewport()->rect());
}

void PDFAppScanPageView::cancelToolDrag()
{
    // The pages stay, where they are; the release does nothing
    if (m_gesture.isPressed())
    {
        m_gesture.reset();
        m_autoScrollTimer->stop();
        viewport()->unsetCursor();
        viewport()->update();
    }
}

std::optional<PDFAppToolKey> PDFAppScanPageView::findKey(const QKeyEvent* event) const
{
    for (const PDFAppToolKeyGroup& group : m_edits ? m_edits->getKeyGroups() : std::vector<PDFAppToolKeyGroup>())
    {
        if (const PDFAppToolKey* key = group.findKey(event))
        {
            return *key;
        }
    }
    return std::nullopt;
}

bool PDFAppScanPageView::event(QEvent* event)
{
    // The keys of the pages before the shortcuts of the window (Alt + Left is Back, Page Down is of the document)
    if (event->type() == QEvent::ShortcutOverride && findKey(static_cast<const QKeyEvent*>(event)))
    {
        event->accept();
        return true;
    }
    return BaseClass::event(event);
}

void PDFAppScanPageView::keyPressEvent(QKeyEvent* event)
{
    const std::optional<PDFAppToolKey> key = findKey(event);
    if (key && key->id >= 0)
    {
        event->accept();
        if (key->isAvailable && !m_gesture.isDragging())
        {
            QMetaObject::invokeMethod(this, &PDFAppScanPageView::emitCommand, Qt::QueuedConnection, key->id);
        }
        return;
    }

    const QPersistentModelIndex oldCurrent = currentIndex();
    BaseClass::keyPressEvent(event);
    if (key && !(event->modifiers() & ~Qt::KeypadModifier) && oldCurrent.isValid() && currentIndex() == oldCurrent && oldCurrent.row() < m_pageCount)
    {
        // The focus could not go on (Home on the first page): Qt does nothing then, but the other pages of the
        // selection are left as by every other move
        selectRows({ oldCurrent.row() });
    }
}

QModelIndex PDFAppScanPageView::moveCursor(CursorAction cursorAction, Qt::KeyboardModifiers modifiers)
{
    // Qt goes on in the order of the pages, also over the end of a line, but it does not mirror the keys
    if (layoutDirection() == Qt::RightToLeft && (cursorAction == MoveLeft || cursorAction == MoveRight))
    {
        cursorAction = cursorAction == MoveLeft ? MoveRight : MoveLeft;
    }

    // The page in work is no target of a key
    const QModelIndex target = BaseClass::moveCursor(cursorAction, modifiers);
    return target.row() >= m_pageCount ? model()->index(m_pageCount - 1, 0) : target;
}

void PDFAppScanPageView::mousePressEvent(QMouseEvent* event)
{
    cancelToolDrag();
    BaseClass::mousePressEvent(event);

    // Qt has selected the page; the selection of a press on a selected page changes at the release only
    const QPoint position = event->position().toPoint();
    const QModelIndex index = indexAt(position);
    if (event->button() == Qt::LeftButton && event->modifiers() == Qt::NoModifier && m_isEditable && index.isValid() && index.row() < m_pageCount)
    {
        m_gesture.press(index.row(), position);
    }
}

void PDFAppScanPageView::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_gesture.isPressed())
    {
        BaseClass::mouseMoveEvent(event);
        return;
    }

    event->accept();
    if (!(event->buttons() & Qt::LeftButton))
    {
        // The release was lost (a window over the application)
        cancelToolDrag();
        return;
    }
    const QPoint position = event->position().toPoint();
    if (m_gesture.move(position))
    {
        viewport()->setCursor(Qt::ClosedHandCursor);
    }
    if (m_gesture.isDragging())
    {
        updateDrag(position);
    }
}

void PDFAppScanPageView::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton || !m_gesture.isDragging())
    {
        if (event->button() == Qt::LeftButton)
        {
            m_gesture.reset();
        }
        BaseClass::mouseReleaseEvent(event);
        return;
    }

    event->accept();
    const int targetRow = getDropTarget(event->position().toPoint()).row;
    cancelToolDrag();
    QMetaObject::invokeMethod(this, &PDFAppScanPageView::emitMove, Qt::QueuedConnection, targetRow);
}

void PDFAppScanPageView::updateDrag(const QPoint& position)
{
    m_dragPosition = position;
    m_autoScrollDelta = 0;
    if (position.y() < AUTO_SCROLL_MARGIN)
    {
        m_autoScrollDelta = -AUTO_SCROLL_STEP;
    }
    else if (position.y() >= viewport()->height() - AUTO_SCROLL_MARGIN)
    {
        m_autoScrollDelta = AUTO_SCROLL_STEP;
    }

    // The view scrolls also while the pointer stays at the edge
    if (m_autoScrollDelta == 0)
    {
        m_autoScrollTimer->stop();
    }
    else if (!m_autoScrollTimer->isActive())
    {
        m_autoScrollTimer->start();
    }
    viewport()->update();
}

void PDFAppScanPageView::onAutoScroll()
{
    if (!m_gesture.isDragging())
    {
        m_autoScrollTimer->stop();
        return;
    }
    verticalScrollBar()->setValue(verticalScrollBar()->value() + m_autoScrollDelta);
    viewport()->update();
}

void PDFAppScanPageView::paintEvent(QPaintEvent* event)
{
    BaseClass::paintEvent(event);
    if (m_gesture.isDragging())
    {
        QPainter painter(viewport());
        painter.fillRect(getDropTarget(m_dragPosition).line, PDFThemeManager::getInstance()->getColor(PDFThemeColors::BgAccent));
    }
}

void PDFAppScanPageView::hideEvent(QHideEvent* event)
{
    cancelToolDrag();
    BaseClass::hideEvent(event);
}

void PDFAppScanPageView::changeEvent(QEvent* event)
{
    BaseClass::changeEvent(event);
    if (event->type() == QEvent::LayoutDirectionChange)
    {
        updateScrollBarPlace();
    }
}

void PDFAppScanPageView::contextMenuEvent(QContextMenuEvent* event)
{
    event->accept();
    QPoint position = event->globalPos();
    if (event->reason() == QContextMenuEvent::Keyboard)
    {
        // The menu of the keyboard opens at the page with the focus
        const QRect rect = currentIndex().isValid() ? visualRect(currentIndex()).intersected(viewport()->rect()) : QRect();
        position = viewport()->mapToGlobal(rect.isEmpty() ? QPoint(0, 0) : rect.center());
    }
    QMetaObject::invokeMethod(this, &PDFAppScanPageView::emitContextMenu, Qt::QueuedConnection, position);
}

void PDFAppScanPageView::updateGeometries()
{
    BaseClass::updateGeometries();
    if (contentsSize().height() != m_contentHeight && !m_isContentHeightQueued)
    {
        m_isContentHeightQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppScanPageView::emitContentHeight, Qt::QueuedConnection);
    }
}

void PDFAppScanPageView::emitContentHeight()
{
    m_isContentHeightQueued = false;
    if (contentsSize().height() != m_contentHeight)
    {
        m_contentHeight = contentsSize().height();
        Q_EMIT contentHeightChanged(m_contentHeight);
    }
}

void PDFAppScanPageView::emitCommand(int command)
{
    Q_EMIT commandRequested(command);
}

void PDFAppScanPageView::emitMove(int targetRow)
{
    Q_EMIT moveRequested(targetRow);
}

void PDFAppScanPageView::emitContextMenu(const QPoint& globalPosition)
{
    Q_EMIT contextMenuRequested(globalPosition);
}

// --------------------------------------------------------------- PDFAppScanPageList

PDFAppScanPageList::PDFAppScanPageList(PDFAppScanWorkspace* workspace, PDFAppScanEdits* edits, QWidget* parent) :
    BaseClass(parent),
    m_workspace(workspace),
    m_edits(edits)
{
    // The panel has the padding 10 / 11, the frame 12 / 13
    setObjectName(QStringLiteral("scanPageList"));
    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(2, 0, 2, 0);
    layout->setSpacing(10);

    m_header = new PDFAppToolPanelHeader(tr("Scanned pages"), QString(), this);
    m_header->setObjectName(QStringLiteral("scanPagesHeader"));
    m_header->getSubtitleLabel()->setWordWrap(true);        // "10 pages, 3 blank · 300 dpi, black and white" in a small window
    layout->addWidget(m_header);

    m_removeBlankPagesButton = PDFAppPageWidgets::createButton(QString(), QStringLiteral("trash"), false, this);
    m_removeBlankPagesButton->setObjectName(QStringLiteral("scanRemoveBlankPages"));
    m_removeBlankPagesButton->setMinimumWidth(1);       // fitRemoveBlankPagesButton
    layout->addWidget(m_removeBlankPagesButton);

    m_view = new PDFAppScanPageView(edits, this);
    m_view->setObjectName(QStringLiteral("scanPages"));
    m_view->setAccessibleName(tr("Scanned pages"));
    m_model = new PDFAppScanPageModel(m_view);
    m_delegate = new PDFAppScanPageDelegate(m_view);
    m_view->setItemDelegate(m_delegate);
    m_view->setModel(m_model);
    PDFComponentPainter::ThumbnailItem tile;
    tile.label = QStringLiteral("1");
    tile.pageSize = m_delegate->getPageSize();
    m_view->setTileSize(PDFComponentPainter::getThumbnailItemSize(tile));
    layout->addItem(new PDFAppScanPageViewItem(m_view));
    layout->setStretch(layout->count() - 1, 1);

    m_hint = PDFAppPageWidgets::createText(QString(), PDFThemeFonts::getFont(QFont::Normal, 11), 13, PDFThemeColors::TextTertiary, this);
    m_hint->setObjectName(QStringLiteral("scanPagesHint"));
    layout->addWidget(m_hint);
    layout->addStretch(0);

    // The panel is filled: the grid scrolls, not the panel
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    QSizePolicy policy = sizePolicy();
    policy.setVerticalStretch(1);
    setSizePolicy(policy);

    // The parts of the list are children: plain connections, their signals come from the event loop
    connect(m_removeBlankPagesButton.data(), &QPushButton::clicked, this, &PDFAppScanPageList::onRemoveBlankPagesClicked);
    connect(m_view.data(), &PDFAppScanPageView::commandRequested, this, &PDFAppScanPageList::executeCommand);
    connect(m_view.data(), &PDFAppScanPageView::moveRequested, this, &PDFAppScanPageList::onMoveRequested);
    connect(m_view.data(), &PDFAppScanPageView::contextMenuRequested, this, &PDFAppScanPageList::onContextMenuRequested);
    connect(m_view.data(), &PDFAppScanPageView::contentHeightChanged, this, &PDFAppScanPageList::onContentHeightChanged);
    PDFAppItemViewSignalRelay* relay = new PDFAppItemViewSignalRelay(m_view, this);
    connect(relay, &PDFAppItemViewSignalRelay::currentChanged, this, &PDFAppScanPageList::onViewSelectionChanged);
    connect(relay, &PDFAppItemViewSignalRelay::selectionChanged, this, &PDFAppScanPageList::onViewSelectionChanged);

    if (workspace)
    {
        PDFDeferredDeletion::connect(workspace, &PDFAppScanWorkspace::pagesChanged, this, &PDFAppScanPageList::onPagesChanged);
        PDFDeferredDeletion::connect(workspace, &PDFAppScanWorkspace::selectionChanged, this, &PDFAppScanPageList::onSelectionChanged);
        PDFDeferredDeletion::connect(workspace, &PDFAppScanWorkspace::stateChanged, this, &PDFAppScanPageList::onStateChanged);
    }

    updatePictureSize();
    onStateChanged();
    onPagesChanged();
}

PDFAppScanPageList::~PDFAppScanPageList() = default;

QString PDFAppScanPageList::getSummaryText(const std::vector<PDFAppScanPageItem>& pages)
{
    if (pages.empty())
    {
        return tr("Nothing scanned yet");
    }

    int blankCount = 0;
    const int resolution = qRound(pages.front().page.getResolutionX());
    const PDFScannedPage::Color color = pages.front().page.getColor();
    bool isSameResolution = resolution > 0;
    bool isSameColor = true;
    for (const PDFAppScanPageItem& item : pages)
    {
        blankCount += item.page.isBlank() ? 1 : 0;
        isSameResolution = isSameResolution && qRound(item.page.getResolutionX()) == resolution;
        isSameColor = isSameColor && item.page.getColor() == color;
    }

    QStringList facts;
    if (isSameResolution)
    {
        facts << PDFAppScanTexts::getResolutionTitle(resolution);
    }
    if (isSameColor)
    {
        switch (color)
        {
            case PDFScannedPage::Color::Color:
                facts << tr("color");
                break;
            case PDFScannedPage::Color::Grayscale:
                facts << tr("grayscale");
                break;
            case PDFScannedPage::Color::BlackAndWhite:
                facts << tr("black and white");
                break;
        }
    }

    QString text = PDFAppScanTexts::getPageCountText(int(pages.size()));
    if (blankCount > 0)
    {
        text = tr("%1, %2 blank").arg(text, PDFAppLocale::formatNumber(blankCount));
    }
    return facts.isEmpty() ? text : tr("%1 · %2").arg(text, facts.join(tr(", ")));
}

void PDFAppScanPageList::updateTexts()
{
    const std::vector<PDFAppScanPageItem> pages = m_workspace ? m_workspace->getPages() : std::vector<PDFAppScanPageItem>();
    m_header->setTexts(tr("Scanned pages"), getSummaryText(pages));
    m_hint->setText(pages.empty() ? tr("Pages appear here as they come from the scanner.")
                                  : tr("Scan More adds pages after the last one. Select a page and press Delete to remove it."));

    const int blankCount = m_edits ? m_edits->getBlankPageCount() : 0;
    fitRemoveBlankPagesButton();
    m_removeBlankPagesButton->setVisible(blankCount > 0);
    m_removeBlankPagesButton->setEnabled(m_edits && m_edits->isEnabled(PDFAppScanEdits::Command::RemoveBlankPages));
}

void PDFAppScanPageList::fitRemoveBlankPagesButton()
{
    // The panel of a small window is narrower than the whole text (the number stands also in the header above)
    const int blankCount = m_edits ? m_edits->getBlankPageCount() : 0;
    if (blankCount > 0)
    {
        const QMargins margins = layout()->contentsMargins();
        PDFAppScanStateView::fitButton(m_removeBlankPagesButton, QStringLiteral("trash"), tr("Remove Blank Pages (%1)").arg(PDFAppLocale::formatNumber(blankCount)), tr("Remove Blank"),
                                       width() - margins.left() - margins.right());
    }
}

void PDFAppScanPageList::resizeEvent(QResizeEvent* event)
{
    BaseClass::resizeEvent(event);
    fitRemoveBlankPagesButton();
}

void PDFAppScanPageList::updateWork()
{
    const bool isScanning = m_workspace && m_workspace->getPhase() == PDFAppScanWorkspace::Phase::Scanning;
    const quint64 replacedPageId = isScanning && m_edits ? m_edits->getReplacedPageId() : 0;
    m_model->setWork(isScanning && replacedPageId == 0, replacedPageId);
    m_view->setVisible(m_model->rowCount() > 0);
}

void PDFAppScanPageList::onPagesChanged()
{
    if (!m_workspace)
    {
        return;
    }

    // The pages of a scan: who looks at the end goes on with them, who looks elsewhere keeps the place. Everything
    // else is a command or Undo and shows the current page.
    const bool isScanning = m_workspace->isScanning();
    const bool isFollowing = m_view->isEndVisible() && int(m_workspace->getPages().size()) > m_model->getPageCount();
    const int scrollValue = m_view->verticalScrollBar()->value();
    m_view->cancelToolDrag();
    m_view->setPageCount(int(m_workspace->getPages().size()));
    m_model->setPages(m_workspace->getPages());
    m_view->setVisible(m_model->rowCount() > 0);
    selectInView();
    updateTexts();

    m_view->layoutNow();
    if (!isScanning)
    {
        const int row = m_model->getRow(m_workspace->getCurrentPageId());
        m_view->verticalScrollBar()->setValue(scrollValue);
        m_view->scrollTo(m_model->index(row));
    }
    else if (isFollowing)
    {
        m_view->scrollTo(m_model->index(m_model->rowCount() - 1));
    }
    else
    {
        m_view->verticalScrollBar()->setValue(scrollValue);
    }
}

void PDFAppScanPageList::selectInView()
{
    std::vector<int> rows;
    if (m_workspace)
    {
        const std::set<quint64>& selectedPageIds = m_workspace->getSelectedPageIds();
        for (int row = 0; row < m_model->getPageCount(); ++row)
        {
            if (selectedPageIds.contains(m_model->getPageId(row)))
            {
                rows.push_back(row);
            }
        }
    }
    const QModelIndex current = m_model->index(m_workspace ? m_model->getRow(m_workspace->getCurrentPageId()) : -1);
    const bool isCurrentChanged = m_view->currentIndex() != current;
    if (!m_view->isSelection(rows) || isCurrentChanged)
    {
        m_view->selectionModel()->setCurrentIndex(current, QItemSelectionModel::NoUpdate);
        m_view->selectRows(rows);
    }
}

void PDFAppScanPageList::onSelectionChanged()
{
    if (!m_workspace || m_isSelectedByView)
    {
        // What the user has selected in the view is there already, also its focus
        return;
    }

    selectInView();
}

void PDFAppScanPageList::onViewSelectionChanged()
{
    if (!m_workspace || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const std::vector<int> rows = m_view->getSelectedRows();
    if (rows.empty())
    {
        // A click beside the pages: the current page stays selected alone
        if (m_model->getPageCount() > 0)
        {
            const quint64 pageId = m_workspace->getCurrentPageId();
            m_view->selectRows({ m_model->getRow(pageId) });
            m_isSelectedByView = true;
            QPointer<PDFAppScanPageList> self(this);
            m_workspace->setSelection(pageId, { pageId });
            if (self)
            {
                m_isSelectedByView = false;
            }
        }
        return;
    }

    // The page with the focus is the current one, when it is selected; else the old current page, else the next
    // selected one after the focus
    std::set<quint64> pageIds;
    for (const int row : rows)
    {
        pageIds.insert(m_model->getPageId(row));
    }
    const int focusRow = m_view->currentIndex().row();
    quint64 currentPageId = m_model->getPageId(focusRow);
    if (!pageIds.contains(currentPageId))
    {
        currentPageId = m_workspace->getCurrentPageId();
    }
    if (!pageIds.contains(currentPageId))
    {
        const auto it = std::lower_bound(rows.cbegin(), rows.cend(), focusRow);
        currentPageId = m_model->getPageId(it != rows.cend() ? *it : rows.back());
    }

    QPointer<PDFAppScanPageList> self(this);
    m_isSelectedByView = true;
    m_workspace->setSelection(currentPageId, std::move(pageIds));
    if (self)
    {
        m_isSelectedByView = false;
    }
}

void PDFAppScanPageList::onStateChanged()
{
    const bool isFollowing = m_view->isEndVisible() && !m_model->hasNewPage();
    updateWork();
    m_view->setEditable(m_workspace && m_workspace->isEditable());
    updateTexts();
    if (isFollowing && m_model->hasNewPage())
    {
        // The place of the page in work comes into the view
        m_view->layoutNow();
        m_view->scrollTo(m_model->index(m_model->rowCount() - 1));
    }
}

void PDFAppScanPageList::onRemoveBlankPagesClicked()
{
    executeCommand(int(PDFAppScanEdits::Command::RemoveBlankPages));
}

void PDFAppScanPageList::executeCommand(int command)
{
    if (m_edits && !PDFDeferredDeletion::isRetired(this))
    {
        // The last call: slots of the workspace run
        m_edits->execute(PDFAppScanEdits::Command(command));
    }
}

void PDFAppScanPageList::onMoveRequested(int targetRow)
{
    if (m_edits && m_workspace && !PDFDeferredDeletion::isRetired(this))
    {
        m_edits->movePages(m_workspace->getSelectedPageIds(), targetRow);
    }
}

QMenu* PDFAppScanPageList::createContextMenu()
{
    using Command = PDFAppScanEdits::Command;

    QMenu* menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("scanPagesMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);

    const int blankCount = m_edits ? m_edits->getBlankPageCount() : 0;
    struct MenuItem
    {
        Command command;
        const char* name;
        QString text;
        QString iconName;
        bool isSeparatorBefore = false;
    };
    std::vector<MenuItem> items = {
        { Command::TurnLeft, "scanPagesTurnLeft", tr("Turn Left"), QStringLiteral("rotate-ccw") },
        { Command::TurnRight, "scanPagesTurnRight", tr("Turn Right"), QStringLiteral("rotate-cw") },
        { Command::Replace, "scanPagesReplace", tr("Replace by New Scan"), QStringLiteral("replace") },
        { Command::MoveBackward, "scanPagesMoveBackward", tr("Move Back"), QString(), true },
        { Command::MoveForward, "scanPagesMoveForward", tr("Move Forward"), QString() },
        { Command::SelectAll, "scanPagesSelectAll", tr("Select All"), QString(), true },
    };
    if (blankCount > 0)
    {
        items.push_back({ Command::RemoveBlankPages, "scanPagesRemoveBlank", tr("Remove Blank Pages (%1)").arg(PDFAppLocale::formatNumber(blankCount)), QString(), true });
    }
    items.push_back({ Command::Remove, "scanPagesRemove", tr("Remove"), QStringLiteral("trash"), blankCount == 0 });

    const std::vector<PDFAppToolKeyGroup> keyGroups = m_edits ? m_edits->getKeyGroups() : std::vector<PDFAppToolKeyGroup>();
    for (const MenuItem& item : items)
    {
        if (item.isSeparatorBefore)
        {
            menu->addSeparator();
        }
        QAction* action = item.iconName.isEmpty() ? menu->addAction(item.text) : menu->addAction(PDFThemeIcons::getIcon(item.iconName), item.text);
        action->setObjectName(QLatin1String(item.name));
        action->setData(int(item.command));
        action->setEnabled(m_edits && m_edits->isEnabled(item.command));
        for (const PDFAppToolKeyGroup& group : keyGroups)
        {
            for (const PDFAppToolKey& key : group.keys)
            {
                if (key.id == int(item.command) && !key.sequences.isEmpty())
                {
                    action->setShortcut(key.sequences.front());
                    action->setShortcutVisibleInContextMenu(true);
                }
            }
        }
        if (item.command == Command::Remove)
        {
            action->setProperty(PDFWidgetStyleProperties::DESTRUCTIVE, true);
        }
    }
    connect(menu, &QMenu::triggered, this, &PDFAppScanPageList::onMenuTriggered);
    return menu;
}

void PDFAppScanPageList::onMenuTriggered(QAction* action)
{
    // Qt reads the menu after its signal: the command runs from the event loop (it asks then, whether it may)
    QMetaObject::invokeMethod(this, &PDFAppScanPageList::executeCommand, Qt::QueuedConnection, action->data().toInt());
}

void PDFAppScanPageList::onContextMenuRequested(const QPoint& globalPosition)
{
    if (m_model->getPageCount() > 0 && !PDFDeferredDeletion::isRetired(this))
    {
        createContextMenu()->popup(globalPosition);
    }
}

void PDFAppScanPageList::onContentHeightChanged(int height)
{
    // The view is as high as its pages, so the hint follows them, at most the rest of the panel
    m_view->setMaximumHeight(qMax(1, height));
}

void PDFAppScanPageList::updatePictureSize()
{
    m_model->setPictureSize(m_delegate->getPageSize(), m_view->devicePixelRatioF());
}

bool PDFAppScanPageList::event(QEvent* event)
{
    if (event->type() == QEvent::DevicePixelRatioChange)
    {
        updatePictureSize();
    }
    return BaseClass::event(event);
}

}   // namespace pdf

#include "moc_pdfappscanlist.cpp"
