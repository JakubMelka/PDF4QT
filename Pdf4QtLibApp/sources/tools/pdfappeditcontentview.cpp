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

#include "pdfappeditcontentview.h"

#include "pdfappcommand.h"
#include "pdfappcontext.h"
#include "pdfappeditcontentaccessibility.h"
#include "pdfappeditcontentaccessibleobjects.h"
#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfapplocale.h"
#include "pdfcatalog.h"
#include "pdfdocumenttoolgui.h"
#include "pdfshortcutrepository.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"
#include "pdfthemefonts.h"
#include "pdfthemeiconengine.h"

#include <QAccessible>
#include <QContextMenuEvent>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFocusEvent>
#include <QGridLayout>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QScrollBar>
#include <QStyle>
#include <QTimer>
#include <QWheelEvent>
#include <QtGlobal>

#include <cmath>

namespace pdf
{

// Stage E1, package P11: the view of the canvas (zadani_gui.md 4.15, 4.16, 4.20, 4.23) and the canvas page around it.
// The view forwards its events to the tool controller of the context; it keeps the zoom and the center of every page
// shown until the tool closes. The scene coordinates are the page space (y up): the view flips them and turns them by
// /Rotate.

/// Helpers of the view (static functions only)
class PDFAppEditContentViewHelper
{
public:
    PDFAppEditContentViewHelper() = delete;

    /// The registry of the commands of the application with its default shortcuts (a view without an application
    /// context: a test); built once in the GUI thread
    static const PDFAppCommandRegistry* getDefaultCommandRegistry()
    {
        static std::unique_ptr<PDFAppCommandRegistry> registry;
        if (!registry)
        {
            registry = std::make_unique<PDFAppCommandRegistry>();
            PDFAppCommands::registerBuiltinCommands(registry.get());
        }
        return registry.get();
    }

    /// The key sequence of a key event (no modifier of the keypad)
    static QKeySequence getSequence(const QKeyEvent* event)
    {
        return QKeySequence(QKeyCombination(event->modifiers() & ~Qt::KeypadModifier, Qt::Key(event->key())));
    }

    /// A modifier key alone
    static bool isModifierKey(int key)
    {
        return key == Qt::Key_Shift || key == Qt::Key_Control || key == Qt::Key_Alt || key == Qt::Key_Meta;
    }

    /// The angle of /Rotate in degrees (clockwise on the screen)
    static qreal getAngle(PageRotation rotation)
    {
        switch (rotation)
        {
            case PageRotation::Rotate90:  return 90.0;
            case PageRotation::Rotate180: return 180.0;
            case PageRotation::Rotate270: return 270.0;
            case PageRotation::None:
                break;
        }
        return 0.0;
    }
};

/// The label of the mode at the top left of the canvas (zadani_gui.md 4.15): a small pill with the text and an optional
/// icon before it (the frames of stage E3: icon 14 px, gap 6, the leading padding 10 instead of 12)
class PDFAppEditContentModeLabel : public QWidget
{
public:
    static constexpr int ICON_SIZE = 14;
    static constexpr int ICON_GAP = 6;

    explicit PDFAppEditContentModeLabel(QWidget* parent) :
        QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setFocusPolicy(Qt::NoFocus);
        hide();
    }

    void setText(const QString& text, const QString& iconName)
    {
        const QString icon = text.isEmpty() ? QString() : iconName;
        if (m_text == text && m_iconName == icon)
        {
            return;
        }
        m_text = text;
        m_iconName = icon;
        setAccessibleName(text);
        setVisible(!text.isEmpty());
        updateGeometry();
        adjustSize();
        update();
    }

    const QString& getText() const { return m_text; }
    const QString& getIconName() const { return m_iconName; }

    virtual QSize sizeHint() const override
    {
        const QFontMetrics metrics(PDFThemeFonts::getFont(PDFThemeFonts::Role::SmallMedium));
        const int icon = m_iconName.isEmpty() ? 0 : ICON_SIZE + ICON_GAP - 2;
        return QSize(metrics.horizontalAdvance(m_text) + 20 + icon, qMax(metrics.height(), icon > 0 ? ICON_SIZE : 0) + 8);
    }

protected:
    virtual void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF area = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        PDFStylePainter::fill(&painter, area, PDFStylePainter::Radii(area.height() * 0.5), PDFThemeColors::BgSurface);
        PDFStylePainter::strokeInside(&painter, QRectF(rect()), PDFStylePainter::Radii(height() * 0.5), PDFThemeColors::BorderDefault, 1.0);
        if (m_iconName.isEmpty())
        {
            PDFStylePainter::text(&painter, QRectF(rect()), Qt::AlignCenter, m_text, PDFThemeFonts::getFont(PDFThemeFonts::Role::SmallMedium), PDFStylePainter::color(PDFThemeColors::TextPrimary));
            return;
        }

        // The icon at the leading side, the text after it (mirrored for right-to-left)
        const QRect content = rect().adjusted(10, 0, -12, 0);
        const QRect icon(content.left(), (height() - ICON_SIZE) / 2, ICON_SIZE, ICON_SIZE);
        const QRect text(icon.right() + 1 + ICON_GAP, 0, qMax(0, content.right() - icon.right() - ICON_GAP), height());
        PDFThemeIcons::paint(&painter, QStyle::visualRect(layoutDirection(), rect(), icon), m_iconName, PDFStylePainter::color(PDFThemeColors::TextPrimary));
        PDFStylePainter::text(&painter, QRectF(QStyle::visualRect(layoutDirection(), rect(), text)), Qt::AlignVCenter | Qt::AlignLeading, m_text,
                              PDFThemeFonts::getFont(PDFThemeFonts::Role::SmallMedium), PDFStylePainter::color(PDFThemeColors::TextPrimary));
    }

private:
    QString m_text;
    QString m_iconName;
};

// ---------------------------------------------------------------- PDFAppEditContentView

PDFAppEditContentView::PDFAppEditContentView(PDFAppEditContentContext* context, QWidget* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_context(context)
{
    // Stage E6.5: the factory of the accessible interface of the canvas before anything asks for the interface of this
    // view (setAccessibleName below tells its change to an active assistive technology, which makes the interface)
    PDFAppEditContentAccessibleObjects::installFactory();

    setObjectName(QStringLiteral("editContentView"));
    setFocusPolicy(Qt::StrongFocus);
    setAcceptDrops(true);
    setDragMode(QGraphicsView::NoDrag);
    setTransformationAnchor(QGraphicsView::NoAnchor);
    setResizeAnchor(QGraphicsView::AnchorViewCenter);
    setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    setViewportUpdateMode(QGraphicsView::SmartViewportUpdate);
    setFrameShape(QFrame::NoFrame);
    viewport()->setMouseTracking(true);
    setAccessibleName(tr("Page canvas"));

    m_scene = new PDFAppEditContentScene(context, this);
    setScene(m_scene);

    // Stage E6.5: the holder of the accessible objects, after the scene (its slots run after the slots of the scene)
    m_accessibleObjects = new PDFAppEditContentAccessibleObjects(this, context);

    // The scroll range is the view's own (item 5): the rectangle of the scene (a child) grown by the margins
    connect(m_scene, &QGraphicsScene::sceneRectChanged, this, &PDFAppEditContentView::onSceneRectChanged);

    // Preview renders again 150 ms after the last change of its input (zadani_gui.md 4.15)
    m_previewTimer = new QTimer(this);
    m_previewTimer->setSingleShot(true);
    m_previewTimer->setInterval(PDFAppEditContentPreview::RENDER_DELAY);
    connect(m_previewTimer, &QTimer::timeout, this, &PDFAppEditContentView::requestPreview);

    if (context)
    {
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::pageChanged, this, &PDFAppEditContentView::onPageChanged);
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::containerChanged, this, &PDFAppEditContentView::onContainerChanged);
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::previewActiveChanged, this, &PDFAppEditContentView::onPreviewActiveChanged);
        PDFDeferredDeletion::connect(context->getPreview(), &PDFAppEditContentPreview::imageChanged, this, &PDFAppEditContentView::onPreviewImageChanged);
        PDFDeferredDeletion::connect(context->getOptions(), &PDFAppEditContentOptions::changed, this, &PDFAppEditContentView::onOptionChanged);
        PDFDeferredDeletion::connect(context->getToolController(), &PDFAppEditContentToolController::stateChanged, this, &PDFAppEditContentView::onToolStateChanged);
        PDFDeferredDeletion::connect(context->getToolController(), &PDFAppEditContentToolController::activeToolChanged, this, &PDFAppEditContentView::onActiveToolChanged);
        PDFDeferredDeletion::connect(context->getSelection(), &PDFAppEditContentSelection::changed, this, &PDFAppEditContentView::onSelectionChanged);
        m_shownPage = context->getPageIndex();
    }

    applyTransform();

    // Contract 9, item 3: the description tells the selection, the tool and the edited container from the start; the
    // mode of now is the one later changes are compared with
    m_modeKey = getModeKey();
    m_isModeKnown = context != nullptr;
    updateDescription();
}

