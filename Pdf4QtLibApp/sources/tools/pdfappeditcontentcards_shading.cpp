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

// Edit Content: the card Shading (the head of pdfappeditcontentcards_shading.h).

#include "pdfappeditcontentcards_shading.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontenttools_shading.h"

#include "pdfcomponentbuttons.h"
#include "pdfcomponentsections.h"
#include "pdfcontentcolor.h"
#include "pdfcontenteditsession.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfthememanager.h"

#include <QCheckBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QPointer>
#include <QVBoxLayout>

#include <algorithm>
#include <optional>
#include <vector>

namespace pdf
{

/// The card Shading (the frame -shading): Type, Color space, the stops, Add stop, the two Extend check boxes, the note
class PDFAppEditContentShadingCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentShadingCard)

public:
    /// The width of the two combo boxes (pe4_figma_texts.md 0.3); the indent of the fields of a stop (under its title,
    /// past the swatch and the gap); a component 0 ... 1 shown in percent
    static constexpr int COMBO_WIDTH = 150;
    static constexpr int STOP_EDITOR_INDENT = 32;
    static constexpr double PERCENT = 100.0;
    static constexpr double OFFSET_TOLERANCE = 1e-6;    ///< Two offsets of a stop are the same stop (R24-8)

    explicit PDFAppEditContentShadingCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::SHADING), parent)
    {
        PDFExpanderCard* section = addSection(tr("Shading"));
        QVBoxLayout* layout = nullptr;
        QWidget* content = PDFAppEditContentCardTools::createColumn(section, &layout);

        m_type = new PDFComboBox(content);
        m_type->setObjectName(QStringLiteral("editContentShadingType"));
        m_type->setAccessibleName(tr("Type"));
        m_type->addItem(tr("Axial"), 2);
        m_type->addItem(tr("Radial"), 3);
        m_typeRow = PDFAppEditContentCardTools::createFieldRow(tr("Type"), m_type, content, COMBO_WIDTH);
        layout->addWidget(m_typeRow);

        m_space = new PDFComboBox(content);
        m_space->setObjectName(QStringLiteral("editContentShadingSpace"));
        m_space->setAccessibleName(tr("Color space"));
        m_spaceRow = PDFAppEditContentCardTools::createFieldRow(tr("Color space"), m_space, content, COMBO_WIDTH);
        layout->addWidget(m_spaceRow);

        // The rows of the stops (a pool: a row is never deleted, the rows a shading does not need are hidden)
        m_stops = new QWidget(content);
        m_stops->setObjectName(QStringLiteral("editContentShadingStops"));
        m_stopsLayout = new QVBoxLayout(m_stops);
        m_stopsLayout->setContentsMargins(0, 0, 0, 0);
        m_stopsLayout->setSpacing(8);
        layout->addWidget(m_stops);

        m_add = new PDFTextLink(tr("Add stop"), content);
        m_add->setObjectName(QStringLiteral("editContentShadingAddStop"));
        layout->addWidget(m_add, 0, Qt::AlignLeft);

        m_extendBefore = new QCheckBox(tr("Extend before the start"), content);
        m_extendBefore->setObjectName(QStringLiteral("editContentShadingExtendBefore"));
        layout->addWidget(m_extendBefore);
        m_extendAfter = new QCheckBox(tr("Extend after the end"), content);
        m_extendAfter->setObjectName(QStringLiteral("editContentShadingExtendAfter"));
        layout->addWidget(m_extendAfter);

        m_note = PDFAppEditContentCardTools::createNote(QString(), content);
        m_note->setObjectName(QStringLiteral("editContentShadingNote"));
        layout->addWidget(m_note);
        section->setContentWidget(content);

        connect(m_type, &PDFComboBox::activated, this, &PDFAppEditContentShadingCard::onTypeActivated);
        connect(m_space, &PDFComboBox::activated, this, &PDFAppEditContentShadingCard::onSpaceActivated);
        connect(m_add, &PDFTextLink::clicked, this, &PDFAppEditContentShadingCard::onAddClicked);
        connect(m_extendBefore, &QCheckBox::clicked, this, &PDFAppEditContentShadingCard::onExtendClicked);
        connect(m_extendAfter, &QCheckBox::clicked, this, &PDFAppEditContentShadingCard::onExtendClicked);
    }

    virtual void updateCard() override
    {
        const PDFAppEditContentContext* context = getContext();
        const PDFAppEditContentShadingTarget target = PDFAppEditContentShadingTarget::readSelection(context);
        if (!target.isValid())
        {
            return;
        }

        // A shading of the types 1 and 4 - 7 (or one, whose function cannot be read) shows its note only
        const bool isEditable = target.isEditable();
        for (QWidget* widget : { m_typeRow, m_spaceRow, m_stops, static_cast<QWidget*>(m_add), static_cast<QWidget*>(m_extendBefore), static_cast<QWidget*>(m_extendAfter) })
        {
            widget->setVisible(isEditable);
        }

        QString note = tr("Axial and radial shadings with simple color functions are edited here. Mesh shadings (types 4 to 7) can only be moved and transformed.");
        if (isEditable && !target.model.isExact)
        {
            note += QLatin1Char(' ') + tr("The color function of this shading is shown as %Ln color stop(s); the first change writes them as its new function.", nullptr, int(target.model.stops.size()));
        }
        m_note->setText(note);
        if (!isEditable)
        {
            return;
        }

        const PDFContentShadingModel& model = target.model;
        m_type->setCurrentIndex(qMax(0, m_type->findData(model.shadingType)));
        updateSpaces(context->getSession(), model.space);

        // The open stop belongs to its object and is kept by its identity, not by its index (R24-8): another object
        // closes it; a stop added or removed (or such a step undone) - the open stop is followed by its offset (the
        // stops keep their order; a change of the number of the stops changes no other offset), a stop gone closes it
        if (target.node != m_openNode)
        {
            m_openStop.reset();
        }
        else if (m_openStop && model.stops.size() != m_openStopCount)
        {
            std::optional<size_t> found;
            for (size_t i = 0; i < model.stops.size() && !found; ++i)
            {
                // (within the precision, in which the writer of the shading writes an offset)
                found = qAbs(model.stops[i].offset - m_openOffset) <= OFFSET_TOLERANCE ? std::optional<size_t>(i) : std::nullopt;
            }
            m_openStop = found;
        }
        else if (m_openStop && *m_openStop >= model.stops.size())
        {
            m_openStop.reset();
        }
        rememberOpenStop(model);
        updateStops(context->getSession(), target);
        m_extendBefore->setChecked(model.isExtendedBefore);
        m_extendAfter->setChecked(model.isExtendedAfter);
    }

    virtual void commitPendingEdit() override
    {
        // A value typed into a field of the open stop and not confirmed becomes its own command (valueEntered)
        for (const QPointer<PDFDoubleSpinBox>& field : getOpenFields())
        {
            if (field && !PDFDeferredDeletion::isRetired(this))
            {
                field->commitEntry();
            }
        }
    }

    virtual void discardPendingEdit() override
    {
        // The typed text is forgotten: the fields show the values of the stop again
        for (const QPointer<PDFDoubleSpinBox>& field : getOpenFields())
        {
            if (field)
            {
                field->setValue(field->value());
            }
        }
    }

