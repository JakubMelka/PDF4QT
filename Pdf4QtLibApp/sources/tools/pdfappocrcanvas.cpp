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

#include "pdfappocrcanvas.h"
#include "pdfappocraccessiblewords.h"
#include "pdfapplocale.h"
#include "pdfappocrannouncer.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrkeys.h"
#include "pdfappocrpagedelegate.h"
#include "pdfappocrregions.h"
#include "pdfappocrskewhint.h"
#include "pdfappocrwordmarks.h"
#include "pdfappocrwords.h"
#include "pdfappocrworkspace.h"
#include "pdfdocument.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrenvironment.h"
#include "pdfocrpagepass.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrreviewcursor.h"
#include "pdfocrreviewedits.h"
#include "pdfocrsession.h"
#include "pdfpage.h"
#include "pdfpainterutils.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"
#include "pdfthemefonts.h"
#include "pdftooltip.h"

#include <QContextMenuEvent>
#include <QFontMetricsF>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <utility>

namespace pdf
{

PDFAppOcrCanvasHitProvider::~PDFAppOcrCanvasHitProvider() = default;

PDFAppOcrCanvasHit PDFAppOcrCanvasHitProvider::hitTestNear(PDFInteger pageIndex, const QPointF& pagePoint, qreal tolerance) const
{
    Q_UNUSED(tolerance);
    return hitTest(pageIndex, pagePoint);
}

void PDFAppOcrCanvasHitProvider::pointerPressed(const PDFAppOcrCanvasHit& hit)
{
    Q_UNUSED(hit);
}

bool PDFAppOcrCanvasHitProvider::pressObject(const PDFAppOcrCanvasHit& hit, const PDFAppOcrCanvasPointer& pointer)
{
    Q_UNUSED(hit);
    Q_UNUSED(pointer);
    return false;
}

void PDFAppOcrCanvasHitProvider::moveObject(const PDFAppOcrCanvasPointer& pointer)
{
    Q_UNUSED(pointer);
}

void PDFAppOcrCanvasHitProvider::releaseObject(const PDFAppOcrCanvasPointer& pointer)
{
    Q_UNUSED(pointer);
}

void PDFAppOcrCanvasHitProvider::cancelPointer()
{

}

bool PDFAppOcrCanvasHitProvider::keyPress(QKeyEvent* event)
{
    Q_UNUSED(event);
    return false;
}

bool PDFAppOcrCanvasHitProvider::isKeyWanted(const QKeyEvent* event) const
{
    Q_UNUSED(event);
    return false;
}

PDFAppOcrCanvasMode::~PDFAppOcrCanvasMode() = default;

QString PDFAppOcrCanvasMode::getHelpText() const
{
    return QString();
}

bool PDFAppOcrCanvasMode::mousePress(const PDFAppOcrCanvasPointer& pointer)
{
    Q_UNUSED(pointer);
    return false;
}

bool PDFAppOcrCanvasMode::mouseMove(const PDFAppOcrCanvasPointer& pointer)
{
    Q_UNUSED(pointer);
    return false;
}

bool PDFAppOcrCanvasMode::mouseRelease(const PDFAppOcrCanvasPointer& pointer)
{
    Q_UNUSED(pointer);
    return false;
}

void PDFAppOcrCanvasMode::cancelPointer()
{

}

bool PDFAppOcrCanvasMode::keyPress(QKeyEvent* event)
{
    Q_UNUSED(event);
    return false;
}

bool PDFAppOcrCanvasMode::isKeyWanted(const QKeyEvent* event) const
{
    Q_UNUSED(event);
    return false;
}

void PDFAppOcrCanvasMode::paint(QPainter* painter, PDFInteger pageIndex, const QTransform& pageToView) const
{
    Q_UNUSED(painter);
    Q_UNUSED(pageIndex);
    Q_UNUSED(pageToView);
}

Qt::CursorShape PDFAppOcrCanvasMode::getCursorShape() const
{
    return Qt::ArrowCursor;
}

PDFAppOcrAccessibleSource::~PDFAppOcrAccessibleSource() = default;

/// The fixed rules of the arbiter
class PDFAppOcrCanvasArbiterHelper
{
public:
    PDFAppOcrCanvasArbiterHelper() = delete;

    /// THE hit order of the canvas: a handle, then a word, then a region (then the page)
    static std::array<PDFAppOcrHitKind, 3> getHitOrder() { return { PDFAppOcrHitKind::Handle, PDFAppOcrHitKind::Word, PDFAppOcrHitKind::Region }; }