PDFAppEditContentView::~PDFAppEditContentView()
{
    // Stage E6.5: the holder goes first, while the view is whole - it deletes the accessible interfaces of the objects
    // (the destructor of the owner; no child is being iterated here), and the interface of the canvas finds no holder
    // from now on
    delete std::exchange(m_accessibleObjects, nullptr);
}

PDFAppEditContentScene* PDFAppEditContentView::getContentScene() const
{
    return m_scene;
}

PDFAppEditContentAccessibleObjects* PDFAppEditContentView::getAccessibleObjects() const
{
    return m_accessibleObjects;
}

void PDFAppEditContentView::requestAccessibleTurn()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        queueAnnouncement();
    }
}

qreal PDFAppEditContentView::getDeviceScale() const
{
    // 1.0 = 100 %: one point of the page is 1/72 inch of the screen
    return qMax(1, logicalDpiX()) / 72.0;
}

PageRotation PDFAppEditContentView::getRotation() const
{
    const PDFDocument* document = m_context ? m_context->getSession()->getDocument() : nullptr;
    const PDFInteger pageIndex = m_context ? m_context->getPageIndex() : -1;
    if (document && pageIndex >= 0 && pageIndex < PDFInteger(document->getCatalog()->getPageCount()))
    {
        if (const PDFPage* page = document->getCatalog()->getPage(pageIndex))
        {
            return page->getPageRotation();
        }
    }
    return PageRotation::None;
}

void PDFAppEditContentView::applyTransform()
{
    // The page space (y up) -> the screen: the scale of the zoom with y flipped, then /Rotate clockwise
    const qreal scale = m_zoom * getDeviceScale();
    QTransform rotation;
    rotation.rotate(PDFAppEditContentViewHelper::getAngle(getRotation()));
    setTransform(QTransform::fromScale(scale, -scale) * rotation);
    updateSceneRectangle();
    if (m_scene)
    {
        m_scene->getSelectionItem()->updateGeometry();
    }
}

void PDFAppEditContentView::setOverlayMargins(int top, int bottom)
{
    top = qMax(0, top);
    bottom = qMax(0, bottom);
    if (m_overlayTop == top && m_overlayBottom == bottom)
    {
        return;
    }

    m_overlayTop = top;
    m_overlayBottom = bottom;
    updateSceneRectangle();
}

void PDFAppEditContentView::setRulerMargins(int leading, int top)
{
    leading = qMax(0, leading);
    top = qMax(0, top);
    if (m_rulerLeading == leading && m_rulerTop == top)
    {
        return;
    }

    m_rulerLeading = leading;
    m_rulerTop = top;
    updateSceneRectangle();
}

void PDFAppEditContentView::onSceneRectChanged(const QRectF& rectangle)
{
    Q_UNUSED(rectangle);
    updateSceneRectangle();
}

