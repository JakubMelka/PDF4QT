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

// Edit Content, stage E5: the reading order on the canvas. The contract (10) is the head comment of
// pdfappeditcontentreadingorder.h; the texts and measures of the frame -structure-reading-order: pe5_figma_texts.md,
// section 3.

#include "pdfappeditcontentreadingorder.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontentview.h"
#include "pdfapplocale.h"
#include "pdfcomponentsections.h"
#include "pdffluentwidgets.h"
#include "pdfthemecolors.h"
#include "pdfthemefonts.h"
#include "pdfthememanager.h"

#include "pdfcontentcommands_structure.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentstructuretypes.h"
#include "pdfcontenttagging.h"
#include "pdfpainterutils.h"

#include <QCoreApplication>
#include <QFontMetricsF>
#include <QGraphicsItem>
#include <QHBoxLayout>
#include <QPainter>
#include <QPen>
#include <QStyleOptionGraphicsItem>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace pdf
{

/// The texts and the small rules of the reading order
class PDFAppEditContentReadingOrderHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentReadingOrderHelper)

public:
    PDFAppEditContentReadingOrderHelper() = delete;

    /// The edited container is a page: no level of the isolation of a form or of a pattern cell (a level of a group of
    /// the page edits the container of the page)
    static bool isPageEdited(const PDFAppEditContentContext* context)
    {
        return context && context->getContainerKey().kind == PDFContentContainerKey::Kind::Page;
    }

    /// The status text of the frame (while the numbers are shown and nothing is selected)
    static QString getStatusText(bool isBounded, int maximum)
    {
        const QString text = tr("Reading order is shown · the numbers follow the structure tree · drag a number or a tag to change the order");
        if (!isBounded)
        {
            return text;
        }
        return tr("%1 · the first %2 numbers are shown").arg(text, PDFAppLocale::formatNumber(PDFInteger(maximum)));
    }

    /// The font of a badge (Inter Medium 11)
    static QFont getBadgeFont()
    {
        return PDFThemeFonts::getFont(PDFThemeFonts::Role::Caption);
    }

    /// The type of an element as the texts quote it ("P")
    static QString getElementTypeText(const PDFContentStructureModel* model, PDFContentStructureElementId element)
    {
        const PDFContentStructureElement* data = model ? model->getElement(element) : nullptr;
        return data ? PDFContentStructureTypes::getElementText(data->type, data->standardType) : QString();
    }
};

// ---------------------------------------------------------------------------------------------------------------------
//  The service
// ---------------------------------------------------------------------------------------------------------------------

PDFAppEditContentReadingOrderService::PDFAppEditContentReadingOrderService(PDFAppEditContentContext* context, QObject* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_context(context),
    m_maximumNumbers(PDFAppEditContentReadingOrder::MAXIMUM_NUMBERS)
{
    if (!context)
    {
        return;
    }

    // The service of the tab Structure is registered before this one (PDFAppEditContentBuiltins::registerAll): it
    // exists now, when its package is registered
    m_structureService = qobject_cast<PDFAppEditContentStructureService*>(context->getService(QString::fromLatin1(PDFAppEditContentServiceIds::STRUCTURE)));

    // The children of the context live as long as this service (they are deleted after it); the context itself too
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::containerChanged, this, &PDFAppEditContentReadingOrderService::scheduleRecompute);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::pageChanged, this, &PDFAppEditContentReadingOrderService::scheduleRecompute);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::previewActiveChanged, this, &PDFAppEditContentReadingOrderService::scheduleRecompute);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::structureSelectionChanged, this, &PDFAppEditContentReadingOrderService::onSelectionChanged);
    PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::sessionReplaced, this, &PDFAppEditContentReadingOrderService::onSessionReplaced);
    if (PDFAppEditContentOptions* options = context->getOptions())
    {
        PDFDeferredDeletion::connect(options, &PDFAppEditContentOptions::changed, this, &PDFAppEditContentReadingOrderService::onOptionChanged);
    }
    if (PDFAppEditContentSelection* selection = context->getSelection())
    {
        PDFDeferredDeletion::connect(selection, &PDFAppEditContentSelection::changed, this, &PDFAppEditContentReadingOrderService::onSelectionChanged);
    }
    if (m_structureService)
    {
        PDFDeferredDeletion::connect(m_structureService.data(), &PDFAppEditContentStructureService::pageContentChanged, this, &PDFAppEditContentReadingOrderService::scheduleRecompute);
        PDFDeferredDeletion::connect(m_structureService.data(), &PDFAppEditContentStructureService::modelAvailableChanged, this, &PDFAppEditContentReadingOrderService::scheduleRecompute);
    }
    connectSession();

    // The option is stored: the tool may open with the reading order on - the model is asked for now
    if (isOn())
    {
        ensureModel();
        scheduleRecompute();
    }
}