    /// The provider is still registered (bounded by the kinds)
    static bool contains(const std::map<PDFAppOcrHitKind, PDFAppOcrCanvasHitProvider*>& providers, const PDFAppOcrCanvasHitProvider* provider)
    {
        for (const auto& [kind, registered] : providers)
        {
            if (registered == provider)
            {
                return true;
            }
        }
        return false;
    }
};

// -------------------------------------------------------------------------
// PDFAppOcrCanvasArbiter
// -------------------------------------------------------------------------

PDFAppOcrCanvasArbiter::PDFAppOcrCanvasArbiter(QObject* parent) :
    QObject(parent)
{

}

PDFAppOcrCanvasArbiter::~PDFAppOcrCanvasArbiter()
{
    // The modes and the providers may be gone already: nothing of them is called (the rule of the
    // two sides; they find the arbiter gone by their QPointer)
    m_activeMode = nullptr;
    m_grabMode = nullptr;
    m_grabProvider = nullptr;
    m_hitProviders.clear();
}

bool PDFAppOcrCanvasArbiter::setActiveMode(PDFAppOcrCanvasMode* mode)
{
    if (m_activeMode == mode)
    {
        return true;
    }

    // A drag in progress belongs to the old state of the canvas: it ends without its release
    cancelPointer();

    // One active mode: the old one ends before the new one starts
    if (PDFAppOcrCanvasMode* oldMode = m_activeMode)
    {
        m_activeMode = nullptr;
        oldMode->deactivate();
    }

    m_activeMode = mode;
    if (mode)
    {
        mode->activate();
    }

    Q_EMIT activeModeChanged();
    return true;
}

void PDFAppOcrCanvasArbiter::removeMode(PDFAppOcrCanvasMode* mode)
{
    if (forgetMode(mode))
    {
        Q_EMIT activeModeChanged();
    }
}

bool PDFAppOcrCanvasArbiter::forgetMode(PDFAppOcrCanvasMode* mode)
{
    if (mode && m_grabMode == mode)
    {
        m_grabMode = nullptr;
    }

    if (!mode || m_activeMode != mode)
    {
        return false;
    }

    m_activeMode = nullptr;
    return true;
}

void PDFAppOcrCanvasArbiter::setHitProvider(PDFAppOcrHitKind kind, PDFAppOcrCanvasHitProvider* provider)
{
    if (kind == PDFAppOcrHitKind::None)
    {
        return;
    }

    // A replaced provider, which holds the grab, loses it (it is not asked any more)
    auto it = m_hitProviders.find(kind);
    if (it != m_hitProviders.end() && it->second == m_grabProvider && it->second != provider)
    {
        m_grabProvider = nullptr;
    }

    if (provider)
    {
        m_hitProviders[kind] = provider;
    }
    else
    {
        m_hitProviders.erase(kind);
    }
}

void PDFAppOcrCanvasArbiter::removeHitProvider(PDFAppOcrCanvasHitProvider* provider)
{
    if (provider && m_grabProvider == provider)
    {
        m_grabProvider = nullptr;
    }

    // Bounded by the kinds
    for (auto it = m_hitProviders.begin(); it != m_hitProviders.end();)
    {
        it = it->second == provider ? m_hitProviders.erase(it) : std::next(it);
    }
}

PDFAppOcrCanvasHitProvider* PDFAppOcrCanvasArbiter::getHitProvider(PDFAppOcrHitKind kind) const
{
    auto it = m_hitProviders.find(kind);
    return it != m_hitProviders.cend() ? it->second : nullptr;
}

PDFAppOcrCanvasHit PDFAppOcrCanvasArbiter::hitTest(PDFInteger pageIndex, const QPointF& pagePoint) const
{
    return hitTestNear(pageIndex, pagePoint, 0.0);
}

PDFAppOcrCanvasHit PDFAppOcrCanvasArbiter::hitTestNear(PDFInteger pageIndex, const QPointF& pagePoint, qreal tolerance) const
{
    // THE order of the canvas: a handle, then a word, then a region, then the page
    for (const PDFAppOcrHitKind kind : PDFAppOcrCanvasArbiterHelper::getHitOrder())
    {
        auto it = m_hitProviders.find(kind);
        if (it == m_hitProviders.end())
        {
            continue;
        }

        const PDFAppOcrCanvasHit hit = it->second->hitTestNear(pageIndex, pagePoint, tolerance);
        if (hit.kind == kind)
        {
            return hit;
        }
    }

    PDFAppOcrCanvasHit page;
    page.pageIndex = pageIndex;
    return page;
}

bool PDFAppOcrCanvasArbiter::mousePress(const PDFAppOcrCanvasPointer& pointer)
{
    // A press without the release of the last one (another button, a lost release): that drag is over
    cancelPointer();

    QPointer<PDFAppOcrCanvasArbiter> self(this);
    PDFAppOcrCanvasHit hit;
    hit.pageIndex = pointer.pageIndex;
    if (pointer.pageIndex >= 0)
    {
        hit = hitTestNear(pointer.pageIndex, pointer.pagePoint, pointer.tolerance);
    }

    // Every provider hears of the press (a copy: a provider may go meanwhile; bounded by the kinds)
    std::vector<PDFAppOcrCanvasHitProvider*> providers;
    for (const auto& [kind, provider] : m_hitProviders)
    {
        providers.push_back(provider);
    }
    for (PDFAppOcrCanvasHitProvider* provider : providers)
    {
        if (!self)
        {
            return true;
        }
        if (PDFAppOcrCanvasArbiterHelper::contains(m_hitProviders, provider))
        {
            provider->pointerPressed(hit);
        }
    }
    if (!self)
    {
        return true;
    }

    // The active mode first; the grab only while the mode is still the active one after its press
    if (PDFAppOcrCanvasMode* mode = m_activeMode)
    {
        const bool isTaken = mode->mousePress(pointer);
        if (!self)
        {
            return true;
        }
        if (isTaken)
        {
            m_grabMode = m_activeMode == mode ? mode : nullptr;
            return true;
        }
    }

    // Then the provider of the kind of the hit (still registered after its press)
    PDFAppOcrCanvasHitProvider* provider = hit.kind != PDFAppOcrHitKind::None ? getHitProvider(hit.kind) : nullptr;
    if (!provider)
    {
        return false;
    }

    const bool isTaken = provider->pressObject(hit, pointer);
    if (!self)
    {
        return true;
    }
    if (isTaken)
    {
        m_grabProvider = PDFAppOcrCanvasArbiterHelper::contains(m_hitProviders, provider) ? provider : nullptr;
    }
    return isTaken;
}

bool PDFAppOcrCanvasArbiter::mouseMove(const PDFAppOcrCanvasPointer& pointer)
{
    // A drag goes on only with the left button held (its release went elsewhere - a menu, another window): the drag
    // is over, nothing follows the pointer without a button (R11b-10)
    if (hasPointerGrab() && !pointer.buttons.testFlag(Qt::LeftButton))
    {
        QPointer<PDFAppOcrCanvasArbiter> self(this);
        cancelPointer();
        if (!self)
        {
            return true;
        }
    }

    if (PDFAppOcrCanvasMode* mode = m_grabMode)
    {
        mode->mouseMove(pointer);
        return true;
    }
    if (PDFAppOcrCanvasHitProvider* provider = m_grabProvider)
    {
        provider->moveObject(pointer);
        return true;
    }

    // No hover of the objects: only the active mode sees a move without a drag
    return m_activeMode && m_activeMode->mouseMove(pointer);
}

bool PDFAppOcrCanvasArbiter::mouseRelease(const PDFAppOcrCanvasPointer& pointer)
{
    // The grab ends before the release runs (the release may start or end a mode)
    if (PDFAppOcrCanvasMode* mode = m_grabMode)
    {
        m_grabMode = nullptr;
        mode->mouseRelease(pointer);
        return true;
    }
    if (PDFAppOcrCanvasHitProvider* provider = m_grabProvider)
    {
        m_grabProvider = nullptr;
        provider->releaseObject(pointer);
        return true;
    }
    return false;
}

bool PDFAppOcrCanvasArbiter::keyPress(QKeyEvent* event)
{
    if (!event)
    {
        return false;
    }

    QPointer<PDFAppOcrCanvasArbiter> self(this);
    if (m_activeMode && m_activeMode->keyPress(event))
    {
        return true;
    }

    // Then the providers in the hit order
    for (const PDFAppOcrHitKind kind : PDFAppOcrCanvasArbiterHelper::getHitOrder())
    {
        if (!self)
        {
            return true;
        }
        PDFAppOcrCanvasHitProvider* provider = getHitProvider(kind);
        if (provider && provider->keyPress(event))
        {
            return true;
        }
    }
    return false;
}

bool PDFAppOcrCanvasArbiter::isKeyWanted(const QKeyEvent* event) const
{
    if (!event)
    {
        return false;
    }

    if (m_activeMode && m_activeMode->isKeyWanted(event))
    {
        return true;
    }
    for (const PDFAppOcrHitKind kind : PDFAppOcrCanvasArbiterHelper::getHitOrder())
    {
        const PDFAppOcrCanvasHitProvider* provider = getHitProvider(kind);
        if (provider && provider->isKeyWanted(event))
        {
            return true;
        }
    }
    return false;
}

void PDFAppOcrCanvasArbiter::cancelPointer()
{
    // The holder of the grab is told once; the grab is free before the call
    if (PDFAppOcrCanvasMode* mode = m_grabMode)
    {
        m_grabMode = nullptr;
        mode->cancelPointer();
    }
    if (PDFAppOcrCanvasHitProvider* provider = m_grabProvider)
    {
        m_grabProvider = nullptr;
        provider->cancelPointer();
    }
}

bool PDFAppOcrCanvasArbiter::handleEscape()
{
    if (!m_activeMode)
    {
        return false;
    }

    setActiveMode(nullptr);
    return true;
}

QString PDFAppOcrCanvasArbiter::getEscapeHint() const
{
    return m_activeMode ? m_activeMode->getHint() : QString();
}

PDFAppOcrMenuPoint PDFAppOcrCanvasArbiter::getMenuPoint(const PDFAppOcrCanvasHit& hit)
{
    switch (hit.kind)
    {
        case PDFAppOcrHitKind::Region:
            return PDFAppOcrMenuPoint::Region;

        case PDFAppOcrHitKind::Word:
            return PDFAppOcrMenuPoint::More;

        case PDFAppOcrHitKind::Handle:
        case PDFAppOcrHitKind::None:
            break;
    }

    // A handle has no menu of its own: the page under it
    return PDFAppOcrMenuPoint::PageRow;
}

PDFAppOcrMenuTarget PDFAppOcrCanvasArbiter::createMenuTarget(const PDFAppOcrCanvasHit& hit)
{
    PDFAppOcrMenuTarget target;
    target.pageIndex = hit.pageIndex;
    if (hit.kind == PDFAppOcrHitKind::Word)
    {
        target.wordId = hit.id;
    }
    else if (hit.kind == PDFAppOcrHitKind::Region)
    {
        target.regionId = hit.id;
    }
    return target;
}

// -------------------------------------------------------------------------
// PDFAppOcrCanvasPart
// -------------------------------------------------------------------------

PDFAppOcrCanvasView::PDFAppOcrCanvasView(PDFAppOcrCanvasPart* part, QWidget* parent) :
    BaseClass(parent),
    m_part(part)
{
    setObjectName(QStringLiteral("ocrCanvasView"));
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
}

PDFAppOcrCanvasView::~PDFAppOcrCanvasView()
{

}

bool PDFAppOcrCanvasView::event(QEvent* event)
{
    // A key the arbiter wants (the popup at the word, a mode) comes here before a shortcut of the window takes it
    if (event->type() == QEvent::ShortcutOverride)
    {
        PDFAppOcrCanvasPart* part = m_part.data();
        if (part && part->isViewKeyWanted(static_cast<QKeyEvent*>(event)))
        {
            event->accept();
            return true;
        }
    }

    // Frame 63: the tooltip of the word under the pointer (none elsewhere: a shown one is hidden)
    if (event->type() == QEvent::ToolTip)
    {
        const QHelpEvent* helpEvent = static_cast<const QHelpEvent*>(event);
        const PDFAppOcrCanvasPart* part = m_part.data();
        const PDFAppOcrCanvasPart::WordToolTip toolTip = part ? part->getWordToolTip(helpEvent->pos()) : PDFAppOcrCanvasPart::WordToolTip();
        if (toolTip.title.isEmpty())
        {
            PDFToolTip::hideText();
            event->ignore();
        }
        else
        {
            PDFToolTip::showText(helpEvent->globalPos(), toolTip.title, QString(), toolTip.description, this);
        }
        return true;
    }
    return BaseClass::event(event);
}

void PDFAppOcrCanvasView::mousePressEvent(QMouseEvent* event)
{
    // The press may open the popup at a word, which takes the focus: the view takes it first
    setFocus(Qt::MouseFocusReason);
    if (!forwardMouse(event))
    {
        BaseClass::mousePressEvent(event);
    }
}

void PDFAppOcrCanvasView::mouseMoveEvent(QMouseEvent* event)
{
    if (!forwardMouse(event))
    {
        BaseClass::mouseMoveEvent(event);
    }
}

void PDFAppOcrCanvasView::mouseReleaseEvent(QMouseEvent* event)
{
    if (!forwardMouse(event))
    {
        BaseClass::mouseReleaseEvent(event);
    }
}

void PDFAppOcrCanvasView::mouseDoubleClickEvent(QMouseEvent* event)
{
    // A double click is a press (the second click of it hits as the first one did)
    if (!forwardMouse(event))
    {
        BaseClass::mouseDoubleClickEvent(event);
    }
}

bool PDFAppOcrCanvasView::forwardMouse(QMouseEvent* event)
{
    PDFAppOcrCanvasPart* part = m_part.data();
    if (!part)
    {
        return false;
    }

    // The arbiter runs foreign code (a mode, a provider): nothing of the view after it without a check
    QPointer<PDFAppOcrCanvasView> self(this);
    part->handleViewMouse(event);
    return !self || event->isAccepted();
}

void PDFAppOcrCanvasView::paintEvent(QPaintEvent* event)
{
    QPainter painter(this);
    if (PDFAppOcrCanvasPart* part = m_part.data())
    {
        part->paintView(&painter, event->rect());
    }
}

void PDFAppOcrCanvasView::wheelEvent(QWheelEvent* event)
{
    if (PDFAppOcrCanvasPart* part = m_part.data())
    {
        part->handleViewWheel(event);
        return;
    }
    BaseClass::wheelEvent(event);
}

void PDFAppOcrCanvasView::keyPressEvent(QKeyEvent* event)
{
    if (PDFAppOcrCanvasPart* part = m_part.data())
    {
        part->handleViewKey(event);
        if (event->isAccepted())
        {
            return;
        }
    }
    BaseClass::keyPressEvent(event);
}

void PDFAppOcrCanvasView::contextMenuEvent(QContextMenuEvent* event)
{
    event->accept();
    if (PDFAppOcrCanvasPart* part = m_part.data())
    {
        // The last call: the menu of the workspace opens
        part->openContextMenu(event->pos(), event->globalPos());
    }
}

/// The pure functions of the canvas
class PDFAppOcrCanvasHelper
{
public:
    PDFAppOcrCanvasHelper() = delete;

    /// Logical pixels per point at the zoom
    static qreal getScale(qreal zoom) { return zoom * PDFAppOcrCanvasPart::ACTUAL_DPI / 72.0; }

    /// The user unit of the page as the renderer takes it (PDFPage::getEffectiveUserUnit: within its
    /// range, else 1)
    static qreal getUserUnit(const PDFPage* page)
    {
        return page ? page->getEffectiveUserUnit() : 1.0;
    }

    /// The largest size of the view (QWidgetSize: a widget larger is clamped by Qt silently)
    static constexpr qreal MAXIMUM_VIEW_SIZE = QWIDGETSIZE_MAX;

    /// A length in pixels as an int, bounded in doubles first (no conversion of a value out of range)
    static int toPixels(qreal length)
    {
        return int(std::ceil(qBound<qreal>(0.0, length, MAXIMUM_VIEW_SIZE)));
    }

    /// Pixels of the image per unit of the page space (the scale of the transform)
    static qreal getTransformScale(const QTransform& transform)
    {
        return std::sqrt(std::abs(transform.determinant()));
    }

    /// The asked size fits the needed one: not smaller, at most twice as large; an image of its full
    /// raster cannot grow (the working image of 300 DPI is not sharper when asked larger)
    static bool isSizeFitting(const QSize& asked, const QSize& needed, bool isFullRaster)
    {
        const bool isLargeEnough = asked.width() >= needed.width() * 0.98 || asked.height() >= needed.height() * 0.98 || isFullRaster;
        const bool isNotTooLarge = asked.width() <= needed.width() * 2 || asked.height() <= needed.height() * 2;
        return isLargeEnough && isNotTooLarge;
    }

