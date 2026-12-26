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

#include "pdfappscanstage.h"
#include "pdfapppagelayout.h"
#include "pdfpainterutils.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"
#include "pdfwidgetstyle.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QtConcurrent/QtConcurrentRun>

#include <array>
#include <cmath>

namespace pdf
{

// ------------------------------------------------------------------ PDFAppScanPictureLoader

PDFAppScanPictureLoader::PDFAppScanPictureLoader(QObject* parent) :
    BaseClass(parent)
{

}

PDFAppScanPictureLoader::~PDFAppScanPictureLoader() = default;

PDFAppScanPictureLoader::Answer PDFAppScanPictureLoader::load(PDFScannedPage page, QSize size)
{
    Answer answer;
    answer.picture = page.createImage(size, &answer.errorText);
    if (!answer.picture.isNull())
    {
        // Drawn many times: the format of the backing store
        answer.picture.convertTo(QImage::Format_RGB32);
        answer.errorText.clear();
    }
    return answer;
}

void PDFAppScanPictureLoader::request(const PDFScannedPage& page, const QSize& size)
{
    if (!page.isValid() || size.isEmpty())
    {
        clear();
        return;
    }
    if (isWanted(page, size))
    {
        return;
    }

    if (!m_page.isSame(page))
    {
        m_picture = QImage();
        m_errorText.clear();
    }
    m_page = page;
    m_size = size;
    if (!m_isRunning)
    {
        start();
    }
}

void PDFAppScanPictureLoader::clear()
{
    m_page = PDFScannedPage();
    m_size = QSize();
    m_picture = QImage();
    m_errorText.clear();
}

void PDFAppScanPictureLoader::start()
{
    // Owner 2026-11-09: one asynchronous job may be QtConcurrent::run; the watcher is a child of the loader
    m_isRunning = true;
    m_runningPage = m_page;
    m_runningSize = m_size;
    ++m_jobCount;
    m_watcher = new QFutureWatcher<Answer>(this);
    connect(m_watcher.data(), &QFutureWatcher<Answer>::finished, this, &PDFAppScanPictureLoader::onFinished);
    m_watcher->setFuture(QtConcurrent::run(&PDFAppScanPictureLoader::load, m_runningPage, m_runningSize));
}

void PDFAppScanPictureLoader::onFinished()
{
    const Answer answer = m_watcher->result();
    m_watcher->deleteLater();
    m_watcher = nullptr;
    m_isRunning = false;
    const bool isAnswerWanted = isWanted(m_runningPage, m_runningSize);
    m_runningPage = PDFScannedPage();
    if (!isAnswerWanted)
    {
        // A late answer: another page or size is wanted meanwhile, or none
        if (m_page.isValid())
        {
            start();
        }
        return;
    }

    m_picture = answer.picture;
    m_errorText = answer.errorText;

    // The last statement
    Q_EMIT pictureChanged();
}

// ------------------------------------------------------------------ PDFAppScanStage

PDFAppScanStage::PDFAppScanStage(QWidget* parent) :
    BaseClass(parent),
    m_loader(new PDFAppScanPictureLoader(this)),
    m_decodeTimer(new QTimer(this))
{
    setObjectName(QStringLiteral("scanStage"));
    m_captionLabel = PDFAppPageWidgets::createLabel(QString(), QFont::Normal, 11, PDFThemeColors::TextSecondary, this);
    m_captionLabel->setObjectName(QStringLiteral("scanStageCaption"));
    m_captionLabel->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    m_captionLabel->setWordWrap(true);
    m_captionLabel->hide();
    m_decodeTimer->setSingleShot(true);
    m_decodeTimer->setInterval(DECODE_DELAY);
    connect(m_decodeTimer, &QTimer::timeout, this, &PDFAppScanStage::requestPicture);
    connect(m_loader, &PDFAppScanPictureLoader::pictureChanged, this, &PDFAppScanStage::onPictureChanged);
}

PDFAppScanStage::~PDFAppScanStage() = default;

void PDFAppScanStage::setPage(const PDFScannedPage& page, const QSizeF& size, PageRotation turn)
{
    const bool isOther = !m_page.isSame(page);
    if (!isOther && m_size == size && m_turn == turn)
    {
        return;
    }
    m_page = page;
    m_size = size;
    m_turn = turn;
    updateGeometryOfPage();
    if (isOther)
    {
        // Another page is asked for at once, another size after a rest
        requestPicture();
        onPictureChanged();
    }
}

void PDFAppScanStage::clear()
{
    m_decodeTimer->stop();
    m_loader->clear();
    if (m_page.isValid())
    {
        m_page = PDFScannedPage();
        m_size = QSizeF();
        updateGeometryOfPage();
        onPictureChanged();
    }
}

void PDFAppScanStage::setFit(bool isFit)
{
    if (m_isFit != isFit)
    {
        m_isFit = isFit;
        updateGeometryOfPage();
    }
}

void PDFAppScanStage::setCaption(const QString& caption)
{
    if (m_caption != caption)
    {
        m_caption = caption;
        onPictureChanged();
    }
}

QSizeF PDFAppScanStage::getShownSize() const
{
    const bool isOnSide = m_turn == PageRotation::Rotate90 || m_turn == PageRotation::Rotate270;
    return isOnSide ? m_size.transposed() : m_size;
}

int PDFAppScanStage::getCaptionHeight() const
{
    return m_captionLabel->text().isEmpty() ? 0 : m_captionLabel->heightForWidth(qMax(1, width() - 2 * MARGIN_BOTTOM));
}

double PDFAppScanStage::getScale() const
{
    const QSizeF size = getShownSize();
    if (!m_page.isValid() || size.isEmpty())
    {
        return 0.0;
    }
    if (!m_isFit)
    {
        return PIXELS_PER_MILLIMETER;
    }
    const int captionHeight = getCaptionHeight();
    const double roomWidth = width() - 2.0 * MARGIN_SIDE;
    const double roomHeight = height() - MARGIN_TOP - MARGIN_BOTTOM - (captionHeight > 0 ? captionHeight + CAPTION_GAP : 0);
    return qMax(0.0, qMin(roomWidth / size.width(), roomHeight / size.height()));
}

QRectF PDFAppScanStage::getPageRect() const
{
    const double scale = getScale();
    if (scale <= 0.0)
    {
        return QRectF();
    }

    // In the middle of the room above its caption, on whole pixels
    const QSizeF size = getShownSize() * scale;
    const int captionHeight = getCaptionHeight();
    const double roomHeight = height() - MARGIN_TOP - MARGIN_BOTTOM - (captionHeight > 0 ? captionHeight + CAPTION_GAP : 0);
    const double left = qMax(double(MARGIN_BOTTOM), (width() - size.width()) * 0.5);
    const double top = MARGIN_TOP + qMax(0.0, (roomHeight - size.height()) * 0.5);
    return QRectF(QPointF(std::round(left), std::round(top)), size);
}

QSize PDFAppScanStage::sizeHint() const
{
    if (m_isFit || !m_page.isValid())
    {
        return QSize(320, 420);
    }
    const QSizeF size = getShownSize() * PIXELS_PER_MILLIMETER;
    const int captionHeight = getCaptionHeight();
    return QSize(int(std::ceil(size.width())) + 2 * MARGIN_BOTTOM, int(std::ceil(size.height())) + MARGIN_TOP + MARGIN_BOTTOM + (captionHeight > 0 ? captionHeight + CAPTION_GAP : 0));
}

QSize PDFAppScanStage::minimumSizeHint() const
{
    return m_isFit ? QSize(160, 160) : sizeHint();
}

QSize PDFAppScanStage::getWantedPictureSize() const
{
    const QRectF pageRect = getPageRect();
    const QSizeF pixels(m_page.getPixelSize());
    if (pageRect.isEmpty() || pixels.isEmpty())
    {
        return QSize();
    }

    // The pixels of the screen for the page as it was scanned; both directions, when their resolutions differ
    const bool isOnSide = m_turn == PageRotation::Rotate90 || m_turn == PageRotation::Rotate270;
    const QSizeF shown = (isOnSide ? pageRect.size().transposed() : pageRect.size()) * devicePixelRatioF();
    double scale = qMin(1.0, qMax(shown.width() / pixels.width(), shown.height() / pixels.height()));
    const double count = pixels.width() * pixels.height() * scale * scale;
    if (count > MAXIMUM_PIXELS)
    {
        scale *= std::sqrt(MAXIMUM_PIXELS / count);
    }
    return QSize(qMax(1, int(std::ceil(pixels.width() * scale))), qMax(1, int(std::ceil(pixels.height() * scale))));
}

void PDFAppScanStage::requestPicture()
{
    m_decodeTimer->stop();
    const QSize size = getWantedPictureSize();
    if (!size.isEmpty())
    {
        m_loader->request(m_page, size);
    }
    else if (!m_page.isValid())
    {
        m_loader->clear();
    }
}

void PDFAppScanStage::onPictureChanged()
{
    // A page, which cannot be read, says why instead of its caption; its thumbnail stays
    const QString errorText = m_page.isValid() ? m_loader->getErrorText() : QString();
    const QString text = errorText.isEmpty() ? m_caption : errorText;
    m_captionLabel->setTextColor(errorText.isEmpty() ? PDFThemeColors::TextSecondary : PDFThemeColors::TextDanger);
    if (m_captionLabel->text() != text)
    {
        m_captionLabel->setText(text);
        updateGeometryOfPage();
    }
    m_captionLabel->setVisible(!text.isEmpty() && m_page.isValid());
    update();
}

void PDFAppScanStage::updateGeometryOfPage()
{
    for (QWidget* child : findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly))
    {
        if (child != m_captionLabel)
        {
            child->setGeometry(rect());
        }
    }
    const QRectF pageRect = getPageRect();
    m_captionLabel->setGeometry(MARGIN_BOTTOM, int(std::ceil(pageRect.bottom())) + CAPTION_GAP, qMax(1, width() - 2 * MARGIN_BOTTOM), getCaptionHeight());
    updateGeometry();
    update();
    if (pageRect != m_lastPageRect)
    {
        m_lastPageRect = pageRect;
        if (m_page.isValid())
        {
            m_decodeTimer->start();
        }

        // Never inside of a resize: a slot may delete the stage
        if (!m_isGeometryChangedQueued)
        {
            m_isGeometryChangedQueued = true;
            QMetaObject::invokeMethod(this, &PDFAppScanStage::emitGeometryChanged, Qt::QueuedConnection);
        }
    }
}