PDFAppEditContentReadingOrderService::~PDFAppEditContentReadingOrderService() = default;

QString PDFAppEditContentReadingOrderService::getNumberText(PDFInteger number)
{
    // The numbers of the new application by PDFAppLocale (CLAUDE.md; R26-7): the digits and the grouping of the locale
    // of the user interface, as the card On this page next to the badges
    return PDFAppLocale::formatNumber(number);
}

PDFAppEditContentReadingOrderService* PDFAppEditContentReadingOrderService::find(const PDFAppEditContentContext* context)
{
    return context ? qobject_cast<PDFAppEditContentReadingOrderService*>(context->getService(QString::fromLatin1(PDFAppEditContentServiceIds::READING_ORDER))) : nullptr;
}

bool PDFAppEditContentReadingOrderService::isOn() const
{
    const PDFAppEditContentOptions* options = m_context ? m_context->getOptions() : nullptr;
    return options && options->getBool(QString::fromLatin1(PDFAppEditContentOptions::SHOW_READING_ORDER));
}

void PDFAppEditContentReadingOrderService::setMaximumNumbers(int maximumNumbers)
{
    m_maximumNumbers = std::clamp(maximumNumbers, 1, PDFAppEditContentReadingOrder::MAXIMUM_NUMBERS);
    scheduleRecompute();
}

void PDFAppEditContentReadingOrderService::retire()
{
    // The end of the tool: nothing is computed or dragged any more; the status text goes (no signal of this object)
    m_isRecomputeQueued = false;
    m_items.clear();
    m_isShown = false;
    m_pressedIndex = -1;
    m_isDragging = false;
    m_dragTarget = -1;
    if (m_context && !m_statusText.isEmpty() && !PDFDeferredDeletion::isRetired(m_context.data()))
    {
        m_statusText.clear();
        m_context->setPartStatusText(QString::fromLatin1(STATUS_PART), QString(), false);
    }
}

void PDFAppEditContentReadingOrderService::connectSession()
{
    PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr;
    if (session)
    {
        // The session is a child of the context, replaced by reloadDocument (sessionReplaced)
        PDFDeferredDeletion::connect(session, &PDFContentEditSession::modelChanged, this, &PDFAppEditContentReadingOrderService::onModelChanged);
        PDFDeferredDeletion::connect(session, &PDFContentEditSession::structureLoaded, this, &PDFAppEditContentReadingOrderService::scheduleRecompute);
    }
}

void PDFAppEditContentReadingOrderService::onSessionReplaced()
{
    // The items are numbers of the old session: a drag ends, the new session is asked for its model
    cancelDrag();
    connectSession();
    if (isOn())
    {
        ensureModel();
    }
    scheduleRecompute();
}

void PDFAppEditContentReadingOrderService::onModelChanged(const PDFContentChange& change)
{
    Q_UNUSED(change);

    // The items name element ids and their boxes come from the content: both may be others now. A drag ends (the
    // tool ends its gesture by its own modelChanged).
    cancelDrag();
    scheduleRecompute();
}

void PDFAppEditContentReadingOrderService::onOptionChanged(const QString& name)
{
    if (name != QLatin1StringView(PDFAppEditContentOptions::SHOW_READING_ORDER))
    {
        return;
    }

    if (isOn())
    {
        // Switched on: the model is asked for (contract 10)
        ensureModel();
    }
    else
    {
        cancelDrag();
    }
    scheduleRecompute();
}

void PDFAppEditContentReadingOrderService::onSelectionChanged()
{
    // Only the status text depends on the selections (the numbers stay)
    updateStatusText();
}

void PDFAppEditContentReadingOrderService::ensureModel()
{
    PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr;
    if (!session || session->getStructure())
    {
        return;
    }

    // The service of the tab Structure is the one caller of requestStructure; without it this file asks itself
    if (m_structureService)
    {
        m_structureService->ensureModel();
    }
    else
    {
        session->requestStructure();
    }
}

