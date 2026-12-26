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

#include "pdfmessagebox.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfstylepainter.h"
#include "pdfwidgetstyleimpl.h"
#include "pdfwidgetstyleproperties.h"

#include <QAbstractButton>
#include <QAccessible>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QFrame>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QShowEvent>
#include <QVBoxLayout>

namespace pdf
{

/// Badge of a message box: circle of 36 px with an icon
class PDFMessageBoxBadge : public QWidget
{
public:
    explicit PDFMessageBoxBadge(PDFThemeIcons::Badge badge, QWidget* parent) :
        QWidget(parent),
        m_badge(badge)
    {
        setFixedSize(36, 36);
    }

    const QString& getIconName() const { return m_iconName; }

    PDFThemeIcons::Badge getBadge() const { return m_badge; }

    void setBadge(PDFThemeIcons::Badge badge)
    {
        if (m_badge != badge)
        {
            m_badge = badge;
            update();
        }
    }

    void setIconName(const QString& iconName)
    {
        if (m_iconName != iconName)
        {
            m_iconName = iconName;
            update();
        }
    }

protected:
    virtual void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);

        QPainter painter(this);
        PDFThemeIcons::paintBadge(&painter, QRectF(rect()), m_badge, m_iconName);
    }

private:
    PDFThemeIcons::Badge m_badge;
    QString m_iconName;
};

/// Scrim (bg/scrim) covering the parent widget of a message box, while the
/// message box is shown
class PDFMessageBoxScrim : public QWidget
{
public:
    explicit PDFMessageBoxScrim(QWidget* host) :
        QWidget(host),
        m_host(host)
    {
        setAttribute(Qt::WA_NoSystemBackground, true);
        setGeometry(host->rect());

        // The host is not a part of the scrim: a retired scrim filters nothing
        PDFDeferredDeletion::installEventFilter(host, this);
    }

    virtual ~PDFMessageBoxScrim() override
    {
        // The filter is removed from the host (also from a host, which is
        // deleting its children: its QObject part is still whole)
        if (m_host)
        {
            m_host->removeEventFilter(this);
        }
    }

    virtual bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (watched == m_host && m_host == parentWidget() && event->type() == QEvent::Resize)
        {
            setGeometry(m_host->rect());
        }

        return QWidget::eventFilter(watched, event);
    }

protected:
    virtual void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);

        QPainter painter(this);
        PDFStylePainter::fillRect(&painter, QRectF(rect()), PDFThemeColors::BgScrim);
    }

private:
    QPointer<QWidget> m_host;
};