    /// A chip with a text: bg/scrim with icon/on-accent text (the caption chip of a page) or the
    /// surface with its border (the busy chip)
    static void paintChip(QPainter* painter, const QPointF& anchor, bool isCentered, const QString& text, bool isDark, Qt::LayoutDirection direction)
    {
        const QFont font = PDFThemeFonts::getFont(QFont::Medium, 12);
        const qreal textWidth = PDFStylePainter::textWidth(text, font);
        const QSizeF size(textWidth + 16.0, 24.0);
        QPointF topLeft = anchor;
        if (isCentered)
        {
            topLeft -= QPointF(size.width() * 0.5, size.height() * 0.5);
        }
        else if (direction == Qt::RightToLeft)
        {
            topLeft.rx() -= size.width();
        }

        const QRectF chip(topLeft, size);
        const PDFStylePainter::Radii radii(6);
        if (isDark)
        {
            PDFStylePainter::fill(painter, chip, radii, PDFThemeColors::BgScrim);
        }
        else
        {
            PDFStylePainter::fill(painter, chip, radii, PDFThemeColors::BgSurface);
            PDFStylePainter::strokeInside(painter, chip, radii, PDFThemeColors::BorderDefault);
        }
        PDFStylePainter::text(painter, chip, Qt::AlignCenter, text, font, PDFStylePainter::color(isDark ? PDFThemeColors::IconOnAccent : PDFThemeColors::TextPrimary));
    }

    static QFont getInfoFont() { return PDFThemeFonts::getFont(QFont::Normal, 12); }
    static constexpr qreal INFO_PADDING = 10.0;

    /// The center of the help chip of a mode above the bottom of the visible area
    static constexpr qreal HELP_CHIP_BOTTOM = 28.0;
};

PDFAppOcrCanvasPart::PDFAppOcrCanvasPart(PDFAppOcrWorkspace* workspace, QWidget* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_workspace(workspace)
{
    setObjectName(QStringLiteral("ocrCanvas"));

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // The view in a scroll area; the view paints the track itself (nothing fills the palette). The scroll bars have
    // their own strip beside the page.
    QScrollArea* scrollArea = new QScrollArea(this);
    scrollArea->setObjectName(QStringLiteral("ocrCanvasArea"));
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setWidgetResizable(false);
    scrollArea->viewport()->setAutoFillBackground(false);

    // The words for a screen reader (stage O3 B6): the factory of the interface of the view before the view exists,
    // the holder of the interfaces of the words a child of the view (none outlives it)
    PDFAppOcrAccessibleWords::installFactory();
    PDFAppOcrCanvasView* view = new PDFAppOcrCanvasView(this, scrollArea);
    m_accessibleWords = new PDFAppOcrAccessibleWords(this, view);
    scrollArea->setWidget(view);
    scrollArea->viewport()->installEventFilter(this);
    layout->addWidget(scrollArea);
    m_scrollArea = scrollArea;
    m_view = view;
    setFocusProxy(view);

    // One stop of Tab: the view; a press beside the page gives the focus to it as well
    scrollArea->setFocusProxy(view);

    PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr;
    m_state = state;
    for (const ImageKind kind : { ImageKind::Original, ImageKind::Working })
    {
        PDFOCRCanvasImages* images = new PDFOCRCanvasImages(state, this);
        connect(images, &PDFOCRCanvasImages::imageReady, this, &PDFAppOcrCanvasPart::onImageReady);
        m_images[kind] = images;
    }

    // The workspace, the state, its session and the options are outside of the subtree of the part
    if (workspace)
    {
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::currentPageChanged, this, &PDFAppOcrCanvasPart::onCurrentPageChanged);
        m_options = PDFAppOcrViewOptions::get(workspace);
        if (PDFAppOcrViewOptions* options = m_options.data())
        {
            PDFDeferredDeletion::connect(options, &PDFAppOcrViewOptions::changed, this, &PDFAppOcrCanvasPart::onOptionsChanged);
        }
    }
    if (state)
    {
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFAppOcrCanvasPart::onRevisionChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pageChanged, this, &PDFAppOcrCanvasPart::onStatePageChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pagesChanged, this, &PDFAppOcrCanvasPart::onStatePagesChanged);
        PDFDeferredDeletion::connect(state->getSession(), &PDFOCRSession::configurationChanged, this, &PDFAppOcrCanvasPart::onConfigurationChanged);
    }
    if (PDFOCRPagePass* pagePass = workspace ? workspace->getPagePass() : nullptr)
    {
        // The facts of the pass (the skew of a page: the info bar of frame 117) - outside of the subtree too
        PDFDeferredDeletion::connect(pagePass, &PDFOCRPagePass::pageReady, this, &PDFAppOcrCanvasPart::onStatePageChanged);
    }
    if (workspace)
    {
        // The review (stage O3): the current word of the cursor and the active mode of the arbiter
        m_cursor = workspace->getReviewCursor();
        if (PDFOCRReviewCursor* cursor = m_cursor.data())
        {
            PDFDeferredDeletion::connect(cursor, &PDFOCRReviewCursor::currentWordChanged, this, &PDFAppOcrCanvasPart::onCurrentWordChanged);
        }
        if (PDFAppOcrCanvasArbiter* arbiter = workspace->getArbiter())
        {
            PDFDeferredDeletion::connect(arbiter, &PDFAppOcrCanvasArbiter::activeModeChanged, this, &PDFAppOcrCanvasPart::onActiveModeChanged);
        }
    }

    // The help chip of a mode lies at the bottom of the visible area: a scroll draws it again
    connect(scrollArea->horizontalScrollBar(), &QScrollBar::valueChanged, this, &PDFAppOcrCanvasPart::onScrolled);
    connect(scrollArea->verticalScrollBar(), &QScrollBar::valueChanged, this, &PDFAppOcrCanvasPart::onScrolled);

    updateLayout();
    updateAccessibility();
}

PDFAppOcrCanvasPart::~PDFAppOcrCanvasPart()
{

}

PDFAppOcrAccessibleWords* PDFAppOcrCanvasPart::getAccessibleWords() const
{
    return m_accessibleWords.data();
}

int PDFAppOcrCanvasPart::getWordId(int index) const
{
    const PDFOCRPageResult* result = getShownResult();
    const std::vector<WordPlace>& places = getWordPlaces();
    if (!result || index < 0 || index >= int(places.size()))
    {
        return 0;
    }

    const WordPlace& place = places[size_t(index)];
    if (size_t(place.block) >= result->blocks.size() || size_t(place.line) >= result->blocks[place.block].lines.size() ||
        size_t(place.word) >= result->blocks[place.block].lines[place.line].words.size())
    {
        return 0;
    }
    return result->blocks[place.block].lines[place.line].words[place.word].id;
}

void PDFAppOcrCanvasPart::registerPart()
{
    // Stage O2: the page on the canvas with its images, and the View menu with the caption chip
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::CanvasImages, true);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ViewMenu, true);
    PDFAppOcrContributions::addToolbar(std::make_shared<PDFAppOcrViewMenuContribution>());
}

PDFInteger PDFAppOcrCanvasPart::getShownPage() const
{
    const PDFOCRDocumentState* state = m_state.data();
    const PDFInteger page = m_workspace ? m_workspace->getCurrentPage() : -1;
    if (!state || !state->getEnvironment() || page < 0 || page >= state->getPageCount())
    {
        return -1;
    }
    return page;
}

PDFAppOcrPageView PDFAppOcrCanvasPart::getView() const
{
    return m_options ? m_options->getView() : PDFAppOcrPageView::Original;
}

std::vector<PDFAppOcrCanvasPart::ImageKind> PDFAppOcrCanvasPart::getShownKinds() const
{
    switch (getView())
    {
        case PDFAppOcrPageView::Original:
            return { ImageKind::Original };
        case PDFAppOcrPageView::Working:
            return { ImageKind::Working };
        case PDFAppOcrPageView::SideBySide:
            return { ImageKind::Original, ImageKind::Working };
    }
    return { ImageKind::Original };
}

void PDFAppOcrCanvasPart::setZoom(qreal zoom)
{
    applyZoom(zoom, false, std::nullopt);
}

void PDFAppOcrCanvasPart::zoomIn()
{
    zoomBy(ZOOM_STEP, std::nullopt);
}

void PDFAppOcrCanvasPart::zoomOut()
{
    zoomBy(1.0 / ZOOM_STEP, std::nullopt);
}

void PDFAppOcrCanvasPart::fitPage()
{
    applyZoom(m_zoom, true, std::nullopt);
}

void PDFAppOcrCanvasPart::zoomActualSize()
{
    applyZoom(1.0, false, std::nullopt);
}

QString PDFAppOcrCanvasPart::getZoomText() const
{
    return tr("%1 %").arg(PDFAppLocale::formatNumber(qRound(m_zoom * 100.0)));
}

bool PDFAppOcrCanvasPart::isBusy() const
{
    const PDFInteger page = getShownPage();
    for (const ImageKind kind : getShownKinds())
    {
        const PDFOCRCanvasImages* images = getImages(kind);
        const std::optional<PDFOCRCanvasImageRequest>& pending = images ? images->getPendingRequest() : std::nullopt;
        if (pending && pending->pageIndex == page)
        {
            return true;
        }
    }
    return false;
}

PDFOCRCanvasImages* PDFAppOcrCanvasPart::getImages(ImageKind kind) const
{
    auto it = m_images.find(kind);
    return it != m_images.cend() ? it->second : nullptr;
}

const PDFOCRCanvasImage* PDFAppOcrCanvasPart::getShownImage(ImageKind kind) const
{
    const PDFOCRCanvasImages* images = getImages(kind);
    const PDFOCRDocumentState* state = m_state.data();
    const PDFInteger page = getShownPage();
    if (!images || !state || page < 0)
    {
        return nullptr;
    }

    const PDFOCRCanvasImage& image = images->getImage();
    if (!image.outcome.isDone() || image.image.isNull() || image.request.pageIndex != page || image.request.kind != kind || !state->isCurrentRevision(image.revision))
    {
        return nullptr;
    }
    return &image;
}

