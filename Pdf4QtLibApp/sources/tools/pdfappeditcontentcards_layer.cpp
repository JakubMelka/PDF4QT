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

#include "pdfappeditcontentcards_layer.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentpanels_layers.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfapplocale.h"
#include "pdfcomponentsections.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfthemeiconengine.h"

#include "pdfcontentcommands_layers.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentlayers.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QPointer>
#include <QPushButton>
#include <QVBoxLayout>

#include <set>
#include <utility>
#include <vector>

namespace pdf
{

// The contract is the head of pdfappeditcontentcards_layer.h. The frames: -layers (the cards Layer, Content of the
// layer, Actions), -multi-selected and the main frame (the card Layer and tag).

/// The texts of a usage state (frame -layers: "As on screen", "Always", "Never")
class PDFAppEditContentLayerCardsHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentLayerCardsHelper)

public:
    PDFAppEditContentLayerCardsHelper() = delete;

    /// The widths of the combo boxes (frame 0.3 of pe4_figma_texts.md: Initial state 150, Layer 170)
    static constexpr int COMBO_WIDTH = 150;
    static constexpr int LAYER_COMBO_WIDTH = 170;

    static void fillUsageCombo(PDFComboBox* combo)
    {
        combo->addItem(tr("As on screen"), int(PDFContentLayerUsageState::Unset));
        combo->addItem(tr("Always"), int(PDFContentLayerUsageState::On));
        combo->addItem(tr("Never"), int(PDFContentLayerUsageState::Off));
    }

    /// A "Key value row" of frame 0.3 (the card Content of the layer): 28 px, the key Regular 12 text/tertiary 120 px, the
    /// value Medium 12 text/primary right-aligned over the rest, gap 12
    static QWidget* createKeyValueRow(const QString& key, PDFLabel* value, QWidget* parent)
    {
        QWidget* row = new QWidget(parent);
        row->setMinimumHeight(28);
        QHBoxLayout* layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(12);
        // (Regular 12 is the role Small - Body is 13; R21-15 of the control review R24)
        PDFLabel* keyLabel = PDFAppEditContentCardTools::createLabel(key, PDFThemeFonts::Role::Small, PDFThemeColors::TextTertiary, row);
        keyLabel->setFixedWidth(120);
        value->setParent(row);
        value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        value->setWordWrap(false);
        layout->addWidget(keyLabel);
        layout->addWidget(value, 1);
        return row;
    }

    /// "1 object", "2 objects"
    static QString getObjectsText(PDFInteger count)
    {
        return count == 1 ? tr("%Ln object", nullptr, int(count)) : tr("%Ln objects", nullptr, int(count));
    }

    /// "2 objects", "at least 37 objects" while the count of the document is not final
    static QString getCountText(PDFInteger count, bool isFinal)
    {
        const QString text = getObjectsText(count);
        return isFinal ? text : tr("at least %1").arg(text);
    }
};

/// The card Layer with the sections Content of the layer and Actions (the frame -layers)
class PDFAppEditContentLayerCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentLayerCard)

