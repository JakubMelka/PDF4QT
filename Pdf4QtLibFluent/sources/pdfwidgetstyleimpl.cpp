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
#include "pdfdeferreddeletion.h"
#include "pdfthememanager.h"
#include "pdfthemeiconengine.h"
#include "pdffluentwidgets.h"
#include "pdftooltip.h"

#include <QAbstractButton>
#include <QAbstractScrollArea>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCursor>
#include <QEvent>
#include <QFocusEvent>
#include <QFocusFrame>
#include <QFontMetricsF>
#include <QGroupBox>
#include <QHelpEvent>
#include <QItemEditorFactory>
#include <QKeyEvent>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QScrollBar>
#include <QStyleHints>
#include <QTimer>
#include <QTimerEvent>
#include <QToolBar>
#include <QToolButton>
#include <QToolTip>
#include <QWindow>
#include <QtMath>

#include <algorithm>
#include <typeinfo>

namespace pdf
{

/// Names of the internal properties, by which the style remembers,
/// what it has changed on a widget.
class PDFWidgetStyleImplHelper
{
public:
    PDFWidgetStyleImplHelper() = delete;

    static constexpr const char* TRANSLUCENT = "_pdf4qt_translucent";
    static constexpr const char* SAVED_AUTOFILL = "_pdf4qt_autofill";
    static constexpr const char* SAVED_HOVER = "_pdf4qt_hover";
    static constexpr const char* SAVED_STYLED = "_pdf4qt_styled";
    static constexpr const char* SAVED_MARGINS = "_pdf4qt_margins";
    static constexpr const char* SAVED_FLAGS = "_pdf4qt_flags";
    static constexpr const char* POPUP_MOVED = "_pdf4qt_moved";
    static constexpr const char* SAVED_POPUP_OPAQUE = "_pdf4qt_popupOpaque";
    static constexpr const char* SAVED_POPUP_NO_BACKGROUND = "_pdf4qt_popupNoBackground";

    /// Returns true, if the list holds the widget
    static bool contains(const QList<QPointer<QWidget>>& widgets, const QWidget* widget)
    {
        for (const QPointer<QWidget>& current : widgets)
        {
            if (current.data() == widget)
            {
                return true;
            }
        }

        return false;
    }

