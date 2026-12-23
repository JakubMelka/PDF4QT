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

#include "pdfappocrperspective.h"
#include "pdfapplocale.h"
#include "pdfappocrannouncer.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrpagemenu.h"
#include "pdfappocrregions.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolhost.h"
#include "pdfapptoolpanelbuilder.h"
#include "pdfapptoolpanelparts.h"
#include "pdfcatalog.h"
#include "pdfdocument.h"
#include "pdffluentwidgets.h"
#include "pdfocrcanvasimages.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrenvironment.h"
#include "pdfocrsession.h"
#include "pdfpage.h"
#include "pdfpainterutils.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"
#include "pdfthemeiconengine.h"

#include <QAccessible>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineF>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPolygonF>
#include <QPushButton>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>

namespace pdf
{

/// Helpers of the perspective correction
class PDFAppOcrPerspectiveHelper
{
public:
    PDFAppOcrPerspectiveHelper() = delete;

    /// The scale of the transform (pixels per unit of the page space)
    static qreal getScale(const QTransform& transform)
    {
        const qreal scale = std::sqrt(std::abs(transform.determinant()));
        return std::isfinite(scale) ? scale : 0.0;
    }

    /// The arrow keys as a step (dx, dy) of one pixel of the view; null for another key
    static QPointF getArrowStep(int key)
    {
        switch (key)
        {
            case Qt::Key_Left:
                return QPointF(-1.0, 0.0);
            case Qt::Key_Right:
                return QPointF(1.0, 0.0);
            case Qt::Key_Up:
                return QPointF(0.0, -1.0);
            case Qt::Key_Down:
                return QPointF(0.0, 1.0);
            default:
                break;
        }
        return QPointF();
    }

    /// The point inside of the bounds (no bounds: the point)
    static QPointF limitPoint(const QPointF& point, const QRectF& bounds)
    {
        return bounds.isEmpty() ? point : QPointF(qBound(bounds.left(), point.x(), bounds.right()), qBound(bounds.top(), point.y(), bounds.bottom()));
    }