PDFMessageBox::PDFMessageBox(PDFThemeIcons::Badge badge, const QString& title, const QString& text, QDialogButtonBox::StandardButtons buttons, QWidget* parent) :
    QDialog(parent),
    m_mainLayout(new QVBoxLayout(this)),
    m_titleLabel(new PDFLabel(title, PDFThemeFonts::Role::DialogTitle, PDFThemeColors::TextPrimary, this)),
    m_textLabel(new PDFLabel(text, PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, this)),
    m_detailsLabel(nullptr),
    m_detailsEdit(nullptr),
    m_detailsFrame(new QFrame(this)),
    m_checkBox(new QCheckBox(this)),
    m_buttonBox(new QDialogButtonBox(buttons, this))
{
    setWindowTitle(QApplication::applicationDisplayName().isEmpty() ? title : QApplication::applicationDisplayName());
    setAccessibleName(title);
    setAccessibleDescription(text);
    setModal(true);

    // The card has no title bar of the system, its shadow is drawn into the
    // transparent margins of the window
    setWindowFlag(Qt::FramelessWindowHint, true);
    setWindowFlag(Qt::NoDropShadowWindowHint, true);
    setAttribute(Qt::WA_TranslucentBackground, PDFWidgetStyleImpl::isTranslucencyAvailable());

    // Paddings 22 / 20 inside of the border of 1 px, sections 14 px apart
    QVBoxLayout* mainLayout = m_mainLayout;
    mainLayout->setSpacing(14);
    updateMargins();

    QHBoxLayout* headLayout = new QHBoxLayout();
    headLayout->setContentsMargins(0, 0, 0, 0);
    headLayout->setSpacing(12);
    m_headLayout = headLayout;
    PDFMessageBoxBadge* badgeWidget = new PDFMessageBoxBadge(badge, this);
    badgeWidget->setAccessibleName(getBadgeName(badge));
    headLayout->addWidget(badgeWidget, 0, Qt::AlignVCenter);
    m_badgeWidget = badgeWidget;

    QVBoxLayout* textLayout = new QVBoxLayout();
    textLayout->setContentsMargins(0, 0, 0, 0);
    textLayout->setSpacing(2);
    // The title and the text are plain texts as the details: a name of a file or of
    // a folder ("<b>Reports</b>") given by an application is never a rich text
    m_titleLabel->setTextFormat(Qt::PlainText);
    m_textLabel->setTextFormat(Qt::PlainText);

    // The text has the lines of the design (Regular 12 in lines of 16 px)
    m_textLabel->setLineHeight(TEXT_LINE_HEIGHT);
    m_textLabel->setWordWrap(true);
    m_textLabel->setMinimumWidth(TEXT_MINIMUM_WIDTH);
    m_textLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_textLabel->setVisible(!text.isEmpty());

    // A label with a selectable text takes the focus by a click and it becomes
    // the first widget of the dialog, the first focus belongs to the buttons
    m_textLabel->setFocusPolicy(Qt::NoFocus);
    textLayout->addWidget(m_titleLabel);
    textLayout->addWidget(m_textLabel);
    headLayout->addLayout(textLayout, 1);
    mainLayout->addLayout(headLayout);

    // Details in a note box
    m_detailsFrame->setProperty(PDFWidgetStyleProperties::NOTE, true);
    QVBoxLayout* detailsLayout = new QVBoxLayout(m_detailsFrame);
    detailsLayout->setContentsMargins(12, 8, 12, 8);
    m_detailsLabel = new PDFLabel(QString(), PDFThemeFonts::Role::CaptionRegular, PDFThemeColors::TextMuted, m_detailsFrame);
    m_detailsLabel->setWordWrap(true);

    // The details are a plain text as the long details of the editor (QMessageBox
    // as well): paths and names of files are never interpreted as rich text;
    // they have the lines of the design (Regular 11 in lines of 15 px)
    m_detailsLabel->setTextFormat(Qt::PlainText);
    m_detailsLabel->setLineHeight(DETAILS_LINE_HEIGHT);
    m_detailsLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_detailsLabel->setFocusPolicy(Qt::NoFocus);
    detailsLayout->addWidget(m_detailsLabel);

    // Long details are scrolled
    m_detailsEdit = new PDFPlainTextEdit(m_detailsFrame);
    m_detailsEdit->setReadOnly(true);
    m_detailsEdit->setFrameShape(QFrame::NoFrame);
    m_detailsEdit->setFont(PDFThemeFonts::getFont(PDFThemeFonts::Role::CaptionRegular));
    m_detailsEdit->document()->setDocumentMargin(0.0);
    m_detailsEdit->setFixedHeight(DETAILS_HEIGHT);
    m_detailsEdit->setVisible(false);
    PDFThemeWidgetHelper::bindTextPalette(m_detailsEdit, PDFThemeColors::TextMuted);
    detailsLayout->addWidget(m_detailsEdit);
    m_detailsFrame->setVisible(false);
    mainLayout->addWidget(m_detailsFrame);

    QHBoxLayout* actionsLayout = new QHBoxLayout();
    actionsLayout->setContentsMargins(0, 0, 0, 0);
    actionsLayout->setSpacing(8);
    // A fixed object name: a test or a client of UI Automation finds the check box of any message box by it
    m_checkBox->setObjectName(QStringLiteral("messageBoxCheckBox"));
    m_checkBox->setVisible(false);
    actionsLayout->addWidget(m_checkBox);
    actionsLayout->addStretch(1);
    actionsLayout->addWidget(m_buttonBox);
    mainLayout->addLayout(actionsLayout);
    m_actionsLayout = actionsLayout;

    mainLayout->setSizeConstraint(QLayout::SetFixedSize);

    connect(m_buttonBox, &QDialogButtonBox::clicked, this, &PDFMessageBox::onButtonClicked);
}

PDFMessageBox::~PDFMessageBox()
{
    hideScrim();
}

QMargins PDFMessageBox::getShadowMargins() const
{
    if (!isWindow() || !testAttribute(Qt::WA_TranslucentBackground))
    {
        return QMargins();
    }

    return PDFWidgetStyleImpl::getShadowMargins(PDFWidgetStyleImpl::PopupKind::Popover);
}

void PDFMessageBox::updateMargins()
{
    if (!m_mainLayout)
    {
        // The application has deleted the layout
        return;
    }

    m_mainLayout->setContentsMargins(QMargins(PADDING_H + BORDER, PADDING_V + BORDER, PADDING_H + BORDER, PADDING_V + BORDER) + getShadowMargins());
}