void PDFAppEditContentView::updateSceneRectangle()
{
    if (!m_scene || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // In the pixels of the screen (the transform of the view scales, flips and turns by /Rotate; it has no scroll), so
    // that "top" is the top of the screen for every /Rotate; back by the inverse (turns by 90 degrees map rectangles to
    // rectangles exactly)
    const QTransform matrix = transform();
    if (!matrix.isInvertible())
    {
        return;
    }

    const QRectF device = matrix.mapRect(m_scene->sceneRect());
    const qreal horizontal = viewport()->width() * 0.5;
    const qreal vertical = viewport()->height() * 0.5;
    // Stage E3: the strip of the ruler over the leading edge (the left one; the right one in a right-to-left layout)
    const bool isRightToLeft = layoutDirection() == Qt::RightToLeft;
    const qreal leading = isRightToLeft ? 0.0 : m_rulerLeading;
    const qreal trailing = isRightToLeft ? m_rulerLeading : 0.0;
    const QRectF grown = device.adjusted(-horizontal - leading, -vertical - m_overlayTop, horizontal + trailing, vertical + m_overlayBottom);
    const QRectF rectangle = matrix.inverted().mapRect(grown);
    if (!rectangle.isValid() || rectangle == sceneRect())
    {
        return;
    }

    // The visible part stays where it is (a new left / top edge of the range would shift it)
    const QPointF center = getVisibleCenter();
    setSceneRect(rectangle);
    centerOn(center);
}

qreal PDFAppEditContentView::getZoom() const
{
    return m_zoom;
}

void PDFAppEditContentView::setZoom(qreal zoom)
{
    const qreal bounded = qBound(MINIMUM_ZOOM, zoom, MAXIMUM_ZOOM);
    if (!std::isfinite(zoom))
    {
        return;
    }

    // A zoom, which was asked for, wins over the fit, which waits for the show of the view (a fit, which waits for the
    // paper of a page being loaded, stays)
    if (m_scene && !m_scene->getPaperRectangle().isEmpty())
    {
        m_isFitPending = false;
    }

    const QPointF center = getVisibleCenter();
    m_zoom = bounded;
    applyTransform();
    centerOn(center);

    // R6-18: Preview renders the new zoom also when no scroll value changed (the whole paper visible)
    schedulePreview();
    Q_EMIT viewChanged();
}

void PDFAppEditContentView::zoomIn()
{
    setZoom(m_zoom * ZOOM_STEP);
}

void PDFAppEditContentView::zoomOut()
{
    setZoom(m_zoom / ZOOM_STEP);
}

void PDFAppEditContentView::zoomActualSize()
{
    setZoom(1.0);
}

void PDFAppEditContentView::fit(bool isWidth, bool isHeight)
{
    const QRectF paper = m_scene ? m_scene->getPaperRectangle() : QRectF();
    if (paper.isEmpty())
    {
        return;
    }

    // The paper as it is shown (/Rotate by 90 or 270 swaps its sides)
    const PageRotation rotation = getRotation();
    const bool isSwapped = rotation == PageRotation::Rotate90 || rotation == PageRotation::Rotate270;
    const qreal width = (isSwapped ? paper.height() : paper.width()) * getDeviceScale();
    const qreal height = (isSwapped ? paper.width() : paper.height()) * getDeviceScale();
    // Stage E3: the strips of the rulers cover the top and the leading edge of the viewport (setRulerMargins): the
    // paper is fitted into the rest and centered there
    const qreal availableWidth = qMax(1, viewport()->width() - 2 * FIT_MARGIN - m_rulerLeading);
    const qreal availableHeight = qMax(1, viewport()->height() - 2 * FIT_MARGIN - m_rulerTop);
    qreal zoom = m_zoom;
    if (isWidth && isHeight)
    {
        zoom = qMin(availableWidth / width, availableHeight / height);
    }
    else if (isWidth)
    {
        zoom = availableWidth / width;
    }
    else if (isHeight)
    {
        zoom = availableHeight / height;
    }

    m_zoom = qBound(MINIMUM_ZOOM, zoom, MAXIMUM_ZOOM);
    applyTransform();

    // The center of the paper goes to the center of the part of the viewport without the strips: half of each strip
    // away from the center of the viewport (the transform of the view has no scroll: it maps the scene to pixels)
    QPointF center = paper.center();
    const QTransform matrix = transform();
    if ((m_rulerLeading > 0 || m_rulerTop > 0) && matrix.isInvertible())
    {
        const qreal shiftX = (layoutDirection() == Qt::RightToLeft ? -0.5 : 0.5) * m_rulerLeading;
        center = matrix.inverted().map(matrix.map(center) - QPointF(shiftX, 0.5 * m_rulerTop));
    }
    centerOn(center);
    schedulePreview();
    Q_EMIT viewChanged();
}

void PDFAppEditContentView::fitPage()
{
    fit(true, true);
}

void PDFAppEditContentView::fitPendingPage()
{
    if (!m_isFitPending || !m_scene || m_scene->getPaperRectangle().isEmpty())
    {
        return;
    }

    // A view, which is not shown yet, has the size of a new widget, not the one of the layout of the tool (the page would
    // stay at the smallest zoom): the page is fitted to the size the view has and once more when the view is shown
    fitPage();
    m_isFitPending = !isVisible();
}

void PDFAppEditContentView::fitWidth()
{
    fit(true, false);
}

void PDFAppEditContentView::fitHeight()
{
    fit(false, true);
}

qreal PDFAppEditContentView::getPixelSize() const
{
    return 1.0 / (m_zoom * getDeviceScale());
}

QPointF PDFAppEditContentView::getVisibleCenter() const
{
    // The exact middle (QRect::center of an even width is half a pixel to the left: each centerOn would move the view by
    // a pixel)
    return viewportTransform().inverted().map(QRectF(viewport()->rect()).center());
}

void PDFAppEditContentView::ensureVisible(const QRectF& sceneRectangle)
{
    BaseClass::ensureVisible(sceneRectangle, FIT_MARGIN, FIT_MARGIN);
}

QString PDFAppEditContentView::getZoomText() const
{
    return tr("%1 %").arg(PDFAppLocale::formatNumber(qRound(m_zoom * 100.0)));
}

void PDFAppEditContentView::retire()
{
    // The grab of the mouse and the cursor go, the timer stops; nothing is emitted
    m_isPanning = false;
    m_previewTimer->stop();
    if (QWidget::mouseGrabber() == viewport() || QWidget::mouseGrabber() == this)
    {
        QWidget::mouseGrabber()->releaseMouse();
    }
    viewport()->unsetCursor();

    // Stage E6.5: the accessible objects need nothing here - the canvas is not live from step 1 of the retire (every
    // child is not valid, every request is refused), step 8 removes the queued calls of the holder (a child of the
    // view) and the gate drops later ones; the destructor of the holder deletes the interfaces
}

void PDFAppEditContentView::loadCommandKeys()
{
    // The shortcuts of the commands of the scope Canvas, as the user has them (a database of the application), else the
    // defaults; read when the view gets the focus (the user may rebind them meanwhile in Settings)
    m_commandKeys.clear();
    m_isCommandKeysLoaded = true;

    const PDFDocumentToolGUI* gui = m_context ? m_context->getGUI() : nullptr;
    const PDFAppContext* appContext = gui ? gui->getContext() : nullptr;
    const PDFAppCommandRegistry* registry = appContext ? appContext->getCommandRegistry() : PDFAppEditContentViewHelper::getDefaultCommandRegistry();
    PDFAppCommandRegistry::UserShortcuts userShortcuts;
    if (appContext && appContext->getDatabase())
    {
        PDFDatabaseError error;
        userShortcuts = appContext->getShortcuts().getShortcuts(&error);
        if (error.isError())
        {
            userShortcuts.clear();
        }
    }

    // The keys, which really run a command (a key the user gave to another command runs that one)
    const std::map<QString, QList<QKeySequence>> activeShortcuts = registry->getActiveShortcuts(userShortcuts);
    for (const PDFAppCommand* command : registry->getCommands())
    {
        const auto it = activeShortcuts.find(command->id);
        if (command->scope != PDFAppCommandScope::Canvas || it == activeShortcuts.end())
        {
            continue;
        }
        for (const QKeySequence& shortcut : it->second)
        {
            if (!shortcut.isEmpty())
            {
                m_commandKeys.emplace_back(shortcut, command->id);
            }
        }
    }
}

QString PDFAppEditContentView::getCanvasCommand(const QKeyEvent* event) const
{
    if (!m_isCommandKeysLoaded)
    {
        const_cast<PDFAppEditContentView*>(this)->loadCommandKeys();
    }

    const QKeySequence sequence = PDFAppEditContentViewHelper::getSequence(event);
    for (const auto& item : m_commandKeys)
    {
        if (item.first == sequence)
        {
            return item.second;
        }
    }
    return QString();
}

bool PDFAppEditContentView::isRegistryKey(const QKeyEvent* event) const
{
    // The same keys as PDFAppEditContentToolController::keyPress takes: the unmodified key of a tool entry, which is no
    // mode of another tool, and a canvas key of an action entry (without Ctrl, Alt, Meta)
    const PDFAppEditContentRegistry* registry = m_context ? m_context->getRegistry() : nullptr;
    const Qt::KeyboardModifiers modifiers = event->modifiers() & ~Qt::KeypadModifier;
    if (!registry || (modifiers & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)))
    {
        return false;
    }

    if (modifiers == Qt::NoModifier)
    {
        const PDFAppEditContentToolEntry* entry = registry->findToolByKey(QKeySequence(event->key()));
        if (entry && entry->getPlace() != PDFAppEditContentToolEntry::Place::Mode)
        {
            return true;
        }
    }
    return registry->findActionByKey(PDFAppEditContentViewHelper::getSequence(event), PDFAppEditContentKeyScope::Canvas) != nullptr;
}

bool PDFAppEditContentView::isCanvasKey(const QKeyEvent* event) const
{
    if (!m_context || PDFDeferredDeletion::isRetired(this))
    {
        return false;
    }

    // A command of the application the tool answers now (Ctrl+A, Delete, ...): its action lives on the hidden canvas
    // of the document and never fires here (pe1_skeleton_notes.md 8.2)
    const QString command = getCanvasCommand(event);
    if (!command.isEmpty() && m_context->getApplicationCommandState(command) == PDFAppToolCommandState::Enabled)
    {
        return true;
    }

    // A key of a tool, of a canvas action, of the tools (arrows, Enter, Delete, Backspace): no shortcut of the
    // application, which the user rebound to a bare key, takes it
    const Qt::KeyboardModifiers modifiers = event->modifiers() & ~Qt::KeypadModifier;
    if (modifiers & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))
    {
        return false;
    }

    const PDFAppEditContentRegistry* registry = m_context->getRegistry();
    const QKeySequence sequence = PDFAppEditContentViewHelper::getSequence(event);
    if ((modifiers == Qt::NoModifier && registry->findToolByKey(QKeySequence(event->key()))) || registry->findActionByKey(sequence, PDFAppEditContentKeyScope::Canvas))
    {
        return true;
    }

    switch (event->key())
    {
        case Qt::Key_Left:
        case Qt::Key_Right:
        case Qt::Key_Up:
        case Qt::Key_Down:
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Delete:
        case Qt::Key_Backspace:
            return m_context->isEditingAllowed();

        default:
            break;
    }
    return false;
}

