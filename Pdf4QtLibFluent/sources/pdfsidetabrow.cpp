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

#include "pdfsidetabrow.h"
#include "pdfthemeiconengine.h"
#include "pdfwidgetstyleproperties.h"

#include <QAccessibleWidget>
#include <QButtonGroup>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QToolButton>

namespace pdf
{

#if QT_CONFIG(accessibility)
/// What a screen reader is told about the row and its tabs: the row is a page tab list, each tab a
/// page tab (not a toggle button), selected when it is the selected tab of the row
class PDFSideTabRowAccessible : public QAccessibleWidget
{
public:
    explicit PDFSideTabRowAccessible(QWidget* widget, QAccessible::Role role) :
        QAccessibleWidget(widget, role)
    {

    }

    virtual QAccessible::State state() const override
    {
        QAccessible::State state = QAccessibleWidget::state();
        if (role() == QAccessible::PageTab)
        {
            const QAbstractButton* button = qobject_cast<const QAbstractButton*>(widget());
            state.selectable = true;
            state.selected = button && button->isChecked();
            state.checkable = false;
            state.checked = false;
        }
        return state;
    }

    virtual QStringList actionNames() const override
    {
        if (role() == QAccessible::PageTab && widget()->isEnabled())
        {
            return QStringList({ pressAction() });
        }
        return QAccessibleWidget::actionNames();
    }

    virtual void doAction(const QString& actionName) override
    {
        QAbstractButton* button = qobject_cast<QAbstractButton*>(widget());
        if (role() == QAccessible::PageTab && actionName == pressAction() && button && button->isEnabled())
        {
            // As a click: a slot of tabChosen may delete the row - the last call
            button->click();
            return;
        }
        QAccessibleWidget::doAction(actionName);
    }

    static QAccessibleInterface* create(const QString& className, QObject* object)
    {
        if (className == QLatin1String(PDFSideTabRow::staticMetaObject.className()))
        {
            PDFSideTabRow* row = qobject_cast<PDFSideTabRow*>(object);
            return row ? new PDFSideTabRowAccessible(row, QAccessible::PageTabList) : nullptr;
        }

        // A tab is a tool button of the row
        if (className == QLatin1String(QToolButton::staticMetaObject.className()))
        {
            QToolButton* button = qobject_cast<QToolButton*>(object);
            return button && qobject_cast<PDFSideTabRow*>(button->parentWidget()) ? new PDFSideTabRowAccessible(button, QAccessible::PageTab) : nullptr;
        }
        return nullptr;
    }

    /// Installs the factory once (the first row); removed when the library is unloaded while the
    /// application still runs, the registry of Qt is not touched after the application object
    static void ensureFactory()
    {
        static const PDFSideTabRowAccessibleRegistration registration;
    }

private:
    class PDFSideTabRowAccessibleRegistration
    {
    public:
        PDFSideTabRowAccessibleRegistration()
        {
            QAccessible::installFactory(&PDFSideTabRowAccessible::create);
        }

