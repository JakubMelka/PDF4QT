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

// Edit Content: the cards Node and Clipping (the head of pdfappeditcontentcards_path.h).

#include "pdfappeditcontentcards_path.h"

#include "pdfappdocumenttoolbar.h"
#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontenttools_nodes.h"
#include "pdfdeferreddeletion.h"

#include "pdfcontentcommands_shapes.h"
#include "pdfcomponentsections.h"
#include "pdfcontenteditsession.h"
#include "pdffluentwidgets.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

namespace pdf
{

/// Helpers of the cards of the paths (static functions only)
class PDFAppEditContentPathCardsHelper
{
public:
    PDFAppEditContentPathCardsHelper() = delete;

    /// The fields of the card Node (the keys of merging, PDFAppEditContentNodeTool::getMergeKey)
    static constexpr int FIELD_X = 1;
    static constexpr int FIELD_Y = 2;

    /// The tool of the nodes, when it is the active one with a target
    static PDFAppEditContentNodeTool* getNodeTool(const PDFAppEditContentContext* context)
    {
        PDFAppEditContentToolController* controller = context ? context->getToolController() : nullptr;
        PDFAppEditContentNodeTool* tool = controller && controller->getActiveToolId() == QLatin1String(PDFAppEditContentToolIds::NODES) ? dynamic_cast<PDFAppEditContentNodeTool*>(controller->getActiveTool())
                                                                                                                                       : nullptr;
        return tool && tool->getTarget().isValid() ? tool : nullptr;
    }

    /// The selected clipping group of the changeable selection (one node; contract 2: getClippingPath), not valid otherwise
    static PDFContentNodeReference getSelectedClippingGroup(const PDFAppEditContentContext* context)
    {
        const std::vector<PDFContentNodeReference> nodes = context ? context->getChangeableSelection() : std::vector<PDFContentNodeReference>();
        const PDFContentContainerPointer container = nodes.size() == 1 ? context->getSession()->getContainer(nodes.front().container) : PDFContentContainerPointer();
        return container && PDFContentShapeCommands::getClippingPath(*container, nodes.front().node).isValid() ? nodes.front() : PDFContentNodeReference();
    }

    static PDFDoubleSpinBox* createField(QWidget* parent, const QString& name, const QString& suffix)
    {
        // Two decimals without trailing zeros, as the fields of Position and size
        PDFDoubleSpinBox* field = new PDFDoubleSpinBox(parent);
        field->setObjectName(name);
        field->setRange(-100000.0, 100000.0);
        field->setDecimals(2);
        field->setTrailingZerosHidden(true);
        field->setSingleStep(1.0);
        field->setKeyboardTracking(false);
        field->setDisplaySuffix(suffix);
        return field;
    }

    /// The matrix of the default space of the page to the space the card Position and size shows: the page turned by its
    /// /Rotate (R5-6), its origin at the lower left corner of the crop box as the user sees it (the rulers count from it)
    static QTransform getPageToShown(const PDFAppEditContentContext* context)
    {
        const QTransform displayed = PDFAppEditContentCardTools::getDisplayedPageMatrix(context);
        const QRectF pageBox = PDFAppEditContentCardTools::getPageBox(context);
        const QPointF origin = pageBox.isNull() ? QPointF() : displayed.mapRect(pageBox).topLeft();
        return displayed * QTransform::fromTranslate(-origin.x(), -origin.y());
    }
};

// ---------------------------------------------------------------- the card Node

/// The card Node (the frames -path-nodes, -clip-edit): X, Y of the current node, Corner / Smooth / Add / Remove, Closed
/// path, the note
class PDFAppEditContentNodeCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentNodeCard)