bool PDFAppEditContentView::event(QEvent* event)
{
    // Typing: the keys of the typing item are not shortcuts; Tab / Shift+Tab do nothing (zadani_gui.md 4.17: no
    // character, no walk of the objects; QGraphicsItem::sceneEvent would give them to the focus chain of the scene,
    // never to keyPressEvent of the item)
    if (PDFAppEditContentTypingItem* typingItem = m_scene && !PDFDeferredDeletion::isRetired(this) ? m_scene->getFocusedTypingItem() : nullptr)
    {
        if (event->type() == QEvent::ShortcutOverride && typingItem->isShortcutOverride(static_cast<QKeyEvent*>(event)))
        {
            event->accept();
            return true;
        }
        if (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease)
        {
            const int key = static_cast<QKeyEvent*>(event)->key();
            if (key == Qt::Key_Tab || key == Qt::Key_Backtab)
            {
                event->accept();
                return true;
            }
        }
    }

    if (event->type() == QEvent::ShortcutOverride && isCanvasKey(static_cast<QKeyEvent*>(event)))
    {
        event->accept();
        return true;
    }

    // R34-10: the canvas lives through a change of the language (the parts of the tool are built again, the view is
    // not): its name and its description are made in the new language (no signal, only the accessible texts)
    if (event->type() == QEvent::LanguageChange && !PDFDeferredDeletion::isRetired(this))
    {
        setAccessibleName(tr("Page canvas"));
        updateDescription();
    }
    return BaseClass::event(event);
}

void PDFAppEditContentView::keyPressEvent(QKeyEvent* event)
{
    PDFAppEditContentContext* context = m_context.data();
    if (!context || PDFDeferredDeletion::isRetired(this))
    {
        BaseClass::keyPressEvent(event);
        return;
    }

    if (PDFAppEditContentViewHelper::isModifierKey(event->key()))
    {
        context->getToolController()->modifiersChanged(event->modifiers());
        event->accept();
        return;
    }

    // Typing (stage E2): a routed command of the scope Canvas only when the active tool itself answers it (Ctrl+C,
    // Delete, ... of the characters), then the typing item - never the keys of the tools nor a command another entry
    // answers (R10-1: Home / End / Page Up / Page Down are the page commands of the application, while typing they move
    // the caret); Esc goes on (the tool and the shell end typing)
    if (PDFAppEditContentTypingItem* typingItem = m_scene ? m_scene->getFocusedTypingItem() : nullptr)
    {
        const QString command = getCanvasCommand(event);
        const PDFAppEditContentTool* tool = context->getToolController()->getActiveTool();
        const bool isToolCommand = !command.isEmpty() && tool && tool->getApplicationCommandState(command) != PDFAppToolCommandState::NotHandled;
        if (isToolCommand && context->handleApplicationCommand(command))
        {
            event->accept();
            return;
        }
        if (event->key() != Qt::Key_Escape)
        {
            // The last call: the item may run the code of typing
            event->accept();
            m_scene->sendEvent(typingItem, event);
            return;
        }

        // Esc: the tool, else the parents (the shell) - never the scene, whose focus item is the typing item. The
        // last call: the controller may close the tool.
        event->ignore();
        if (context->getToolController()->keyPress(event))
        {
            event->accept();
        }
        return;
    }

    // R6-6: the keys of the tool entries and the canvas keys of the action entries first - the tool's own keys win on
    // its canvas over the Canvas-scope shortcuts of the application (P = Preview, not view.fitPage). A key, which the
    // controller did not use (a tool key while the editing is not allowed), goes on to the commands of the application.
    const bool isRegistry = isRegistryKey(event);
    if (isRegistry)
    {
        QPointer<PDFAppEditContentView> guard(this);
        if (context->getToolController()->keyPress(event))
        {
            event->accept();
            return;
        }
        if (!guard || PDFDeferredDeletion::isRetired(this) || !m_context)
        {
            return;
        }
    }

    // A command of the application of the scope Canvas: handled from the event loop by the context
    const QString command = getCanvasCommand(event);
    if (!command.isEmpty() && context->handleApplicationCommand(command))
    {
        event->accept();
        return;
    }

    // The keys of the tools (the arrows, Enter, Delete; the controller may close the tool: nothing after it)
    if (!isRegistry && context->getToolController()->keyPress(event))
    {
        event->accept();
        return;
    }

    BaseClass::keyPressEvent(event);
}

void PDFAppEditContentView::keyReleaseEvent(QKeyEvent* event)
{
    if (m_context && PDFAppEditContentViewHelper::isModifierKey(event->key()))
    {
        m_context->getToolController()->modifiersChanged(event->modifiers());
        event->accept();
        return;
    }
    if (PDFAppEditContentTypingItem* typingItem = m_context && m_scene ? m_scene->getFocusedTypingItem() : nullptr)
    {
        if (event->key() != Qt::Key_Escape)
        {
            event->accept();
            m_scene->sendEvent(typingItem, event);
        }
        else
        {
            event->ignore();
        }
        return;
    }
    BaseClass::keyReleaseEvent(event);
}

void PDFAppEditContentView::mousePressEvent(QMouseEvent* event)
{
    setFocus(Qt::MouseFocusReason);

    // A press ends the focus ring of a move by the keyboard (the window forgot the move; contract 9, item 5), also when
    // it changes no selection
    if (m_scene)
    {
        m_scene->getSelectionItem()->updateGeometry();
    }

    // The middle button pans the view
    if (event->button() == Qt::MiddleButton)
    {
        m_isPanning = true;
        m_panPosition = event->position().toPoint();
        viewport()->setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }

    if (m_context)
    {
        const QPointF scenePoint = mapToScene(event->position().toPoint());
        QPointer<PDFAppEditContentView> guard(this);

        // Typing (stage E2): a press inside of the typed text is the typing item's (with its moves and its release); a
        // press outside ends typing first, then does what it does without typing
        if (PDFAppEditContentTypingItem* typingItem = m_scene && m_scene->isTyping() ? m_scene->getTypingItem() : nullptr)
        {
            if (typingItem->isTypingHit(scenePoint))
            {
                // The last call: the item may run the code of typing
                m_isTypingGesture = true;
                event->accept();
                typingItem->typingMousePress(event, scenePoint);
                return;
            }

            m_scene->endTyping();
            if (!guard || PDFDeferredDeletion::isRetired(this) || !m_context)
            {
                return;
            }
        }

        m_context->getToolController()->mousePress(event, scenePoint);
        if (guard && !PDFDeferredDeletion::isRetired(this))
        {
            updateCursor(scenePoint);
        }
    }
    event->accept();
}

void PDFAppEditContentView::mouseMoveEvent(QMouseEvent* event)
{
    if (m_isPanning)
    {
        const QPoint position = event->position().toPoint();
        const QPoint delta = position - m_panPosition;
        m_panPosition = position;
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
        event->accept();
        return;
    }

    if (m_isTypingGesture)
    {
        // The drag of a press inside of the typed text (typing may have ended meanwhile: nothing then)
        PDFAppEditContentTypingItem* typingItem = m_scene && m_scene->isTyping() ? m_scene->getTypingItem() : nullptr;
        m_isTypingGesture = typingItem != nullptr && event->buttons() != Qt::NoButton;
        event->accept();
        if (typingItem)
        {
            // The last call: the item may run the code of typing
            typingItem->typingMouseMove(event, mapToScene(event->position().toPoint()));
        }
        return;
    }

    if (m_context)
    {
        const QPointF scenePoint = mapToScene(event->position().toPoint());
        QPointer<PDFAppEditContentView> guard(this);
        m_context->getToolController()->mouseMove(event, scenePoint);
        if (guard && !PDFDeferredDeletion::isRetired(this))
        {
            updateCursor(scenePoint);
        }
    }
    event->accept();
}

