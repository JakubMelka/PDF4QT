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

#include "pdfpagecontenteditorwidget.h"
#include "pdfpagecontenteditorstylesettings.h"
#include "ui_pdfpagecontenteditorwidget.h"
#include "pdfwidgetutils.h"
#include "pdfpagecontentelements.h"
#include "pdfutils.h"

#include <QAction>
#include <QToolButton>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QEvent>

namespace pdf
{

PDFPageContentEditorWidget::PDFPageContentEditorWidget(QWidget* parent) :
    QDockWidget(parent),
    ui(new Ui::PDFPageContentEditorWidget),
    m_toolBoxColumnCount(6),
    m_geometryColumnCount(0),
    m_quickToolsWidget(nullptr),
    m_quickButtonsLayout(nullptr),
    m_markSizeWidget(nullptr),
    m_markSizeSpinBox(nullptr),
    m_scene(nullptr),
    m_selectionChangeEnabled(true),
    m_updatesEnabled(true)
{
    ui->setupUi(this);

    m_toolButtonIconSize = PDFWidgetUtils::scaleDPI(this, QSize(32, 32));

    for (QToolButton* button : findChildren<QToolButton*>())
    {
        button->setIconSize(m_toolButtonIconSize);
    }

    m_settingsWidget = new PDFPageContentEditorStyleSettings(this);
    ui->appearanceLayout->addWidget(m_settingsWidget);

    // Appearance (pen, brush, font) is used right after a tool is chosen, so it
    // follows the tools and is not hidden at the bottom of the scroll area.
    ui->verticalLayout->removeWidget(ui->appearanceGroupBox);
    ui->verticalLayout->insertWidget(1, ui->appearanceGroupBox);

    // Row of the most used tools (text, marks) is outside of the scroll area, so it
    // is always visible at the top of the toolbox. It is shown, when a tool is added.
    m_quickToolsWidget = new QWidget(ui->dockWidgetContents);
    QVBoxLayout* quickToolsLayout = new QVBoxLayout(m_quickToolsWidget);
    quickToolsLayout->setContentsMargins(0, PDFWidgetUtils::scaleDPI_y(this, 6), 0, PDFWidgetUtils::scaleDPI_y(this, 6));
    m_quickButtonsLayout = new QHBoxLayout();
    m_quickButtonsLayout->setContentsMargins(0, 0, 0, 0);
    quickToolsLayout->addLayout(m_quickButtonsLayout);

    m_markSizeWidget = new QWidget(m_quickToolsWidget);
    QHBoxLayout* markSizeLayout = new QHBoxLayout(m_markSizeWidget);
    markSizeLayout->setContentsMargins(0, 0, 0, 0);
    markSizeLayout->addWidget(new QLabel(tr("Mark size"), m_markSizeWidget));
    m_markSizeSpinBox = new QDoubleSpinBox(m_markSizeWidget);
    m_markSizeSpinBox->setDecimals(0);
    m_markSizeSpinBox->setRange(4.0, 144.0);
    m_markSizeSpinBox->setSuffix(tr(" pt"));
    m_markSizeSpinBox->setToolTip(tr("Size of new check and X marks, and of the selected marks"));
    markSizeLayout->addWidget(m_markSizeSpinBox);
    markSizeLayout->addStretch(1);
    quickToolsLayout->addWidget(m_markSizeWidget);
    m_markSizeWidget->setVisible(false);
    m_quickToolsWidget->setVisible(false);
    ui->dockWidgetContentsLayout->insertWidget(0, m_quickToolsWidget);
    connect(m_markSizeSpinBox, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &PDFPageContentEditorWidget::markSizeChanged);

    // Buttons of the geometry tools are placed by the width of the toolbox too
    for (int row = 0; row < ui->geometryToolsGroupBoxLayout->rowCount(); ++row)
    {
        for (int column = 0; column < ui->geometryToolsGroupBoxLayout->columnCount(); ++column)
        {
            if (QLayoutItem* item = ui->geometryToolsGroupBoxLayout->itemAtPosition(row, column))
            {
                if (item->widget())
                {
                    m_geometryButtons.push_back(item->widget());
                }
            }
        }
    }
    m_geometryColumnCount = ui->geometryToolsGroupBoxLayout->columnCount();
    ui->editorScrollArea->viewport()->installEventFilter(this);

    // The button is outside of the scroll area, so it is always visible
    const int margin = PDFWidgetUtils::scaleDPI_x(this, 6);
    ui->dockWidgetContentsLayout->setContentsMargins(margin, 0, margin, margin);
    ui->applyChangesButton->setMinimumHeight(PDFWidgetUtils::scaleDPI_y(this, 32));
    ui->applyChangesButton->setVisible(false);
    connect(ui->applyChangesButton, &QPushButton::clicked, this, &PDFPageContentEditorWidget::applyChangesRequested);

    m_operationMapper.setMapping(ui->alignVertTopButton, static_cast<int>(PDFPageContentElementManipulator::Operation::AlignTop));
    m_operationMapper.setMapping(ui->alignVertMiddleButton, static_cast<int>(PDFPageContentElementManipulator::Operation::AlignCenterVertically));
    m_operationMapper.setMapping(ui->alignVertBottomButton, static_cast<int>(PDFPageContentElementManipulator::Operation::AlignBottom));
    m_operationMapper.setMapping(ui->alignHorLeftButton, static_cast<int>(PDFPageContentElementManipulator::Operation::AlignLeft));
    m_operationMapper.setMapping(ui->alignHorMiddleButton, static_cast<int>(PDFPageContentElementManipulator::Operation::AlignCenterHorizontally));
    m_operationMapper.setMapping(ui->alignHorRightButton, static_cast<int>(PDFPageContentElementManipulator::Operation::AlignRight));
    m_operationMapper.setMapping(ui->setSameWidthButton, static_cast<int>(PDFPageContentElementManipulator::Operation::SetSameWidth));
    m_operationMapper.setMapping(ui->setSameHeightButton, static_cast<int>(PDFPageContentElementManipulator::Operation::SetSameHeight));
    m_operationMapper.setMapping(ui->setSameSizeButton, static_cast<int>(PDFPageContentElementManipulator::Operation::SetSameSize));
    m_operationMapper.setMapping(ui->centerHorizontallyButton, static_cast<int>(PDFPageContentElementManipulator::Operation::CenterHorizontally));
    m_operationMapper.setMapping(ui->centerVerticallyButton, static_cast<int>(PDFPageContentElementManipulator::Operation::CenterVertically));
    m_operationMapper.setMapping(ui->centerRectButton, static_cast<int>(PDFPageContentElementManipulator::Operation::CenterHorAndVert));
    m_operationMapper.setMapping(ui->layoutHorizontallyButton, static_cast<int>(PDFPageContentElementManipulator::Operation::LayoutHorizontally));
    m_operationMapper.setMapping(ui->layoutVerticallyButton, static_cast<int>(PDFPageContentElementManipulator::Operation::LayoutVertically));
    m_operationMapper.setMapping(ui->layoutFormButton, static_cast<int>(PDFPageContentElementManipulator::Operation::LayoutForm));
    m_operationMapper.setMapping(ui->layoutGridButton, static_cast<int>(PDFPageContentElementManipulator::Operation::LayoutGrid));

    connect(ui->alignVertTopButton, &QToolButton::clicked, &m_operationMapper, QOverload<>::of(&QSignalMapper::map));
    connect(ui->alignVertMiddleButton, &QToolButton::clicked, &m_operationMapper, QOverload<>::of(&QSignalMapper::map));
    connect(ui->alignVertBottomButton, &QToolButton::clicked, &m_operationMapper, QOverload<>::of(&QSignalMapper::map));
    connect(ui->alignHorLeftButton, &QToolButton::clicked, &m_operationMapper, QOverload<>::of(&QSignalMapper::map));
    connect(ui->alignHorMiddleButton, &QToolButton::clicked, &m_operationMapper, QOverload<>::of(&QSignalMapper::map));
    connect(ui->alignHorRightButton, &QToolButton::clicked, &m_operationMapper, QOverload<>::of(&QSignalMapper::map));
    connect(ui->setSameWidthButton, &QToolButton::clicked, &m_operationMapper, QOverload<>::of(&QSignalMapper::map));
    connect(ui->setSameHeightButton, &QToolButton::clicked, &m_operationMapper, QOverload<>::of(&QSignalMapper::map));
    connect(ui->setSameSizeButton, &QToolButton::clicked, &m_operationMapper, QOverload<>::of(&QSignalMapper::map));
    connect(ui->centerHorizontallyButton, &QToolButton::clicked, &m_operationMapper, QOverload<>::of(&QSignalMapper::map));
    connect(ui->centerVerticallyButton, &QToolButton::clicked, &m_operationMapper, QOverload<>::of(&QSignalMapper::map));
    connect(ui->centerRectButton, &QToolButton::clicked, &m_operationMapper, QOverload<>::of(&QSignalMapper::map));
    connect(ui->layoutHorizontallyButton, &QToolButton::clicked, &m_operationMapper, QOverload<>::of(&QSignalMapper::map));
    connect(ui->layoutVerticallyButton, &QToolButton::clicked, &m_operationMapper, QOverload<>::of(&QSignalMapper::map));
    connect(ui->layoutFormButton, &QToolButton::clicked, &m_operationMapper, QOverload<>::of(&QSignalMapper::map));
    connect(ui->layoutGridButton, &QToolButton::clicked, &m_operationMapper, QOverload<>::of(&QSignalMapper::map));

    connect(&m_actionMapper, &QSignalMapper::mappedObject, this, &PDFPageContentEditorWidget::onActionTriggerRequest);
    connect(&m_operationMapper, &QSignalMapper::mappedInt, this, &PDFPageContentEditorWidget::operationTriggered);
    connect(ui->itemsListWidget->selectionModel(), &QItemSelectionModel::selectionChanged, this, &PDFPageContentEditorWidget::onItemSelectionChanged);
    connect(ui->itemsListWidget, &QListWidget::itemDoubleClicked, this, &PDFPageContentEditorWidget::onItemDoubleClicked);

    connect(m_settingsWidget, &PDFPageContentEditorStyleSettings::penChanged, this, &PDFPageContentEditorWidget::penChanged);
    connect(m_settingsWidget, &PDFPageContentEditorStyleSettings::brushChanged, this, &PDFPageContentEditorWidget::brushChanged);
    connect(m_settingsWidget, &PDFPageContentEditorStyleSettings::fontChanged, this, &PDFPageContentEditorWidget::fontChanged);
    connect(m_settingsWidget, &PDFPageContentEditorStyleSettings::alignmentChanged, this, &PDFPageContentEditorWidget::alignmentChanged);
    connect(m_settingsWidget, &PDFPageContentEditorStyleSettings::textAngleChanged, this, &PDFPageContentEditorWidget::textAngleChanged);
}

PDFPageContentEditorWidget::~PDFPageContentEditorWidget()
{
    delete ui;
}

void PDFPageContentEditorWidget::addAction(QAction* action)
{
    // Jakub Melka: the shortcut is not set on the button, it is handled by the action
    // itself - two shortcuts of the same key sequence in a single window would be
    // ambiguous and neither of them would work. The shortcut is displayed in the tool
    // tip of the button instead.
    QToolButton* button = new QToolButton(this);
    button->setIcon(action->icon());
    button->setText(action->text());
    button->setToolTip(getToolTipForAction(action));
    button->setCheckable(action->isCheckable());
    button->setChecked(action->isChecked());
    button->setEnabled(action->isEnabled());
    button->setIconSize(m_toolButtonIconSize);
    m_actionMapper.setMapping(button, action);
    connect(button, &QToolButton::clicked, &m_actionMapper, QOverload<>::of(&QSignalMapper::map));
    connect(action, &QAction::changed, this, &PDFPageContentEditorWidget::onActionChanged);

    m_toolButtons.push_back(button);
    layoutButtonGrid(ui->toolGroupBoxLayout, m_toolButtons, m_toolBoxColumnCount);
}

void PDFPageContentEditorWidget::addQuickAction(QAction* action, const QString& text)
{
    QToolButton* button = new QToolButton(m_quickToolsWidget);
    button->setIcon(action->icon());
    button->setText(text);
    button->setToolTip(getToolTipForAction(action));
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    button->setIconSize(PDFWidgetUtils::scaleDPI(this, QSize(24, 24)));
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    button->setCheckable(action->isCheckable());
    button->setChecked(action->isChecked());
    button->setEnabled(action->isEnabled());
    connect(button, &QToolButton::clicked, action, [action]() { action->trigger(); });
    connect(action, &QAction::changed, button, [button, action]()
    {
        button->setChecked(action->isChecked());
        button->setEnabled(action->isEnabled());
    });

    m_quickButtonsLayout->addWidget(button);
    m_quickToolsWidget->setVisible(true);
}

void PDFPageContentEditorWidget::setApplyChangesButtonVisible(bool visible)
{
    ui->applyChangesButton->setVisible(visible);
}

void PDFPageContentEditorWidget::setMarkSize(PDFReal size)
{
    QSignalBlocker blocker(m_markSizeSpinBox);
    m_markSizeSpinBox->setValue(size);
    m_markSizeWidget->setVisible(true);
    m_quickToolsWidget->setVisible(true);
}

bool PDFPageContentEditorWidget::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == ui->editorScrollArea->viewport() && event->type() == QEvent::Resize)
    {
        updateButtonGrids();
    }

    return QDockWidget::eventFilter(watched, event);
}