void PDFAppEditContentReadingOrderService::scheduleRecompute()
{
    if (m_isRecomputeQueued || !m_context || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    m_isRecomputeQueued = true;
    QMetaObject::invokeMethod(this, &PDFAppEditContentReadingOrderService::onQueuedRecompute, Qt::QueuedConnection);
}

void PDFAppEditContentReadingOrderService::onQueuedRecompute()
{
    if (!m_isRecomputeQueued || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    m_isRecomputeQueued = false;
    recompute();

    // The last call: the overlay and the card read the new state
    Q_EMIT changed();
}

void PDFAppEditContentReadingOrderService::recompute()
{
    m_items.clear();
    m_itemCount = 0;
    m_artifactCount = 0;
    m_notTaggedCount = 0;
    m_isShown = false;
    m_isContentKnown = false;
    m_pageBox = QRectF();

    PDFAppEditContentContext* context = m_context.data();
    const PDFContentContainerPointer container = context ? context->getContainer() : nullptr;
    if (!context || !isOn() || !container)
    {
        cancelDrag();
        updateStatusText();
        return;
    }

    // The content of the page for the structure (the service of the tab, else classified here; nullptr while it is
    // not known). A form or a pattern cell of a level of the isolation has no numbers (contract 10).
    const PDFContentTaggedPagePointer content = PDFAppEditContentStructureService::getPageContentOf(context);
    if (content && content->container == container->getKey())
    {
        m_isContentKnown = true;
        m_itemCount = content->items.size();
        m_artifactCount = content->getArtifactObjects().size();
        m_notTaggedCount = content->notTagged.size();
    }

    const bool isShowable = !context->isPreviewActive() && PDFAppEditContentReadingOrderHelper::isPageEdited(context);
    if (!m_isContentKnown || !isShowable)
    {
        cancelDrag();
        updateStatusText();
        return;
    }

    // One pass over the items; the first getMaximumNumbers get a box (the union of the boxes of their objects as the
    // content draws them now - the boxes of the frame of the selection)
    m_isShown = true;
    m_pageBox = PDFAppEditContentCardTools::getPageBox(context);
    const size_t count = std::min(content->items.size(), size_t(std::max(m_maximumNumbers, 1)));
    m_items.reserve(count);
    for (size_t i = 0; i < count; ++i)
    {
        const PDFContentTaggedItem& taggedItem = content->items[i];
        Item item;
        item.number = taggedItem.number;
        item.element = taggedItem.element;
        for (const PDFContentNodeId& object : taggedItem.objects)
        {
            const QRectF box = PDFAppEditContentGeometryHelper::getNodeBoundingBox(*container, object);
            if (!box.isNull())
            {
                item.box = item.box.isNull() ? box : item.box.united(box);
            }
        }
        m_items.push_back(item);
    }

    // A drag over items, which are others now, ends
    if (m_pressedIndex >= int(m_items.size()) || m_dragTarget >= int(m_items.size()))
    {
        cancelDrag();
    }
    updateStatusText();
}

void PDFAppEditContentReadingOrderService::updateStatusText()
{
    // The text of the frame: the numbers are shown and nothing is selected (a selection describes itself)
    const PDFAppEditContentContext* context = m_context.data();
    const bool isNothingSelected = context && context->getSelection() && context->getSelection()->isEmpty() && context->getStructureSelection().isEmpty();
    const QString text = (m_isShown && isNothingSelected) ? PDFAppEditContentReadingOrderHelper::getStatusText(isBounded(), m_maximumNumbers) : QString();
    if (text == m_statusText || !m_context || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The last call of its callers: the status bar is foreign code
    m_statusText = text;
    m_context->setPartStatusText(QString::fromLatin1(STATUS_PART), text, false);
}

QRectF PDFAppEditContentReadingOrderService::getBadgeRectangle(const QRectF& outline, qreal pageLeft, PDFInteger number)
{
    if (outline.isNull())
    {
        return QRectF();
    }

    const QFontMetricsF metrics(PDFAppEditContentReadingOrderHelper::getBadgeFont());
    const QSizeF size(metrics.horizontalAdvance(getNumberText(number)) + 2.0 * BADGE_PADDING_X,
                      metrics.height() + 2.0 * BADGE_PADDING_Y);

    // 24 px left of the outline, the tops aligned (the frame); inside of the outline at its top left corner, when the
    // badge would leave the page on the left
    QPointF topLeft(outline.left() - BADGE_OFFSET, outline.top());
    if (topLeft.x() < pageLeft)
    {
        topLeft.setX(outline.left());
    }
    return QRectF(topLeft, size);
}

QRectF PDFAppEditContentReadingOrderService::getPageRectangle(const QTransform& pageToView) const
{
    return m_pageBox.isNull() ? QRectF() : pageToView.mapRect(m_pageBox);
}

QRectF PDFAppEditContentReadingOrderService::getOutlineRectangle(size_t index, const QTransform& pageToView) const
{
    if (index >= m_items.size() || m_items[index].box.isNull())
    {
        return QRectF();
    }
    return pageToView.mapRect(m_items[index].box);
}

QRectF PDFAppEditContentReadingOrderService::getBadgeRectangle(size_t index, const QTransform& pageToView) const
{
    const QRectF outline = getOutlineRectangle(index, pageToView);
    const QRectF page = getPageRectangle(pageToView);
    return getBadgeRectangle(outline, page.isNull() ? outline.left() - BADGE_OFFSET : page.left(), index < m_items.size() ? m_items[index].number : 0);
}

int PDFAppEditContentReadingOrderService::getItemAt(const QPointF& viewPoint) const
{
    const PDFAppEditContentView* view = m_context ? m_context->getView() : nullptr;
    if (!m_isShown || !view)
    {
        return -1;
    }

    // The badges are painted in the order of the numbers, a later one above: the last one under the point wins
    const QTransform pageToView = view->viewportTransform();
    for (size_t i = m_items.size(); i-- > 0;)
    {
        if (getBadgeRectangle(i, pageToView).contains(viewPoint))
        {
            return int(i);
        }
    }
    return -1;
}

void PDFAppEditContentReadingOrderService::pressNumber(size_t index)
{
    m_pressedIndex = index < m_items.size() ? int(index) : -1;
    m_isDragging = false;
    m_dragTarget = -1;
}

void PDFAppEditContentReadingOrderService::moveDrag(const QPointF& viewPoint)
{
    if (m_pressedIndex < 0)
    {
        return;
    }

    // The badge under the pointer, which is not the dragged one, is the target
    m_isDragging = true;
    m_dragPoint = viewPoint;
    const int target = getItemAt(viewPoint);
    m_dragTarget = target == m_pressedIndex ? -1 : target;

    // The last call: the overlay draws the dragged badge
    Q_EMIT changed();
}

void PDFAppEditContentReadingOrderService::clickNumber()
{
    const int index = std::exchange(m_pressedIndex, -1);
    m_isDragging = false;
    m_dragTarget = -1;
    if (index < 0 || size_t(index) >= m_items.size() || !m_context)
    {
        return;
    }

    // The card Tag stands instead of the card of the reading order (the last call: the slots may close the tool)
    m_context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ m_items[size_t(index)].element }));
}