void PDFAppEditContentView::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::MiddleButton && m_isPanning)
    {
        m_isPanning = false;
        viewport()->unsetCursor();
        event->accept();
        return;
    }

    if (m_isTypingGesture)
    {
        // The release of a press inside of the typed text (the last button up ends the gesture)
        PDFAppEditContentTypingItem* typingItem = m_scene && m_scene->isTyping() ? m_scene->getTypingItem() : nullptr;
        m_isTypingGesture = typingItem != nullptr && event->buttons() != Qt::NoButton;
        event->accept();
        if (typingItem)
        {
            // The last call: the item may run the code of typing
            typingItem->typingMouseRelease(event, mapToScene(event->position().toPoint()));
        }
        return;
    }

    if (m_context)
    {
        const QPointF scenePoint = mapToScene(event->position().toPoint());
        QPointer<PDFAppEditContentView> guard(this);
        m_context->getToolController()->mouseRelease(event, scenePoint);
        if (guard && !PDFDeferredDeletion::isRetired(this))
        {
            updateCursor(scenePoint);
        }
    }
    event->accept();
}

void PDFAppEditContentView::mouseDoubleClickEvent(QMouseEvent* event)
{
    event->accept();
    if (!m_context || event->button() != Qt::LeftButton)
    {
        return;
    }

    // Typing (stage E2): a double click inside of the typed text is the typing item's (a word); outside typing ends,
    // then the double click does what it does without typing
    const QPointF scenePoint = mapToScene(event->position().toPoint());
    if (PDFAppEditContentTypingItem* typingItem = m_scene && m_scene->isTyping() ? m_scene->getTypingItem() : nullptr)
    {
        if (typingItem->isTypingHit(scenePoint))
        {
            // The last call: the item may run the code of typing
            m_isTypingGesture = true;
            typingItem->typingMouseDoubleClick(event, scenePoint);
            return;
        }

        QPointer<PDFAppEditContentView> guard(this);
        m_scene->endTyping();
        if (!guard || PDFDeferredDeletion::isRetired(this) || !m_context)
        {
            return;
        }
    }

    // The last call: the controller may close the tool
    m_context->getToolController()->mouseDoubleClick(event, scenePoint);
}

void PDFAppEditContentView::wheelEvent(QWheelEvent* event)
{
    // Ctrl + wheel zooms around the pointer (the point of the page under it stays), the wheel alone scrolls
    if (event->modifiers().testFlag(Qt::ControlModifier))
    {
        const int delta = event->angleDelta().y();
        if (delta != 0)
        {
            const QPoint position = event->position().toPoint();
            const QPointF anchor = mapToScene(position);
            const qreal zoom = m_zoom * std::pow(ZOOM_STEP, qreal(delta) / qreal(QWheelEvent::DefaultDeltasPerStep));
            m_zoom = qBound(MINIMUM_ZOOM, zoom, MAXIMUM_ZOOM);
            applyTransform();

            // The anchor back under the pointer
            const QPointF moved = mapFromScene(anchor);
            horizontalScrollBar()->setValue(horizontalScrollBar()->value() + qRound(moved.x() - position.x()));
            verticalScrollBar()->setValue(verticalScrollBar()->value() + qRound(moved.y() - position.y()));
            schedulePreview();
            Q_EMIT viewChanged();
        }
        event->accept();
        return;
    }
    BaseClass::wheelEvent(event);
}

void PDFAppEditContentView::focusInEvent(QFocusEvent* event)
{
    BaseClass::focusInEvent(event);
    loadCommandKeys();
    if (m_scene)
    {
        m_scene->getSelectionItem()->updateGeometry();
    }

    // Stage E6.5: the turn tells the focus of the key object (only with a client; nothing is sent here)
    if (m_accessibleObjects && m_accessibleObjects->viewFocusChanged(true))
    {
        requestAccessibleTurn();
    }
}

void PDFAppEditContentView::focusOutEvent(QFocusEvent* event)
{
    BaseClass::focusOutEvent(event);
    if (m_scene)
    {
        m_scene->getSelectionItem()->updateGeometry();
    }
    if (m_accessibleObjects)
    {
        m_accessibleObjects->viewFocusChanged(false);
    }
}

void PDFAppEditContentView::contextMenuEvent(QContextMenuEvent* event)
{
    // The menu of the selection (P12 opens it by popup); opened by the keyboard (Shift+F10, the menu key: the platform
    // sends the event with the reason Keyboard to the focus widget) at the selection (contract 9, item 4)
    if (m_context && m_context->isEditingAllowed())
    {
        const QPoint position = event->reason() == QContextMenuEvent::Mouse ? event->globalPos() : viewport()->mapToGlobal(getKeyboardMenuPoint());
        m_context->requestContextMenu(QString::fromLatin1(PDFAppEditContentMenuIds::CONTEXT), position);
    }
    event->accept();
}

QPoint PDFAppEditContentView::getKeyboardMenuPoint() const
{
    const QRect area = viewport()->rect();
    const QRectF selection = m_scene && m_context && !m_context->getSelection()->isEmpty() ? m_scene->getSelectionItem()->getHandleBox() : QRectF();
    if (!selection.isNull())
    {
        // The middle of the part of the selection, which is visible; the selection out of the view: the middle of the view
        const QRect shown = mapFromScene(selection).boundingRect().intersected(area);
        if (!shown.isEmpty())
        {
            return shown.center();
        }
    }
    return area.center();
}

void PDFAppEditContentView::resizeEvent(QResizeEvent* event)
{
    BaseClass::resizeEvent(event);
    updateSceneRectangle();
    fitPendingPage();
    schedulePreview();
    Q_EMIT viewChanged();
}

void PDFAppEditContentView::showEvent(QShowEvent* event)
{
    // The view has its real size now (the pending resize comes before the show)
    BaseClass::showEvent(event);
    fitPendingPage();
}

void PDFAppEditContentView::scrollContentsBy(int dx, int dy)
{
    BaseClass::scrollContentsBy(dx, dy);
    schedulePreview();
    Q_EMIT viewChanged();
}

bool PDFAppEditContentView::focusNextPrevChild(bool next)
{
    // Tab / Shift+Tab walk through the objects of the page (zadani_gui.md 4.20) - the objects a click selects (the
    // leaves at any depth, owner 2026-11-28); past the last one the focus leaves the canvas as usual (no trap of the
    // keyboard)
    PDFAppEditContentContext* context = m_context.data();
    if (!context || !hasFocus() || !m_scene || !context->isEditingAllowed())
    {
        return BaseClass::focusNextPrevChild(next);
    }

    // A mode, which walks its own parts by Tab (the nodes of a path), takes it first; the controller may close the tool,
    // nothing of the view after it. Past its last part (before its first one) the focus leaves the canvas: the mode and
    // the selection stay (no walk of the objects, which would end the mode)
    if (PDFAppEditContentToolController* controller = context->getToolController(); controller && controller->getActiveTool())
    {
        QKeyEvent key(QEvent::KeyPress, next ? Qt::Key_Tab : Qt::Key_Backtab, next ? Qt::NoModifier : Qt::ShiftModifier);
        if (controller->getActiveTool()->keyPress(&key))
        {
            return true;
        }
        if (controller->getActiveTool() && controller->getActiveTool()->hasOwnTabWalk())
        {
            return BaseClass::focusNextPrevChild(next);
        }
    }

    const std::vector<PDFContentNodeReference> nodes = m_scene->getSelectableLeaves();
    PDFAppEditContentSelection* selection = context->getSelection();
    const auto current = std::find(nodes.cbegin(), nodes.cend(), selection->getKeyNode());
    PDFInteger index = current != nodes.cend() ? PDFInteger(current - nodes.cbegin()) + (next ? 1 : -1) : (next ? 0 : PDFInteger(nodes.size()) - 1);
    if (index < 0 || index >= PDFInteger(nodes.size()))
    {
        selection->clear();
        return BaseClass::focusNextPrevChild(next);
    }

    const PDFContentNodeReference node = nodes[size_t(index)];
    QPointer<PDFAppEditContentView> guard(this);
    selection->setNode(node);
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        const QRectF box = PDFAppEditContentGeometryHelper::getPageBoundingBox(m_context.data(), node);
        if (!box.isNull())
        {
            ensureVisible(box);
        }
    }
    return true;
}