void PDFMessageBox::updateSizeConstraint()
{
    if (!m_mainLayout)
    {
        return;
    }

    // A card of a fixed width has the height of its content at that width (the
    // texts wrap), a card without it the size of its content
    m_mainLayout->setSizeConstraint(m_cardWidth > 0 ? QLayout::SetDefaultConstraint : QLayout::SetFixedSize);
    if (m_cardWidth > 0)
    {
        const QMargins shadow = getShadowMargins();
        setFixedWidth(m_cardWidth + shadow.left() + shadow.right());
    }
}

void PDFMessageBox::setCardWidth(int width)
{
    width = qMax(0, width);
    if (m_cardWidth == width)
    {
        return;
    }

    m_cardWidth = width;
    if (m_cardWidth == 0)
    {
        // The card follows its content again
        setMinimumWidth(0);
        setMaximumWidth(QWIDGETSIZE_MAX);
    }
    updateSizeConstraint();
    updateGeometry();
}

int PDFMessageBox::getContentWidth() const
{
    return m_cardWidth > 0 ? qMax(0, m_cardWidth - 2 * (PADDING_H + BORDER)) : 0;
}

void PDFMessageBox::adjustCardSize()
{
    if (m_cardWidth <= 0)
    {
        adjustSize();
        return;
    }

    // The shadow may leave the screen, the card may not (as in moveOverParent)
    QSize size = sizeHint();
    const QWidget* host = getScrimTarget();
    if (const QScreen* hostScreen = host ? host->screen() : screen())
    {
        const QMargins shadow = getShadowMargins();
        size.setHeight(qMin(size.height(), hostScreen->availableGeometry().height() + shadow.top() + shadow.bottom()));
    }
    resize(size);
}

QSize PDFMessageBox::sizeHint() const
{
    if (m_cardWidth <= 0)
    {
        return QDialog::sizeHint();
    }

    // QWidget::adjustSize of a window asks the height for the width of the size hint
    const QMargins shadow = getShadowMargins();
    const int width = m_cardWidth + shadow.left() + shadow.right();
    int height = QDialog::sizeHint().height();
    if (m_mainLayout && m_mainLayout->hasHeightForWidth())
    {
        height = m_mainLayout->totalHeightForWidth(width);
    }
    return QSize(width, height);
}

bool PDFMessageBox::isBadgeVisible() const
{
    return m_badgeWidget && !m_badgeWidget->isHidden();
}

void PDFMessageBox::setBadgeVisible(bool isVisible)
{
    if (m_badgeWidget)
    {
        m_badgeWidget->setVisible(isVisible);
    }
}

void PDFMessageBox::setBadgeAlignment(Qt::Alignment alignment)
{
    if (m_headLayout && m_badgeWidget)
    {
        m_headLayout->setAlignment(m_badgeWidget, alignment & Qt::AlignVertical_Mask);
    }
}

QString PDFMessageBox::getBadgeIconName() const
{
    const PDFMessageBoxBadge* badge = dynamic_cast<const PDFMessageBoxBadge*>(m_badgeWidget.data());
    return badge ? badge->getIconName() : QString();
}

void PDFMessageBox::setTitle(const QString& title)
{
    if (m_titleLabel)
    {
        m_titleLabel->setText(title);
    }
    setAccessibleName(title);
}

void PDFMessageBox::setText(const QString& text)
{
    if (m_textLabel)
    {
        m_textLabel->setText(text);

        // An own head stays the only head: the text is its accessible description
        m_textLabel->setVisible(!text.isEmpty() && !m_hasOwnHead);
    }
    setAccessibleDescription(text);
}

void PDFMessageBox::setBadgeIconName(const QString& iconName)
{
    if (PDFMessageBoxBadge* badge = dynamic_cast<PDFMessageBoxBadge*>(m_badgeWidget.data()))
    {
        badge->setIconName(iconName);
    }
}

PDFThemeIcons::Badge PDFMessageBox::getBadge() const
{
    const PDFMessageBoxBadge* badge = dynamic_cast<const PDFMessageBoxBadge*>(m_badgeWidget.data());
    return badge ? badge->getBadge() : PDFThemeIcons::Badge::Information;
}

void PDFMessageBox::setBadge(PDFThemeIcons::Badge badge)
{
    // The colors of the kind come from the theme (PDFThemeIcons::paintBadge), its name is the
    // accessible name of the badge
    if (PDFMessageBoxBadge* badgeWidget = dynamic_cast<PDFMessageBoxBadge*>(m_badgeWidget.data()))
    {
        badgeWidget->setBadge(badge);
        badgeWidget->setAccessibleName(getBadgeName(badge));
    }
}