public:
    using Helper = PDFAppEditContentLayerCardsHelper;

    explicit PDFAppEditContentLayerCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::LAYER), parent),
        m_service(PDFAppEditContentLayersService::find(context))
    {
        // Layer (the header with the tag "Optional content", frames -layers, -layers-new, -layers-hidden)
        m_section = addSection(tr("Layer"), QStringLiteral("layer"));
        m_section->setBadgeText(tr("Optional content"));
        QVBoxLayout* layout = nullptr;
        QWidget* layer = PDFAppEditContentCardTools::createColumn(m_section, &layout);
        layout->addWidget(PDFAppEditContentCardTools::createLabel(tr("Name"), PDFThemeFonts::Role::SmallMedium, PDFThemeColors::TextSecondary, layer));
        m_name = new PDFLineEdit(layer);
        m_name->setObjectName(QStringLiteral("editContentLayerName"));
        m_name->setAccessibleName(tr("Name"));
        layout->addWidget(m_name);
        m_visible = new QCheckBox(tr("Visible in the editor"), layer);
        m_visible->setObjectName(QStringLiteral("editContentLayerVisible"));
        layout->addWidget(m_visible);
        m_initialState = new PDFComboBox(layer);
        m_initialState->setObjectName(QStringLiteral("editContentLayerInitialState"));
        m_initialState->setAccessibleName(tr("Initial state"));
        m_initialState->setCompact(true);
        m_initialState->addItem(tr("On"), true);
        m_initialState->addItem(tr("Off"), false);
        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Initial state"), m_initialState, layer, Helper::COMBO_WIDTH));
        m_printing = new PDFComboBox(layer);
        m_printing->setObjectName(QStringLiteral("editContentLayerPrinting"));
        m_printing->setAccessibleName(tr("When printing"));
        m_printing->setCompact(true);
        Helper::fillUsageCombo(m_printing);
        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("When printing"), m_printing, layer, Helper::COMBO_WIDTH));
        m_exporting = new PDFComboBox(layer);
        m_exporting->setObjectName(QStringLiteral("editContentLayerExporting"));
        m_exporting->setAccessibleName(tr("When exporting"));
        m_exporting->setCompact(true);
        Helper::fillUsageCombo(m_exporting);
        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("When exporting"), m_exporting, layer, Helper::COMBO_WIDTH));
        m_locked = new QCheckBox(tr("Locked in the Layers panel of viewers"), layer);
        m_locked->setObjectName(QStringLiteral("editContentLayerLocked"));
        layout->addWidget(m_locked);
        layout->addWidget(PDFAppEditContentCardTools::createNote(tr("Initial state, printing and exporting are written into the document. The editor eye is not."), layer));
        m_section->setExpandedWidget(layer);
        m_layerContent = layer;

        // Content of the layer
        m_countSection = addSection(tr("Content of the layer"), QStringLiteral("content"));
        QVBoxLayout* countLayout = nullptr;
        QWidget* counts = PDFAppEditContentCardTools::createColumn(m_countSection, &countLayout);
        m_pageCount = PDFAppEditContentCardTools::createLabel(QString(), PDFThemeFonts::Role::BodyMedium, PDFThemeColors::TextPrimary, counts);
        m_pageCount->setObjectName(QStringLiteral("editContentLayerPageCount"));
        m_documentCount = PDFAppEditContentCardTools::createLabel(QString(), PDFThemeFonts::Role::BodyMedium, PDFThemeColors::TextPrimary, counts);
        m_documentCount->setObjectName(QStringLiteral("editContentLayerDocumentCount"));
        countLayout->addWidget(Helper::createKeyValueRow(tr("On this page"), m_pageCount, counts));
        countLayout->addWidget(Helper::createKeyValueRow(tr("In the document"), m_documentCount, counts));
        m_countSection->setExpandedWidget(counts);

        // Actions: Select on Page, Delete Layer... on its own line (item 33)
        m_actionSection = addSection(tr("Actions"), QStringLiteral("actions"));
        QVBoxLayout* actionLayout = nullptr;
        QWidget* actions = PDFAppEditContentCardTools::createColumn(m_actionSection, &actionLayout);
        m_selectOnPage = new QPushButton(tr("Select on Page"), actions);
        m_selectOnPage->setObjectName(QStringLiteral("editContentLayerSelectOnPage"));
        m_selectOnPage->setIcon(PDFThemeIcons::getIcon(QStringLiteral("select-all")));
        m_delete = new QPushButton(tr("Delete Layer…"), actions);
        m_delete->setObjectName(QStringLiteral("editContentLayerDelete"));
        m_delete->setIcon(PDFThemeIcons::getIcon(QStringLiteral("trash")));
        actionLayout->addWidget(m_selectOnPage, 0, Qt::AlignLeft);
        actionLayout->addWidget(m_delete, 0, Qt::AlignLeft);
        m_actionSection->setExpandedWidget(actions);

        connect(m_name, &QLineEdit::editingFinished, this, &PDFAppEditContentLayerCard::onNameEditingFinished);
        connect(m_visible, &QCheckBox::clicked, this, &PDFAppEditContentLayerCard::onVisibleClicked);
        connect(m_locked, &QCheckBox::clicked, this, &PDFAppEditContentLayerCard::onLockedClicked);
        connect(m_initialState, &PDFComboBox::activated, this, &PDFAppEditContentLayerCard::onInitialStateActivated);
        connect(m_printing, &PDFComboBox::activated, this, &PDFAppEditContentLayerCard::onPrintingActivated);
        connect(m_exporting, &PDFComboBox::activated, this, &PDFAppEditContentLayerCard::onExportingActivated);
        connect(m_selectOnPage, &QPushButton::clicked, this, &PDFAppEditContentLayerCard::onSelectOnPageClicked);
        connect(m_delete, &QPushButton::clicked, this, &PDFAppEditContentLayerCard::onDeleteClicked);
        if (m_service)
        {
            PDFDeferredDeletion::connect(m_service.data(), &PDFAppEditContentLayersService::changed, this, &PDFAppEditContentLayerCard::onServiceChanged);
        }
    }

    virtual void updateCard() override
    {
        const PDFContentLayer* layer = getLayer();
        const PDFAppEditContentContext* context = getContext();
        if (!layer || !context)
        {
            return;
        }

        if (!m_name->hasFocus() || m_nameLayer != layer->reference)
        {
            // The field shows the name of the layer it is filled for (a typed name belongs to that layer, R20-4)
            m_name->setText(layer->name);
            m_nameLayer = layer->reference;
        }
        const PDFContentEditSession* session = context->getSession();
        m_visible->setChecked(!(session && session->isLayerHidden(layer->reference)));
        m_initialState->setCurrentIndex(m_initialState->findData(layer->isOn));
        m_printing->setCurrentIndex(m_printing->findData(int(layer->printState)));
        m_exporting->setCurrentIndex(m_exporting->findData(int(layer->exportState)));
        m_locked->setChecked(layer->isLocked);

        const bool isEditing = context->isEditingAllowed();
        for (QWidget* widget : std::initializer_list<QWidget*>{ m_name, m_initialState, m_printing, m_exporting, m_locked, m_delete })
        {
            widget->setEnabled(isEditing);
        }

        bool isFinal = false;
        const PDFInteger pageCount = m_service->getPageCount(layer->reference);
        const PDFInteger documentCount = m_service->getDocumentCount(layer->reference, &isFinal);
        m_pageCount->setText(Helper::getObjectsText(pageCount));
        m_documentCount->setText(Helper::getCountText(documentCount, isFinal));
        m_section->setSummaryText(PDFContentLayers::getDisplayName(*layer));
    }

    /// A name typed and not confirmed: RenameLayer of the layer the field was filled for (before Undo, Apply, a switch
    /// of the page or of the tool - zadani_gui.md 4.19, R20-4); executed now
    virtual void commitPendingEdit() override
    {
        PDFAppEditContentContext* context = getContext();
        const PDFContentLayersModelPointer model = m_service ? m_service->getModel() : nullptr;
        const PDFContentLayer* layer = model ? model->getLayer(m_nameLayer) : nullptr;
        if (!layer || !context || !context->isEditingAllowed() || PDFDeferredDeletion::isRetired(this) || m_name->text().trimmed() == layer->name)
        {
            return;
        }

        // The field shows the given name; its later loss of the focus finds nothing to give (the last call)
        const PDFObjectReference reference = layer->reference;
        const QString name = m_name->text();
        m_name->setText(name.trimmed());
        context->execute(PDFContentLayerCommands::createRenameLayer(reference, name));
    }

    /// The typed name is forgotten: the field shows the name of the layer again
    virtual void discardPendingEdit() override
    {
        const PDFContentLayersModelPointer model = m_service ? m_service->getModel() : nullptr;
        if (const PDFContentLayer* layer = model ? model->getLayer(m_nameLayer) : nullptr)
        {
            m_name->setText(layer->name);
        }
    }

