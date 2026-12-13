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

// Edit Content, stage E2, package P22 (text on the canvas): the cards Text and Glyph (zadani_gui.md 4.19; the frames
// -text-caret, -text-properties, -text-wrap, -text-new-box, -text-no-unicode).

#include "pdfappeditcontentcards_text.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttextedit.h"

#include "pdfcomponentsections.h"
#include "pdfcontentcommands_text.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentfonts.h"
#include "pdfcontenttext.h"
#include "pdffluentwidgets.h"

#include <QCheckBox>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace pdf
{

/// The values of the card Text: the state of the characters the card acts on (the selected characters while typing, the
/// character in front of the caret without a selection, every glyph of the selected texts otherwise)
class PDFAppEditContentTextCardValues
{
public:
    PDFAppEditContentMixedValue<QString> fontName;
    PDFAppEditContentMixedValue<double> fontSize;
    PDFAppEditContentMixedValue<double> characterSpacing;
    PDFAppEditContentMixedValue<double> wordSpacing;
    PDFAppEditContentMixedValue<double> horizontalScaling;
    PDFAppEditContentMixedValue<double> rise;
    PDFAppEditContentMixedValue<int> renderingMode;
    PDFAppEditContentMixedValue<double> lineSpacing;
    PDFAppEditContentMixedValue<bool> isWrapped;
    PDFAppEditContentMixedValue<int> alignment;
    QString fontNote;
    QString type3Note;          ///< The text of the note of the disabled rows Rendering and Add to the clipping path
    bool hasType3 = false;
    bool hasText = false;
    bool isChangeable = false;

    void add(const PDFContentTextRangeState& state)
    {
        hasType3 = hasType3 || state.hasType3;
        if (state.glyphCount == 0)
        {
            return;
        }
        addOptional(fontName, state.fontName);
        addOptional(fontSize, state.fontSize);
        addOptional(characterSpacing, state.characterSpacing);
        addOptional(wordSpacing, state.wordSpacing);
        addOptional(horizontalScaling, state.horizontalScaling);
        addOptional(rise, state.rise);
        if (state.renderingMode)
        {
            renderingMode.add(int(*state.renderingMode));
        }
        else
        {
            renderingMode.add(-1);
            renderingMode.add(-2);
        }
    }

    /// A value, which the glyphs do not share, is mixed (the state has no value then)
    template<typename T, typename S>
    static void addOptional(PDFAppEditContentMixedValue<T>& value, const std::optional<S>& state)
    {
        if (state)
        {
            value.add(T(*state));
        }
        else
        {
            // Two different values: Mixed
            value.add(T());
            value.add(T() + T(1));
        }
    }

    static void addOptional(PDFAppEditContentMixedValue<QString>& value, const std::optional<QString>& state)
    {
        if (state)
        {
            value.add(*state);
        }
        else
        {
            value.add(QString());
            value.add(QStringLiteral("\n"));
        }
    }
};

/// The card Text (zadani_gui.md 4.19; the rows of the frames: the font and its size, the note of the font, Line spacing,
/// Character spacing; expanded Word spacing, Horizontal scale, Rise, Rendering, Add to the clipping path; then Wrap text, its
/// note and Alignment while wrapping is on - the frames win over the order of the plan, coordinator 2026-11-28 items 8, 9)
class PDFAppEditContentTextCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentTextCard)