    /// Tells a text to the user: the transient message of the host of the tool (the last call)
    static void showMessage(PDFAppOcrWorkspace* workspace, const QString& text)
    {
        if (PDFAppToolHost* host = !text.isEmpty() ? PDFAppOcrPageCommands::getHost(workspace) : nullptr)
        {
            host->showTransientMessage(text);
        }
    }
};

// -------------------------------------------------------------------------
// PDFAppOcrPerspectiveTexts
// -------------------------------------------------------------------------

QString PDFAppOcrPerspectiveTexts::getSectionTitle()
{
    return tr("Perspective correction");
}

QString PDFAppOcrPerspectiveTexts::getCollapsedHint()
{
    return tr("Photographed pages: drag the corners of the document");
}

QString PDFAppOcrPerspectiveTexts::getExpandedHint()
{
    return tr("Photographed pages");
}

QString PDFAppOcrPerspectiveTexts::getCorrectText()
{
    return tr("Correct the perspective of this page");
}

QString PDFAppOcrPerspectiveTexts::getSetCornersText()
{
    return tr("Set Corners");
}

QString PDFAppOcrPerspectiveTexts::getResetCornersText()
{
    return tr("Reset Corners");
}

QString PDFAppOcrPerspectiveTexts::getApplyToCheckedText()
{
    return tr("Apply to Checked Pages");
}

QString PDFAppOcrPerspectiveTexts::getShowCorrectedText()
{
    return tr("Show the corrected image");
}

QString PDFAppOcrPerspectiveTexts::getDeskewText()
{
    return tr("Deskew is not applied to corrected pages.");
}

QString PDFAppOcrPerspectiveTexts::getCopyText(const PDFOCRPerspectiveCopy& copy)
{
    if (!copy.outcome.isDone())
    {
        return copy.outcome.reason;
    }

    // Frame 31: "Used for 12 pages, 2 of a different size skipped."
    QString text = tr("Used for %Ln pages", nullptr, copy.changedPages);
    if (copy.differentPages > 0)
    {
        text += tr(", %Ln of a different size skipped", nullptr, copy.differentPages);
    }
    if (copy.refusedPages > 0)
    {
        text += tr(", %Ln being recognized left as they are", nullptr, copy.refusedPages);
    }
    return text + tr(".");
}

QString PDFAppOcrPerspectiveTexts::getModeHint()
{
    return tr("Perspective: drag the four corners of the document in the original view · Enter confirms · Esc cancels");
}

QString PDFAppOcrPerspectiveTexts::getHelpText()
{
    return tr("Drag the corners of the document. Enter confirms, Escape cancels.");
}

QString PDFAppOcrPerspectiveTexts::getKeysText()
{
    return tr("Tab goes to the next corner, the arrow keys move it, with Shift by larger steps.");
}

QString PDFAppOcrPerspectiveTexts::getCornerText(bool isTop, bool isLeft, int percentFromLeft, int percentFromTop)
{
    const QString corner = isTop ? (isLeft ? tr("Top left corner") : tr("Top right corner")) : (isLeft ? tr("Bottom left corner") : tr("Bottom right corner"));
    return tr("%1: %2").arg(corner, PDFAppOcrRegionTexts::getCornerPlaceText(percentFromLeft, percentFromTop));
}

QString PDFAppOcrPerspectiveTexts::getTagText()
{
    return tr("Perspective corrected");
}

QString PDFAppOcrPerspectiveTexts::getNotUsedText(const QString& reason)
{
    return tr("The corners are not used: %1").arg(reason);
}

QString PDFAppOcrPerspectiveTexts::getNoCanvasText()
{
    return tr("The corners are set on the page of the canvas, which is not shown.");
}

QString PDFAppOcrPerspectiveTexts::getSetCornersToolTip()
{
    return tr("Drag the four corners of the document on the original page");
}

QString PDFAppOcrPerspectiveTexts::getResetCornersToolTip()
{
    return tr("The corners of the whole page: the page is not corrected");
}

QString PDFAppOcrPerspectiveTexts::getApplyToCheckedToolTip()
{
    return tr("The corners of this page for the checked pages of the same size and rotation");
}

// -------------------------------------------------------------------------
// PDFAppOcrPerspectiveMode
// -------------------------------------------------------------------------

PDFAppOcrPerspectiveMode::PDFAppOcrPerspectiveMode(PDFAppOcrPerspectiveCorners* corners) :
    m_owner(corners),
    m_arbiter(corners ? corners->getArbiter() : nullptr)
{

}

PDFAppOcrPerspectiveMode::~PDFAppOcrPerspectiveMode()
{
    // The rule of the two sides: the arbiter forgets the mode while it is there
    if (PDFAppOcrCanvasArbiter* arbiter = m_arbiter.data())
    {
        arbiter->forgetMode(this);
    }
}

QString PDFAppOcrPerspectiveMode::getId() const
{
    return QString::fromLatin1(MODE_ID);
}

QString PDFAppOcrPerspectiveMode::getHint() const
{
    return PDFAppOcrPerspectiveTexts::getModeHint();
}

QString PDFAppOcrPerspectiveMode::getHelpText() const
{
    return PDFAppOcrPerspectiveTexts::getHelpText();
}

bool PDFAppOcrPerspectiveMode::isSameTransform(const QTransform& first, const QTransform& second)
{
    const qreal values[][2] = { { first.m11(), second.m11() }, { first.m12(), second.m12() }, { first.m21(), second.m21() },
                                { first.m22(), second.m22() }, { first.dx(), second.dx() }, { first.dy(), second.dy() } };
    for (const auto& pair : values)
    {
        if (std::abs(pair[0] - pair[1]) > 1.0e-6 * (1.0 + std::abs(pair[0])))
        {
            return false;
        }
    }
    return true;
}

std::optional<QTransform> PDFAppOcrPerspectiveMode::getOriginalPageToView() const
{
    const PDFAppOcrCanvasPart* canvas = m_owner ? m_owner->getCanvas() : nullptr;
    if (!canvas || canvas->getShownPage() != m_pageIndex)
    {
        return std::nullopt;
    }

    const std::vector<PDFAppOcrCanvasPart::ImageKind> kinds = canvas->getShownKinds();
    if (std::find(kinds.cbegin(), kinds.cend(), PDFAppOcrCanvasPart::ImageKind::Original) == kinds.cend())
    {
        return std::nullopt;
    }
    return canvas->getPageToView(PDFAppOcrCanvasPart::ImageKind::Original);
}

void PDFAppOcrPerspectiveMode::activate()
{
    m_draggedCorner = -1;
    m_focusedCorner = 0;
    m_isKeyLoupe = false;

    // The corners of the page, or of the whole page
    PDFOCRDocumentState* state = m_owner ? m_owner->getState() : nullptr;
    m_cropBox = m_owner ? m_owner->getCropBox(m_pageIndex) : QRectF();
    const std::optional<PDFOCRQuad> stored = state ? PDFOCRRegionEdits(state).getPerspective(m_pageIndex) : std::nullopt;
    m_corners = stored ? *stored : PDFOCRQuad::fromRect(m_cropBox);
    validate();
    updateView();
}

void PDFAppOcrPerspectiveMode::deactivate()
{
    // A drag in progress is dropped: nothing is written
    if (m_draggedCorner >= 0)
    {
        m_corners.points[size_t(m_draggedCorner)] = m_dragStartCorner;
    }
    m_draggedCorner = -1;
    m_isKeyLoupe = false;
    if (m_owner)
    {
        m_owner->cancelCornerAnnouncement();
    }
    updateView();
}

QString PDFAppOcrPerspectiveMode::getFocusedCornerText() const
{
    const std::optional<QTransform> pageToView = getOriginalPageToView();
    if (!pageToView || m_cropBox.isEmpty())
    {
        return QString();
    }

    // As the page is seen (a rotated page too): the corner among the four, its place on the page
    const QPointF point = pageToView->map(m_corners.points[size_t(m_focusedCorner)]);
    QPointF center;
    for (const QPointF& corner : m_corners.points)
    {
        center += pageToView->map(corner) * 0.25;
    }
    const QRectF page = pageToView->mapRect(m_cropBox);
    const int percentFromLeft = qBound(0, qRound((point.x() - page.left()) / page.width() * 100.0), 100);
    const int percentFromTop = qBound(0, qRound((point.y() - page.top()) / page.height() * 100.0), 100);
    return PDFAppOcrPerspectiveTexts::getCornerText(point.y() <= center.y(), point.x() <= center.x(), percentFromLeft, percentFromTop);
}

void PDFAppOcrPerspectiveMode::validate()
{
    PDFOCRDocumentState* state = m_owner ? m_owner->getState() : nullptr;
    m_validation = PDFOCRRegionEdits(state).validatePerspective(m_pageIndex, m_corners);
}

void PDFAppOcrPerspectiveMode::updateView() const
{
    const PDFAppOcrCanvasPart* canvas = m_owner ? m_owner->getCanvas() : nullptr;
    if (PDFAppOcrCanvasView* view = canvas ? canvas->getCanvasView() : nullptr)
    {
        view->update();
    }
}

void PDFAppOcrPerspectiveMode::setCorner(int corner, const QPointF& pagePoint)
{
    if (corner < 0 || corner > 3 || !std::isfinite(pagePoint.x()) || !std::isfinite(pagePoint.y()))
    {
        return;
    }

    // The corner stays on the page (the rule allows PerspectiveTolerance outside, the drag none)
    m_corners.points[size_t(corner)] = PDFAppOcrPerspectiveHelper::limitPoint(pagePoint, m_cropBox);
    validate();
}

void PDFAppOcrPerspectiveMode::setFocusedCorner(int corner)
{
    if (corner >= 0 && corner <= 3)
    {
        m_focusedCorner = corner;
        updateView();
    }
}

void PDFAppOcrPerspectiveMode::focusNextCorner(bool isForward)
{
    setFocusedCorner((m_focusedCorner + (isForward ? 1 : 3)) % 4);
}

void PDFAppOcrPerspectiveMode::resetToPage()
{
    m_draggedCorner = -1;
    m_corners = PDFOCRQuad::fromRect(m_cropBox);
    validate();
    updateView();
}

bool PDFAppOcrPerspectiveMode::confirm()
{
    PDFAppOcrPerspectiveCorners* owner = m_owner;
    if (!owner)
    {
        return false;
    }

    // A shape the rule refuses is not written: the reason is shown, the mode stays
    validate();
    if (!m_validation.isDone())
    {
        owner->showRefusal(PDFAppOcrPerspectiveTexts::getNotUsedText(m_validation.reason));
        return false;
    }

    // ONE write; the mode ends after it (the write emits: the owner is checked)
    QPointer<PDFAppOcrPerspectiveCorners> guard(owner);
    const PDFOCRPartOutcome outcome = owner->writeCorners(m_pageIndex, m_corners);
    if (!guard || !outcome.isDone())
    {
        return false;
    }

    // The last call: the arbiter tells the GUI that the mode ended
    guard->endCorners();
    return true;
}

PDFAppOcrPerspectiveMode::Loupe PDFAppOcrPerspectiveMode::getLoupe() const
{
    Loupe loupe;
    const int corner = m_draggedCorner >= 0 ? m_draggedCorner : (m_isKeyLoupe ? m_focusedCorner : -1);
    const PDFAppOcrCanvasPart* canvas = m_owner ? m_owner->getCanvas() : nullptr;
    const std::optional<QTransform> pageToView = getOriginalPageToView();
    const PDFOCRCanvasImages* images = canvas ? canvas->getImages(PDFAppOcrCanvasPart::ImageKind::Original) : nullptr;
    const PDFOCRDocumentState* state = m_owner ? m_owner->getState() : nullptr;
    if (corner < 0 || !pageToView || !images || !state)
    {
        return loupe;
    }

    // The pixels of the image of the Original pane of the page and of the held revision
    const PDFOCRCanvasImage& image = images->getImage();
    if (!image.outcome.isDone() || image.image.isNull() || image.request.pageIndex != m_pageIndex ||
        image.request.kind != PDFAppOcrCanvasPart::ImageKind::Original || !state->isCurrentRevision(image.revision))
    {
        return loupe;
    }

    const qreal viewScale = PDFAppOcrPerspectiveHelper::getScale(*pageToView);
    const qreal imageScale = PDFAppOcrPerspectiveHelper::getScale(image.pageToImage);
    if (!(viewScale > 0.0) || !(imageScale > 0.0))
    {
        return loupe;
    }

    // The source: LOUPE_SIZE / LOUPE_MAGNIFICATION pixels of the view around the corner, in the pixels of the image
    const QPointF pagePoint = m_corners.points[size_t(corner)];
    const QPointF imagePoint = image.pageToImage.map(pagePoint);
    const qreal sourceSize = LOUPE_SIZE / LOUPE_MAGNIFICATION * (imageScale / viewScale);
    loupe.sourceRect = QRectF(imagePoint.x() - sourceSize * 0.5, imagePoint.y() - sourceSize * 0.5, sourceSize, sourceSize);

    // The loupe lies towards the inside of the quadrilateral, so it does not cover the corner
    loupe.viewCorner = pageToView->map(pagePoint);
    QPointF center;
    for (const QPointF& point : m_corners.points)
    {
        center += pageToView->map(point) * 0.25;
    }
    QPointF direction = center - loupe.viewCorner;
    const qreal length = std::hypot(direction.x(), direction.y());
    constexpr qreal DIAGONAL = 0.70710678118654752;
    direction = length > 1.0 ? direction / length : QPointF(DIAGONAL, DIAGONAL);
    const QPointF loupeCenter = loupe.viewCorner + direction * LOUPE_DISTANCE;
    loupe.viewRect = QRectF(loupeCenter.x() - LOUPE_SIZE * 0.5, loupeCenter.y() - LOUPE_SIZE * 0.5, LOUPE_SIZE, LOUPE_SIZE);
    loupe.isShown = true;
    return loupe;
}

bool PDFAppOcrPerspectiveMode::mousePress(const PDFAppOcrCanvasPointer& pointer)
{
    if (!m_owner || pointer.pageIndex != m_pageIndex)
    {
        return false;
    }

    // Only the Original pane; a press elsewhere on the page is taken and does nothing (no word is chosen)
    const std::optional<QTransform> pageToView = getOriginalPageToView();
    if (!pageToView || !isSameTransform(pointer.pageToView, *pageToView))
    {
        return true;
    }

    // The nearest handle within its radius and the tolerance of the pointer
    int nearest = -1;
    qreal nearestDistance = std::numeric_limits<qreal>::max();
    for (int corner = 0; corner < 4; ++corner)
    {
        const qreal distance = QLineF(pageToView->map(m_corners.points[size_t(corner)]), pointer.viewPoint).length();
        if (distance <= HANDLE_RADIUS + PDFAppOcrCanvasPart::HIT_TOLERANCE && distance < nearestDistance)
        {
            nearest = corner;
            nearestDistance = distance;
        }
    }

    if (nearest >= 0)
    {
        m_draggedCorner = nearest;
        m_focusedCorner = nearest;
        m_dragStartCorner = m_corners.points[size_t(nearest)];
        m_isKeyLoupe = false;
        updateView();
    }
    return true;
}

bool PDFAppOcrPerspectiveMode::mouseMove(const PDFAppOcrCanvasPointer& pointer)
{
    if (m_draggedCorner < 0)
    {
        return false;
    }

    // The point is mapped by the pane of the press (the Original pane)
    setCorner(m_draggedCorner, pointer.pagePoint);
    updateView();
    return true;
}

bool PDFAppOcrPerspectiveMode::mouseRelease(const PDFAppOcrCanvasPointer& pointer)
{
    if (m_draggedCorner < 0)
    {
        return true;
    }

    // The corner stays where it was dropped; nothing is written before Enter
    setCorner(m_draggedCorner, pointer.pagePoint);
    m_draggedCorner = -1;
    updateView();
    return true;
}

void PDFAppOcrPerspectiveMode::cancelPointer()
{
    // The drag ends without its release: the corner goes back, nothing is written
    if (m_draggedCorner >= 0)
    {
        m_corners.points[size_t(m_draggedCorner)] = m_dragStartCorner;
        m_draggedCorner = -1;
        validate();
        updateView();
    }
}

bool PDFAppOcrPerspectiveMode::isKeyWanted(const QKeyEvent* event) const
{
    const Qt::KeyboardModifiers modifiers = event->modifiers() & ~Qt::KeypadModifier;
    const bool isEnter = event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter;
    if (isEnter)
    {
        return modifiers == Qt::NoModifier;
    }
    return (modifiers == Qt::NoModifier || modifiers == Qt::ShiftModifier) && !PDFAppOcrPerspectiveHelper::getArrowStep(event->key()).isNull();
}

bool PDFAppOcrPerspectiveMode::keyPress(QKeyEvent* event)
{
    if (!m_owner || !isKeyWanted(event))
    {
        return false;
    }

    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
    {
        // The last call: the write, the end of the mode
        confirm();
        return true;
    }

    // An arrow: the focused corner by a pixel of the view (Shift: ten) in the direction of the view
    const std::optional<QTransform> pageToView = getOriginalPageToView();
    if (!pageToView || !pageToView->isInvertible() || m_draggedCorner >= 0)
    {
        return true;
    }

    const qreal pixels = (event->modifiers() & Qt::ShiftModifier) ? 10.0 : 1.0;
    const QPointF viewPoint = pageToView->map(m_corners.points[size_t(m_focusedCorner)]) + PDFAppOcrPerspectiveHelper::getArrowStep(event->key()) * pixels;
    setCorner(m_focusedCorner, pageToView->inverted().map(viewPoint));
    m_isKeyLoupe = true;
    updateView();
    m_owner->queueCornerAnnouncement();
    return true;
}

void PDFAppOcrPerspectiveMode::paint(QPainter* painter, PDFInteger pageIndex, const QTransform& pageToView) const
{
    // Only on the Original pane of the page of the corners
    const std::optional<QTransform> original = getOriginalPageToView();
    if (!painter || pageIndex != m_pageIndex || !original || !isSameTransform(pageToView, *original))
    {
        return;
    }

    PDFPainterStateGuard guard(painter);
    painter->setRenderHint(QPainter::Antialiasing, true);

    // The quadrilateral: orange, or red and dashed when the rule refuses it
    const bool isValid = m_validation.isDone();
    const QPolygonF polygon = pageToView.map(m_corners.toPolygon());
    QPen pen(PDFStylePainter::color(isValid ? PDFThemeColors::AccentAmberBorderStrong : PDFThemeColors::AccentRedBorderStrong), 2.0, isValid ? Qt::SolidLine : Qt::DashLine);
    pen.setCosmetic(true);
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);
    painter->drawPolygon(polygon);