void PDFAppScanStage::emitGeometryChanged()
{
    m_isGeometryChangedQueued = false;
    Q_EMIT geometryChanged();
}

void PDFAppScanStage::resizeEvent(QResizeEvent* event)
{
    BaseClass::resizeEvent(event);
    updateGeometryOfPage();
}

bool PDFAppScanStage::event(QEvent* event)
{
    if (event->type() == QEvent::DevicePixelRatioChange)
    {
        m_decodeTimer->start();
    }
    return BaseClass::event(event);
}

void PDFAppScanStage::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    const QRectF pageRect = getPageRect();
    if (pageRect.isEmpty())
    {
        return;
    }

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    PDFStylePainter::shadow(&painter, pageRect, PDFStylePainter::Radii(0), QPointF(0, 2), 8, PDFStylePainter::color(PDFThemeColors::EffectShadow));
    PDFStylePainter::fillRect(&painter, pageRect, PDFThemeColors::ReadingPaperPage);

    const QImage picture = m_loader->getPicture().isNull() ? m_page.getThumbnail() : m_loader->getPicture();
    if (!picture.isNull())
    {
        // Turned clockwise around the middle of the page
        const bool isOnSide = m_turn == PageRotation::Rotate90 || m_turn == PageRotation::Rotate270;
        const QSizeF size = isOnSide ? pageRect.size().transposed() : pageRect.size();
        PDFPainterStateGuard guard(&painter);
        painter.translate(pageRect.center());
        painter.rotate(90.0 * int(m_turn));
        painter.drawImage(QRectF(QPointF(-size.width() * 0.5, -size.height() * 0.5), size), picture);
    }
}