QString PDFAppOcrCanvasPart::getCaptionText(ImageKind kind) const
{
    if (kind == ImageKind::Original)
    {
        return tr("Original");
    }

    const PDFOCRCanvasImage* image = getShownImage(kind);
    if (!image)
    {
        return tr("Working image");
    }

    const QString width = PDFAppLocale::formatNumber(image->fullSize.width());
    const QString height = PDFAppLocale::formatNumber(image->fullSize.height());
    switch (image->caption)
    {
        case PDFOCRCanvasImage::Caption::LastRecognition:
            // The resolution and the orientation of the recognition; its preprocessing differs from the
            // settings of now, with which the image is made: the caption says so (no frame)
            return image->isPreprocessingChanged ? tr("Working image of the last recognition, preprocessed with the current settings, %1 × %2 pixels").arg(width, height)
                                                 : tr("Working image of the last recognition, %1 × %2 pixels").arg(width, height);

        case PDFOCRCanvasImage::Caption::CurrentSettings:
        case PDFOCRCanvasImage::Caption::Original:
            break;
    }

    return image->isOrientationPending ? tr("Preview of the current settings, %1 × %2 pixels (orientation is detected during the recognition)").arg(width, height)
                                       : tr("Preview of the current settings, %1 × %2 pixels").arg(width, height);
}

QString PDFAppOcrCanvasPart::getInfoText() const
{
    const PDFOCRDocumentState* state = m_state.data();
    const PDFInteger page = getShownPage();
    if (!state || page < 0)
    {
        return QString();
    }

    const PDFOCRPageResult* result = state->getSession()->getPage(page);
    if (result && result->state == PDFOCRPageState::NoText && state->getResultMatch(page) == PDFOCRDocumentState::ResultMatch::Matching)
    {
        // Frame convert-ocr-page-no-text: only a page, which is not empty
        const PDFOCRPageAnalysis* analysis = state->getPageAnalysis(page);
        const PDFOCRPageContentClass contentClass = analysis ? analysis->contentClass : result->analysis.contentClass;
        if (contentClass != PDFOCRPageContentClass::Empty)
        {
            return tr("Page %1: no text was found, although the page is not empty. Try a different resolution, language or layout, or turn off Detect blank pages.").arg(PDFAppLocale::formatNumber(page + 1));
        }
    }

    // Frame convert-ocr-skewed: the skew the analysis found, while the working image is not straightened; the text is
    // the part of frame 117 (it names Prepare Scanned Pages while that tool exists)
    const PDFOCRPagePass* pagePass = m_workspace && !m_workspace->isShutDown() ? m_workspace->getPagePass() : nullptr;
    const std::optional<double> skewAngle = pagePass ? pagePass->getPageFacts(page).skewAngle : std::nullopt;
    if (skewAngle.has_value() && std::isfinite(*skewAngle) && std::abs(*skewAngle) >= PDFAppOcrPageTexts::MINIMUM_SKEW_DEGREES &&
        !state->getSession()->getConfiguration().preprocessing.deskew)
    {
        return PDFAppOcrSkewHint::getInfoText(page, *skewAngle);
    }
    return QString();
}

QSizeF PDFAppOcrCanvasPart::getPagePointSize(ImageKind kind) const
{
    const PDFOCRDocumentState* state = m_state.data();
    const PDFInteger pageIndex = getShownPage();
    const PDFPage* page = state && pageIndex >= 0 ? state->getEnvironment()->getDocument()->getCatalog()->getPage(size_t(pageIndex)) : nullptr;
    if (!page)
    {
        return QSizeF();
    }

    const qreal userUnit = PDFAppOcrCanvasHelper::getUserUnit(page);
    if (kind == ImageKind::Working)
    {
        // The working image may be turned (the orientation of its recognition): its own size
        if (const PDFOCRCanvasImage* image = getShownImage(kind))
        {
            const qreal scale = PDFAppOcrCanvasHelper::getTransformScale(image->pageToImage);
            if (scale > 0.0 && std::isfinite(scale))
            {
                return QSizeF(image->image.width() * userUnit / scale, image->image.height() * userUnit / scale);
            }
        }
    }

    const QSizeF size = page->getRotatedCropBox().size() * userUnit;
    return size.isValid() && !size.isEmpty() ? size : QSizeF();
}

QRectF PDFAppOcrCanvasPart::getPaneRect(ImageKind kind) const
{
    for (const Pane& pane : m_panes)
    {
        if (pane.kind == kind)
        {
            return pane.rect;
        }
    }
    return QRectF();
}

std::optional<QTransform> PDFAppOcrCanvasPart::getPageToView(ImageKind kind) const
{
    const QRectF rect = getPaneRect(kind);
    if (rect.isEmpty())
    {
        return std::nullopt;
    }

    if (const PDFOCRCanvasImage* image = getShownImage(kind))
    {
        return image->pageToImage * QTransform::fromScale(rect.width() / image->image.width(), rect.height() / image->image.height()) * QTransform::fromTranslate(rect.left(), rect.top());
    }

    if (kind != ImageKind::Original)
    {
        return std::nullopt;
    }

    // The original page without its image yet: the rotated crop box onto the pane (a large raster
    // of the same shape, so the rounding to its pixels is below a thousandth)
    const PDFOCRDocumentState* state = m_state.data();
    const PDFPage* page = state ? state->getEnvironment()->getDocument()->getCatalog()->getPage(size_t(getShownPage())) : nullptr;
    if (!page)
    {
        return std::nullopt;
    }
    constexpr int RASTER = 100000;
    const QSize raster = rect.width() >= rect.height() ? QSize(RASTER, qMax(1, qRound(RASTER * rect.height() / rect.width())))
                                                       : QSize(qMax(1, qRound(RASTER * rect.width() / rect.height())), RASTER);
    return PDFOCRPagePreparer::getPageToRasterMatrix(page, raster) * QTransform::fromScale(rect.width() / raster.width(), rect.height() / raster.height()) * QTransform::fromTranslate(rect.left(), rect.top());
}

void PDFAppOcrCanvasPart::updateLayout(const std::optional<QPointF>& anchor, const QPointF& anchorViewport)
{
    QScrollArea* scrollArea = m_scrollArea.data();
    PDFAppOcrCanvasView* view = m_view.data();
    if (!scrollArea || !view)
    {
        return;
    }

    const QSize viewport = scrollArea->viewport()->size();
    m_panes.clear();
    m_infoRect = QRectF();

    // The sizes of the shown pages in points
    std::vector<std::pair<ImageKind, QSizeF>> sizes;
    if (getShownPage() >= 0)
    {
        for (const ImageKind kind : getShownKinds())
        {
            const QSizeF size = getPagePointSize(kind);
            if (!size.isEmpty())
            {
                sizes.emplace_back(kind, size);
            }
        }
    }

    if (sizes.empty())
    {
        view->resize(viewport);
        view->update();
        return;
    }

    qreal sumWidth = 0.0;
    qreal maxHeight = 0.0;
    for (const auto& [kind, size] : sizes)
    {
        sumWidth += size.width();
        maxHeight = qMax(maxHeight, size.height());
    }
    const qreal gaps = PANE_GAP * qreal(sizes.size() - 1);

    // The info bar under the pages: its height at the width of the viewport
    const QString infoText = getInfoText();
    qreal infoHeight = 0.0;
    if (!infoText.isEmpty())
    {
        const QFontMetricsF metrics(PDFAppOcrCanvasHelper::getInfoFont());
        const qreal textWidth = qMax<qreal>(100.0, viewport.width() - 2 * MARGIN - 2 * PDFAppOcrCanvasHelper::INFO_PADDING);
        infoHeight = metrics.boundingRect(QRectF(0, 0, textWidth, 10000), Qt::TextWordWrap, infoText).height() + 2 * PDFAppOcrCanvasHelper::INFO_PADDING;
    }
    const qreal infoSpace = infoHeight > 0.0 ? INFO_GAP + infoHeight : 0.0;

    // The bound of the zoom for these pages: the content stays within the largest size of a widget
    // (a page of 14 400 units with /UserUnit 75 000 is 1.4e9 pixels at 100 %)
    const qreal unitScale = PDFAppOcrCanvasHelper::getScale(1.0);
    const qreal widthLimit = (PDFAppOcrCanvasHelper::MAXIMUM_VIEW_SIZE - gaps - 2.0 * MARGIN) / (sumWidth * unitScale);
    const qreal heightLimit = (PDFAppOcrCanvasHelper::MAXIMUM_VIEW_SIZE - infoSpace - 2.0 * MARGIN) / (maxHeight * unitScale);
    const qreal sizeLimit = qMin(widthLimit, heightLimit);
    m_maximumZoom = sizeLimit > 0.0 && std::isfinite(sizeLimit) ? qMin(MAXIMUM_ZOOM, sizeLimit) : MAXIMUM_ZOOM;

    // Fit: the pages into the viewport
    const qreal fitScale = qMin((viewport.width() - 2.0 * MARGIN - gaps) / sumWidth, (viewport.height() - 2.0 * MARGIN - infoSpace) / maxHeight);
    const bool isFitValid = fitScale > 0.0 && std::isfinite(fitScale);

    // The minimum: MINIMUM_ZOOM; for pages so large that the maximum is below it, the zoom of Fit (the
    // whole page can still be seen), at most the maximum
    m_minimumZoom = MINIMUM_ZOOM;
    if (m_maximumZoom < MINIMUM_ZOOM)
    {
        m_minimumZoom = isFitValid ? qMin(m_maximumZoom, fitScale / unitScale) : m_maximumZoom;
    }

    if (m_isFitPage && isFitValid)
    {
        m_zoom = fitScale / unitScale;
    }
    m_zoom = qBound(getMinimumZoom(), m_zoom, getMaximumZoom());

    // Every size is bounded in doubles before it becomes an int
    const qreal scale = PDFAppOcrCanvasHelper::getScale(m_zoom);
    const qreal panesWidth = sumWidth * scale + gaps;
    const qreal panesHeight = maxHeight * scale;
    const qreal contentWidth = panesWidth + 2.0 * MARGIN;
    const qreal contentHeight = panesHeight + infoSpace + 2.0 * MARGIN;
    const int viewWidth = qMax(viewport.width(), PDFAppOcrCanvasHelper::toPixels(contentWidth));
    const int viewHeight = qMax(viewport.height(), PDFAppOcrCanvasHelper::toPixels(contentHeight));

    // Centered; the original at the leading side (the pages themselves are never mirrored)
    const bool isRightToLeft = layoutDirection() == Qt::RightToLeft;
    const qreal left = (viewWidth - panesWidth) * 0.5;
    const qreal top = qMax<qreal>(MARGIN, (viewHeight - contentHeight) * 0.5 + MARGIN);
    qreal x = isRightToLeft ? left + panesWidth : left;
    for (const auto& [kind, size] : sizes)
    {
        const qreal width = size.width() * scale;
        const qreal height = size.height() * scale;
        if (isRightToLeft)
        {
            x -= width;
        }
        m_panes.push_back(Pane{ kind, QRectF(x, top, width, height) });
        x = isRightToLeft ? x - PANE_GAP : x + width + PANE_GAP;
    }

    if (infoHeight > 0.0)
    {
        const qreal infoWidth = qMax(panesWidth, qMin<qreal>(viewWidth - 2.0 * MARGIN, 480.0));
        m_infoRect = QRectF((viewWidth - infoWidth) * 0.5, top + panesHeight + INFO_GAP, infoWidth, infoHeight);
    }

    view->resize(viewWidth, viewHeight);

    // The zoom at the pointer: the point of the page (points from the corner of the first page) stays under the
    // position of the viewport
    if (anchor && !m_panes.empty())
    {
        const QPointF newAnchor = m_panes.front().rect.topLeft() + *anchor * scale;
        scrollArea->horizontalScrollBar()->setValue(PDFAppOcrCanvasHelper::toPixels(newAnchor.x() - anchorViewport.x()));
        scrollArea->verticalScrollBar()->setValue(PDFAppOcrCanvasHelper::toPixels(newAnchor.y() - anchorViewport.y()));
    }
    view->update();
}