void PDFPageContentEditorWidget::updateButtonGrids()
{
    // Group boxes and margins take some space from the width of the scroll area
    const int spacing = PDFWidgetUtils::scaleDPI_x(this, 6);
    const int availableWidth = ui->editorScrollArea->viewport()->width() - PDFWidgetUtils::scaleDPI_x(this, 40);

    auto getColumnCount = [availableWidth, spacing](const std::vector<QWidget*>& buttons)
    {
        int buttonWidth = 1;
        for (const QWidget* button : buttons)
        {
            buttonWidth = qMax(buttonWidth, button->sizeHint().width());
        }

        const int columnCount = (availableWidth + spacing) / (buttonWidth + spacing);
        return qBound(1, columnCount, qMax(1, int(buttons.size())));
    };

    const int toolBoxColumnCount = qMin(6, getColumnCount(m_toolButtons));
    if (toolBoxColumnCount != m_toolBoxColumnCount && !m_toolButtons.empty())
    {
        m_toolBoxColumnCount = toolBoxColumnCount;
        layoutButtonGrid(ui->toolGroupBoxLayout, m_toolButtons, m_toolBoxColumnCount);
    }

    const int geometryColumnCount = getColumnCount(m_geometryButtons);
    if (geometryColumnCount != m_geometryColumnCount && !m_geometryButtons.empty())
    {
        m_geometryColumnCount = geometryColumnCount;
        layoutButtonGrid(ui->geometryToolsGroupBoxLayout, m_geometryButtons, m_geometryColumnCount);
    }
}