// ------------------------------------------------------------------ PDFAppScanAreaFrame

PDFAppScanAreaFrame::PDFAppScanAreaFrame(PDFAppScanStage* stage) :
    BaseClass(stage),
    m_stage(stage)
{
    setObjectName(QStringLiteral("scanAreaFrame"));
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    if (stage)
    {
        setGeometry(stage->rect());
        connect(stage, &PDFAppScanStage::geometryChanged, this, qOverload<>(&PDFAppScanAreaFrame::update));
    }
}

PDFAppScanAreaFrame::~PDFAppScanAreaFrame() = default;

PDFAppToolKeyGroup PDFAppScanAreaFrame::getKeyGroup()
{
    PDFAppToolKeyGroup group(tr("On the frame of the preview"), tr("Click the frame first"), PDFAppToolKeyGroup::Place::Part);
    group.add(KeyMove, tr("Move the frame"), PDFAppToolKey::getArrows());
    group.add(KeyMoveMore, tr("Move the frame by ten times larger steps"), PDFAppToolKey::getArrows(Qt::ControlModifier));
    group.add(KeyResize, tr("Change the width and the height"), PDFAppToolKey::getArrows(Qt::ShiftModifier));
    group.add(KeyResizeMore, tr("Change the size by larger steps"), PDFAppToolKey::getArrows(Qt::ControlModifier | Qt::ShiftModifier));
    return group;
}