void PDFAppOcrCanvasPart::requestImages(bool isForced)
{
    const PDFInteger page = getShownPage();
    const PDFAppOcrCanvasView* view = m_view.data();
    const std::vector<ImageKind> kinds = getShownKinds();

    // A kind not shown computes nothing
    for (const auto& [kind, images] : m_images)
    {
        if (std::find(kinds.cbegin(), kinds.cend(), kind) == kinds.cend() || page < 0)
        {
            images->cancel();
        }
    }

    if (page < 0 || !view)
    {
        return;
    }

    const qreal devicePixelRatio = view->devicePixelRatioF();
    for (const Pane& pane : m_panes)
    {
        // The size in device pixels, bounded in doubles (the pane is within the view, the ratio a few)
        const QSize needed(qMax(1, PDFAppOcrCanvasHelper::toPixels(pane.rect.width() * devicePixelRatio)), qMax(1, PDFAppOcrCanvasHelper::toPixels(pane.rect.height() * devicePixelRatio)));
        PDFOCRCanvasImages* images = getImages(pane.kind);
        if (!images)
        {
            continue;
        }

        if (!isForced)
        {
            // The request running or waiting for this page, else the answer for it
            const std::optional<PDFOCRCanvasImageRequest>& pending = images->getPendingRequest();
            if (pending && pending->pageIndex == page && pending->kind == pane.kind)
            {
                if (PDFAppOcrCanvasHelper::isSizeFitting(pending->maximumSize, needed, false))
                {
                    continue;
                }
            }
            else if (!pending)
            {
                const PDFOCRCanvasImage& image = images->getImage();
                const bool isOfPage = image.request.pageIndex == page && image.request.kind == pane.kind && m_state && m_state->isCurrentRevision(image.revision);
                if (isOfPage && image.outcome.status == PDFOCRPartStatus::Failed)
                {
                    // A page, which cannot be rendered, is not asked again for another size
                    continue;
                }
                if (isOfPage && image.outcome.isDone() && PDFAppOcrCanvasHelper::isSizeFitting(image.request.maximumSize, needed, image.image.size() == image.fullSize))
                {
                    continue;
                }
            }
        }

        PDFOCRCanvasImageRequest request;
        request.pageIndex = page;
        request.kind = pane.kind;
        request.maximumSize = needed;
        images->request(request);
    }
}

void PDFAppOcrCanvasPart::zoomBy(qreal factor, const std::optional<QPointF>& viewportPosition)
{
    applyZoom(m_zoom * factor, false, viewportPosition);
}

void PDFAppOcrCanvasPart::applyZoom(qreal zoom, bool isFit, const std::optional<QPointF>& viewportPosition)
{
    QScrollArea* scrollArea = m_scrollArea.data();
    if (!scrollArea || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const qreal oldZoom = m_zoom;
    m_isFitPage = isFit;
    if (!isFit)
    {
        m_zoom = qBound(getMinimumZoom(), zoom, getMaximumZoom());
    }

    // The point under the pointer (else the center of the viewport) stays in its place: its offset from the corner of
    // the first page in points is the same after the new layout
    const QPointF position = viewportPosition.value_or(QPointF(scrollArea->viewport()->width() * 0.5, scrollArea->viewport()->height() * 0.5));
    const QPointF viewPoint = position + QPointF(scrollArea->horizontalScrollBar()->value(), scrollArea->verticalScrollBar()->value());
    std::optional<QPointF> anchor;
    if (!m_panes.empty())
    {
        anchor = (viewPoint - m_panes.front().rect.topLeft()) / PDFAppOcrCanvasHelper::getScale(oldZoom);
    }
    updateLayout(anchor, position);
    requestImages(false);
    updateAccessibility();

    if (!qFuzzyCompare(oldZoom, m_zoom))
    {
        Q_EMIT zoomChanged();
    }
}

void PDFAppOcrCanvasPart::paintView(QPainter* painter, const QRect& rect)
{
    PDFStylePainter::fill(painter, QRectF(rect), PDFStylePainter::Radii(0), PDFThemeColors::BgTrack);
    m_markedWordCount = 0;
    m_isCurrentWordMarked = false;

    const PDFOCRDocumentState* state = m_state.data();
    const PDFInteger page = getShownPage();
    if (!state || page < 0)
    {
        return;
    }

    // The result of the page with its marks, when it belongs to this content of the page
    const PDFOCRPageResult* result = getShownResult();
    const PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    const PDFAppOcrCanvasMode* activeMode = arbiter ? arbiter->getActiveMode() : nullptr;
    const PDFOCRReviewCriteria criteria = result ? state->getSession()->getReviewCriteria() : PDFOCRReviewCriteria();
    const PDFAppOcrWordMarkOptions markOptions = m_options ? m_options->getWordMarkOptions() : PDFAppOcrWordMarkOptions();
    const Qt::LayoutDirection direction = layoutDirection();

    for (const Pane& pane : m_panes)
    {
        if (!pane.rect.intersects(QRectF(rect)))
        {
            continue;
        }

        PDFPainterStateGuard guard(painter);
        painter->setRenderHint(QPainter::SmoothPixmapTransform, true);

        const PDFOCRCanvasImage* image = getShownImage(pane.kind);
        if (image)
        {
            painter->drawImage(pane.rect, image->image);
        }
        else
        {
            // The paper until the image comes (the document's page color)
            PDFStylePainter::fill(painter, pane.rect, PDFStylePainter::Radii(0), PDFThemeColors::ReadingPaperPage);
        }
        PDFStylePainter::strokeInside(painter, pane.rect, PDFStylePainter::Radii(0), PDFThemeColors::BorderDefault);

        const std::optional<QTransform> pageToView = getPageToView(pane.kind);

        // The regions of the page under the word marks (stage O4: the regions part of the canvas)
        if (pageToView)
        {
            if (const PDFAppOcrCanvasRegions* regions = PDFAppOcrCanvasRegions::get(m_workspace.data()))
            {
                regions->paintRegions(painter, page, *pageToView, QRectF(rect));
            }
        }

        if (result && pageToView)
        {
            m_markedWordCount += PDFAppOcrWordMarks::paint(painter, *result, *pageToView, criteria, markOptions, QRectF(rect));

            // The current word of the review over its marks (stage O3)
            paintCurrentWord(painter, *result, *pageToView);
        }

        // The active mode over the page (the box with its handles, the rubber band)
        if (activeMode && pageToView)
        {
            PDFPainterStateGuard modeGuard(painter);
            activeMode->paint(painter, page, *pageToView);
        }

        // The caption chip of the page (feature ViewMenu, built with the canvas)
        if (PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::ViewMenu))
        {
            const QPointF corner = direction == Qt::RightToLeft ? pane.rect.topRight() + QPointF(-8.0, 8.0) : pane.rect.topLeft() + QPointF(8.0, 8.0);
            PDFAppOcrCanvasHelper::paintChip(painter, corner, false, getCaptionText(pane.kind), true, direction);
        }

        // The busy chip, or the reason of a page, which cannot be rendered
        if (!image)
        {
            const PDFOCRCanvasImages* images = getImages(pane.kind);
            const PDFOCRCanvasImage* answer = images ? &images->getImage() : nullptr;
            const bool isFailed = answer && answer->outcome.status == PDFOCRPartStatus::Failed && answer->request.pageIndex == page &&
                                  answer->request.kind == pane.kind && state->isCurrentRevision(answer->revision);
            const QString text = isFailed ? (answer->outcome.reason.isEmpty() ? tr("Page cannot be displayed.") : answer->outcome.reason)
                                          : tr("Rendering page %1…").arg(PDFAppLocale::formatNumber(page + 1));
            PDFAppOcrCanvasHelper::paintChip(painter, pane.rect.center(), true, text, false, direction);
        }
    }

    // The info bar of a page without text (frame convert-ocr-page-no-text)
    if (!m_infoRect.isEmpty())
    {
        const PDFStylePainter::Radii radii(8);
        PDFStylePainter::fill(painter, m_infoRect, radii, PDFThemeColors::BgSurface);
        PDFStylePainter::strokeInside(painter, m_infoRect, radii, PDFThemeColors::BorderDefault);
        const qreal padding = PDFAppOcrCanvasHelper::INFO_PADDING;
        const int flags = int(QStyle::visualAlignment(direction, Qt::AlignLeading | Qt::AlignVCenter)) | Qt::TextWordWrap;
        PDFStylePainter::text(painter, m_infoRect.adjusted(padding, padding, -padding, -padding), flags, getInfoText(),
                              PDFAppOcrCanvasHelper::getInfoFont(), PDFStylePainter::color(PDFThemeColors::TextPrimary));
    }

    // The help chip of the active mode (frames convert-ocr-review-edit-box, -text-line-drawing)
    paintHelpChip(painter);
}

void PDFAppOcrCanvasPart::paintCurrentWord(QPainter* painter, const PDFOCRPageResult& result, const QTransform& pageToView)
{
    const PDFOCRReviewCursor* cursor = getReviewCursor();
    const PDFOCRReviewWord current = cursor ? cursor->getCurrentWord() : PDFOCRReviewWord();
    if (!current.isValid() || current.pageIndex != result.pageIndex)
    {
        return;
    }

    // Read from the cursor at the paint: one search in the words of the page
    const PDFOCRWord* word = result.findWord(current.wordId);
    if (!word || !word->quad.isValid())
    {
        return;
    }

    PDFAppOcrWordMarks::paintSelectedWord(painter, pageToView.map(word->quad.toPolygon()));
    m_isCurrentWordMarked = true;
}

void PDFAppOcrCanvasPart::paintHelpChip(QPainter* painter)
{
    const PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    const PDFAppOcrCanvasMode* mode = arbiter ? arbiter->getActiveMode() : nullptr;
    const QString text = mode ? mode->getHelpText() : QString();
    if (text.isEmpty())
    {
        return;
    }

    // At the bottom of the visible part of the view, centered (the dark chip of the frames)
    const QRect visible = getVisibleViewRect();
    const QPointF anchor(visible.center().x(), visible.bottom() - PDFAppOcrCanvasHelper::HELP_CHIP_BOTTOM);
    PDFPainterStateGuard guard(painter);
    PDFAppOcrCanvasHelper::paintChip(painter, anchor, true, text, true, layoutDirection());
}