void PDFPageContentEditorWidget::layoutButtonGrid(QGridLayout* layout, const std::vector<QWidget*>& buttons, int columnCount)
{
    for (QWidget* button : buttons)
    {
        layout->removeWidget(button);
    }

    for (size_t i = 0; i < buttons.size(); ++i)
    {
        layout->addWidget(buttons[i], int(i) / columnCount, int(i) % columnCount, Qt::AlignCenter);
    }
}

QToolButton* PDFPageContentEditorWidget::getToolButtonForOperation(int operation) const
{
    return qobject_cast<QToolButton*>(m_operationMapper.mapping(operation));
}

void PDFPageContentEditorWidget::updateItemsInListWidget()
{
    if (!m_updatesEnabled)
    {
        return;
    }

    pdf::PDFTemporaryValueChange guard(&m_updatesEnabled, false);
    ui->itemsListWidget->setUpdatesEnabled(false);

    if (m_scene)
    {
        std::set<PDFInteger> presentElementIds;
        std::set<PDFInteger> elementIds = m_scene->getElementIds();

        // Remove items which are not here
        for (int i = 0; i < ui->itemsListWidget->count();)
        {
            QListWidgetItem* item = ui->itemsListWidget->item(i);
            const PDFInteger elementId = item->data(Qt::UserRole).toLongLong();
            if (!elementIds.count(elementId))
            {
                delete ui->itemsListWidget->takeItem(i);
            }
            else
            {
                presentElementIds.insert(elementId);
                ++i;
            }
        }

        // Add items which are here
        for (PDFInteger elementId : elementIds)
        {
            if (presentElementIds.count(elementId))
            {
                continue;
            }

            const PDFPageContentElement* element = m_scene->getElementById(elementId);
            Q_ASSERT(element);

            QListWidgetItem* item = new QListWidgetItem(element->getDescription());
            item->setData(Qt::UserRole, int(elementId));

            ui->itemsListWidget->addItem(item);
        }
    }
    else
    {
        ui->itemsListWidget->clear();
    }

    ui->itemsListWidget->setUpdatesEnabled(true);
}