public:
    explicit PDFAppEditContentTextCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::TEXT), parent)
    {
        m_section = addSection(tr("Text"));
        QVBoxLayout* layout = nullptr;
        m_content = PDFAppEditContentCardTools::createColumn(m_section, &layout);

        // The font and its size
        QWidget* fontRow = new QWidget(m_content);
        QHBoxLayout* fontLayout = new QHBoxLayout(fontRow);
        fontLayout->setContentsMargins(0, 0, 0, 0);
        fontLayout->setSpacing(8);
        m_font = new PDFComboBox(fontRow);
        m_font->setObjectName(QStringLiteral("editContentTextFont"));
        m_font->setAccessibleName(tr("Font"));
        m_size = createField(fontRow, 0.5, 1000.0, 1, 0.5, tr("pt"));
        m_size->setObjectName(QStringLiteral("editContentTextSize"));
        m_size->setAccessibleName(tr("Font size"));
        m_size->setFixedWidth(84);
        fontLayout->addWidget(m_font, 1);
        fontLayout->addWidget(m_size);
        layout->addWidget(fontRow);
        m_fontNote = PDFAppEditContentCardTools::createNote(QString(), m_content);
        m_fontNote->setObjectName(QStringLiteral("editContentTextFontNote"));
        layout->addWidget(m_fontNote);

        // Line spacing: TL of the text and the distance of its base lines (SetTextProperties, PDFContentTextProperties::leading)
        m_lineSpacing = createField(m_content, 0.1, 10000.0, 1, 0.5, tr("pt"));
        m_lineSpacing->setObjectName(QStringLiteral("editContentTextLineSpacing"));
        m_lineSpacing->setAccessibleName(tr("Line spacing"));
        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Line spacing"), m_lineSpacing, m_content));
        m_characterSpacing = createField(m_content, -1000.0, 1000.0, 2, 0.1, tr("pt"));
        m_characterSpacing->setObjectName(QStringLiteral("editContentTextCharacterSpacing"));
        layout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Character spacing"), m_characterSpacing, m_content));

        // The rows of the expanded card (shown by the state of the section; they stand before Wrap text, as the frames draw)
        m_expandedRows = PDFAppEditContentCardTools::createColumn(m_content, nullptr);
        QVBoxLayout* expandedLayout = qobject_cast<QVBoxLayout*>(m_expandedRows->layout());
        m_wordSpacing = createField(m_expandedRows, -1000.0, 1000.0, 2, 0.1, tr("pt"));
        m_wordSpacing->setObjectName(QStringLiteral("editContentTextWordSpacing"));
        m_horizontalScaling = createField(m_expandedRows, 1.0, 1000.0, 0, 1.0, tr("%"));
        m_horizontalScaling->setObjectName(QStringLiteral("editContentTextHorizontalScale"));
        m_rise = createField(m_expandedRows, -1000.0, 1000.0, 2, 0.1, tr("pt"));
        m_rise->setObjectName(QStringLiteral("editContentTextRise"));
        m_rendering = new PDFComboBox(m_expandedRows);
        m_rendering->setObjectName(QStringLiteral("editContentTextRendering"));
        m_rendering->setCompact(true);
        m_rendering->addItem(tr("Fill"));
        m_rendering->addItem(tr("Stroke"));
        m_rendering->addItem(tr("Fill and stroke"));
        m_rendering->addItem(tr("Invisible"));
        m_clip = new QCheckBox(tr("Add to the clipping path"), m_expandedRows);
        m_clip->setObjectName(QStringLiteral("editContentTextClip"));
        // The text of the note follows the state (updateCard): a text, which exists, or a new text before its first character
        m_type3Note = PDFAppEditContentCardTools::createNote(QString(), m_expandedRows);
        m_type3Note->setObjectName(QStringLiteral("editContentTextType3Note"));
        if (expandedLayout)
        {
            expandedLayout->setContentsMargins(0, 0, 0, 0);
            expandedLayout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Word spacing"), m_wordSpacing, m_expandedRows));
            expandedLayout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Horizontal scale"), m_horizontalScaling, m_expandedRows));
            expandedLayout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Rise"), m_rise, m_expandedRows));
            expandedLayout->addWidget(PDFAppEditContentCardTools::createFieldRow(tr("Rendering"), m_rendering, m_expandedRows, 150));
            expandedLayout->addWidget(m_clip);
            expandedLayout->addWidget(m_type3Note);
        }
        layout->addWidget(m_expandedRows);

        // Wrap text, its note, Alignment (only while wrapping is on: frames -text-new-box, -text-wrap)
        m_wrap = new QCheckBox(tr("Wrap text"), m_content);
        m_wrap->setObjectName(QStringLiteral("editContentTextWrap"));
        layout->addWidget(m_wrap);
        m_wrapNote = PDFAppEditContentCardTools::createNote(QString(), m_content);
        m_wrapNote->setObjectName(QStringLiteral("editContentTextWrapNote"));
        layout->addWidget(m_wrapNote);
        m_alignment = new PDFSegmentedControl(m_content);
        m_alignment->setObjectName(QStringLiteral("editContentTextAlignment"));
        // The segments are named by the buttons of the frame (tb-Align left, tb-Center, tb-Align right)
        m_alignment->addSegment(QString(), QStringLiteral("align-left"), QStringLiteral("editContentTextAlignLeft"));
        m_alignment->addSegment(QString(), QStringLiteral("text-align-center"), QStringLiteral("editContentTextAlignCenter"));
        m_alignment->addSegment(QString(), QStringLiteral("text-align-right"), QStringLiteral("editContentTextAlignRight"));
        m_alignment->setSegmentToolTip(0, tr("Align left"));
        m_alignment->setSegmentToolTip(1, tr("Center"));
        m_alignment->setSegmentToolTip(2, tr("Align right"));
        m_alignment->setAccessibleName(tr("Alignment"));
        m_alignmentRow = PDFAppEditContentCardTools::createFieldRow(tr("Alignment"), m_alignment, m_content, 120);
        layout->addWidget(m_alignmentRow);

        m_section->setContentWidget(m_content);

        // The section is expandable: an empty widget as its expanded part, the rows above follow its state
        QWidget* expandedMarker = new QWidget(m_section);
        expandedMarker->setFixedHeight(0);
        m_section->setExpandedWidget(expandedMarker);
        m_expandedRows->setVisible(m_section->isExpanded());

        connect(m_section, &PDFExpanderCard::expandedChanged, this, &PDFAppEditContentTextCard::onExpandedChanged);
        connect(m_font, &PDFComboBox::activated, this, &PDFAppEditContentTextCard::onFontActivated);
        connect(m_size, &PDFDoubleSpinBox::valueEntered, this, &PDFAppEditContentTextCard::onSizeEntered);
        connect(m_lineSpacing, &PDFDoubleSpinBox::valueEntered, this, &PDFAppEditContentTextCard::onLineSpacingEntered);
        connect(m_characterSpacing, &PDFDoubleSpinBox::valueEntered, this, &PDFAppEditContentTextCard::onCharacterSpacingEntered);
        connect(m_wordSpacing, &PDFDoubleSpinBox::valueEntered, this, &PDFAppEditContentTextCard::onWordSpacingEntered);
        connect(m_horizontalScaling, &PDFDoubleSpinBox::valueEntered, this, &PDFAppEditContentTextCard::onHorizontalScalingEntered);
        connect(m_rise, &PDFDoubleSpinBox::valueEntered, this, &PDFAppEditContentTextCard::onRiseEntered);
        connect(m_rendering, &PDFComboBox::activated, this, &PDFAppEditContentTextCard::onRenderingActivated);
        connect(m_clip, &QCheckBox::clicked, this, &PDFAppEditContentTextCard::onClipClicked);
        connect(m_wrap, &QCheckBox::clicked, this, &PDFAppEditContentTextCard::onWrapClicked);
        connect(m_alignment, &PDFSegmentedControl::currentIndexChanged, this, &PDFAppEditContentTextCard::onAlignmentChanged);

        // The characters of typing change without a change of the selection: the card reads them again from the event loop,
        // once per turn (R10-12: a key with auto-repeat emits many times)
        if (PDFAppEditContentTextEditor* editor = PDFAppEditContentTextEditor::get(context))
        {
            PDFDeferredDeletion::connect(editor, &PDFAppEditContentTextEditor::stateChanged, this, &PDFAppEditContentTextCard::onEditorChanged);
        }

        // The families of the system: filled once, again when the fonts of the application change (R10-12)
        if (QGuiApplication* application = qGuiApp)
        {
            PDFDeferredDeletion::connect(application, &QGuiApplication::fontDatabaseChanged, this, &PDFAppEditContentTextCard::onFontDatabaseChanged);
        }
    }

    virtual void updateCard() override
    {
        PDFAppEditContentContext* context = getContext();
        m_isUpdateQueued = false;
        if (!context || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }

        m_isUpdating = true;
        const PDFAppEditContentTextCardValues values = readValues();
        m_content->setEnabled(values.isChangeable);

        // The font: the font of the characters first, then the families of the system (a new text is written in a fallback
        // font of the family: an embedded subset of it, or a Type 3 font of its outlines, when its face cannot be embedded).
        // R10-12: the families are filled once, the first row follows the text.
        m_font->setMixed(false);
        const QString fontName = values.fontName.getValue().value_or(QString());
        if (m_font->count() == 0 || m_isFamiliesStale)
        {
            m_isFamiliesStale = false;
            m_families = QFontDatabase::families();
            m_font->clear();
            m_font->addItem(QString(), QString());
            for (const QString& family : m_families)
            {
                m_font->addItem(family, family);
            }
        }
        m_font->setItemText(0, fontName.isEmpty() ? tr("Font") : fontName);
        m_font->setCurrentIndex(0);
        m_font->setMixed(values.fontName.isMixed());

        setValue(m_size, values.fontSize);
        setValue(m_lineSpacing, values.lineSpacing);
        setValue(m_characterSpacing, values.characterSpacing);
        setValue(m_wordSpacing, values.wordSpacing);
        setValue(m_horizontalScaling, values.horizontalScaling);
        setValue(m_rise, values.rise);
        m_fontNote->setText(values.fontNote);
        m_fontNote->setVisible(!values.fontNote.isEmpty());

        const int mode = values.renderingMode.getValue().value_or(0);
        const auto [paintIndex, isClipping] = PDFAppEditContentTextCards::getRenderingRow(TextRenderingMode(std::clamp(mode, 0, 7)));
        m_rendering->setMixed(false);
        m_rendering->setCurrentIndex(paintIndex);
        m_rendering->setMixed(values.renderingMode.isMixed() || mode < 0);
        m_clip->setTristate(values.renderingMode.isMixed());
        m_clip->setCheckState(values.renderingMode.isMixed() ? Qt::PartiallyChecked : (isClipping ? Qt::Checked : Qt::Unchecked));

        // A glyph in a Type 3 font: it cannot be stroked or added to the clipping path (ISO 32000-2, 9.3.6), so the command
        // refuses every rendering mode for the range - disabled with the reason (a text, which exists, or a new text)
        m_rendering->setEnabled(!values.hasType3);
        m_clip->setEnabled(!values.hasType3);
        m_type3Note->setText(values.type3Note);
        m_type3Note->setVisible(values.hasType3);

        const bool isWrapped = values.isWrapped.getValue().value_or(false) && !values.isWrapped.isMixed();
        m_wrap->setTristate(values.isWrapped.isMixed());
        m_wrap->setCheckState(values.isWrapped.isMixed() ? Qt::PartiallyChecked : (isWrapped ? Qt::Checked : Qt::Unchecked));
        m_wrapNote->setText(isWrapped ? tr("Lines are re-wrapped to the width of the block.") : tr("Lines keep their breaks; typing moves only the rest of the line."));
        m_alignmentRow->setVisible(isWrapped);
        m_alignment->setCurrentIndex(std::clamp(values.alignment.getValue().value_or(0), 0, 2));
        m_isUpdating = false;
    }

    virtual void commitPendingEdit() override
    {
        // A value typed and not confirmed becomes its own command (valueEntered of the field); a field may go with it
        const std::vector<QPointer<PDFDoubleSpinBox>> fields = { m_size, m_lineSpacing, m_characterSpacing, m_wordSpacing, m_horizontalScaling, m_rise };
        for (const QPointer<PDFDoubleSpinBox>& field : fields)
        {
            if (field && !PDFDeferredDeletion::isRetired(this))
            {
                field->commitEntry();
            }
        }
    }

    virtual void discardPendingEdit() override
    {
        // R10-11: the value shown last comes back (the typed text would be interpreted as the value by value() and entered
        // later, when the focus leaves the field, for another target)
        const bool isUpdating = std::exchange(m_isUpdating, true);
        for (PDFDoubleSpinBox* field : { m_size.data(), m_lineSpacing.data(), m_characterSpacing.data(), m_wordSpacing.data(), m_horizontalScaling.data(), m_rise.data() })
        {
            if (field)
            {
                const QVariant shown = field->property(SHOWN_VALUE_PROPERTY);
                field->setValue(shown.isValid() ? shown.toDouble() : field->value());
            }
        }
        m_isUpdating = isUpdating;
    }