void PDFMessageBox::addContent(QWidget* widget)
{
    if (!widget || !m_mainLayout)
    {
        return;
    }

    // Before the row of the buttons (the last item of the layout, unless the
    // application has removed it)
    m_hasOwnContent = true;
    widget->setParent(this);
    const int actionsIndex = m_actionsLayout ? m_mainLayout->indexOf(m_actionsLayout.data()) : -1;
    m_mainLayout->insertWidget(actionsIndex >= 0 ? actionsIndex : m_mainLayout->count(), widget);
}

QPushButton* PDFMessageBox::addActionButton(const QString& text, ActionPosition position, bool isPrimary)
{
    if (!m_actionsLayout)
    {
        return nullptr;
    }

    QPushButton* button = new QPushButton(text, this);
    button->setAutoDefault(false);
    if (isPrimary)
    {
        PDFWidgetStyleProperties::set(button, PDFWidgetStyleProperties::PRIMARY);
        button->setDefault(!m_isNoDefaultButton);
    }
    if (m_inputDelay > 0)
    {
        button->installEventFilter(this);
    }

    // The own row replaces the buttons of the platform
    if (m_buttonBox && m_buttonBox->buttons().isEmpty())
    {
        m_buttonBox->hide();
    }

    if (position == ActionPosition::Leading)
    {
        // Leading buttons come before the stretch (after the check box and the
        // leading buttons added before)
        int stretchIndex = m_actionsLayout->count();
        for (int i = 0; i < m_actionsLayout->count(); ++i)
        {
            if (m_actionsLayout->itemAt(i)->spacerItem())
            {
                stretchIndex = i;
                break;
            }
        }
        m_actionsLayout->insertWidget(stretchIndex, button);
    }
    else
    {
        m_actionsLayout->addWidget(button);
    }

    m_actionButtons.append(button);
    return button;
}

void PDFMessageBox::addActionWidget(QWidget* widget, ActionPosition position)
{
    if (!widget || !m_actionsLayout)
    {
        return;
    }

    widget->setParent(this);
    if (position == ActionPosition::Trailing)
    {
        m_actionsLayout->addWidget(widget);
        return;
    }

    // Before the stretch (after the check box, the leading buttons and the
    // widgets added before)
    int stretchIndex = m_actionsLayout->count();
    for (int i = 0; i < m_actionsLayout->count(); ++i)
    {
        if (m_actionsLayout->itemAt(i)->spacerItem())
        {
            stretchIndex = i;
            break;
        }
    }
    m_actionsLayout->insertWidget(stretchIndex, widget);
}

void PDFMessageBox::setHeadWidget(QWidget* widget)
{
    // An own head deleted by the application leaves the null pointer: null still
    // gives the head of the message box back
    const bool hasOwnHead = widget != nullptr;
    if ((m_headWidget.data() == widget && m_hasOwnHead == hasOwnHead) || !m_headLayout)
    {
        return;
    }

    if (QWidget* oldWidget = m_headWidget.data())
    {
        // The old head (a widget of the application) becomes inert at once and is deleted later.
        // The retire stays synchronous (RA-L7), also when the application replaces the head from
        // a slot of a signal of the old head: the rest of that emission does not reach its later
        // receivers then (step 6 of retire cuts the outgoing signals of the old head). No library
        // receiver depends on it, and the caller may rely on an old head that is inert as soon as
        // the call returns (deferredDeletionMessageBox checks it); retireLater would keep the
        // later receivers but change that, which needs the owner's approval.
        m_headLayout->removeWidget(oldWidget);
        oldWidget->hide();
        PDFDeferredDeletion::retire(oldWidget);
    }

    if (hasOwnHead && !m_hasOwnHead)
    {
        // The badge comes back as it was (a dialog of the design has none)
        m_isBadgeVisibleBeforeHead = m_badgeWidget && !m_badgeWidget->isHidden();
    }

    m_headWidget = widget;
    if (m_titleLabel)
    {
        m_titleLabel->setVisible(!hasOwnHead);
    }
    if (m_textLabel)
    {
        m_textLabel->setVisible(!hasOwnHead && !m_textLabel->text().isEmpty());

        // The text label must not keep the card at its minimal width with an own head
        m_textLabel->setMinimumWidth(hasOwnHead ? 0 : TEXT_MINIMUM_WIDTH);
    }
    if (m_badgeWidget)
    {
        m_badgeWidget->setVisible(hasOwnHead ? false : m_isBadgeVisibleBeforeHead);
    }
    m_hasOwnHead = hasOwnHead;

    // The column of the hidden title and text keeps no share of the width: the
    // stretch of an empty item still counts in the box layout, the own head would
    // get only the trailing half of the row
    for (int i = 0; i < m_headLayout->count(); ++i)
    {
        QLayoutItem* item = m_headLayout->itemAt(i);
        if (item && item->layout())
        {
            m_headLayout->setStretch(i, hasOwnHead ? 0 : 1);
        }
    }

    if (widget)
    {
        widget->setParent(this);
        m_headLayout->addWidget(widget, 1);
        widget->show();
    }
}