void PDFAppEditContentView::dragEnterEvent(QDragEnterEvent* event)
{
    const PDFAppEditContentContext* context = m_context.data();
    if (context && context->isEditingAllowed())
    {
        for (const PDFAppEditContentDropEntry* entry : context->getRegistry()->getDrops())
        {
            if (entry->canDrop(event->mimeData()))
            {
                event->acceptProposedAction();
                return;
            }
        }
    }
    event->ignore();
}

void PDFAppEditContentView::dragMoveEvent(QDragMoveEvent* event)
{
    const PDFAppEditContentContext* context = m_context.data();
    if (context && context->isEditingAllowed())
    {
        for (const PDFAppEditContentDropEntry* entry : context->getRegistry()->getDrops())
        {
            if (entry->canDrop(event->mimeData()))
            {
                event->acceptProposedAction();
                return;
            }
        }
    }
    event->ignore();
}

void PDFAppEditContentView::dropEvent(QDropEvent* event)
{
    // The first drop entry, which can take the data, at the point of the page (it changes the model from the event loop)
    PDFAppEditContentContext* context = m_context.data();
    if (context && context->isEditingAllowed())
    {
        const QPointF pagePoint = mapToScene(event->position().toPoint());
        for (const PDFAppEditContentDropEntry* entry : context->getRegistry()->getDrops())
        {
            if (entry->canDrop(event->mimeData()))
            {
                if (entry->drop(context, event->mimeData(), pagePoint))
                {
                    event->acceptProposedAction();
                    return;
                }
                break;
            }
        }
    }
    event->ignore();
}

void PDFAppEditContentView::updateCursor(const QPointF& scenePoint)
{
    if (m_isPanning || !m_context)
    {
        return;
    }
    viewport()->setCursor(m_context->getToolController()->getCursor(scenePoint));
}

void PDFAppEditContentView::onPageChanged()
{
    // The view of the old page is kept until the tool closes; the new page gets its own one (or a fit)
    if (m_shownPage >= 0)
    {
        m_pageViews[m_shownPage] = PageView{ m_zoom, getVisibleCenter() };
    }
    m_shownPage = m_context ? m_context->getPageIndex() : -1;

    const auto it = m_pageViews.find(m_shownPage);
    if (it != m_pageViews.end())
    {
        m_zoom = it->second.zoom;
        applyTransform();
        centerOn(it->second.center);
        m_isFitPending = false;
        Q_EMIT viewChanged();
    }
    else
    {
        m_isFitPending = true;
        applyTransform();
        fitPendingPage();
    }
    schedulePreview();
}

void PDFAppEditContentView::onContainerChanged()
{
    fitPendingPage();
    checkModeChange();
}

void PDFAppEditContentView::onPreviewActiveChanged(bool isActive)
{
    if (isActive)
    {
        requestPreview();
    }
    else
    {
        m_previewTimer->stop();
    }
    viewport()->update();
    checkModeChange();
}

void PDFAppEditContentView::onPreviewImageChanged()
{
    if (m_scene)
    {
        m_scene->update();
    }
}

void PDFAppEditContentView::onOptionChanged(const QString& name)
{
    if (name == QLatin1String(PDFAppEditContentOptions::PREVIEW_OVERPRINT) || name == QLatin1String(PDFAppEditContentOptions::PREVIEW_ANNOTATIONS) ||
        name == QLatin1String(PDFAppEditContentOptions::PREVIEW_PAPER_COLOR))
    {
        schedulePreview();
    }
}

void PDFAppEditContentView::onToolStateChanged()
{
    if (m_context && viewport()->underMouse())
    {
        updateCursor(mapToScene(viewport()->mapFromGlobal(QCursor::pos())));
    }
    checkModeChange();
}

void PDFAppEditContentView::onSelectionChanged()
{
    // One announcement per turn of the event loop (Select All, a rubber band and the pruning after a command change the
    // selection more times in one turn; nothing per item - the description is built once, from the event loop)
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    m_isSelectionAnnounced = true;
    m_isSelectionChanged = true;
    queueAnnouncement();
}

void PDFAppEditContentView::announce(const QString& text)
{
    // R10-8: the same one event per turn as the selection (the last request of the turn wins over the selection)
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    m_requestedAnnouncement = text;
    m_isSelectionAnnounced = true;
    queueAnnouncement();
}

void PDFAppEditContentView::queueAnnouncement()
{
    // The view is the context object of the queued call: a view deleted meanwhile drops it
    if (!m_isAnnouncementQueued)
    {
        m_isAnnouncementQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppEditContentView::onAnnouncementQueued, Qt::QueuedConnection);
    }
}

QString PDFAppEditContentView::getModeKey() const
{
    const PDFAppEditContentContext* context = m_context.data();
    if (!context)
    {
        return QString();
    }

    // The tool, Preview and the levels of the isolation (the node of each level and its name); a few short strings
    QString key = context->getToolController()->getActiveToolId();
    key += context->isPreviewActive() ? QLatin1String("|preview") : QLatin1String("|edit");
    for (const PDFAppEditContentIsolationLevel& level : context->getIsolationPath())
    {
        key += QLatin1Char('|') + QString::number(level.root.node.value) + QLatin1Char(':') + level.title;
    }
    return key;
}