private:
    /// A row of a stop: the swatch, "Stop N %", the components, the remove button; under it the fields of its color
    class StopRow
    {
    public:
        QWidget* row = nullptr;
        PDFColorSwatch* swatch = nullptr;
        PDFLabel* title = nullptr;
        PDFLabel* values = nullptr;
        PDFIconButton* remove = nullptr;
        QWidget* editor = nullptr;                  ///< The fields of the color, shown while the stop is open
        QGridLayout* editorGrid = nullptr;
        std::vector<PDFLabel*> labels;              ///< Per component, created once and only hidden afterwards
        std::vector<PDFDoubleSpinBox*> fields;
        std::vector<double> shownValues;            ///< What each field shows for the stored component
        std::vector<bool> isPercent;
    };

    /// The identity of the open stop in the model shown: its offset and the number of the stops (updateCard)
    void rememberOpenStop(const PDFContentShadingModel& model)
    {
        if (m_openStop && *m_openStop < model.stops.size())
        {
            m_openOffset = model.stops[*m_openStop].offset;
            m_openStopCount = model.stops.size();
        }
    }

    /// The fields of the open stop (for the commit and the discard of a pending value)
    std::vector<QPointer<PDFDoubleSpinBox>> getOpenFields() const
    {
        std::vector<QPointer<PDFDoubleSpinBox>> fields;
        if (m_openStop && *m_openStop < m_rows.size())
        {
            for (PDFDoubleSpinBox* field : m_rows[*m_openStop].fields)
            {
                fields.emplace_back(field);
            }
        }
        return fields;
    }

    /// The merge key of the entries of one field of one stop (one step of Undo for a continuous change of it)
    static quint64 getFieldMergeKey(size_t stop, size_t component)
    {
        return (quint64(stop) << 8) | quint64(component & 0xFF) | (quint64(1) << 42);
    }

    void updateSpaces(const PDFContentEditSession* session, const PDFContentColorSpace& current)
    {
        // The targets of PDFContentColorConverter (the device spaces, CalGray, CalRGB and the ICCBased spaces of the
        // document: contract 10, the command); a space of the shading, which is no target, is shown as the current one
        std::vector<PDFContentColorSpace> spaces;
        const PDFContentColorSpaceList list = PDFContentColorSpaces::list(session);
        for (const std::vector<PDFContentColorSpace>* group : { &list.device, &list.profiles })
        {
            for (const PDFContentColorSpace& space : *group)
            {
                if (PDFContentColorConverter::isTarget(space))
                {
                    spaces.push_back(space);
                }
            }
        }

        int currentIndex = -1;
        for (size_t i = 0; i < spaces.size() && currentIndex < 0; ++i)
        {
            if (spaces[i].isEqual(current))
            {
                currentIndex = int(i);
            }
        }
        if (currentIndex < 0)
        {
            spaces.insert(spaces.begin(), current);
            currentIndex = 0;
        }

        m_spaces = std::move(spaces);
        m_space->clear();
        for (size_t i = 0; i < m_spaces.size(); ++i)
        {
            m_space->addItem(m_spaces[i].label, int(i));
        }
        m_space->setCurrentIndex(currentIndex);
    }

    void updateStops(const PDFContentEditSession* session, const PDFAppEditContentShadingTarget& target)
    {
        const PDFContentShadingModel& model = target.model;
        while (m_rows.size() < model.stops.size())
        {
            m_rows.push_back(createStopRow());
        }

        const bool canRemove = model.stops.size() > 2;
        for (size_t i = 0; i < m_rows.size(); ++i)
        {
            StopRow& row = m_rows[i];
            const bool isShown = i < model.stops.size();
            row.row->setVisible(isShown);
            row.editor->setVisible(isShown && m_openStop == i);
            if (!isShown)
            {
                continue;
            }

            const PDFContentShadingStop& stop = model.stops[i];
            const QString offset = PDFAppEditContentCardTools::formatReal(stop.offset * 100.0, 1);
            row.title->setText(tr("Stop %1 %").arg(offset));
            row.values->setText(PDFAppEditContentShadingModels::getComponentsText(stop));
            row.swatch->setColor(PDFAppEditContentShadingModels::getDisplayColor(session, model, i, target.intent));
            row.swatch->setToolTip(tr("Color of the stop %1 %").arg(offset));
            row.swatch->setAccessibleName(tr("Color of the stop %1 %").arg(offset));
            row.remove->setEnabled(canRemove);
            row.remove->setAccessibleName(tr("Remove the stop %1 %").arg(offset));
            if (m_openStop == i)
            {
                updateEditor(&row, model.space, stop);
            }
        }
        updateTabOrder();
    }

    /// The fields of the color of the open stop: one per component of the space of the shading (the rule of a paint row:
    /// percent with one decimal for a component 0 ... 1, else the number of the space - Lab in its ranges, the integer of
    /// Indexed); a field, which has the focus, keeps the entry of the user
    void updateEditor(StopRow* row, const PDFContentColorSpace& space, const PDFContentShadingStop& stop)
    {
        const size_t count = std::min({ stop.color.size(), space.components.size(), PDFContentColorSpace::MAXIMUM_COMPONENTS });
        while (row->fields.size() < count)
        {
            const int i = int(row->fields.size());
            PDFLabel* label = new PDFLabel(QString(), PDFThemeFonts::Role::CaptionRegular, PDFThemeColors::TextSecondary, row->editor);
            PDFDoubleSpinBox* field = new PDFDoubleSpinBox(row->editor);
            field->setKeyboardTracking(false);
            field->setTrailingZerosHidden(true);
            field->setObjectName(QStringLiteral("%1Value%2").arg(row->row->objectName()).arg(i));
            label->setBuddy(field);
            row->editorGrid->addWidget(label, i / 2, (i % 2) * 2);
            row->editorGrid->addWidget(field, i / 2, (i % 2) * 2 + 1);
            row->labels.push_back(label);
            row->fields.push_back(field);
            row->shownValues.push_back(0.0);
            row->isPercent.push_back(true);
            connect(field, &PDFDoubleSpinBox::valueEntered, this, &PDFAppEditContentShadingCard::onStopFieldEntered);
        }

        for (size_t i = 0; i < row->fields.size(); ++i)
        {
            const bool isShown = i < count;
            row->labels[i]->setVisible(isShown);
            row->fields[i]->setVisible(isShown);
            if (!isShown)
            {
                continue;
            }

            const PDFContentColorComponentInfo& info = space.components[i];
            PDFDoubleSpinBox* field = row->fields[i];
            row->labels[i]->setText(info.name);
            field->setAccessibleName(tr("%1 %2", "the stop and the component").arg(row->title->text(), info.name));
            if (field->hasFocus())
            {
                continue;
            }

            const double factor = info.isPercent ? PERCENT : 1.0;
            row->isPercent[i] = info.isPercent;
            field->setDecimals(info.isPercent ? 1 : (info.isInteger ? 0 : 2));
            field->setSingleStep(1.0);
            field->setDisplaySuffix(info.isPercent ? tr("%") : QString());
            field->setRange(info.minimum * factor, info.maximum * factor);
            field->setValue(stop.color[i] * factor);
            field->setMixed(false);
            row->shownValues[i] = field->value();
        }
    }

    /// The Tab order of the rows as they stand (the rows of the stops are created after the controls below them)
    void updateTabOrder()
    {
        QWidget* previous = m_space;
        for (const StopRow& row : m_rows)
        {
            QWidget::setTabOrder(previous, row.swatch);
            previous = row.swatch;
            for (PDFDoubleSpinBox* field : row.fields)
            {
                QWidget::setTabOrder(previous, field);
                previous = field;
            }
            QWidget::setTabOrder(previous, row.remove);
            previous = row.remove;
        }
        QWidget::setTabOrder(previous, m_add);
        QWidget::setTabOrder(m_add, m_extendBefore);
        QWidget::setTabOrder(m_extendBefore, m_extendAfter);
    }

    StopRow createStopRow()
    {
        StopRow row;
        row.row = new QWidget(m_stops);
        QHBoxLayout* layout = new QHBoxLayout(row.row);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(8);

        // The swatch opens the fields of the color of the stop (a click, Space, Enter)
        row.swatch = new PDFColorSwatch(row.row);
        row.swatch->setSelectionBehavior(PDFComponentButton::SelectionBehavior::None);
        row.title = PDFAppEditContentCardTools::createLabel(QString(), PDFThemeFonts::Role::SmallMedium, PDFThemeColors::TextPrimary, row.row);
        row.values = PDFAppEditContentCardTools::createLabel(QString(), PDFThemeFonts::Role::CaptionRegular, PDFThemeColors::TextTertiary, row.row);
        row.values->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        row.remove = new PDFIconButton(QStringLiteral("x"), PDFIconButton::Size::TabClose, row.row);
        row.remove->setToolTip(tr("Remove stop"));
        row.remove->setAccessibleName(tr("Remove stop"));

        row.editor = new QWidget(m_stops);
        row.editorGrid = new QGridLayout(row.editor);
        row.editorGrid->setContentsMargins(STOP_EDITOR_INDENT, 0, 0, 0);
        row.editorGrid->setHorizontalSpacing(8);
        row.editorGrid->setVerticalSpacing(8);
        row.editor->setVisible(false);

        const QString number = QString::number(m_rows.size());
        row.row->setObjectName(QStringLiteral("editContentShadingStop%1").arg(number));
        row.swatch->setObjectName(QStringLiteral("editContentShadingStopSwatch%1").arg(number));
        row.title->setObjectName(QStringLiteral("editContentShadingStopTitle%1").arg(number));
        row.values->setObjectName(QStringLiteral("editContentShadingStopValues%1").arg(number));
        row.remove->setObjectName(QStringLiteral("editContentShadingStopRemove%1").arg(number));
        row.editor->setObjectName(QStringLiteral("editContentShadingStopEditor%1").arg(number));

        layout->addWidget(row.swatch);
        layout->addWidget(row.title);
        layout->addWidget(row.values, 1);
        layout->addWidget(row.remove);
        m_stopsLayout->addWidget(row.row);
        m_stopsLayout->addWidget(row.editor);
        connect(row.remove, &PDFIconButton::clicked, this, &PDFAppEditContentShadingCard::onRemoveClicked);
        connect(row.swatch, &PDFColorSwatch::clicked, this, &PDFAppEditContentShadingCard::onSwatchClicked);
        return row;
    }

    /// The swatch of a stop: its fields open (another stop's close), or close when they are open
    void onSwatchClicked()
    {
        const PDFAppEditContentShadingTarget target = PDFAppEditContentShadingTarget::readSelection(getContext());
        for (size_t i = 0; i < m_rows.size(); ++i)
        {
            if (sender() == m_rows[i].swatch && target.isEditable() && i < target.model.stops.size())
            {
                // A value typed into the fields of the stop open now is not lost
                commitPendingEdit();
                if (PDFDeferredDeletion::isRetired(this))
                {
                    return;
                }
                m_openStop = m_openStop == i ? std::nullopt : std::optional<size_t>(i);
                m_openNode = target.node;
                rememberOpenStop(target.model);
                updateCard();
                return;
            }
        }
    }

    /// A component of the open stop entered: ONE EditShading, merged with the entries of the same field before it
    void onStopFieldEntered(double value)
    {
        if (!m_openStop || *m_openStop >= m_rows.size())
        {
            return;
        }

        const size_t stop = *m_openStop;
        StopRow& row = m_rows[stop];
        const auto it = std::find(row.fields.cbegin(), row.fields.cend(), sender());
        const size_t component = size_t(it - row.fields.cbegin());
        const PDFAppEditContentShadingTarget target = PDFAppEditContentShadingTarget::readSelection(getContext());
        if (!target.isEditable() || target.node != m_openNode || stop >= target.model.stops.size() || component >= row.fields.size() ||
            component >= target.model.stops[stop].color.size() || component >= target.model.space.components.size())
        {
            return;
        }

        // The value the field shows for the stored component (Enter without typing) writes nothing; a percent field
        // gives value / 100 exactly, the other components keep their stored values
        if (value == row.shownValues[component])
        {
            return;
        }
        PDFContentShadingModel model = target.model;
        model.stops[stop].color[component] = row.isPercent[component] ? value / PERCENT : value;
        executeModel(target, model, getFieldMergeKey(stop, component));
    }

    /// Executes ONE EditShading of the selection with a model made from the model read now. A refused command (the
    /// notice of the context says why) changes nothing, so no modelChanged updates the card: the controls show the
    /// document again here (Type, Extend would stay as the user clicked them).
    void executeModel(const PDFAppEditContentShadingTarget& target, const PDFContentShadingModel& model, quint64 mergeKey = 0)
    {
        // The slots of the session run inside and may retire the card
        QPointer<PDFAppEditContentShadingCard> guard(this);
        if (!PDFAppEditContentShadingTarget::execute(getContext(), target, model, mergeKey) && guard && !PDFDeferredDeletion::isRetired(this))
        {
            updateCard();
        }
    }

    void onTypeActivated(int index)
    {
        const PDFAppEditContentShadingTarget target = PDFAppEditContentShadingTarget::readSelection(getContext());
        if (target.isEditable())
        {
            executeModel(target, PDFAppEditContentShadingModels::withType(target.model, m_type->itemData(index).toInt()));
        }
    }

    void onSpaceActivated(int index)
    {
        PDFAppEditContentContext* context = getContext();
        const PDFAppEditContentShadingTarget target = PDFAppEditContentShadingTarget::readSelection(context);
        const int spaceIndex = m_space->itemData(index).toInt();
        if (!target.isEditable() || spaceIndex < 0 || size_t(spaceIndex) >= m_spaces.size() || m_spaces[size_t(spaceIndex)].isEqual(target.model.space))
        {
            return;
        }

        // The stops converted into the chosen space (contract 10: the GUI prepares the model, one step of Undo)
        QString errorText;
        const std::optional<PDFContentShadingModel> model = PDFAppEditContentShadingModels::withSpace(context->getSession(), target.model, m_spaces[size_t(spaceIndex)], target.intent, &errorText);
        if (!model)
        {
            // The combo shows the space of the shading again; the notice says why
            updateCard();
            PDFAppEditContentNoticeRequest notice;
            notice.id = QStringLiteral("shading-space");
            notice.severity = PDFAppEditContentNoticeRequest::Severity::Warning;
            notice.title = tr("The color space of the shading cannot be changed");
            notice.text = errorText.isEmpty() ? tr("The colors of the stops cannot be converted into this color space.") : errorText;
            context->showNotice(notice);
            return;
        }
        executeModel(target, *model);
    }

    void onAddClicked()
    {
        const PDFAppEditContentShadingTarget target = PDFAppEditContentShadingTarget::readSelection(getContext());
        const std::optional<PDFContentShadingModel> model = target.isEditable() ? PDFAppEditContentShadingModels::withStopAdded(target.model) : std::nullopt;
        if (model)
        {
            executeModel(target, *model);
        }
    }

    void onRemoveClicked()
    {
        size_t stop = m_rows.size();
        for (size_t i = 0; i < m_rows.size(); ++i)
        {
            if (sender() == m_rows[i].remove)
            {
                stop = i;
                break;
            }
        }

        const PDFAppEditContentShadingTarget target = PDFAppEditContentShadingTarget::readSelection(getContext());
        const std::optional<PDFContentShadingModel> model = target.isEditable() ? PDFAppEditContentShadingModels::withStopRemoved(target.model, stop) : std::nullopt;
        if (model)
        {
            executeModel(target, *model);
        }
    }

    void onExtendClicked()
    {
        const PDFAppEditContentShadingTarget target = PDFAppEditContentShadingTarget::readSelection(getContext());
        if (!target.isEditable())
        {
            return;
        }

        PDFContentShadingModel model = target.model;
        model.isExtendedBefore = m_extendBefore->isChecked();
        model.isExtendedAfter = m_extendAfter->isChecked();
        executeModel(target, model);
    }

    QWidget* m_typeRow = nullptr;
    PDFComboBox* m_type = nullptr;
    QWidget* m_spaceRow = nullptr;
    PDFComboBox* m_space = nullptr;
    QWidget* m_stops = nullptr;
    QVBoxLayout* m_stopsLayout = nullptr;
    PDFTextLink* m_add = nullptr;
    QCheckBox* m_extendBefore = nullptr;
    QCheckBox* m_extendAfter = nullptr;
    PDFLabel* m_note = nullptr;
    std::vector<StopRow> m_rows;
    std::vector<PDFContentColorSpace> m_spaces;
    std::optional<size_t> m_openStop;           ///< The stop, whose fields are open (decision 2); none: all closed
    PDFContentNodeReference m_openNode;         ///< The object of the open stop (checked against the selection at every use)
    PDFReal m_openOffset = 0.0;                 ///< The offset of the open stop, when the card was updated last
    size_t m_openStopCount = 0;                 ///< The number of the stops then
};

// ---------------------------------------------------------------- entries

/// The card Shading: one selected object with a shading (the frame -shading: right after Selection)
class PDFAppEditContentShadingCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QString::fromLatin1(PDFAppEditContentCardIds::SHADING); }

    virtual bool isShown(const PDFAppEditContentContext* context) const override
    {
        return PDFAppEditContentCardTools::isSelectionStateShown(context) && PDFAppEditContentShadingTarget::readSelection(context).isValid();
    }

    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentShadingCard(context, parent); }
};

void PDFAppEditContentShadingCards::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addCard(std::make_unique<PDFAppEditContentShadingCardEntry>());
}

}   // namespace pdf