bool PDFAppEditContentReadingOrderService::getMovePlace(const PDFContentStructureModel& model,
                                                        PDFContentStructureElementId dragged,
                                                        PDFContentStructureElementId target,
                                                        bool isDownwards,
                                                        PDFContentStructureElementId* parent,
                                                        PDFInteger* position)
{
    const PDFContentStructureElement* draggedElement = model.getElement(dragged);
    const PDFContentStructureElement* targetElement = model.getElement(target);
    if (dragged == target || dragged <= 0 || target <= 0 || !draggedElement || !targetElement || draggedElement->isRemoved || targetElement->isRemoved)
    {
        return false;
    }

    const PDFContentStructureElement* parentElement = model.getElement(targetElement->parent);
    if (!parentElement)
    {
        return false;
    }

    // The index of the target among the children of its parent as they are without the dragged element (one pass over
    // the children of one element)
    PDFInteger index = 0;
    bool isFound = false;
    for (const PDFContentStructureChild& child : parentElement->children)
    {
        const bool isElement = child.kind == PDFContentStructureChild::Kind::Element;
        if (isElement && child.element == target)
        {
            isFound = true;
            break;
        }
        if (!(isElement && child.element == dragged))
        {
            ++index;
        }
    }
    if (!isFound)
    {
        return false;
    }

    *parent = parentElement->id;
    *position = isDownwards ? index + 1 : index;
    return true;
}