private:
    const PDFContentLayer* getLayer() const
    {
        if (!m_service)
        {
            return nullptr;
        }
        m_model = m_service->getModel();
        return m_model ? m_model->getLayer(m_service->getSelectedLayer()) : nullptr;
    }

    void onServiceChanged()
    {
        if (!PDFDeferredDeletion::isRetired(this))
        {
            updateCard();
        }
    }

    /// One SetLayerProperties command (one undo step) of the selected layer; the last call
    void setProperties(const PDFContentLayerProperties& properties)
    {
        const PDFContentLayer* layer = getLayer();
        PDFAppEditContentContext* context = getContext();
        if (layer && context)
        {
            context->execute(PDFContentLayerCommands::createSetLayerProperties(layer->reference, properties));
        }
    }

    void onNameEditingFinished()
    {
        // The layer the field was filled for, not the one selected now (a click on another row ends the typing)
        const PDFContentLayersModelPointer model = m_service ? m_service->getModel() : nullptr;
        const PDFContentLayer* layer = model ? model->getLayer(m_nameLayer) : nullptr;
        PDFAppEditContentContext* context = getContext();
        if (layer && context && m_name->text().trimmed() != layer->name && context->isEditingAllowed())
        {
            // Queued: editingFinished comes also from a focus change while the stack is rebuilt
            context->requestExecute(PDFContentLayerCommands::createRenameLayer(layer->reference, m_name->text()));
        }
    }

    void onVisibleClicked(bool isChecked)
    {
        // The eye of the editor: the state of the session, no command
        const PDFContentLayer* layer = getLayer();
        PDFAppEditContentContext* context = getContext();
        if (layer && context && context->getSession())
        {
            context->getSession()->setLayerHidden(layer->reference, !isChecked);
        }
    }

    void onLockedClicked(bool isChecked)
    {
        PDFContentLayerProperties properties;
        properties.isLocked = isChecked;
        setProperties(properties);
    }

    void onInitialStateActivated(int index)
    {
        if (index >= 0)
        {
            PDFContentLayerProperties properties;
            properties.isOn = m_initialState->itemData(index).toBool();
            setProperties(properties);
        }
    }

    void onPrintingActivated(int index)
    {
        if (index >= 0)
        {
            PDFContentLayerProperties properties;
            properties.printState = PDFContentLayerUsageState(m_printing->itemData(index).toInt());
            setProperties(properties);
        }
    }

    void onExportingActivated(int index)
    {
        if (index >= 0)
        {
            PDFContentLayerProperties properties;
            properties.exportState = PDFContentLayerUsageState(m_exporting->itemData(index).toInt());
            setProperties(properties);
        }
    }

    void onSelectOnPageClicked()
    {
        if (PDFAppEditContentContext* context = getContext())
        {
            context->triggerAction(QLatin1String(PDFAppEditContentActionIds::LAYER_SELECT_ON_PAGE));
        }
    }

    void onDeleteClicked()
    {
        if (PDFAppEditContentContext* context = getContext())
        {
            context->triggerAction(QLatin1String(PDFAppEditContentActionIds::LAYER_DELETE));
        }
    }

    QPointer<PDFAppEditContentLayersService> m_service;
    mutable PDFContentLayersModelPointer m_model;   ///< The model of the layer getLayer gives (held while it is used)
    PDFObjectReference m_nameLayer;                 ///< The layer, whose name the field was filled with
    PDFExpanderCard* m_section = nullptr;
    PDFExpanderCard* m_countSection = nullptr;
    PDFExpanderCard* m_actionSection = nullptr;
    QWidget* m_layerContent = nullptr;
    PDFLineEdit* m_name = nullptr;
    QCheckBox* m_visible = nullptr;
    PDFComboBox* m_initialState = nullptr;
    PDFComboBox* m_printing = nullptr;
    PDFComboBox* m_exporting = nullptr;
    QCheckBox* m_locked = nullptr;
    PDFLabel* m_pageCount = nullptr;
    PDFLabel* m_documentCount = nullptr;
    QPushButton* m_selectOnPage = nullptr;
    QPushButton* m_delete = nullptr;
};

