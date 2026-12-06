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

#include "pdfappeditcontentpanels_layers.h"

#include "pdfappdocumentpanels_common.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontentview.h"
#include "pdfapplocale.h"
#include "pdfappleaveflow.h"
#include "pdfappmainwindow.h"
#include "pdfappworkspace.h"

#include "pdfcomponentdelegates.h"
#include "pdfcomponentpainter.h"
#include "pdffluentwidgets.h"
#include "pdfmessagebox.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"
#include "pdfthemefonts.h"
#include "pdfthemeiconengine.h"
#include "pdfthememanager.h"

#include "pdfcontentcommands_layers.h"
#include "pdfcontenteditsession.h"
#include "pdfpainterutils.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDropEvent>
#include <QEvent>
#include <QFocusEvent>
#include <QFontMetricsF>
#include <QGraphicsItem>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QShowEvent>
#include <QStandardItemModel>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <utility>

namespace pdf
{

// The contract is the head of pdfappeditcontentpanels_layers.h. The frames: -layers (the tree, the header), -layers-new
// (the row of a new layer, 38 px while its name is edited), -layers-assign (the row of the drop), -layers-hidden (the
// eye of the editor, the name in text/tertiary).

/// The model of the tree: the drop of objects onto a row of a layer (a drop is queued, dropMimeData answers false)
class PDFAppEditContentLayersModel : public QStandardItemModel
{
private:
    using BaseClass = QStandardItemModel;

public:
    explicit PDFAppEditContentLayersModel(PDFAppEditContentContext* context, QObject* parent) :
        BaseClass(parent),
        m_context(context)
    {

    }

    virtual QStringList mimeTypes() const override { return { QString::fromLatin1(PDFAppEditContentView::NODES_MIME_TYPE) }; }
    virtual Qt::DropActions supportedDropActions() const override { return Qt::MoveAction | Qt::CopyAction; }

    virtual Qt::ItemFlags flags(const QModelIndex& index) const override
    {
        Qt::ItemFlags result = BaseClass::flags(index) & ~Qt::ItemIsEditable & ~Qt::ItemIsDragEnabled;
        if (index.data(PDFAppEditContentLayersTab::KindRole).toInt() == PDFAppEditContentLayersTab::LayerKind)
        {
            result |= Qt::ItemIsDropEnabled;
        }
        else
        {
            result &= ~Qt::ItemIsDropEnabled;
        }
        if (index.data(PDFAppEditContentLayersTab::KindRole).toInt() == PDFAppEditContentLayersTab::LabelKind)
        {
            // A label selects no layer (the frames-against-the-plan item 25)
            result &= ~Qt::ItemIsSelectable;
        }
        return result;
    }

    virtual bool canDropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column, const QModelIndex& parent) const override
    {
        Q_UNUSED(action);
        Q_UNUSED(column);
        return data && data->hasFormat(QString::fromLatin1(PDFAppEditContentView::NODES_MIME_TYPE)) && row < 0 &&
               parent.data(PDFAppEditContentLayersTab::KindRole).toInt() == PDFAppEditContentLayersTab::LayerKind;
    }

    virtual bool dropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column, const QModelIndex& parent) override
    {
        if (!canDropMimeData(data, action, row, column, parent) || !m_context)
        {
            return false;
        }

        // The dragged objects are the selection: AssignLayer of the changeable selection, from the event loop (never
        // inside of the drop of the view); the view must not remove anything - false
        const PDFObjectReference layer = parent.data(PDFAppEditContentLayersTab::LayerRole).value<PDFObjectReference>();
        std::vector<PDFContentNodeReference> nodes = m_context->getChangeableSelection();
        if (layer.isValid() && !nodes.empty())
        {
            m_context->requestExecute(PDFContentLayerCommands::createAssignLayer(std::move(nodes), layer));
        }
        return false;
    }

private:
    QPointer<PDFAppEditContentContext> m_context;
};

/// The rows of the tree (frame 0.2 of pe4_figma_texts.md: the eye of the editor at x = 6, the icon at x = 28 moved by
/// 18 per level - the eye stays -, the name Medium 12, the count Regular 11 text/tertiary right-aligned, the lock 12 px
/// after the count; a label of /Order with chevron-down 12 in the icon column, "Not in a layer" with ban 14; the row of
/// a drop target filled bg/accent-subtle with a 1.5 px border/focus frame, frame -layers-assign)
class PDFAppEditContentLayersDelegate : public PDFRowDelegate
{
private:
    using BaseClass = PDFRowDelegate;

public:
    using Tab = PDFAppEditContentLayersTab;

    static constexpr int ROW_HEIGHT = 30;
    static constexpr int EDIT_ROW_HEIGHT = 38;
    static constexpr int ROW_RADIUS = 6;
    static constexpr int PADDING = 6;
    static constexpr int ICON = 14;
    static constexpr int SMALL_ICON = 12;
    static constexpr int GAP = 8;
    static constexpr int ICON_LEFT = 28;            ///< The icon column of a row of the top level
    static constexpr int LEVEL_INDENT = 18;         ///< A nested layer: the icon moves, the eye stays
    static constexpr int ACTION_EXTENT = 20;
    static constexpr int EYE_ACTION = 1;

    using BaseClass::BaseClass;

    virtual QList<Action> getActions(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QList<Action> actions;
        if (!index.isValid() || index.data(Tab::KindRole).toInt() != Tab::LayerKind)
        {
            return actions;
        }

        // The eye icon (14 px) at x = 6 of the row: the action of 20 px centered on it
        const QRectF rect(option.rect);
        const bool isRightToLeft = option.direction == Qt::RightToLeft;
        const qreal top = rect.top() + qFloor((rect.height() - ACTION_EXTENT) / 2.0);
        const qreal inset = PADDING - (ACTION_EXTENT - ICON) / 2.0;
        const qreal left = isRightToLeft ? rect.right() + 1.0 - inset - ACTION_EXTENT : rect.left() + inset;

        Action action;
        action.id = EYE_ACTION;
        action.rect = QRectF(left, top, ACTION_EXTENT, ACTION_EXTENT);
        action.checkable = true;
        action.checked = index.data(Tab::IsHiddenRole).toBool();
        action.text = PDFAppEditContentLayersTab::tr("Visible in the editor");
        action.toolTip = action.checked ? PDFAppEditContentLayersTab::tr("Show in the editor") : PDFAppEditContentLayersTab::tr("Hide in the editor");
        action.iconName = QStringLiteral("eye");
        action.checkedIconName = QStringLiteral("eye-off");
        actions.append(action);
        return actions;
    }

protected:
    virtual bool hasActions() const override { return true; }

    virtual QSize getItemSize(const QStyleOptionViewItem& option, const QModelIndex& index, int width) const override
    {
        Q_UNUSED(option);
        const bool isEdited = index.data(Tab::KindRole).toInt() == Tab::NewLayerKind;
        return QSize(width > 0 ? width : 240, isEdited ? EDIT_ROW_HEIGHT : ROW_HEIGHT);
    }

    virtual void paintItem(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index, const PDFComponentPainter::State& state) const override
    {
        using Color = PDFThemeColors::Color;

        const QRectF rect(option.rect);
        const int kind = index.data(Tab::KindRole).toInt();
        const bool isEnabled = state.isEnabled();
        const bool isSelected = state.isSelected();
        const bool isDropTarget = index.data(Tab::IsDropTargetRole).toBool();
        {
            PDFPainterStateGuard guard(painter);
            painter->setRenderHint(QPainter::Antialiasing, true);
            std::optional<Color> fill;
            if (isSelected || isDropTarget || kind == Tab::NewLayerKind)
            {
                fill = Color::BgAccentSubtle;
            }
            else if (state.isHovered())
            {
                fill = Color::BgHover;
            }
            if (fill)
            {
                QPainterPath shape;
                shape.addRoundedRect(rect, ROW_RADIUS, ROW_RADIUS);
                painter->fillPath(shape, PDFStylePainter::color(*fill));
            }
            if (isDropTarget)
            {
                // Frame -layers-assign: 1.5 px border/focus inside of the row
                QPainterPath frame;
                frame.addRoundedRect(rect.adjusted(0.75, 0.75, -0.75, -0.75), ROW_RADIUS, ROW_RADIUS);
                painter->strokePath(frame, QPen(PDFStylePainter::color(Color::BorderFocus), 1.5));
            }
        }

        const int depth = index.data(Tab::DepthRole).toInt();
        const qreal iconLeft = rect.left() + ICON_LEFT + LEVEL_INDENT * qMax(0, depth);
        if (kind == Tab::NewLayerKind)
        {
            // Frame -layers-new: the eye and the layer icon, then the field of the name (the index widget of the row)
            const QRectF eyeRect(rect.left() + PADDING, rect.top() + (rect.height() - ICON) / 2.0, ICON, ICON);
            PDFThemeIcons::paint(painter, state.visualRect(rect, eyeRect), QStringLiteral("eye"), PDFStylePainter::color(Color::IconDefault));
            const QRectF iconRect(iconLeft, rect.top() + (rect.height() - ICON) / 2.0, ICON, ICON);
            PDFThemeIcons::paint(painter, state.visualRect(rect, iconRect), QStringLiteral("layers"), PDFStylePainter::color(Color::IconDefault));
            return;
        }

        const bool isHidden = index.data(Tab::IsHiddenRole).toBool();
        qreal left = rect.left() + PADDING;
        const Color iconColor = !isEnabled ? Color::IconDisabled : (isSelected ? Color::IconAccent : Color::IconDefault);
        if (kind == Tab::LayerKind || kind == Tab::NoLayerKind)
        {
            // A layer: icon/layers; "Not in a layer": icon/ban (no eye, the eye column stays empty)
            const QRectF iconRect(iconLeft, rect.top() + (rect.height() - ICON) / 2.0, ICON, ICON);
            PDFThemeIcons::paint(painter, state.visualRect(rect, iconRect), kind == Tab::LayerKind ? QStringLiteral("layers") : QStringLiteral("ban"), PDFStylePainter::color(iconColor));
            left = iconRect.right() + GAP;
        }
        else if (kind == Tab::LabelKind)
        {
            // A label of /Order: chevron-down 12 px in the icon column
            const QRectF iconRect(iconLeft + (ICON - SMALL_ICON) / 2.0, rect.top() + (rect.height() - SMALL_ICON) / 2.0, SMALL_ICON, SMALL_ICON);
            PDFThemeIcons::paint(painter, state.visualRect(rect, iconRect), QStringLiteral("chevron-down"), PDFStylePainter::color(iconColor));
            left = iconLeft + ICON + GAP;
        }

        // The trailing side: the lock indicator (12 px, after the count), then the count
        qreal right = rect.right() - PADDING;
        if (index.data(Tab::IsLockedRole).toBool())
        {
            const QRectF lockRect(right - SMALL_ICON, rect.top() + (rect.height() - SMALL_ICON) / 2.0, SMALL_ICON, SMALL_ICON);
            PDFThemeIcons::paint(painter, state.visualRect(rect, lockRect), QStringLiteral("lock"), PDFStylePainter::color(isEnabled ? Color::IconMuted : Color::IconDisabled));
            right = lockRect.left() - GAP;
        }

        const QString count = index.data(Tab::CountTextRole).toString();
        const QFont countFont = PDFThemeFonts::getFont(QFont::Normal, 11);
        if (!count.isEmpty())
        {
            const qreal countWidth = QFontMetricsF(countFont).horizontalAdvance(count) + 1.0;
            const QRectF countRect(right - countWidth, rect.top(), countWidth, rect.height());
            PDFComponentPainter::drawElidedText(painter, state, state.visualRect(rect, countRect), count, countFont, isEnabled ? Color::TextTertiary : Color::TextDisabled,
                                                PDFComponentPainter::TextKind::Data);
            right = countRect.left() - GAP;
        }

        // The name: Medium 12 text/primary; a layer hidden in the editor text/tertiary, "Not in a layer" text/secondary
        const QString name = index.data(Qt::DisplayRole).toString();
        const QFont nameFont = PDFThemeFonts::getFont(PDFThemeFonts::Role::BodyMedium);
        Color nameColor = isSelected ? Color::TextAccent : Color::TextPrimary;
        if (!isEnabled)
        {
            nameColor = Color::TextDisabled;
        }
        else if (isHidden)
        {
            nameColor = Color::TextTertiary;
        }
        else if (kind == Tab::NoLayerKind)
        {
            nameColor = Color::TextSecondary;
        }
        const QRectF nameRect(left, rect.top(), qMax(0.0, right - left), rect.height());
        PDFComponentPainter::drawElidedText(painter, state, state.visualRect(rect, nameRect), name, nameFont, nameColor, PDFComponentPainter::TextKind::Data);

        paintToggleActions(painter, option, index, state);
    }
};