public:
    using H = PDFAppEditContentPathCardsHelper;

    explicit PDFAppEditContentNodeCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::NODE), parent)
    {
        PDFExpanderCard* section = addSection(tr("Node"));
        QVBoxLayout* layout = nullptr;
        QWidget* content = PDFAppEditContentCardTools::createColumn(section, &layout);

        // X and Y side by side
        QWidget* position = new QWidget(content);
        QHBoxLayout* positionLayout = new QHBoxLayout(position);
        positionLayout->setContentsMargins(0, 0, 0, 0);
        positionLayout->setSpacing(10);
        const QString suffix = PDFAppEditContentCardTools::getUnitSuffix(context);
        m_x = H::createField(position, QStringLiteral("editContentNodeX"), suffix);
        m_x->setAccessibleName(tr("X"));
        m_y = H::createField(position, QStringLiteral("editContentNodeY"), suffix);
        m_y->setAccessibleName(tr("Y"));
        positionLayout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("X"), m_x, position, 0), 1);
        positionLayout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Y"), m_y, position, 0), 1);
        layout->addWidget(position);

        // The four icon-only segments; their tooltips and accessible names are the layer names of the frame
        QWidget* actions = new QWidget(content);
        actions->setObjectName(QStringLiteral("editContentNodeActions"));
        QHBoxLayout* actionsLayout = new QHBoxLayout(actions);
        actionsLayout->setContentsMargins(2, 2, 2, 2);
        actionsLayout->setSpacing(2);
        m_corner = createButton(actions, QStringLiteral("editContentNodeCorner"), QStringLiteral("node-corner"), tr("Corner node"), true);
        m_smooth = createButton(actions, QStringLiteral("editContentNodeSmooth"), QStringLiteral("node-smooth"), tr("Smooth node"), true);
        m_add = createButton(actions, QStringLiteral("editContentNodeAdd"), QStringLiteral("node-add"), tr("Add node"), false);
        m_remove = createButton(actions, QStringLiteral("editContentNodeRemove"), QStringLiteral("node-remove"), tr("Remove node"), false);
        for (QToolButton* button : { m_corner, m_smooth, m_add, m_remove })
        {
            actionsLayout->addWidget(button);
        }
        actionsLayout->addStretch(1);
        QButtonGroup* kind = new QButtonGroup(actions);
        kind->setExclusive(true);
        kind->addButton(m_corner);
        kind->addButton(m_smooth);
        layout->addWidget(actions);

        m_closed = new QCheckBox(tr("Closed path"), content);
        m_closed->setObjectName(QStringLiteral("editContentNodeClosed"));
        layout->addWidget(m_closed);

        m_note = PDFAppEditContentCardTools::createNote(QString(), content);
        m_note->setObjectName(QStringLiteral("editContentNodeNote"));
        layout->addWidget(m_note);
        section->setContentWidget(content);

        connect(m_x, &PDFDoubleSpinBox::valueEntered, this, &PDFAppEditContentNodeCard::onPositionEntered);
        connect(m_y, &PDFDoubleSpinBox::valueEntered, this, &PDFAppEditContentNodeCard::onPositionEntered);
        connect(m_corner, &QToolButton::clicked, this, &PDFAppEditContentNodeCard::onCornerClicked);
        connect(m_smooth, &QToolButton::clicked, this, &PDFAppEditContentNodeCard::onSmoothClicked);
        connect(m_add, &QToolButton::clicked, this, &PDFAppEditContentNodeCard::onAddClicked);
        connect(m_remove, &QToolButton::clicked, this, &PDFAppEditContentNodeCard::onRemoveClicked);
        connect(m_closed, &QCheckBox::clicked, this, &PDFAppEditContentNodeCard::onClosedClicked);

        // The node selection of the tool changes without a change of the model: the card reads it again from the event loop
        if (PDFAppEditContentToolController* controller = context ? context->getToolController() : nullptr)
        {
            PDFDeferredDeletion::connect(controller, &PDFAppEditContentToolController::stateChanged, this, &PDFAppEditContentNodeCard::onStateChanged);
        }
    }

    virtual void updateCard() override
    {
        m_isUpdateQueued = false;
        const PDFAppEditContentNodeTool* tool = H::getNodeTool(getContext());
        if (!tool)
        {
            return;
        }

        const int current = tool->getCurrentNode();
        const PDFAppEditContentNodePath::Node* node = current >= 0 ? tool->getNodePath().getNode(size_t(current)) : nullptr;
        const double factor = PDFAppEditContentCardTools::getUnitFactor(getContext());
        const QPointF shown = node ? H::getPageToShown(getContext()).map(node->point) : QPointF();
        for (PDFDoubleSpinBox* field : { m_x, m_y })
        {
            field->setEnabled(node != nullptr);
            field->setDisplaySuffix(PDFAppEditContentCardTools::getUnitSuffix(getContext()));
        }
        if (node && !m_x->hasFocus())
        {
            m_x->setValue(shown.x() / factor);
        }
        if (node && !m_y->hasFocus())
        {
            m_y->setValue(shown.y() / factor);
        }

        m_corner->setEnabled(node != nullptr);
        m_smooth->setEnabled(node != nullptr);
        m_add->setEnabled(node != nullptr);

        // Remove: a subpath keeps two nodes; a disabled button says why, when nodes are selected
        const bool canRemove = tool->canRemoveSelectedNodes();
        m_remove->setEnabled(canRemove);
        m_remove->setToolTip(canRemove || tool->getSelectedNodes().empty() ? tr("Remove node")
                                                                           : tr("A subpath keeps two nodes at least. Select a node of a subpath with more nodes to remove it."));
        m_corner->setChecked(node && !node->isSmooth());
        m_smooth->setChecked(node && node->isSmooth());
        m_closed->setChecked(!tool->getNodePath().subpaths.empty() && tool->getNodePath().isClosed(current >= 0 ? size_t(current) : 0));

        m_note->setText(tool->isClippingPath() ? tr("The nodes are edited like the nodes of any path. The clipping path is not painted; moving a node changes what is shown of the objects in the group.")
                                               : tr("Corner · smooth · add · remove. Alt+drag a handle breaks a smooth node; a double-click on the path adds a node."));
    }

    virtual void commitPendingEdit() override
    {
        for (PDFDoubleSpinBox* field : { m_x, m_y })
        {
            if (field && !PDFDeferredDeletion::isRetired(this))
            {
                field->commitEntry();
            }
        }
    }

    virtual void discardPendingEdit() override
    {
        for (PDFDoubleSpinBox* field : { m_x, m_y })
        {
            field->setValue(field->value());
        }
    }

