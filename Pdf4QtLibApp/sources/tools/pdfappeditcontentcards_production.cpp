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

#include "pdfappeditcontentcards_production.h"

#include "pdfaccenthue.h"
#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcards_color.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfapptoolpanelparts.h"
#include "pdfcomponentsections.h"
#include "pdfcontentcommands_color.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentnode.h"
#include "pdfcontentstate.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"

#include <QCheckBox>
#include <QPointer>
#include <QVBoxLayout>

#include <optional>
#include <vector>

namespace pdf
{

// The contract is the head of pdfappeditcontentcards_production.h; the values and the command are contract 3 of
// pdfcontentcommands_color.h (SetProduction). The frame -print-production (expanded) and the main frame edit-content-v2
// (collapsed: "Overprint off · Relative colorimetric").

/// The value of one property of the print production of the inspected objects: a value, Mixed, or Inherited (a form
/// or a pattern cell, which does not set it - contract 3)
template<typename T>
class PDFAppEditContentProductionValue
{
public:
    void add(const T& value, bool isInherited)
    {
        if (!m_isSet)
        {
            m_isSet = true;
            m_value = value;
            m_isInherited = isInherited;
        }
        else if (!(m_value == value) || m_isInherited != isInherited)
        {
            m_isMixed = true;
        }
    }

    bool isSet() const { return m_isSet; }
    bool isMixed() const { return m_isMixed; }
    bool isInherited() const { return m_isSet && !m_isMixed && m_isInherited; }
    const T& getValue() const { return m_value; }

private:
    T m_value = T();
    bool m_isSet = false;
    bool m_isMixed = false;
    bool m_isInherited = false;
};

/// The values the card shows
class PDFAppEditContentProductionValues
{
public:
    PDFAppEditContentProductionValue<bool> overprintFilling;
    PDFAppEditContentProductionValue<bool> overprintStroking;
    PDFAppEditContentProductionValue<PDFInteger> overprintMode;
    PDFAppEditContentProductionValue<QByteArray> intent;
    PDFAppEditContentProductionValue<bool> textKnockout;   ///< Of the texts only
};

/// The card Print production (the frame -print-production)
class PDFAppEditContentProductionCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentProductionCard)