    // The four round handles; the focused one has the focus ring
    const QColor handleColor = PDFStylePainter::color(isValid ? PDFThemeColors::AccentAmberIcon : PDFThemeColors::AccentRedIcon);
    for (int corner = 0; corner < 4 && corner < polygon.size(); ++corner)
    {
        const QPointF center = polygon[corner];
        painter->setPen(QPen(PDFStylePainter::color(PDFThemeColors::BgSurface), 1.5));
        painter->setBrush(handleColor);
        painter->drawEllipse(center, HANDLE_RADIUS, HANDLE_RADIUS);
        if (corner == m_focusedCorner)
        {
            painter->setBrush(Qt::NoBrush);
            painter->setPen(QPen(PDFStylePainter::color(PDFThemeColors::BorderFocus), 2.0));
            painter->drawEllipse(center, HANDLE_RADIUS + 3.0, HANDLE_RADIUS + 3.0);
        }
    }

    // The loupe with its cross
    const Loupe loupe = getLoupe();
    const PDFAppOcrCanvasPart* canvas = m_owner ? m_owner->getCanvas() : nullptr;
    const PDFOCRCanvasImages* images = canvas ? canvas->getImages(PDFAppOcrCanvasPart::ImageKind::Original) : nullptr;
    if (loupe.isShown && images)
    {
        PDFPainterStateGuard loupeGuard(painter);
        QPainterPath circle;
        circle.addEllipse(loupe.viewRect);
        painter->setClipPath(circle);
        painter->fillRect(loupe.viewRect, PDFStylePainter::color(PDFThemeColors::BgSurface));
        painter->drawImage(loupe.viewRect, images->getImage().image, loupe.sourceRect);
        painter->setClipping(false);

        const QPointF center = loupe.viewRect.center();
        const qreal arm = LOUPE_SIZE * 0.25;
        painter->setPen(QPen(PDFStylePainter::color(PDFThemeColors::AccentAmberBorderStrong), 1.0));
        painter->drawLine(QPointF(center.x() - arm, center.y()), QPointF(center.x() + arm, center.y()));
        painter->drawLine(QPointF(center.x(), center.y() - arm), QPointF(center.x(), center.y() + arm));
        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(PDFStylePainter::color(PDFThemeColors::TextPrimary), 1.5));
        painter->drawEllipse(loupe.viewRect);
    }
}