/// Functions of this file
class PDFAppEditContentLayersHelper
{
public:
    PDFAppEditContentLayersHelper() = delete;

    static constexpr const char* STATUS_PART = "layers";

    /// The objects of a layer the overlay outlines at most (the first of the list of the counts); the status text says
    /// so, when the layer has more objects than are outlined
    static constexpr size_t MAXIMUM_OUTLINES = 4096;

    /// The objects of a layer the overlay outlines: the first MAXIMUM_OUTLINES of the list of the counts; the list may
    /// be cut (PDFContentLayerContainerCounts::isObjectsComplete false), so it may hold fewer objects than the count
    static size_t getOutlinedCount(const PDFContentLayerContainerCounts& counts, PDFObjectReference layer)
    {
        return std::min(counts.getObjects(layer).size(), MAXIMUM_OUTLINES);
    }

    /// The count of a row ("2 objects", "not on this page")
    static QString getCountText(PDFInteger count)
    {
        if (count <= 0)
        {
            return PDFAppEditContentLayersTab::tr("not on this page");
        }
        return count == 1 ? PDFAppEditContentLayersTab::tr("%Ln object", nullptr, int(count)) : PDFAppEditContentLayersTab::tr("%Ln objects", nullptr, int(count));
    }

    /// The node of the edited root, which holds a node (the node itself, when it is a child of the root)
    static PDFContentNodeId getRootChild(const PDFContentContainer& container, PDFContentNodeId rootId, PDFContentNodeId id)
    {
        PDFContentNodeId current = id;
        for (int depth = 0; current.isValid() && depth <= PDFContentContainer::MAXIMUM_DEPTH + 2; ++depth)
        {
            const PDFContentNodePointer parent = container.getParent(current);
            if (!parent)
            {
                return PDFContentNodeId();
            }
            if (parent->getId() == rootId)
            {
                return current;
            }
            current = parent->getId();
        }
        return PDFContentNodeId();
    }
};

// ---------------------------------------------------------------------------------------------------------------------
//  The service
// ---------------------------------------------------------------------------------------------------------------------

PDFAppEditContentLayersService::PDFAppEditContentLayersService(PDFAppEditContentContext* context, QObject* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_context(context)
{
    setObjectName(QStringLiteral("editContentLayersService"));
    if (context)
    {
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::sessionReplaced, this, &PDFAppEditContentLayersService::onSessionReplaced);
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::pageChanged, this, &PDFAppEditContentLayersService::onPageChanged);
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::containerChanged, this, &PDFAppEditContentLayersService::onPageChanged);
        if (PDFAppEditContentSelection* selection = context->getSelection())
        {
            PDFDeferredDeletion::connect(selection, &PDFAppEditContentSelection::changed, this, &PDFAppEditContentLayersService::onObjectSelectionChanged);
        }
        connectSession();
    }
}

PDFAppEditContentLayersService::~PDFAppEditContentLayersService()
{
    // The jobs end alone; they hold the document and the control by shared pointers
    for (const std::shared_ptr<PDFAppEditContentLayersJobControl>& control : { m_countsControl, m_usageControl, m_pageCountsControl })
    {
        if (control)
        {
            control->cancel();
        }
    }
}

PDFAppEditContentLayersService* PDFAppEditContentLayersService::find(const PDFAppEditContentContext* context)
{
    return context ? qobject_cast<PDFAppEditContentLayersService*>(context->getService(QLatin1String(PDFAppEditContentServiceIds::LAYERS))) : nullptr;
}

void PDFAppEditContentLayersService::connectSession()
{
    if (m_session)
    {
        m_session->disconnect(this);
    }
    m_session = m_context ? m_context->getSession() : nullptr;
    if (m_session)
    {
        PDFDeferredDeletion::connect(m_session.data(), &PDFContentEditSession::layersLoaded, this, &PDFAppEditContentLayersService::onLayersLoaded);
        PDFDeferredDeletion::connect(m_session.data(), &PDFContentEditSession::modelChanged, this, &PDFAppEditContentLayersService::onModelChanged);
        PDFDeferredDeletion::connect(m_session.data(), &PDFContentEditSession::layerVisibilityChanged, this, &PDFAppEditContentLayersService::onLayerVisibilityChanged);
        if (!m_session->getLayers())
        {
            m_session->requestLayers();
        }
    }
}

void PDFAppEditContentLayersService::onSessionReplaced()
{
    // A new session: the counts, the selected layer and the naming of the old one are gone
    for (const std::shared_ptr<PDFAppEditContentLayersJobControl>& control : { m_countsControl, m_usageControl, m_pageCountsControl })
    {
        if (control)
        {
            control->cancel();
        }
    }
    m_counts.reset();
    m_hasCounts = false;
    m_pageCounts.reset();
    m_pageCountsContainer.reset();
    m_selectedLayer = PDFObjectReference();
    m_nameEditing = NameEditing::None;
    m_renamedLayer = PDFObjectReference();
    if (m_deleteDialog)
    {
        // The uses and the layer of the dialog belong to the old session
        m_deleteDialog->reject();
    }
    connectSession();

    const QPointer<PDFAppEditContentLayersService> guard(this);
    updateStatusText();
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT changed();
    }
}

void PDFAppEditContentLayersService::onLayersLoaded()
{
    const QPointer<PDFAppEditContentLayersService> guard(this);
    updateStatusText();
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT changed();
    }
}

void PDFAppEditContentLayersService::onModelChanged(const PDFContentChange& change)
{
    Q_UNUSED(change);

    // A layer, which is gone (deleted, an undone AddLayer), is not selected any more
    const PDFContentLayersModelPointer model = getModel();
    const bool isSelectedGone = m_selectedLayer.isValid() && (!model || !model->getLayer(m_selectedLayer));
    if (isSelectedGone)
    {
        m_selectedLayer = PDFObjectReference();
    }

    // The status text, the parts, then the request of the card (the stack is built again in its slots) - the last call
    const QPointer<PDFAppEditContentLayersService> guard(this);
    updateStatusText();
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT changed();
    }
    if (isSelectedGone && guard && m_context && !PDFDeferredDeletion::isRetired(this))
    {
        m_context->setCardRequested(QLatin1String(PDFAppEditContentCardIds::LAYER), false);
    }
}

void PDFAppEditContentLayersService::onLayerVisibilityChanged(const PDFObjectReference& layer)
{
    Q_UNUSED(layer);
    const QPointer<PDFAppEditContentLayersService> guard(this);
    updateStatusText();
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT changed();
    }
}

void PDFAppEditContentLayersService::onPageChanged()
{
    const QPointer<PDFAppEditContentLayersService> guard(this);
    updateStatusText();
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT changed();
    }
}

void PDFAppEditContentLayersService::onObjectSelectionChanged()
{
    // A selection of objects takes the place of the selected layer in the status bar (and gives it back, when it is
    // empty again); the overlay follows the selection by itself
    updateStatusText();
}

PDFContentLayersModelPointer PDFAppEditContentLayersService::getModel() const
{
    return m_session ? m_session->getLayers() : nullptr;
}

void PDFAppEditContentLayersService::setSelectedLayer(PDFObjectReference layer)
{
    if (m_selectedLayer == layer)
    {
        return;
    }

    m_selectedLayer = layer;

    // The status text, the parts, then the request of the card Layer - the last call (the stack is built again in its
    // slots); each emission may close the tool
    const QPointer<PDFAppEditContentLayersService> guard(this);
    updateStatusText();
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT changed();
    }
    if (guard && m_context && !PDFDeferredDeletion::isRetired(this))
    {
        m_context->setCardRequested(QLatin1String(PDFAppEditContentCardIds::LAYER), layer.isValid());
    }
}

void PDFAppEditContentLayersService::setNameEditing(NameEditing editing, PDFObjectReference layer)
{
    if (m_nameEditing == editing && m_renamedLayer == layer)
    {
        return;
    }
    m_nameEditing = editing;
    m_renamedLayer = editing == NameEditing::Rename ? layer : PDFObjectReference();
    updateStatusText();
}