void PDFAppEditContentReadingOrderService::finishDrag()
{
    const int pressed = std::exchange(m_pressedIndex, -1);
    const int target = std::exchange(m_dragTarget, -1);
    const bool wasDragging = std::exchange(m_isDragging, false);
    PDFAppEditContentContext* context = m_context.data();
    const PDFContentEditSession* session = context ? context->getSession() : nullptr;
    const PDFContentStructureModelPointer model = session ? session->getStructure() : nullptr;
    if (!wasDragging || pressed < 0 || target < 0 || size_t(pressed) >= m_items.size() || size_t(target) >= m_items.size() || !model)
    {
        if (wasDragging && !PDFDeferredDeletion::isRetired(this))
        {
            Q_EMIT changed();
        }
        return;
    }

    // A drag downwards puts the element right after the target, upwards right before it: the dragged item takes the
    // number of the target (contract 10)
    const PDFContentStructureElementId dragged = m_items[size_t(pressed)].element;
    const PDFContentStructureElementId targetElement = m_items[size_t(target)].element;
    const bool isDownwards = m_items[size_t(pressed)].number < m_items[size_t(target)].number;
    PDFContentStructureElementId parent = -1;
    PDFInteger position = -1;
    const bool hasPlace = getMovePlace(*model, dragged, targetElement, isDownwards, &parent, &position);

    QPointer<PDFAppEditContentReadingOrderService> guard(this);
    Q_EMIT changed();
    if (!guard || !hasPlace || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // One MoveTag from the event loop: one step of undo; a refusal of the core (into its own descendant) is told as
    // every refusal (commandRefused). The last call.
    context->requestExecute(PDFContentStructureCommands::createMoveTag({ dragged }, parent, position));
}

void PDFAppEditContentReadingOrderService::cancelDrag()
{
    const bool wasDragging = m_isDragging;
    m_pressedIndex = -1;
    m_isDragging = false;
    m_dragTarget = -1;
    if (wasDragging && !PDFDeferredDeletion::isRetired(this))
    {
        // The overlay takes the dragged badge away (queued: cancelDrag may run inside of a signal of the session)
        scheduleRecompute();
    }
}

QString PDFAppEditContentReadingOrderService::getDragStatusText() const
{
    if (!m_isDragging || m_pressedIndex < 0 || size_t(m_pressedIndex) >= m_items.size())
    {
        return QString();
    }

    const PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr;
    const PDFContentStructureModelPointer model = session ? session->getStructure() : nullptr;
    const QString type = PDFAppEditContentReadingOrderHelper::getElementTypeText(model.get(), m_items[size_t(m_pressedIndex)].element);
    if (m_dragTarget >= 0 && size_t(m_dragTarget) < m_items.size())
    {
        // The place of finishDrag, which is true also when numbered child tags are moved or passed (R27-6): right after
        // the tag of the target downwards, right before it upwards - no number is named (a subtree takes more of them)
        const Item& pressed = m_items[size_t(m_pressedIndex)];
        const Item& target = m_items[size_t(m_dragTarget)];
        const QString targetType = PDFAppEditContentReadingOrderHelper::getElementTypeText(model.get(), target.element);
        return pressed.number < target.number
                   ? PDFAppEditContentReadingOrderHelper::tr("Moving the tag “%1” after the tag “%2” · release to drop it · the reading order changes, the page does not").arg(type, targetType)
                   : PDFAppEditContentReadingOrderHelper::tr("Moving the tag “%1” before the tag “%2” · release to drop it · the reading order changes, the page does not").arg(type, targetType);
    }
    return PDFAppEditContentReadingOrderHelper::tr("Moving the tag “%1” · drop it on another number · Esc cancels").arg(type);
}

// ---------------------------------------------------------------------------------------------------------------------
//  The overlay (the layer Markers of the scene)
// ---------------------------------------------------------------------------------------------------------------------

/// The numbers of the reading order on the canvas: the outline of every numbered item (1 px bg/accent at 50 %, no
/// fill, no handles) and the badge of its number (bg/accent, radius 4, padding 2 / 5, Medium 11 icon/on-accent), in
/// pixels of the view at every zoom; during the drag of a number the target is outlined at full opacity and the
/// dragged badge follows the pointer. A permanent item, which accepts no events and reads the service when it
/// paints; it paints only into the viewport of the canvas view (a QGraphicsScene::render of another caller - the
/// thumbnails, a print - gets nothing) and nothing while the service shows nothing (Preview, a level of the
/// isolation, the option off). data(DATA_ID) names it for the tests.
class PDFAppEditContentReadingOrderItem : public QGraphicsItem
{
public:
    static constexpr int DATA_ID = 0;   ///< "editContentReadingOrder"

    explicit PDFAppEditContentReadingOrderItem(PDFAppEditContentContext* context, PDFAppEditContentScene* scene) :
        m_context(context),
        m_scene(scene)
    {
        setAcceptedMouseButtons(Qt::NoButton);
        setAcceptHoverEvents(false);
        setFlag(QGraphicsItem::ItemIsFocusable, false);
        setData(DATA_ID, QStringLiteral("editContentReadingOrder"));
    }

    virtual ~PDFAppEditContentReadingOrderItem() override;

    virtual QRectF boundingRect() const override { return m_boundingRect; }

    virtual void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override
    {
        Q_UNUSED(option);
        const PDFAppEditContentReadingOrderService* service = PDFAppEditContentReadingOrderService::find(m_context.data());
        const PDFAppEditContentView* view = m_context ? m_context->getView() : nullptr;
        if (!service || !service->isShown() || !view || !widget || widget != view->viewport() || m_context->isPreviewActive())
        {
            return;
        }

        // In the coordinates of the device: 1 px and the badges of the frame at every zoom, the numbers not mirrored
        PDFThemeManager* theme = PDFThemeManager::getInstance();
        const QTransform world = painter->worldTransform();
        PDFPainterStateGuard guard(painter);
        painter->resetTransform();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const QColor accent = theme->getColor(PDFThemeColors::BgAccent);
        QColor outline = accent;
        outline.setAlphaF(0.5f);
        QPen outlinePen(outline, 1.0);
        outlinePen.setCosmetic(true);
        painter->setBrush(Qt::NoBrush);
        const std::vector<PDFAppEditContentReadingOrderService::Item>& items = service->getItems();
        for (size_t i = 0; i < items.size(); ++i)
        {
            const QRectF rectangle = service->getOutlineRectangle(i, world);
            if (!rectangle.isNull())
            {
                const bool isTarget = int(i) == service->getDragTarget();
                QPen pen = isTarget ? QPen(accent, 2.0) : outlinePen;
                pen.setCosmetic(true);
                painter->setPen(pen);
                painter->drawRect(rectangle.adjusted(0.5, 0.5, -0.5, -0.5));
            }
        }

        // The badges in the order of the numbers, a later one above
        const QFont font = PDFAppEditContentReadingOrderHelper::getBadgeFont();
        painter->setFont(font);
        const QColor onAccent = theme->getColor(PDFThemeColors::IconOnAccent);
        for (size_t i = 0; i < items.size(); ++i)
        {
            QRectF badge = service->getBadgeRectangle(i, world);
            if (badge.isNull())
            {
                continue;
            }
            if (int(i) == service->getPressedIndex() && service->isDragging())
            {
                // The dragged badge follows the pointer (its top left corner a little up and left of the pointer)
                badge.moveCenter(service->getDragPoint());
            }
            painter->setPen(Qt::NoPen);
            painter->setBrush(accent);
            painter->drawRoundedRect(badge, PDFAppEditContentReadingOrderService::BADGE_RADIUS, PDFAppEditContentReadingOrderService::BADGE_RADIUS);
            painter->setPen(onAccent);
            painter->drawText(badge, Qt::AlignCenter, PDFAppEditContentReadingOrderService::getNumberText(items[i].number));
        }
    }

    /// Reads the state again (the link calls it at every change of the service): the item covers the scene while the
    /// numbers are shown (the badges lie in pixels of the view beside the boxes, the dragged one anywhere)
    void refresh()
    {
        const PDFAppEditContentReadingOrderService* service = PDFAppEditContentReadingOrderService::find(m_context.data());
        const QRectF bounds = (service && service->isShown() && m_scene) ? m_scene->sceneRect() : QRectF();
        if (bounds != m_boundingRect)
        {
            prepareGeometryChange();
            m_boundingRect = bounds;
        }
        update();
    }

    /// The link, which refreshes the item (a child of the scene); the item forgets it in its destructor
    QPointer<QObject> m_link;

private:
    QPointer<PDFAppEditContentContext> m_context;
    QPointer<PDFAppEditContentScene> m_scene;
    QRectF m_boundingRect;
};

/// The link of the overlay to the service: a QObject child of the scene, which forwards the signal of the service to
/// the item (the item is no QObject, zadani_gui.md 4.14). The scene deletes its items before its children: the item
/// clears the pointer in its destructor.
class PDFAppEditContentReadingOrderLink : public QObject
{
public:
    explicit PDFAppEditContentReadingOrderLink(PDFAppEditContentReadingOrderItem* item, PDFAppEditContentContext* context, QObject* parent) :
        QObject(parent),
        m_item(item)
    {
        if (PDFAppEditContentReadingOrderService* service = PDFAppEditContentReadingOrderService::find(context))
        {
            PDFDeferredDeletion::connect(service, &PDFAppEditContentReadingOrderService::changed, this, &PDFAppEditContentReadingOrderLink::onChanged);
        }
        if (context)
        {
            PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::previewActiveChanged, this, &PDFAppEditContentReadingOrderLink::onChanged);
        }
    }

    void forgetItem() { m_item = nullptr; }

private:
    void onChanged()
    {
        if (m_item)
        {
            m_item->refresh();
        }
    }

    PDFAppEditContentReadingOrderItem* m_item = nullptr;
};

