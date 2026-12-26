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

#include "pdfwidgetstyleimpl.h"
#include "pdfcomponentpainter.h"
#include "pdfthemeiconengine.h"

#include <QAction>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QStyleOptionMenuItem>
#include <QWidgetAction>

namespace pdf
{

/// Menus and the menu bar (section 10 of the design)
class PDFWidgetStyleMenus : public PDFWidgetStyleArea
{
public:
    using PDFWidgetStyleArea::PDFWidgetStyleArea;

    virtual bool drawPrimitive(QStyle::PrimitiveElement element, const QStyleOption* option, QPainter* painter, const QWidget* widget) const override;
    virtual bool drawControl(QStyle::ControlElement element, const QStyleOption* option, QPainter* painter, const QWidget* widget) const override;
    virtual bool sizeFromContents(QStyle::ContentsType type, const QStyleOption* option, const QSize& contentsSize, const QWidget* widget, QSize& size) const override;

    // Geometry of the design
    static constexpr int ITEM_HEIGHT = 32;
    static constexpr int ITEM_RADIUS = 6;
    static constexpr int ITEM_PADDING = 10;
    static constexpr int ITEM_ICON = 16;
    static constexpr int ITEM_GAP = 10;
    static constexpr int ITEM_SHORTCUT_GAP = 10;    ///< Label to shortcut (1019:18817, 619:1471)
    static constexpr int ITEM_MIN_WIDTH = 186;      ///< Panel of 200 px without its border and padding
    static constexpr int ITEM_DOT = 8;              ///< Dot of unsaved changes, 8 px after the label
    static constexpr int ITEM_DOT_GAP = 8;
    static constexpr int ITEM_DETAIL_MAX_WIDTH = 140;   ///< Widest detail (a folder), the rest belongs to the name
    static constexpr int PANEL_PADDING = 7;         ///< Border and padding of the panel at one side
    static constexpr int SEPARATOR_HEIGHT = 7;
    static constexpr int SEPARATOR_MARGIN = 4;
    static constexpr int TITLE_HEIGHT = 24;
    static constexpr int SCROLLER_HEIGHT = 20;
    static constexpr int MENUBAR_HEIGHT = 36;
    static constexpr int MENUBAR_ITEM_HEIGHT = 28;
    static constexpr int MENUBAR_ITEM_PADDING = 10;

private:
    static bool hasRightSlot(const QStyleOptionMenuItem* option);
    static bool isDestructive(const QStyleOptionMenuItem* option, const QWidget* widget);

    /// The action of a row with the name of a file (MENU_FILE_NAME), nullptr for the others: the menu
    /// (PDFOpenTabsMenu) gives it as the object of the option, also before the rows have their rectangles
    static const QAction* getFileNameAction(const QStyleOptionMenuItem* option);

    /// Detail of the row elided to its widest width
    static QString getDetail(const QAction* action);

    /// Width, which QMenu adds to its widest item for the shortcuts: the widest shortcut
    /// measured by the font of the menu (QMenuPrivate::updateActionRects)
    int getMenuShortcutColumnWidth(const QMenu* menu) const;