void PDFAppEditContentLayersService::updateStatusText()
{
    if (!m_context || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const PDFContentLayersModelPointer model = getModel();
    const PDFContentLayer* selected = model ? model->getLayer(m_selectedLayer) : nullptr;
    const PDFContentLayer* renamed = model ? model->getLayer(m_renamedLayer) : nullptr;
    const PDFAppEditContentSelection* selection = m_context->getSelection();
    QString text;
    if (m_nameEditing == NameEditing::NewLayer)
    {
        text = tr("New layer · type its name and press Enter · Esc cancels");
    }
    else if (m_nameEditing == NameEditing::Rename && renamed)
    {
        text = tr("Layer “%1” · type its new name and press Enter · Esc cancels").arg(PDFContentLayers::getDisplayName(*renamed));
    }
    else if (selected && (!selection || selection->isEmpty()))
    {
        // Frames -layers and -layers-hidden; a selection of objects says its own state (R20-8)
        const QString name = PDFContentLayers::getDisplayName(*selected);
        const PDFContentLayerContainerCountsPointer counts = getPageCounts();
        const int count = counts ? int(counts->getCount(selected->reference)) : -1;
        if (m_session && m_session->isLayerHidden(selected->reference))
        {
            text = tr("Layer “%1” is hidden in the editor only · its objects are outlined with dashes · the document still shows it").arg(name);
        }
        else if (count < 0)
        {
            text = tr("Layer “%1” · its objects on this page are outlined").arg(name);
        }
        else if (count == 0)
        {
            text = tr("Layer “%1” · it has no objects on this page").arg(name);
        }
        else if (const size_t outlined = PDFAppEditContentLayersHelper::getOutlinedCount(*counts, selected->reference); outlined < size_t(count))
        {
            // The overlay outlines fewer objects than the layer has (the bound of the overlay, or the list of the counts
            // cut at PDFContentLayerContainerCounts::MAXIMUM_LISTED_OBJECTS): the text says how many it outlines
            text = outlined == 0 ? tr("Layer “%1” · %Ln objects on this page · too many to be outlined", nullptr, count).arg(name)
                                 : tr("Layer “%1” · %Ln objects on this page · the first %2 of them are outlined", nullptr, count).arg(name, PDFAppLocale::formatNumber(qint64(outlined)));
        }
        else
        {
            text = count == 1 ? tr("Layer “%1” · its %Ln object on this page is outlined", nullptr, count).arg(name)
                              : tr("Layer “%1” · its %Ln objects on this page are outlined", nullptr, count).arg(name);
        }
    }

    // The last call (the status bar is foreign code)
    m_context->setPartStatusText(QLatin1String(PDFAppEditContentLayersHelper::STATUS_PART), text, false);
}

PDFContentLayerContainerCountsPointer PDFAppEditContentLayersService::getPageCounts() const
{
    // The edited container: the page shown (also while a group of it is entered: "on this page"), the form or the cell
    // of a level entered - the objects the overlay outlines and the status text counts (R24-5, decision 3 of the last
    // fixes of stage E4)
    const PDFContentContainerPointer container = (m_context && m_session) ? m_session->getContainer(m_context->getContainerKey()) : nullptr;
    if (!container)
    {
        return nullptr;
    }

    // One walk per container object: a command makes a new version (another object), a reloaded session other objects
    if (m_pageCountsContainer.lock() == container && m_pageCounts)
    {
        return m_pageCounts;
    }

    if (container->getNodeCount() <= PDFContentLayers::MAXIMUM_DIRECT_COUNT_NODES)
    {
        m_pageCounts = PDFContentLayers::countLoaded(m_session.data(), container->getKey());
        m_pageCountsContainer = container;
        return m_pageCounts;
    }

    // Above the bound: the job counts it (requested from the event loop - this is a getter); nothing until it delivers
    if (!m_isPageCountsRequested && m_pageCountsJobContainer.lock() != container)
    {
        PDFAppEditContentLayersService* self = const_cast<PDFAppEditContentLayersService*>(this);
        self->m_isPageCountsRequested = true;
        QMetaObject::invokeMethod(self, &PDFAppEditContentLayersService::startPageCounts, Qt::QueuedConnection);
    }
    return nullptr;
}

void PDFAppEditContentLayersService::startPageCounts()
{
    m_isPageCountsRequested = false;
    const PDFContentContainerPointer container = (m_context && m_session) ? m_session->getContainer(m_context->getContainerKey()) : nullptr;
    if (!container || PDFDeferredDeletion::isRetired(this) || m_pageCountsJobContainer.lock() == container ||
        (m_pageCountsContainer.lock() == container && m_pageCounts))
    {
        return;
    }

    // One job at a time: a running one (of an older container) is canceled, its result is dropped by its container
    if (m_pageCountsControl)
    {
        m_pageCountsControl->cancel();
    }
    if (m_pageCountsWatcher)
    {
        m_pageCountsWatcher->disconnect(this);
        m_pageCountsWatcher->deleteLater();
        m_pageCountsWatcher = nullptr;
    }

    // The job holds the immutable container and the document by shared pointers
    m_pageCountsJobContainer = container;
    m_pageCountsControl = std::make_shared<PDFAppEditContentLayersJobControl>();
    m_pageCountsWatcher = new QFutureWatcher<PDFContentLayerContainerCountsPointer>(this);
    connect(m_pageCountsWatcher, &QFutureWatcherBase::finished, this, &PDFAppEditContentLayersService::onPageCountsFinished);
    m_pageCountsWatcher->setFuture(QtConcurrent::run(&PDFAppEditContentLayersService::pageCountJob, container, m_session->getDocumentWithReplacedObjects(), m_pageCountsControl));
}

PDFContentLayerContainerCountsPointer PDFAppEditContentLayersService::pageCountJob(PDFContentContainerPointer container, PDFDocumentPointer document,
                                                                                  std::shared_ptr<PDFAppEditContentLayersJobControl> control)
{
    return PDFContentLayerCounter::countContainer(std::move(container), document.data(), control.get());
}

void PDFAppEditContentLayersService::onPageCountsFinished()
{
    QFutureWatcher<PDFContentLayerContainerCountsPointer>* watcher = m_pageCountsWatcher;
    m_pageCountsWatcher = nullptr;
    if (!watcher)
    {
        return;
    }

    const PDFContentLayerContainerCountsPointer counts = watcher->result();
    watcher->deleteLater();
    const PDFContentContainerPointer jobContainer = m_pageCountsJobContainer.lock();
    m_pageCountsJobContainer.reset();
    const PDFContentContainerPointer container = (m_context && m_session) ? m_session->getContainer(m_context->getContainerKey()) : nullptr;
    if (!counts || !container || jobContainer != container || PDFDeferredDeletion::isRetired(this))
    {
        // Canceled or of a container, which is not edited any more: the getter asks again for the current one
        if (container && !PDFDeferredDeletion::isRetired(this))
        {
            getPageCounts();
        }
        return;
    }

    m_pageCounts = counts;
    m_pageCountsContainer = container;
    const QPointer<PDFAppEditContentLayersService> guard(this);
    updateStatusText();
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT changed();
    }
}

PDFInteger PDFAppEditContentLayersService::getPageCount(PDFObjectReference layer) const
{
    const PDFContentLayerContainerCountsPointer counts = getPageCounts();
    return counts ? counts->getCount(layer) : 0;
}

PDFInteger PDFAppEditContentLayersService::getDocumentCount(PDFObjectReference layer, bool* isFinal) const
{
    PDFInteger count = 0;
    bool isEveryLoadedCounted = true;
    std::set<PDFContentContainerKey> loaded;
    if (m_session)
    {
        // One walk per loaded container (the edited one by its cached counts); a container above the bound counts by
        // the item of the job (the version of the document, the count is then not final)
        const PDFContentContainerKey editedKey = m_context ? m_context->getContainerKey() : PDFContentContainerKey();
        for (const PDFContentContainerKey& key : m_session->getContainerKeys())
        {
            const PDFContentLayerContainerCountsPointer counts = (key == editedKey) ? getPageCounts() : PDFContentLayers::countLoaded(m_session.data(), key);
            if (counts)
            {
                loaded.insert(key);
                count += counts->getCount(layer);
            }
            else
            {
                isEveryLoadedCounted = false;
            }
        }
    }

    if (m_counts)
    {
        for (const PDFContentLayerCounts::Item& item : m_counts->items)
        {
            if (item.layer == layer && !loaded.count(item.container))
            {
                count += item.count;
            }
        }
    }

    if (isFinal)
    {
        *isFinal = isEveryLoadedCounted && m_hasCounts && m_session && m_countsRevision == m_session->getReplacedObjectsRevision() && m_counts && m_counts->isComplete;
    }
    return count;
}

QString PDFAppEditContentLayersService::getProposedName() const
{
    // The frames-against-the-plan item 13: "Layer N" with the first free number
    const PDFContentLayersModelPointer model = getModel();
    std::set<QString> names;
    if (model)
    {
        for (const PDFContentLayer& layer : model->getLayers())
        {
            names.insert(layer.name);
        }
    }
    for (int number = 1; number <= int(PDFContentLayersModel::MAXIMUM_LAYERS) + 1; ++number)
    {
        const QString name = tr("Layer %1").arg(number);
        if (!names.count(name))
        {
            return name;
        }
    }
    return tr("Layer");
}

void PDFAppEditContentLayersService::requestNewLayerRow()
{
    Q_EMIT newLayerRowRequested();
}

void PDFAppEditContentLayersService::requestRename()
{
    if (m_selectedLayer.isValid())
    {
        Q_EMIT renameRequested(m_selectedLayer);
    }
}

