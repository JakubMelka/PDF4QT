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

#include "pdfapptoolinsertstrip.h"

#include "pdfappdocumentview.h"
#include "pdfappfiledrop.h"
#include "pdfapplocale.h"

#include "pdfcatalog.h"
#include "pdfcomponentdelegates.h"
#include "pdfcomponentpainter.h"
#include "pdfthememanager.h"

#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QTimer>

#include <algorithm>
#include <limits>

namespace pdf
{

PDFAppInsertPositionStrip::PDFAppInsertPositionStrip(QWidget* parent) :
    BaseClass(parent)
{
    setObjectName(QStringLiteral("insertPositionStrip"));
    setAccessibleName(tr("Insert position"));
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setSelectionMode(QAbstractItemView::NoSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    setAcceptDrops(true);
    viewport()->setAcceptDrops(true);
    viewport()->setAutoFillBackground(false);
    setAutoFillBackground(false);

    // The model, the scheduler and the timer are children of the strip: they die with it
    m_dragScrollTimer = new QTimer(this);
    m_dragScrollTimer->setInterval(DRAG_SCROLL_INTERVAL);
    connect(m_dragScrollTimer.data(), &QTimer::timeout, this, &PDFAppInsertPositionStrip::onDragScrollTimer);
    m_model = new PDFAppThumbnailsModel(this);
    setModel(m_model);
    m_scheduler = new PDFAppThumbnailScheduler(m_model, this, this);
    updatePictureSize();
    updateLayout(true);
}

PDFAppInsertPositionStrip::~PDFAppInsertPositionStrip() = default;

void PDFAppInsertPositionStrip::setDocument(PDFDocumentPointer document, const QString& documentId, PDFAppDocumentView* view)
{
    if (!m_model || !m_scheduler)
    {
        return;
    }

    // The scheduler gets the settings of the canvas as values when it renders; the document
    // pointer is shared and immutable
    endDrag();
    const bool isSameDocument = document == m_document;
    m_document = document;
    m_gap = qMin(m_gap, getPageCount());
    m_scheduler->setProxy(view ? view->getProxy() : nullptr);
    m_scheduler->setAppDocument(view ? view->getDocument() : nullptr);
    m_model->setDocument(std::move(document), documentId);
    if (!isSameDocument)
    {
        m_scheduler->reset();
    }
    updateLayout(true);
}

void PDFAppInsertPositionStrip::setPlace(int gap, const std::vector<PDFInteger>& replacedPages)
{
    const int newGap = replacedPages.empty() ? qBound(0, gap, getPageCount()) : -1;
    if (newGap == m_gap && replacedPages == m_replacedPages)
    {
        // The other parameters of the tool have changed: the user may have scrolled elsewhere
        return;
    }

    m_gap = newGap;
    m_replacedPages = replacedPages;

    // The tool sets its place before the strip is shown; later changes scroll as little as possible
    m_isCentering = m_isCentering && !isVisible();
    updateLayout(false);

    // The page under the mouse stays there after a click
    const bool isChosenByPointer = m_chosenGap >= 0 && m_chosenGap == m_gap;
    if (!isChosenByPointer && !m_isCentering)
    {
        verticalScrollBar()->setValue(getEnsuredValue(getPlaceRow(m_geometry.columnCount), verticalScrollBar()->value()));
    }
}

void PDFAppInsertPositionStrip::setMinimumRowCount(int count)
{
    m_minimumRowCount = qMax(1, count);
    updateGeometry();
}

int PDFAppInsertPositionStrip::getPageCount() const
{
    const PDFCatalog* catalog = m_document ? m_document->getCatalog() : nullptr;
    return catalog ? int(qMin<size_t>(catalog->getPageCount(), size_t(std::numeric_limits<int>::max() / (2 * TILE_HEIGHT)))) : 0;
}

int PDFAppInsertPositionStrip::getRowCount() const
{
    // A document without a page has the place of the line
    return qMax(1, (getPageCount() + m_geometry.columnCount - 1) / m_geometry.columnCount);
}

int PDFAppInsertPositionStrip::getGapRow(int gap, int columnCount) const
{
    // The end of a row is the start of the next one; only after the last page there is no next one
    const bool isBehindFullRow = gap > 0 && gap == getPageCount() && gap % columnCount == 0;
    return isBehindFullRow ? gap / columnCount - 1 : gap / columnCount;
}

int PDFAppInsertPositionStrip::getPlaceRow(int columnCount) const
{
    if (m_replacedPages.empty())
    {
        return getGapRow(qMax(0, m_gap), columnCount);
    }
    return int(qBound(PDFInteger(0), m_replacedPages.front(), PDFInteger(qMax(0, getPageCount() - 1)))) / columnCount;
}

int PDFAppInsertPositionStrip::getEnsuredValue(int row, int value) const
{
    const int top = row * getRowPitch();
    if (top < value || m_geometry.rowHeight >= m_geometry.viewportHeight)
    {
        return top;
    }
    return qMax(value, top + m_geometry.rowHeight - m_geometry.viewportHeight);
}

int PDFAppInsertPositionStrip::getCenteredValue(int row) const
{
    return row * getRowPitch() - (m_geometry.viewportHeight - m_geometry.rowHeight) / 2;
}

int PDFAppInsertPositionStrip::getShownGap() const
{
    return m_dropGap >= 0 ? m_dropGap : m_gap;
}

QRect PDFAppInsertPositionStrip::toVisual(const QRect& logical) const
{
    if (layoutDirection() != Qt::RightToLeft)
    {
        return logical;
    }
    const int width = viewport()->width();
    return QRect(width - logical.right() - 1, logical.top(), logical.width(), logical.height());
}

void PDFAppInsertPositionStrip::updateLayout(bool isPlaceKept)
{
    if (m_isUpdatingLayout)
    {
        // The scroll bar has come or gone: the columns do not depend on it, the caller goes on
        return;
    }
    const QScopedValueRollback<bool> guard(m_isUpdatingLayout, true);

    QScrollBar* scrollBar = verticalScrollBar();
    const Geometry old = m_geometry;
    const int oldPitch = getRowPitch();
    int value = scrollBar->value();

    // The width of the scroll bar is always left free, so the pages keep their columns when it comes
    Geometry geometry;
    geometry.columnCount = qMax(1, (contentsRect().width() - scrollBar->sizeHint().width() - LINE_WIDTH) / COLUMN_PITCH);
    geometry.rowHeight = TILE_HEIGHT + (m_replacedPages.empty() ? 0 : CAPTION_HEIGHT);

    const int placeTop = getPlaceRow(old.columnCount) * oldPitch - value;
    const bool isPlaceInView = placeTop + old.rowHeight > 0 && placeTop < old.viewportHeight;
    const bool isPlaceWhole = placeTop >= 0 && placeTop + old.rowHeight <= old.viewportHeight;
    if (geometry.columnCount != old.columnCount || geometry.rowHeight != old.rowHeight)
    {
        // One page keeps its place in the view: the one pressed by the mouse, else the first one of the row of the
        // place, else the first one in view
        int page = value / oldPitch * old.columnCount;
        const int pressedTop = m_pressedPage / old.columnCount * oldPitch - value;
        if (m_pressedPage >= 0 && pressedTop + old.rowHeight > 0 && pressedTop < old.viewportHeight)
        {
            page = m_pressedPage;
        }
        else if (isPlaceKept && isPlaceInView)
        {
            page = getPlaceRow(old.columnCount) * old.columnCount;
        }
        value += page / geometry.columnCount * (geometry.rowHeight + ROW_GAP) - page / old.columnCount * oldPitch;
    }

    // Never higher than its rows; the panel gives it the rest of its height. The size hint is the least height: the
    // panel takes the hints as the height it needs (its scroll area by heightForWidth).
    m_geometry = geometry;
    setMaximumHeight(qMin(getContentHeight(), QWIDGETSIZE_MAX));
    updateGeometry();
    m_geometry.viewportHeight = viewport()->height();
    const int placeRow = getPlaceRow(m_geometry.columnCount);
    if (m_isCentering)
    {
        value = getCenteredValue(placeRow);
    }
    else if (isPlaceKept && isPlaceInView)
    {
        // A place seen only partially may stay so
        const int newPlaceTop = placeRow * getRowPitch() - value;
        if (isPlaceWhole || newPlaceTop + m_geometry.rowHeight <= 0 || newPlaceTop >= m_geometry.viewportHeight)
        {
            value = getEnsuredValue(placeRow, value);
        }
    }

    scrollBar->setPageStep(qMax(1, m_geometry.viewportHeight));
    scrollBar->setSingleStep(getRowPitch() / 3);
    scrollBar->setRange(0, qMax(0, getContentHeight() - m_geometry.viewportHeight));
    scrollBar->setValue(value);
    viewport()->update();
}

QRect PDFAppInsertPositionStrip::getLineRect() const
{
    const int gap = getShownGap();
    if (gap < 0)
    {
        return QRect();
    }
    const int row = getGapRow(gap, m_geometry.columnCount);
    const int column = gap - row * m_geometry.columnCount;
    return toVisual(QRect(column * COLUMN_PITCH, row * getRowPitch() - verticalOffset() + LINE_TOP, LINE_WIDTH, SLOT_SIZE.height()));
}

QRect PDFAppInsertPositionStrip::getTileRect(int pageIndex) const
{
    if (pageIndex < 0 || pageIndex >= getPageCount())
    {
        return QRect();
    }
    const int row = pageIndex / m_geometry.columnCount;
    const int column = pageIndex % m_geometry.columnCount;
    return toVisual(QRect(LINE_WIDTH + column * COLUMN_PITCH, row * getRowPitch() - verticalOffset(), TILE_WIDTH, m_geometry.rowHeight));
}

int PDFAppInsertPositionStrip::getGapAt(const QPoint& position) const
{
    const int pageCount = getPageCount();
    if (pageCount <= 0)
    {
        return -1;
    }

    const int y = position.y() + verticalOffset();
    const int row = qBound(0, y / getRowPitch(), getRowCount() - 1);
    const int x = (layoutDirection() == Qt::RightToLeft ? viewport()->width() - 1 - position.x() : position.x()) - LINE_WIDTH;
    const int column = qBound(0, x / COLUMN_PITCH, m_geometry.columnCount - 1);

    // The place behind the last page belongs to the last page
    const int pageIndex = qMin(row * m_geometry.columnCount + column, pageCount - 1);
    const int left = pageIndex % m_geometry.columnCount * COLUMN_PITCH;
    return x < left + TILE_WIDTH / 2 ? pageIndex : pageIndex + 1;
}

QRect PDFAppInsertPositionStrip::visualRect(const QModelIndex& index) const
{
    return index.isValid() ? getTileRect(index.row()) : QRect();
}

void PDFAppInsertPositionStrip::scrollTo(const QModelIndex& index, ScrollHint hint)
{
    if (!index.isValid() || index.row() >= getPageCount())
    {
        return;
    }

    const int row = index.row() / m_geometry.columnCount;
    int value = verticalScrollBar()->value();
    switch (hint)
    {
        case EnsureVisible:
            value = getEnsuredValue(row, value);
            break;

        case PositionAtTop:
            value = row * getRowPitch();
            break;

        case PositionAtBottom:
            value = row * getRowPitch() + m_geometry.rowHeight - m_geometry.viewportHeight;
            break;

        case PositionAtCenter:
            value = getCenteredValue(row);
            break;
    }
    verticalScrollBar()->setValue(value);
}

QModelIndex PDFAppInsertPositionStrip::indexAt(const QPoint& point) const
{
    // The page of the gap at the point or the one in front of it, when the point lies in its tile
    const int gap = getGapAt(point);
    for (const int pageIndex : { gap, gap - 1 })
    {
        if (m_model && getTileRect(pageIndex).contains(point))
        {
            return m_model->index(pageIndex);
        }
    }
    return QModelIndex();
}

QSize PDFAppInsertPositionStrip::sizeHint() const
{
    return QSize(LINE_WIDTH + COLUMN_COUNT * COLUMN_PITCH + verticalScrollBar()->sizeHint().width(), minimumSizeHint().height());
}

QSize PDFAppInsertPositionStrip::minimumSizeHint() const
{
    return QSize(LINE_WIDTH + COLUMN_PITCH + verticalScrollBar()->sizeHint().width(), qMin(m_minimumRowCount, getRowCount()) * getRowPitch() - ROW_GAP);
}

QModelIndex PDFAppInsertPositionStrip::moveCursor(CursorAction cursorAction, Qt::KeyboardModifiers modifiers)
{
    // The keys move the line (keyPressEvent), not a current item
    Q_UNUSED(cursorAction);
    Q_UNUSED(modifiers);
    return QModelIndex();
}

int PDFAppInsertPositionStrip::horizontalOffset() const
{
    return 0;
}

int PDFAppInsertPositionStrip::verticalOffset() const
{
    return verticalScrollBar()->value();
}

bool PDFAppInsertPositionStrip::isIndexHidden(const QModelIndex& index) const
{
    return !index.isValid();
}

void PDFAppInsertPositionStrip::setSelection(const QRect& rect, QItemSelectionModel::SelectionFlags command)
{
    // No selection: a click places the line
    Q_UNUSED(rect);
    Q_UNUSED(command);
}

QRegion PDFAppInsertPositionStrip::visualRegionForSelection(const QItemSelection& selection) const
{
    Q_UNUSED(selection);
    return QRegion();
}

void PDFAppInsertPositionStrip::updateGeometries()
{
    BaseClass::updateGeometries();
    updateLayout(true);
}

void PDFAppInsertPositionStrip::scrollContentsBy(int dx, int dy)
{
    if (!m_isUpdatingLayout)
    {
        // Scrolled by the user (or for a new place): a later resize keeps what is seen
        m_isCentering = false;
    }
    BaseClass::scrollContentsBy(dx, dy);
}

void PDFAppInsertPositionStrip::paintEvent(QPaintEvent* event)
{
    QPainter painter(viewport());
    painter.setRenderHint(QPainter::Antialiasing, true);
    const PDFComponentPainter::State state(isEnabled() ? QStyle::State_Enabled : QStyle::State_None, layoutDirection());
    const PDFCatalog* catalog = m_document ? m_document->getCatalog() : nullptr;

    // Only the painted rows (each asks for its missing pictures)
    const int firstRow = qMax(0, event->rect().top() + verticalOffset()) / getRowPitch();
    const int lastRow = qMax(0, event->rect().bottom() + verticalOffset()) / getRowPitch();
    const int firstPage = firstRow * m_geometry.columnCount;
    const int endPage = qMin((lastRow + 1) * m_geometry.columnCount, getPageCount());
    for (int pageIndex = firstPage; pageIndex < endPage; ++pageIndex)
    {
        const QRect rect = getTileRect(pageIndex);
        if (!rect.intersects(event->rect()))
        {
            continue;
        }

        // The tile of the page (as the grids of the tools): the picture of the thumbnails, the
        // number of the page; a replaced page dimmed with its caption and its badge (388:17167)
        PDFComponentPainter::PageTile tile;
        tile.slotSize = SLOT_SIZE;
        tile.label = PDFAppLocale::formatNumber(qint64(pageIndex) + 1);
        if (m_model)
        {
            tile.pixmap = m_model->index(pageIndex).data(PDFComponentRoles::PixmapRole).value<QPixmap>();
        }
        const PDFPage* page = catalog ? catalog->getPage(size_t(pageIndex)) : nullptr;
        if (page)
        {
            tile.pageSize = page->getRotatedCropBox().size();
        }
        if (std::binary_search(m_replacedPages.cbegin(), m_replacedPages.cend(), PDFInteger(pageIndex)))
        {
            tile.tileState = PDFComponentPainter::PageTileState::Replaced;
            tile.caption = tr("replaced");
            tile.badgeIconName = QStringLiteral("replace");
        }
        PDFComponentPainter::paintPageTile(&painter, QRectF(rect), tile, state);
    }

    const QRect line = getLineRect();
    if (line.intersects(event->rect()))
    {
        painter.fillRect(line, PDFThemeManager::getInstance()->getColor(isEnabled() ? PDFThemeColors::BgAccent : PDFThemeColors::BorderStrong));
    }
}

void PDFAppInsertPositionStrip::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
    {
        const QPoint position = event->position().toPoint();
        m_isCentering = false;
        m_pressedGap = getGapAt(position);
        m_pressedPage = indexAt(position).row();
        event->accept();
        setFocus(Qt::MouseFocusReason);
        return;
    }
    BaseClass::mousePressEvent(event);
}

void PDFAppInsertPositionStrip::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
    {
        BaseClass::mouseReleaseEvent(event);
        return;
    }