void PDFAppScanAreaFrame::endDrag()
{
    // The old frame without a signal: the caller gives a new one
    if (m_isDragging)
    {
        m_isDragging = false;
        m_area = m_dragStartArea;
        updateCursor(NoSide);
        update();
    }
}

bool PDFAppScanAreaFrame::cancelDrag()
{
    if (!m_isDragging)
    {
        return false;
    }
    endDrag();

    // The last call: a slot may close the tool
    Q_EMIT areaChanging();
    return true;
}

void PDFAppScanAreaFrame::setBounds(const QSizeF& size, const QSizeF& minimumSize)
{
    const QSizeF minimum = minimumSize.expandedTo(QSizeF(MINIMUM_SIDE, MINIMUM_SIDE)).boundedTo(size);
    if (m_boundsSize != size || m_minimumSize != minimum)
    {
        endDrag();
        m_boundsSize = size;
        m_minimumSize = minimum;
        update();
    }
}

void PDFAppScanAreaFrame::setArea(const QRectF& area)
{
    // The same area again (another setting has changed) does not disturb a drag
    const QRectF& current = m_isDragging ? m_dragStartArea : m_area;
    if (current != area)
    {
        endDrag();
        m_area = area;
        updateCursor(NoSide);
        update();
    }
}

void PDFAppScanAreaFrame::setEditable(bool isEditable)
{
    if (m_isEditable != isEditable)
    {
        endDrag();
        m_isEditable = isEditable;
        updateCursor(NoSide);
        update();
    }
}

QRectF PDFAppScanAreaFrame::getFrameRect() const
{
    const double scale = m_stage ? m_stage->getScale() : 0.0;
    if (scale <= 0.0 || m_area.isEmpty())
    {
        return QRectF();
    }
    return QRectF(m_stage->getPageRect().topLeft() + m_area.topLeft() * scale, m_area.size() * scale);
}

PDFAppScanAreaFrame::Sides PDFAppScanAreaFrame::getHandle(int index)
{
    // The corners first: of two handles over each other (a small frame) the corner is hit
    static constexpr std::array<int, HANDLE_COUNT> HANDLES = { LeftSide | TopSide, RightSide | TopSide, RightSide | BottomSide, LeftSide | BottomSide,
                                                               TopSide, RightSide, BottomSide, LeftSide };
    return Sides(HANDLES[size_t(index)]);
}

QRectF PDFAppScanAreaFrame::getHandleRect(Sides sides) const
{
    const QRectF frame = getFrameRect();
    if (frame.isEmpty())
    {
        return QRectF();
    }
    const double x = sides.testFlag(LeftSide) ? frame.left() : (sides.testFlag(RightSide) ? frame.right() : frame.center().x());
    const double y = sides.testFlag(TopSide) ? frame.top() : (sides.testFlag(BottomSide) ? frame.bottom() : frame.center().y());
    return QRectF(x - HANDLE_SIZE * 0.5, y - HANDLE_SIZE * 0.5, HANDLE_SIZE, HANDLE_SIZE);
}

PDFAppScanAreaFrame::Sides PDFAppScanAreaFrame::getSidesAt(const QPointF& position) const
{
    if (!m_isEditable || m_area.isEmpty())
    {
        return NoSide;
    }
    for (int i = 0; i < HANDLE_COUNT; ++i)
    {
        if (getHandleRect(getHandle(i)).adjusted(-HIT_TOLERANCE, -HIT_TOLERANCE, HIT_TOLERANCE, HIT_TOLERANCE).contains(position))
        {
            return getHandle(i);
        }
    }
    return getFrameRect().contains(position) ? Sides(AllSides) : Sides(NoSide);
}