private:
    static PDFDoubleSpinBox* createField(QWidget* parent, double minimum, double maximum, int decimals, double step, const QString& suffix)
    {
        PDFDoubleSpinBox* field = new PDFDoubleSpinBox(parent);
        field->setRange(minimum, maximum);
        field->setDecimals(decimals);
        field->setSingleStep(step);
        field->setDisplaySuffix(suffix);
        field->setTrailingZerosHidden(true);
        return field;
    }

    /// The value a field shows (discardPendingEdit gives it back)
    static constexpr const char* SHOWN_VALUE_PROPERTY = "editContentShownValue";

    static void setValue(PDFDoubleSpinBox* field, const PDFAppEditContentMixedValue<double>& value)
    {
        if (!field || field->hasFocus())
        {
            return;
        }
        field->setValue(value.getValue().value_or(0.0));
        field->setProperty(SHOWN_VALUE_PROPERTY, field->value());
        field->setMixed(value.isMixed());
    }

    /// The state the card shows (see PDFAppEditContentTextCardValues)
    PDFAppEditContentTextCardValues readValues() const
    {
        PDFAppEditContentTextCardValues values;
        values.type3Note = getType3Note();
        const PDFAppEditContentContext* context = getContext();
        const PDFAppEditContentTextEditor* editor = PDFAppEditContentTextEditor::get(context);
        if (!context)
        {
            return values;
        }

        if (editor && editor->isNewTextPending() && !editor->isTyping())
        {
            // R10 item 14 (frame -text-new-box): a new text before its first character - the properties the character gets.
            // Its glyphs are in an embedded subset, when the system font of its family can be embedded, else in a Type 3
            // font (the provider keeps the answer of a request: a lookup after the first update)
            const QString family = editor->getNewTextFamily();
            PDFContentFontRequest request;
            request.family = family;
            PDFContentFontProvider* provider = context->getSession() ? context->getSession()->getFontProvider() : nullptr;
            PDFContentTextRangeState state;
            state.glyphCount = 1;
            state.fontName = family;
            state.fontSize = editor->getNewTextFontSize();
            state.characterSpacing = 0.0;
            state.wordSpacing = 0.0;
            state.horizontalScaling = 100.0;
            state.rise = 0.0;
            state.renderingMode = TextRenderingMode::Fill;
            state.hasType3 = !provider || !provider->isEmbeddable(request);
            values.add(state);
            values.type3Note = getNewTextType3Note(family);
            addPending(&values, editor->getPendingProperties());
            const PDFContentTextProperties& pending = editor->getPendingProperties();
            values.lineSpacing.add(pending.leading.value_or(1.2 * editor->getNewTextFontSize()));
            const PDFContentTextWrapOptions wrap = editor->getNewTextWrap();
            values.isWrapped.add(wrap.isEnabled);
            values.alignment.add(int(wrap.alignment));
            values.fontNote = tr("System font · embedded as a subset when the changes are applied.");
            values.hasText = true;
            values.isChangeable = context->isEditingAllowed();
            return values;
        }

        if (editor && editor->isTyping())
        {
            // Typing: the selected characters, without a selection the character in front of the caret
            const PDFContentTextModel& model = editor->getModel();
            const auto [first, count] = editor->getSelection();
            size_t rangeFirst = first;
            size_t rangeCount = count;
            if (count == 0)
            {
                rangeFirst = first > 0 ? first - 1 : 0;
                rangeCount = 1;
            }
            values.add(model.getRangeState(rangeFirst, rangeCount));
            addPending(&values, editor->getPendingProperties());
            addText(&values, model, editor->getWrap(editor->getTextNode()));
            values.isChangeable = context->isEditingAllowed() && context->isNodeChangeable(editor->getTextNode());
            return values;
        }

        // The selected texts as wholes (at most PDFAppEditContentCardTools::MAXIMUM_INSPECTED_NODES; the command takes all)
        bool isTruncated = false;
        bool isChangeable = false;
        const std::vector<PDFAppEditContentCardTools::SelectedNode> nodes = PDFAppEditContentCardTools::getInspectedNodes(context, &isTruncated, &isChangeable);
        for (const PDFAppEditContentCardTools::SelectedNode& node : nodes)
        {
            if (node.node && node.node->getKind() == PDFContentNodeKind::TextObject)
            {
                const PDFContentTextModel model = PDFContentTextCommands::getModel(context->getSession(), node.reference);
                values.add(model.getRangeState(0, model.getItemCount()));
                addText(&values, model, editor ? editor->getWrap(node.reference) : PDFContentTextWrapOptions());
            }
        }
        if (isTruncated)
        {
            values.fontSize.add(-1.0);
        }
        values.isChangeable = isChangeable && context->isEditingAllowed();
        return values;
    }

    /// The note of the disabled rows Rendering and Add to the clipping path for a text, which exists: true for every
    /// reason a text is in a Type 3 font (a font of the document, a text of an earlier version, a face, which cannot be
    /// embedded with TrueType outlines). The reasons of a new text are examples; the last two cover the others of the
    /// fonts of a session (a face the subsetter refuses - a damaged glyph, a hinting table too large -, and the limit
    /// of the faces in use).
    static QString getType3Note()
    {
        return tr("This text, or a part of it, uses a Type 3 font, whose glyphs are drawn as small pictures: it cannot be stroked or added to the clipping path, so Rendering and Add to the clipping path are not available. A new text gets such a font, when its system font cannot be embedded with TrueType outlines (for example a font with other outlines, a variable font, a bold or italic style the family does not have, a font this tool cannot read, or too many different fonts in one session). Convert to Paths gives it an outline.");
    }

    /// The note of the disabled rows for a new text before its first character in \p family, which cannot be embedded
    /// (the reasons are examples, as in getType3Note)
    static QString getNewTextType3Note(const QString& family)
    {
        return tr("%1 cannot be embedded with TrueType outlines (for example a font with other outlines, a variable font, a font whose license forbids it, a font this tool cannot read, or too many different fonts in one session), so a text in it is written in a Type 3 font or in another font of this computer. The glyphs of a Type 3 font are drawn as small pictures: such a text cannot be stroked or added to the clipping path, so Rendering and Add to the clipping path are not available.").arg(family);
    }

    /// The pending properties of the next typed character are shown as its values
    static void addPending(PDFAppEditContentTextCardValues* values, const PDFContentTextProperties& pending)
    {
        if (pending.fontSize) { values->fontSize = PDFAppEditContentMixedValue<double>(); values->fontSize.add(*pending.fontSize); }
        if (pending.characterSpacing) { values->characterSpacing = PDFAppEditContentMixedValue<double>(); values->characterSpacing.add(*pending.characterSpacing); }
        if (pending.wordSpacing) { values->wordSpacing = PDFAppEditContentMixedValue<double>(); values->wordSpacing.add(*pending.wordSpacing); }
        if (pending.horizontalScaling) { values->horizontalScaling = PDFAppEditContentMixedValue<double>(); values->horizontalScaling.add(*pending.horizontalScaling); }
        if (pending.rise) { values->rise = PDFAppEditContentMixedValue<double>(); values->rise.add(*pending.rise); }
        if (pending.renderingMode) { values->renderingMode = PDFAppEditContentMixedValue<int>(); values->renderingMode.add(int(*pending.renderingMode)); }
        if (pending.font) { values->fontName = PDFAppEditContentMixedValue<QString>(); values->fontName.add(pending.font->family); }
    }

    /// The values of the whole text (the line spacing, the wrap, the note of the font)
    static void addText(PDFAppEditContentTextCardValues* values, const PDFContentTextModel& model, const PDFContentTextWrapOptions& wrap)
    {
        // The line spacing in the unit, which the command sets (TL, unscaled text space units)
        const std::optional<PDFReal> lineSpacing = PDFAppEditContentTextCards::getLinePitch(model);
        const PDFContentTextRangeState state = model.getRangeState(0, model.getItemCount());
        values->lineSpacing.add(lineSpacing.value_or(1.2 * state.fontSize.value_or(0.0)));
        values->isWrapped.add(wrap.isEnabled);
        values->alignment.add(int(wrap.alignment));
        const QString note = PDFAppEditContentTextCards::getFontNote(model);
        values->fontNote = values->hasText && values->fontNote != note ? QString() : note;
        // hasType3 is not taken from the whole text: the card acts on the characters of the range it added (typing: the
        // selected characters or the one in front of the caret), and SetTextProperties refuses a rendering mode only for
        // a range with a glyph in a Type 3 font
        values->hasText = true;
    }

    void apply(const PDFContentTextProperties& properties)
    {
        if (m_isUpdating)
        {
            return;
        }
        if (PDFAppEditContentTextEditor* editor = PDFAppEditContentTextEditor::get(getContext()))
        {
            editor->setProperties(properties);
        }
    }

    void onExpandedChanged(bool isExpanded)
    {
        m_expandedRows->setVisible(isExpanded);
    }

    void onEditorChanged()
    {
        // One update per turn of the event loop (R10-12)
        if (m_isUpdateQueued || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }
        m_isUpdateQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppEditContentTextCard::onQueuedUpdate, Qt::QueuedConnection);
    }

    void onQueuedUpdate()
    {
        if (m_isUpdateQueued)
        {
            updateCard();
        }
    }

    void onFontDatabaseChanged()
    {
        m_isFamiliesStale = true;
        onEditorChanged();
    }

    void onFontActivated(int index)
    {
        const QString family = index > 0 ? m_font->itemData(index).toString() : QString();
        if (!family.isEmpty())
        {
            PDFContentTextProperties properties;
            PDFContentFontRequest font;
            font.family = family;
            properties.font = font;
            apply(properties);
        }
    }

    void onSizeEntered(double value)
    {
        PDFContentTextProperties properties;
        properties.fontSize = value;
        apply(properties);
    }

    void onLineSpacingEntered(double value)
    {
        PDFContentTextProperties properties;
        properties.leading = value;
        apply(properties);
    }

    void onCharacterSpacingEntered(double value)
    {
        PDFContentTextProperties properties;
        properties.characterSpacing = value;
        apply(properties);
    }

    void onWordSpacingEntered(double value)
    {
        PDFContentTextProperties properties;
        properties.wordSpacing = value;
        apply(properties);
    }

    void onHorizontalScalingEntered(double value)
    {
        PDFContentTextProperties properties;
        properties.horizontalScaling = value;
        apply(properties);
    }

    void onRiseEntered(double value)
    {
        PDFContentTextProperties properties;
        properties.rise = value;
        apply(properties);
    }

    void onRenderingActivated(int index)
    {
        if (index >= 0)
        {
            PDFContentTextProperties properties;
            properties.renderingMode = PDFAppEditContentTextCards::getRenderingMode(index, m_clip->checkState() == Qt::Checked);
            apply(properties);
        }
    }

    void onClipClicked(bool isChecked)
    {
        PDFContentTextProperties properties;
        properties.renderingMode = PDFAppEditContentTextCards::getRenderingMode(std::max(m_rendering->currentIndex(), m_rendering->getIndexBeforeMixed()), isChecked);
        m_clip->setTristate(false);
        apply(properties);
    }

    void onWrapClicked(bool isChecked)
    {
        if (m_isUpdating)
        {
            return;
        }
        m_wrap->setTristate(false);
        setWrap(isChecked, PDFContentTextAlignment(std::clamp(m_alignment->getCurrentIndex(), 0, 2)));
    }

    void onAlignmentChanged(int index)
    {
        if (!m_isUpdating && index >= 0)
        {
            setWrap(true, PDFContentTextAlignment(std::clamp(index, 0, 2)));
        }
    }

    /// The wrap of the texts. R10-6: each text takes its own width (its wrap width, else its widest line - the editor
    /// decides per text, wrap.width 0); a new block keeps its width
    void setWrap(bool isEnabled, PDFContentTextAlignment alignment)
    {
        PDFAppEditContentTextEditor* editor = PDFAppEditContentTextEditor::get(getContext());
        if (!editor)
        {
            return;
        }

        PDFContentTextWrapOptions wrap;
        wrap.isEnabled = isEnabled;
        wrap.alignment = alignment;
        wrap.width = 0.0;
        editor->setWrap(wrap);
    }

    PDFExpanderCard* m_section = nullptr;
    QWidget* m_content = nullptr;
    QWidget* m_expandedRows = nullptr;
    QPointer<PDFComboBox> m_font;
    QPointer<PDFDoubleSpinBox> m_size;
    PDFLabel* m_fontNote = nullptr;
    QPointer<PDFDoubleSpinBox> m_lineSpacing;
    QPointer<PDFDoubleSpinBox> m_characterSpacing;
    QPointer<PDFDoubleSpinBox> m_wordSpacing;
    QPointer<PDFDoubleSpinBox> m_horizontalScaling;
    QPointer<PDFDoubleSpinBox> m_rise;
    PDFComboBox* m_rendering = nullptr;
    QCheckBox* m_clip = nullptr;
    PDFLabel* m_type3Note = nullptr;
    QCheckBox* m_wrap = nullptr;
    PDFLabel* m_wrapNote = nullptr;
    PDFSegmentedControl* m_alignment = nullptr;
    QWidget* m_alignmentRow = nullptr;
    QStringList m_families;
    bool m_isUpdating = false;
    bool m_isUpdateQueued = false;      ///< onQueuedUpdate is posted (R10-12)
    bool m_isFamiliesStale = false;     ///< The fonts of the application changed: the families are read again
};