Qt::CursorShape PDFAppOcrPerspectiveMode::getCursorShape() const
{
    return Qt::CrossCursor;
}

// -------------------------------------------------------------------------
// PDFAppOcrPerspectiveCorners
// -------------------------------------------------------------------------

PDFAppOcrPerspectiveCorners::PDFAppOcrPerspectiveCorners(PDFAppOcrCanvasPart* canvas, PDFAppOcrWorkspace* workspace) :
    BaseClass(canvas),
    PDFRetirable(this),
    m_canvas(canvas),
    m_workspace(workspace)
{
    setObjectName(QString::fromLatin1(OBJECT_NAME));

    if (workspace && !workspace->isShutDown())
    {
        m_arbiter = workspace->getArbiter();
        m_state = workspace->getState();
    }

    m_cornerTimer = new QTimer(this);
    m_cornerTimer->setObjectName(QStringLiteral("ocrPerspectiveCornerTimer"));
    m_cornerTimer->setSingleShot(true);
    m_cornerTimer->setInterval(CORNER_ANNOUNCE_DELAY);
    connect(m_cornerTimer, &QTimer::timeout, this, &PDFAppOcrPerspectiveCorners::announceCorner);

    // The mode holds the arbiter itself
    m_mode = std::make_unique<PDFAppOcrPerspectiveMode>(this);

    // The workspace, the state, the images and the view are outside of the subtree
    if (workspace)
    {
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::currentPageChanged, this, &PDFAppOcrPerspectiveCorners::onCurrentPageChanged);
    }
    if (PDFOCRDocumentState* state = m_state.data())
    {
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFAppOcrPerspectiveCorners::onRevisionChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::phaseChanged, this, &PDFAppOcrPerspectiveCorners::onWorkChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pagesInWorkChanged, this, &PDFAppOcrPerspectiveCorners::onWorkChanged);
    }
    if (canvas)
    {
        if (PDFOCRCanvasImages* images = canvas->getImages(PDFAppOcrCanvasPart::ImageKind::Original))
        {
            PDFDeferredDeletion::connect(images, &PDFOCRCanvasImages::imageReady, this, &PDFAppOcrPerspectiveCorners::onImageReady);
        }
        if (PDFAppOcrCanvasView* view = canvas->getCanvasView())
        {
            // Tab of the view: QWidget::event takes it before keyPressEvent
            PDFDeferredDeletion::installEventFilter(view, this, this);
        }
    }

    // The section of the right panel finds the corners through the perspective of the tool
    if (PDFAppOcrPerspectiveTool* tool = PDFAppOcrPerspectiveTool::get(workspace))
    {
        tool->setCorners(this);
    }
}

PDFAppOcrPerspectiveCorners::~PDFAppOcrPerspectiveCorners()
{
    // The mode leaves the arbiter in its destructor (the rule of the two sides)
    m_mode.reset();
}

void PDFAppOcrPerspectiveCorners::registerContributions()
{
    PDFAppOcrContributions::addSection(PDFAppOcrSectionSlot::Image, std::make_shared<PDFAppOcrPerspectiveSection>());
    PDFAppOcrContributions::addTool(std::make_shared<PDFAppOcrPerspectiveContribution>());
}

PDFAppOcrPerspectiveCorners* PDFAppOcrPerspectiveCorners::get(PDFAppOcrWorkspace* workspace)
{
    const PDFAppOcrPerspectiveTool* tool = PDFAppOcrPerspectiveTool::get(workspace);
    return tool ? tool->getCorners() : nullptr;
}

PDFAppOcrCanvasPart* PDFAppOcrPerspectiveCorners::getCanvas() const
{
    return m_canvas.data();
}

PDFAppOcrWorkspace* PDFAppOcrPerspectiveCorners::getWorkspace() const
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    return workspace && !workspace->isShutDown() ? workspace : nullptr;
}

PDFAppOcrCanvasArbiter* PDFAppOcrPerspectiveCorners::getArbiter() const
{
    return getWorkspace() ? m_arbiter.data() : nullptr;
}

PDFOCRDocumentState* PDFAppOcrPerspectiveCorners::getState() const
{
    return getWorkspace() ? m_state.data() : nullptr;
}

bool PDFAppOcrPerspectiveCorners::isActive() const
{
    const PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    return arbiter && m_mode && arbiter->getActiveMode() == m_mode.get();
}

bool PDFAppOcrPerspectiveCorners::isActive(PDFInteger pageIndex) const
{
    return isActive() && m_mode->getPageIndex() == pageIndex;
}

QRectF PDFAppOcrPerspectiveCorners::getCropBox(PDFInteger pageIndex) const
{
    const PDFOCRDocumentState* state = getState();
    const PDFOCRRevisionEnvironment* environment = state ? state->getEnvironment().get() : nullptr;
    const PDFDocument* document = environment ? environment->getDocument() : nullptr;
    const PDFPage* page = document && pageIndex >= 0 ? document->getCatalog()->getPage(size_t(pageIndex)) : nullptr;
    return page ? page->getCropBox().normalized() : QRectF();
}