private:
    static QToolButton* createButton(QWidget* parent, const QString& name, const QString& iconName, const QString& title, bool isCheckable)
    {
        QToolButton* button = PDFAppDocumentToolbar::createToolbarButton(name, iconName, parent);
        button->setCheckable(isCheckable);
        button->setToolTip(title);
        button->setAccessibleName(title);
        return button;
    }

    void onStateChanged()
    {
        if (m_isUpdateQueued || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }
        m_isUpdateQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppEditContentNodeCard::onQueuedUpdate, Qt::QueuedConnection);
    }

    void onQueuedUpdate()
    {
        if (m_isUpdateQueued && !PDFDeferredDeletion::isRetired(this))
        {
            updateCard();
        }
    }

    void onPositionEntered()
    {
        PDFAppEditContentNodeTool* tool = H::getNodeTool(getContext());
        if (!tool || tool->getCurrentNode() < 0)
        {
            return;
        }

        // Only the coordinate of the field, which was entered, changes; the other one is the exact one of the node (not the
        // rounded value of its field). The fields are in the space of Position and size (the crop box origin, /Rotate).
        const PDFAppEditContentNodePath::Node* node = tool->getNodePath().getNode(size_t(tool->getCurrentNode()));
        const QTransform pageToShown = H::getPageToShown(getContext());
        if (!node || !pageToShown.isInvertible())
        {
            return;
        }
        const double factor = PDFAppEditContentCardTools::getUnitFactor(getContext());
        const bool isX = sender() == m_x;
        QPointF shown = pageToShown.map(node->point);
        if (isX)
        {
            shown.setX(m_x->value() * factor);
        }
        else
        {
            shown.setY(m_y->value() * factor);
        }

        // One key per field and node: the steps of the arrows and of the wheel of a field merge (contract 6)
        tool->moveCurrentNode(pageToShown.inverted().map(shown), PDFAppEditContentNodeTool::getMergeKey(isX ? H::FIELD_X : H::FIELD_Y, size_t(tool->getCurrentNode())));
    }

    void onCornerClicked()
    {
        if (PDFAppEditContentNodeTool* tool = H::getNodeTool(getContext()))
        {
            tool->setCurrentNodeSmooth(false);
        }
    }

    void onSmoothClicked()
    {
        if (PDFAppEditContentNodeTool* tool = H::getNodeTool(getContext()))
        {
            tool->setCurrentNodeSmooth(true);
        }
    }

    void onAddClicked()
    {
        if (PDFAppEditContentNodeTool* tool = H::getNodeTool(getContext()))
        {
            tool->addNodeAfterCurrent();
        }
    }

    void onRemoveClicked()
    {
        if (PDFAppEditContentNodeTool* tool = H::getNodeTool(getContext()))
        {
            tool->removeSelectedNodes();
        }
    }

    void onClosedClicked(bool isChecked)
    {
        if (PDFAppEditContentNodeTool* tool = H::getNodeTool(getContext()))
        {
            tool->setCurrentSubpathClosed(isChecked);
        }
    }

    PDFDoubleSpinBox* m_x = nullptr;
    PDFDoubleSpinBox* m_y = nullptr;
    QToolButton* m_corner = nullptr;
    QToolButton* m_smooth = nullptr;
    QToolButton* m_add = nullptr;
    QToolButton* m_remove = nullptr;
    QCheckBox* m_closed = nullptr;
    PDFLabel* m_note = nullptr;
    bool m_isUpdateQueued = false;
};