PDFAppEditContentReadingOrderItem::~PDFAppEditContentReadingOrderItem()
{
    if (PDFAppEditContentReadingOrderLink* link = static_cast<PDFAppEditContentReadingOrderLink*>(m_link.data()))
    {
        link->forgetItem();
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  The card Reading order (the frame -structure-reading-order: Selection "Reading order", On this page)
// ---------------------------------------------------------------------------------------------------------------------

class PDFAppEditContentReadingOrderCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentReadingOrderCard)

public:
    explicit PDFAppEditContentReadingOrderCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::READING_ORDER), parent),
        m_service(PDFAppEditContentReadingOrderService::find(context))
    {
        // The head in the form of the card Selection (no tag)
        PDFExpanderCard* head = addSection(tr("Selection"), QStringLiteral("head"));
        QVBoxLayout* headLayout = nullptr;
        QWidget* headContent = PDFAppEditContentCardTools::createColumn(head, &headLayout);
        PDFLabel* title = PDFAppEditContentCardTools::createLabel(tr("Reading order"), PDFThemeFonts::Role::BodySemiBold, PDFThemeColors::TextPrimary, headContent);
        title->setObjectName(QStringLiteral("editContentReadingOrderTitle"));
        PDFLabel* note = PDFAppEditContentCardTools::createLabel(tr("The numbers follow the structure tree. Drag a number onto another one, or drag the tags in the tree, to change the order. "
                                                                    "Artifacts and content that is not tagged have no number."),
                                                                 PDFThemeFonts::Role::CaptionRegular, PDFThemeColors::TextMuted, headContent);
        note->setObjectName(QStringLiteral("editContentReadingOrderNote"));
        headLayout->addWidget(title);
        headLayout->addWidget(note);
        head->setContentWidget(headContent);

        // On this page: three key value rows
        PDFExpanderCard* counts = addSection(tr("On this page"), QStringLiteral("counts"));
        QVBoxLayout* countLayout = nullptr;
        QWidget* countContent = PDFAppEditContentCardTools::createColumn(counts, &countLayout);
        countLayout->setSpacing(0);
        m_itemCount = createValue(QStringLiteral("editContentReadingOrderItems"), countContent);
        m_artifactCount = createValue(QStringLiteral("editContentReadingOrderArtifacts"), countContent);
        m_notTaggedCount = createValue(QStringLiteral("editContentReadingOrderNotTagged"), countContent);
        countLayout->addWidget(createKeyValueRow(tr("In the reading order"), m_itemCount, countContent));
        countLayout->addWidget(createKeyValueRow(tr("Artifacts"), m_artifactCount, countContent));
        countLayout->addWidget(createKeyValueRow(tr("Not tagged"), m_notTaggedCount, countContent));
        counts->setContentWidget(countContent);

        if (m_service)
        {
            // The service lives as long as the tool, the card is a part
            PDFDeferredDeletion::connect(m_service.data(), &PDFAppEditContentReadingOrderService::changed, this, &PDFAppEditContentReadingOrderCard::onServiceChanged);
        }
    }

    virtual void updateCard() override
    {
        const bool isKnown = m_service && m_service->isContentKnown();
        const QString unknown = QStringLiteral("…");
        m_itemCount->setText(isKnown ? PDFAppLocale::formatNumber(PDFInteger(m_service->getItemCount())) : unknown);
        m_artifactCount->setText(isKnown ? PDFAppLocale::formatNumber(PDFInteger(m_service->getArtifactCount())) : unknown);
        m_notTaggedCount->setText(isKnown ? PDFAppLocale::formatNumber(PDFInteger(m_service->getNotTaggedCount())) : unknown);
    }