void PDFMessageBox::setNoDefaultButton(bool isNoDefaultButton)
{
    if (m_isNoDefaultButton == isNoDefaultButton)
    {
        return;
    }

    m_isNoDefaultButton = isNoDefaultButton;
    if (m_isNoDefaultButton)
    {
        clearDefaultButtons();
    }
}

void PDFMessageBox::clearDefaultButtons()
{
    for (QPushButton* button : findChildren<QPushButton*>())
    {
        button->setDefault(false);
        button->setAutoDefault(false);
    }

    // No button has the first focus (no focus ring): the card itself takes it,
    // so Escape still reaches the message box
    QWidget* focus = focusWidget();
    if (!focus || focus == this || qobject_cast<QAbstractButton*>(focus))
    {
        setFocus(Qt::OtherFocusReason);
    }
}

void PDFMessageBox::setInputDelay(int delay)
{
    m_inputDelay = qBound(0, delay, 60000);
    if (m_inputDelay > 0)
    {
        watchButtonsInput();
    }
}

bool PDFMessageBox::isInputBlocked() const
{
    return m_inputDelay > 0 && (!m_shownTimer.isValid() || m_shownTimer.elapsed() < m_inputDelay);
}

void PDFMessageBox::watchButtonsInput()
{
    // Installed again for each button (a filter installed twice acts once)
    for (QAbstractButton* button : findChildren<QAbstractButton*>())
    {
        button->installEventFilter(this);
    }
}

bool PDFMessageBox::eventFilter(QObject* watched, QEvent* event)
{
    if (m_inputDelay > 0 && isInputBlocked() && qobject_cast<QAbstractButton*>(watched))
    {
        switch (event->type())
        {
            case QEvent::MouseButtonPress:
            case QEvent::MouseButtonRelease:
            case QEvent::MouseButtonDblClick:
            case QEvent::KeyPress:
            case QEvent::KeyRelease:
            case QEvent::Shortcut:
            case QEvent::ShortcutOverride:
                // The input of the delay is dropped (a release after it ends does
                // not click: the button has not been pressed)
                if (event->type() == QEvent::KeyPress)
                {
                    // Escape still rejects the message box
                    const QKeyEvent* keyEvent = static_cast<const QKeyEvent*>(event);
                    if (keyEvent->key() == Qt::Key_Escape)
                    {
                        return QDialog::eventFilter(watched, event);
                    }
                }
                event->accept();
                return true;

            default:
                break;
        }
    }

    return QDialog::eventFilter(watched, event);
}

QList<QPushButton*> PDFMessageBox::getActionButtons() const
{
    // In the order of the row (leading buttons first)
    QList<QPushButton*> buttons;
    if (m_actionsLayout)
    {
        for (int i = 0; i < m_actionsLayout->count(); ++i)
        {
            QPushButton* button = qobject_cast<QPushButton*>(m_actionsLayout->itemAt(i)->widget());
            if (button && m_actionButtons.contains(button))
            {
                buttons.append(button);
            }
        }
    }
    return buttons;
}

void PDFMessageBox::setVisible(bool visible)
{
    if (visible && isWindow() && !isVisible())
    {
        // The window is placed before it is shown, so it does not jump
        updateMargins();
        updateSizeConstraint();
        ensurePolished();
        adjustCardSize();
        moveOverParent();
        showScrim();
    }

    QDialog::setVisible(visible);

    if (!visible)
    {
        hideScrim();
    }
}

QWidget* PDFMessageBox::getScrimTarget() const
{
    return m_scrimTarget ? m_scrimTarget.data() : parentWidget();
}

void PDFMessageBox::setScrimTarget(QWidget* target)
{
    if (m_scrimTarget.data() == target)
    {
        return;
    }

    m_scrimTarget = target;
    if (isWindow() && isVisible())
    {
        // The scrim moves to the new target, the card follows it
        hideScrim();
        moveOverParent();
        showScrim();
    }
}