QRectF PDFAppScanAreaFrame::getMovedArea(const QRectF& start, Sides sides, const QPointF& delta) const
{
    const double maximumX = m_boundsSize.width();
    const double maximumY = m_boundsSize.height();
    QRectF area = start;
    if (sides == Sides(AllSides))
    {
        area.moveLeft(qBound(0.0, start.left() + delta.x(), qMax(0.0, maximumX - start.width())));
        area.moveTop(qBound(0.0, start.top() + delta.y(), qMax(0.0, maximumY - start.height())));
        return area;
    }

    // A moved side stops at the edge of the glass and at the smallest size, the other sides stay where they are
    const double minimumWidth = qMin(m_minimumSize.width(), start.width());
    const double minimumHeight = qMin(m_minimumSize.height(), start.height());
    if (sides.testFlag(LeftSide))
    {
        area.setLeft(qBound(0.0, start.left() + delta.x(), start.right() - minimumWidth));
    }
    if (sides.testFlag(RightSide))
    {
        area.setRight(qBound(start.left() + minimumWidth, start.right() + delta.x(), qMax(maximumX, start.left() + minimumWidth)));
    }
    if (sides.testFlag(TopSide))
    {
        area.setTop(qBound(0.0, start.top() + delta.y(), start.bottom() - minimumHeight));
    }
    if (sides.testFlag(BottomSide))
    {
        area.setBottom(qBound(start.top() + minimumHeight, start.bottom() + delta.y(), qMax(maximumY, start.top() + minimumHeight)));
    }
    return area;
}

QPointF PDFAppScanAreaFrame::mapToGlass(const QPointF& position) const
{
    const double scale = m_stage ? m_stage->getScale() : 0.0;
    return scale > 0.0 ? (position - m_stage->getPageRect().topLeft()) / scale : QPointF();
}

void PDFAppScanAreaFrame::updateCursor(Sides sides)
{
    if (sides == Sides(AllSides))
    {
        setCursor(Qt::SizeAllCursor);
    }
    else if (sides == (LeftSide | TopSide) || sides == (RightSide | BottomSide))
    {
        setCursor(Qt::SizeFDiagCursor);
    }
    else if (sides == (RightSide | TopSide) || sides == (LeftSide | BottomSide))
    {
        setCursor(Qt::SizeBDiagCursor);
    }
    else if (sides == Sides(LeftSide) || sides == Sides(RightSide))
    {
        setCursor(Qt::SizeHorCursor);
    }
    else if (sides == Sides(TopSide) || sides == Sides(BottomSide))
    {
        setCursor(Qt::SizeVerCursor);
    }
    else if (m_isEditable && m_area.isEmpty())
    {
        setCursor(Qt::CrossCursor);
    }
    else
    {
        unsetCursor();
    }
}

bool PDFAppScanAreaFrame::event(QEvent* event)
{
    if (event->type() == QEvent::UngrabMouse || event->type() == QEvent::WindowDeactivate)
    {
        // The release goes to somebody else
        QPointer<PDFAppScanAreaFrame> guard(this);
        cancelDrag();
        if (!guard)
        {
            return true;
        }
    }
    return BaseClass::event(event);
}

void PDFAppScanAreaFrame::hideEvent(QHideEvent* event)
{
    BaseClass::hideEvent(event);
    cancelDrag();
}

void PDFAppScanAreaFrame::focusInEvent(QFocusEvent* event)
{
    BaseClass::focusInEvent(event);
    update();
}

void PDFAppScanAreaFrame::focusOutEvent(QFocusEvent* event)
{
    BaseClass::focusOutEvent(event);
    update();
}

void PDFAppScanAreaFrame::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    const QRectF frame = getFrameRect();
    if (frame.isEmpty())
    {
        return;
    }

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    // What is not scanned is darkened
    QPainterPath outside;
    outside.addRect(m_stage->getPageRect());
    QPainterPath inside;
    inside.addRect(frame);
    painter.fillPath(outside.subtracted(inside), PDFStylePainter::color(PDFThemeColors::BgScrim));

    PDFStylePainter::strokeInside(&painter, frame.adjusted(-BORDER_WIDTH * 0.5, -BORDER_WIDTH * 0.5, BORDER_WIDTH * 0.5, BORDER_WIDTH * 0.5), PDFStylePainter::Radii(0), PDFThemeColors::BgAccent, BORDER_WIDTH);
    for (int i = 0; m_isEditable && i < HANDLE_COUNT; ++i)
    {
        const QRectF handle = getHandleRect(getHandle(i));
        PDFStylePainter::fillRect(&painter, handle, PDFThemeColors::BgSurface);
        PDFStylePainter::strokeInside(&painter, handle, PDFStylePainter::Radii(0), PDFThemeColors::BgAccent, BORDER_WIDTH);
    }
    if (hasFocus() && PDFWidgetStyle::isFocusRingVisible(this))
    {
        PDFStylePainter::strokeInside(&painter, frame.adjusted(-4, -4, 4, 4), PDFStylePainter::Radii(2), PDFThemeColors::BorderFocus, 2.0);
    }
}