void PDFAppEditContentView::checkModeChange()
{
    if (!m_context || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The description follows at once; the announcement from the event loop (one per turn)
    const QString key = getModeKey();
    const bool isChanged = m_isModeKnown && key != m_modeKey;
    const bool isFirst = !m_isModeKnown;
    m_modeKey = key;
    m_isModeKnown = true;
    if (isChanged)
    {
        m_isModeAnnounced = true;
        queueAnnouncement();
    }
    if (isChanged || isFirst)
    {
        updateDescription();
    }
}

void PDFAppEditContentView::onActiveToolChanged(const QString& toolId)
{
    Q_UNUSED(toolId);
    checkModeChange();
}

QString PDFAppEditContentView::updateDescription()
{
    // Stage E6.5: the property carries the sentence of a complex page too (only the selected objects are listed); the
    // announcements do not - the description of the selection is returned for them
    const QString selectionDescription = PDFAppEditContentAccessibility::getSelectionDescription(m_context.data());
    const QString description = PDFAppEditContentAccessibility::getCanvasDescription(m_context.data(), selectionDescription);
    if (description != accessibleDescription())
    {
        // QWidget tells the change to the assistive technologies itself (QAccessible::DescriptionChanged)
        setAccessibleDescription(description);
    }
    return selectionDescription;
}

void PDFAppEditContentView::onAnnouncementQueued()
{
    m_isAnnouncementQueued = false;
    const QString requested = std::exchange(m_requestedAnnouncement, QString());
    const bool isSelection = std::exchange(m_isSelectionAnnounced, false);
    const bool isSelectionChanged = std::exchange(m_isSelectionChanged, false);
    const bool isMode = std::exchange(m_isModeAnnounced, false);
    if (!m_context || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Contract 9, item 3: the description first (it is current also when nothing is announced); then one text - a
    // requested text of a part of the canvas (announce), else the status text of a changed mode, else the description.
    // Stage E6.5: a handler of an event of an assistive technology (the description, an event of an accessible object,
    // the announcement) may close the tool or delete the view - the turn ends then.
    const QPointer<PDFAppEditContentView> guard(this);
    const QString description = updateDescription();
    if (!guard || !m_context || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Stage E6.5: the events of the accessible objects of this turn (the list, the selection, the names, typing, the
    // focus), before the announcement
    const bool isFocusSent = m_accessibleObjects->sendEvents(isSelectionChanged);
    if (!guard || !m_context || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const PDFAppEditContentContext* context = m_context.data();
    QString text;
    bool isAnnounced = true;
    if (!requested.isEmpty())
    {
        text = requested;
    }
    else if (isMode)
    {
        // The status bar of the mode; where it says nothing of the tool (empty, or the general text of every tool: the
        // name of the document and its size) the description
        const PDFDocumentToolGUI* gui = context->getGUI();
        const QString status = gui ? gui->getStatusText() : QString();
        const bool isGeneral = status.isEmpty() || status == gui->PDFDocumentToolGUI::getStatusText();
        text = isGeneral ? description : status;
    }
    else if (isSelection)
    {
        // Stage E6.5 (the owner's decision 5, no double reading): the Focus event of the child of the one selected
        // object was sent in this turn - a screen reader reads its name; the same words are not announced again
        text = description;
        isAnnounced = !(isFocusSent && context->getSelection()->getNodes().size() == 1);
    }
    else
    {
        isAnnounced = false;
    }

    if (isAnnounced)
    {
        // One event: the announcement (the changed description is told by QWidget, a property, not a second announcement)
        m_announcementText = text;
        ++m_announcementCount;

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        if (QAccessible::isActive())
        {
            QAccessibleAnnouncementEvent announcement(this, text);
            QAccessible::updateAccessibility(&announcement);
            if (!guard || PDFDeferredDeletion::isRetired(this))
            {
                return;
            }
        }
#endif
    }

    // Stage E6.5: the end of the turn - the interfaces of the objects, which are gone, are deleted (from the event
    // loop; nothing of the view is touched afterwards)
    m_accessibleObjects->deleteDeadInterfaces();
}

void PDFAppEditContentView::schedulePreview()
{
    if (m_context && m_context->isPreviewActive() && !PDFDeferredDeletion::isRetired(this))
    {
        m_previewTimer->start();
    }
}

PDFAppEditContentPreviewRequest PDFAppEditContentView::getPreviewRequest() const
{
    PDFAppEditContentPreviewRequest request;
    const QRectF paper = m_scene ? m_scene->getPaperRectangle() : QRectF();
    if (!m_context || paper.isEmpty())
    {
        return request;
    }

    // The visible part of the paper at the resolution of the screen
    const QRectF visible = mapToScene(viewport()->rect()).boundingRect().intersected(paper);
    if (visible.isEmpty())
    {
        return request;
    }

    const qreal scale = m_zoom * getDeviceScale() * devicePixelRatioF();
    const PageRotation rotation = getRotation();
    const bool isSwapped = rotation == PageRotation::Rotate90 || rotation == PageRotation::Rotate270;
    qreal width = (isSwapped ? visible.height() : visible.width()) * scale;
    qreal height = (isSwapped ? visible.width() : visible.height()) * scale;
    const qreal pixels = width * height;
    if (pixels > qreal(PDFAppEditContentPreview::MAXIMUM_PIXELS))
    {
        const qreal factor = std::sqrt(qreal(PDFAppEditContentPreview::MAXIMUM_PIXELS) / pixels);
        width *= factor;
        height *= factor;
    }

    const PDFAppEditContentOptions* options = m_context->getOptions();
    request.pageIndex = m_context->getPageIndex();
    request.pageRectangle = visible;
    request.imageSize = QSize(qMax(1, qRound(width)), qMax(1, qRound(height)));
    request.isOverprintSimulated = options->getBool(QString::fromLatin1(PDFAppEditContentOptions::PREVIEW_OVERPRINT));
    request.isAnnotationsShown = options->getBool(QString::fromLatin1(PDFAppEditContentOptions::PREVIEW_ANNOTATIONS));
    const QColor paperColor(options->getValue(QString::fromLatin1(PDFAppEditContentOptions::PREVIEW_PAPER_COLOR)).toString());
    request.paperColor = paperColor.isValid() ? paperColor : QColor(Qt::white);
    return request;
}

void PDFAppEditContentView::requestPreview()
{
    if (!m_context || !m_context->isPreviewActive() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const PDFAppEditContentPreviewRequest request = getPreviewRequest();
    if (request.pageIndex >= 0)
    {
        m_context->getPreview()->render(request);
    }
}

// ---------------------------------------------------------------- PDFAppEditContentCanvas

PDFAppEditContentCanvas::PDFAppEditContentCanvas(PDFAppEditContentContext* context, QWidget* parent) :
    BaseClass(parent),
    m_context(context)
{
    setObjectName(QStringLiteral("editContentCanvas"));

    // The rulers around the view (canvas widget entries), the view in the middle
    QGridLayout* layout = new QGridLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_view = new PDFAppEditContentView(context, this);
    layout->addWidget(m_view, 1, 1);
    layout->setRowStretch(1, 1);
    layout->setColumnStretch(1, 1);
    m_view->installEventFilter(this);

    m_modeLabel = new PDFAppEditContentModeLabel(this);

    if (context)
    {
        for (const PDFAppEditContentCanvasWidgetEntry* entry : context->getRegistry()->getCanvasWidgets())
        {
            QWidget* widget = entry->createWidget(context, this);
            if (!widget)
            {
                continue;
            }

            widget->setParent(this);
            m_entryWidgets.emplace_back(entry->getId(), widget);
            switch (entry->getPlace())
            {
                // Stage E3 (the frame -grid-rulers): the rulers are strips over the edges of the view, placed by
                // layoutOverlays - not cells of the layout, the view keeps the whole canvas. The first entry of a
                // place is the ruler; a second one stays an unplaced child.
                case PDFAppEditContentCanvasWidgetEntry::Place::TopRuler:
                    if (!m_topRuler)
                    {
                        m_topRuler = widget;
                        widget->installEventFilter(this);
                    }
                    break;
                case PDFAppEditContentCanvasWidgetEntry::Place::LeftRuler:
                    if (!m_leftRuler)
                    {
                        m_leftRuler = widget;
                        widget->installEventFilter(this);
                    }
                    break;
                case PDFAppEditContentCanvasWidgetEntry::Place::RulerCorner:
                    if (!m_rulerCorner)
                    {
                        m_rulerCorner = widget;
                        widget->installEventFilter(this);
                    }
                    break;
                case PDFAppEditContentCanvasWidgetEntry::Place::TopBar:
                    m_topBars.push_back(widget);
                    widget->installEventFilter(this);
                    break;
                case PDFAppEditContentCanvasWidgetEntry::Place::FloatingPanel:
                    m_floatingPanels.push_back(widget);
                    widget->installEventFilter(this);
                    break;
            }
        }

        PDFDeferredDeletion::connect(context->getToolController(), &PDFAppEditContentToolController::stateChanged, this, &PDFAppEditContentCanvas::onToolStateChanged);
        PDFDeferredDeletion::connect(context->getToolController(), &PDFAppEditContentToolController::activeToolChanged, this, &PDFAppEditContentCanvas::onToolStateChanged);
        context->setCanvas(this);
    }

    onToolStateChanged();
}

PDFAppEditContentCanvas::~PDFAppEditContentCanvas()
{
    // The children are deleted after this body: no event of a child being deleted reaches the filter
    if (m_view)
    {
        m_view->removeEventFilter(this);
    }
    if (QWidget* notice = m_noticeWidget.data())
    {
        notice->removeEventFilter(this);
    }
    for (const QPointer<QWidget>& widget : m_topBars)
    {
        if (widget)
        {
            widget->removeEventFilter(this);
        }
    }
    for (const QPointer<QWidget>& widget : m_floatingPanels)
    {
        if (widget)
        {
            widget->removeEventFilter(this);
        }
    }
    for (const QPointer<QWidget>& widget : { m_topRuler, m_leftRuler, m_rulerCorner })
    {
        if (widget)
        {
            widget->removeEventFilter(this);
        }
    }
    m_view = nullptr;
}

PDFAppEditContentView* PDFAppEditContentCanvas::getView() const
{
    return m_view;
}

PDFAppEditContentScene* PDFAppEditContentCanvas::getScene() const
{
    return m_view ? m_view->getContentScene() : nullptr;
}

QWidget* PDFAppEditContentCanvas::getEntryWidget(const QString& entryId) const
{
    for (const auto& item : m_entryWidgets)
    {
        if (item.first == entryId)
        {
            return item.second.data();
        }
    }
    return nullptr;
}

void PDFAppEditContentCanvas::setNoticeWidget(QWidget* widget)
{
    if (m_noticeWidget == widget)
    {
        return;
    }

    if (QWidget* previous = m_noticeWidget.data())
    {
        m_noticeWidget = nullptr;
        previous->removeEventFilter(this);
        PDFDeferredDeletion::retire(previous);
    }

    m_noticeWidget = widget;
    if (widget)
    {
        widget->setParent(this);
        widget->installEventFilter(this);
        widget->show();
        widget->raise();
    }
    layoutOverlays();
}

QWidget* PDFAppEditContentCanvas::getNoticeWidget() const
{
    return m_noticeWidget.data();
}

QString PDFAppEditContentCanvas::getModeLabelText() const
{
    return static_cast<const PDFAppEditContentModeLabel*>(m_modeLabel)->getText();
}

QString PDFAppEditContentCanvas::getModeLabelIconName() const
{
    return static_cast<const PDFAppEditContentModeLabel*>(m_modeLabel)->getIconName();
}

void PDFAppEditContentCanvas::onToolStateChanged()
{
    const PDFAppEditContentToolController* controller = m_context ? m_context->getToolController() : nullptr;
    static_cast<PDFAppEditContentModeLabel*>(m_modeLabel)->setText(controller ? controller->getModeLabel() : QString(), controller ? controller->getModeIconName() : QString());
    layoutOverlays();
}

bool PDFAppEditContentCanvas::eventFilter(QObject* watched, QEvent* event)
{
    // The view changed its geometry, an overlay its size hint or its visibility: the overlays are placed again
    switch (event->type())
    {
        case QEvent::Resize:
        case QEvent::Move:
        case QEvent::Show:
        case QEvent::Hide:
        case QEvent::LayoutRequest:
            if (watched == m_view || watched == m_noticeWidget.data() || event->type() != QEvent::Move)
            {
                layoutOverlays();
            }
            break;

        default:
            break;
    }
    return BaseClass::eventFilter(watched, event);
}

void PDFAppEditContentCanvas::resizeEvent(QResizeEvent* event)
{
    BaseClass::resizeEvent(event);
    layoutOverlays();
}

void PDFAppEditContentCanvas::layoutOverlays()
{
    if (!m_view || !m_modeLabel)
    {
        return;
    }

    // From the top: the rulers over the top and the leading edge (stage E3), the bar of the group over the top edge
    // below the ruler, the mode label below it at the left, the floating panels at the top trailing corner; the notice
    // at the bottom edge (zadani_gui.md 4.15: "the order from the top: ruler, bar, label")
    const QRect viewArea = m_view->geometry();
    const int margin = OVERLAY_MARGIN;

    // The rulers are strips over the view (the frame -grid-rulers), which is not made smaller. A ruler, which is
    // hidden or has no size hint, takes no room; the corner square exists only between two shown rulers.
    QWidget* topRuler = m_topRuler.data();
    QWidget* leftRuler = m_leftRuler.data();
    QWidget* rulerCorner = m_rulerCorner.data();
    const int rulerTop = (topRuler && !topRuler->isHidden() && !topRuler->sizeHint().isEmpty()) ? qMin(topRuler->sizeHint().height(), viewArea.height()) : 0;
    const int rulerLeading = (leftRuler && !leftRuler->isHidden() && !leftRuler->sizeHint().isEmpty()) ? qMin(leftRuler->sizeHint().width(), viewArea.width()) : 0;
    if (rulerTop > 0)
    {
        topRuler->setGeometry(QStyle::visualRect(layoutDirection(), viewArea, QRect(viewArea.left() + rulerLeading, viewArea.top(), viewArea.width() - rulerLeading, rulerTop)));
        topRuler->raise();
    }
    if (rulerLeading > 0)
    {
        leftRuler->setGeometry(QStyle::visualRect(layoutDirection(), viewArea, QRect(viewArea.left(), viewArea.top() + rulerTop, rulerLeading, viewArea.height() - rulerTop)));
        leftRuler->raise();
    }
    if (rulerCorner)
    {
        const bool isCornerShown = rulerTop > 0 && rulerLeading > 0 && !rulerCorner->isHidden();
        if (isCornerShown)
        {
            rulerCorner->setGeometry(QStyle::visualRect(layoutDirection(), viewArea, QRect(viewArea.left(), viewArea.top(), rulerLeading, rulerTop)));
            rulerCorner->raise();
        }
        else if (rulerTop == 0 || rulerLeading == 0)
        {
            // Out of the way of the pointer, while a ruler is missing (its own visibility stays its own)
            rulerCorner->setGeometry(QRect(viewArea.topLeft(), QSize(0, 0)));
        }
    }

    // The other overlays lie in the part of the view the rulers leave
    const QRect area = QStyle::visualRect(layoutDirection(), viewArea, QRect(viewArea.left() + rulerLeading, viewArea.top() + rulerTop,
                                                                             viewArea.width() - rulerLeading, viewArea.height() - rulerTop));
    int top = area.top();
    for (const QPointer<QWidget>& bar : m_topBars)
    {
        if (bar && !bar->sizeHint().isEmpty())
        {
            const int height = bar->sizeHint().height();
            bar->setGeometry(area.left(), top, area.width(), height);
            bar->show();
            bar->raise();
            top += height;
        }
        else if (bar)
        {
            bar->hide();
        }
    }

    // The overlays over the top edge, which the scroll range of the view grows by (zadani_gui.md 4.15): the bars, and
    // below them the mode label and the floating panels shown with their margins
    int overlayTop = top - area.top();
    int overlayBelowBars = 0;
    if (m_modeLabel->isVisibleTo(this) || !getModeLabelText().isEmpty())
    {
        const QSize size = m_modeLabel->sizeHint();
        const QRect rectangle(area.left() + margin, top + margin, qMin(size.width(), qMax(0, area.width() - 2 * margin)), size.height());
        m_modeLabel->setGeometry(QStyle::visualRect(layoutDirection(), area, rectangle));
        m_modeLabel->raise();
        if (!getModeLabelText().isEmpty())
        {
            overlayBelowBars = qMax(overlayBelowBars, 2 * margin + size.height());
        }
    }

    for (const QPointer<QWidget>& panel : m_floatingPanels)
    {
        if (panel)
        {
            const QSize size = panel->sizeHint().boundedTo(QSize(qMax(0, area.width() - 2 * margin), qMax(0, area.height() - 2 * margin)));
            const QRect rectangle(area.right() - margin - size.width() + 1, top + margin, size.width(), size.height());
            panel->setGeometry(QStyle::visualRect(layoutDirection(), area, rectangle));
            panel->raise();
            if (panel->isVisibleTo(this))
            {
                overlayBelowBars = qMax(overlayBelowBars, 2 * margin + size.height());
            }
        }
    }
    overlayTop += overlayBelowBars;

    int overlayBottom = 0;
    if (QWidget* notice = m_noticeWidget.data())
    {
        const int width = qMax(0, area.width() - 2 * margin);
        const int height = notice->hasHeightForWidth() ? notice->heightForWidth(width) : notice->sizeHint().height();
        notice->setGeometry(area.left() + margin, area.bottom() - margin - height + 1, width, qMax(0, height));
        notice->raise();
        if (notice->isVisibleTo(this) && height > 0)
        {
            overlayBottom = 2 * margin + height;
        }
    }

    // Last: the view may scroll (its slots of viewChanged run). The top ruler is a part of the top margin (overlayTop
    // is measured from the top of the area below it).
    m_view->setRulerMargins(rulerLeading, rulerTop);
    m_view->setOverlayMargins(overlayTop + rulerTop, overlayBottom);
}

}   // namespace pdf

#include "moc_pdfappeditcontentview.cpp"