public:
    explicit PDFAppEditContentProductionCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::PRINT_PRODUCTION), parent)
    {
        m_section = addSection(tr("Print production"));
        QVBoxLayout* layout = nullptr;
        QWidget* expanded = PDFAppEditContentCardTools::createColumn(m_section, &layout);

        m_overprintFill = new QCheckBox(tr("Overprint fill"), expanded);
        m_overprintFill->setObjectName(QStringLiteral("editContentOverprintFill"));
        m_overprintStroke = new QCheckBox(tr("Overprint stroke"), expanded);
        m_overprintStroke->setObjectName(QStringLiteral("editContentOverprintStroke"));

        // ISO 32000-2, 8.6.7: the overprint mode 0 - every component of the color replaces the one below; 1 - a component
        // of zero of a CMYK color leaves the one below ("Nonzero only" of the frame)
        m_overprintMode = new PDFComboBox(expanded);
        m_overprintMode->setObjectName(QStringLiteral("editContentOverprintMode"));
        m_overprintMode->setAccessibleName(tr("Overprint mode"));
        m_overprintMode->setCompact(true);
        // qlonglong: PDFInteger is long with GCC, and a QVariant has no constructor of its own for it
        m_overprintMode->addItem(tr("Standard"), qlonglong(0));
        m_overprintMode->addItem(tr("Nonzero only"), qlonglong(1));

        m_intent = new PDFComboBox(expanded);
        m_intent->setObjectName(QStringLiteral("editContentIntent"));
        m_intent->setAccessibleName(tr("Intent"));
        m_intent->setCompact(true);
        for (const QByteArray& name : PDFAppEditContentColorCards::getIntentNames())
        {
            m_intent->addItem(PDFAppEditContentColorCards::getIntentTitle(name), name);
        }

        m_textKnockout = new QCheckBox(tr("Text knockout"), expanded);
        m_textKnockout->setObjectName(QStringLiteral("editContentTextKnockout"));
        for (QCheckBox* check : { m_overprintFill, m_overprintStroke, m_textKnockout })
        {
            check->setTristate(true);
        }

        layout->addWidget(m_overprintFill);
        layout->addWidget(m_overprintStroke);
        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Overprint mode"), m_overprintMode, expanded, 150));
        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Intent"), m_intent, expanded, 176));
        layout->addWidget(m_textKnockout);

        // KE.11: nothing of this is painted on the canvas; Preview (PDFTransparencyRenderer) draws the text knockout
        // always (ISO 32000-2, 9.3.8; UnitTestsTransparencyRenderer, textKnockout) and the overprint, when it is simulated
        PDFAppToolCallout* callout = new PDFAppToolCallout(PDFAccentHue::Blue, QStringLiteral("preview-exact"), tr("Not shown while editing"),
                                                           tr("Overprint and text knockout change how inks mix on paper. Preview in the toolbar shows the text knockout, and the overprint "
                                                              "when Simulate overprint is on."),
                                                           expanded);
        callout->setObjectName(QStringLiteral("editContentProductionCallout"));
        layout->addWidget(callout);

        m_section->setExpandedWidget(expanded);
        m_content = expanded;

        connect(m_overprintFill, &QCheckBox::clicked, this, &PDFAppEditContentProductionCard::onOverprintFillClicked);
        connect(m_overprintStroke, &QCheckBox::clicked, this, &PDFAppEditContentProductionCard::onOverprintStrokeClicked);
        connect(m_textKnockout, &QCheckBox::clicked, this, &PDFAppEditContentProductionCard::onTextKnockoutClicked);
        connect(m_overprintMode, &PDFComboBox::activated, this, &PDFAppEditContentProductionCard::onOverprintModeActivated);
        connect(m_intent, &PDFComboBox::activated, this, &PDFAppEditContentProductionCard::onIntentActivated);
    }

    virtual void updateCard() override
    {
        const PDFAppEditContentContext* context = getContext();
        const PDFContentContainerPointer container = context ? context->getContainer() : nullptr;
        if (!container)
        {
            return;
        }

        // The values of the inspected nodes (bounded); a command takes the whole changeable selection (R7-1, R7-4)
        bool isTruncated = false;
        bool isChangeable = false;
        const std::vector<PDFAppEditContentCardTools::SelectedNode> nodes = PDFAppEditContentCardTools::getInspectedNodes(context, &isTruncated, &isChangeable);
        bool isLeavesTruncated = false;
        const std::vector<PDFContentNodePointer> leaves = PDFAppEditContentCardTools::getLeaves(*container, nodes, &PDFAppEditContentCardTools::isDrawingLeaf, &isLeavesTruncated);
        m_content->setEnabled(isChangeable);

        const PDFAppEditContentProductionValues values = readValues(*container, leaves, isTruncated || isLeavesTruncated);
        m_hasText = values.textKnockout.isSet();

        setCheck(m_overprintFill, values.overprintFilling);
        setCheck(m_overprintStroke, values.overprintStroking);
        setCheck(m_textKnockout, values.textKnockout);

        // The row keeps its place for every selection (frame 12 shows it for a path; zadani_gui.md 4.19 - the controls
        // keep their positions): without a text it is disabled and shows the default of the graphics state (TK true,
        // ISO 32000-2, 8.4.1 Table 51), the tooltip says why (R21-13)
        if (!m_hasText)
        {
            m_textKnockout->setCheckState(Qt::Checked);
        }
        m_textKnockout->setEnabled(m_hasText);
        m_textKnockout->setToolTip(m_hasText ? QString() : tr("Text knockout applies to text only."));
        setCombo(m_overprintMode, values.overprintMode.isMixed(), values.overprintMode.isInherited(), m_overprintMode->findData(qlonglong(values.overprintMode.getValue())));
        setCombo(m_intent, values.intent.isMixed(), values.intent.isInherited(), m_intent->findData(values.intent.getValue()));

        // The summary of the collapsed card (edit-content-v2: "Overprint off · Relative colorimetric")
        const QString mixed = tr("Mixed");
        const QString inherited = tr("Inherited");
        QString overprint;
        if (values.overprintFilling.isMixed() || values.overprintStroking.isMixed() || values.overprintFilling.getValue() != values.overprintStroking.getValue())
        {
            overprint = (values.overprintFilling.isMixed() || values.overprintStroking.isMixed()) ? mixed : tr("on");
        }
        else
        {
            overprint = values.overprintFilling.isInherited() ? inherited : (values.overprintFilling.getValue() ? tr("on") : tr("off"));
        }
        const QString intent = values.intent.isMixed() ? mixed : (values.intent.isInherited() ? inherited : PDFAppEditContentColorCards::getIntentTitle(values.intent.getValue()));
        m_section->setSummaryText(tr("Overprint %1 · %2").arg(overprint, intent));
    }

    /// FX28 (the frame -print-production): any part of the card with the focus says, which overprint is on - the fill
    /// (the frame), the stroke or both (texts without a frame); nothing, when neither is on for all the objects
    virtual QString getFocusStatusText(const QWidget* focused) const override
    {
        const bool isFill = m_overprintFill->checkState() == Qt::Checked;
        const bool isStroke = m_overprintStroke->checkState() == Qt::Checked;
        if (!focused || (!isFill && !isStroke))
        {
            return QString();
        }
        if (isFill && isStroke)
        {
            return tr("Overprint fill and stroke are on · not shown while editing · Preview shows the result");
        }
        return isFill ? tr("Overprint fill is on · not shown while editing · Preview shows the result")
                      : tr("Overprint stroke is on · not shown while editing · Preview shows the result");
    }