PDFOCRPartOutcome PDFAppOcrPerspectiveCorners::startCorners(PDFInteger pageIndex)
{
    PDFAppOcrWorkspace* workspace = getWorkspace();
    PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    PDFOCRDocumentState* state = getState();
    PDFAppOcrCanvasPart* canvas = m_canvas.data();
    if (!workspace || !arbiter || !state || !canvas || PDFDeferredDeletion::isRetired(this))
    {
        const PDFOCRPartOutcome refusal = PDFOCRPartOutcome::refused(PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::NoRevision, pageIndex));
        showRefusal(refusal.reason);
        return refusal;
    }

    // The guard of the page settings first: a refusal is shown, nothing starts
    const PDFOCRPartOutcome guard = PDFOCRRegionEdits(state).getPageSettingsGuard(pageIndex);
    if (!guard.isDone())
    {
        showRefusal(guard.reason);
        return guard;
    }

    // The page of the corners is shown; a view without the Original pane shows both (the corners are
    // dragged on the original)
    QPointer<PDFAppOcrPerspectiveCorners> self(this);
    if (workspace->getCurrentPage() != pageIndex)
    {
        workspace->setCurrentPage(pageIndex);
    }
    if (PDFAppOcrViewOptions* options = self ? PDFAppOcrViewOptions::get(getWorkspace()) : nullptr; options && options->getView() == PDFAppOcrPageView::Working)
    {
        options->setView(PDFAppOcrPageView::SideBySide);
    }
    if (!self || PDFDeferredDeletion::isRetired(this) || !m_canvas || m_canvas->getShownPage() != pageIndex)
    {
        return PDFOCRPartOutcome::refused(PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::NoPage, pageIndex));
    }

    m_mode->setPage(pageIndex);
    arbiter->setActiveMode(m_mode.get());
    if (!self || arbiter->getActiveMode() != m_mode.get())
    {
        return PDFOCRPartOutcome::refused(PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::NoPage, pageIndex));
    }

    // The keys of the mode go to the view (Enter, the arrows, Tab)
    if (PDFAppOcrCanvasView* view = m_canvas ? m_canvas->getCanvasView() : nullptr)
    {
        view->setFocus(Qt::OtherFocusReason);
    }
    if (self && isActive())
    {
        // After the help of the mode, which the canvas tells
        announce(PDFAppOcrPerspectiveTexts::getKeysText());
        announceCorner();
    }
    return PDFOCRPartOutcome::done();
}

void PDFAppOcrPerspectiveCorners::announce(const QString& text)
{
    if (PDFAppOcrAnnouncer* announcer = PDFAppOcrAnnouncer::get(m_canvas ? m_canvas->getCanvasView() : nullptr))
    {
        announcer->announce(text);
    }
}

void PDFAppOcrPerspectiveCorners::announceCorner()
{
    m_cornerTimer->stop();
    if (QAccessible::isActive() && !PDFDeferredDeletion::isRetired(this) && isActive())
    {
        // A shape the rule refuses is drawn red: its reason is told with the corner
        announce(m_mode->getFocusedCornerText());
        if (!m_mode->getValidation().isDone())
        {
            announce(m_mode->getValidation().reason);
        }
    }
}

void PDFAppOcrPerspectiveCorners::queueCornerAnnouncement()
{
    // Started again by every move: one announcement after the last one
    if (QAccessible::isActive() && !PDFDeferredDeletion::isRetired(this))
    {
        m_cornerTimer->start();
    }
}

void PDFAppOcrPerspectiveCorners::cancelCornerAnnouncement()
{
    m_cornerTimer->stop();
}

void PDFAppOcrPerspectiveCorners::endCorners()
{
    if (isActive())
    {
        // The last call: the arbiter tells the GUI (the status) that the mode ended
        getArbiter()->setActiveMode(nullptr);
    }
}

PDFOCRPartOutcome PDFAppOcrPerspectiveCorners::writeCorners(PDFInteger pageIndex, const PDFOCRQuad& corners)
{
    PDFOCRDocumentState* state = getState();
    if (!state)
    {
        return PDFOCRPartOutcome::refused(PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::NoRevision, pageIndex));
    }

    // ONE write of the contract (the guard and the rule again); the session emits
    QPointer<PDFAppOcrPerspectiveCorners> self(this);
    const PDFOCRPartOutcome outcome = PDFOCRRegionEdits(state).setPerspective(pageIndex, corners);
    if (self && !outcome.isDone())
    {
        showRefusal(outcome.reason);
    }
    return outcome;
}

void PDFAppOcrPerspectiveCorners::showRefusal(const QString& reason)
{
    // The host of the tool tells its transient message to a screen reader too
    m_lastMessage = reason;
    PDFAppOcrPerspectiveHelper::showMessage(getWorkspace(), reason);
}

void PDFAppOcrPerspectiveCorners::retire()
{
    // Nothing of this part is asked any more: an active mode of this part ends (its drag is dropped,
    // nothing is written); nothing is emitted
    PDFAppOcrCanvasArbiter* arbiter = m_arbiter.data();
    if (arbiter && m_mode && arbiter->getActiveMode() == m_mode.get())
    {
        arbiter->removeMode(m_mode.get());
        m_mode->deactivate();
    }
}

bool PDFAppOcrPerspectiveCorners::eventFilter(QObject* watched, QEvent* event)
{
    // Tab / Shift+Tab of the view go from handle to handle while the mode is active
    const PDFAppOcrCanvasPart* canvas = m_canvas.data();
    if (event->type() == QEvent::KeyPress && canvas && watched == canvas->getCanvasView() && isActive() && !PDFDeferredDeletion::isRetired(this))
    {
        const QKeyEvent* keyEvent = static_cast<const QKeyEvent*>(event);
        const bool hasCommandModifier = keyEvent->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
        if (!hasCommandModifier && (keyEvent->key() == Qt::Key_Tab || keyEvent->key() == Qt::Key_Backtab))
        {
            const bool isForward = keyEvent->key() == Qt::Key_Tab && !(keyEvent->modifiers() & Qt::ShiftModifier);
            m_mode->focusNextCorner(isForward);
            announceCorner();
            return true;
        }
    }
    return BaseClass::eventFilter(watched, event);
}

void PDFAppOcrPerspectiveCorners::onCurrentPageChanged()
{
    // The mode belongs to its page: another page ends it (nothing written)
    const PDFAppOcrCanvasPart* canvas = m_canvas.data();
    if (!PDFDeferredDeletion::isRetired(this) && isActive() && (!canvas || canvas->getShownPage() != m_mode->getPageIndex()))
    {
        endCorners();
    }
}

void PDFAppOcrPerspectiveCorners::onRevisionChanged()
{
    // A new revision: the mode ends (nothing written)
    if (!PDFDeferredDeletion::isRetired(this))
    {
        endCorners();
    }
}

void PDFAppOcrPerspectiveCorners::onWorkChanged()
{
    // The page cannot be changed any more (work on it, the writing, a stop): the mode ends, the reason is told
    if (PDFDeferredDeletion::isRetired(this) || !isActive())
    {
        return;
    }

    const PDFInteger pageIndex = m_mode->getPageIndex();
    const PDFOCRPartOutcome guard = PDFOCRRegionEdits(getState()).getPageSettingsGuard(pageIndex);
    if (!guard.isDone())
    {
        QPointer<PDFAppOcrPerspectiveCorners> self(this);
        endCorners();
        if (self)
        {
            showRefusal(guard.reason);
        }
    }
}