    /// Returns true, if windows of popups can be translucent on the platform
    static bool detectTranslucency()
    {
        if (qEnvironmentVariableIsSet("PDF4QT_OPAQUE_POPUPS"))
        {
            return false;
        }

        const QString platform = QGuiApplication::platformName();
        for (const char* opaquePlatform : { "minimal", "linuxfb", "eglfs", "vnc", "minimalegl" })
        {
            if (platform == QLatin1String(opaquePlatform))
            {
                return false;
            }
        }

        return true;
    }
};

QPointer<PDFWidgetStyleImpl> PDFWidgetStyleImpl::s_applicationImpl;

bool PDFWidgetStyleArea::drawPrimitive(QStyle::PrimitiveElement element, const QStyleOption* option, QPainter* painter, const QWidget* widget) const
{
    Q_UNUSED(element);
    Q_UNUSED(option);
    Q_UNUSED(painter);
    Q_UNUSED(widget);
    return false;
}

bool PDFWidgetStyleArea::drawControl(QStyle::ControlElement element, const QStyleOption* option, QPainter* painter, const QWidget* widget) const
{
    Q_UNUSED(element);
    Q_UNUSED(option);
    Q_UNUSED(painter);
    Q_UNUSED(widget);
    return false;
}

bool PDFWidgetStyleArea::drawComplexControl(QStyle::ComplexControl control, const QStyleOptionComplex* option, QPainter* painter, const QWidget* widget) const
{
    Q_UNUSED(control);
    Q_UNUSED(option);
    Q_UNUSED(painter);
    Q_UNUSED(widget);
    return false;
}

bool PDFWidgetStyleArea::subElementRect(QStyle::SubElement element, const QStyleOption* option, const QWidget* widget, QRect& rect) const
{
    Q_UNUSED(element);
    Q_UNUSED(option);
    Q_UNUSED(widget);
    Q_UNUSED(rect);
    return false;
}

bool PDFWidgetStyleArea::subControlRect(QStyle::ComplexControl control, const QStyleOptionComplex* option, QStyle::SubControl subControl, const QWidget* widget, QRect& rect) const
{
    Q_UNUSED(control);
    Q_UNUSED(option);
    Q_UNUSED(subControl);
    Q_UNUSED(widget);
    Q_UNUSED(rect);
    return false;
}

bool PDFWidgetStyleArea::sizeFromContents(QStyle::ContentsType type, const QStyleOption* option, const QSize& contentsSize, const QWidget* widget, QSize& size) const
{
    Q_UNUSED(type);
    Q_UNUSED(option);
    Q_UNUSED(contentsSize);
    Q_UNUSED(widget);
    Q_UNUSED(size);
    return false;
}

void PDFWidgetStyleArea::polish(QWidget* widget)
{
    Q_UNUSED(widget);
}

void PDFWidgetStyleArea::unpolish(QWidget* widget)
{
    Q_UNUSED(widget);
}

const QStyle* PDFWidgetStyleArea::style() const
{
    return m_impl->getStyle()->proxy();
}

QRectF PDFWidgetStyleArea::placeInRow(const QRectF& row, bool rightToLeft, qreal left, qreal width, qreal height)
{
    const QRectF item(left, row.top() + (row.height() - height) / 2.0, width, height);
    return PDFWidgetStyleImpl::visualRect(rightToLeft, row, item);
}

PDFWidgetStyleImpl::PDFWidgetStyleImpl(PDFWidgetStyle* style) :
    QObject(nullptr),
    m_style(style)
{
    m_areas.push_back(PDFWidgetStyleAreas::createButtons(this));
    m_areas.push_back(PDFWidgetStyleAreas::createInputs(this));
    m_areas.push_back(PDFWidgetStyleAreas::createRanges(this));
    m_areas.push_back(PDFWidgetStyleAreas::createMenus(this));
    m_areas.push_back(PDFWidgetStyleAreas::createTabs(this));
    m_areas.push_back(PDFWidgetStyleAreas::createItemViews(this));
    m_areas.push_back(PDFWidgetStyleAreas::createContainers(this));

    m_clock.start();
    PDFDeferredDeletion::connect(PDFThemeManager::getInstance(), &PDFThemeManager::themeChanged, this, &PDFWidgetStyleImpl::onThemeChanged);
    PDFDeferredDeletion::connect(PDFThemeManager::getInstance(), &PDFThemeManager::followingSystemColorSchemeChanged, this, &PDFWidgetStyleImpl::onFollowingSystemColorSchemeChanged);
}

PDFWidgetStyleImpl::~PDFWidgetStyleImpl()
{
    m_animationTimer.stop();
    m_splitterHoverTimer.stop();

    if (m_focusFrame)
    {
        m_focusFrame->setWidget(nullptr);
        delete m_focusFrame.data();
    }
}

PDFStyleState PDFWidgetStyleImpl::getState(const QStyleOption* option, const QWidget* widget) const
{
    PDFStyleState state;

    if (!option)
    {
        return state;
    }

    const QStyle::State flags = option->state;
    state.enabled = flags.testFlag(QStyle::State_Enabled);
    state.hover = state.enabled && flags.testFlag(QStyle::State_MouseOver);
    state.pressed = state.enabled && flags.testFlag(QStyle::State_Sunken);
    state.hasFocus = flags.testFlag(QStyle::State_HasFocus);
    state.focusVisible = isFocusVisible(option, widget);
    state.on = flags.testFlag(QStyle::State_On);
    state.partial = flags.testFlag(QStyle::State_NoChange);
    state.selected = flags.testFlag(QStyle::State_Selected);
    state.active = flags.testFlag(QStyle::State_Active);
    state.rightToLeft = option->direction == Qt::RightToLeft;
    return state;
}

bool PDFWidgetStyleImpl::isFocusVisible(const QStyleOption* option, const QWidget* widget) const
{
    if (!option || !option->state.testFlag(QStyle::State_HasFocus) || !option->state.testFlag(QStyle::State_Enabled))
    {
        return false;
    }

    // Qt follows only the tab key and shortcuts and it keeps its flag until the
    // focus is changed. The style follows each key and each click, the same
    // condition decides about the focus frame outside of the widget. The flag
    // of Qt is used only for an option without a widget, or with a widget,
    // which is not shown (a control drawn into a picture).
    return (widget && widget->isVisible()) ? m_keyboardModality : option->state.testFlag(QStyle::State_KeyboardFocusChange);
}

bool PDFWidgetStyleImpl::isApplicationStyle()
{
    return !s_applicationImpl.isNull();
}

bool PDFWidgetStyleImpl::isApplicationFocusVisible(const QStyleOption* option, const QWidget* widget)
{
    if (s_applicationImpl)
    {
        return s_applicationImpl->isFocusVisible(option, widget);
    }

    return option && option->state.testFlag(QStyle::State_HasFocus) && option->state.testFlag(QStyle::State_KeyboardFocusChange);
}

void PDFWidgetStyleImpl::requestFocusFrameUpdate()
{
    if (s_applicationImpl)
    {
        QMetaObject::invokeMethod(s_applicationImpl.data(), &PDFWidgetStyleImpl::updateFocusFrame, Qt::QueuedConnection);
    }
}

bool PDFWidgetStyleImpl::isMnemonicVisible(const QWidget* widget) const
{
    if (!widget)
    {
        return false;
    }

    if (qobject_cast<const QMenu*>(widget))
    {
        // A menu opened by the keyboard is controlled by the mnemonics
        return m_altDown || m_keyboardModality;
    }

    const QWidget* window = widget->window();
    const bool seenAlt = PDFWidgetStyleImplHelper::contains(m_seenAlt, window);

    if (qobject_cast<const QMenuBar*>(widget))
    {
        return m_altDown || seenAlt;
    }

    return seenAlt;
}

int PDFWidgetStyleImpl::getMnemonicFlag(const QWidget* widget) const
{
    return isMnemonicVisible(widget) ? Qt::TextShowMnemonic : Qt::TextHideMnemonic;
}

qint64 PDFWidgetStyleImpl::getAnimationTime() const
{
    return m_animationTime >= 0 ? m_animationTime : m_clock.elapsed();
}

void PDFWidgetStyleImpl::setAnimationTime(qint64 milliseconds)
{
    m_animationTime = milliseconds;
}

bool PDFWidgetStyleImpl::isAnimated() const
{
    return !PDFThemeManager::getInstance()->isReducedMotion();
}

void PDFWidgetStyleImpl::animate(const QWidget* widget)
{
    if (!widget || !isAnimated() || m_animationTime >= 0)
    {
        return;
    }

    if (!PDFWidgetStyleImplHelper::contains(m_animatedWidgets, widget))
    {
        // The style gets the painted widget as const (QStyle API), the next
        // frame needs QWidget::update. The widget is held by a QPointer.
        m_animatedWidgets.push_back(const_cast<QWidget*>(widget));
    }

    if (!m_animationTimer.isActive())
    {
        m_animationTimer.start(16, this);
    }
}

bool PDFWidgetStyleImpl::hasProperty(const QWidget* widget, const char* name)
{
    return PDFWidgetStyleProperties::isSet(widget, name);
}

bool PDFWidgetStyleImpl::inherits(const QWidget* widget, const char* className)
{
    return widget && widget->inherits(className);
}

bool PDFWidgetStyleImpl::isOverlayScrollBar(const QWidget* widget)
{
    // QAbstractScrollArea keeps its scroll bars in containers, which are its
    // children (QAbstractScrollAreaScrollBarContainer); a scroll bar of the
    // application placed elsewhere has no such grandparent
    if (!qobject_cast<const QScrollBar*>(widget))
    {
        return false;
    }

    const QWidget* container = widget->parentWidget();
    const QAbstractScrollArea* area = qobject_cast<const QAbstractScrollArea*>(container ? container->parentWidget() : nullptr);
    return area && (area->verticalScrollBar() == widget || area->horizontalScrollBar() == widget) &&
           PDFWidgetStyleProperties::isSet(area, PDFWidgetStyleProperties::OVERLAY_SCROLL_BARS);
}

QFont PDFWidgetStyleImpl::getFont(const QWidget* widget, Font role)
{
    QFont font = PDFThemeFonts::getFont(role);

    if (widget && widget->testAttribute(Qt::WA_SetFont) && !widget->inherits("QTabBar"))
    {
        // The application has chosen a font for this widget, keep what it has chosen
        const QFont widgetFont = widget->font();
        const uint mask = widgetFont.resolveMask();

        if (mask & QFont::FamilyResolved)
        {
            font.setFamilies(widgetFont.families());
        }
        if (mask & QFont::SizeResolved)
        {
            if (widgetFont.pixelSize() > 0)
            {
                font.setPixelSize(widgetFont.pixelSize());
            }
            else
            {
                font.setPointSizeF(widgetFont.pointSizeF());
            }
        }
        if (mask & QFont::WeightResolved)
        {
            font.setWeight(widgetFont.weight());
        }
        if (mask & QFont::StyleResolved)
        {
            font.setStyle(widgetFont.style());
        }
        if (mask & QFont::UnderlineResolved)
        {
            font.setUnderline(widgetFont.underline());
        }
        if (mask & QFont::StrikeOutResolved)
        {
            font.setStrikeOut(widgetFont.strikeOut());
        }
    }

    return font;
}

void PDFWidgetStyleImpl::drawStateOverlay(QPainter* painter, const QRectF& rect, const Radii& radii, const PDFStyleState& state)
{
    if (!state.enabled)
    {
        return;
    }

    if (state.pressed)
    {
        PDFStylePainter::fill(painter, rect, radii, PDFThemeColors::BgPressed);
    }
    else if (state.hover)
    {
        PDFStylePainter::fill(painter, rect, radii, PDFThemeColors::BgHover);
    }
}

void PDFWidgetStyleImpl::drawIcon(QPainter* painter, const QRectF& rect, const QIcon& icon, const QColor& color, const PDFStyleState& state)
{
    if (icon.isNull() || rect.isEmpty())
    {
        return;
    }

    QString name = PDFThemeIcons::getIconName(icon);

    if (name.isEmpty() && !icon.name().isEmpty())
    {
        // An icon of the icon theme of the system (the standard context menu of
        // a line edit) is drawn by the system in the colors of the palette. It
        // is replaced by the icon of the design, or it is not drawn at all.
        name = PDFThemeIcons::getReplacementName(icon);

        if (name.isEmpty())
        {
            return;
        }
    }

    if (!name.isEmpty())
    {
        PDFStylePainter::icon(painter, rect, name, color);
        return;
    }

    QIcon::Mode mode = QIcon::Normal;
    if (!state.enabled)
    {
        mode = QIcon::Disabled;
    }
    else if (state.selected)
    {
        mode = QIcon::Selected;
    }
    else if (state.hover || state.pressed)
    {
        mode = QIcon::Active;
    }

    icon.paint(painter, rect.toAlignedRect(), Qt::AlignCenter, mode, state.on ? QIcon::On : QIcon::Off);
}

void PDFWidgetStyleImpl::drawText(QPainter* painter, const QRectF& rect, int alignment, const QString& text, const QFont& font, const QColor& color, const QWidget* widget) const
{
    PDFStylePainter::text(painter, rect, alignment | Qt::TextSingleLine | getMnemonicFlag(widget), text, font, color);
}

int PDFWidgetStyleImpl::getTextWidth(const QString& text, const QFont& font)
{
    if (text.isEmpty())
    {
        return 0;
    }

    return qCeil(PDFStylePainter::textWidth(text, font, Qt::TextHideMnemonic | Qt::TextSingleLine));
}

QString PDFWidgetStyleImpl::getElidedText(const QString& text, const QFont& font, qreal width, Qt::TextElideMode mode)
{
    const QFontMetricsF metrics(font);
    return metrics.elidedText(text, mode, qMax(0.0, width), Qt::TextShowMnemonic);
}

QRect PDFWidgetStyleImpl::visualRect(const QStyleOption* option, const QRect& outer, const QRect& rect)
{
    return QStyle::visualRect(option ? option->direction : Qt::LeftToRight, outer, rect);
}

QRectF PDFWidgetStyleImpl::visualRect(bool rightToLeft, const QRectF& outer, const QRectF& rect)
{
    if (!rightToLeft)
    {
        return rect;
    }

    return QRectF(outer.left() + outer.right() - rect.right(), rect.top(), rect.width(), rect.height());
}

bool PDFWidgetStyleImpl::isTranslucencyAvailable()
{
    static const bool available = PDFWidgetStyleImplHelper::detectTranslucency();
    return available;
}

PDFWidgetStyleImpl::PopupKind PDFWidgetStyleImpl::getPopupKind(const QWidget* widget)
{
    if (!widget)
    {
        return PopupKind::None;
    }

    if (qobject_cast<const QMenu*>(widget))
    {
        if (widget->windowType() != Qt::Popup)
        {
            // Torn off menu
            return PopupKind::None;
        }

        return hasProperty(widget, PDFWidgetStyleProperties::POPOVER) ? PopupKind::Popover : PopupKind::Menu;
    }

    if (widget->inherits("QComboBoxPrivateContainer") || widget->inherits("QCalendarPopup"))
    {
        return PopupKind::Popover;
    }

    // The tooltip of Qt (QTipLabel) has no margins for a shadow: it computes
    // its size and position by itself. It is an opaque panel (PE_PanelTipLabel).
    if (widget->inherits("pdf::PDFToolTipWindow"))
    {
        return PopupKind::ToolTip;
    }

    if (widget->isWindow() && hasProperty(widget, PDFWidgetStyleProperties::POPOVER))
    {
        return PopupKind::Popover;
    }

    return PopupKind::None;
}

QMargins PDFWidgetStyleImpl::getPopupMargins(const QWidget* widget)
{
    if (!widget)
    {
        return QMargins();
    }

    // A popup asks for its geometry before it is prepared by the style
    const QVariant translucent = widget->property(PDFWidgetStyleImplHelper::TRANSLUCENT);
    const bool isTranslucent = translucent.isValid() ? translucent.toBool() : isTranslucencyAvailable();
    return isTranslucent ? getShadowMargins(getPopupKind(widget)) : QMargins();
}

QMargins PDFWidgetStyleImpl::getShadowMargins(PopupKind kind)
{
    switch (kind)
    {
        case PopupKind::Menu:
            // Shadow 0 / 4 / 16
            return QMargins(16, 12, 16, 20);

        case PopupKind::Popover:
        case PopupKind::ToolTip:
            // Shadow 0 / 8 / 24
            return QMargins(24, 16, 24, 32);

        case PopupKind::None:
            break;
    }

    return QMargins();
}

void PDFWidgetStyleImpl::drawPopupPanel(QPainter* painter, const QRect& rect, const QWidget* widget, PopupKind kind, qreal radius, Color border)
{
    const QMargins margins = getPopupMargins(widget);

    if (margins.isNull())
    {
        // Opaque window: the panel fills the window, corners can not be rounded
        PDFStylePainter::fillRect(painter, rect, PDFThemeColors::BgSurface);
        PDFStylePainter::strokeInside(painter, rect, Radii(0.0), border, 1.0);
        return;
    }

    const QRectF panel = QRectF(rect).marginsRemoved(QMarginsF(margins));
    const bool isMenu = kind == PopupKind::Menu;
    PDFStylePainter::shadow(painter, panel, Radii(radius), QPointF(0.0, isMenu ? 4.0 : 8.0), isMenu ? 16.0 : 24.0, color(PDFThemeColors::EffectShadow));
    PDFStylePainter::fill(painter, panel, Radii(radius), PDFThemeColors::BgSurface);
    PDFStylePainter::strokeInside(painter, panel, Radii(radius), border, 1.0);
}

void PDFWidgetStyleImpl::polish(QWidget* widget)
{
    if (!widget || qobject_cast<QFocusFrame*>(widget))
    {
        return;
    }

    // Hover is a part of the look of the controls. It is not turned on for
    // other widgets: a widget with hover is repainted whole, whenever the
    // pointer enters or leaves it.
    if (needsHover(widget) && !widget->property(PDFWidgetStyleImplHelper::SAVED_HOVER).isValid())
    {
        widget->setProperty(PDFWidgetStyleImplHelper::SAVED_HOVER, widget->testAttribute(Qt::WA_Hover));
        widget->setAttribute(Qt::WA_Hover, true);
    }

    preparePopup(widget);

    // The background of a widget is drawn by the style (PE_Widget), not from the palette
    ensureStyledBackground(widget);

    for (const auto& area : m_areas)
    {
        area->polish(widget);
    }
}

void PDFWidgetStyleImpl::ensureStyledBackground(QWidget* widget)
{
    if (!needsStyledBackground(widget))
    {
        return;
    }

    if (!widget->property(PDFWidgetStyleImplHelper::SAVED_STYLED).isValid())
    {
        widget->setProperty(PDFWidgetStyleImplHelper::SAVED_STYLED, widget->testAttribute(Qt::WA_StyledBackground));
        widget->setProperty(PDFWidgetStyleImplHelper::SAVED_AUTOFILL, widget->autoFillBackground());
    }

    widget->setAttribute(Qt::WA_StyledBackground, true);

    if (!widget->isWindow() && widget->autoFillBackground())
    {
        // Otherwise the palette is drawn below the shape of the widget
        widget->setAutoFillBackground(false);
    }
}

void PDFWidgetStyleImpl::unpolish(QWidget* widget)
{
    if (!widget || qobject_cast<QFocusFrame*>(widget))
    {
        return;
    }

    for (const auto& area : m_areas)
    {
        area->unpolish(widget);
    }

    restorePopup(widget);

    const QVariant savedStyled = widget->property(PDFWidgetStyleImplHelper::SAVED_STYLED);
    if (savedStyled.isValid())
    {
        widget->setAttribute(Qt::WA_StyledBackground, savedStyled.toBool());
        widget->setAutoFillBackground(widget->property(PDFWidgetStyleImplHelper::SAVED_AUTOFILL).toBool());
        widget->setProperty(PDFWidgetStyleImplHelper::SAVED_STYLED, QVariant());
        widget->setProperty(PDFWidgetStyleImplHelper::SAVED_AUTOFILL, QVariant());
    }

    const QVariant savedHover = widget->property(PDFWidgetStyleImplHelper::SAVED_HOVER);
    if (savedHover.isValid())
    {
        widget->setAttribute(Qt::WA_Hover, savedHover.toBool());
        widget->setProperty(PDFWidgetStyleImplHelper::SAVED_HOVER, QVariant());
    }

    if (m_focusFrame && m_focusFrame->widget() == widget)
    {
        m_focusFrame->setWidget(nullptr);
    }
}

void PDFWidgetStyleImpl::polish(QApplication* application)
{
    if (!application || m_applicationPolished)
    {
        return;
    }

    m_applicationPolished = true;
    s_applicationImpl = this;
    m_savedPalette = QApplication::palette();
    m_savedToolTipPalette = QToolTip::palette();
    m_savedFont = QApplication::font();
    m_savedClassFonts.clear();
    for (const char* className : { "QPushButton", "QToolButton", "QMenu", "QMenuBar", "QHeaderView", "QStatusBar", "QTipLabel", "QMessageBox", "QTabBar" })
    {
        m_savedClassFonts.emplace_back(className, QApplication::font(className));
    }

    static constexpr Qt::UIEffect effects[] = { Qt::UI_AnimateMenu, Qt::UI_FadeMenu, Qt::UI_AnimateCombo, Qt::UI_AnimateTooltip, Qt::UI_FadeTooltip, Qt::UI_AnimateToolBox };
    for (size_t i = 0; i < std::size(effects); ++i)
    {
        // The effects draw a popup through an opaque window, which loses its shadow
        m_savedEffects[i] = QApplication::isEffectEnabled(effects[i]);
        QApplication::setEffectEnabled(effects[i], false);
    }

    PDFThemeFonts::loadFonts();
    QApplication::setFont(PDFThemeFonts::getFont(Font::Body));
    QApplication::setFont(PDFThemeFonts::getFont(Font::BodySemiBold), "QPushButton");
    QApplication::setFont(PDFThemeFonts::getFont(Font::BodyMedium), "QToolButton");
    QApplication::setFont(PDFThemeFonts::getFont(Font::Body), "QMenu");
    QApplication::setFont(PDFThemeFonts::getFont(Font::BodyMedium), "QMenuBar");
    QApplication::setFont(PDFThemeFonts::getFont(Font::Caption), "QHeaderView");
    QApplication::setFont(PDFThemeFonts::getFont(Font::CaptionRegular), "QStatusBar");
    QApplication::setFont(PDFThemeFonts::getFont(Font::SmallMedium), "QTipLabel");
    QApplication::setFont(PDFThemeFonts::getFont(Font::Body), "QMessageBox");
    QApplication::setFont(PDFThemeFonts::getFont(Font::SmallSemiBold), "QTabBar");

    // Group boxes and dock widgets have no font of their own: their children
    // would inherit it. Their titles are drawn by the font of the design.

    applyLeakPalette();
    if (!applyColorScheme())
    {
        return;
    }
    applyLeakPalette();

    // Default delegates of item views (QStyledItemDelegate without a factory of its own)
    // take the editors from the default factory of the application. The factory of Qt
    // creates stock widgets drawn from the palette (violet text and selection) and a line
    // edit with its own frame inside of the ring of the cell. A factory set by the
    // application is kept; Qt's own factory is the private QDefaultItemEditorFactory.
    const QItemEditorFactory* itemEditorFactory = QItemEditorFactory::defaultFactory();
    if (QByteArray(typeid(*itemEditorFactory).name()).contains("QDefaultItemEditorFactory"))
    {
        PDFItemEditorFactory* factory = new PDFItemEditorFactory();
        QItemEditorFactory::setDefaultFactory(factory);
        m_installedItemEditorFactory = factory;
    }

    // A filter of the application: the gate of the retired objects stays in front of it
    PDFDeferredDeletion::installEventFilter(application, this);
}

void PDFWidgetStyleImpl::unpolish(QApplication* application)
{
    if (!application || !m_applicationPolished)
    {
        return;
    }

    m_applicationPolished = false;
    if (s_applicationImpl == this)
    {
        s_applicationImpl.clear();
    }
    application->removeEventFilter(this);
    m_animationTimer.stop();
    m_animatedWidgets.clear();
    m_seenAlt.clear();
    setCachedMenuShortcutColumnWidth(nullptr, -1);

    // Work scheduled by the event filter belongs to the style of the application
    m_splitterHoverTimer.stop();
    m_splitterHoverHandle.clear();
    m_pendingToolBars.clear();

    if (m_focusFrame)
    {
        m_focusFrame->setWidget(nullptr);
    }

    static constexpr Qt::UIEffect effects[] = { Qt::UI_AnimateMenu, Qt::UI_FadeMenu, Qt::UI_AnimateCombo, Qt::UI_AnimateTooltip, Qt::UI_FadeTooltip, Qt::UI_AnimateToolBox };
    for (size_t i = 0; i < std::size(effects); ++i)
    {
        QApplication::setEffectEnabled(effects[i], m_savedEffects[i]);
    }

    m_paletteGuard = true;
    QGuiApplication::styleHints()->unsetColorScheme();
    QApplication::setPalette(m_savedPalette);
    QToolTip::setPalette(m_savedToolTipPalette);
    m_paletteGuard = false;

    QApplication::setFont(m_savedFont);
    for (const auto& [className, font] : m_savedClassFonts)
    {
        QApplication::setFont(font, className);
    }
    m_savedClassFonts.clear();

    // The factory of Qt is used again (Qt deletes the installed factory), unless
    // the application has replaced it meanwhile (its factory could even have
    // got the address of ours, so the type is compared too)
    const QItemEditorFactory* currentFactory = QItemEditorFactory::defaultFactory();
    if (m_installedItemEditorFactory && currentFactory == m_installedItemEditorFactory && typeid(*currentFactory) == typeid(PDFItemEditorFactory))
    {
        QItemEditorFactory::setDefaultFactory(nullptr);
    }
    m_installedItemEditorFactory = nullptr;
}

int PDFWidgetStyleImpl::getCachedMenuShortcutColumnWidth(const QMenu* menu) const
{
    if (!menu || !m_applicationPolished || m_menuShortcutColumnMenu.data() != menu || m_menuShortcutColumnActions != menu->actions().size())
    {
        return -1;
    }

    return m_menuShortcutColumnWidth;
}

void PDFWidgetStyleImpl::setCachedMenuShortcutColumnWidth(const QMenu* menu, int width)
{
    // Only the event filter of the application tells, when the value is old
    const bool isKept = menu && m_applicationPolished && width >= 0;
    m_menuShortcutColumnMenu = isKept ? menu : nullptr;
    m_menuShortcutColumnWidth = isKept ? width : -1;
    m_menuShortcutColumnActions = isKept ? menu->actions().size() : -1;
}

bool PDFWidgetStyleImpl::eventFilter(QObject* watched, QEvent* event)
{
    // The column of the shortcuts of a menu is measured again after a change of its
    // actions (texts, shortcuts, visibility), of its font or of its style
    if (m_menuShortcutColumnMenu.isObject(watched))
    {
        switch (event->type())
        {
            case QEvent::ActionAdded:
            case QEvent::ActionChanged:
            case QEvent::ActionRemoved:
            case QEvent::FontChange:
            case QEvent::ApplicationFontChange:
            case QEvent::StyleChange:
            case QEvent::LanguageChange:
            case QEvent::Polish:
                setCachedMenuShortcutColumnWidth(nullptr, -1);
                break;

            default:
                break;
        }
    }

    switch (event->type())
    {
        case QEvent::KeyPress:
        {
            const QKeyEvent* keyEvent = static_cast<const QKeyEvent*>(event);
            const int key = keyEvent->key();

            if (key == Qt::Key_Alt)
            {
                m_altDown = true;

                if (QWidget* widget = qobject_cast<QWidget*>(watched))
                {
                    updateMnemonics(widget->window());
                }
            }
            else if (key != Qt::Key_Shift && key != Qt::Key_Control && key != Qt::Key_Meta && key != Qt::Key_AltGr)
            {
                setKeyboardModality(true);

                if (navigateVerticalTabBar(watched, key))
                {
                    return true;
                }
            }
            break;
        }

        case QEvent::KeyRelease:
        {
            const QKeyEvent* keyEvent = static_cast<const QKeyEvent*>(event);

            if (keyEvent->key() == Qt::Key_Alt)
            {
                resetAlt(watched);
            }
            break;
        }

        case QEvent::WindowDeactivate:
            // The release of the Alt key goes to another window (Alt + Tab)
            resetAlt(watched);
            break;

        case QEvent::MouseButtonPress:
        case QEvent::TouchBegin:
        case QEvent::TabletPress:
        {
            setKeyboardModality(false);

            if (event->type() == QEvent::MouseButtonPress && handlePopupMarginEvent(watched, static_cast<QMouseEvent*>(event)))
            {
                return true;
            }
            break;
        }

        case QEvent::MouseMove:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseButtonDblClick:
            if (handlePopupMarginEvent(watched, static_cast<QMouseEvent*>(event)))
            {
                return true;
            }
            break;

        case QEvent::ShortcutOverride:
        {
            // A real key, which may become a shortcut (F6 between the regions of a tool): Qt sends this event to the
            // focus object for every key press before it looks up the shortcuts (QWindowSystemInterface::
            // handleShortcutEvent), and a key consumed as a shortcut never arrives as a KeyPress. The same keys as
            // the KeyPress rule; Alt is the KeyPress rule of the mnemonics. The reason of a focus move is no proof of
            // a key (R36-1): Qt itself moves the focus "by Tab" when a dialog opens or a focused widget is disabled or
            // hidden, so the FocusIn event never sets the modality.
            const int key = static_cast<const QKeyEvent*>(event)->key();
            if (key != Qt::Key_Alt && key != Qt::Key_Shift && key != Qt::Key_Control && key != Qt::Key_Meta && key != Qt::Key_AltGr)
            {
                setKeyboardModality(true);
            }
            break;
        }

        case QEvent::FocusIn:
        case QEvent::FocusOut:
            if (watched->isWidgetType())
            {
                QMetaObject::invokeMethod(this, &PDFWidgetStyleImpl::updateFocusFrame, Qt::QueuedConnection);
            }
            break;

        case QEvent::ParentChange:
        {
            // The widget with the focus frame (or its ancestor) has moved to another
            // parent, maybe to another window: QFocusFrame keeps its parent from the
            // old hierarchy (QWidget::mapTo warns, the frame is drawn into the old
            // window), so it is detached and attached again from the event loop
            QWidget* widget = qobject_cast<QWidget*>(watched);
            QWidget* framed = m_focusFrame ? m_focusFrame->widget() : nullptr;
            if (widget && framed && (framed == widget || widget->isAncestorOf(framed)))
            {
                framed->disconnect(m_focusFrame);
                m_focusFrame->setWidget(nullptr);
                QMetaObject::invokeMethod(this, &PDFWidgetStyleImpl::updateFocusFrame, Qt::QueuedConnection);
            }
            break;
        }

        case QEvent::Show:
        case QEvent::ShowToParent:
        {
            QWidget* widget = qobject_cast<QWidget*>(watched);
            if (widget && event->type() == QEvent::Show && widget->isWindow() && !getPopupMargins(widget).isNull())
            {
                movePopup(widget);
            }

            // Qt fills some widgets from the palette after they have been prepared
            // by the style (a widget set to a scroll area, pages of containers)
            if (widget && !widget->isWindow() && widget->autoFillBackground() && widget->testAttribute(Qt::WA_WState_Polished))
            {
                ensureStyledBackground(widget);
            }
            break;
        }

        case QEvent::Hide:
        {
            QWidget* widget = qobject_cast<QWidget*>(watched);
            if (widget && widget->isWindow())
            {
                widget->setProperty(PDFWidgetStyleImplHelper::POPUP_MOVED, QVariant());
                if (widget->property(PDFWidgetStyleProperties::POPUP_ANCHOR).isValid())
                {
                    widget->setProperty(PDFWidgetStyleProperties::POPUP_ANCHOR, QVariant());
                }
            }
            break;
        }

        case QEvent::Close:
        {
            QWidget* widget = qobject_cast<QWidget*>(watched);
            if (widget && widget->isWindow())
            {
                m_seenAlt.removeAll(QPointer<QWidget>(widget));
                m_seenAlt.removeAll(QPointer<QWidget>());
            }
            break;
        }

        case QEvent::Paint:
        {
            if (paintLineEditButton(watched))
            {
                return true;
            }

            QWidget* widget = qobject_cast<QWidget*>(watched);
            if (widget && !widget->isWindow() && widget->autoFillBackground() && widget->testAttribute(Qt::WA_WState_Polished))
            {
                // The fill has been turned on later than the widget was shown
                ensureStyledBackground(widget);
            }

            // The popup of a calendar is a plain widget, its panel is drawn here
            if (widget && widget->isWindow() && widget->property(PDFWidgetStyleImplHelper::TRANSLUCENT).isValid() && widget->inherits("QCalendarPopup"))
            {
                QPainter painter(widget);
                drawPopupPanel(&painter, widget->rect(), widget, PopupKind::Popover, 12.0, Color::BorderDefault);
            }
            break;
        }

        case QEvent::ToolTip:
        {
            // Tooltips are shown by the tooltip of the library
            QWidget* widget = qobject_cast<QWidget*>(watched);
            const QHelpEvent* helpEvent = static_cast<const QHelpEvent*>(event);
            if (widget && PDFToolTip::showForWidget(widget, helpEvent->globalPos(), helpEvent->pos()))
            {
                return true;
            }
            break;
        }

        case QEvent::StyleChange:
        {
            // The toolbar computes the margins of its layout from the metrics again
            QToolBar* toolBar = qobject_cast<QToolBar*>(watched);
            // The style of the application can be wrapped by a style sheet or by a
            // proxy style, only a toolbar with a style of its own is left alone
            if (toolBar && !toolBar->testAttribute(Qt::WA_SetStyle) && toolBar->testAttribute(Qt::WA_WState_Polished))
            {
                scheduleToolBarMargins(toolBar);
            }
            break;
        }

        case QEvent::Move:
        case QEvent::Resize:
        {
            QWidget* extension = qobject_cast<QWidget*>(watched);
            if (extension && extension->inherits("QToolBarExtension") && !extension->testAttribute(Qt::WA_SetStyle) &&
                extension->parentWidget() && !extension->parentWidget()->testAttribute(Qt::WA_SetStyle))
            {
                placeToolBarExtension(extension);
            }
            break;
        }

        case QEvent::Enter:
            setSplitterHover(watched, true);
            break;

        case QEvent::Leave:
            setSplitterHover(watched, false);
            break;

        case QEvent::ApplicationPaletteChange:
        case QEvent::ThemeChange:
            if (watched == qApp && !m_paletteGuard)
            {
                QMetaObject::invokeMethod(this, &PDFWidgetStyleImpl::applyLeakPalette, Qt::QueuedConnection);
            }
            break;

        default:
            break;
    }

    return QObject::eventFilter(watched, event);
}

void PDFWidgetStyleImpl::resetAlt(QObject* watched)
{
    if (!m_altDown)
    {
        return;
    }

    m_altDown = false;

    if (QWidget* widget = qobject_cast<QWidget*>(watched))
    {
        const QList<QMenuBar*> menuBars = widget->window()->findChildren<QMenuBar*>();
        for (QMenuBar* menuBar : menuBars)
        {
            menuBar->update();
        }
    }
}

bool PDFWidgetStyleImpl::handlePopupMarginEvent(QObject* watched, QMouseEvent* event)
{
    QWidget* popup = qobject_cast<QWidget*>(watched);
    if (!popup || !popup->isWindow() || event == m_forwardedMouseEvent)
    {
        return false;
    }

    const QMargins margins = getPopupMargins(popup);
    if (margins.isNull())
    {
        return false;
    }

    const QPoint position = event->position().toPoint();
    if (!popup->rect().contains(position) || popup->rect().marginsRemoved(margins).contains(position))
    {
        // Inside of the panel, or outside of the window (the popup grabs the mouse)
        return false;
    }

    // The pointer is in the transparent margin with the shadow. The margin is
    // not a part of the popup for the user: the event belongs to the menu or
    // to the menu bar, which lies below the margin (the margin of a submenu
    // covers a strip of its parent menu).
    const QPoint globalPosition = event->globalPosition().toPoint();
    QWidget* target = nullptr;

    const QWidgetList windows = QApplication::topLevelWidgets();
    for (QWidget* window : windows)
    {
        if (window == popup || !window->isVisible())
        {
            continue;
        }

        const QPoint windowPosition = window->mapFromGlobal(globalPosition);

        if (qobject_cast<QMenu*>(window))
        {
            if (window->rect().marginsRemoved(getPopupMargins(window)).contains(windowPosition))
            {
                target = window;
                break;
            }
        }
        else if (!target && window->rect().contains(windowPosition))
        {
            for (QWidget* child = window->childAt(windowPosition); child; child = child->parentWidget())
            {
                if (qobject_cast<QMenuBar*>(child))
                {
                    target = child;
                    break;
                }
            }
        }
    }

    if (target)
    {
        const QPointF targetPosition = target->mapFromGlobal(event->globalPosition());
        const QPointF scenePosition = target->window()->mapFromGlobal(event->globalPosition());
        QMouseEvent forwardedEvent(event->type(), targetPosition, scenePosition, event->globalPosition(), event->button(), event->buttons(), event->modifiers(), event->pointingDevice());

        // The forwarded event is recognized by its address: its handler can
        // run a nested event loop (an action, which opens a dialog), where the
        // application can replace the style (this object is deleted then)
        const QEvent* previousEvent = m_forwardedMouseEvent;
        m_forwardedMouseEvent = &forwardedEvent;
        QPointer<PDFWidgetStyleImpl> guard(this);
        QCoreApplication::sendEvent(target, &forwardedEvent);
        if (guard)
        {
            m_forwardedMouseEvent = previousEvent;
        }
        return true;
    }

    if (event->type() == QEvent::MouseButtonPress)
    {
        // A click into the shadow is a click outside of the popups. A popup can
        // refuse to close, so the popups are not closed in an endless loop.
        for (int i = 0; i < 32; ++i)
        {
            QWidget* activePopup = QApplication::activePopupWidget();
            if (!activePopup || !activePopup->close())
            {
                break;
            }
        }
        return true;
    }

    return false;
}

void PDFWidgetStyleImpl::timerEvent(QTimerEvent* event)
{
    if (event->timerId() == m_splitterHoverTimer.timerId())
    {
        // Single shot
        m_splitterHoverTimer.stop();
        showSplitterHover();
        return;
    }

    if (event->timerId() != m_animationTimer.timerId())
    {
        QObject::timerEvent(event);
        return;
    }

    // Widgets register themselves again, when they draw the next frame
    const QList<QPointer<QWidget>> widgets = m_animatedWidgets;
    m_animatedWidgets.clear();

    if (widgets.isEmpty())
    {
        m_animationTimer.stop();
        return;
    }

    for (const QPointer<QWidget>& widget : widgets)
    {
        if (widget && widget->isVisible())
        {
            widget->update();
        }
    }
}

void PDFWidgetStyleImpl::onThemeChanged()
{
    if (!m_applicationPolished)
    {
        return;
    }

    if (!applyColorScheme())
    {
        return;
    }
    applyLeakPalette();

    // The handlers of the events are code of the application, which can delete
    // other widgets of the list
    QList<QPointer<QWidget>> widgets;
    for (QWidget* widget : QApplication::allWidgets())
    {
        widgets.push_back(widget);
    }

    for (const QPointer<QWidget>& widget : widgets)
    {
        if (!widget)
        {
            continue;
        }

        QEvent styleChange(QEvent::StyleChange);
        QCoreApplication::sendEvent(widget, &styleChange);
        if (!widget)
        {
            continue;
        }
        widget->update();

        QToolBar* toolBar = qobject_cast<QToolBar*>(widget);
        if (toolBar && !toolBar->testAttribute(Qt::WA_SetStyle) && toolBar->testAttribute(Qt::WA_WState_Polished))
        {
            // The toolbar has computed its margins from the metrics, see the event filter
            applyToolBarMargins(toolBar);
        }

        if (!widget->testAttribute(Qt::WA_SetStyle) && widget->testAttribute(Qt::WA_WState_Polished) && isGraphicsViewViewport(widget))
        {
            // The palette of the viewport of a graphics view has the colors of the theme
            applyGraphicsViewPalette(widget, true);
        }
    }
}

void PDFWidgetStyleImpl::onFollowingSystemColorSchemeChanged()
{
    if (!m_applicationPolished)
    {
        return;
    }

    if (applyColorScheme())
    {
        applyLeakPalette();
    }
}

bool PDFWidgetStyleImpl::applyColorScheme()
{
    // The request is delivered at once by some platforms (Windows): the change of
    // the scheme is signaled to the application, which can change the theme from
    // its slot (this function is entered again), and the palette of the application
    // is reset. The guard is restored, not cleared - the call can be nested.
    QPointer<PDFWidgetStyleImpl> self(this);
    const bool isPaletteGuarded = m_paletteGuard;
    m_paletteGuard = true;

    const PDFThemeManager* themeManager = PDFThemeManager::getInstance();
    if (themeManager->isFollowingSystemColorScheme())
    {
        // A requested scheme would hide the scheme of the system and its changes
        QGuiApplication::styleHints()->unsetColorScheme();
    }
    else
    {
        QGuiApplication::styleHints()->setColorScheme(themeManager->getTheme().isDark() ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
    }

    if (!self)
    {
        return false;
    }

    m_paletteGuard = isPaletteGuarded;
    return true;
}

void PDFWidgetStyleImpl::applyLeakPalette()
{
    if (m_paletteGuard || !m_applicationPolished)
    {
        return;
    }

    m_paletteGuard = true;

    const QPalette leakPalette = PDFThemeColors::createLeakPalette();
    if (QApplication::palette() != leakPalette)
    {
        QApplication::setPalette(leakPalette);
    }
    // The tooltip of Qt draws its text by itself (a rich text as well), so it
    // has the palette of a text widget of the library
    const QPalette toolTipPalette = createToolTipPalette();
    if (QToolTip::palette() != toolTipPalette)
    {
        QToolTip::setPalette(toolTipPalette);
    }

    m_paletteGuard = false;
}

QPalette PDFWidgetStyleImpl::createToolTipPalette()
{
    const PDFThemeColors& theme = PDFThemeManager::getInstance()->getTheme();
    QPalette palette = PDFThemeWidgetHelper::createTextPalette(Color::TextPrimary);

    for (QPalette::ColorGroup group : { QPalette::Active, QPalette::Inactive, QPalette::Disabled })
    {
        palette.setColor(group, QPalette::ToolTipText, theme.getColor(Color::TextPrimary));
        palette.setColor(group, QPalette::ToolTipBase, theme.getColor(Color::BgSurface));
    }

    return palette;
}

void PDFWidgetStyleImpl::setKeyboardModality(bool keyboardModality)
{
    if (m_keyboardModality == keyboardModality)
    {
        return;
    }

    m_keyboardModality = keyboardModality;

    if (QWidget* focusWidget = QApplication::focusWidget())
    {
        focusWidget->update();
    }

    QMetaObject::invokeMethod(this, &PDFWidgetStyleImpl::updateFocusFrame, Qt::QueuedConnection);
}

bool PDFWidgetStyleImpl::isOutsideFocusRingWidget(const QWidget* widget) const
{
    if (!widget || !widget->isVisible() || !widget->isEnabled())
    {
        return false;
    }

    if (widget->property(PDFWidgetStyleProperties::RADIUS).isValid())
    {
        return true;
    }

    if (const QToolButton* toolButton = qobject_cast<const QToolButton*>(widget))
    {
        // Buttons of a line edit and items of a status bar draw their ring inside of their shape
        return !inherits(toolButton->parentWidget(), "QLineEdit") && !hasProperty(widget, PDFWidgetStyleProperties::STATUS_ITEM);
    }

    if (const QGroupBox* groupBox = qobject_cast<const QGroupBox*>(widget))
    {
        // The check box of a group box has the ring of a check box
        return groupBox->isCheckable();
    }

    return qobject_cast<const QPushButton*>(widget) || qobject_cast<const QCheckBox*>(widget) || qobject_cast<const QRadioButton*>(widget);
}

void PDFWidgetStyleImpl::updateFocusFrame()
{
    if (!m_applicationPolished)
    {
        return;
    }

    QWidget* focusWidget = QApplication::focusWidget();
    const bool isShown = m_keyboardModality && isOutsideFocusRingWidget(focusWidget);

    if (!isShown)
    {
        if (m_focusFrame && m_focusFrame->widget())
        {
            m_focusFrame->widget()->disconnect(m_focusFrame);
            m_focusFrame->setWidget(nullptr);
        }
        return;
    }

    if (!m_focusFrame)
    {
        m_focusFrame = new QFocusFrame();
    }

    if (m_focusFrame->widget() != focusWidget)
    {
        if (m_focusFrame->widget())
        {
            m_focusFrame->widget()->disconnect(m_focusFrame);
        }

        m_focusFrame->setWidget(focusWidget);

        // The focused widget is foreign to the frame (the frame is only placed beside it)
        if (QAbstractButton* button = qobject_cast<QAbstractButton*>(focusWidget))
        {
            // The ring of a check box depends on its state
            PDFDeferredDeletion::connect(button, &QAbstractButton::toggled, m_focusFrame.data(), qOverload<>(&QWidget::update));
        }
        else if (QGroupBox* groupBox = qobject_cast<QGroupBox*>(focusWidget))
        {
            PDFDeferredDeletion::connect(groupBox, &QGroupBox::toggled, m_focusFrame.data(), qOverload<>(&QWidget::update));
        }
    }

    m_focusFrame->update();
}

void PDFWidgetStyleImpl::updateMnemonics(QWidget* window)
{
    if (!window)
    {
        return;
    }

    if (!PDFWidgetStyleImplHelper::contains(m_seenAlt, window))
    {
        m_seenAlt.push_back(window);
    }

    const QList<QWidget*> children = window->findChildren<QWidget*>();
    for (QWidget* child : children)
    {
        if (!child->isWindow() && child->isVisible())
        {
            child->update();
        }
    }
}

void PDFWidgetStyleImpl::preparePopup(QWidget* widget)
{
    const PopupKind kind = getPopupKind(widget);

    if (kind == PopupKind::None || !isTranslucencyAvailable() || widget->property(PDFWidgetStyleImplHelper::TRANSLUCENT).isValid())
    {
        return;
    }

    if (widget->testAttribute(Qt::WA_WState_Created) && widget->windowHandle() && !widget->windowHandle()->format().hasAlpha())
    {
        // The native window exists already and it is opaque
        widget->setProperty(PDFWidgetStyleImplHelper::TRANSLUCENT, false);
        return;
    }

    widget->setProperty(PDFWidgetStyleImplHelper::SAVED_FLAGS, static_cast<qulonglong>(widget->windowFlags().toInt()));
    widget->setProperty(PDFWidgetStyleImplHelper::SAVED_POPUP_OPAQUE, widget->testAttribute(Qt::WA_OpaquePaintEvent));
    widget->setProperty(PDFWidgetStyleImplHelper::SAVED_POPUP_NO_BACKGROUND, widget->testAttribute(Qt::WA_NoSystemBackground));

    // Changing of the flags must not create or recreate the window
    const bool wasCreated = widget->testAttribute(Qt::WA_WState_Created);
    const bool wasRightToLeft = widget->testAttribute(Qt::WA_RightToLeft);
    widget->setAttribute(Qt::WA_OpaquePaintEvent, false);
    widget->setAttribute(Qt::WA_TranslucentBackground, true);
    widget->setWindowFlag(Qt::FramelessWindowHint, true);
    widget->setWindowFlag(Qt::NoDropShadowWindowHint, true);
    widget->setAttribute(Qt::WA_RightToLeft, wasRightToLeft);
    widget->setAttribute(Qt::WA_WState_Created, wasCreated);
    widget->setProperty(PDFWidgetStyleImplHelper::TRANSLUCENT, true);

    if (qobject_cast<QMenu*>(widget) || widget->inherits("QCalendarPopup"))
    {
        const QMargins margins = widget->contentsMargins();
        widget->setProperty(PDFWidgetStyleImplHelper::SAVED_MARGINS, QVariant::fromValue(margins));
        widget->setContentsMargins(getShadowMargins(kind) + (widget->inherits("QCalendarPopup") ? QMargins(9, 9, 9, 9) : QMargins()));
    }
}

void PDFWidgetStyleImpl::restorePopup(QWidget* widget)
{
    const QVariant translucent = widget->property(PDFWidgetStyleImplHelper::TRANSLUCENT);

    if (!translucent.isValid())
    {
        return;
    }

    if (translucent.toBool())
    {
        const QVariant margins = widget->property(PDFWidgetStyleImplHelper::SAVED_MARGINS);
        if (margins.isValid())
        {
            widget->setContentsMargins(margins.value<QMargins>());
        }

        const bool wasCreated = widget->testAttribute(Qt::WA_WState_Created);
        widget->setAttribute(Qt::WA_TranslucentBackground, false);
        widget->setAttribute(Qt::WA_NoSystemBackground, widget->property(PDFWidgetStyleImplHelper::SAVED_POPUP_NO_BACKGROUND).toBool());
        widget->setAttribute(Qt::WA_OpaquePaintEvent, widget->property(PDFWidgetStyleImplHelper::SAVED_POPUP_OPAQUE).toBool());
        widget->setWindowFlags(Qt::WindowFlags::fromInt(static_cast<int>(widget->property(PDFWidgetStyleImplHelper::SAVED_FLAGS).toULongLong())));
        widget->setAttribute(Qt::WA_WState_Created, wasCreated);
    }

    widget->setProperty(PDFWidgetStyleImplHelper::SAVED_POPUP_OPAQUE, QVariant());
    widget->setProperty(PDFWidgetStyleImplHelper::SAVED_POPUP_NO_BACKGROUND, QVariant());
    widget->setProperty(PDFWidgetStyleImplHelper::TRANSLUCENT, QVariant());
    widget->setProperty(PDFWidgetStyleImplHelper::SAVED_MARGINS, QVariant());
    widget->setProperty(PDFWidgetStyleImplHelper::SAVED_FLAGS, QVariant());
}

void PDFWidgetStyleImpl::movePopup(QWidget* widget)
{
    if (widget->property(PDFWidgetStyleImplHelper::POPUP_MOVED).toBool())
    {
        return;
    }

    if (widget->inherits("QComboBoxPrivateContainer") || widget->inherits("pdf::PDFToolTipWindow") || hasProperty(widget, PDFWidgetStyleProperties::POPUP_PLACED))
    {
        // The position of these popups is computed with the margins
        return;
    }

    const QMargins margins = getPopupMargins(widget);
    QPoint position = widget->pos();

    if (QMenu* menu = qobject_cast<QMenu*>(widget))
    {
        // A submenu is placed by the metric PM_SubMenuOverlap, only its vertical position is corrected
        const QMenu* parentMenu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        const bool isSubMenu = parentMenu && parentMenu != menu && parentMenu->activeAction() && parentMenu->activeAction()->menu() == menu;

        if (isSubMenu)
        {
            return;
        }
    }

    // Qt has placed the window with its margins as if it were the panel: the
    // panel takes the place of the window. The window is anchored by its top
    // left corner (a menu below the pointer or below its button), unless Qt
    // has put it above or to the left of its anchor (a menu, which does not fit
    // below the pointer, a menu above its button, a popup in the right-to-left
    // direction) or it has pushed it to the edge of the screen. Then the panel
    // keeps the bottom or the right edge of the window.
    const QRect window(position, widget->size());

    // The screen of the widget is the screen, where it was shown the last time
    const QScreen* screen = QGuiApplication::screenAt(window.center());
    if (!screen)
    {
        screen = widget->screen();
    }
    const QRect available = screen ? screen->availableGeometry() : QRect();

    // Anchors: the pointer, the widget with the focus (a button opened by the
    // keyboard), the parent of the popup (the editor of a calendar) and the
    // widget below the pointer (a button, which does not take the focus). The
    // anchor of a menu bar is its open item.
    QList<QRect> anchors;
    anchors << QRect(QCursor::pos(), QSize(1, 1));

    for (const QWidget* anchorWidget : { static_cast<const QWidget*>(QApplication::focusWidget()), static_cast<const QWidget*>(widget->parentWidget()),
                                         static_cast<const QWidget*>(QApplication::widgetAt(QCursor::pos())) })
    {
        if (!anchorWidget || anchorWidget == widget || anchorWidget->window() == widget || !anchorWidget->isVisible())
        {
            continue;
        }

        QRect anchor(anchorWidget->mapToGlobal(QPoint(0, 0)), anchorWidget->size());

        if (const QMenuBar* menuBar = qobject_cast<const QMenuBar*>(anchorWidget))
        {
            if (menuBar->activeAction())
            {
                const QRect actionRect = menuBar->actionGeometry(menuBar->activeAction());
                anchor = QRect(menuBar->mapToGlobal(actionRect.topLeft()), actionRect.size());
            }
        }

        anchors << anchor;
    }

    // The widget, which has opened the popup and has said so
    const QVariant ownAnchor = widget->property(PDFWidgetStyleProperties::POPUP_ANCHOR);
    if (ownAnchor.canConvert<QRect>() && ownAnchor.toRect().isValid())
    {
        anchors << ownAnchor.toRect();
    }

    bool isAnchoredByRight = screen && window.right() >= available.right() - 1;
    bool isAnchoredByBottom = screen && window.bottom() >= available.bottom() - 1;

    for (const QRect& anchor : anchors)
    {
        const bool isPoint = anchor.size() == QSize(1, 1);
        const bool isAbove = qAbs(window.bottom() + 1 - anchor.top()) <= 2;
        const bool isBelow = qAbs(window.top() - (anchor.bottom() + 1)) <= 2;

        // The window ends at the top of the anchor and it does not start below it
        if (isAbove && !isBelow)
        {
            isAnchoredByBottom = true;
        }

        // The window ends at the pointer, or it lies above or below a widget
        // and it is aligned with its right edge
        const int anchorRight = isPoint ? anchor.left() : anchor.right() + 1;
        if (qAbs(window.right() + 1 - anchorRight) <= 2 && qAbs(window.left() - anchor.left()) > 2 && (isPoint || isAbove || isBelow))
        {
            isAnchoredByRight = true;
        }
    }

    position += QPoint(isAnchoredByRight ? margins.right() : -margins.left(), isAnchoredByBottom ? margins.bottom() : -margins.top());

    if (screen)
    {
        // Only the panel has to be on the screen, the shadow may leave it
        QRect panel = QRect(position, widget->size()).marginsRemoved(margins);

        if (panel.right() > available.right())
        {
            position.rx() -= panel.right() - available.right();
        }
        if (panel.bottom() > available.bottom())
        {
            position.ry() -= panel.bottom() - available.bottom();
        }

        panel = QRect(position, widget->size()).marginsRemoved(margins);

        if (panel.left() < available.left())
        {
            position.rx() += available.left() - panel.left();
        }
        if (panel.top() < available.top())
        {
            position.ry() += available.top() - panel.top();
        }
    }

    widget->setProperty(PDFWidgetStyleImplHelper::POPUP_MOVED, true);
    widget->move(position);
}

void PDFWidgetStyleProperties::set(QWidget* widget, const char* name, const QVariant& value)
{
    if (!widget || !name)
    {
        return;
    }

    widget->setProperty(name, value);

    // The property changes the geometry and the look, the widget is prepared again
    QStyle* style = widget->style();
    if (style && widget->testAttribute(Qt::WA_WState_Polished))
    {
        style->unpolish(widget);
        style->polish(widget);

        // The focus frame has left the widget, when it was unpolished
        PDFWidgetStyleImpl::requestFocusFrameUpdate();
    }

    // Widgets cache their size hints, the change of the style makes them forget.
    // The handler of the event is code of the application, which can delete the widget.
    QPointer<QWidget> guard(widget);
    QEvent styleChange(QEvent::StyleChange);
    QCoreApplication::sendEvent(widget, &styleChange);

    if (!guard)
    {
        return;
    }

    widget->updateGeometry();
    widget->update();
}

bool PDFWidgetStyleProperties::isSet(const QObject* object, const char* name)
{
    if (!object || !name)
    {
        return false;
    }

    const QVariant value = object->property(name);
    if (!value.isValid())
    {
        return false;
    }

    if (value.typeId() == QMetaType::Bool)
    {
        return value.toBool();
    }

    return true;
}

}   // namespace pdf

#include "moc_pdfwidgetstyleimpl.cpp"