/// The card Layer and tag: the row Layer, then the rows of other packages (the row Tag of stage E5)
class PDFAppEditContentLayerAndTagCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentLayerAndTagCard)

public:
    explicit PDFAppEditContentLayerAndTagCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::LAYER_AND_TAG), parent)
    {
        // Every frame draws the card open and without a link (edit-content-v2, -layers-assign, -structure-tag-selection,
        // -text-new-box, -image-selected): the rows Layer and Tag next to each other, then the notes (R27-1) - all of it
        // is the content of the card, nothing is in a collapsed part
        m_section = addSection(tr("Layer and tag"));
        QVBoxLayout* layout = nullptr;
        QWidget* content = PDFAppEditContentCardTools::createColumn(m_section, &layout);

        m_layer = new PDFComboBox(content);
        m_layer->setObjectName(QStringLiteral("editContentLayerOfObjects"));
        m_layer->setAccessibleName(tr("Layer"));
        m_layer->setCompact(true);
        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Layer"), m_layer, content, PDFAppEditContentLayerCardsHelper::LAYER_COMBO_WIDTH));

        // The rows of other packages right under the row Layer (the row Tag of stage E5): created once, shown while
        // their entries say so (updateCardRows)
        const PDFAppEditContentRegistry* registry = context ? context->getRegistry() : nullptr;
        if (registry)
        {
            for (const PDFAppEditContentCardRowEntry* entry : registry->getCardRows(QLatin1String(PDFAppEditContentCardIds::LAYER_AND_TAG)))
            {
                if (QWidget* row = entry->createRow(context, content))
                {
                    row->setVisible(false);
                    layout->addWidget(row);
                    m_cardRows.emplace_back(entry, row);
                }
            }
        }

        m_fact = PDFAppEditContentCardTools::createNote(QString(), content);
        m_fact->setObjectName(QStringLiteral("editContentLayerFact"));
        m_fact->setVisible(false);
        layout->addWidget(m_fact);

        // Frame -layers-assign: the note under the rows, while the tab Layers is the current one (the other frames do not
        // draw it)
        m_note = PDFAppEditContentCardTools::createNote(tr("An object is moved to a layer by dragging it onto the layer, by this list or by the menu Move to Layer. "
                                                           "In the content stream it is wrapped into the marked content of the layer."), content);
        m_note->setObjectName(QStringLiteral("editContentLayerAndTagNote"));
        m_note->setVisible(false);
        layout->addWidget(m_note);

        m_section->setContentWidget(content);
        connect(m_layer, &PDFComboBox::activated, this, &PDFAppEditContentLayerAndTagCard::onLayerActivated);
    }

    virtual void updateCard() override
    {
        const PDFAppEditContentContext* context = getContext();
        const PDFContentEditSession* session = context ? context->getSession() : nullptr;
        const PDFContentContainerPointer container = context ? context->getContainer() : nullptr;
        const PDFContentLayersModelPointer model = session ? session->getLayers() : nullptr;
        if (!container || !model)
        {
            return;
        }

        // The combo: None, then the layers of the model - filled again only for another model (up to
        // PDFContentLayersModel::MAXIMUM_LAYERS items, not at every change of the selection, R20-18)
        if (m_comboModel.lock() != model)
        {
            m_comboModel = model;
            m_layer->clear();
            m_layer->addItem(tr("None"), QVariant::fromValue(PDFObjectReference()));
            for (const PDFContentLayer& layer : model->getLayers())
            {
                m_layer->addItem(PDFContentLayers::getDisplayName(layer), QVariant::fromValue(layer.reference));
            }
        }

        // The layers of the inspected objects (bounded by the inspected nodes of the card tools)
        bool isTruncated = false;
        bool isChangeable = false;
        std::set<PDFObjectReference> layers;
        QString fact;
        for (const PDFAppEditContentCardTools::SelectedNode& node : PDFAppEditContentCardTools::getInspectedNodes(context, &isTruncated, &isChangeable))
        {
            const PDFContentLayers::NodeLayer layer = PDFContentLayers::getLayerOfNode(session, node.reference.container, node.reference.node);
            if (layer.isOfXObject)
            {
                fact = tr("The image or form is in a layer by its own dictionary; its layer cannot be changed here.");
            }
            else if (layer.isMembership)
            {
                fact = tr("The object is shown by a visibility rule of the document; its layer cannot be changed here.");
            }
            layers.insert(layer.reference);
        }

        const bool isMixed = layers.size() > 1 || isTruncated;
        m_layer->setMixed(false);
        m_layer->setCurrentIndex(layers.size() == 1 ? m_layer->findData(QVariant::fromValue(*layers.begin())) : -1);
        m_layer->setMixed(isMixed);
        m_layer->setEnabled(isChangeable && fact.isEmpty() && context->isEditingAllowed());
        m_fact->setText(fact);
        m_fact->setVisible(!fact.isEmpty());

        // No summary: the card is never collapsed (a summary would give it the link Expand, R27-1). The note of the
        // layers while the tab Layers is current (frame -layers-assign)
        const PDFAppEditContentOptions* options = context->getOptions();
        m_note->setVisible(options && options->getValue(QString::fromLatin1(PDFAppEditContentOptions::LEFT_TAB)).toString() == QLatin1String(PDFAppEditContentTabEntry::TAB_LAYERS));
        updateCardRows(context);
    }