private:
    static PDFLabel* createValue(const QString& name, QWidget* parent)
    {
        PDFLabel* label = PDFAppEditContentCardTools::createLabel(QString(), PDFThemeFonts::Role::SmallMedium, PDFThemeColors::TextPrimary, parent);
        label->setObjectName(name);
        return label;
    }

    /// A "Key value row" (28 px, the key Regular 12 text/tertiary 120 px, the value Medium 12 text/primary at the right)
    static QWidget* createKeyValueRow(const QString& key, PDFLabel* value, QWidget* parent)
    {
        QWidget* row = new QWidget(parent);
        row->setMinimumHeight(28);
        QHBoxLayout* layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(12);
        PDFLabel* keyLabel = PDFAppEditContentCardTools::createLabel(key, PDFThemeFonts::Role::Small, PDFThemeColors::TextTertiary, row);
        keyLabel->setFixedWidth(120);
        value->setParent(row);
        value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        value->setWordWrap(false);
        layout->addWidget(keyLabel);
        layout->addWidget(value, 1);
        return row;
    }

    void onServiceChanged()
    {
        if (!PDFDeferredDeletion::isRetired(this))
        {
            updateCard();
        }
    }

    QPointer<PDFAppEditContentReadingOrderService> m_service;
    PDFLabel* m_itemCount = nullptr;
    PDFLabel* m_artifactCount = nullptr;
    PDFLabel* m_notTaggedCount = nullptr;
};