void PDFPageContentEditorWidget::onActionTriggerRequest(QObject* actionObject)
{
    QAction* action = qobject_cast<QAction*>(actionObject);
    Q_ASSERT(action);

    action->trigger();
}

void PDFPageContentEditorWidget::onActionChanged()
{
    QAction* action = qobject_cast<QAction*>(sender());
    QToolButton* button = qobject_cast<QToolButton*>(m_actionMapper.mapping(action));

    Q_ASSERT(action);
    Q_ASSERT(button);

    button->setChecked(action->isChecked());
    button->setEnabled(action->isEnabled());
    button->setToolTip(getToolTipForAction(action));
}

QString PDFPageContentEditorWidget::getToolTipForAction(const QAction* action)
{
    const QString shortcut = action->shortcut().toString(QKeySequence::NativeText);
    const QString toolTip = action->toolTip();

    if (shortcut.isEmpty())
    {
        return toolTip;
    }

    // The shortcut is appended to the first line of the tool tip, the rest of the
    // tool tip, if it exists, is a description of the action.
    const qsizetype firstLineEnd = toolTip.indexOf(QChar(QChar::LineFeed));
    const QString firstLine = (firstLineEnd != -1) ? toolTip.left(firstLineEnd) : toolTip;
    const QString rest = (firstLineEnd != -1) ? toolTip.mid(firstLineEnd) : QString();

    return tr("%1 (%2)").arg(firstLine, shortcut) + rest;
}