private:
    void updateCardRows(const PDFAppEditContentContext* context)
    {
        for (const auto& [entry, row] : m_cardRows)
        {
            if (row)
            {
                row->setVisible(entry->isShown(context));
            }
        }
    }

    void onLayerActivated(int index)
    {
        PDFAppEditContentContext* context = getContext();
        if (index < 0 || !context)
        {
            return;
        }

        // AssignLayer of the whole changeable selection (one undo step); a refused command shows the layer of the objects
        // again (R20-5: the combo must not show a layer the objects are not in) - the update is the last call
        std::vector<PDFContentNodeReference> nodes = PDFAppEditContentCardTools::getReferences(PDFAppEditContentCardTools::getCommandNodes(context));
        const QPointer<PDFAppEditContentLayerAndTagCard> guard(this);
        const bool isApplied = !nodes.empty() && context->execute(PDFContentLayerCommands::createAssignLayer(std::move(nodes), m_layer->itemData(index).value<PDFObjectReference>()));
        if (!isApplied && guard && !PDFDeferredDeletion::isRetired(this))
        {
            updateCard();
        }
    }

    PDFExpanderCard* m_section = nullptr;
    PDFComboBox* m_layer = nullptr;
    PDFLabel* m_fact = nullptr;
    PDFLabel* m_note = nullptr;
    std::weak_ptr<const PDFContentLayersModel> m_comboModel;     ///< The model the items of the combo are of
    std::vector<std::pair<const PDFAppEditContentCardRowEntry*, QPointer<QWidget>>> m_cardRows;    ///< The rows of other packages; the entries live as long as the registry
};