void PDFAppEditContentLayersService::startCounts()
{
    const PDFContentLayersModelPointer model = getModel();
    if (!m_session || !model || model->getLayers().empty() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const quint64 revision = m_session->getReplacedObjectsRevision();
    if (m_hasCounts && m_countsRevision == revision)
    {
        return;
    }

    if (m_countsWatcher)
    {
        // One job at a time: the running one is canceled, the next starts when it has ended
        if (m_countsJobRevision != revision)
        {
            m_countsControl->cancel();
            m_isCountsRestartPending = true;
        }
        return;
    }

    // The job reads only the immutable document of the table of replaced objects (shared pointer)
    m_countsJobRevision = revision;
    m_countsControl = std::make_shared<PDFAppEditContentLayersJobControl>();
    m_countsWatcher = new QFutureWatcher<PDFContentLayerCountsPointer>(this);
    connect(m_countsWatcher, &QFutureWatcherBase::finished, this, &PDFAppEditContentLayersService::onCountsFinished);
    m_countsWatcher->setFuture(QtConcurrent::run(&PDFAppEditContentLayersService::countJob, m_session->getDocumentWithReplacedObjects(), m_countsControl));
}

PDFContentLayerCountsPointer PDFAppEditContentLayersService::countJob(PDFDocumentPointer document, std::shared_ptr<PDFAppEditContentLayersJobControl> control)
{
    return PDFContentLayerCounter::count(document.data(), control.get());
}

PDFContentLayerUsagePointer PDFAppEditContentLayersService::usageJob(PDFDocumentPointer document, quint64 revision, std::shared_ptr<PDFAppEditContentLayersJobControl> control)
{
    return PDFContentLayerCounter::collectUsage(document.data(), revision, control.get());
}

void PDFAppEditContentLayersService::onCountsFinished()
{
    QFutureWatcher<PDFContentLayerCountsPointer>* watcher = m_countsWatcher;
    m_countsWatcher = nullptr;
    if (!watcher)
    {
        return;
    }

    const PDFContentLayerCountsPointer counts = watcher->result();
    watcher->deleteLater();
    if (counts && m_countsControl && !m_countsControl->isOperationCanceled())
    {
        m_counts = counts;
        m_countsRevision = m_countsJobRevision;
        m_hasCounts = true;
    }

    if (m_isCountsRestartPending)
    {
        m_isCountsRestartPending = false;
        startCounts();
    }
    Q_EMIT changed();
}

void PDFAppEditContentLayersService::requestDelete(PDFObjectReference layer)
{
    const PDFContentLayersModelPointer model = getModel();
    if (!m_session || !model || !model->getLayer(layer) || m_deleteDialog || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    if (m_usageWatcher)
    {
        // The worker of a dialog canceled before it delivered: dropped (it ends alone)
        m_usageControl->cancel();
        m_usageWatcher->disconnect(this);
        m_usageWatcher->deleteLater();
        m_usageWatcher = nullptr;
    }

    // The dialog opens at once (zadani.md 12.2, QE.5); the uses of the groups are collected in a worker meanwhile - the
    // number of the pages is shown and the buttons of the deletion are enabled, when they are there
    m_deleteLayer = layer;
    m_deleteUsage.reset();
    m_usageControl = std::make_shared<PDFAppEditContentLayersJobControl>();
    m_usageWatcher = new QFutureWatcher<PDFContentLayerUsagePointer>(this);
    connect(m_usageWatcher, &QFutureWatcherBase::finished, this, &PDFAppEditContentLayersService::onUsageFinished);
    m_usageWatcher->setFuture(QtConcurrent::run(&PDFAppEditContentLayersService::usageJob, m_session->getDocumentWithReplacedObjects(),
                                                m_session->getReplacedObjectsRevision(), m_usageControl));
    openDeleteDialog();
}

void PDFAppEditContentLayersService::onUsageFinished()
{
    QFutureWatcher<PDFContentLayerUsagePointer>* watcher = m_usageWatcher;
    m_usageWatcher = nullptr;
    if (!watcher)
    {
        return;
    }

    const PDFContentLayerUsagePointer usage = watcher->result();
    watcher->deleteLater();
    const PDFContentLayersModelPointer model = getModel();
    const PDFContentLayer* layer = model ? model->getLayer(m_deleteLayer) : nullptr;
    if (!usage || !m_usageControl || m_usageControl->isOperationCanceled() || !m_deleteDialog || !layer)
    {
        return;
    }

    // The number of the pages, then the buttons of the deletion (the user decides now)
    m_deleteUsage = usage;
    auto it = usage->uses.find(m_deleteLayer);
    const int pageCount = it != usage->uses.cend() ? int(it->second.pageCount) : 0;
    // FX28 (L4): a layer no page uses says so, never "used on 0 pages"
    QString pages = pageCount == 1 ? tr("The layer is used on %Ln page of the document.", nullptr, pageCount) : tr("The layer is used on %Ln pages of the document.", nullptr, pageCount);
    if (pageCount == 0)
    {
        pages = tr("The layer is not used on any page of the document.");
    }
    m_deleteDialog->setText(pages + QLatin1Char(' ') +
                            tr("Keep Content leaves its objects in the document, always visible; Delete Content removes them from every page. Undo brings the layer back while the tool is open."));
    for (QPushButton* button : { m_deleteKeepButton.data(), m_deleteContentButton.data() })
    {
        if (button)
        {
            button->setEnabled(true);
        }
    }
}

void PDFAppEditContentLayersService::openDeleteDialog()
{
    const PDFContentLayersModelPointer model = getModel();
    const PDFContentLayer* layer = model ? model->getLayer(m_deleteLayer) : nullptr;
    if (!m_context || !layer || !m_context->isEditingAllowed())
    {
        return;
    }

    m_deleteMode = PDFContentLayerContentMode::KeepContent;

    // No frame (zadani.md 2.9): built after -clear-confirm - Cancel (Primary, leading), Keep Content, Delete Content; the
    // two buttons of the deletion wait for the uses
    const QString title = tr("Delete layer “%1”?").arg(PDFContentLayers::getDisplayName(*layer));
    const QString text = tr("The pages, which use the layer, are being counted…");

    QWidget* parent = m_context->getDialogParent();
    PDFMessageBox* dialog = new PDFMessageBox(PDFThemeIcons::Badge::Critical, title, text, QDialogButtonBox::NoButton, parent);
    PDFDeferredDeletion::setOwner(dialog, this);
    dialog->setObjectName(QStringLiteral("editContentDeleteLayerDialog"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    QPushButton* cancel = dialog->addActionButton(tr("Cancel"), PDFMessageBox::ActionPosition::Leading, true);
    cancel->setObjectName(QStringLiteral("editContentDeleteLayerCancel"));
    connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
    QPushButton* keep = dialog->addActionButton(tr("Keep Content"), PDFMessageBox::ActionPosition::Trailing, false);
    keep->setObjectName(QStringLiteral("editContentDeleteLayerKeep"));
    keep->setEnabled(false);
    connect(keep, &QPushButton::clicked, this, &PDFAppEditContentLayersService::onDeleteKeepClicked);
    QPushButton* remove = dialog->addActionButton(tr("Delete Content"), PDFMessageBox::ActionPosition::Trailing, false);
    remove->setObjectName(QStringLiteral("editContentDeleteLayerContent"));
    remove->setIcon(PDFThemeIcons::getIcon(QStringLiteral("trash")));
    remove->setEnabled(false);
    connect(remove, &QPushButton::clicked, this, &PDFAppEditContentLayersService::onDeleteContentClicked);
    m_deleteDialog = dialog;
    m_deleteKeepButton = keep;
    m_deleteContentButton = remove;

    PDFAppMainWindow::prepareDialog(dialog, parent);
    PDFAppDialogAnswer::show(dialog, this, &PDFAppEditContentLayersService::onDeleteAnswered);
}

void PDFAppEditContentLayersService::onDeleteKeepClicked()
{
    m_deleteMode = PDFContentLayerContentMode::KeepContent;
    if (m_deleteDialog)
    {
        m_deleteDialog->accept();
    }
}

void PDFAppEditContentLayersService::onDeleteContentClicked()
{
    m_deleteMode = PDFContentLayerContentMode::DeleteContent;
    if (m_deleteDialog)
    {
        m_deleteDialog->accept();
    }
}

void PDFAppEditContentLayersService::onDeleteAnswered(int code)
{
    const PDFContentLayerUsagePointer usage = std::move(m_deleteUsage);
    m_deleteUsage.reset();
    if (m_usageControl)
    {
        // Canceled before the worker delivered: its result is dropped
        m_usageControl->cancel();
    }
    if (code != QDialog::Accepted || !usage || !m_context || PDFDeferredDeletion::isRetired(this) || !m_context->isEditingAllowed())
    {
        return;
    }

    // One undo step; a refusal (a visibility expression, a blocked object) is told by commandRefused. The last call.
    m_context->execute(PDFContentLayerCommands::createDeleteLayer(m_deleteLayer, m_deleteMode, usage));
}

void PDFAppEditContentLayersService::selectOnPage(PDFObjectReference layer)
{
    PDFAppEditContentSelection* selection = m_context ? m_context->getSelection() : nullptr;
    const PDFContentContainerPointer container = m_context ? m_context->getContainer() : nullptr;
    if (!selection || !container || !m_session || !layer.isValid())
    {
        return;
    }

    // The objects of the layer as the rows of the edited root, which hold them (each once)
    const PDFContentNodeReference root = m_context->getEditedRoot();
    std::vector<PDFContentNodeReference> nodes;
    std::set<PDFContentNodeId> seen;
    for (const PDFContentNodeId& id : PDFContentLayers::getObjects(m_session.data(), container->getKey(), layer))
    {
        const PDFContentNodeId child = PDFAppEditContentLayersHelper::getRootChild(*container, root.node, id);
        if (child.isValid() && seen.insert(child).second)
        {
            nodes.push_back(PDFContentNodeReference{ container->getKey(), child });
        }
    }

    // The last call: the slots of the selection may close the tool
    selection->setNodes(nodes);
}

void PDFAppEditContentLayersService::retire()
{
    for (const std::shared_ptr<PDFAppEditContentLayersJobControl>& control : { m_countsControl, m_usageControl, m_pageCountsControl })
    {
        if (control)
        {
            control->cancel();
        }
    }
    m_isCountsRestartPending = false;
    if (m_context)
    {
        m_context->setPartStatusText(QLatin1String(PDFAppEditContentLayersHelper::STATUS_PART), QString(), false);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  The tab
// ---------------------------------------------------------------------------------------------------------------------

PDFAppEditContentLayersTab::PDFAppEditContentLayersTab(PDFAppEditContentContext* context, QWidget* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_context(context),
    m_service(PDFAppEditContentLayersService::find(context))
{
    setObjectName(QStringLiteral("editContentLayers"));

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(PDFAppPanelWidgets::CONTENT_PADDING_SIDE, 8, PDFAppPanelWidgets::CONTENT_PADDING_SIDE, PDFAppPanelWidgets::CONTENT_PADDING_BOTTOM);
    layout->setSpacing(8);

    // The header (frame -layers): "Layers" / "Document · 7 layers · 2 hidden in the editor", the button of a new layer
    QHBoxLayout* headerLayout = new QHBoxLayout();
    headerLayout->setContentsMargins(0, 0, 0, 0);
    QVBoxLayout* titleLayout = new QVBoxLayout();
    titleLayout->setContentsMargins(0, 0, 0, 0);
    titleLayout->setSpacing(0);
    m_title = new PDFAppHeaderText(PDFThemeFonts::getFont(QFont::DemiBold, 14), PDFThemeColors::TextPrimary, this);
    m_title->setObjectName(QStringLiteral("editContentLayersTitle"));
    m_subtitle = new PDFAppHeaderText(PDFThemeFonts::getFont(QFont::Normal, 11), PDFThemeColors::TextMuted, this);
    m_subtitle->setObjectName(QStringLiteral("editContentLayersSubtitle"));
    titleLayout->addWidget(m_title);
    titleLayout->addWidget(m_subtitle);
    headerLayout->addLayout(titleLayout, 1);
    QToolButton* newButton = PDFAppPanelWidgets::createHeaderButton(this, QStringLiteral("layer-add"), tr("New Layer"), QStringLiteral("editContentLayersNew"));
    headerLayout->addWidget(newButton, 0, Qt::AlignTop);
    layout->addLayout(headerLayout);
    connect(newButton, &QToolButton::clicked, this, &PDFAppEditContentLayersTab::onNewLayerClicked);

    m_model = new PDFAppEditContentLayersModel(context, this);
    m_tree = new PDFTreeView(this);
    m_tree->setObjectName(QStringLiteral("editContentLayersTree"));
    m_tree->setHeaderHidden(true);
    // Frame 0.2: no branch decoration, the eye stays at x = 6 for a nested layer - the delegate moves only the icon
    m_tree->setRootIsDecorated(false);
    m_tree->setIndentation(0);
    m_tree->setItemsExpandable(false);
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tree->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tree->setAcceptDrops(true);
    m_tree->setDropIndicatorShown(false);
    m_tree->setDragDropMode(QAbstractItemView::DropOnly);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    PDFAppPanelWidgets::prepareView(m_tree);
    PDFAppEditContentLayersDelegate* delegate = new PDFAppEditContentLayersDelegate(m_tree);
    m_tree->setItemDelegate(delegate);
    m_tree->setModel(m_model);
    m_tree->viewport()->installEventFilter(this);
    layout->addWidget(m_tree, 1);

    // A document without layers (no frame: the text of the package)
    PDFAppParagraph* empty = new PDFAppParagraph(PDFThemeFonts::getFont(QFont::Normal, 11), 13, PDFThemeColors::TextTertiary, this);
    empty->setObjectName(QStringLiteral("editContentLayersEmpty"));
    m_emptyText = empty;
    layout->addWidget(empty);

    // The note under the list (frame 0.2: 11 text/muted)
    PDFAppParagraph* note = new PDFAppParagraph(PDFThemeFonts::getFont(QFont::Normal, 11), 13, PDFThemeColors::TextMuted, this);
    note->setObjectName(QStringLiteral("editContentLayersNote"));
    m_note = note;
    layout->addWidget(note);

    // The signals of the view from the event loop (a slot changes the state of the tool)
    PDFAppItemViewSignalRelay* relay = new PDFAppItemViewSignalRelay(m_tree, this);
    connect(relay, &PDFAppItemViewSignalRelay::selectionChanged, this, &PDFAppEditContentLayersTab::onSelectionChanged);
    connect(delegate, &PDFRowDelegate::actionTriggered, this, &PDFAppEditContentLayersTab::onActionTriggered);
    connect(m_tree.data(), &QWidget::customContextMenuRequested, this, &PDFAppEditContentLayersTab::onContextMenuRequested);
    if (context)
    {
        // A name typed in the row is given before Undo, Apply, a switch of the page or of the tool (zadani_gui.md 4.19)
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::pendingEditsCommitRequested, this, &PDFAppEditContentLayersTab::onPendingEditsCommitRequested);

        // R24-7: Preview switched on (a run started) while the name is typed - the name is given while the editing is
        // still allowed, as the text editor finishes its typing (never dropped without a word)
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::editingAboutToStop, this, &PDFAppEditContentLayersTab::onPendingEditsCommitRequested);
    }

    if (m_service)
    {
        PDFDeferredDeletion::connect(m_service.data(), &PDFAppEditContentLayersService::changed, this, &PDFAppEditContentLayersTab::onChanged);
        PDFDeferredDeletion::connect(m_service.data(), &PDFAppEditContentLayersService::newLayerRowRequested, this, &PDFAppEditContentLayersTab::onNewLayerRowRequested);
        PDFDeferredDeletion::connect(m_service.data(), &PDFAppEditContentLayersService::renameRequested, this, &PDFAppEditContentLayersTab::onRenameRequested);
        m_service->startCounts();

        // The tab is built again at a change of the language: the status text of the service in the new language, from
        // the event loop (no emission inside of the constructor of a part)
        QMetaObject::invokeMethod(m_service.data(), &PDFAppEditContentLayersService::updateStatusText, Qt::QueuedConnection);
    }

    updateRows();
    updateTexts();
}

PDFAppEditContentLayersTab::~PDFAppEditContentLayersTab() = default;

void PDFAppEditContentLayersTab::retire()
{
    // A name typed and not given is forgotten (as a field of a card at retire); the texts of the part are taken away
    const bool wasNaming = m_isNameEditorOpen;
    m_isNameEditorOpen = false;
    m_renamedLayer = PDFObjectReference();
    m_dropTarget = PDFObjectReference();
    if (m_context)
    {
        m_context->setPartStatusText(QStringLiteral("layers-drag"), QString(), true);
    }
    if (wasNaming && m_service)
    {
        m_service->setNameEditing(PDFAppEditContentLayersService::NameEditing::None, PDFObjectReference());
    }
}

void PDFAppEditContentLayersTab::changeEvent(QEvent* event)
{
    BaseClass::changeEvent(event);
    if (event->type() == QEvent::LanguageChange)
    {
        updateRows();
        updateTexts();
    }
}

void PDFAppEditContentLayersTab::showEvent(QShowEvent* event)
{
    BaseClass::showEvent(event);
    if (m_isRowsDirty)
    {
        // A change came while the tab was hidden: the rows are built now, from the event loop
        QMetaObject::invokeMethod(this, &PDFAppEditContentLayersTab::onChanged, Qt::QueuedConnection);
    }
}

bool PDFAppEditContentLayersTab::eventFilter(QObject* watched, QEvent* event)
{
    if (m_nameEditor && watched == m_nameEditor.data())
    {
        switch (event->type())
        {
            case QEvent::ShortcutOverride:
            {
                // Esc and Enter belong to the field: the Esc action of the tool (the shell, WidgetWithChildrenShortcut)
                // and the actions of Enter must not take them (R20-2)
                const QKeyEvent* keyEvent = static_cast<const QKeyEvent*>(event);
                const int key = keyEvent->key();
                if ((keyEvent->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier && (key == Qt::Key_Escape || key == Qt::Key_Return || key == Qt::Key_Enter))
                {
                    event->accept();
                    return true;
                }
                break;
            }

            case QEvent::KeyPress:
                if (static_cast<const QKeyEvent*>(event)->key() == Qt::Key_Escape)
                {
                    // Nothing is created or renamed (item 13); from the event loop, the field is the receiver of the event
                    QMetaObject::invokeMethod(this, &PDFAppEditContentLayersTab::onNameEditCanceled, Qt::QueuedConnection);
                    return true;
                }
                break;

            case QEvent::FocusOut:
            {
                // The loss of the focus gives the name, as a field of a card (R20-3); not a switch of the window or a
                // popup of the field. From the event loop: the field is the receiver of the event
                const Qt::FocusReason reason = static_cast<const QFocusEvent*>(event)->reason();
                if (reason != Qt::ActiveWindowFocusReason && reason != Qt::PopupFocusReason)
                {
                    m_lostFocusEditor = m_nameEditor;
                    QMetaObject::invokeMethod(this, &PDFAppEditContentLayersTab::onNameFocusLost, Qt::QueuedConnection);
                }
                break;
            }

            default:
                break;
        }
    }

    if (m_tree && watched == m_tree->viewport() && handleDragEvent(event))
    {
        return true;
    }
    return BaseClass::eventFilter(watched, event);
}

bool PDFAppEditContentLayersTab::isDragOfTool(const QObject* source) const
{
    // A drag of the canvas or of the tab Objects of this tool: its source is a widget inside of the host of the tool
    // (the key widget holds the canvas and the panels); a drag of another document or application is refused (R20-17)
    if (!source || !m_context)
    {
        return false;
    }

    const QWidget* widget = qobject_cast<const QWidget*>(source);
    if (!widget)
    {
        // A source, which is no widget (a tool of the canvas): an object of this context (bounded by the depth of the
        // objects of a tool)
        const QObject* object = source;
        for (int depth = 0; object && depth < 64; ++depth, object = object->parent())
        {
            if (object == m_context.data())
            {
                return true;
            }
        }
        return false;
    }
    if (const QWidget* host = m_context->getDialogParent())
    {
        return widget == host || host->isAncestorOf(widget);
    }
    return widget->window() == window() || widget == m_context->getView();
}

bool PDFAppEditContentLayersTab::isTreeAt(const PDFAppEditContentContext* context, const QPoint& globalPosition)
{
    // The widget under the point (the top window there; the mouse grab of the canvas does not matter), its tab found
    // by its parents (bounded by the depth of the widgets of a window)
    QWidget* widget = context ? QApplication::widgetAt(globalPosition) : nullptr;
    const QWidget* current = widget;
    for (int depth = 0; current && depth < 64; ++depth, current = current->parentWidget())
    {
        if (const PDFAppEditContentLayersTab* tab = qobject_cast<const PDFAppEditContentLayersTab*>(current))
        {
            const PDFTreeView* tree = tab->m_tree.data();
            return tab->m_context.data() == context && tree && tree->isVisible() && (widget == tree || tree->isAncestorOf(widget)) &&
                   !PDFDeferredDeletion::isRetired(tab);
        }
    }
    return false;
}

bool PDFAppEditContentLayersTab::handleDragEvent(QEvent* event)
{
    switch (event->type())
    {
        case QEvent::DragEnter:
        case QEvent::DragMove:
        case QEvent::Drop:
        {
            QDropEvent* dropEvent = static_cast<QDropEvent*>(event);
            const bool isNodes = dropEvent->mimeData() && dropEvent->mimeData()->hasFormat(QString::fromLatin1(PDFAppEditContentView::NODES_MIME_TYPE));
            if (isNodes && !isDragOfTool(dropEvent->source()))
            {
                // Another document or application: no target, no drop (R20-17)
                setDropTarget(PDFObjectReference(), 0);
                dropEvent->ignore();
                return true;
            }
            if (event->type() == QEvent::Drop || !isNodes)
            {
                // The view drops (the model queues AssignLayer); the mark of the target ends
                setDropTarget(PDFObjectReference(), 0);
                return false;
            }
            const QModelIndex index = m_tree->indexAt(dropEvent->position().toPoint());
            const int count = m_context ? int(m_context->getChangeableSelection().size()) : 0;
            setDropTarget(index.data(KindRole).toInt() == LayerKind ? index.data(LayerRole).value<PDFObjectReference>() : PDFObjectReference(), count);
            return false;
        }

        case QEvent::DragLeave:
            setDropTarget(PDFObjectReference(), 0);
            return false;

        default:
            return false;
    }
}

void PDFAppEditContentLayersTab::setDropTarget(PDFObjectReference layer, int objectCount)
{
    const QModelIndex index = findLayer(layer);
    if (!index.isValid())
    {
        layer = PDFObjectReference();
    }
    if (layer != m_dropTarget && m_model)
    {
        const QModelIndex previous = findLayer(m_dropTarget);
        if (previous.isValid())
        {
            m_model->setData(previous, false, IsDropTargetRole);
        }
        if (index.isValid())
        {
            m_model->setData(index, true, IsDropTargetRole);
        }
        m_dropTarget = layer;
    }

    // Frame -layers-assign; shown also while the drag of the tool Select runs (the last call: the status bar)
    const PDFContentLayersModelPointer model = m_service ? m_service->getModel() : nullptr;
    const PDFContentLayer* target = model ? model->getLayer(layer) : nullptr;
    const QString text = target ? (objectCount == 1 ? tr("Dragging %Ln object onto the layer “%1” · release to move it there", nullptr, objectCount)
                                                    : tr("Dragging %Ln objects onto the layer “%1” · release to move them there", nullptr, objectCount))
                                      .arg(PDFContentLayers::getDisplayName(*target))
                                : QString();
    if (m_context)
    {
        m_context->setPartStatusText(QStringLiteral("layers-drag"), text, true);
    }
}

QModelIndex PDFAppEditContentLayersTab::findLayer(PDFObjectReference layer) const
{
    if (!m_model || !layer.isValid())
    {
        return QModelIndex();
    }

    // The rows of the tree, depth first (bounded by the items of the model)
    std::vector<QModelIndex> stack = { QModelIndex() };
    while (!stack.empty())
    {
        const QModelIndex parent = stack.back();
        stack.pop_back();
        for (int row = 0; row < m_model->rowCount(parent); ++row)
        {
            const QModelIndex index = m_model->index(row, 0, parent);
            if (index.data(LayerRole).value<PDFObjectReference>() == layer && index.data(KindRole).toInt() == LayerKind)
            {
                return index;
            }
            stack.push_back(index);
        }
    }
    return QModelIndex();
}

QStandardItem* PDFAppEditContentLayersTab::createLayerItem(const PDFContentLayer& layer, const PDFContentLayerContainerCounts* counts, int depth) const
{
    // The count of the row from the counts of the page (one walk for all rows); empty while the page is counted
    const bool isHidden = m_context && m_context->getSession() ? m_context->getSession()->isLayerHidden(layer.reference) : false;
    const QString countText = counts ? PDFAppEditContentLayersHelper::getCountText(counts->getCount(layer.reference)) : QString();
    QStandardItem* item = new QStandardItem(PDFContentLayers::getDisplayName(layer));
    item->setData(QVariant::fromValue(layer.reference), LayerRole);
    item->setData(int(LayerKind), KindRole);
    item->setData(isHidden, IsHiddenRole);
    item->setData(layer.isLocked, IsLockedRole);
    item->setData(countText, CountTextRole);
    item->setData(depth, DepthRole);
    item->setToolTip(PDFContentLayers::getDisplayName(layer));

    // A screen reader hears the state of the row, as the rows of the tab Objects say theirs (R21-17)
    QStringList description;
    if (isHidden)
    {
        description << tr("Hidden in the editor");
    }
    if (layer.isLocked)
    {
        description << tr("Locked");
    }
    if (!countText.isEmpty())
    {
        description << countText;
    }
    item->setData(description.join(QStringLiteral(", ")), Qt::AccessibleDescriptionRole);
    return item;
}

void PDFAppEditContentLayersTab::appendItems(const std::vector<PDFContentLayerOrderItem>& items, QStandardItem* parent, std::set<PDFObjectReference>* shown, int depth)
{
    const PDFContentLayersModelPointer model = m_service ? m_service->getModel() : nullptr;
    if (!model || depth > PDFContentLayersModel::MAXIMUM_ORDER_DEPTH + 1)
    {
        return;
    }

    const PDFContentLayerContainerCountsPointer counts = m_service->getPageCounts();
    const int level = parent ? parent->data(DepthRole).toInt() + 1 : 0;
    for (const PDFContentLayerOrderItem& item : items)
    {
        QStandardItem* row = nullptr;
        switch (item.kind)
        {
            case PDFContentLayerOrderItem::Kind::Layer:
            {
                const PDFContentLayer* layer = model->getLayer(item.layer);
                if (!layer || item.isDuplicate || !shown->insert(item.layer).second)
                {
                    break;
                }
                row = createLayerItem(*layer, counts.get(), level);
                break;
            }

            case PDFContentLayerOrderItem::Kind::Label:
                row = new QStandardItem(item.label);
                row->setData(int(LabelKind), KindRole);
                row->setData(level, DepthRole);
                break;

            case PDFContentLayerOrderItem::Kind::List:
                // A list without a label shows its children at its place
                appendItems(item.children, parent, shown, depth + 1);
                break;

            case PDFContentLayerOrderItem::Kind::Other:
                break;
        }

        if (row)
        {
            if (parent)
            {
                parent->appendRow(row);
            }
            else
            {
                m_model->appendRow(row);
            }
            appendItems(item.children, row, shown, depth + 1);
        }
    }
}

void PDFAppEditContentLayersTab::updateRows()
{
    if (!m_model || m_isUpdating)
    {
        return;
    }

    m_isUpdating = true;
    m_isRowsDirty = false;

    // A field of the name stays open across the rebuild: its text, its cursor, its selection (R24-6: the proposed name
    // selected stays selected - the first key replaces it) and its focus are placed into the new rows
    const bool isNaming = m_isNameEditorOpen;
    const QString nameText = m_nameEditor ? m_nameEditor->text() : QString();
    const bool hasNameFocus = m_nameEditor && m_nameEditor->hasFocus();
    const int nameCursor = m_nameEditor ? m_nameEditor->cursorPosition() : 0;
    const int nameSelectionStart = m_nameEditor && m_nameEditor->hasSelectedText() ? m_nameEditor->selectionStart() : -1;
    const int nameSelectionLength = m_nameEditor ? int(m_nameEditor->selectedText().size()) : 0;
    releaseNameEditor();
    m_dropTarget = PDFObjectReference();
    m_model->clear();

    const PDFContentLayersModelPointer model = m_service ? m_service->getModel() : nullptr;
    if (model)
    {
        std::set<PDFObjectReference> shown;
        appendItems(model->getOrder(), nullptr, &shown, 0);

        // The layers, which the order does not name, at the end of the top level
        const PDFContentLayerContainerCountsPointer counts = m_service->getPageCounts();
        for (const PDFContentLayer& layer : model->getLayers())
        {
            if (!shown.count(layer.reference))
            {
                m_model->appendRow(createLayerItem(layer, counts.get(), 0));
            }
        }

        if (!model->getLayers().empty())
        {
            QStandardItem* none = new QStandardItem(tr("Not in a layer"));
            none->setData(int(NoLayerKind), KindRole);
            none->setData(counts ? PDFAppEditContentLayersHelper::getCountText(counts->getCount(PDFObjectReference())) : QString(), CountTextRole);
            none->setData(0, DepthRole);
            m_model->appendRow(none);
        }
    }

    m_tree->expandAll();
    if (m_service && m_service->getSelectedLayer().isValid())
    {
        const QModelIndex index = findLayer(m_service->getSelectedLayer());
        if (index.isValid())
        {
            m_tree->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
        }
    }

    if (isNaming && placeNameEditor(nameText, hasNameFocus) && m_nameEditor)
    {
        if (nameSelectionStart >= 0)
        {
            // The selection with the cursor at its side, where it was (a selection made backwards keeps the cursor at
            // its start)
            const bool isCursorAtStart = nameCursor == nameSelectionStart;
            m_nameEditor->setSelection(isCursorAtStart ? nameSelectionStart + nameSelectionLength : nameSelectionStart,
                                       isCursorAtStart ? -nameSelectionLength : nameSelectionLength);
        }
        else
        {
            m_nameEditor->setCursorPosition(nameCursor);
        }
    }
    m_isUpdating = false;
}

void PDFAppEditContentLayersTab::updateTexts()
{
    if (m_title)
    {
        m_title->setHeaderText(tr("Layers"));
    }

    const PDFContentLayersModelPointer model = m_service ? m_service->getModel() : nullptr;
    const PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr;
    QStringList parts = { tr("Document") };
    if (model && !model->getLayers().empty())
    {
        int hidden = 0;
        for (const PDFContentLayer& layer : model->getLayers())
        {
            hidden += session && session->isLayerHidden(layer.reference) ? 1 : 0;
        }
        parts << tr("%Ln layers", nullptr, int(model->getLayers().size()));
        if (hidden > 0)
        {
            parts << tr("%Ln hidden in the editor", nullptr, hidden);
        }
    }
    else if (model)
    {
        parts << tr("no layers");
    }
    if (m_subtitle)
    {
        m_subtitle->setHeaderText(parts.join(PDFComponentPainter::getDetailSeparator()));
    }

    const bool isEmpty = model && model->getLayers().empty();
    if (PDFAppParagraph* empty = qobject_cast<PDFAppParagraph*>(m_emptyText.data()))
    {
        empty->setText(isEmpty ? tr("The document has no layers. Make one with the button above, then move objects to it with Move to Layer.") : QString());
        empty->setVisible(isEmpty);
    }
    if (PDFAppParagraph* note = qobject_cast<PDFAppParagraph*>(m_note.data()))
    {
        // Frame 0.2, the note under the list
        note->setText(tr("The eye shows or hides a layer in the editor only. What a reader sees first is the Initial state in the layer properties. "
                         "Drag objects from the page onto a layer, or use Move to Layer in the menu of an object."));
        note->setVisible(model && !isEmpty);
    }
}

void PDFAppEditContentLayersTab::onChanged()
{
    if (!isVisible())
    {
        // The rows of a hidden tab are not built (no walk of the page per command, R20-1): when it is shown
        m_isRowsDirty = true;
        return;
    }

    if (m_isNameEditorOpen)
    {
        // A change, which takes the layer or the session of the field away, cancels the naming (R20-3)
        const PDFContentLayersModelPointer model = m_service ? m_service->getModel() : nullptr;
        const bool isSessionGone = !m_context || m_context->getSession() != m_nameSession.data();
        const bool isLayerGone = !model || (m_renamedLayer.isValid() && !model->getLayer(m_renamedLayer));
        if (isSessionGone || isLayerGone)
        {
            endNaming();
        }
    }

    if (m_service)
    {
        m_service->startCounts();
    }
    updateRows();
    updateTexts();

    // The status text of a canceled naming - the last call
    if (!m_isNameEditorOpen && m_service)
    {
        m_service->setNameEditing(PDFAppEditContentLayersService::NameEditing::None, PDFObjectReference());
    }
}

void PDFAppEditContentLayersTab::onNewLayerClicked()
{
    if (m_context)
    {
        m_context->triggerAction(QLatin1String(PDFAppEditContentActionIds::LAYER_NEW));
    }
}

void PDFAppEditContentLayersTab::onNewLayerRowRequested()
{
    openNameEditor(PDFObjectReference());
}

void PDFAppEditContentLayersTab::onRenameRequested(const PDFObjectReference& layer)
{
    if (layer.isValid())
    {
        openNameEditor(layer);
    }
}

void PDFAppEditContentLayersTab::openNameEditor(PDFObjectReference layer)
{
    const PDFContentLayersModelPointer model = m_service ? m_service->getModel() : nullptr;
    const PDFContentLayer* renamed = model ? model->getLayer(layer) : nullptr;
    if (!m_model || !model || m_isNameEditorOpen || !m_context || (layer.isValid() && !renamed))
    {
        return;
    }

    // The rows of a tab, which was hidden, first (the field goes into the current rows)
    if (m_isRowsDirty)
    {
        updateRows();
        updateTexts();
    }

    // The row of a new layer stands after the last layer and before "Not in a layer" (item 13): the proposed name;
    // a renamed layer: its name in its row. Enter (or the loss of the focus) gives the name, Esc cancels
    m_isNameEditorOpen = true;
    m_renamedLayer = layer;
    m_nameSession = m_context->getSession();
    if (!placeNameEditor(renamed ? renamed->name : m_service->getProposedName(), true))
    {
        endNaming();
        return;
    }
    if (m_nameEditor)
    {
        m_nameEditor->selectAll();
    }

    // The status text of the frame -layers-new - the last call
    m_service->setNameEditing(layer.isValid() ? PDFAppEditContentLayersService::NameEditing::Rename : PDFAppEditContentLayersService::NameEditing::NewLayer, layer);
}

bool PDFAppEditContentLayersTab::placeNameEditor(const QString& text, bool hasFocus)
{
    QModelIndex index;
    if (m_renamedLayer.isValid())
    {
        index = findLayer(m_renamedLayer);
    }
    else
    {
        int row = m_model->rowCount();
        if (row > 0 && m_model->index(row - 1, 0).data(KindRole).toInt() == NoLayerKind)
        {
            --row;
        }
        QStandardItem* item = new QStandardItem();
        item->setData(int(NewLayerKind), KindRole);
        item->setData(0, DepthRole);
        m_model->insertRow(row, item);
        index = item->index();
    }
    if (!index.isValid())
    {
        return false;
    }

    // An index widget of the view: the view deletes it with its row (never deleted here); the field stands after the
    // eye and the icon of the row (frame -layers-new)
    PDFLineEdit* editor = new PDFLineEdit(m_tree->viewport());
    editor->setObjectName(QStringLiteral("editContentLayersName"));
    editor->setAccessibleName(tr("Name of the layer"));
    editor->setText(text);
    QWidget* holder = editor;
    if (!m_renamedLayer.isValid())
    {
        holder = new QWidget(m_tree->viewport());
        QHBoxLayout* holderLayout = new QHBoxLayout(holder);
        holderLayout->setContentsMargins(PDFAppEditContentLayersDelegate::ICON_LEFT + PDFAppEditContentLayersDelegate::ICON + PDFAppEditContentLayersDelegate::GAP, 2,
                                         PDFAppEditContentLayersDelegate::PADDING, 2);
        holderLayout->addWidget(editor);
        editor->setParent(holder);
    }
    m_nameEditor = editor;
    m_tree->setIndexWidget(index, holder);
    connect(editor, &QLineEdit::returnPressed, this, &PDFAppEditContentLayersTab::onNameEditingFinished);
    editor->installEventFilter(this);
    if (hasFocus)
    {
        editor->setFocus();
    }
    return true;
}

void PDFAppEditContentLayersTab::releaseNameEditor()
{
    // The view deletes the index widget with its row (never deleted here); its signals and its filter are cut first,
    // so that hiding it (it loses the focus) gives no name
    if (m_nameEditor)
    {
        m_nameEditor->disconnect(this);
        m_nameEditor->removeEventFilter(this);
        m_nameEditor->hide();
    }
    m_nameEditor.clear();
}

void PDFAppEditContentLayersTab::endNaming()
{
    m_isNameEditorOpen = false;
    releaseNameEditor();
    m_renamedLayer = PDFObjectReference();
    m_nameSession.clear();
}

void PDFAppEditContentLayersTab::onNameEditingFinished()
{
    finishNameEditor(false);
}

void PDFAppEditContentLayersTab::onNameFocusLost()
{
    // Only the field, which lost the focus (a field opened meanwhile is another one)
    if (m_lostFocusEditor && m_lostFocusEditor == m_nameEditor && !m_nameEditor->hasFocus())
    {
        finishNameEditor(false);
    }
    m_lostFocusEditor.clear();
}

void PDFAppEditContentLayersTab::onPendingEditsCommitRequested()
{
    if (m_isNameEditorOpen && !PDFDeferredDeletion::isRetired(this))
    {
        finishNameEditor(true);
    }
}

void PDFAppEditContentLayersTab::finishNameEditor(bool isNow)
{
    if (!m_nameEditor || !m_isNameEditorOpen)
    {
        return;
    }

    const QString name = m_nameEditor->text();
    const PDFObjectReference renamed = m_renamedLayer;
    const bool isSameSession = m_context && m_context->getSession() == m_nameSession.data();
    const PDFContentLayersModelPointer model = m_service ? m_service->getModel() : nullptr;
    const PDFContentLayer* layer = model ? model->getLayer(renamed) : nullptr;
    endNaming();
    updateRows();

    // One undo step; a refused name (empty, too long) is told by commandRefused; the name a layer has already gives
    // nothing. Executed now for commitPendingEdits (before Undo, Apply), else queued (the field is the receiver of the
    // event). The status text, then the command - the last call
    PDFContentCommandPointer command;
    if (isSameSession && m_context->isEditingAllowed())
    {
        if (renamed.isValid())
        {
            if (layer && name.trimmed() != layer->name)
            {
                command = PDFContentLayerCommands::createRenameLayer(renamed, name);
            }
        }
        else
        {
            command = PDFContentLayerCommands::createAddLayer(name);
        }
    }

    const QPointer<PDFAppEditContentLayersTab> guard(this);
    if (m_service)
    {
        m_service->setNameEditing(PDFAppEditContentLayersService::NameEditing::None, PDFObjectReference());
    }
    if (guard && command && m_context && !PDFDeferredDeletion::isRetired(this))
    {
        if (isNow)
        {
            m_context->execute(command);
        }
        else
        {
            m_context->requestExecute(command);
        }
    }
}

void PDFAppEditContentLayersTab::onNameEditCanceled()
{
    if (!m_isNameEditorOpen)
    {
        return;
    }
    cancelNameEditor();
}

void PDFAppEditContentLayersTab::cancelNameEditor()
{
    endNaming();
    updateRows();
    if (m_service)
    {
        m_service->setNameEditing(PDFAppEditContentLayersService::NameEditing::None, PDFObjectReference());
    }
}

void PDFAppEditContentLayersTab::onSelectionChanged()
{
    if (m_isUpdating || !m_service || !m_tree)
    {
        return;
    }

    // A label and "Not in a layer" select no layer (item 25)
    const QModelIndexList rows = m_tree->selectionModel()->selectedRows();
    const QModelIndex index = rows.isEmpty() ? QModelIndex() : rows.front();
    const PDFObjectReference layer = index.data(KindRole).toInt() == LayerKind ? index.data(LayerRole).value<PDFObjectReference>() : PDFObjectReference();
    m_service->setSelectedLayer(layer);
}

void PDFAppEditContentLayersTab::onActionTriggered(const QModelIndex& index, int action)
{
    if (action != PDFAppEditContentLayersDelegate::EYE_ACTION || index.data(KindRole).toInt() != LayerKind)
    {
        return;
    }

    // Read now, toggled from the event loop: the slot runs inside of the event handling of the view, whose model is
    // built again by the change of the visibility
    m_pendingToggle = index.data(LayerRole).value<PDFObjectReference>();
    QMetaObject::invokeMethod(this, &PDFAppEditContentLayersTab::onToggleHidden, Qt::QueuedConnection);
}

void PDFAppEditContentLayersTab::onToggleHidden()
{
    const PDFObjectReference layer = m_pendingToggle;
    m_pendingToggle = PDFObjectReference();
    PDFContentEditSession* session = m_context ? m_context->getSession() : nullptr;
    if (session && layer.isValid() && !PDFDeferredDeletion::isRetired(this))
    {
        // The state of the editor: no command, no undo step; layerVisibilityChanged is the last call
        session->setLayerHidden(layer, !session->isLayerHidden(layer));
    }
}

void PDFAppEditContentLayersTab::onContextMenuRequested(const QPoint& position)
{
    if (!m_tree || !m_context)
    {
        return;
    }
    const QModelIndex index = m_tree->indexAt(position);
    if (index.data(KindRole).toInt() != LayerKind)
    {
        return;
    }

    // Read now, the state of the tool changed from the event loop (R20-19: a signal of an item view; the slots of the
    // service build the model of the view again)
    m_contextMenuLayer = index.data(LayerRole).value<PDFObjectReference>();
    m_contextMenuPosition = m_tree->viewport()->mapToGlobal(position);
    QMetaObject::invokeMethod(this, &PDFAppEditContentLayersTab::onContextMenuQueued, Qt::QueuedConnection);
}

void PDFAppEditContentLayersTab::onContextMenuQueued()
{
    const PDFObjectReference layer = std::exchange(m_contextMenuLayer, PDFObjectReference());
    if (!layer.isValid() || !m_context || !m_service || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const QModelIndex index = findLayer(layer);
    if (index.isValid() && m_tree)
    {
        m_isUpdating = true;
        m_tree->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
        m_isUpdating = false;
    }

    // The selected layer, then the menu - the last call
    const QPointer<PDFAppEditContentLayersTab> guard(this);
    m_service->setSelectedLayer(layer);
    if (guard && m_context && !PDFDeferredDeletion::isRetired(this))
    {
        m_context->requestContextMenu(QLatin1String(PDFAppEditContentMenuIds::LAYER_ROW), m_contextMenuPosition);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  The overlay of the layers (the layer Markers of the scene)
// ---------------------------------------------------------------------------------------------------------------------

/// The marks of the layers on the canvas: the objects of the selected layer outlined (frame -layers: 1.5 px bg/accent,
/// 6 % fill, no handles) while no object is selected and the layer is shown in the editor, and the label "Hidden layer ·
/// <name>" above the first object of each layer hidden in the editor (frame -layers-hidden: Medium 10 text/secondary on
/// bg/muted, 1 px border/default, radius 4, padding 2 / 5, left-aligned with the outline of the object, 4 px above it).
/// A permanent item, which accepts no events; it keeps the boxes it draws, computed by refresh (its link calls it at a
/// change of the service, of the selection and of the container), never per paint. The tests read data(DATA_BOXES)
/// (the outlined boxes in the default space of the page) and data(DATA_LABELS) (the texts of the labels).
class PDFAppEditContentLayersMarksItem : public QGraphicsItem
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentLayersMarksItem)

public:
    static constexpr int DATA_ID = 0;           ///< "editContentLayersMarks"
    static constexpr int DATA_BOXES = 1;        ///< QVariantList of QRectF: the outlined objects of the selected layer
    static constexpr int DATA_LABELS = 2;       ///< QStringList: the labels of the hidden layers

    /// Bounds: the outlined objects of a layer (PDFAppEditContentLayersHelper::MAXIMUM_OUTLINES; beyond it - or beyond
    /// a list of the counts cut at PDFContentLayerContainerCounts::MAXIMUM_LISTED_OBJECTS - the rest is not outlined and
    /// the status text says how many are) and the hidden layers labeled (each a lookup in the counts, no walk)
    static constexpr size_t MAXIMUM_OUTLINES = PDFAppEditContentLayersHelper::MAXIMUM_OUTLINES;
    static constexpr size_t MAXIMUM_HIDDEN_LABELS = 32;

    static constexpr int LABEL_FONT_SIZE = 10;
    static constexpr qreal LABEL_PADDING_X = 5.0;
    static constexpr qreal LABEL_PADDING_Y = 2.0;
    static constexpr qreal LABEL_RADIUS = 4.0;
    static constexpr qreal LABEL_GAP = 4.0;
    static constexpr qreal MARGIN_PIXELS = 48.0;    ///< The room around the boxes, which the labels may take, in pixels of the view

    explicit PDFAppEditContentLayersMarksItem(PDFAppEditContentContext* context, PDFAppEditContentScene* scene) :
        m_context(context),
        m_scene(scene)
    {
        setAcceptedMouseButtons(Qt::NoButton);
        setAcceptHoverEvents(false);
        setFlag(QGraphicsItem::ItemIsFocusable, false);
        setData(DATA_ID, QStringLiteral("editContentLayersMarks"));
    }

    virtual ~PDFAppEditContentLayersMarksItem() override;

    virtual QRectF boundingRect() const override { return m_boundingRect; }

    virtual void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override
    {
        Q_UNUSED(option);
        Q_UNUSED(widget);
        if (m_boxes.empty() && m_labels.empty())
        {
            return;
        }

        // In the coordinates of the device: 1.5 px at every zoom, the labels not mirrored
        PDFThemeManager* theme = PDFThemeManager::getInstance();
        const QTransform world = painter->worldTransform();
        PDFPainterStateGuard guard(painter);
        painter->resetTransform();
        painter->setRenderHint(QPainter::Antialiasing, true);

        QColor fill = theme->getColor(PDFThemeColors::BgAccent);
        fill.setAlphaF(0.06f);
        painter->setPen(QPen(theme->getColor(PDFThemeColors::BgAccent), 1.5));
        painter->setBrush(fill);
        for (const QRectF& box : m_boxes)
        {
            painter->drawRect(world.mapRect(box));
        }

        const QFont font = PDFThemeFonts::getFont(QFont::Medium, LABEL_FONT_SIZE);
        const QFontMetricsF metrics(font);
        painter->setFont(font);
        for (const auto& [box, text] : m_labels)
        {
            const QRectF device = world.mapRect(box);
            const QSizeF size(metrics.horizontalAdvance(text) + 2.0 * LABEL_PADDING_X, metrics.height() + 2.0 * LABEL_PADDING_Y);
            const QRectF label(QPointF(device.left(), device.top() - LABEL_GAP - size.height()), size);
            painter->setPen(QPen(theme->getColor(PDFThemeColors::BorderDefault), 1.0));
            painter->setBrush(theme->getColor(PDFThemeColors::BgMuted));
            painter->drawRoundedRect(label.adjusted(0.5, 0.5, -0.5, -0.5), LABEL_RADIUS, LABEL_RADIUS);
            painter->setPen(theme->getColor(PDFThemeColors::TextSecondary));
            painter->drawText(label, Qt::AlignCenter, text);
        }
    }

    /// The boxes of the objects of \p layer in the default space of the page: exactly the objects the counts of the
    /// edited container list for it (PDFContentLayerContainerCounts::getObjects - the objects the status text and the
    /// rows count, from the ONE walk of the service; no walk here), at most \p maximum
    static std::vector<QRectF> getLayerBoxes(const PDFAppEditContentContext* context, const PDFContentLayerContainerCounts& counts, PDFObjectReference layer, size_t maximum)
    {
        std::vector<QRectF> boxes;
        for (const PDFContentNodeId& id : counts.getObjects(layer))
        {
            if (boxes.size() >= maximum)
            {
                break;
            }
            const QRectF box = PDFAppEditContentGeometryHelper::getPageBoundingBox(context, PDFContentNodeReference{ counts.container, id });
            if (!box.isNull())
            {
                boxes.push_back(box);
            }
        }
        return boxes;
    }

    /// Reads the state again (the link calls it at every change). The counts of the service are asked only while
    /// something is drawn (a selected layer without a selection of objects, a hidden layer); while they are not known
    /// (a container above the bound before its job delivers) nothing is drawn - the service emits changed() then.
    void refresh()
    {
        std::vector<QRectF> boxes;
        std::vector<std::pair<QRectF, QString>> labels;
        const PDFAppEditContentContext* context = m_context.data();
        const PDFAppEditContentLayersService* service = PDFAppEditContentLayersService::find(context);
        const PDFContentLayersModelPointer model = service ? service->getModel() : nullptr;
        const PDFContentEditSession* session = context ? context->getSession() : nullptr;
        if (model && session && context->getContainer())
        {
            // The selected layer, while no object is selected and the layer is shown in the editor (frame -layers)
            const PDFContentLayer* selected = model->getLayer(service->getSelectedLayer());
            const PDFAppEditContentSelection* selection = context->getSelection();
            const bool isSelectedShown = selected && (!selection || selection->isEmpty()) && !session->isLayerHidden(selected->reference);
            bool hasHidden = false;
            for (const PDFContentLayer& layer : model->getLayers())
            {
                hasHidden = hasHidden || session->isLayerHidden(layer.reference);
            }
            const PDFContentLayerContainerCountsPointer counts = (isSelectedShown || hasHidden) ? service->getPageCounts() : nullptr;
            if (counts && isSelectedShown)
            {
                // The boxes are kept while the counts (a version of the container) and the layer stay
                if (m_boxesCounts.lock() != counts || m_boxesLayer != selected->reference)
                {
                    m_cachedBoxes = getLayerBoxes(context, *counts, selected->reference, MAXIMUM_OUTLINES);
                    m_boxesCounts = counts;
                    m_boxesLayer = selected->reference;
                }
                boxes = m_cachedBoxes;
            }

            // The labels of the hidden layers (frame -layers-hidden), above the first object of each (a lookup in the
            // counts per layer)
            for (const PDFContentLayer& layer : model->getLayers())
            {
                if (!counts || labels.size() >= MAXIMUM_HIDDEN_LABELS)
                {
                    break;
                }
                if (session->isLayerHidden(layer.reference))
                {
                    const std::vector<QRectF> first = getLayerBoxes(context, *counts, layer.reference, 1);
                    if (!first.empty())
                    {
                        labels.emplace_back(first.front(), tr("Hidden layer · %1").arg(PDFContentLayers::getDisplayName(layer)));
                    }
                }
            }
        }

        QRectF bounds;
        QVariantList boxData;
        QStringList labelData;
        for (const QRectF& box : boxes)
        {
            bounds = bounds.united(box);
            boxData << box;
        }
        for (const auto& [box, text] : labels)
        {
            bounds = bounds.united(box);
            labelData << text;
        }
        const qreal margin = MARGIN_PIXELS * (m_scene ? m_scene->getPixelSize() : 1.0);

        prepareGeometryChange();
        m_boxes = std::move(boxes);
        m_labels = std::move(labels);
        m_boundingRect = bounds.isNull() ? QRectF() : bounds.adjusted(-margin, -margin * 2.0, margin * 8.0, margin);
        setData(DATA_BOXES, boxData);
        setData(DATA_LABELS, labelData);
        update();
    }

    /// The link, which refreshes the item (a child of the scene); the item forgets it in its destructor
    QPointer<QObject> m_link;

private:
    QPointer<PDFAppEditContentContext> m_context;
    QPointer<PDFAppEditContentScene> m_scene;
    std::vector<QRectF> m_boxes;
    std::vector<std::pair<QRectF, QString>> m_labels;
    QRectF m_boundingRect;

    // The boxes of the selected layer and their key: the counts they were read from (an owner of the answer of the
    // service, no ABA) and the layer
    std::vector<QRectF> m_cachedBoxes;
    std::weak_ptr<const PDFContentLayerContainerCounts> m_boxesCounts;
    PDFObjectReference m_boxesLayer;
};

/// The link of the marks to the service, the selection and the context: a QObject child of the scene, which forwards
/// their signals to the item (the item is no QObject, zadani_gui.md 4.14). The scene deletes its items before its
/// children: the item clears the pointer in its destructor.
class PDFAppEditContentLayersMarksLink : public QObject
{
public:
    explicit PDFAppEditContentLayersMarksLink(PDFAppEditContentLayersMarksItem* item, PDFAppEditContentContext* context, QObject* parent) :
        QObject(parent),
        m_item(item)
    {
        if (context)
        {
            PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::containerChanged, this, &PDFAppEditContentLayersMarksLink::onChanged);
            if (PDFAppEditContentSelection* selection = context->getSelection())
            {
                PDFDeferredDeletion::connect(selection, &PDFAppEditContentSelection::changed, this, &PDFAppEditContentLayersMarksLink::onChanged);
            }
            if (PDFAppEditContentLayersService* service = PDFAppEditContentLayersService::find(context))
            {
                // The model, the page, the session, the visibility and the selected layer
                PDFDeferredDeletion::connect(service, &PDFAppEditContentLayersService::changed, this, &PDFAppEditContentLayersMarksLink::onChanged);
            }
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

    PDFAppEditContentLayersMarksItem* m_item = nullptr;
};

PDFAppEditContentLayersMarksItem::~PDFAppEditContentLayersMarksItem()
{
    if (PDFAppEditContentLayersMarksLink* link = static_cast<PDFAppEditContentLayersMarksLink*>(m_link.data()))
    {
        link->forgetItem();
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  The entries
// ---------------------------------------------------------------------------------------------------------------------

/// The marks of the layers on the canvas
class PDFAppEditContentLayersMarksEntry : public PDFAppEditContentOverlayEntry
{
public:
    virtual QString getId() const override { return QStringLiteral("layers-marks"); }
    virtual PDFAppEditContentSceneLayer getLayer() const override { return PDFAppEditContentSceneLayer::Markers; }

    virtual QGraphicsItem* createOverlay(PDFAppEditContentContext* context, PDFAppEditContentScene* scene) const override
    {
        PDFAppEditContentLayersMarksItem* item = new PDFAppEditContentLayersMarksItem(context, scene);
        item->m_link = new PDFAppEditContentLayersMarksLink(item, context, scene);
        item->refresh();
        return item;
    }
};

/// The entry of the service of the layers
class PDFAppEditContentLayersServiceEntry : public PDFAppEditContentServiceEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentServiceIds::LAYERS); }

    virtual QObject* createService(PDFAppEditContentContext* context, QObject* parent) const override
    {
        return new PDFAppEditContentLayersService(context, parent);
    }
};

/// The entry of the tab Layers (zadani_gui.md 4.18)
class PDFAppEditContentLayersTabEntry : public PDFAppEditContentDescribedTabEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentLayersTabEntry)

public:
    PDFAppEditContentLayersTabEntry() :
        PDFAppEditContentDescribedTabEntry({ .id = TAB_LAYERS, .order = 300, .translate = &PDFAppEditContentLayersTabEntry::tr,
                                             .title = QT_TR_NOOP("Layers"), .iconName = "layers" })
    {
    }

    virtual QWidget* createPanel(PDFAppEditContentContext* context, QObject* state, QWidget* parent) const override
    {
        Q_UNUSED(state);
        return new PDFAppEditContentLayersTab(context, parent);
    }
};

/// The actions of the layers: New Layer, Rename, Delete Layer..., Select on Page
class PDFAppEditContentLayerActionEntry : public PDFAppEditContentDescribedActionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentLayerActionEntry)

public:
    enum class Kind
    {
        New,
        Rename,
        Delete,
        SelectOnPage
    };

    PDFAppEditContentLayerActionEntry(Kind kind, PDFAppEditContentActionDescriptor descriptor) :
        PDFAppEditContentDescribedActionEntry(std::move(descriptor)),
        m_kind(kind)
    {
    }

    static void registerAll(PDFAppEditContentRegistry* registry)
    {
        using D = PDFAppEditContentActionDescriptor;
        const PDFAppEditContentTranslateFunction translate = &PDFAppEditContentLayerActionEntry::tr;

        registry->addAction(std::make_unique<PDFAppEditContentLayerActionEntry>(Kind::New, D{
            .id = PDFAppEditContentActionIds::LAYER_NEW, .translate = translate, .title = QT_TR_NOOP("New Layer"), .iconName = "layer-add" }));
        registry->addAction(std::make_unique<PDFAppEditContentLayerActionEntry>(Kind::Rename, D{
            .id = PDFAppEditContentActionIds::LAYER_RENAME, .translate = translate, .title = QT_TR_NOOP("Rename"), .iconName = "rename",
            .placements = { D::placement(PDFAppEditContentMenuIds::LAYER_ROW, 100, 100) } }));
        registry->addAction(std::make_unique<PDFAppEditContentLayerActionEntry>(Kind::SelectOnPage, D{
            .id = PDFAppEditContentActionIds::LAYER_SELECT_ON_PAGE, .translate = translate, .title = QT_TR_NOOP("Select on Page"), .iconName = "select-all",
            .placements = { D::placement(PDFAppEditContentMenuIds::LAYER_ROW, 100, 200) } }));
        registry->addAction(std::make_unique<PDFAppEditContentLayerActionEntry>(Kind::Delete, D{
            .id = PDFAppEditContentActionIds::LAYER_DELETE, .translate = translate, .title = QT_TR_NOOP("Delete Layer…"), .iconName = "trash",
            .placements = { D::placement(PDFAppEditContentMenuIds::LAYER_ROW, 200, 100) } }));
    }

    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        const PDFAppEditContentLayersService* service = PDFAppEditContentLayersService::find(context);
        const PDFContentLayersModelPointer model = service ? service->getModel() : nullptr;
        if (!model)
        {
            return false;
        }
        const bool hasLayer = model->getLayer(service->getSelectedLayer()) != nullptr;
        switch (m_kind)
        {
            case Kind::New:
                return context->isEditingAllowed() && model->isComplete();
            case Kind::Rename:
            case Kind::Delete:
                return context->isEditingAllowed() && hasLayer;
            case Kind::SelectOnPage:
                return hasLayer && context->getContainer() != nullptr;
        }
        return false;
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        PDFAppEditContentLayersService* service = PDFAppEditContentLayersService::find(context);
        if (!service)
        {
            return;
        }
        switch (m_kind)
        {
            case Kind::New:
                service->requestNewLayerRow();
                break;
            case Kind::Rename:
                service->requestRename();
                break;
            case Kind::Delete:
                service->requestDelete(service->getSelectedLayer());
                break;
            case Kind::SelectOnPage:
                service->selectOnPage(service->getSelectedLayer());
                break;
        }
    }

private:
    Kind m_kind;
};

void PDFAppEditContentLayersPanel::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addService(std::make_unique<PDFAppEditContentLayersServiceEntry>());
    registry->addTab(std::make_unique<PDFAppEditContentLayersTabEntry>());
    registry->addOverlay(std::make_unique<PDFAppEditContentLayersMarksEntry>());
    PDFAppEditContentLayerActionEntry::registerAll(registry);
}

}   // namespace pdf

#include "moc_pdfappeditcontentpanels_layers.cpp"