    void drawMenuItem(const QStyleOptionMenuItem* option, QPainter* painter, const QWidget* widget) const;
    void drawMenuBarItem(const QStyleOptionMenuItem* option, QPainter* painter, const QWidget* widget) const;
};

std::unique_ptr<PDFWidgetStyleArea> PDFWidgetStyleAreas::createMenus(PDFWidgetStyleImpl* impl)
{
    return std::make_unique<PDFWidgetStyleMenus>(impl);
}

bool PDFWidgetStyleMenus::hasRightSlot(const QStyleOptionMenuItem* option)
{
    // The right slot holds the check mark or the arrow of a submenu
    return option->menuItemType == QStyleOptionMenuItem::SubMenu ||
           (option->checkType == QStyleOptionMenuItem::NonExclusive && option->checked);
}

bool PDFWidgetStyleMenus::isDestructive(const QStyleOptionMenuItem* option, const QWidget* widget)
{
    // The property is set on the action of the item
    const QMenu* menu = qobject_cast<const QMenu*>(widget);
    if (!menu)
    {
        return false;
    }

    const QAction* action = menu->actionAt(option->rect.center());
    return action && PDFWidgetStyleProperties::isSet(action, PDFWidgetStyleProperties::DESTRUCTIVE);
}

const QAction* PDFWidgetStyleMenus::getFileNameAction(const QStyleOptionMenuItem* option)
{
    const QAction* action = qobject_cast<const QAction*>(option->styleObject);
    return action && action->property(PDFWidgetStyleProperties::MENU_FILE_NAME).isValid() ? action : nullptr;
}

QString PDFWidgetStyleMenus::getDetail(const QAction* action)
{
    const QString detail = action ? action->property(PDFWidgetStyleProperties::MENU_DETAIL).toString() : QString();
    return detail.isEmpty() ? detail : PDFComponentPainter::elidedPath(detail, PDFThemeFonts::getFont(Font::Small), ITEM_DETAIL_MAX_WIDTH);
}

int PDFWidgetStyleMenus::getMenuShortcutColumnWidth(const QMenu* menu) const
{
    if (!menu)
    {
        return 0;
    }

    // QMenu asks the size of every row in a layout: the column is measured once
    // (a measurement per row made a layout quadratic in the number of the rows)
    const int cachedWidth = m_impl->getCachedMenuShortcutColumnWidth(menu);
    if (cachedWidth >= 0)
    {
        return cachedWidth;
    }

    // The same texts as QMenuPrivate::updateActionRects: the text after a tabulator,
    // or the shortcut of the action. Qt shows the shortcut of an action, which is not
    // visible in context menus, also in a menu of a menu bar; such shortcuts and widget
    // actions are left out - a smaller column only makes the menu wider, never cuts a text.
    const QFontMetrics fontMetrics = menu->fontMetrics();
    int width = 0;
    for (const QAction* action : menu->actions())
    {
        if (!action || !action->isVisible() || action->isSeparator() || qobject_cast<const QWidgetAction*>(action))
        {
            continue;
        }

        const QString text = action->text();
        QString shortcut;
        if (text.contains(QLatin1Char('\t')))
        {
            shortcut = text.section(QLatin1Char('\t'), 1);
        }
        else if (action->isShortcutVisibleInContextMenu())
        {
            shortcut = action->shortcut().toString(QKeySequence::NativeText);
        }

        if (!shortcut.isEmpty())
        {
            width = qMax(width, fontMetrics.horizontalAdvance(shortcut));
        }
    }

    m_impl->setCachedMenuShortcutColumnWidth(menu, width);
    return width;
}

bool PDFWidgetStyleMenus::drawPrimitive(QStyle::PrimitiveElement element, const QStyleOption* option, QPainter* painter, const QWidget* widget) const
{
    switch (element)
    {
        case QStyle::PE_PanelMenu:
        {
            const PDFWidgetStyleImpl::PopupKind kind = PDFWidgetStyleImpl::getPopupKind(widget);

            if (kind == PDFWidgetStyleImpl::PopupKind::Popover)
            {
                PDFWidgetStyleImpl::drawPopupPanel(painter, option->rect, widget, kind, 12.0, Color::BorderDefault);
            }
            else
            {
                PDFWidgetStyleImpl::drawPopupPanel(painter, option->rect, widget, PDFWidgetStyleImpl::PopupKind::Menu, 10.0, Color::BorderDefault);
            }
            return true;
        }

        case QStyle::PE_FrameMenu:
            // The border belongs to the panel
            return true;

        case QStyle::PE_PanelMenuBar:
        {
            const QRectF rect(option->rect);
            PDFStylePainter::fillRect(painter, rect, Color::BgSubtle);
            PDFStylePainter::fillRect(painter, QRectF(rect.left(), rect.bottom() - 1.0, rect.width(), 1.0), Color::BorderDefault);
            return true;
        }

        case QStyle::PE_IndicatorMenuCheckMark:
        {
            const bool isEnabled = option->state.testFlag(QStyle::State_Enabled);
            const QStyleOptionMenuItem* menuItem = qstyleoption_cast<const QStyleOptionMenuItem*>(option);
            const QRectF rect(option->rect);
            const Color color = isEnabled ? Color::IconDefault : Color::IconDisabled;

            if (menuItem && menuItem->checkType == QStyleOptionMenuItem::Exclusive)
            {
                PDFStylePainter::fillEllipse(painter, PDFStylePainter::centered(rect, QSizeF(6.0, 6.0)), PDFWidgetStyleImpl::color(color));
            }
            else
            {
                PDFStylePainter::icon(painter, PDFStylePainter::centered(rect, QSizeF(ITEM_ICON, ITEM_ICON)), QStringLiteral("check"), color);
            }
            return true;
        }

        default:
            break;
    }

    return false;
}

bool PDFWidgetStyleMenus::drawControl(QStyle::ControlElement element, const QStyleOption* option, QPainter* painter, const QWidget* widget) const
{
    switch (element)
    {
        case QStyle::CE_MenuItem:
        {
            if (const QStyleOptionMenuItem* menuItem = qstyleoption_cast<const QStyleOptionMenuItem*>(option))
            {
                drawMenuItem(menuItem, painter, widget);
            }
            return true;
        }

        case QStyle::CE_MenuScroller:
        {
            // Row of 20 px with a chevron of 12 px
            const QRectF rect(option->rect);
            const bool isDown = option->state.testFlag(QStyle::State_DownArrow);
            PDFStylePainter::fillRect(painter, rect, Color::BgSurface);
            PDFStylePainter::icon(painter, PDFStylePainter::centered(rect, QSizeF(12.0, 12.0)), isDown ? QStringLiteral("chevron-down") : QStringLiteral("chevron-up"), Color::IconMuted);
            return true;
        }

        case QStyle::CE_MenuTearoff:
        case QStyle::CE_MenuHMargin:
        case QStyle::CE_MenuVMargin:
        case QStyle::CE_MenuEmptyArea:
            // The panel is drawn below, there is nothing more
            return true;

        case QStyle::CE_MenuBarItem:
        {
            if (const QStyleOptionMenuItem* menuItem = qstyleoption_cast<const QStyleOptionMenuItem*>(option))
            {
                drawMenuBarItem(menuItem, painter, widget);
            }
            return true;
        }

        case QStyle::CE_MenuBarEmptyArea:
        {
            QStyleOption panelOption = *option;
            if (widget)
            {
                // The border runs along the whole bar
                panelOption.rect = widget->rect();
            }
            style()->drawPrimitive(QStyle::PE_PanelMenuBar, &panelOption, painter, widget);
            return true;
        }

        default:
            break;
    }

    return false;
}

bool PDFWidgetStyleMenus::sizeFromContents(QStyle::ContentsType type, const QStyleOption* option, const QSize& contentsSize, const QWidget* widget, QSize& size) const
{
    switch (type)
    {
        case QStyle::CT_MenuItem:
        {
            const QStyleOptionMenuItem* menuItem = qstyleoption_cast<const QStyleOptionMenuItem*>(option);
            if (!menuItem)
            {
                size = QSize(qMax(ITEM_MIN_WIDTH, contentsSize.width() + 2 * ITEM_PADDING + ITEM_ICON + ITEM_GAP), ITEM_HEIGHT);
                return true;
            }

            if (menuItem->menuItemType == QStyleOptionMenuItem::Separator)
            {
                // Without the column of the shortcuts, as the rows below: a separator would make the menu wider than
                // its widest row
                const int separatorColumnWidth = getMenuShortcutColumnWidth(qobject_cast<const QMenu*>(widget));
                if (menuItem->text.isEmpty())
                {
                    size = QSize(qMax(1, ITEM_MIN_WIDTH - separatorColumnWidth), SEPARATOR_HEIGHT);
                }
                else
                {
                    const int textWidth = PDFWidgetStyleImpl::getTextWidth(menuItem->text, PDFThemeFonts::getFont(Font::Caption));
                    size = QSize(qMax(1, qMax(ITEM_MIN_WIDTH, textWidth + 2 * ITEM_PADDING) - separatorColumnWidth), TITLE_HEIGHT);
                }
                return true;
            }

            // 10 + icon 16 + 10 + text (+ 10 + shortcut Regular 12) + 10 (+ right slot 16 + 10).
            // QMenu adds a column of the widest shortcut (measured by its own font) to its
            // widest item, so the item gives its width without that column: the menu is as
            // wide as its widest row of the design, not as the widest label plus the widest
            // shortcut of another row.
            const QAction* fileNameAction = getFileNameAction(menuItem);
            const QString label = fileNameAction ? QString() : menuItem->text.section(QLatin1Char('\t'), 0, 0);
            const QString shortcut = fileNameAction ? getDetail(fileNameAction) : menuItem->text.section(QLatin1Char('\t'), 1);

            int width = ITEM_PADDING + ITEM_ICON + ITEM_GAP + PDFWidgetStyleImpl::getTextWidth(label, PDFWidgetStyleImpl::getFont(widget, Font::Body)) + ITEM_PADDING;
            if (fileNameAction)
            {
                // The name of a file is data: an ampersand is a character of it
                width += qCeil(PDFStylePainter::textWidth(fileNameAction->property(PDFWidgetStyleProperties::MENU_FILE_NAME).toString(), PDFWidgetStyleImpl::getFont(widget, Font::Body)));
                if (PDFWidgetStyleProperties::isSet(fileNameAction, PDFWidgetStyleProperties::MENU_UNSAVED))
                {
                    width += ITEM_DOT_GAP + ITEM_DOT;
                }
            }
            if (!shortcut.isEmpty())
            {
                width += ITEM_SHORTCUT_GAP + PDFWidgetStyleImpl::getTextWidth(shortcut, PDFThemeFonts::getFont(Font::Small));
            }
            if (menuItem->menuItemType == QStyleOptionMenuItem::SubMenu || menuItem->checkType != QStyleOptionMenuItem::NotCheckable)
            {
                width += ITEM_ICON + ITEM_GAP;
            }

            // The widest panel of the menu: its longer rows are elided
            const QVariant maximumWidth = widget ? widget->property(PDFWidgetStyleProperties::MENU_MAXIMUM_WIDTH) : QVariant();
            if (maximumWidth.isValid())
            {
                width = qMin(width, qMax(ITEM_MIN_WIDTH, maximumWidth.toInt() - 2 * PANEL_PADDING));
            }

            // An empty size removes the item from the menu, so the width is at least 1
            const int shortcutColumnWidth = getMenuShortcutColumnWidth(qobject_cast<const QMenu*>(widget));
            size = QSize(qMax(1, qMax(ITEM_MIN_WIDTH, width) - shortcutColumnWidth), ITEM_HEIGHT);
            return true;
        }

        case QStyle::CT_MenuBarItem:
        {
            int textWidth = contentsSize.width();
            if (const QStyleOptionMenuItem* menuItem = qstyleoption_cast<const QStyleOptionMenuItem*>(option))
            {
                if (!menuItem->text.isEmpty())
                {
                    textWidth = PDFWidgetStyleImpl::getTextWidth(menuItem->text, PDFWidgetStyleImpl::getFont(widget, Font::BodyMedium));
                }
            }

            size = QSize(textWidth + 2 * MENUBAR_ITEM_PADDING, MENUBAR_ITEM_HEIGHT);
            return true;
        }

        case QStyle::CT_MenuBar:
            size = QSize(contentsSize.width(), qMax(contentsSize.height(), MENUBAR_HEIGHT));
            return true;

        case QStyle::CT_Menu:
            size = contentsSize;
            return true;

        default:
            break;
    }

    return false;
}

void PDFWidgetStyleMenus::drawMenuItem(const QStyleOptionMenuItem* option, QPainter* painter, const QWidget* widget) const
{
    const QRectF rect(option->rect);
    const bool isEnabled = option->state.testFlag(QStyle::State_Enabled);
    const bool isSelected = isEnabled && option->state.testFlag(QStyle::State_Selected);
    const bool isPressed = isEnabled && option->state.testFlag(QStyle::State_Sunken);
    const bool isRightToLeft = option->direction == Qt::RightToLeft;

    switch (option->menuItemType)
    {
        case QStyleOptionMenuItem::Separator:
        {
            if (option->text.isEmpty())
            {
                // Line of 1 px with margins 3 above and below and 4 at the sides
                PDFStylePainter::fillRect(painter, QRectF(rect.left() + SEPARATOR_MARGIN, rect.top() + 3.0, rect.width() - 2 * SEPARATOR_MARGIN, 1.0), Color::BorderDivider);
            }
            else
            {
                // Title of a section: Medium 11, paddings 6 / 10 / 2
                const QRectF textRect = rect.adjusted(ITEM_PADDING, 6.0, -ITEM_PADDING, -2.0);
                PDFStylePainter::text(painter, textRect, Qt::AlignVCenter | PDFWidgetStyleImpl::getLeadingAlignment(isRightToLeft) | Qt::TextSingleLine | Qt::TextHideMnemonic,
                                      option->text, PDFThemeFonts::getFont(Font::Caption), PDFWidgetStyleImpl::color(Color::TextMuted));
            }
            return;
        }

        case QStyleOptionMenuItem::TearOff:
        case QStyleOptionMenuItem::EmptyArea:
            return;

        case QStyleOptionMenuItem::Scroller:
        {
            QStyleOption scrollerOption = *option;
            style()->drawControl(QStyle::CE_MenuScroller, &scrollerOption, painter, widget);
            return;
        }

        default:
            break;
    }

    if (isPressed)
    {
        PDFStylePainter::fill(painter, rect, Radii(ITEM_RADIUS), Color::BgPressed);
    }
    else if (isSelected && m_impl->isKeyboardModality())
    {
        // Item selected by the keyboard has the focus ring of 2 px inside and no fill,
        // the item under the pointer has the fill of the hover
        PDFStylePainter::strokeInside(painter, rect, Radii(ITEM_RADIUS), Color::BorderFocus, 2.0);
    }
    else if (isSelected)
    {
        PDFStylePainter::fill(painter, rect, Radii(ITEM_RADIUS), Color::BgHover);
    }

    const bool destructive = isDestructive(option, widget);

    Color textColor = Color::TextSecondary;
    Color iconColor = Color::IconDefault;
    if (!isEnabled)
    {
        textColor = Color::TextDisabled;
        iconColor = Color::IconDisabled;
    }
    else if (destructive)
    {
        textColor = Color::TextDanger;
        iconColor = Color::IconDanger;
    }

    // Icon slot of 16 px. The mark of an exclusive action is a dot in this slot.
    const QRectF iconRect = placeInRow(rect, isRightToLeft, rect.left() + ITEM_PADDING, ITEM_ICON, ITEM_ICON);
    const bool isExclusiveChecked = option->checkType == QStyleOptionMenuItem::Exclusive && option->checked;

    if (isExclusiveChecked)
    {
        PDFStylePainter::fillEllipse(painter, PDFStylePainter::centered(iconRect, QSizeF(6.0, 6.0)), PDFWidgetStyleImpl::color(isEnabled ? Color::IconDefault : Color::IconDisabled));
    }
    else if (!option->icon.isNull())
    {
        PDFStyleState iconState;
        iconState.enabled = isEnabled;
        PDFWidgetStyleImpl::drawIcon(painter, iconRect, option->icon, PDFWidgetStyleImpl::color(iconColor), iconState);
    }

    // Right slot of 16 px: check mark or arrow of a submenu
    qreal right = rect.right() - ITEM_PADDING;

    if (option->menuItemType == QStyleOptionMenuItem::SubMenu)
    {
        PDFStylePainter::icon(painter, placeInRow(rect, isRightToLeft, right - 14.0, 14.0, 14.0), isRightToLeft ? QStringLiteral("chevron-left") : QStringLiteral("chevron-right"), isEnabled ? Color::IconMuted : Color::IconDisabled);
        right -= ITEM_ICON + ITEM_GAP;
    }
    else if (option->checkType == QStyleOptionMenuItem::NonExclusive && option->checked)
    {
        PDFStylePainter::icon(painter, placeInRow(rect, isRightToLeft, right - ITEM_ICON, ITEM_ICON, ITEM_ICON), QStringLiteral("check"), isEnabled ? Color::IconDefault : Color::IconDisabled);
        right -= ITEM_ICON + ITEM_GAP;
    }

    const QAction* fileNameAction = getFileNameAction(option);
    const QString label = option->text.section(QLatin1Char('\t'), 0, 0);
    const QString shortcut = fileNameAction ? getDetail(fileNameAction) : option->text.section(QLatin1Char('\t'), 1);

    if (!shortcut.isEmpty())
    {
        const QFont shortcutFont = PDFThemeFonts::getFont(Font::Small);
        const qreal shortcutWidth = PDFWidgetStyleImpl::getTextWidth(shortcut, shortcutFont);
        PDFStylePainter::text(painter, placeInRow(rect, isRightToLeft, right - shortcutWidth, shortcutWidth, rect.height()), Qt::AlignVCenter | Qt::AlignLeft | Qt::AlignAbsolute | Qt::TextSingleLine | Qt::TextHideMnemonic,
                              shortcut, shortcutFont, PDFWidgetStyleImpl::color(isEnabled ? Color::TextMuted : Color::TextDisabled));
        right -= shortcutWidth + ITEM_GAP;
    }

    const qreal textLeft = rect.left() + ITEM_PADDING + ITEM_ICON + ITEM_GAP;
    const QFont font = PDFWidgetStyleImpl::getFont(widget, Font::Body);
    if (fileNameAction)
    {
        // The name of a file elided in the middle, the dot of unsaved changes right after it
        const bool isUnsaved = PDFWidgetStyleProperties::isSet(fileNameAction, PDFWidgetStyleProperties::MENU_UNSAVED);
        const QString fileName = fileNameAction->property(PDFWidgetStyleProperties::MENU_FILE_NAME).toString();
        const qreal available = qMax(0.0, right - textLeft - (isUnsaved ? ITEM_DOT_GAP + ITEM_DOT : 0));
        const QString shownName = PDFComponentPainter::elidedFileName(fileName, font, available);
        PDFComponentPainter::drawDataText(painter, placeInRow(rect, isRightToLeft, textLeft, available, rect.height()), Qt::AlignVCenter | PDFWidgetStyleImpl::getLeadingAlignment(isRightToLeft) | Qt::TextSingleLine,
                                          shownName, font, PDFWidgetStyleImpl::color(textColor), PDFComponentPainter::getDataTextDirection(fileName));
        if (isUnsaved)
        {
            const qreal nameWidth = qMin(available, PDFStylePainter::textWidth(shownName, font));
            PDFStylePainter::fillEllipse(painter, placeInRow(rect, isRightToLeft, textLeft + nameWidth + ITEM_DOT_GAP, ITEM_DOT, ITEM_DOT), PDFWidgetStyleImpl::color(textColor));
        }
        return;
    }

    const QString text = PDFWidgetStyleImpl::getElidedText(label, font, right - textLeft);
    m_impl->drawText(painter, placeInRow(rect, isRightToLeft, textLeft, qMax(0.0, right - textLeft), rect.height()), Qt::AlignVCenter | PDFWidgetStyleImpl::getLeadingAlignment(isRightToLeft),
                     text, font, PDFWidgetStyleImpl::color(textColor), widget);
}

void PDFWidgetStyleMenus::drawMenuBarItem(const QStyleOptionMenuItem* option, QPainter* painter, const QWidget* widget) const
{
    const QRectF rect(option->rect);
    const bool isEnabled = option->state.testFlag(QStyle::State_Enabled);
    const bool isSelected = isEnabled && option->state.testFlag(QStyle::State_Selected);
    const bool isOpen = isEnabled && option->state.testFlag(QStyle::State_Sunken);

    // The item is drawn clipped to its rectangle, so it draws the bar below itself
    PDFStylePainter::fillRect(painter, rect, Color::BgSubtle);

    const QRectF shape = PDFStylePainter::centered(rect, QSizeF(rect.width(), qMin<qreal>(MENUBAR_ITEM_HEIGHT, rect.height())));
    Color textColor = isEnabled ? Color::TextSecondary : Color::TextDisabled;

    if (isOpen)
    {
        PDFStylePainter::fill(painter, shape, Radii(ITEM_RADIUS), Color::BgAccentSubtle);
        textColor = Color::TextAccent;
    }
    else if (isSelected)
    {
        PDFStylePainter::fill(painter, shape, Radii(ITEM_RADIUS), Color::BgHover);
    }

    if (isSelected && !isOpen && m_impl->isKeyboardModality() && option->state.testFlag(QStyle::State_HasFocus))
    {
        PDFStylePainter::strokeInside(painter, shape, Radii(ITEM_RADIUS), Color::BorderFocus, 2.0);
    }

    const QFont font = PDFWidgetStyleImpl::getFont(widget, Font::BodyMedium);

    if (!option->icon.isNull() && option->text.isEmpty())
    {
        PDFStyleState iconState;
        iconState.enabled = isEnabled;
        PDFWidgetStyleImpl::drawIcon(painter, PDFStylePainter::centered(shape, QSizeF(ITEM_ICON, ITEM_ICON)), option->icon,
                                     PDFWidgetStyleImpl::color(isEnabled ? Color::IconDefault : Color::IconDisabled), iconState);
        return;
    }

    m_impl->drawText(painter, shape, Qt::AlignCenter, option->text, font, PDFWidgetStyleImpl::color(textColor), widget);
}

}   // namespace pdf