/// The card Glyph (frame -text-no-unicode): the Unicode value of one selected glyph without one (SetGlyphUnicode)
class PDFAppEditContentGlyphCard : public PDFAppEditContentCard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentGlyphCard)

public:
    explicit PDFAppEditContentGlyphCard(PDFAppEditContentContext* context, QWidget* parent) :
        PDFAppEditContentCard(context, QLatin1String(PDFAppEditContentCardIds::GLYPH), parent)
    {
        m_section = addSection(tr("Glyph"));
        QVBoxLayout* layout = nullptr;
        m_content = PDFAppEditContentCardTools::createColumn(m_section, &layout);
        layout->setSpacing(4);
        layout->addWidget(PDFAppEditContentCardTools::createLabel(tr("Unicode value"), PDFThemeFonts::Role::SmallMedium, PDFThemeColors::TextSecondary, m_content));
        m_value = new PDFLineEdit(m_content);
        m_value->setObjectName(QStringLiteral("editContentGlyphUnicode"));
        m_value->setAccessibleName(tr("Unicode value"));
        m_value->setMaxLength(32);
        layout->addWidget(m_value);
        // The value belongs to the font (the session replaces its map): every text in this font changes with it
        QWidget* note = PDFAppEditContentCardTools::createNote(tr("Optional. A value typed here is written into the font map (ToUnicode) for every text in this font in the document, so that search and copy find the glyph."), m_content);
        note->setObjectName(QStringLiteral("editContentGlyphNote"));
        layout->addWidget(note);
        m_section->setContentWidget(m_content);

        connect(m_value, &QLineEdit::returnPressed, this, &PDFAppEditContentGlyphCard::onReturnPressed);
    }

    virtual void updateCard() override
    {
        const PDFAppEditContentContext* context = getContext();
        const PDFAppEditContentTextEditor* editor = PDFAppEditContentTextEditor::get(context);
        m_content->setEnabled(editor && editor->isTyping() && context->isEditingAllowed() && context->isNodeChangeable(editor->getTextNode()));
        const std::optional<size_t> glyph = editor ? editor->getSelectedGlyphWithoutUnicode() : std::nullopt;
        const PDFContentNodeReference text = editor ? editor->getTextNode() : PDFContentNodeReference();
        if (!m_value->hasFocus() && (glyph != m_glyph || text != m_text))
        {
            m_value->clear();
        }
        m_glyph = glyph;
        m_text = text;
    }

    virtual void commitPendingEdit() override
    {
        if (!m_value->text().isEmpty())
        {
            commit();
        }
    }

    virtual void discardPendingEdit() override
    {
        m_value->clear();
    }