void PDFMessageBox::moveOverParent()
{
    QWidget* host = getScrimTarget();
    if (!host)
    {
        return;
    }

    // The card (not the window with the shadow) is centered over the target
    const QRect hostRect(host->mapToGlobal(QPoint(0, 0)), host->size());
    const QRect card = rect().marginsRemoved(getShadowMargins());
    QRect cardRect(QPoint(0, 0), card.size());
    cardRect.moveCenter(hostRect.center());

    if (const QScreen* screen = host->screen())
    {
        // The card stays on the screen, the shadow may leave it
        const QRect available = screen->availableGeometry();
        cardRect.moveLeft(qBound(available.left(), cardRect.left(), qMax(available.left(), available.right() - cardRect.width() + 1)));
        cardRect.moveTop(qBound(available.top(), cardRect.top(), qMax(available.top(), available.bottom() - cardRect.height() + 1)));
    }

    move(cardRect.topLeft() - card.topLeft());
}

void PDFMessageBox::showScrim()
{
    QWidget* host = getScrimTarget();
    if (!host || m_scrim || !host->isVisible())
    {
        return;
    }

    // The scrim is a child of the target, but it belongs to the message box: a retired message
    // box retires it too
    m_scrim = new PDFMessageBoxScrim(host);
    PDFDeferredDeletion::setOwner(m_scrim, this);
    m_scrim->raise();
    m_scrim->show();
}

void PDFMessageBox::hideScrim()
{
    if (QWidget* scrim = m_scrim.data())
    {
        // The scrim is hidden at once and deleted later: the message box can be
        // hidden (or deleted) while an event is sent to the children of the
        // target (QWidget::event sends QEvent::LanguageChange to a copy of the list
        // of its children), so a scrim deleted now would be used after its
        // deletion. A target deleted before the event loop runs deletes the scrim
        // with its other children. The scrim stops following its target at once.
        m_scrim = nullptr;
        if (QWidget* host = scrim->parentWidget())
        {
            host->removeEventFilter(scrim);
        }
        scrim->hide();
        PDFDeferredDeletion::retire(scrim);
    }
}

void PDFMessageBox::hideEvent(QHideEvent* event)
{
    QDialog::hideEvent(event);

    if (!event->spontaneous())
    {
        hideScrim();
    }
}

void PDFMessageBox::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    const QMargins margins = getShadowMargins();
    const QRectF card = QRectF(rect()).marginsRemoved(QMarginsF(margins));

    if (margins.isNull() && isWindow())
    {
        // Opaque window: the card fills the window, corners can not be rounded
        PDFStylePainter::fillRect(&painter, card, PDFThemeColors::BgSurface);
        PDFStylePainter::strokeInside(&painter, card, PDFStylePainter::Radii(0.0), PDFThemeColors::BorderDefault, 1.0);
        return;
    }

    if (!margins.isNull())
    {
        PDFStylePainter::shadow(&painter, card, PDFStylePainter::Radii(CARD_RADIUS), QPointF(0.0, 8.0), 24.0, PDFStylePainter::color(PDFThemeColors::EffectShadow));
    }

    PDFStylePainter::fill(&painter, card, PDFStylePainter::Radii(CARD_RADIUS), PDFThemeColors::BgSurface);
    PDFStylePainter::strokeInside(&painter, card, PDFStylePainter::Radii(CARD_RADIUS), PDFThemeColors::BorderDefault, 1.0);
}

void PDFMessageBox::setDetailedText(const QString& text)
{
    // Long details (a trace of an error) are scrolled, so the message box fits the screen
    const bool isLong = text.size() > DETAILS_LONG_SIZE || text.count(QLatin1Char('\n')) > DETAILS_LONG_LINES;

    m_detailedText = text;
    if (m_detailsLabel)
    {
        m_detailsLabel->setText(isLong ? QString() : text);
        m_detailsLabel->setVisible(!isLong);
    }
    if (m_detailsEdit)
    {
        m_detailsEdit->setPlainText(isLong ? text : QString());
        m_detailsEdit->setVisible(isLong);
    }
    if (m_detailsFrame)
    {
        m_detailsFrame->setVisible(!text.isEmpty());
    }
}

void PDFMessageBox::setCheckBoxText(const QString& text)
{
    if (m_checkBox)
    {
        m_checkBox->setText(text);
        m_checkBox->setVisible(!text.isEmpty());
    }
}

bool PDFMessageBox::isCheckBoxChecked() const
{
    return m_checkBox && m_checkBox->isVisibleTo(this) && m_checkBox->isChecked();
}

void PDFMessageBox::setDefaultButton(QDialogButtonBox::StandardButton button)
{
    if (QPushButton* pushButton = m_buttonBox ? m_buttonBox->button(button) : nullptr)
    {
        pushButton->setDefault(true);
        pushButton->setFocus();
    }
}