void PDFAppOcrCanvasPart::handleViewWheel(QWheelEvent* event)
{
    if (!(event->modifiers() & Qt::ControlModifier))
    {
        // The scroll area scrolls
        event->ignore();
        return;
    }

    event->accept();
    const int steps = event->angleDelta().y() / 120;
    if (steps == 0 || !m_view || !m_scrollArea)
    {
        return;
    }

    // At the pointer (its position in the viewport); the last call - zoomChanged is emitted
    const QPointF viewportPosition = m_view->mapTo(m_scrollArea->viewport(), event->position().toPoint());
    zoomBy(std::pow(ZOOM_STEP, qBound(-10, steps, 10)), viewportPosition);
}

void PDFAppOcrCanvasPart::handleViewKey(QKeyEvent* event)
{
    // The arbiter first (the active mode, then the providers: the popup at the word)
    if (PDFAppOcrCanvasArbiter* arbiter = getArbiter())
    {
        QPointer<PDFAppOcrCanvasPart> self(this);
        const bool isTaken = arbiter->keyPress(event);
        if (isTaken || !self)
        {
            event->accept();
            return;
        }
    }

    // Frame convert-ocr-menus-view: "+" and "−" zoom, "0" fits the page; the shortcuts with a
    // modifier belong to the application
    const Qt::KeyboardModifiers modifiers = event->modifiers() & ~(Qt::KeypadModifier | Qt::ShiftModifier);
    if (modifiers != Qt::NoModifier)
    {
        event->ignore();
        return;
    }

    // Without Shift, which some keyboards need for a digit or a "+" ("=" is the key "+" without it)
    const PDFAppToolKeyGroup group = PDFAppOcrKeys::getKeyGroup(PDFAppOcrKeys::Part::Page);
    const PDFAppToolKey* key = group.findKey(QKeySequence(event->key() == Qt::Key_Equal ? Qt::Key_Plus : Qt::Key(event->key())));
    switch (key ? key->id : -1)
    {
        case PDFAppOcrKeys::ZoomIn:
            event->accept();
            zoomIn();
            return;

        case PDFAppOcrKeys::ZoomOut:
            event->accept();
            zoomOut();
            return;

        case PDFAppOcrKeys::FitPage:
            event->accept();
            fitPage();
            return;

        default:
            break;
    }
    event->ignore();
}

bool PDFAppOcrCanvasPart::isViewKeyWanted(const QKeyEvent* event) const
{
    const PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    return arbiter && arbiter->isKeyWanted(event);
}

void PDFAppOcrCanvasPart::handleViewMouse(QMouseEvent* event)
{
    PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    if (!arbiter || PDFDeferredDeletion::isRetired(this))
    {
        event->ignore();
        return;
    }

    // The left button only (the right one opens the context menu, the wheel is the view's)
    const QPointF viewPoint = event->position();
    bool isTaken = false;
    switch (event->type())
    {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
        {
            if (event->button() != Qt::LeftButton)
            {
                // Another button during a drag (the right one opens the context menu, which takes the release): the
                // drag ends here, before the menu (R11b-10)
                if (arbiter->hasPointerGrab())
                {
                    QPointer<PDFAppOcrCanvasPart> self(this);
                    cancelPointer();
                    if (!self)
                    {
                        return;
                    }
                }
                event->ignore();
                return;
            }

            // The pane of the press maps the whole drag
            PDFAppOcrCanvasPointer pointer = createPointer(viewPoint);
            m_dragPane.reset();
            for (const Pane& pane : m_panes)
            {
                if (pane.rect.contains(viewPoint))
                {
                    m_dragPane = pane.kind;
                    break;
                }
            }
            pointer.button = event->button();
            pointer.buttons = event->buttons();
            pointer.modifiers = event->modifiers();
            pointer.isDoubleClick = event->type() == QEvent::MouseButtonDblClick;
            isTaken = arbiter->mousePress(pointer);
            break;
        }

        case QEvent::MouseMove:
        {
            PDFAppOcrCanvasPointer pointer = m_dragPane ? createPointer(viewPoint, *m_dragPane) : createPointer(viewPoint);
            pointer.buttons = event->buttons();
            pointer.modifiers = event->modifiers();
            isTaken = arbiter->mouseMove(pointer);
            break;
        }

        case QEvent::MouseButtonRelease:
        {
            if (event->button() != Qt::LeftButton)
            {
                event->ignore();
                return;
            }

            PDFAppOcrCanvasPointer pointer = m_dragPane ? createPointer(viewPoint, *m_dragPane) : createPointer(viewPoint);
            m_dragPane.reset();
            pointer.button = event->button();
            pointer.buttons = event->buttons();
            pointer.modifiers = event->modifiers();
            isTaken = arbiter->mouseRelease(pointer);
            break;
        }

        default:
            break;
    }

    // The event lives on the stack of the caller; the part may be gone after the arbiter
    event->setAccepted(isTaken);
}

PDFAppOcrCanvasPointer PDFAppOcrCanvasPart::createPointer(const QPointF& viewPoint) const
{
    for (const Pane& pane : m_panes)
    {
        if (pane.rect.contains(viewPoint))
        {
            return createPointer(viewPoint, pane.kind);
        }
    }

    PDFAppOcrCanvasPointer pointer;
    pointer.viewPoint = viewPoint;
    return pointer;
}

PDFAppOcrCanvasPointer PDFAppOcrCanvasPart::createPointer(const QPointF& viewPoint, ImageKind paneKind) const
{
    PDFAppOcrCanvasPointer pointer;
    pointer.viewPoint = viewPoint;

    const PDFInteger page = getShownPage();
    const std::optional<QTransform> pageToView = page >= 0 ? getPageToView(paneKind) : std::nullopt;
    if (!pageToView || !pageToView->isInvertible())
    {
        return pointer;
    }

    // The tolerance of the pointer: its pixels as a length of the page space
    const qreal scale = PDFAppOcrCanvasHelper::getTransformScale(*pageToView);
    pointer.pageIndex = page;
    pointer.pageToView = *pageToView;
    pointer.pagePoint = pageToView->inverted().map(viewPoint);
    pointer.tolerance = scale > 0.0 && std::isfinite(scale) ? HIT_TOLERANCE / scale : 0.0;
    return pointer;
}

std::optional<QTransform> PDFAppOcrCanvasPart::getLeadingPageToView() const
{
    for (const Pane& pane : m_panes)
    {
        if (std::optional<QTransform> pageToView = getPageToView(pane.kind))
        {
            return pageToView;
        }
    }
    return std::nullopt;
}

QRect PDFAppOcrCanvasPart::getVisibleViewRect() const
{
    const QScrollArea* scrollArea = m_scrollArea.data();
    const PDFAppOcrCanvasView* view = m_view.data();
    if (!scrollArea || !view)
    {
        return QRect();
    }

    // The view lies at minus the scroll position in the viewport
    const QRect visible(QPoint(scrollArea->horizontalScrollBar()->value(), scrollArea->verticalScrollBar()->value()), scrollArea->viewport()->size());
    return visible.intersected(view->rect());
}

void PDFAppOcrCanvasPart::ensureVisible(const QRectF& viewRect)
{
    QScrollArea* scrollArea = m_scrollArea.data();
    if (!scrollArea || viewRect.isEmpty() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The rectangle with a margin, as much of it as fits into the viewport (centered when larger)
    const QSize viewport = scrollArea->viewport()->size();
    constexpr int VISIBLE_MARGIN = 48;
    const int xMargin = qBound(0, PDFAppOcrCanvasHelper::toPixels(viewRect.width() * 0.5) + VISIBLE_MARGIN, qMax(0, viewport.width() / 2 - 1));
    const int yMargin = qBound(0, PDFAppOcrCanvasHelper::toPixels(viewRect.height() * 0.5) + VISIBLE_MARGIN, qMax(0, viewport.height() / 2 - 1));
    const QPoint center = viewRect.center().toPoint();
    scrollArea->ensureVisible(center.x(), center.y(), xMargin, yMargin);
}

const PDFOCRPageResult* PDFAppOcrCanvasPart::getShownResult() const
{
    const PDFOCRDocumentState* state = m_state.data();
    const PDFInteger page = getShownPage();
    if (!state || page < 0)
    {
        return nullptr;
    }

    const PDFOCRPageResult* result = state->getSession()->getPage(page);
    if (!result || !result->hasResult() || state->getResultMatch(page) != PDFOCRDocumentState::ResultMatch::Matching)
    {
        return nullptr;
    }
    return result;
}

PDFOCRReviewCursor* PDFAppOcrCanvasPart::getReviewCursor() const
{
    return m_workspace && !m_workspace->isShutDown() ? m_cursor.data() : nullptr;
}

QRectF PDFAppOcrCanvasPart::getCurrentWordRect() const
{
    const PDFOCRReviewCursor* cursor = getReviewCursor();
    const PDFOCRPageResult* result = getShownResult();
    const PDFOCRReviewWord current = cursor ? cursor->getCurrentWord() : PDFOCRReviewWord();
    if (!result || !current.isValid() || current.pageIndex != result->pageIndex)
    {
        return QRectF();
    }

    const PDFOCRWord* word = result->findWord(current.wordId);
    const std::optional<QTransform> pageToView = getLeadingPageToView();
    if (!word || !word->quad.isValid() || !pageToView)
    {
        return QRectF();
    }
    return pageToView->map(word->quad.toPolygon()).boundingRect();
}

PDFAppOcrWorkspace* PDFAppOcrCanvasPart::getWorkspace() const
{
    return m_workspace.data();
}

PDFAppOcrCanvasArbiter* PDFAppOcrCanvasPart::getArbiter() const
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    return workspace && !workspace->isShutDown() ? workspace->getArbiter() : nullptr;
}

void PDFAppOcrCanvasPart::cancelPointer()
{
    m_dragPane.reset();
    if (PDFAppOcrCanvasArbiter* arbiter = getArbiter(); arbiter && arbiter->hasPointerGrab())
    {
        arbiter->cancelPointer();
    }
}