    // A press and a release at one gap is a click; the line of the gap of now does nothing
    const int gap = getGapAt(event->position().toPoint());
    const bool isClick = gap >= 0 && gap == m_pressedGap && gap != m_gap;
    m_pressedGap = -1;
    event->accept();
    if (isClick)
    {
        choose(gap);
    }
}

void PDFAppInsertPositionStrip::choose(int gap)
{
    // The tool sets the place inside of the signal (setPlace), or refuses it; a slot may delete the strip
    const QPointer<PDFAppInsertPositionStrip> self(this);
    m_chosenGap = gap;
    Q_EMIT gapChosen(gap);
    if (self)
    {
        m_chosenGap = -1;
    }
}

void PDFAppInsertPositionStrip::mouseMoveEvent(QMouseEvent* event)
{
    // No drag of the pages, no rubber band
    event->accept();
}

void PDFAppInsertPositionStrip::mouseDoubleClickEvent(QMouseEvent* event)
{
    event->accept();
}

PDFAppToolKeyGroup PDFAppInsertPositionStrip::getKeyGroup()
{
    PDFAppToolKeyGroup group(tr("In Insert position"), tr("Click between two pages first"), PDFAppToolKeyGroup::Place::Part);
    group.add(KeyMoveByPage, tr("Move the line by a page"), PDFAppToolKey::getHorizontalArrows());
    group.add(KeyMoveByRow, tr("Move the line by a row"), PDFAppToolKey::getVerticalArrows());
    group.add(KeyMoveByScreen, tr("Move the line by a screen"), { QKeySequence(Qt::Key_PageUp), QKeySequence(Qt::Key_PageDown) });
    group.add(KeyMoveToStart, tr("Move the line to the beginning"), { QKeySequence(Qt::Key_Home) });
    group.add(KeyMoveToEnd, tr("Move the line to the end"), { QKeySequence(Qt::Key_End) });
    return group;
}