private:
    void onReturnPressed()
    {
        commit();
    }

    void commit()
    {
        PDFAppEditContentContext* context = getContext();
        const QString value = m_value->text();
        if (!context || !m_glyph || !m_text.isValid() || value.isEmpty() || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }
        const std::optional<size_t> glyph = m_glyph;
        const PDFContentNodeReference text = m_text;
        m_value->clear();
        if (context->isNodeChangeable(text))
        {
            context->execute(PDFContentTextCommands::createSetGlyphUnicode(text, *glyph, value));
        }
    }

    PDFExpanderCard* m_section = nullptr;
    QWidget* m_content = nullptr;
    PDFLineEdit* m_value = nullptr;
    std::optional<size_t> m_glyph;
    PDFContentNodeReference m_text;
};

/// The entry of the card Text: typing, or a text object is selected
class PDFAppEditContentTextCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentCardIds::TEXT); }

    virtual bool isShown(const PDFAppEditContentContext* context) const override
    {
        if (!PDFAppEditContentCardTools::isSelectionStateShown(context))
        {
            return false;
        }
        const PDFAppEditContentTextEditor* editor = PDFAppEditContentTextEditor::get(context);
        if (editor && (editor->isTyping() || editor->isNewTextPending()))
        {
            // R10 item 14: also a new text before its first character (frame -text-new-box)
            return true;
        }
        const PDFContentContainerPointer container = context->getContainer();
        if (!container)
        {
            return false;
        }
        size_t visited = 0;
        for (const PDFContentNodeReference& node : context->getSelection()->getNodes())
        {
            // Bounded: the first MAXIMUM_INSPECTED_NODES selected nodes decide (the stack asks at every change)
            if (++visited > PDFAppEditContentCardTools::MAXIMUM_INSPECTED_NODES)
            {
                break;
            }
            const PDFContentNodePointer pointer = node.container == container->getKey() ? container->getNode(node.node) : PDFContentNodePointer();
            if (pointer && pointer->getKind() == PDFContentNodeKind::TextObject)
            {
                return true;
            }
        }
        return false;
    }

    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentTextCard(context, parent); }
};