void PDFMessageBox::setEscapeButton(QDialogButtonBox::StandardButton button)
{
    m_escapeButton = m_buttonBox ? m_buttonBox->button(button) : nullptr;
}

QAbstractButton* PDFMessageBox::getClickedButton() const
{
    return m_clickedButton.data();
}

void PDFMessageBox::reject()
{
    if (!m_clickedButton)
    {
        // The Escape key or the close button of the window
        QAbstractButton* button = getEscapeButton();
        if (!button)
        {
            // Without the buttons (the application has deleted the button box or
            // all of its buttons) there is no choice, the message box must still
            // be closable
            if (!m_buttonBox || m_buttonBox->buttons().isEmpty())
            {
                QDialog::reject();
            }
            return;
        }

        m_clickedButton = button;
        m_clickedStandardButton = m_buttonBox ? m_buttonBox->standardButton(button) : QDialogButtonBox::NoButton;
    }

    QDialog::reject();
}

void PDFMessageBox::showEvent(QShowEvent* event)
{
    if (!event->spontaneous())
    {
        // A message box shown inside of another widget has no shadow
        updateMargins();

        // Not for a window restored by the system: the focus stays, where the user has left it
        m_clickedButton = nullptr;
        m_clickedStandardButton = QDialogButtonBox::NoButton;
        m_shownTimer.start();
        if (m_inputDelay > 0)
        {
            watchButtonsInput();
        }

        if (m_isNoDefaultButton)
        {
            clearDefaultButtons();
        }
        else
        {
            ensureDefaultButton();
        }
    }

    QDialog::showEvent(event);

#if QT_CONFIG(accessibility)
    // On Windows Qt plays the sound SystemAsterisk with this event
    if (isAlert())
    {
        QAccessibleEvent alertEvent(this, QAccessible::Alert);
        QAccessible::updateAccessibility(&alertEvent);
    }
#endif
}

bool PDFMessageBox::isAlert() const
{
    if (!isBadgeVisible())
    {
        return false;
    }

    switch (getBadge())
    {
        case PDFThemeIcons::Badge::Warning:
        case PDFThemeIcons::Badge::Critical:
            return true;

        case PDFThemeIcons::Badge::Information:
        case PDFThemeIcons::Badge::Question:
            return !m_hasOwnContent;

        default:
            return false;
    }
}

void PDFMessageBox::keyPressEvent(QKeyEvent* event)
{
    if (event->matches(QKeySequence::Copy))
    {
        // The selected text is copied, or the whole message as in QMessageBox
        QString text = m_textLabel ? m_textLabel->selectedText() : QString();
        if (text.isEmpty() && m_detailsLabel)
        {
            text = m_detailsLabel->selectedText();
        }
        if (text.isEmpty())
        {
            QStringList parts;
            for (const QString& part : { m_titleLabel ? m_titleLabel->text() : QString(), m_textLabel ? m_textLabel->text() : QString(), m_detailedText })
            {
                if (!part.isEmpty())
                {
                    parts << part;
                }
            }
            text = parts.join(QStringLiteral("\n\n"));
        }

        QGuiApplication::clipboard()->setText(text);
        event->accept();
        return;
    }

    if (m_isNoDefaultButton && (event->key() == Qt::Key_Enter || event->key() == Qt::Key_Return))
    {
        // Enter does nothing without a default button
        event->accept();
        return;
    }

    QDialog::keyPressEvent(event);
}

void PDFMessageBox::ensureDefaultButton()
{
    if (!m_buttonBox || m_buttonBox->buttons().isEmpty())
    {
        // The own row of the buttons replaces the buttons of the platform
        focusDefaultActionButton();
        return;
    }

    const QList<QAbstractButton*> buttons = m_buttonBox->buttons();
    QPushButton* defaultButton = nullptr;

    for (QAbstractButton* button : buttons)
    {
        QPushButton* pushButton = qobject_cast<QPushButton*>(button);
        if (pushButton && pushButton->isDefault())
        {
            defaultButton = pushButton;
            break;
        }
    }

    if (!defaultButton)
    {
        // The first focused button would become the default one, which is the
        // first button of the layout - it can be the destructive one
        for (QDialogButtonBox::ButtonRole role : { QDialogButtonBox::AcceptRole, QDialogButtonBox::YesRole })
        {
            for (QAbstractButton* button : buttons)
            {
                QPushButton* pushButton = qobject_cast<QPushButton*>(button);
                if (!defaultButton && pushButton && m_buttonBox->buttonRole(button) == role)
                {
                    defaultButton = pushButton;
                }
            }
        }

        for (QAbstractButton* button : buttons)
        {
            QPushButton* pushButton = qobject_cast<QPushButton*>(button);
            if (!defaultButton && pushButton)
            {
                defaultButton = pushButton;
            }
        }

        if (defaultButton)
        {
            defaultButton->setDefault(true);
        }
    }

    if (defaultButton)
    {
        defaultButton->setFocus();
    }
}