        ~PDFSideTabRowAccessibleRegistration()
        {
            if (QCoreApplication::instance())
            {
                QAccessible::removeFactory(&PDFSideTabRowAccessible::create);
            }
        }
    };
};
#endif

PDFSideTabRow::PDFSideTabRow(QWidget* parent) :
    BaseClass(parent)
{
#if QT_CONFIG(accessibility)
    PDFSideTabRowAccessible::ensureFactory();
#endif

    m_layout = new QHBoxLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(GAP);
    m_layout->addStretch(1);

    m_group = new QButtonGroup(this);
    m_group->setExclusive(true);
    connect(m_group, &QButtonGroup::idClicked, this, &PDFSideTabRow::onButtonClicked);

    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
}

PDFSideTabRow::~PDFSideTabRow()
{

}

int PDFSideTabRow::addTab(const QString& iconName, const QString& label)
{
    const int index = getTabCount();

    QToolButton* button = new QToolButton(this);
    PDFWidgetStyleProperties::set(button, PDFWidgetStyleProperties::SIDEBAR_TAB);
    PDFWidgetStyleProperties::set(button, PDFWidgetStyleProperties::SIDEBAR_TAB_LABEL);
    button->setCheckable(true);
    button->setAutoRaise(true);
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    button->setIcon(PDFThemeIcons::getIcon(iconName));
    button->setIconSize(QSize(18, 18));
    button->setText(label);
    button->setAccessibleName(label);
    button->setFocusPolicy(Qt::NoFocus);

    // The keys of the row are read from its own tabs (children of the row)
    button->installEventFilter(this);

    // A new child is the last widget of the focus chain of its window: the tab is moved behind the
    // previous tab (the first one behind the row), so that Tab enters the row where the row stands
    // among the widgets of its window and leaves it to the widget after it. QWidget::setTabOrder
    // ignores a widget that takes no focus: both have a focus policy during the call.
    QWidget* previous = index > 0 ? static_cast<QWidget*>(getTabButton(index - 1)) : static_cast<QWidget*>(this);
    const Qt::FocusPolicy previousPolicy = previous->focusPolicy();
    previous->setFocusPolicy(Qt::TabFocus);
    button->setFocusPolicy(Qt::TabFocus);
    QWidget::setTabOrder(previous, button);
    previous->setFocusPolicy(previousPolicy);
    button->setFocusPolicy(Qt::NoFocus);

    m_group->addButton(button, index);
    m_layout->insertWidget(index, button);
    m_buttons.push_back(button);

    if (m_currentIndex < 0)
    {
        select(index);
    }
    return index;
}

bool PDFSideTabRow::setCurrentIndex(int index)
{
    if (!isTabEnabled(index))
    {
        return false;
    }

    select(index);
    return true;
}

void PDFSideTabRow::setTabEnabled(int index, bool isEnabled, const QString& reason)
{
    QAbstractButton* button = getTabButton(index);
    if (!button)
    {
        return;
    }

    if (isEnabled)
    {
        button->setEnabled(true);
        button->setToolTip(QString());
        button->setAccessibleDescription(QString());
        if (m_currentIndex < 0)
        {
            select(index);
        }
        return;
    }

    // A disabled tab says why, to the pointer and to a screen reader
    button->setToolTip(reason);
    button->setAccessibleDescription(reason.isEmpty() ? tr("Unavailable") : tr("Unavailable. %1").arg(reason));

    if (m_currentIndex == index)
    {
        // The selection - and the keyboard focus, when the tab had it - goes to the nearest enabled
        // tab (the left ones first) BEFORE the tab is disabled: a disabled widget would give the
        // focus to the next widget of the window, out of the row
        int next = findEnabled(index, -1);
        if (next < 0)
        {
            next = findEnabled(index, 1);
        }
        const bool hadFocus = button->hasFocus();
        select(next);
        QAbstractButton* nextButton = getTabButton(next);
        if (hadFocus && nextButton)
        {
            nextButton->setFocus(Qt::OtherFocusReason);
        }
    }
    button->setEnabled(false);
}

bool PDFSideTabRow::isTabEnabled(int index) const
{
    const QAbstractButton* button = getTabButton(index);
    return button && button->isEnabled();
}

void PDFSideTabRow::setTabLabel(int index, const QString& label)
{
    if (QAbstractButton* button = getTabButton(index))
    {
        button->setText(label);
        button->setAccessibleName(label);
        updateGeometry();
    }
}

QString PDFSideTabRow::getTabLabel(int index) const
{
    const QAbstractButton* button = getTabButton(index);
    return button ? button->text() : QString();
}

QAbstractButton* PDFSideTabRow::getTabButton(int index) const
{
    return index >= 0 && index < getTabCount() ? m_buttons[size_t(index)].data() : nullptr;
}

bool PDFSideTabRow::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::KeyPress && watched != this)
    {
        // The last call: a slot of tabChosen may delete the row
        if (handleKey(static_cast<QKeyEvent*>(event)->key()))
        {
            return true;
        }
    }

    return BaseClass::eventFilter(watched, event);
}

void PDFSideTabRow::onButtonClicked(int index)
{
    if (index == m_currentIndex || !isTabEnabled(index))
    {
        return;
    }

    select(index);
    Q_EMIT tabChosen(index);
}

void PDFSideTabRow::select(int index)
{
    m_currentIndex = getTabButton(index) ? index : -1;

    // The group is exclusive: without a selected tab every tab is unchecked by hand
    m_group->setExclusive(m_currentIndex >= 0);
    for (int i = 0; i < getTabCount(); ++i)
    {
        if (QAbstractButton* button = getTabButton(i))
        {
            button->setChecked(i == m_currentIndex);

            // One tab stop: the selected tab
            button->setFocusPolicy(i == m_currentIndex ? Qt::TabFocus : Qt::NoFocus);
        }
    }
}

int PDFSideTabRow::findEnabled(int index, int direction) const
{
    // Bounded by the tabs of the row
    for (int i = index + direction; i >= 0 && i < getTabCount(); i += direction)
    {
        if (isTabEnabled(i))
        {
            return i;
        }
    }
    return -1;
}

bool PDFSideTabRow::handleKey(int key)
{
    const bool isRightToLeft = layoutDirection() == Qt::RightToLeft;

    int target = -1;
    switch (key)
    {
        case Qt::Key_Left:
            target = findEnabled(m_currentIndex, isRightToLeft ? 1 : -1);
            break;

        case Qt::Key_Right:
            target = findEnabled(m_currentIndex, isRightToLeft ? -1 : 1);
            break;

        case Qt::Key_Home:
            target = findEnabled(-1, 1);
            break;

        case Qt::Key_End:
            target = findEnabled(getTabCount(), -1);
            break;

        default:
            return false;
    }

    // The key belongs to the row even at its end (it never leaves the row)
    if (target < 0 || target == m_currentIndex)
    {
        return true;
    }

    select(target);
    if (QAbstractButton* button = getTabButton(target))
    {
        button->setFocus(Qt::TabFocusReason);
    }
    Q_EMIT tabChosen(target);
    return true;
}

}   // namespace pdf

#include "moc_pdfsidetabrow.cpp"