/// The entry of the card Glyph: one selected glyph without a Unicode value while typing (the card Text stays,
/// coordinator 2026-11-28 items 4, 15)
class PDFAppEditContentGlyphCardEntry : public PDFAppEditContentCardEntry
{
public:
    virtual QString getId() const override { return QLatin1String(PDFAppEditContentCardIds::GLYPH); }

    virtual bool isShown(const PDFAppEditContentContext* context) const override
    {
        const PDFAppEditContentTextEditor* editor = PDFAppEditContentTextEditor::get(context);
        return PDFAppEditContentCardTools::isSelectionStateShown(context) && editor && editor->getSelectedGlyphWithoutUnicode().has_value();
    }

    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const override { return new PDFAppEditContentGlyphCard(context, parent); }
};

// ---------------------------------------------------------------- PDFAppEditContentTextCards

TextRenderingMode PDFAppEditContentTextCards::getRenderingMode(int paintIndex, bool isClipping)
{
    const int paint = std::clamp(paintIndex, 0, 3);
    return TextRenderingMode(isClipping ? paint + 4 : paint);
}

std::pair<int, bool> PDFAppEditContentTextCards::getRenderingRow(TextRenderingMode mode)
{
    const int value = std::clamp(int(mode), 0, 7);
    return std::make_pair(value % 4, value >= 4);
}