void PDFAppOcrPerspectiveCorners::onImageReady()
{
    // The loupe shows the pixels of the new image
    if (!PDFDeferredDeletion::isRetired(this) && isActive())
    {
        if (PDFAppOcrCanvasView* view = m_canvas ? m_canvas->getCanvasView() : nullptr)
        {
            view->update();
        }
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrPerspectiveTool
// -------------------------------------------------------------------------

PDFAppOcrPerspectiveTool::PDFAppOcrPerspectiveTool(PDFAppOcrWorkspace* workspace) :
    BaseClass(workspace),
    m_workspace(workspace)
{
    setObjectName(QString::fromLatin1(OBJECT_NAME));
}

PDFAppOcrPerspectiveTool::~PDFAppOcrPerspectiveTool()
{

}

PDFAppOcrPerspectiveTool* PDFAppOcrPerspectiveTool::get(PDFAppOcrWorkspace* workspace)
{
    if (!workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(workspace))
    {
        return nullptr;
    }

    PDFAppOcrPerspectiveTool* tool = workspace->findChild<PDFAppOcrPerspectiveTool*>(QString::fromLatin1(OBJECT_NAME), Qt::FindDirectChildrenOnly);
    return tool ? tool : new PDFAppOcrPerspectiveTool(workspace);
}

PDFAppOcrPerspectiveCorners* PDFAppOcrPerspectiveTool::getCorners() const
{
    PDFAppOcrPerspectiveCorners* corners = m_corners.data();
    return corners && !PDFDeferredDeletion::isRetired(corners) ? corners : nullptr;
}

void PDFAppOcrPerspectiveTool::setCorners(PDFAppOcrPerspectiveCorners* corners)
{
    if (m_corners != corners)
    {
        m_corners = corners;
        Q_EMIT changed();
    }
}

PDFOCRPerspectiveCopy PDFAppOcrPerspectiveTool::copyToCheckedPages(PDFInteger pageIndex)
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    QPointer<PDFOCRDocumentState> state = workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
    PDFOCRPerspectiveCopy copy;
    if (!state || PDFDeferredDeletion::isRetired(this))
    {
        copy.outcome = PDFOCRPartOutcome::refused(PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::NoRevision, pageIndex));
        return copy;
    }

    // ONE call over the checked pages (linear in them); each page written emits
    QPointer<PDFAppOcrPerspectiveTool> self(this);
    copy = PDFOCRRegionEdits(state.data()).copyPerspectiveToCheckedPages(pageIndex);
    if (!self || !state)
    {
        return copy;
    }

    m_copyPage = pageIndex;
    m_copyRevision = state->getRevision();
    m_copy = copy;
    Q_EMIT changed();
    return copy;
}

QString PDFAppOcrPerspectiveTool::getCopyText(PDFInteger pageIndex) const
{
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRDocumentState* state = workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
    if (!state || pageIndex < 0 || pageIndex != m_copyPage || !state->isCurrentRevision(m_copyRevision))
    {
        return QString();
    }
    return PDFAppOcrPerspectiveTexts::getCopyText(m_copy);
}

void PDFAppOcrPerspectiveTool::setExpanded(bool isExpanded)
{
    if (m_isExpanded != isExpanded)
    {
        m_isExpanded = isExpanded;
        Q_EMIT changed();
    }
}

bool PDFAppOcrPerspectiveTool::isShowCorrectedImage() const
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFAppOcrViewOptions* options = workspace && !workspace->isShutDown() ? PDFAppOcrViewOptions::get(workspace) : nullptr;
    return options && options->getView() == PDFAppOcrPageView::Working;
}

void PDFAppOcrPerspectiveTool::setShowCorrectedImage(bool isShown)
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    QPointer<PDFAppOcrViewOptions> options = workspace && !workspace->isShutDown() ? PDFAppOcrViewOptions::get(workspace) : nullptr;
    if (!options || PDFDeferredDeletion::isRetired(this) || isShown == (options->getView() == PDFAppOcrPageView::Working))
    {
        return;
    }

    if (isShown)
    {
        // The mode needs the Original pane: it ends first (nothing written)
        QPointer<PDFAppOcrPerspectiveTool> self(this);
        if (PDFAppOcrPerspectiveCorners* corners = getCorners())
        {
            corners->endCorners();
        }
        if (!self || !options)
        {
            return;
        }

        // The view before is remembered while nothing else changes the view (R12b-11: a change by hand or by Set
        // Corners forgets it); the last call: the canvas follows the options
        m_viewBeforeCorrected = options->getView();
        PDFDeferredDeletion::connect(options.data(), &PDFAppOcrViewOptions::changed, this, &PDFAppOcrPerspectiveTool::onViewOptionsChanged, Qt::UniqueConnection);
        m_isSettingView = true;
        options->setView(PDFAppOcrPageView::Working);
        if (self)
        {
            m_isSettingView = false;
        }
        return;
    }

    // The view before (Side by side when it is not known); the last call
    const PDFAppOcrPageView view = m_viewBeforeCorrected.value_or(PDFAppOcrPageView::SideBySide);
    m_viewBeforeCorrected.reset();
    QPointer<PDFAppOcrPerspectiveTool> self(this);
    m_isSettingView = true;
    options->setView(view);
    if (self)
    {
        m_isSettingView = false;
    }
}