// ---------------------------------------------------------------- the card Clipping

/// The card Clipping by its state (coordinator 2026-12-01): Shape + Rule while the tool Clipping Path draws; Rule + the
/// two buttons on a selected clipping group; Rule only while its path is edited
class PDFAppEditContentClippingCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentClippingCard)

public:
    using H = PDFAppEditContentPathCardsHelper;

    enum class State
    {
        None,
        Drawing,        ///< The tool Clipping Path
        Group,          ///< A selected clipping group
        Editing         ///< The tool of the nodes with a clipping path
    };

    explicit PDFAppEditContentClippingCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::CLIPPING), parent)
    {
        PDFExpanderCard* section = addSection(tr("Clipping"));
        QVBoxLayout* layout = nullptr;
        QWidget* content = PDFAppEditContentCardTools::createColumn(section, &layout);

        m_shape = new PDFComboBox(content);
        m_shape->setObjectName(QStringLiteral("editContentClippingShape"));
        m_shape->setAccessibleName(tr("Shape"));
        m_shape->addItem(tr("Rectangle"), QStringLiteral("rectangle"));
        m_shape->addItem(tr("Ellipse"), QStringLiteral("ellipse"));
        m_shapeRow = PDFAppEditContentCardTools::createFieldRow(tr("Shape"), m_shape, content, 170);
        layout->addWidget(m_shapeRow);

        m_rule = new PDFComboBox(content);
        m_rule->setObjectName(QStringLiteral("editContentClippingRule"));
        m_rule->setAccessibleName(tr("Rule"));
        m_rule->addItem(tr("Nonzero winding"), false);
        m_rule->addItem(tr("Even-odd"), true);
        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Rule"), m_rule, content, 170));

        m_note = PDFAppEditContentCardTools::createNote(QString(), content);
        m_note->setObjectName(QStringLiteral("editContentClippingNote"));
        layout->addWidget(m_note);

        m_actions = new QWidget(content);
        QHBoxLayout* actionsLayout = new QHBoxLayout(m_actions);
        actionsLayout->setContentsMargins(0, 0, 0, 0);
        actionsLayout->setSpacing(8);
        m_edit = new QPushButton(tr("Edit Clipping Path"), m_actions);
        m_edit->setObjectName(QStringLiteral("editContentClippingEdit"));
        m_release = new QPushButton(tr("Release"), m_actions);
        m_release->setObjectName(QStringLiteral("editContentClippingRelease"));
        actionsLayout->addWidget(m_edit);
        actionsLayout->addWidget(m_release);
        actionsLayout->addStretch(1);
        layout->addWidget(m_actions);
        section->setContentWidget(content);

        connect(m_shape, &PDFComboBox::activated, this, &PDFAppEditContentClippingCard::onShapeActivated);
        connect(m_rule, &PDFComboBox::activated, this, &PDFAppEditContentClippingCard::onRuleActivated);
        connect(m_edit, &QPushButton::clicked, this, &PDFAppEditContentClippingCard::onEditClicked);
        connect(m_release, &QPushButton::clicked, this, &PDFAppEditContentClippingCard::onReleaseClicked);
    }

    /// The state of the card for the context
    static State getState(const PDFAppEditContentContext* context)
    {
        const PDFAppEditContentToolController* controller = context ? context->getToolController() : nullptr;
        if (!controller)
        {
            return State::None;
        }
        if (controller->getActiveToolId() == QLatin1String(PDFAppEditContentToolIds::CLIPPING_PATH))
        {
            return State::Drawing;
        }
        if (const PDFAppEditContentNodeTool* tool = H::getNodeTool(context))
        {
            return tool->isClippingPath() ? State::Editing : State::None;
        }
        return H::getSelectedClippingGroup(context).isValid() ? State::Group : State::None;
    }

    virtual void updateCard() override
    {
        const PDFAppEditContentContext* context = getContext();
        const State state = getState(context);
        if (state == State::None)
        {
            return;
        }

        m_shapeRow->setVisible(state == State::Drawing);
        m_actions->setVisible(state == State::Group);
        const QString shape = context->getOptions()->getValue(QString::fromLatin1(PDFAppEditContentOptions::CLIPPING_SHAPE)).toString();
        m_shape->setCurrentIndex(qMax(0, m_shape->findData(shape)));

        bool isEvenOdd = false;
        const PDFContentNodeReference clip = getClip(context);
        if (state == State::Drawing)
        {
            isEvenOdd = context->getOptions()->getBool(QString::fromLatin1(PDFAppEditContentOptions::CLIPPING_EVEN_ODD));
        }
        else if (clip.isValid())
        {
            const PDFContentContainerPointer container = context->getSession()->getContainer(clip.container);
            const PDFContentNodePointer node = container ? container->getNode(clip.node) : PDFContentNodePointer();
            isEvenOdd = node && node->getData().paint.clip == PDFContentPathPaint::Clip::EvenOdd;
        }
        m_rule->setCurrentIndex(isEvenOdd ? 1 : 0);

        switch (state)
        {
            case State::Drawing:
                m_note->setText(tr("A clipping path is shown as a blue dashed outline. Draw a rectangle or an ellipse here; any selected path can also become a clipping path by Make Clipping Group in its menu."));
                m_note->setVisible(true);
                break;
            case State::Group:
                m_note->setText(tr("Objects of the group are painted only inside the clipping path. The path is shown as a blue dashed outline and is not painted itself."));
                m_note->setVisible(true);
                break;
            default:
                m_note->setVisible(false);
                break;
        }
    }