QString PDFAppEditContentTextCards::getFontNote(const PDFContentTextModel& model)
{
    const std::vector<PDFContentTextRun>& runs = model.getRuns();
    const std::vector<PDFContentTextModelItem>& items = model.getItems();
    if (items.empty() && runs.empty())
    {
        return QString();
    }

    // The glyphs of a fallback font and without a font (each glyph once: one loop over the items)
    int fallbackCount = 0;
    int withoutFontCount = 0;
    bool isEveryRunFallback = !runs.empty();
    bool isEveryRunInvisible = !runs.empty();
    bool isEmbedded = false;
    bool isSubset = false;
    for (const PDFContentTextRun& run : runs)
    {
        isEveryRunFallback = isEveryRunFallback && run.isFallback;
        isEveryRunInvisible = isEveryRunInvisible && run.textState.renderingMode == TextRenderingMode::Invisible;
        const PDFFont* font = run.textState.font.get();
        const bool isRunEmbedded = font && font->getFontDescriptor()->isEmbedded();
        isEmbedded = isEmbedded || isRunEmbedded;

        // R11-16: a subset has the tag of ISO 32000-2, 9.9.2 - six uppercase letters and a plus before the name
        const QByteArray& name = isRunEmbedded ? font->getFontDescriptor()->fontName : QByteArray();
        bool isTagged = name.size() > 7 && name.at(6) == '+';
        for (int i = 0; isTagged && i < 6; ++i)
        {
            isTagged = name.at(i) >= 'A' && name.at(i) <= 'Z';
        }
        isSubset = isSubset || isTagged;
    }
    for (const PDFContentTextModelItem& item : items)
    {
        if (!item.isGlyph())
        {
            continue;
        }
        if (item.isWithoutFont)
        {
            ++withoutFontCount;
        }
        else if (item.run < runs.size() && runs[item.run].isFallback)
        {
            ++fallbackCount;
        }
    }

    if (isEveryRunFallback)
    {
        // A new text (KE.4: the text stays; its fallback fonts are written as an embedded subset of the system font, or as
        // a Type 3 font of its outlines - embedded either way)
        return tr("System font · embedded as a subset when the changes are applied.");
    }
    if (isEveryRunInvisible)
    {
        return tr("Font without outlines, used by OCR. Typed characters stay invisible and searchable.");
    }

    const QString base = isSubset ? tr("Embedded subset") : (isEmbedded ? tr("Embedded font") : tr("Font of this computer, not embedded"));
    if (withoutFontCount > 0)
    {
        return tr("%1 · %Ln character(s) has no font.", nullptr, withoutFontCount).arg(base);
    }
    if (fallbackCount > 0)
    {
        return tr("%1 · %Ln character(s) uses the fallback font.", nullptr, fallbackCount).arg(base);
    }
    return tr("%1. A character the font lacks is written with a fallback font.").arg(base);
}