void PDFAppOcrPerspectiveTool::onViewOptionsChanged()
{
    // A change of the view the box did not make: the remembered view is forgotten
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFAppOcrViewOptions* options = workspace && !workspace->isShutDown() ? PDFAppOcrViewOptions::get(workspace) : nullptr;
    if (!m_isSettingView && m_viewBeforeCorrected && (!options || options->getView() != PDFAppOcrPageView::Working))
    {
        m_viewBeforeCorrected.reset();
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrPerspectiveBlock
// -------------------------------------------------------------------------

PDFAppOcrPerspectiveBlock::PDFAppOcrPerspectiveBlock(PDFAppOcrWorkspace* workspace, QWidget* parent) :
    BaseClass(parent),
    m_workspace(workspace),
    m_tool(PDFAppOcrPerspectiveTool::get(workspace))
{
    setObjectName(QStringLiteral("ocrPerspectiveBlock"));

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    // The header with its chevron and its hint (frames 29 collapsed, 31 expanded)
    m_expandButton = new QToolButton(this);
    m_expandButton->setObjectName(QStringLiteral("ocrPerspectiveExpand"));
    m_expandButton->setText(PDFAppOcrPerspectiveTexts::getSectionTitle());
    m_expandButton->setAccessibleName(PDFAppOcrPerspectiveTexts::getSectionTitle());
    m_expandButton->setCheckable(true);
    m_expandButton->setAutoRaise(true);
    m_expandButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_expandButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("chevron-right")));
    layout->addWidget(m_expandButton, 0, Qt::AlignLeading);

    m_hint = new PDFLabel(PDFAppOcrPerspectiveTexts::getCollapsedHint(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, this);
    m_hint->setObjectName(QStringLiteral("ocrPerspectiveHint"));
    m_hint->setWordWrap(true);
    layout->addWidget(m_hint);

    PDFAppToolCard* card = new PDFAppToolCard(this);
    card->setObjectName(QStringLiteral("ocrPerspectiveContent"));
    card->setFieldSpacing();
    m_content = card;
    QVBoxLayout* cardLayout = card->getBodyLayout();

    m_correct = new QCheckBox(PDFAppOcrPerspectiveTexts::getCorrectText(), card);
    m_correct->setObjectName(QStringLiteral("ocrPerspectiveCorrect"));
    cardLayout->addWidget(m_correct);

    QWidget* buttons = new QWidget(card);
    QHBoxLayout* buttonsLayout = new QHBoxLayout(buttons);
    buttonsLayout->setContentsMargins(0, 0, 0, 0);
    buttonsLayout->setSpacing(8);
    m_setCorners = new QPushButton(PDFThemeIcons::getIcon(QStringLiteral("perspective")), PDFAppOcrPerspectiveTexts::getSetCornersText(), buttons);
    m_setCorners->setObjectName(QStringLiteral("ocrPerspectiveSetCorners"));
    m_resetCorners = new QPushButton(PDFAppOcrPerspectiveTexts::getResetCornersText(), buttons);
    m_resetCorners->setObjectName(QStringLiteral("ocrPerspectiveResetCorners"));
    buttonsLayout->addWidget(m_setCorners, 1);
    buttonsLayout->addWidget(m_resetCorners, 1);
    cardLayout->addWidget(buttons);

    m_apply = new QPushButton(PDFThemeIcons::getIcon(QStringLiteral("files")), PDFAppOcrPerspectiveTexts::getApplyToCheckedText(), card);
    m_apply->setObjectName(QStringLiteral("ocrPerspectiveApply"));
    cardLayout->addWidget(m_apply);

    m_result = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, card);
    m_result->setObjectName(QStringLiteral("ocrPerspectiveResult"));
    m_result->setTextFormat(Qt::PlainText);
    m_result->setWordWrap(true);
    cardLayout->addWidget(m_result);

    m_showCorrected = new QCheckBox(PDFAppOcrPerspectiveTexts::getShowCorrectedText(), card);
    m_showCorrected->setObjectName(QStringLiteral("ocrPerspectiveShowCorrected"));
    cardLayout->addWidget(m_showCorrected);
    layout->addWidget(card);

    // The controls are children: plain connections
    connect(m_expandButton.data(), &QToolButton::toggled, this, &PDFAppOcrPerspectiveBlock::onExpandToggled);
    connect(m_correct.data(), &QCheckBox::clicked, this, &PDFAppOcrPerspectiveBlock::onCorrectClicked);
    connect(m_setCorners.data(), &QPushButton::clicked, this, &PDFAppOcrPerspectiveBlock::onSetCornersClicked);
    connect(m_resetCorners.data(), &QPushButton::clicked, this, &PDFAppOcrPerspectiveBlock::onResetCornersClicked);
    connect(m_apply.data(), &QPushButton::clicked, this, &PDFAppOcrPerspectiveBlock::onApplyClicked);
    connect(m_showCorrected.data(), &QCheckBox::clicked, this, &PDFAppOcrPerspectiveBlock::onShowCorrectedClicked);

    // The workspace, the state, the session, the arbiter, the options and the tool are outside of the subtree
    if (workspace && !workspace->isShutDown())
    {
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::changed, this, &PDFAppOcrPerspectiveBlock::onChanged);
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::currentPageChanged, this, &PDFAppOcrPerspectiveBlock::onChanged);
        if (PDFOCRDocumentState* state = workspace->getState())
        {
            PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFAppOcrPerspectiveBlock::onChanged);
            PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::phaseChanged, this, &PDFAppOcrPerspectiveBlock::onChanged);
            PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pagesInWorkChanged, this, &PDFAppOcrPerspectiveBlock::onChanged);
            PDFDeferredDeletion::connect(state->getSession(), &PDFOCRSession::pageChanged, this, &PDFAppOcrPerspectiveBlock::onSessionPageChanged);
            PDFDeferredDeletion::connect(state->getSession(), &PDFOCRSession::pagesChanged, this, &PDFAppOcrPerspectiveBlock::onChanged);
        }
        if (PDFAppOcrCanvasArbiter* arbiter = workspace->getArbiter())
        {
            PDFDeferredDeletion::connect(arbiter, &PDFAppOcrCanvasArbiter::activeModeChanged, this, &PDFAppOcrPerspectiveBlock::onChanged);
        }
        if (PDFAppOcrViewOptions* options = PDFAppOcrViewOptions::get(workspace))
        {
            PDFDeferredDeletion::connect(options, &PDFAppOcrViewOptions::changed, this, &PDFAppOcrPerspectiveBlock::onChanged);
        }
    }
    if (PDFAppOcrPerspectiveTool* tool = m_tool.data())
    {
        PDFDeferredDeletion::connect(tool, &PDFAppOcrPerspectiveTool::changed, this, &PDFAppOcrPerspectiveBlock::onChanged);
    }

    // The expanded state of the tool (a panel built again keeps it)
    {
        const QSignalBlocker blocker(m_expandButton.data());
        m_expandButton->setChecked(m_tool && m_tool->isExpanded());
    }
    onExpandToggled(m_expandButton->isChecked());
}

PDFAppOcrPerspectiveBlock::~PDFAppOcrPerspectiveBlock()
{

}

PDFOCRDocumentState* PDFAppOcrPerspectiveBlock::getState() const
{
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    return workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
}

PDFInteger PDFAppOcrPerspectiveBlock::getCurrentPage() const
{
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    return workspace && !workspace->isShutDown() ? workspace->getCurrentPage() : -1;
}

void PDFAppOcrPerspectiveBlock::setAvailable(QWidget* control, bool isAvailable, const QString& toolTip, const QString& reason)
{
    if (!control)
    {
        return;
    }

    // A refusal is never silent: the reason is the tooltip and the accessible description
    control->setEnabled(isAvailable);
    control->setToolTip(isAvailable ? toolTip : reason);
    control->setAccessibleDescription(isAvailable ? QString() : reason);
}