void PDFAppOcrCanvasPart::openContextMenu(const QPoint& viewPosition, const QPoint& globalPosition)
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (!workspace || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The hit test of the arbiter at the point of the page under the pointer (with its tolerance);
    // elsewhere the page
    PDFAppOcrCanvasHit hit;
    hit.pageIndex = workspace->getCurrentPage();
    const PDFAppOcrCanvasPointer pointer = createPointer(QPointF(viewPosition));
    if (pointer.pageIndex >= 0 && hit.pageIndex >= 0)
    {
        hit = workspace->getArbiter()->hitTestNear(hit.pageIndex, pointer.pagePoint, pointer.tolerance);
    }

    // Frame 25 ("As 24"): the region of the menu is selected first, with its handles and the status of frame 24 -
    // here, in the event of the menu (no mode or drag of the arbiter is running)
    if (hit.kind == PDFAppOcrHitKind::Region)
    {
        QPointer<PDFAppOcrCanvasPart> self(this);
        QPointer<PDFAppOcrWorkspace> workspaceGuard(workspace);
        if (PDFAppOcrCanvasRegions* regions = PDFAppOcrCanvasRegions::get(workspace))
        {
            regions->selectRegion(hit.pageIndex, hit.id);
        }
        if (!self || !workspaceGuard || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }
    }

    // The last call: the menu belongs to the workspace, nothing waits for it
    workspace->openMenu(PDFAppOcrCanvasArbiter::getMenuPoint(hit), PDFAppOcrCanvasArbiter::createMenuTarget(hit), globalPosition, this);
}

int PDFAppOcrCanvasPart::getObjectCount(PDFInteger pageIndex) const
{
    if (pageIndex < 0 || pageIndex != getShownPage())
    {
        return 0;
    }

    // The page, then its regions (stage O4), then its words (bounded by MAXIMUM_OBJECTS in all)
    const std::vector<WordPlace>& wordPlaces = getWordPlaces();
    return 1 + int(m_regionPlaces.size()) + int(wordPlaces.size());
}

const PDFOCRPageResult* PDFAppOcrCanvasPart::getShownRegionRecord() const
{
    // The regions part decides what is shown (the View menu, the match of the record); none without it
    const PDFAppOcrCanvasRegions* regions = PDFAppOcrCanvasRegions::get(m_workspace.data());
    return regions ? regions->getShownRecord() : nullptr;
}

const std::vector<int>& PDFAppOcrCanvasPart::getRegionPlaces() const
{
    // Made with the places of the words
    getWordPlaces();
    return m_regionPlaces;
}

int PDFAppOcrCanvasPart::getRegionObjectCount() const
{
    return int(getRegionPlaces().size());
}

int PDFAppOcrCanvasPart::getRegionId(int index) const
{
    const std::vector<int>& places = getRegionPlaces();
    const PDFOCRPageResult* record = getShownRegionRecord();
    if (!record || index < 0 || index >= int(places.size()) || size_t(places[size_t(index)]) >= record->regions.size())
    {
        return 0;
    }
    return record->regions[size_t(places[size_t(index)])].id;
}

int PDFAppOcrCanvasPart::getSelectedRegionId() const
{
    const PDFAppOcrCanvasRegions* regions = PDFAppOcrCanvasRegions::get(m_workspace.data());
    const PDFAppOcrRegionSelection selection = regions ? regions->getSelectedRegion() : PDFAppOcrRegionSelection();
    return selection.isValid() && selection.pageIndex == getShownPage() ? selection.regionId : 0;
}

PDFAppOcrAccessibleObject PDFAppOcrCanvasPart::getObject(PDFInteger pageIndex, int index) const
{
    PDFAppOcrAccessibleObject object;
    const int count = getObjectCount(pageIndex);
    if (index < 0 || index >= count)
    {
        return object;
    }

    if (index == 0)
    {
        // The page itself with its view
        const PDFPage* page = m_state->getEnvironment()->getDocument()->getCatalog()->getPage(size_t(pageIndex));
        object.kind = PDFAppOcrHitKind::None;
        object.id = int(pageIndex);
        object.name = tr("Page %1").arg(PDFAppLocale::formatNumber(pageIndex + 1));
        object.description = getViewDescription();
        object.pageRect = page ? page->getCropBox() : QRectF();
        return object;
    }

    // A region of the shown page (stage O4): its name, its type and own settings, its rectangle
    const int regionCount = int(m_regionPlaces.size());
    if (index <= regionCount)
    {
        const PDFOCRPageResult* record = getShownRegionRecord();
        const PDFAppOcrCanvasRegions* regions = PDFAppOcrCanvasRegions::get(m_workspace.data());
        const int place = m_regionPlaces[size_t(index - 1)];
        if (!record || !regions || size_t(place) >= record->regions.size())
        {
            return object;
        }

        const PDFOCRRegion& region = record->regions[size_t(place)];
        object.kind = PDFAppOcrHitKind::Region;
        object.id = region.id;
        object.name = PDFAppOcrRegionTexts::getDisplayName(region);
        object.description = regions->getDescription(region);
        object.pageRect = region.rect.normalized();
        object.isSelected = region.id == getSelectedRegionId();
        object.isEditable = PDFOCRRegionEdits(m_state.data()).getRegionEditGuard(pageIndex).isDone();
        return object;
    }

    // A word of the shown page (stage O3): its text, its state in words, its box
    const PDFOCRPageResult* result = getShownResult();
    const std::vector<WordPlace>& places = getWordPlaces();
    const WordPlace& place = places[size_t(index - 1 - regionCount)];
    if (!result || size_t(place.block) >= result->blocks.size() || size_t(place.line) >= result->blocks[place.block].lines.size() ||
        size_t(place.word) >= result->blocks[place.block].lines[place.line].words.size())
    {
        return object;
    }

    const PDFOCRWord& word = result->blocks[place.block].lines[place.line].words[place.word];
    const PDFOCRReviewCursor* cursor = getReviewCursor();
    const PDFOCRReviewCriteria criteria = cursor ? cursor->getCriteria() : m_state->getSession()->getReviewCriteria();
    object.kind = PDFAppOcrHitKind::Word;
    object.id = word.id;
    object.name = word.text;
    object.description = getWordDescription(word, criteria);
    object.pageRect = word.quad.isValid() ? word.quad.boundingRect() : QRectF();
    object.isSelected = cursor && cursor->getCurrentWord() == PDFOCRReviewWord{ pageIndex, word.id };
    object.isEditable = PDFOCRReviewEdits(m_state.data()).getPageEditGuard(pageIndex).isDone();
    return object;
}

QString PDFAppOcrCanvasPart::getWordDescription(const PDFOCRWord& word, const PDFOCRReviewCriteria& criteria)
{
    switch (word.reviewState)
    {
        case PDFOCRReviewState::Modified:
            return tr("corrected");

        case PDFOCRReviewState::Confirmed:
            return tr("confirmed");

        case PDFOCRReviewState::Discarded:
            return tr("not text");

        case PDFOCRReviewState::Unreviewed:
            break;
    }

    // A word not reviewed yet: its score and whether it is to review ("61 of 100, to review")
    const QString score = word.confidence.isAvailable() ? tr("%1 of 100").arg(PDFAppLocale::formatNumber(qRound(*word.confidence.normalized)))
                                                        : tr("confidence not available");
    return PDFOCRReviewCursor::isToReview(word, criteria) ? tr("%1, to review").arg(score) : tr("%1, not reviewed").arg(score);
}

PDFAppOcrCanvasPart::WordToolTip PDFAppOcrCanvasPart::getWordToolTip(const QPoint& viewPosition) const
{
    WordToolTip toolTip;
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    if (!workspace || !arbiter || !m_state || PDFDeferredDeletion::isRetired(this) || arbiter->getActiveMode() || arbiter->hasPointerGrab())
    {
        return toolTip;
    }

    // The word a click at the point would choose (the hit order of the arbiter: a handle wins over the word)
    const PDFAppOcrCanvasPointer pointer = createPointer(QPointF(viewPosition));
    if (pointer.pageIndex < 0 || m_state->isPageInWork(pointer.pageIndex))
    {
        return toolTip;
    }
    const PDFAppOcrCanvasHit hit = arbiter->hitTestNear(pointer.pageIndex, pointer.pagePoint, pointer.tolerance);
    const PDFOCRPageResult* result = hit.kind == PDFAppOcrHitKind::Word ? getShownResult() : nullptr;
    const PDFOCRWord* word = result && result->pageIndex == hit.pageIndex ? result->findWord(hit.id) : nullptr;
    if (!word)
    {
        return toolTip;
    }

    toolTip.title = getToolTipWordText(word->text);
    toolTip.description = PDFAppOcrWordTexts::getConfidenceText(*word);
    return toolTip;
}

QString PDFAppOcrCanvasPart::getToolTipWordText(const QString& text)
{
    if (text.size() <= TOOLTIP_WORD_LENGTH)
    {
        return text;
    }

    // The cut leaves the room of "…"; it never ends inside of a surrogate pair
    qsizetype length = TOOLTIP_WORD_LENGTH - 1;
    if (text.at(length - 1).isHighSurrogate())
    {
        --length;
    }
    return text.left(length) + QChar(0x2026);
}

const std::vector<PDFAppOcrCanvasPart::WordPlace>& PDFAppOcrCanvasPart::getWordPlaces() const
{
    if (!m_areWordPlacesOld)
    {
        return m_wordPlaces;
    }

    // The regions first (stage O4): their reading order, then the order of making; at most MAXIMUM_OBJECTS - 1 (the page
    // is the first object). One sort of the regions of the page (n log n, at most PDFOCRValidator::MaximumRegionsPerPage)
    m_areWordPlacesOld = false;
    m_wordPlaces.clear();
    m_regionPlaces.clear();
    if (const PDFOCRPageResult* record = getShownRegionRecord())
    {
        // The pairs (order, index) sort by the order, then by the index
        std::vector<std::pair<int, int>> orders;
        orders.reserve(record->regions.size());
        for (size_t i = 0; i < record->regions.size(); ++i)
        {
            orders.emplace_back(record->regions[i].order, int(i));
        }
        std::sort(orders.begin(), orders.end());
        const size_t count = qMin(orders.size(), size_t(MAXIMUM_OBJECTS - 1));
        m_regionPlaces.reserve(count);
        for (size_t i = 0; i < count; ++i)
        {
            m_regionPlaces.push_back(orders[i].second);
        }
    }

    // One walk over the words of the shown page, the rest of the bound
    const int wordLimit = MAXIMUM_OBJECTS - 1 - int(m_regionPlaces.size());
    const PDFOCRPageResult* result = getShownResult();
    if (!result)
    {
        return m_wordPlaces;
    }

    for (size_t block = 0; block < result->blocks.size(); ++block)
    {
        const std::vector<PDFOCRLine>& lines = result->blocks[block].lines;
        for (size_t line = 0; line < lines.size(); ++line)
        {
            for (size_t word = 0; word < lines[line].words.size(); ++word)
            {
                if (int(m_wordPlaces.size()) >= wordLimit)
                {
                    return m_wordPlaces;
                }
                m_wordPlaces.push_back(WordPlace{ int(block), int(line), int(word) });
            }
        }
    }
    return m_wordPlaces;
}