private:
    /// The clipping path the rule changes: of the selected group, or the edited one; not valid while drawing
    static PDFContentNodeReference getClip(const PDFAppEditContentContext* context)
    {
        if (const PDFAppEditContentNodeTool* tool = H::getNodeTool(context))
        {
            return tool->isClippingPath() ? tool->getTarget() : PDFContentNodeReference();
        }
        const PDFContentNodeReference group = H::getSelectedClippingGroup(context);
        const PDFContentContainerPointer container = group.isValid() ? context->getSession()->getContainer(group.container) : PDFContentContainerPointer();
        return container ? PDFContentNodeReference{ group.container, PDFContentShapeCommands::getClippingPath(*container, group.node) } : PDFContentNodeReference();
    }

    void onShapeActivated(int index)
    {
        if (PDFAppEditContentContext* context = getContext())
        {
            context->getOptions()->setValue(QString::fromLatin1(PDFAppEditContentOptions::CLIPPING_SHAPE), m_shape->itemData(index).toString());
        }
    }

    void onRuleActivated(int index)
    {
        PDFAppEditContentContext* context = getContext();
        if (!context)
        {
            return;
        }

        const bool isEvenOdd = m_rule->itemData(index).toBool();
        if (getState(context) == State::Drawing)
        {
            context->getOptions()->setValue(QString::fromLatin1(PDFAppEditContentOptions::CLIPPING_EVEN_ODD), isEvenOdd);
            return;
        }

        const PDFContentNodeReference clip = getClip(context);
        if (clip.isValid())
        {
            context->execute(PDFContentShapeCommands::createEditPath(clip, std::nullopt, isEvenOdd));
        }
    }

    void onEditClicked()
    {
        if (PDFAppEditContentContext* context = getContext())
        {
            context->triggerAction(QString::fromLatin1(PDFAppEditContentActionIds::EDIT_CLIPPING_PATH));
        }
    }

    void onReleaseClicked()
    {
        if (PDFAppEditContentContext* context = getContext())
        {
            context->triggerAction(QString::fromLatin1(PDFAppEditContentActionIds::RELEASE_CLIPPING));
        }
    }

    QWidget* m_shapeRow = nullptr;
    PDFComboBox* m_shape = nullptr;
    PDFComboBox* m_rule = nullptr;
    PDFLabel* m_note = nullptr;
    QWidget* m_actions = nullptr;
    QPushButton* m_edit = nullptr;
    QPushButton* m_release = nullptr;
};

// ---------------------------------------------------------------- entries

class PDFAppEditContentNodeCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QString::fromLatin1(PDFAppEditContentCardIds::NODE); }
    virtual bool isShown(const PDFAppEditContentContext* context) const override { return PDFAppEditContentPathCardsHelper::getNodeTool(context) != nullptr; }
    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentNodeCard(context, parent); }
};

class PDFAppEditContentClippingCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QString::fromLatin1(PDFAppEditContentCardIds::CLIPPING); }
    virtual bool isShown(const PDFAppEditContentContext* context) const override { return PDFAppEditContentClippingCard::getState(context) != PDFAppEditContentClippingCard::State::None; }
    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentClippingCard(context, parent); }
};

void PDFAppEditContentPathCards::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addCard(std::make_unique<PDFAppEditContentNodeCardEntry>());
    registry->addCard(std::make_unique<PDFAppEditContentClippingCardEntry>());
}

}   // namespace pdf