// ---------------------------------------------------------------------------------------------------------------------
//  The entries
// ---------------------------------------------------------------------------------------------------------------------

/// The service of the reading order
class PDFAppEditContentReadingOrderServiceEntry : public PDFAppEditContentServiceEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentServiceIds::READING_ORDER); }

    virtual QObject* createService(PDFAppEditContentContext* context, QObject* parent) const override
    {
        return new PDFAppEditContentReadingOrderService(context, parent);
    }
};

/// The numbers on the canvas
class PDFAppEditContentReadingOrderOverlayEntry : public PDFAppEditContentOverlayEntry
{
public:
    virtual QString getId() const override { return QStringLiteral("reading-order"); }
    virtual PDFAppEditContentSceneLayer getLayer() const override { return PDFAppEditContentSceneLayer::Markers; }

    virtual QGraphicsItem* createOverlay(PDFAppEditContentContext* context, PDFAppEditContentScene* scene) const override
    {
        PDFAppEditContentReadingOrderItem* item = new PDFAppEditContentReadingOrderItem(context, scene);
        item->m_link = new PDFAppEditContentReadingOrderLink(item, context, scene);
        item->refresh();
        return item;
    }
};

/// The card of the reading order: the option is on, nothing is selected, Preview is off; exclusive
class PDFAppEditContentReadingOrderCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentCardIds::READING_ORDER); }

    virtual bool isShown(const PDFAppEditContentContext* context) const override
    {
        const PDFAppEditContentOptions* options = context ? context->getOptions() : nullptr;
        return options && options->getBool(QString::fromLatin1(PDFAppEditContentOptions::SHOW_READING_ORDER)) && PDFAppEditContentCardTools::isSelectionStateShown(context) &&
               context->getSelection() && context->getSelection()->isEmpty() && context->getStructureSelection().isEmpty();
    }

    virtual bool isExclusive(const PDFAppEditContentContext* context) const override
    {
        Q_UNUSED(context);
        return true;
    }

    virtual bool isChangingModel() const override { return false; }

    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentReadingOrderCard(context, parent); }
};

/// View > Reading order and the button of the tab Structure: ONE checkable action of the option (frame -menus-view:
/// "Reading order" / "Numbers from the structure tree", the row after Annotations and fields)
class PDFAppEditContentReadingOrderActionEntry : public PDFAppEditContentDescribedActionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentReadingOrderActionEntry)

public:
    using D = PDFAppEditContentActionDescriptor;

    PDFAppEditContentReadingOrderActionEntry() :
        PDFAppEditContentDescribedActionEntry({ .id = PDFAppEditContentActionIds::VIEW_READING_ORDER, .translate = &PDFAppEditContentReadingOrderActionEntry::tr,
                                                .title = QT_TR_NOOP("Reading order"), .description = QT_TR_NOOP("Numbers from the structure tree"),
                                                .iconName = "reading-order",
                                                .placements = { D::placement(PDFAppEditContentMenuIds::VIEW, PDFAppEditContentMenuIds::GROUP_SHOW, 700) },
                                                .isCheckable = true })
    {
    }

    /// A display option: also in Preview and during a run (it changes no content)
    virtual bool isEnabled(const PDFAppEditContentContext* context) const override { return context && context->getOptions(); }

    virtual bool isChecked(const PDFAppEditContentContext* context) const override
    {
        return context && context->getOptions() && context->getOptions()->getBool(QString::fromLatin1(PDFAppEditContentOptions::SHOW_READING_ORDER));
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        if (PDFAppEditContentOptions* options = context ? context->getOptions() : nullptr)
        {
            const QString name = QString::fromLatin1(PDFAppEditContentOptions::SHOW_READING_ORDER);
            options->setValue(name, !options->getBool(name));
        }
    }
};

void PDFAppEditContentReadingOrder::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addService(std::make_unique<PDFAppEditContentReadingOrderServiceEntry>());
    registry->addOverlay(std::make_unique<PDFAppEditContentReadingOrderOverlayEntry>());
    registry->addCard(std::make_unique<PDFAppEditContentReadingOrderCardEntry>());
    registry->addAction(std::make_unique<PDFAppEditContentReadingOrderActionEntry>());
}

}   // namespace pdf

#include "moc_pdfappeditcontentreadingorder.cpp"