void PDFMessageBox::focusDefaultActionButton()
{
    // Qt gives the first focus to the first widget of the focus chain, which is
    // the first button created - the leading one, often a destructive action
    // (Delete File, Remove, Don't Save), which Space would take. The default
    // (Primary) button gets the first focus instead; a widget of the content,
    // which has the focus (a field focused by the application) or takes the first
    // focus (the first field of a form), keeps it.
    const QList<QPushButton*> actionButtons = getActionButtons();
    QPushButton* defaultButton = nullptr;
    for (QPushButton* button : actionButtons)
    {
        if (button->isDefault() && button->isEnabled() && !button->isHidden())
        {
            defaultButton = button;
            break;
        }
    }

    QWidget* currentFocus = focusWidget();
    if (!defaultButton || (currentFocus && currentFocus != this && isAncestorOf(currentFocus)))
    {
        return;
    }

    // The first widget of the message box, which Tab reaches (bounded walk of the
    // focus chain, which is a cycle through the window)
    constexpr int MAXIMUM_STEPS = 10000;
    QWidget* firstWidget = nullptr;
    QWidget* widget = nextInFocusChain();
    for (int step = 0; widget && widget != this && step < MAXIMUM_STEPS; ++step, widget = widget->nextInFocusChain())
    {
        if ((widget->focusPolicy() & Qt::TabFocus) && widget->isEnabled() && widget->isVisibleTo(this) && isAncestorOf(widget))
        {
            firstWidget = widget;
            break;
        }
    }

    // A button of the row or of the content (a check box of a confirmation - Space
    // would toggle it) gives the first focus to the default button; a field, a
    // list or another input of the content keeps it
    if (!firstWidget || qobject_cast<QAbstractButton*>(firstWidget))
    {
        defaultButton->setFocus();
    }
}

QAbstractButton* PDFMessageBox::getEscapeButton() const
{
    if (m_escapeButton)
    {
        return m_escapeButton;
    }

    if (!m_buttonBox)
    {
        return nullptr;
    }

    const QList<QAbstractButton*> buttons = m_buttonBox->buttons();
    if (buttons.size() == 1)
    {
        return buttons.front();
    }

    // The Cancel button is the escape button also among other rejecting buttons
    if (QAbstractButton* cancelButton = m_buttonBox->button(QDialogButtonBox::Cancel))
    {
        return cancelButton;
    }

    for (QDialogButtonBox::ButtonRole role : { QDialogButtonBox::RejectRole, QDialogButtonBox::NoRole })
    {
        QAbstractButton* found = nullptr;
        int count = 0;

        for (QAbstractButton* button : buttons)
        {
            if (m_buttonBox->buttonRole(button) == role)
            {
                found = button;
                ++count;
            }
        }

        if (count == 1)
        {
            return found;
        }
    }

    return nullptr;
}

QString PDFMessageBox::getBadgeName(PDFThemeIcons::Badge badge)
{
    switch (badge)
    {
        case PDFThemeIcons::Badge::Information:
            return tr("Information");
        case PDFThemeIcons::Badge::Question:
            return tr("Question");
        case PDFThemeIcons::Badge::Warning:
            return tr("Warning");
        case PDFThemeIcons::Badge::Critical:
            return tr("Error");
        case PDFThemeIcons::Badge::Success:
            return tr("Success");
        case PDFThemeIcons::Badge::Neutral:
            return tr("Information");
    }

    return QString();
}

QAbstractButton* PDFMessageBox::addButton(const QString& text, QDialogButtonBox::ButtonRole role)
{
    return m_buttonBox ? m_buttonBox->addButton(text, role) : nullptr;
}

void PDFMessageBox::onButtonClicked(QAbstractButton* button)
{
    if (!m_buttonBox)
    {
        return;
    }

    m_clickedButton = button;
    m_clickedStandardButton = m_buttonBox->standardButton(button);

    switch (m_buttonBox->buttonRole(button))
    {
        case QDialogButtonBox::RejectRole:
        case QDialogButtonBox::NoRole:
        case QDialogButtonBox::DestructiveRole:
            reject();
            break;

        default:
            // Each button closes the message box, as in QMessageBox
            accept();
            break;
    }
}

}   // namespace pdf

#include "moc_pdfmessagebox.cpp"