void PDFAppOcrPerspectiveBlock::updateControls()
{
    // One page is read: the current one
    PDFOCRDocumentState* state = getState();
    const PDFInteger pageIndex = getCurrentPage();
    const PDFOCRRegionEdits edits(state);
    const PDFOCRPartOutcome guard = edits.getPageSettingsGuard(pageIndex);
    const bool hasCorners = edits.getPerspective(pageIndex).has_value();
    const PDFAppOcrPerspectiveTool* tool = m_tool.data();
    const PDFAppOcrPerspectiveCorners* corners = tool ? tool->getCorners() : nullptr;
    const bool isModeActive = corners && corners->isActive(pageIndex);
    const bool isEditable = guard.isDone();
    const QString noCorners = PDFOCRRegionEdits::getNoPerspectiveText();

    if (m_correct)
    {
        m_correct->setChecked(hasCorners || isModeActive);
        setAvailable(m_correct, isEditable, QString(), guard.reason);
    }
    setAvailable(m_setCorners, isEditable && corners, PDFAppOcrPerspectiveTexts::getSetCornersToolTip(), !isEditable ? guard.reason : PDFAppOcrPerspectiveTexts::getNoCanvasText());
    setAvailable(m_resetCorners, isEditable && (hasCorners || isModeActive), PDFAppOcrPerspectiveTexts::getResetCornersToolTip(), !isEditable ? guard.reason : noCorners);
    setAvailable(m_apply, isEditable && hasCorners, PDFAppOcrPerspectiveTexts::getApplyToCheckedToolTip(), !isEditable ? guard.reason : noCorners);
    if (m_showCorrected)
    {
        // Checked only while the page has corners and the view is Working (R12b-11)
        m_showCorrected->setChecked(hasCorners && tool && tool->isShowCorrectedImage());
        setAvailable(m_showCorrected, isEditable && hasCorners, QString(), !isEditable ? guard.reason : noCorners);
    }
    if (m_result)
    {
        // Frame 31: the sentence of the last copy of this page, then the fixed sentence about deskew
        const QString copyText = tool ? tool->getCopyText(pageIndex) : QString();
        m_result->setText(copyText.isEmpty() ? PDFAppOcrPerspectiveTexts::getDeskewText() : copyText + QLatin1Char(' ') + PDFAppOcrPerspectiveTexts::getDeskewText());
    }
}

void PDFAppOcrPerspectiveBlock::onExpandToggled(bool isExpanded)
{
    if (m_expandButton)
    {
        m_expandButton->setIcon(PDFThemeIcons::getIcon(isExpanded ? QStringLiteral("chevron-down") : QStringLiteral("chevron-right")));
    }
    if (m_hint)
    {
        m_hint->setText(isExpanded ? PDFAppOcrPerspectiveTexts::getExpandedHint() : PDFAppOcrPerspectiveTexts::getCollapsedHint());
    }
    if (m_content)
    {
        PDFAppOcrFeatures::apply(m_content, PDFAppOcrFeature::ImageSection, isExpanded);
    }
    updateControls();

    // The last call: the tool emits changed (this block follows it)
    if (PDFAppOcrPerspectiveTool* tool = m_tool.data())
    {
        tool->setExpanded(isExpanded);
    }
}

void PDFAppOcrPerspectiveBlock::onCorrectClicked(bool isChecked)
{
    PDFOCRDocumentState* state = getState();
    const PDFInteger pageIndex = getCurrentPage();
    PDFAppOcrPerspectiveCorners* corners = m_tool ? m_tool->getCorners() : nullptr;
    QPointer<PDFAppOcrPerspectiveBlock> self(this);
    if (isChecked)
    {
        // On without corners: the corners are set on the canvas
        if (!PDFOCRRegionEdits(state).getPerspective(pageIndex))
        {
            if (corners)
            {
                corners->startCorners(pageIndex);
            }
            else
            {
                PDFAppOcrPerspectiveHelper::showMessage(m_workspace.data(), PDFAppOcrPerspectiveTexts::getNoCanvasText());
            }
        }
    }
    else
    {
        // Off: the mode ends, the page has no correction
        if (corners && corners->isActive(pageIndex))
        {
            corners->endCorners();
        }
        state = self ? getState() : nullptr;
        if (state)
        {
            const PDFOCRPartOutcome outcome = PDFOCRRegionEdits(state).clearPerspective(pageIndex);
            if (self && !outcome.isDone())
            {
                PDFAppOcrPerspectiveHelper::showMessage(m_workspace.data(), outcome.reason);
            }
        }
    }

    // The check box shows the state again (a refusal leaves it as it was)
    if (self)
    {
        updateControls();
    }
}

void PDFAppOcrPerspectiveBlock::onSetCornersClicked()
{
    PDFAppOcrPerspectiveCorners* corners = m_tool ? m_tool->getCorners() : nullptr;
    if (corners)
    {
        // The last call
        corners->startCorners(getCurrentPage());
    }
}

void PDFAppOcrPerspectiveBlock::onResetCornersClicked()
{
    const PDFInteger pageIndex = getCurrentPage();
    PDFAppOcrPerspectiveCorners* corners = m_tool ? m_tool->getCorners() : nullptr;
    if (corners && corners->isActive(pageIndex))
    {
        // In the mode: the corners of the whole page, written by Enter
        corners->getMode()->resetToPage();
        return;
    }

    // Else the page has no correction (the last call)
    QPointer<PDFAppOcrPerspectiveBlock> self(this);
    PDFOCRDocumentState* state = getState();
    const PDFOCRPartOutcome outcome = state ? PDFOCRRegionEdits(state).clearPerspective(pageIndex) : PDFOCRPartOutcome::done();
    if (self && !outcome.isDone())
    {
        PDFAppOcrPerspectiveHelper::showMessage(m_workspace.data(), outcome.reason);
    }
}

void PDFAppOcrPerspectiveBlock::onApplyClicked()
{
    // ONE call over the checked pages; its counts come back by changed() of the tool (the sentence)
    if (PDFAppOcrPerspectiveTool* tool = m_tool.data())
    {
        tool->copyToCheckedPages(getCurrentPage());
    }
}

void PDFAppOcrPerspectiveBlock::onShowCorrectedClicked(bool isChecked)
{
    QPointer<PDFAppOcrPerspectiveBlock> self(this);
    if (PDFAppOcrPerspectiveTool* tool = m_tool.data())
    {
        tool->setShowCorrectedImage(isChecked);
    }
    if (self)
    {
        updateControls();
    }
}

void PDFAppOcrPerspectiveBlock::onChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        updateControls();
    }
}

void PDFAppOcrPerspectiveBlock::onSessionPageChanged(qint64 pageIndex)
{
    // Only the current page is shown (a copy to 2 000 pages updates once per page, each O(1))
    if (!PDFDeferredDeletion::isRetired(this) && pageIndex == getCurrentPage())
    {
        updateControls();
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrPerspectiveSection, PDFAppOcrPerspectiveContribution
// -------------------------------------------------------------------------

PDFAppOcrPerspectiveSection::~PDFAppOcrPerspectiveSection() = default;

QWidget* PDFAppOcrPerspectiveSection::createBlock(PDFAppOcrWorkspace* workspace, QWidget* parent) const
{
    return new PDFAppOcrPerspectiveBlock(workspace, parent);
}

PDFAppOcrPerspectiveContribution::~PDFAppOcrPerspectiveContribution() = default;

void PDFAppOcrPerspectiveContribution::attach(const PDFAppOcrToolParts& parts) const
{
    // A corners part for the canvas of the tool (none while the canvas of the tool is not built)
    PDFAppOcrCanvasPart* canvas = qobject_cast<PDFAppOcrCanvasPart*>(parts.canvas);
    if (canvas && parts.workspace && !parts.workspace->isShutDown() && !canvas->findChild<PDFAppOcrPerspectiveCorners*>(QString(), Qt::FindDirectChildrenOnly))
    {
        new PDFAppOcrPerspectiveCorners(canvas, parts.workspace);
    }
}

}   // namespace pdf

#include "moc_pdfappocrperspective.cpp"