void PDFAppInsertPositionStrip::keyPressEvent(QKeyEvent* event)
{
    const PDFAppToolKeyGroup keyGroup = getKeyGroup();
    const PDFAppToolKey* key = keyGroup.findKey(event);
    if (!key)
    {
        BaseClass::keyPressEvent(event);
        return;
    }

    const int pageCount = getPageCount();
    const int columnCount = m_geometry.columnCount;
    const int current = m_replacedPages.empty() ? m_gap : int(m_replacedPages.front());
    int gap = -1;
    switch (key->id)
    {
        case KeyMoveByPage:
        {
            // The pages run from the right edge for right-to-left: Left moves forward there
            const bool isForward = (event->key() == Qt::Key_Right) != (layoutDirection() == Qt::RightToLeft);
            gap = qBound(0, current + (isForward ? 1 : -1), pageCount);
            break;
        }

        case KeyMoveByRow:
            if (event->key() == Qt::Key_Up)
            {
                // The first row has no row above it
                gap = current >= columnCount ? current - columnCount : current;
            }
            else
            {
                // Behind the last page, when the last row is shorter
                gap = getGapRow(current, columnCount) + 1 < getRowCount() ? qMin(current + columnCount, pageCount) : current;
            }
            break;

        case KeyMoveByScreen:
        {
            const int count = qMax(1, m_geometry.viewportHeight / getRowPitch()) * columnCount;
            gap = qBound(0, current + (event->key() == Qt::Key_PageDown ? count : -count), pageCount);
            break;
        }

        case KeyMoveToStart:
            gap = 0;
            break;

        case KeyMoveToEnd:
            gap = pageCount;
            break;

        default:
            break;
    }

    event->accept();
    if (pageCount > 0 && gap != m_gap)
    {
        Q_EMIT gapChosen(gap);
    }
}