void PDFPageContentEditorWidget::onItemSelectionChanged()
{
    if (m_selectionChangeEnabled)
    {
        Q_EMIT itemSelectionChangedByUser();
    }
}

void PDFPageContentEditorWidget::onItemDoubleClicked(QListWidgetItem* item)
{
    const PDFInteger elementId = item->data(Qt::UserRole).toLongLong();
    Q_EMIT editElementRequest(elementId);
}

PDFPageContentScene* PDFPageContentEditorWidget::scene() const
{
    return m_scene;
}

void PDFPageContentEditorWidget::setScene(PDFPageContentScene* newScene)
{
    if (m_scene != newScene)
    {
        m_scene = newScene;
        updateItemsInListWidget();
    }
}

std::set<PDFInteger> PDFPageContentEditorWidget::getSelection() const
{
    std::set<PDFInteger> result;

    for (int i = 0; i < ui->itemsListWidget->count(); ++i)
    {
        QListWidgetItem* item = ui->itemsListWidget->item(i);
        if (item->isSelected())
        {
            const PDFInteger elementId = item->data(Qt::UserRole).toLongLong();
            result.insert(elementId);
        }
    }

    return result;
}

void PDFPageContentEditorWidget::setSelection(const std::set<PDFInteger>& selection)
{
    pdf::PDFTemporaryValueChange guard(&m_selectionChangeEnabled, false);

    for (int i = 0; i < ui->itemsListWidget->count(); ++i)
    {
        QListWidgetItem* item = ui->itemsListWidget->item(i);
        const PDFInteger elementId = item->data(Qt::UserRole).toLongLong();
        item->setSelected(selection.count(elementId));
    }
}

void PDFPageContentEditorWidget::loadStyleFromElement(const PDFPageContentElement* element)
{
    m_settingsWidget->loadFromElement(element, false);
}

}   // namespace pdf