void PDFAppOcrCanvasPart::forgetWordPlaces()
{
    m_areWordPlacesOld = true;
    m_wordPlaces.clear();
    m_regionPlaces.clear();
    ++m_wordPlacesVersion;

    // The screen reader hears of the new list from the event loop (one event, not one per word)
    if (PDFAppOcrAccessibleWords* words = m_accessibleWords.data())
    {
        words->listChanged();
    }
}

QString PDFAppOcrCanvasPart::getViewDescription() const
{
    QString description;
    switch (getView())
    {
        case PDFAppOcrPageView::Original:
            description = tr("Original page");
            break;

        case PDFAppOcrPageView::Working:
            description = getCaptionText(ImageKind::Working);
            break;

        case PDFAppOcrPageView::SideBySide:
            description = tr("Original page and %1 side by side").arg(getCaptionText(ImageKind::Working));
            break;
    }

    return isBusy() ? tr("%1, rendering…").arg(description) : description;
}

QString PDFAppOcrCanvasPart::getKeysText() const
{
    const PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    if (const PDFAppOcrCanvasMode* mode = arbiter ? arbiter->getActiveMode() : nullptr)
    {
        return mode->getHint();
    }
    return tr("Plus and minus zoom, 0 fits the page. R and Shift+R go through the regions, Delete removes the selected region, Enter edits the current word.");
}

void PDFAppOcrCanvasPart::updateAccessibility()
{
    const PDFOCRDocumentState* state = m_state.data();
    const PDFInteger page = getShownPage();
    const QString name = page >= 0 && state ? tr("Page %1 of %2").arg(PDFAppLocale::formatNumber(page + 1), PDFAppLocale::formatNumber(state->getPageCount())) : tr("Page");
    QString description = page >= 0 ? getViewDescription() : QString();

    // The regions and the words of a page are listed up to the bound: the description says the list is cut
    const int listedWords = page >= 0 ? int(getWordPlaces().size()) : 0;
    const int listedRegions = page >= 0 ? int(m_regionPlaces.size()) : 0;
    if (page >= 0 && listedRegions + listedWords >= MAXIMUM_OBJECTS - 1)
    {
        const PDFOCRPageResult* regionRecord = getShownRegionRecord();
        if (regionRecord && int(regionRecord->regions.size()) > listedRegions)
        {
            description = tr("%1. Only the first %Ln regions of the page are listed.", nullptr, listedRegions).arg(description);
        }

        const PDFOCRPageResult* result = getShownResult();
        const int wordCount = result ? int(result->getWords().size()) : 0;
        if (wordCount > listedWords)
        {
            description = tr("%1. Only the first %Ln words of the page are listed.", nullptr, listedWords).arg(description);
        }
    }
    if (name != m_accessibleName)
    {
        m_accessibleName = name;
        setAccessibleName(name);
        if (m_view)
        {
            m_view->setAccessibleName(name);
        }
    }
    if (description != m_accessibleDescription)
    {
        m_accessibleDescription = description;
        setAccessibleDescription(description);
        if (m_view)
        {
            m_view->setAccessibleDescription(description);
        }
    }
}

void PDFAppOcrCanvasPart::onCurrentPageChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Another page: a drag of the old one ends, from its top
    cancelPointer();
    forgetWordPlaces();
    const qreal oldZoom = m_zoom;
    updateLayout();
    if (m_scrollArea)
    {
        m_scrollArea->horizontalScrollBar()->setValue(m_scrollArea->horizontalScrollBar()->minimum());
        m_scrollArea->verticalScrollBar()->setValue(m_scrollArea->verticalScrollBar()->minimum());
    }
    requestImages(false);
    updateAccessibility();
    if (!qFuzzyCompare(oldZoom, m_zoom))
    {
        Q_EMIT zoomChanged();
    }
}

void PDFAppOcrCanvasPart::onRevisionChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The images of the old revision are gone (PDFOCRCanvasImages dropped them): asked again; a drag
    // on the old revision ends
    cancelPointer();
    forgetWordPlaces();
    const qreal oldZoom = m_zoom;
    updateLayout();
    requestImages(true);
    updateAccessibility();
    if (!qFuzzyCompare(oldZoom, m_zoom))
    {
        Q_EMIT zoomChanged();
    }
}

void PDFAppOcrCanvasPart::onStatePageChanged(qint64 pageIndex)
{
    if (pageIndex == getShownPage())
    {
        onStatePagesChanged();
    }
}

void PDFAppOcrCanvasPart::onStatePagesChanged()
{
    forgetWordPlaces();
    if (PDFDeferredDeletion::isRetired(this) || getShownPage() < 0)
    {
        return;
    }

    // A result of the page came, changed or went: its marks, its info bar, and the working image
    // (the image of the last recognition, or the one of the settings of now)
    const qreal oldZoom = m_zoom;
    updateLayout();
    const std::vector<ImageKind> kinds = getShownKinds();
    const bool isWorkingShown = std::find(kinds.cbegin(), kinds.cend(), ImageKind::Working) != kinds.cend();
    const PDFOCRCanvasImage* working = isWorkingShown ? getShownImage(ImageKind::Working) : nullptr;
    const PDFOCRPageResult* result = m_state->getSession()->getPage(getShownPage());
    const bool hasRecognition = result && result->hasResult() && result->geometry.dpi > 0.0;
    const bool isCaptionOld = working && (working->caption == PDFOCRCanvasImage::Caption::LastRecognition) != hasRecognition;
    requestImages(false);
    if (isCaptionOld)
    {
        if (PDFOCRCanvasImages* images = getImages(ImageKind::Working))
        {
            PDFOCRCanvasImageRequest request = working->request;
            request.maximumSize = working->request.maximumSize;
            images->request(request);
        }
    }
    updateAccessibility();
    if (!qFuzzyCompare(oldZoom, m_zoom))
    {
        Q_EMIT zoomChanged();
    }
}

void PDFAppOcrCanvasPart::onConfigurationChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The info bar follows the settings (frame 117: the straightening of the working image)
    const qreal oldZoom = m_zoom;
    updateLayout();

    // The working image follows the settings of the page
    const std::vector<ImageKind> kinds = getShownKinds();
    if (std::find(kinds.cbegin(), kinds.cend(), ImageKind::Working) != kinds.cend())
    {
        if (PDFOCRCanvasImages* images = getImages(ImageKind::Working))
        {
            images->cancel();
        }
        requestImages(true);
    }
    else
    {
        requestImages(false);
    }
    updateAccessibility();

    // The last call
    if (!qFuzzyCompare(oldZoom, m_zoom))
    {
        Q_EMIT zoomChanged();
    }
}

void PDFAppOcrCanvasPart::onOptionsChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // "Show regions" changes the accessible regions (stage O4)
    forgetWordPlaces();
    const qreal oldZoom = m_zoom;
    updateLayout();
    requestImages(false);
    updateAccessibility();
    if (!qFuzzyCompare(oldZoom, m_zoom))
    {
        Q_EMIT zoomChanged();
    }
}

void PDFAppOcrCanvasPart::onImageReady()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The working image may have another shape (the orientation of its recognition)
    const qreal oldZoom = m_zoom;
    updateLayout();
    requestImages(false);
    updateAccessibility();
    if (!qFuzzyCompare(oldZoom, m_zoom))
    {
        Q_EMIT zoomChanged();
    }
}

void PDFAppOcrCanvasPart::onCurrentWordChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The mark of the current word is read from the cursor at the paint; the word on the shown
    // page comes into view (the workspace has switched the page already)
    if (m_view)
    {
        m_view->update();
    }
    ensureVisible(getCurrentWordRect());
    updateAccessibility();
    if (PDFAppOcrAccessibleWords* words = m_accessibleWords.data())
    {
        words->currentWordChanged();
    }
}

void PDFAppOcrCanvasPart::onActiveModeChanged()
{
    if (PDFDeferredDeletion::isRetired(this) || !m_view)
    {
        return;
    }

    // The shape of the pointer of the mode, its drawing and its help chip
    const PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    const PDFAppOcrCanvasMode* mode = arbiter ? arbiter->getActiveMode() : nullptr;
    if (mode)
    {
        m_view->setCursor(mode->getCursorShape());
    }
    else
    {
        m_view->unsetCursor();
    }
    m_view->update();

    // A mode with a help chip says it to a screen reader too (from the event loop); a selected region or word has the
    // focus event of its object
    if (PDFAppOcrAnnouncer* announcer = mode ? PDFAppOcrAnnouncer::get(m_view.data()) : nullptr)
    {
        announcer->announce(mode->getHelpText());
    }
}

void PDFAppOcrCanvasPart::onScrolled()
{
    // The help chip of a mode stays at the bottom of the visible area
    const PDFAppOcrCanvasArbiter* arbiter = getArbiter();
    const PDFAppOcrCanvasMode* mode = arbiter ? arbiter->getActiveMode() : nullptr;
    if (mode && m_view && !mode->getHelpText().isEmpty() && !PDFDeferredDeletion::isRetired(this))
    {
        m_view->update();
    }
}

void PDFAppOcrCanvasPart::contextMenuEvent(QContextMenuEvent* event)
{
    event->accept();
    if (m_view)
    {
        openContextMenu(m_view->mapFrom(this, event->pos()), event->globalPos());
    }
}

bool PDFAppOcrCanvasPart::eventFilter(QObject* watched, QEvent* event)
{
    const bool isFiltered = BaseClass::eventFilter(watched, event);

    // The viewport of the own scroll area: a new size is a new layout (and the fit); the signal is the last call
    if (m_scrollArea && watched == m_scrollArea->viewport() && event->type() == QEvent::Resize && !PDFDeferredDeletion::isRetired(this))
    {
        const qreal oldZoom = m_zoom;
        updateLayout();
        requestImages(false);
        if (!qFuzzyCompare(oldZoom, m_zoom))
        {
            Q_EMIT zoomChanged();
        }
    }
    return isFiltered;
}

void PDFAppOcrCanvasPart::changeEvent(QEvent* event)
{
    BaseClass::changeEvent(event);
    if (event->type() == QEvent::LanguageChange)
    {
        updateAccessibility();
        update();
    }
    else if (event->type() == QEvent::LayoutDirectionChange)
    {
        updateLayout();
    }
}

void PDFAppOcrCanvasPart::retire()
{
    // Nothing is computed for a part, which goes; nothing is emitted; a drag of the arbiter on this
    // canvas ends without its release (nothing half done is written)
    for (const auto& [kind, images] : m_images)
    {
        images->cancel();
    }
    cancelPointer();
}

}   // namespace pdf

#include "moc_pdfappocrcanvas.cpp"