/// The entry of the card Layer: a layer is selected in the tab Layers (the requested card) and no object is selected
class PDFAppEditContentLayerCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentCardIds::LAYER); }

    virtual bool isShown(const PDFAppEditContentContext* context) const override
    {
        const PDFAppEditContentLayersService* service = PDFAppEditContentLayersService::find(context);
        const PDFContentLayersModelPointer model = service ? service->getModel() : nullptr;
        return model && context->isCardRequested(getId()) && model->getLayer(service->getSelectedLayer()) && context->getSelection() &&
               context->getSelection()->isEmpty() && PDFAppEditContentCardTools::isSelectionStateShown(context);
    }

    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentLayerCard(context, parent); }
};

/// The entry of the card Layer and tag: objects are selected and the layers model is read
class PDFAppEditContentLayerAndTagCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentCardIds::LAYER_AND_TAG); }

    virtual bool isShown(const PDFAppEditContentContext* context) const override
    {
        return PDFAppEditContentCardTools::isSelectionStateShown(context) && context->getSelection() && !context->getSelection()->isEmpty() &&
               context->getSession() && context->getSession()->getLayers();
    }

    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentLayerAndTagCard(context, parent); }
};

void PDFAppEditContentLayerCards::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addCard(std::make_unique<PDFAppEditContentLayerCardEntry>());
    registry->addCard(std::make_unique<PDFAppEditContentLayerAndTagCardEntry>());
}

}   // namespace pdf