void PDFAppScanAreaFrame::mousePressEvent(QMouseEvent* event)
{
    const Sides sides = getSidesAt(event->position());
    const QPointF position = mapToGlass(event->position());
    const bool isNewFrame = m_isEditable && m_area.isEmpty() && QRectF(QPointF(0.0, 0.0), m_boundsSize).contains(position);
    if (event->button() != Qt::LeftButton || m_isDragging || (!sides && !isNewFrame))
    {
        event->ignore();
        return;
    }

    event->accept();
    m_isDragging = true;
    m_dragSides = sides;
    m_dragStart = position;
    m_dragStartArea = m_area;
    setFocus(Qt::MouseFocusReason);
}

void PDFAppScanAreaFrame::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_isDragging)
    {
        updateCursor(getSidesAt(event->position()));
        event->ignore();
        return;
    }

    event->accept();
    if (!event->buttons().testFlag(Qt::LeftButton))
    {
        // The release was lost
        cancelDrag();
        return;
    }

    const QPointF position = mapToGlass(event->position());
    QRectF area;
    if (m_dragSides)
    {
        area = getMovedArea(m_dragStartArea, m_dragSides, position - m_dragStart);
    }
    else
    {
        area = QRectF(m_dragStart, position).normalized().intersected(QRectF(QPointF(0.0, 0.0), m_boundsSize));
        area = area.width() < m_minimumSize.width() || area.height() < m_minimumSize.height() ? QRectF() : area;
    }
    if (area != m_area)
    {
        m_area = area;
        update();

        // The last call: a slot may close the tool
        Q_EMIT areaChanging();
    }
}

void PDFAppScanAreaFrame::mouseReleaseEvent(QMouseEvent* event)
{
    if (!m_isDragging || event->button() != Qt::LeftButton)
    {
        event->ignore();
        return;
    }

    event->accept();
    m_isDragging = false;
    updateCursor(getSidesAt(event->position()));

    // The last call: a slot may close the tool
    if (m_area != m_dragStartArea)
    {
        Q_EMIT areaChosen(m_area);
    }
    else
    {
        Q_EMIT areaChanging();
    }
}

void PDFAppScanAreaFrame::keyPressEvent(QKeyEvent* event)
{
    const PDFAppToolKeyGroup group = getKeyGroup();
    const PDFAppToolKey* key = m_isEditable && !m_area.isEmpty() && !m_isDragging ? group.findKey(event) : nullptr;
    if (!key)
    {
        BaseClass::keyPressEvent(event);
        return;
    }

    // The arrows are always in the order left, right, up, down (PDFAppToolKey::getArrows); the glass is not mirrored
    static constexpr std::array<QPointF, 4> DIRECTIONS = { QPointF(-1.0, 0.0), QPointF(1.0, 0.0), QPointF(0.0, -1.0), QPointF(0.0, 1.0) };
    const qsizetype direction = key->sequences.indexOf(QKeySequence(QKeyCombination(event->modifiers() & ~Qt::KeypadModifier, Qt::Key(event->key()))));
    event->accept();
    if (direction < 0 || direction >= qsizetype(DIRECTIONS.size()))
    {
        return;
    }
    const double step = key->id == KeyMoveMore || key->id == KeyResizeMore ? KEY_LARGE_STEP : KEY_STEP;
    const bool isResize = key->id == KeyResize || key->id == KeyResizeMore;
    const QRectF area = getMovedArea(m_area, isResize ? Sides(RightSide | BottomSide) : Sides(AllSides), DIRECTIONS[size_t(direction)] * step);
    if (area != m_area)
    {
        m_area = area;
        update();

        // The last call
        Q_EMIT areaChosen(m_area);
    }
}

}   // namespace pdf

#include "moc_pdfappscanstage.cpp"