void PDFAppInsertPositionStrip::dragEnterEvent(QDragEnterEvent* event)
{
    if (!isEnabled() || !PDFAppFileDrop::hasLocalFiles(event->mimeData()))
    {
        event->ignore();
        return;
    }

    event->acceptProposedAction();
    moveDrag(event->position().toPoint());
}

void PDFAppInsertPositionStrip::dragMoveEvent(QDragMoveEvent* event)
{
    if (!isEnabled() || !PDFAppFileDrop::hasLocalFiles(event->mimeData()))
    {
        event->ignore();
        return;
    }

    event->acceptProposedAction();
    moveDrag(event->position().toPoint());
}

void PDFAppInsertPositionStrip::dragLeaveEvent(QDragLeaveEvent* event)
{
    event->accept();
    endDrag();
}

void PDFAppInsertPositionStrip::dropEvent(QDropEvent* event)
{
    if (!isEnabled() || !PDFAppFileDrop::hasLocalFiles(event->mimeData()))
    {
        event->ignore();
        return;
    }

    // The data of the drop are read now (PDF files and images, K8 of step 2); the line shows the
    // place again, the GUI adds the files at the gap shown by the line (a slot may close the tab)
    const int droppedGap = m_dropGap >= 0 ? m_dropGap : getGapAt(event->position().toPoint());
    const int gap = droppedGap >= 0 ? droppedGap : (m_replacedPages.empty() ? m_gap : int(m_replacedPages.front()));
    const PDFAppFileDrop::Result result = PDFAppFileDrop::getFiles(event->mimeData(), PDFAppFileDrop::MAXIMUM_FILES, true);
    QStringList refused;
    for (const PDFAppFileDrop::RefusedItem& item : result.refused)
    {
        refused << tr("%1 – %2").arg(item.text, PDFAppFileDrop::getRefusalText(item.refusal));
    }
    event->acceptProposedAction();
    endDrag();

    const QPointer<PDFAppInsertPositionStrip> self(this);
    m_isCentering = false;
    m_pressedPage = -1;
    m_chosenGap = gap;
    Q_EMIT filesDropped(gap, result.files, refused);
    if (self)
    {
        m_chosenGap = -1;
    }
}