std::optional<PDFReal> PDFAppEditContentTextCards::getLineSpacing(const PDFContentTextModel& model)
{
    const std::vector<PDFContentTextLine>& lines = model.getLines();
    if (lines.size() < 2)
    {
        return std::nullopt;
    }

    // The origin of the second line in the line space of the first one, in the default space of the container
    const QTransform first = lines[0].matrix * model.getMatrix();
    const QTransform second = lines[1].matrix * model.getMatrix();
    const QPointF origin = second.map(QPointF(0.0, 0.0));
    const QPointF start = first.map(QPointF(0.0, 0.0));
    const QPointF axis = first.map(QPointF(1.0, 0.0)) - start;
    const qreal axisLength = std::hypot(axis.x(), axis.y());
    if (!(axisLength > 0.0))
    {
        return std::nullopt;
    }

    // The distance of the origin from the base line of the first line (perpendicular to it)
    const QPointF delta = origin - start;
    return std::abs(axis.x() * delta.y() - axis.y() * delta.x()) / axisLength;
}

std::optional<PDFReal> PDFAppEditContentTextCards::getLinePitch(const PDFContentTextModel& model)
{
    const std::vector<PDFContentTextLine>& lines = model.getLines();
    if (lines.empty())
    {
        return std::nullopt;
    }

    if (lines.size() >= 2)
    {
        // The origin of the second line in the line space of the first one: minus its y is the distance (as TL moves T*)
        bool isInvertible = false;
        const QTransform inverse = lines[0].matrix.inverted(&isInvertible);
        if (isInvertible)
        {
            return std::abs((lines[1].matrix * inverse).dy());
        }
        return std::nullopt;
    }

    // One line: what Enter would use (zadani_jadro.md 4.7)
    const std::vector<PDFContentTextModelItem>& items = model.getItems();
    const size_t first = lines.front().firstItem;
    if (first >= items.size() || items[first].run >= model.getRuns().size())
    {
        return std::nullopt;
    }
    const PDFContentTextState& textState = model.getRuns()[items[first].run].textState;
    return textState.leading > 0.0 ? textState.leading : 1.2 * std::abs(textState.fontSize);
}

PDFReal PDFAppEditContentTextCards::getLineWidth(const PDFContentTextModel& model)
{
    PDFReal width = 0.0;
    for (const PDFContentTextLine& line : model.getLines())
    {
        bool isInvertible = false;
        const QTransform toLine = line.matrix.inverted(&isInvertible);
        if (!isInvertible)
        {
            continue;
        }
        QRectF rectangle;
        for (size_t i = line.firstItem; i < line.firstItem + line.itemCount && i < model.getItemCount(); ++i)
        {
            rectangle = rectangle.united(toLine.map(model.getItemQuad(i)).boundingRect());
        }

        // The extent along the base line, measured in the default space of the container
        const QTransform lineToContainer = line.matrix * model.getMatrix();
        const QLineF extent = lineToContainer.map(QLineF(rectangle.left(), 0.0, rectangle.right(), 0.0));
        width = std::max(width, PDFReal(extent.length()));
    }
    return width;
}

void PDFAppEditContentTextCards::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addCard(std::make_unique<PDFAppEditContentTextCardEntry>());
    registry->addCard(std::make_unique<PDFAppEditContentGlyphCardEntry>());
}

}   // namespace pdf