private:
    /// The values of the leaves, which draw (contract 3: of the effective override, else of the state; Inherited for a
    /// property a form or a pattern cell does not set). The text knockout of the shows only.
    static PDFAppEditContentProductionValues readValues(const PDFContentContainer& container, const std::vector<PDFContentNodePointer>& leaves, bool isTruncated)
    {
        PDFAppEditContentProductionValues values;
        const bool isForm = container.getKey().kind != PDFContentContainerKey::Kind::Page;
        for (const PDFContentNodePointer& leaf : leaves)
        {
            if (!leaf->getState())
            {
                continue;
            }

            const PDFPageContentProcessorState& state = leaf->getState()->getState();
            const std::optional<PDFContentStateOverride> override = container.getEffectiveOverride(leaf->getId());
            const PDFContentSymbolicState* symbolic = leaf->getSymbolicState().get();

            const PDFContentStateValue* overprintFilling = findOverride(override, PDFContentStateProperty::OverprintFilling);
            const PDFContentStateValue* overprintStroking = findOverride(override, PDFContentStateProperty::OverprintStroking);
            const PDFContentStateValue* overprintMode = findOverride(override, PDFContentStateProperty::OverprintMode);
            values.overprintFilling.add(overprintFilling ? overprintFilling->boolean : state.getOverprintMode().overprintFilling,
                                        isInherited(override, symbolic, isForm, PDFContentStateProperty::OverprintFilling));
            values.overprintStroking.add(overprintStroking ? overprintStroking->boolean : state.getOverprintMode().overprintStroking,
                                         isInherited(override, symbolic, isForm, PDFContentStateProperty::OverprintStroking));
            values.overprintMode.add(overprintMode ? overprintMode->integer : PDFInteger(state.getOverprintMode().overprintMode),
                                     isInherited(override, symbolic, isForm, PDFContentStateProperty::OverprintMode));
            values.intent.add(PDFAppEditContentColorCards::getNodeIntent(*leaf), isInherited(override, symbolic, isForm, PDFContentStateProperty::RenderingIntent));

            if (leaf->getKind() == PDFContentNodeKind::TextShow)
            {
                const PDFContentStateValue* textKnockout = findOverride(override, PDFContentStateProperty::TextKnockout);
                values.textKnockout.add(textKnockout ? textKnockout->boolean : state.getTextKnockout(), isInherited(override, symbolic, isForm, PDFContentStateProperty::TextKnockout));
            }
        }

        if (isTruncated)
        {
            // Not every object was read: no value is claimed to be the value of all of them
            values.overprintFilling.add(!values.overprintFilling.getValue(), false);
            values.overprintStroking.add(!values.overprintStroking.getValue(), false);
            values.overprintMode.add(-1, false);
            values.intent.add(QByteArray(), false);
        }
        return values;
    }

    /// The value of a property in the effective override of a leaf (nullptr: the override does not set it)
    static const PDFContentStateValue* findOverride(const std::optional<PDFContentStateOverride>& override, PDFContentStateProperty property)
    {
        if (!override)
        {
            return nullptr;
        }
        auto it = override->properties.find(property);
        return it != override->properties.cend() ? &it->second : nullptr;
    }

    /// The value of a property of a leaf is Inherited: a form or a pattern cell, no override sets it, the content does not
    /// set it (PDFContentSymbolicState::isInherited)
    static bool isInherited(const std::optional<PDFContentStateOverride>& override, const PDFContentSymbolicState* symbolic, bool isForm, PDFContentStateProperty property)
    {
        return isForm && !findOverride(override, property) && symbolic && symbolic->isInherited(property);
    }

    /// A check box of a value: checked, unchecked, partly checked for Mixed and for Inherited (its tooltip says which)
    static void setCheck(QCheckBox* check, const PDFAppEditContentProductionValue<bool>& value)
    {
        const bool isPartly = value.isMixed() || value.isInherited();
        check->setCheckState(isPartly ? Qt::PartiallyChecked : (value.getValue() ? Qt::Checked : Qt::Unchecked));
        check->setToolTip(value.isMixed() ? tr("Mixed") : (value.isInherited() ? tr("Inherited") : QString()));
        check->setAccessibleDescription(check->toolTip());
        check->setProperty(SHOWN_STATE_PROPERTY, int(check->checkState()));
    }

    /// The property of a check box: the state updateCard showed (a click of a tristate check box changes the state
    /// before the signal)
    static constexpr const char* SHOWN_STATE_PROPERTY = "editContentShownState";

    /// A combo box of a value: the item, Mixed, or "Inherited" where Mixed would stand (the frames-against-the-plan
    /// item 18)
    static void setCombo(PDFComboBox* combo, bool isMixed, bool isInherited, int index)
    {
        combo->setMixed(false);
        combo->setPlaceholderText(isInherited ? tr("Inherited") : QString());
        combo->setCurrentIndex(isInherited ? -1 : index);
        combo->setMixed(isMixed);
    }

    /// SetProduction of the changeable selection (one command, one undo step)
    void setProduction(const PDFContentProduction& production)
    {
        PDFAppEditContentContext* context = getContext();
        const std::vector<PDFContentNodeReference> nodes = PDFAppEditContentCardTools::getReferences(PDFAppEditContentCardTools::getCommandNodes(context));
        if (context && !nodes.empty())
        {
            context->execute(PDFContentColorCommands::createSetProduction(nodes, production));
        }
    }

    /// A click sets the value on for all objects, unless all of them have it on already (then off): the state updateCard
    /// showed decides (checked -> off; unchecked, Mixed, Inherited -> on)
    static bool getClickedValue(const QCheckBox* check)
    {
        return check->property(SHOWN_STATE_PROPERTY).toInt() != int(Qt::Checked);
    }

    void onOverprintFillClicked()
    {
        PDFContentProduction production;
        production.overprintFilling = getClickedValue(m_overprintFill);
        executeCheck(m_overprintFill, *production.overprintFilling, production);
    }

    void onOverprintStrokeClicked()
    {
        PDFContentProduction production;
        production.overprintStroking = getClickedValue(m_overprintStroke);
        executeCheck(m_overprintStroke, *production.overprintStroking, production);
    }

    void onTextKnockoutClicked()
    {
        PDFContentProduction production;
        production.textKnockout = getClickedValue(m_textKnockout);
        executeCheck(m_textKnockout, *production.textKnockout, production);
    }

    void executeCheck(QCheckBox* check, bool value, const PDFContentProduction& production)
    {
        // The check box shows the value of the command; a refused command shows the state of the objects again
        // (updateCard). The command is the last call of the slot: the card may be rebuilt by its change.
        check->setCheckState(value ? Qt::Checked : Qt::Unchecked);
        const QPointer<PDFAppEditContentProductionCard> guard(this);
        PDFAppEditContentContext* context = getContext();
        const std::vector<PDFContentNodeReference> nodes = PDFAppEditContentCardTools::getReferences(PDFAppEditContentCardTools::getCommandNodes(context));
        const bool isApplied = context && !nodes.empty() && context->execute(PDFContentColorCommands::createSetProduction(nodes, production));
        if (!isApplied && guard && !PDFDeferredDeletion::isRetired(guard))
        {
            updateCard();
        }
    }

    void onOverprintModeActivated(int index)
    {
        if (index >= 0)
        {
            PDFContentProduction production;
            production.overprintMode = m_overprintMode->itemData(index).toLongLong();
            setProduction(production);
        }
    }

    void onIntentActivated(int index)
    {
        if (index >= 0)
        {
            PDFContentProduction production;
            production.renderingIntent = m_intent->itemData(index).toByteArray();
            setProduction(production);
        }
    }

    PDFExpanderCard* m_section = nullptr;
    QWidget* m_content = nullptr;
    QCheckBox* m_overprintFill = nullptr;
    QCheckBox* m_overprintStroke = nullptr;
    PDFComboBox* m_overprintMode = nullptr;
    PDFComboBox* m_intent = nullptr;
    QCheckBox* m_textKnockout = nullptr;
    bool m_hasText = false;
};

/// The entry of the card Print production: an object, which draws, is selected (not for the next shape: AddPath writes
/// no print production of its own, stage E3)
class PDFAppEditContentProductionCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentCardIds::PRINT_PRODUCTION); }

    virtual bool isShown(const PDFAppEditContentContext* context) const override
    {
        if (!PDFAppEditContentCardTools::isSelectionStateShown(context) || context->getSelection()->isEmpty())
        {
            return false;
        }

        const PDFContentContainerPointer container = context->getContainer();
        bool isTruncated = false;
        return container && !PDFAppEditContentCardTools::getLeaves(*container, PDFAppEditContentCardTools::getSelectedNodes(context), &PDFAppEditContentCardTools::isDrawingLeaf, &isTruncated).empty();
    }

    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentProductionCard(context, parent); }
};

void PDFAppEditContentProductionCards::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addCard(std::make_unique<PDFAppEditContentProductionCardEntry>());
}

}   // namespace pdf