void PDFAppInsertPositionStrip::hideEvent(QHideEvent* event)
{
    BaseClass::hideEvent(event);
    m_pressedGap = -1;
    endDrag();
}

void PDFAppInsertPositionStrip::changeEvent(QEvent* event)
{
    BaseClass::changeEvent(event);
    switch (event->type())
    {
        case QEvent::LayoutDirectionChange:
        case QEvent::StyleChange:
            updateLayout(true);
            break;

        case QEvent::EnabledChange:
            // The tool runs: nothing can be dropped any more
            endDrag();
            viewport()->update();
            break;

        case QEvent::DevicePixelRatioChange:
            updatePictureSize();
            break;

        default:
            break;
    }
}

void PDFAppInsertPositionStrip::updateLine()
{
    viewport()->update(getLineRect());
}

void PDFAppInsertPositionStrip::updatePictureSize()
{
    if (m_model)
    {
        m_model->setPictureSize(SLOT_SIZE, devicePixelRatioF());
    }
}

void PDFAppInsertPositionStrip::moveDrag(const QPoint& position)
{
    m_dragPosition = position;
    updateLine();
    m_dropGap = getGapAt(position);
    updateLine();

    // At an edge the strip scrolls, also under a pointer that stands still; the longer, the faster
    const int zone = qMin(DRAG_SCROLL_ZONE, m_geometry.viewportHeight / 4);
    const int direction = position.y() < zone ? -1 : (position.y() >= m_geometry.viewportHeight - zone ? 1 : 0);
    if (direction == 0 || !m_dragScrollTimer)
    {
        m_dragScrollStep = 0;
        if (m_dragScrollTimer)
        {
            m_dragScrollTimer->stop();
        }
    }
    else if (m_dragScrollStep * direction <= 0)
    {
        m_dragScrollStep = direction * DRAG_SCROLL_STEP;
        m_dragScrollTimer->start();
    }
}

void PDFAppInsertPositionStrip::endDrag()
{
    m_dragScrollStep = 0;
    if (m_dragScrollTimer)
    {
        m_dragScrollTimer->stop();
    }
    if (m_dropGap >= 0)
    {
        updateLine();
        m_dropGap = -1;
        updateLine();
    }
}

void PDFAppInsertPositionStrip::onDragScrollTimer()
{
    // At the end of the pages nothing changes any more; the timer ends with the zone or with the drag
    verticalScrollBar()->setValue(verticalScrollBar()->value() + m_dragScrollStep);
    m_dragScrollStep = qBound(-getRowPitch(), m_dragScrollStep + (m_dragScrollStep < 0 ? -2 : 2), getRowPitch());
    m_dropGap = getGapAt(m_dragPosition);
}

}   // namespace pdf

#include "moc_pdfapptoolinsertstrip.cpp"
