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

#include "pdfappocrrecognitioncard.h"
#include "pdfapplocale.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrpagedelegate.h"
#include "pdfappocrprofilemenu.h"
#include "pdfappocrsettingsbinder.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolpanelbuilder.h"
#include "pdfapptoolpanelparts.h"
#include "pdfcomponentdelegates.h"
#include "pdfcomponentpainter.h"
#include "pdfdeferreddeletion.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrengine.h"
#include "pdfthemeiconengine.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QEvent>
#include <QStandardItemModel>
#include <QToolButton>
#include <QVBoxLayout>

#include <limits>

namespace pdf
{

/// Helpers of the Recognition card
class PDFAppOcrRecognitionCardHelper
{
public:
    PDFAppOcrRecognitionCardHelper() = delete;

    /// A field of the card: the label above its control (frame convert-ocr), the label is the
    /// accessible name of the control
    static QWidget* createLabeledField(const QString& label, QWidget* control, QWidget* parent)
    {
        QWidget* field = new QWidget(parent);
        QVBoxLayout* layout = new QVBoxLayout(field);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(6);
        layout->addWidget(new PDFLabel(label, PDFThemeFonts::Role::Body, PDFThemeColors::TextPrimary, field));
        control->setParent(field);
        control->setAccessibleName(label);
        layout->addWidget(control);
        return field;
    }

    /// A field of the card with the label at the leading edge (frame convert-ocr-section-advanced)
    static QWidget* createRowField(const QString& label, QWidget* control, QWidget* parent)
    {
        control->setAccessibleName(label);
        return PDFAppToolCard::createFieldRow(label, control, parent);
    }

    static PDFSpinBox* createSpinBox(const QString& objectName, int minimum, int maximum, int step, QWidget* parent)
    {
        PDFSpinBox* spinBox = new PDFSpinBox(parent);
        spinBox->setObjectName(objectName);
        spinBox->setRange(minimum, maximum);
        spinBox->setSingleStep(step);
        spinBox->setFixedWidth(PDFAppToolCard::FIELD_WIDTH - 40);
        return spinBox;
    }

    /// The lines of a field of a list (one entry per line, the empty ones left out); bounded by the
    /// text of the field
    static QStringList getLines(const QString& text)
    {
        QStringList lines;
        for (const QString& line : text.split(QLatin1Char('\n')))
        {
            const QString trimmed = line.trimmed();
            if (!trimmed.isEmpty())
            {
                lines << trimmed;
            }
        }
        return lines;
    }

    /// Sets a text of a field the user does not edit now
    static void setFieldText(PDFLineEdit* field, const QString& text)
    {
        if (field && !field->hasFocus() && field->text() != text)
        {
            field->setText(text);
        }
    }

    static void setFieldLines(PDFPlainTextEdit* field, const QStringList& lines)
    {
        const QString text = lines.join(QLatin1Char('\n'));
        if (field && !field->hasFocus() && field->toPlainText() != text)
        {
            field->setPlainText(text);
        }
    }

    static void setSpinValue(PDFSpinBox* spinBox, int value)
    {
        if (spinBox && !spinBox->hasFocus() && spinBox->value() != value)
        {
            spinBox->setValue(value);
        }
    }

    /// A layout of the list; with all twelve its number before the description ("3 · Finds columns…")
    static void addLayout(std::vector<PDFAppOcrChoice>* choices, bool isAll, PDFOCRLayout layout, const QString& title, const QString& description, const char* iconName)
    {
        const QString text = isAll ? PDFAppOcrRecognitionCard::tr("%1 · %2").arg(int(layout)).arg(description) : description;
        choices->push_back(PDFAppOcrChoice{ int(layout), title, text, QString::fromLatin1(iconName), QString() });
    }
};

// -------------------------------------------------------------------------
// PDFAppOcrChoiceBox
// -------------------------------------------------------------------------

PDFAppOcrChoiceBox::PDFAppOcrChoiceBox(const QString& objectName, int listWidth, QWidget* parent) :
    BaseClass(parent)
{
    setObjectName(objectName);

    // The rows of the panels of the frames, the chosen one with its check mark
    PDFTileRowDelegate* delegate = new PDFTileRowDelegate(this);
    delegate->setKind(PDFTileRowDelegate::Kind::MenuItem);
    setItemDelegate(delegate);
    view()->setMinimumWidth(listWidth);

    // The combo box is this object: a plain connection; activated is the choice of the user only
    connect(this, &QComboBox::activated, this, &PDFAppOcrChoiceBox::onActivated);
}

PDFAppOcrChoiceBox::~PDFAppOcrChoiceBox() = default;

void PDFAppOcrChoiceBox::setChoices(const std::vector<PDFAppOcrChoice>& choices)
{
    const int value = getValue(std::numeric_limits<int>::min());
    const QSignalBlocker blocker(this);
    clear();
    QStandardItemModel* itemModel = qobject_cast<QStandardItemModel*>(model());
    for (const PDFAppOcrChoice& choice : choices)
    {
        const int index = count();
        if (choice.kind != PDFAppOcrChoice::Kind::Item)
        {
            // A caption or a divider (C-8): no value, not enabled, so neither chosen, nor reached by the arrow keys,
            // by typing or by setValue; drawn as a caption row of the design (a divider as an empty one)
            addItem(choice.kind == PDFAppOcrChoice::Kind::Caption ? choice.title : QString());
            setItemData(index, int(PDFComponentPainter::TileRowKind::Caption), PDFComponentRoles::TileRowKindRole);
            setItemData(index, choice.kind == PDFAppOcrChoice::Kind::Caption ? QStringLiteral("caption") : QStringLiteral("separator"), Qt::AccessibleDescriptionRole);
            if (QStandardItem* item = itemModel ? itemModel->item(index) : nullptr)
            {
                item->setFlags(Qt::NoItemFlags);
            }
            continue;
        }

        addItem(choice.title, choice.value);
        if (!choice.description.isEmpty())
        {
            setItemData(index, choice.description, PDFComponentRoles::SubtitleRole);
            setItemData(index, choice.description, Qt::ToolTipRole);
        }
        if (!choice.tileText.isEmpty())
        {
            setItemData(index, choice.tileText, PDFComponentRoles::TileTextRole);
        }
        else
        {
            setItemData(index, choice.iconName, PDFComponentRoles::IconNameRole);
        }
    }
    setCurrentIndex(findValue(value));
    updateChecks();
}

int PDFAppOcrChoiceBox::getValue(int defaultValue) const
{
    const QVariant value = currentData();
    return value.isValid() ? value.toInt() : defaultValue;
}

bool PDFAppOcrChoiceBox::setValue(int value)
{
    const int index = findValue(value);
    if (index != currentIndex())
    {
        const QSignalBlocker blocker(this);
        setCurrentIndex(index);
    }
    updateChecks();
    return index >= 0;
}

int PDFAppOcrChoiceBox::findValue(int value) const
{
    return findData(value);
}

int PDFAppOcrChoiceBox::getChoiceCount() const
{
    int choices = 0;
    for (int i = 0; i < count(); ++i)
    {
        choices += isDecorationRow(i) ? 0 : 1;
    }
    return choices;
}

bool PDFAppOcrChoiceBox::isDecorationRow(int index) const
{
    return index >= 0 && index < count() && !itemData(index).isValid();
}

PDFAppOcrChoice PDFAppOcrChoice::createCaption(const QString& text)
{
    PDFAppOcrChoice choice;
    choice.title = text;
    choice.kind = Kind::Caption;
    return choice;
}

PDFAppOcrChoice PDFAppOcrChoice::createDivider()
{
    PDFAppOcrChoice choice;
    choice.kind = Kind::Divider;
    return choice;
}

void PDFAppOcrChoiceBox::setToggle(int value, bool isChecked)
{
    for (std::pair<int, bool>& toggle : m_toggles)
    {
        if (toggle.first == value)
        {
            toggle.second = isChecked;
            updateChecks();
            return;
        }
    }
    m_toggles.emplace_back(value, isChecked);
    updateChecks();
}

void PDFAppOcrChoiceBox::onActivated(int index)
{
    const QVariant value = itemData(index);
    updateChecks();
    if (value.isValid())
    {
        Q_EMIT valueChosen(value.toInt());
    }
}

void PDFAppOcrChoiceBox::updateChecks()
{
    // Bounded by the items of the list (at most 13 layouts)
    for (int i = 0; i < count(); ++i)
    {
        if (isDecorationRow(i))
        {
            continue;
        }

        bool isChecked = i == currentIndex();
        const int value = itemData(i).toInt();
        for (const std::pair<int, bool>& toggle : m_toggles)
        {
            if (toggle.first == value)
            {
                isChecked = toggle.second;
            }
        }
        setItemData(i, isChecked ? Qt::Checked : Qt::Unchecked, Qt::CheckStateRole);
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrRecognitionCard
// -------------------------------------------------------------------------

PDFAppOcrRecognitionCard::PDFAppOcrRecognitionCard(PDFAppOcrWorkspace* workspace, QWidget* parent) :
    BaseClass(parent),
    m_workspace(workspace)
{
    setObjectName(QStringLiteral("ocrRecognitionCard"));
    PDFAppOcrSettingsBinder::loadOptions(workspace);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(PDFAppToolPanelBuilder::SECTION_GAP);
    layout->addWidget(new PDFAppToolSectionHeader(tr("Recognition"), QString(), this));

    PDFAppToolCard* card = new PDFAppToolCard(this);
    card->setObjectName(QStringLiteral("ocrRecognitionFields"));
    card->setFieldSpacing();
    layout->addWidget(card);
    QVBoxLayout* cardLayout = card->getBodyLayout();

    m_profileField = new PDFAppOcrProfileField(workspace, card);
    cardLayout->addWidget(m_profileField);
    PDFAppOcrFeatures::apply(m_profileField, PDFAppOcrFeature::ProfileMenu);

    m_models = new PDFAppOcrChoiceBox(QStringLiteral("ocrModels"), LIST_WIDTH, card);
    m_models->setChoices(getModelChoices());
    cardLayout->addWidget(PDFAppOcrRecognitionCardHelper::createLabeledField(tr("Models"), m_models, card));

    m_layout = new PDFAppOcrChoiceBox(QStringLiteral("ocrLayout"), LIST_WIDTH, card);
    m_layout->setChoices(getLayoutChoices(false));
    cardLayout->addWidget(PDFAppOcrRecognitionCardHelper::createLabeledField(tr("Page layout"), m_layout, card));

    m_existingText = new PDFAppOcrChoiceBox(QStringLiteral("ocrExistingText"), LIST_WIDTH, card);
    m_existingText->setChoices(getExistingTextChoices(PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::RegionsMenu)));
    cardLayout->addWidget(PDFAppOcrRecognitionCardHelper::createLabeledField(tr("Pages that already have text"), m_existingText, card));

    m_mixedPages = new PDFAppOcrChoiceBox(QStringLiteral("ocrMixedPages"), MIXED_LIST_WIDTH, card);
    m_mixedPages->setChoices(getMixedPagesChoices());
    cardLayout->addWidget(PDFAppOcrRecognitionCardHelper::createLabeledField(tr("Pages with text and scanned images"), m_mixedPages, card));

    m_note = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, card);
    m_note->setObjectName(QStringLiteral("ocrRecognitionNote"));
    m_note->setTextFormat(Qt::PlainText);
    m_note->setWordWrap(true);
    cardLayout->addWidget(m_note);

    m_error = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextDanger, card);
    m_error->setObjectName(QStringLiteral("ocrRecognitionError"));
    m_error->setTextFormat(Qt::PlainText);
    m_error->setWordWrap(true);
    m_error->hide();
    cardLayout->addWidget(m_error);

    // "Advanced": the header with its hint, collapsed (frame convert-ocr)
    m_advancedButton = new QToolButton(this);
    m_advancedButton->setObjectName(QStringLiteral("ocrAdvanced"));
    m_advancedButton->setText(tr("Advanced"));
    m_advancedButton->setAccessibleName(tr("Advanced"));
    m_advancedButton->setCheckable(true);
    m_advancedButton->setAutoRaise(true);
    m_advancedButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_advancedButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("chevron-right")));
    layout->addWidget(m_advancedButton, 0, Qt::AlignLeading);

    PDFLabel* hint = new PDFLabel(tr("Engine, restrictions, user words and patterns"), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, this);
    hint->setObjectName(QStringLiteral("ocrAdvancedHint"));
    hint->setWordWrap(true);
    layout->addWidget(hint);

    m_advancedContent = new QWidget(this);
    m_advancedContent->setObjectName(QStringLiteral("ocrAdvancedContent"));
    createAdvanced(m_advancedContent);
    m_advancedContent->hide();
    layout->addWidget(m_advancedContent);

    // The controls are children: plain connections
    connect(m_models.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrRecognitionCard::onModelsChosen);
    connect(m_layout.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrRecognitionCard::onLayoutChosen);
    connect(m_existingText.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrRecognitionCard::onExistingTextChosen);
    connect(m_mixedPages.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrRecognitionCard::onMixedPagesChosen);
    connect(m_advancedButton.data(), &QToolButton::toggled, this, &PDFAppOcrRecognitionCard::onAdvancedToggled);

    if (workspace)
    {
        // The workspace and the session are outside of the subtree
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::changed, this, &PDFAppOcrRecognitionCard::onWorkspaceChanged);
        if (PDFOCRDocumentState* state = workspace->getState())
        {
            PDFDeferredDeletion::connect(state->getSession(), &PDFOCRSession::configurationChanged, this, &PDFAppOcrRecognitionCard::onConfigurationChanged);
        }
    }

    updateFromConfiguration();
    updateNote();
}

PDFAppOcrRecognitionCard::~PDFAppOcrRecognitionCard()
{

}

void PDFAppOcrRecognitionCard::createAdvanced(QWidget* parent)
{
    QVBoxLayout* layout = new QVBoxLayout(parent);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(PDFAppToolPanelBuilder::SECTION_GAP);

    // Engine
    layout->addWidget(new PDFAppToolSectionHeader(tr("Engine"), QString(), parent));
    PDFAppToolCard* engineCard = new PDFAppToolCard(parent);
    engineCard->setFieldSpacing();
    layout->addWidget(engineCard);
    QVBoxLayout* engineLayout = engineCard->getBodyLayout();

    engineLayout->addWidget(new PDFLabel(tr("Engine"), PDFThemeFonts::Role::Body, PDFThemeColors::TextPrimary, engineCard));
    m_engine = new PDFLabel(QString(), PDFThemeFonts::Role::Body, PDFThemeColors::TextPrimary, engineCard);
    m_engine->setObjectName(QStringLiteral("ocrEngineName"));
    m_engine->setTextFormat(Qt::PlainText);
    m_engine->setDataText(true);
    engineLayout->addWidget(m_engine);
    m_engineHint = new PDFLabel(tr("The only OCR engine of this installation"), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, engineCard);
    m_engineHint->setObjectName(QStringLiteral("ocrEngineHint"));
    engineLayout->addWidget(m_engineHint);

    m_engineMode = new PDFAppOcrChoiceBox(QStringLiteral("ocrEngineMode"), ENGINE_MODE_LIST_WIDTH, engineCard);
    m_engineMode->setChoices(getEngineModeChoices());
    engineLayout->addWidget(PDFAppOcrRecognitionCardHelper::createLabeledField(tr("Engine mode"), m_engineMode, engineCard));

    // The bounds of PDFOCRConfiguration::validate (review threshold 0 - 100, workers 1 -
    // MaximumWorkerCount, memory at least 64 MB and at most MaximumMemoryBudget, page time limit
    // 0 - MaximumPageTimeoutSeconds)
    m_reviewThreshold = PDFAppOcrRecognitionCardHelper::createSpinBox(QStringLiteral("ocrReviewThreshold"), 0, 100, 1, engineCard);
    m_reviewThreshold->setDisplaySuffix(tr("/100"));
    engineLayout->addWidget(PDFAppOcrRecognitionCardHelper::createRowField(tr("Review threshold"), m_reviewThreshold, engineCard));

    m_workers = PDFAppOcrRecognitionCardHelper::createSpinBox(QStringLiteral("ocrWorkers"), 1, PDFOCRConfiguration::MaximumWorkerCount, 1, engineCard);
    engineLayout->addWidget(PDFAppOcrRecognitionCardHelper::createRowField(tr("Parallel workers"), m_workers, engineCard));

    m_memory = PDFAppOcrRecognitionCardHelper::createSpinBox(QStringLiteral("ocrMemory"), MINIMUM_MEMORY, int(PDFOCRConfiguration::MaximumMemoryBudget >> 20), MEMORY_STEP, engineCard);
    m_memory->setDisplaySuffix(tr("MB"));
    engineLayout->addWidget(PDFAppOcrRecognitionCardHelper::createRowField(tr("Memory for images"), m_memory, engineCard));

    m_pageTimeLimit = PDFAppOcrRecognitionCardHelper::createSpinBox(QStringLiteral("ocrPageTimeLimit"), 0, PDFOCRConfiguration::MaximumPageTimeoutSeconds, 10, engineCard);
    m_pageTimeLimit->setSpecialValueText(tr("No limit"));
    m_pageTimeLimit->setDisplaySuffix(tr("s"));
    engineLayout->addWidget(PDFAppOcrRecognitionCardHelper::createRowField(tr("Page time limit"), m_pageTimeLimit, engineCard));

    // Restrictions
    layout->addWidget(new PDFAppToolSectionHeader(tr("Restrictions"), QString(), parent));
    PDFAppToolCard* restrictionsCard = new PDFAppToolCard(parent);
    restrictionsCard->setFieldSpacing();
    layout->addWidget(restrictionsCard);
    QVBoxLayout* restrictionsLayout = restrictionsCard->getBodyLayout();

    m_allowedCharacters = new PDFLineEdit(restrictionsCard);
    m_allowedCharacters->setObjectName(QStringLiteral("ocrAllowedCharacters"));
    m_allowedCharacters->setMaxLength(PDFOCRConfiguration::MaximumCharacterListLength);
    restrictionsLayout->addWidget(PDFAppOcrRecognitionCardHelper::createLabeledField(tr("Allowed characters"), m_allowedCharacters, restrictionsCard));

    m_forbiddenCharacters = new PDFLineEdit(restrictionsCard);
    m_forbiddenCharacters->setObjectName(QStringLiteral("ocrForbiddenCharacters"));
    m_forbiddenCharacters->setMaxLength(PDFOCRConfiguration::MaximumCharacterListLength);
    restrictionsLayout->addWidget(PDFAppOcrRecognitionCardHelper::createLabeledField(tr("Forbidden characters"), m_forbiddenCharacters, restrictionsCard));

    m_dictionary = new QCheckBox(tr("Review words not in the dictionary"), restrictionsCard);
    m_dictionary->setObjectName(QStringLiteral("ocrReviewOutsideDictionary"));
    restrictionsLayout->addWidget(m_dictionary);

    // User words and patterns
    layout->addWidget(new PDFAppToolSectionHeader(tr("User words and patterns"), QString(), parent));
    PDFLabel* hint = new PDFLabel(tr("One word or pattern per line"), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, parent);
    layout->addWidget(hint);
    PDFAppToolCard* wordsCard = new PDFAppToolCard(parent);
    wordsCard->setFieldSpacing();
    layout->addWidget(wordsCard);
    QVBoxLayout* wordsLayout = wordsCard->getBodyLayout();

    m_userWords = new PDFPlainTextEdit(wordsCard);
    m_userWords->setObjectName(QStringLiteral("ocrUserWords"));
    m_userWords->setTabChangesFocus(true);
    m_userWords->setFixedHeight(76);
    wordsLayout->addWidget(PDFAppOcrRecognitionCardHelper::createLabeledField(tr("User words"), m_userWords, wordsCard));

    m_userPatterns = new PDFPlainTextEdit(wordsCard);
    m_userPatterns->setObjectName(QStringLiteral("ocrUserPatterns"));
    m_userPatterns->setTabChangesFocus(true);
    m_userPatterns->setFixedHeight(56);
    wordsLayout->addWidget(PDFAppOcrRecognitionCardHelper::createLabeledField(tr("User patterns"), m_userPatterns, wordsCard));

    // The controls are children: plain connections; a list of a field is committed when the
    // field loses the focus (the filter on the own children)
    connect(m_engineMode.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrRecognitionCard::onEngineModeChosen);
    connect(m_reviewThreshold.data(), &PDFSpinBox::valueEntered, this, &PDFAppOcrRecognitionCard::onReviewThresholdEntered);
    connect(m_workers.data(), &PDFSpinBox::valueEntered, this, &PDFAppOcrRecognitionCard::onWorkersEntered);
    connect(m_memory.data(), &PDFSpinBox::valueEntered, this, &PDFAppOcrRecognitionCard::onMemoryEntered);
    connect(m_pageTimeLimit.data(), &PDFSpinBox::valueEntered, this, &PDFAppOcrRecognitionCard::onPageTimeLimitEntered);
    connect(m_allowedCharacters.data(), &QLineEdit::editingFinished, this, &PDFAppOcrRecognitionCard::onAllowedCharactersEdited);
    connect(m_forbiddenCharacters.data(), &QLineEdit::editingFinished, this, &PDFAppOcrRecognitionCard::onForbiddenCharactersEdited);
    connect(m_dictionary.data(), &QCheckBox::clicked, this, &PDFAppOcrRecognitionCard::onDictionaryClicked);
    m_userWords->installEventFilter(this);
    m_userPatterns->installEventFilter(this);
}

void PDFAppOcrRecognitionCard::registerContribution()
{
    PDFAppOcrContributions::addSection(PDFAppOcrSectionSlot::Recognition, std::make_shared<PDFAppOcrRecognitionSection>());
}

std::vector<PDFAppOcrChoice> PDFAppOcrRecognitionCard::getModelChoices()
{
    // Frame convert-ocr-menus-quality; without its "about ¼ / ½ slower", which nobody measured (owner 2026-12-24)
    return { PDFAppOcrChoice{ int(PDFOCRModelProfile::Fast), tr("Fast"), tr("Built-in models · fastest"), QStringLiteral("zap"), QString() },
             PDFAppOcrChoice{ int(PDFOCRModelProfile::Standard), tr("Standard"), tr("Larger models · download needed · slower"), QStringLiteral("models-standard"), QString() },
             PDFAppOcrChoice{ int(PDFOCRModelProfile::Best), tr("Quality"), tr("Largest models · download needed · slowest, not always better"), QStringLiteral("award"), QString() } };
}

std::vector<PDFAppOcrChoice> PDFAppOcrRecognitionCard::getLayoutChoices(bool isAll)
{
    // Frames convert-ocr-menus-layout (five layouts) and -menus-layout-all (all twelve with their
    // numbers; 0 and 2 recognize no text and are not offered, as in the old dialog)
    using Helper = PDFAppOcrRecognitionCardHelper;
    std::vector<PDFAppOcrChoice> choices;
    Helper::addLayout(&choices, isAll, PDFOCRLayout::Automatic, tr("Automatic"), tr("Finds columns and blocks itself"), "layout");
    Helper::addLayout(&choices, isAll, PDFOCRLayout::SingleColumn, tr("Single column"), tr("Column of text of variable sizes"), "columns");
    Helper::addLayout(&choices, isAll, PDFOCRLayout::SingleBlock, tr("Single block of text"), tr("Uniform block, e.g. a cropped paragraph"), "text-block");
    Helper::addLayout(&choices, isAll, PDFOCRLayout::SingleLine, tr("Single line"), tr("The image contains one text line"), "text-lines");
    Helper::addLayout(&choices, isAll, PDFOCRLayout::SparseText, tr("Sparse text"), isAll ? tr("As much text as possible, no order") : tr("As much text as possible, no order (forms, posters)"), "grid");
    if (isAll)
    {
        Helper::addLayout(&choices, isAll, PDFOCRLayout::AutomaticWithOrientation, tr("Automatic with orientation detection"), tr("Also detects the orientation and the script"), "layout");
        Helper::addLayout(&choices, isAll, PDFOCRLayout::VerticalBlock, tr("Single block of vertical text"), tr("Uniform block of vertically aligned text"), "text-block");
        Helper::addLayout(&choices, isAll, PDFOCRLayout::SingleWord, tr("Single word"), tr("The image contains one word"), "type");
        Helper::addLayout(&choices, isAll, PDFOCRLayout::CircleWord, tr("Single word in a circle"), tr("One word placed in a circle"), "type");
        Helper::addLayout(&choices, isAll, PDFOCRLayout::SingleCharacter, tr("Single character"), tr("The image contains one character"), "type");
        Helper::addLayout(&choices, isAll, PDFOCRLayout::SparseTextWithOrientation, tr("Sparse text with orientation detection"), tr("Sparse text, also detects the orientation"), "grid");
        Helper::addLayout(&choices, isAll, PDFOCRLayout::RawLine, tr("Raw line"), tr("One text line without engine adjustments"), "text-lines");
    }
    // Frames 15, 16: a divider before the switch (C-8)
    choices.push_back(PDFAppOcrChoice::createDivider());
    choices.push_back(PDFAppOcrChoice{ SHOW_ALL_LAYOUTS, tr("Show all layouts"), isAll ? tr("Turn off to offer only the five layouts above") : tr("All 12 layouts with their number"), QStringLiteral("list"), QString() });
    return choices;
}

std::vector<PDFAppOcrChoice> PDFAppOcrRecognitionCard::getExistingTextChoices(bool withRegions)
{
    // Frame convert-ocr-menus-existing-text; the drawn regions belong to the regions (stage O4)
    std::vector<PDFAppOcrChoice> choices;
    choices.push_back(PDFAppOcrChoice{ int(PDFOCRExistingTextPolicy::OnlyPagesWithoutText), tr("Skip them"), tr("Pages with digital text, also with a text layer from PDF4QT, are left out"), QStringLiteral("skip"), QString() });
    if (withRegions)
    {
        choices.push_back(PDFAppOcrChoice{ int(PDFOCRExistingTextPolicy::AddInRegions), tr("Recognize only the drawn regions"), tr("Regions outside the existing text are added; a region over the text is for export only"), QStringLiteral("regions"), QString() });
    }
    choices.push_back(PDFAppOcrChoice{ int(PDFOCRExistingTextPolicy::ReplaceOwnLayer), tr("Replace the text layer from PDF4QT"), tr("Text layers written by PDF4QT earlier are recognized again; other text is skipped"), QStringLiteral("replace"), QString() });
    choices.push_back(PDFAppOcrChoice{ int(PDFOCRExistingTextPolicy::ReviewOnly), tr("Recognize for export only"), tr("Results can be reviewed and exported, nothing is written into the PDF"), QStringLiteral("review"), QString() });
    return choices;
}

std::vector<PDFAppOcrChoice> PDFAppOcrRecognitionCard::getMixedPagesChoices()
{
    // Frame convert-ocr-menus-mixed
    return { PDFAppOcrChoice{ int(PDFOCRRunPolicy::MixedPages::Skip), tr("Skip them"), tr("Left out, also pages whose content is ambiguous"), QStringLiteral("skip"), QString() },
             PDFAppOcrChoice{ int(PDFOCRRunPolicy::MixedPages::MaskExistingText), tr("Recognize the images with the text masked"), tr("The existing text is kept and masked; pages with visible text are skipped"), QStringLiteral("text-hidden"), QString() },
             PDFAppOcrChoice{ int(PDFOCRRunPolicy::MixedPages::ReviewOnly), tr("Recognize for export only"), tr("Results can be reviewed and exported, nothing is written into the PDF"), QStringLiteral("review"), QString() } };
}

std::vector<PDFAppOcrChoice> PDFAppOcrRecognitionCard::getEngineModeChoices()
{
    // Frame convert-ocr-section-advanced-menus: the two modes the installed models support
    return { PDFAppOcrChoice{ int(PDFOCREngineMode::NeuralNetwork), tr("1 – LSTM neural network"), tr("Recommended, works with all installed models"), QString(), QStringLiteral("1") },
             PDFAppOcrChoice{ int(PDFOCREngineMode::Default), tr("3 – Default of the available models"), tr("What the installed models support"), QString(), QStringLiteral("3") } };
}

bool PDFAppOcrRecognitionCard::isBasicLayout(PDFOCRLayout layout)
{
    switch (layout)
    {
        case PDFOCRLayout::Automatic:
        case PDFOCRLayout::SingleColumn:
        case PDFOCRLayout::SingleBlock:
        case PDFOCRLayout::SingleLine:
        case PDFOCRLayout::SparseText:
            return true;

        default:
            break;
    }
    return false;
}

QString PDFAppOcrRecognitionCard::getSkipReasonText(PDFOCRRunPagePlan::SkipReason reason)
{
    switch (reason)
    {
        case PDFOCRRunPagePlan::SkipReason::VisibleText:
            return tr("visible text");
        case PDFOCRRunPagePlan::SkipReason::MixedContent:
        case PDFOCRRunPagePlan::SkipReason::NeedsDecision:
            return tr("text and scanned images");
        case PDFOCRRunPagePlan::SkipReason::OwnLayer:
            return tr("text layer from PDF4QT");
        case PDFOCRRunPagePlan::SkipReason::ManualCorrections:
            return tr("manual corrections");
        case PDFOCRRunPagePlan::SkipReason::TooLarge:
            return tr("too large");
        case PDFOCRRunPagePlan::SkipReason::None:
            break;
    }
    return QString();
}

QString PDFAppOcrRecognitionCard::getNoteText(const PDFOCRRunPlan& plan, int checkedPages, int replacedLayers, const std::vector<PDFInteger>& replacedPages)
{
    // "48 checked pages: 45 to recognize, 3 to skip (4: visible text, 5: text and scanned images,
    // 6: text layer from PDF4QT)." - at most NOTE_PAGES skipped pages are named, then "…"
    QString text = tr("%1: %2").arg(checkedPages == 1 ? tr("1 checked page") : tr("%Ln checked pages", nullptr, checkedPages), tr("%Ln to recognize", nullptr, plan.recognizeCount));
    if (plan.skipCount > 0)
    {
        QStringList details;
        bool isCut = false;
        for (const PDFOCRRunPagePlan& page : plan.pages)
        {
            if (page.outcome != PDFOCRRunPagePlan::Outcome::Skip)
            {
                continue;
            }
            if (details.size() >= NOTE_PAGES)
            {
                isCut = true;
                break;
            }
            details << tr("%1: %2").arg(PDFAppLocale::formatNumber(page.pageIndex + 1), getSkipReasonText(page.skipReason));
        }
        if (isCut)
        {
            details << QStringLiteral("…");
        }
        text = tr("%1, %2 (%3)").arg(text, tr("%Ln to skip", nullptr, plan.skipCount), details.join(QStringLiteral(", ")));
    }
    if (plan.unanalyzedCount > 0)
    {
        text = tr("%1, %2").arg(text, tr("%Ln not analyzed yet", nullptr, plan.unanalyzedCount));
    }
    if (replacedLayers > 0)
    {
        // Frame convert-ocr-replace-layer: "· 1 text layer from PDF4QT will be replaced (page 6)"
        const QString pages = replacedPages.size() == 1 ? tr("page %1") : tr("pages %1");
        text = tr("%1 · %2 (%3)").arg(text, replacedLayers == 1 ? tr("1 text layer from PDF4QT will be replaced") : tr("%Ln text layers from PDF4QT will be replaced", nullptr, replacedLayers), pages.arg(PDFAppLocale::formatPageNumbers(replacedPages)));
    }
    text += QStringLiteral(".");

    // Frame 19 ("Recognize only the drawn regions"): "Page 4: its region covers the existing text, so it is
    // recognized for export only." - more such pages in one sentence (no frame), at most NOTE_PAGES named
    std::vector<PDFInteger> regionOverTextPages;
    bool isRegionNoteCut = false;
    for (const PDFOCRRunPagePlan& page : plan.pages)
    {
        if (page.isRegionOverText)
        {
            if (int(regionOverTextPages.size()) >= NOTE_PAGES)
            {
                isRegionNoteCut = true;
                break;
            }
            regionOverTextPages.push_back(page.pageIndex);
        }
    }
    if (regionOverTextPages.size() == 1 && !isRegionNoteCut)
    {
        text += QLatin1Char(' ') + PDFAppOcrPageTexts::getRegionOverTextNote(regionOverTextPages.front());
    }
    else if (!regionOverTextPages.empty())
    {
        const QString pages = PDFAppLocale::formatPageNumbers(regionOverTextPages) + (isRegionNoteCut ? QStringLiteral(", …") : QString());
        text += QLatin1Char(' ') + tr("Pages %1: their regions cover the existing text, so they are recognized for export only.").arg(pages);
    }
    return text;
}

void PDFAppOcrRecognitionCard::commitPendingValues()
{
    QPointer<PDFAppOcrRecognitionCard> self(this);
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The spin boxes (four): a typed entry is committed as Enter commits it, nothing without one
    const QPointer<PDFSpinBox> spinBoxes[] = { m_reviewThreshold, m_workers, m_memory, m_pageTimeLimit };
    for (const QPointer<PDFSpinBox>& spinBox : spinBoxes)
    {
        if (!self)
        {
            return;
        }
        if (spinBox)
        {
            spinBox->commitEntry();
        }
    }

    // The text fields write only a text that differs from the configuration
    if (self)
    {
        onAllowedCharactersEdited();
    }
    if (self)
    {
        onForbiddenCharactersEdited();
    }
    if (self)
    {
        commitTextList(m_userWords.data());
    }
    if (self)
    {
        commitTextList(m_userPatterns.data());
    }
}

bool PDFAppOcrRecognitionCard::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::FocusOut && !PDFDeferredDeletion::isRetired(this))
    {
        if (watched == m_userWords.data())
        {
            commitTextList(m_userWords.data());
        }
        else if (watched == m_userPatterns.data())
        {
            commitTextList(m_userPatterns.data());
        }
    }
    return BaseClass::eventFilter(watched, event);
}

void PDFAppOcrRecognitionCard::writeConfiguration(const PDFOCRConfiguration& configuration)
{
    QPointer<PDFAppOcrRecognitionCard> guard(this);
    QString error;
    const bool isWritten = PDFAppOcrSettingsBinder::setConfiguration(m_workspace.data(), configuration, &error);
    if (!guard)
    {
        return;
    }

    if (m_error)
    {
        m_error->setText(isWritten ? QString() : error);
        PDFAppOcrFeatures::apply(m_error, PDFAppOcrFeature::RecognitionCard, !isWritten && !error.isEmpty());
    }
    if (!isWritten)
    {
        // The controls return to the stored value
        updateFromConfiguration();
    }
}

void PDFAppOcrRecognitionCard::commitTextList(PDFPlainTextEdit* field)
{
    if (!field)
    {
        return;
    }

    const QStringList lines = PDFAppOcrRecognitionCardHelper::getLines(field->toPlainText());
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    QStringList& list = field == m_userWords.data() ? configuration.userWords : configuration.userPatterns;
    if (list != lines)
    {
        list = lines;
        writeConfiguration(configuration);
    }
}

void PDFAppOcrRecognitionCard::onModelsChosen(int value)
{
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    configuration.profile = PDFOCRModelProfile(value);
    writeConfiguration(configuration);
}

void PDFAppOcrRecognitionCard::onLayoutChosen(int value)
{
    if (value == SHOW_ALL_LAYOUTS)
    {
        // The switch of the list: the list is filled again from the event loop (not inside of the
        // emission of the combo box) and opened again (frame convert-ocr-menus-layout-all)
        m_layout->setValue(int(PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data()).layout));
        if (!m_isLayoutToggleQueued)
        {
            m_isLayoutToggleQueued = true;
            QMetaObject::invokeMethod(this, &PDFAppOcrRecognitionCard::onLayoutToggleQueued, Qt::QueuedConnection);
        }
        return;
    }

    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    configuration.layout = PDFOCRLayout(value);
    writeConfiguration(configuration);
}

void PDFAppOcrRecognitionCard::onLayoutToggleQueued()
{
    m_isLayoutToggleQueued = false;
    if (PDFDeferredDeletion::isRetired(this) || !m_layout)
    {
        return;
    }

    const PDFOCRLayout layout = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data()).layout;
    if (m_isAllLayoutsShown && !isBasicLayout(layout))
    {
        // A layout of the twelve is chosen: the five alone could not show it
        return;
    }

    m_isAllLayoutsShown = !m_isAllLayoutsShown;
    updateLayoutChoices(layout);
    if (m_layout->isVisible())
    {
        m_layout->showPopup();
    }
}

void PDFAppOcrRecognitionCard::onExistingTextChosen(int value)
{
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    configuration.existingTextPolicy = PDFOCRExistingTextPolicy(value);
    writeConfiguration(configuration);
}

void PDFAppOcrRecognitionCard::onMixedPagesChosen(int value)
{
    PDFOCRRunPolicy policy = PDFAppOcrSettingsBinder::getRunPolicy(m_workspace.data());
    policy.mixedPages = PDFOCRRunPolicy::MixedPages(value);

    // The last call: the facts of the frame are marked old
    PDFAppOcrSettingsBinder::setRunPolicy(m_workspace.data(), policy);
}

void PDFAppOcrRecognitionCard::onEngineModeChosen(int value)
{
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    configuration.engineMode = PDFOCREngineMode(value);
    writeConfiguration(configuration);
}

void PDFAppOcrRecognitionCard::onReviewThresholdEntered(int value)
{
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    configuration.reviewThreshold = value;
    writeConfiguration(configuration);
}

void PDFAppOcrRecognitionCard::onWorkersEntered(int value)
{
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    configuration.workerCount = value;
    writeConfiguration(configuration);
}

void PDFAppOcrRecognitionCard::onMemoryEntered(int value)
{
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    configuration.memoryBudget = qint64(value) << 20;
    writeConfiguration(configuration);
}

void PDFAppOcrRecognitionCard::onPageTimeLimitEntered(int value)
{
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    configuration.pageTimeoutSeconds = value;
    writeConfiguration(configuration);
}

void PDFAppOcrRecognitionCard::onAllowedCharactersEdited()
{
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    if (m_allowedCharacters && configuration.characterWhitelist != m_allowedCharacters->text())
    {
        configuration.characterWhitelist = m_allowedCharacters->text();
        writeConfiguration(configuration);
    }
}

void PDFAppOcrRecognitionCard::onForbiddenCharactersEdited()
{
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    if (m_forbiddenCharacters && configuration.characterBlacklist != m_forbiddenCharacters->text())
    {
        configuration.characterBlacklist = m_forbiddenCharacters->text();
        writeConfiguration(configuration);
    }
}

void PDFAppOcrRecognitionCard::onDictionaryClicked(bool isChecked)
{
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    configuration.reviewOutsideDictionary = isChecked;
    writeConfiguration(configuration);
}

void PDFAppOcrRecognitionCard::onAdvancedToggled(bool isExpanded)
{
    if (m_advancedButton)
    {
        m_advancedButton->setIcon(PDFThemeIcons::getIcon(isExpanded ? QStringLiteral("chevron-down") : QStringLiteral("chevron-right")));
    }
    if (m_advancedContent)
    {
        PDFAppOcrFeatures::apply(m_advancedContent, PDFAppOcrFeature::RecognitionCard, isExpanded);
    }
}

void PDFAppOcrRecognitionCard::onWorkspaceChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        updateFromConfiguration();
        updateNote();
    }
}

void PDFAppOcrRecognitionCard::onConfigurationChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        updateFromConfiguration();
    }
}

void PDFAppOcrRecognitionCard::updateLayoutChoices(PDFOCRLayout layout)
{
    if (!m_layout)
    {
        return;
    }

    // The items are replaced only when the list changes between five and twelve layouts: this runs
    // also inside of the emission of QComboBox::activated of the list itself
    const std::vector<PDFAppOcrChoice> choices = getLayoutChoices(m_isAllLayoutsShown);
    if (m_layout->count() != int(choices.size()))
    {
        m_layout->setChoices(choices);
    }
    m_layout->setToggle(SHOW_ALL_LAYOUTS, m_isAllLayoutsShown);
    m_layout->setValue(int(layout));
}

void PDFAppOcrRecognitionCard::updateFromConfiguration()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(workspace);
    const PDFOCRRunPolicy policy = PDFAppOcrSettingsBinder::getRunPolicy(workspace);

    if (m_models)
    {
        m_models->setValue(int(configuration.profile));
    }

    // A layout of the twelve shows the twelve (the old dialog: ST03)
    if (!isBasicLayout(configuration.layout) && !m_isAllLayoutsShown)
    {
        m_isAllLayoutsShown = true;
    }
    updateLayoutChoices(configuration.layout);

    if (m_existingText)
    {
        const bool withRegions = PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::RegionsMenu) || configuration.existingTextPolicy == PDFOCRExistingTextPolicy::AddInRegions;
        if (withRegions != (m_existingText->findValue(int(PDFOCRExistingTextPolicy::AddInRegions)) >= 0))
        {
            m_existingText->setChoices(getExistingTextChoices(withRegions));
        }
        m_existingText->setValue(int(configuration.existingTextPolicy));
    }
    if (m_mixedPages)
    {
        m_mixedPages->setValue(int(policy.mixedPages));
    }

    if (m_engineMode && !m_engineMode->setValue(int(configuration.engineMode)))
    {
        // A mode of a stored configuration the list does not offer is shown as it is
        std::vector<PDFAppOcrChoice> choices = getEngineModeChoices();
        choices.push_back(PDFAppOcrChoice{ int(configuration.engineMode), tr("%1 – %2").arg(int(configuration.engineMode)).arg(PDFOCRConfiguration::getEngineModeName(configuration.engineMode)),
                                           QString(), QString(), QString::number(int(configuration.engineMode)) });
        m_engineMode->setChoices(choices);
        m_engineMode->setValue(int(configuration.engineMode));
    }

    PDFAppOcrRecognitionCardHelper::setSpinValue(m_reviewThreshold.data(), qBound(0, qRound(configuration.reviewThreshold), 100));
    PDFAppOcrRecognitionCardHelper::setSpinValue(m_workers.data(), configuration.workerCount);
    PDFAppOcrRecognitionCardHelper::setSpinValue(m_memory.data(), int(qBound<qint64>(MINIMUM_MEMORY, configuration.memoryBudget >> 20, PDFOCRConfiguration::MaximumMemoryBudget >> 20)));
    PDFAppOcrRecognitionCardHelper::setSpinValue(m_pageTimeLimit.data(), configuration.pageTimeoutSeconds);
    PDFAppOcrRecognitionCardHelper::setFieldText(m_allowedCharacters.data(), configuration.characterWhitelist);
    PDFAppOcrRecognitionCardHelper::setFieldText(m_forbiddenCharacters.data(), configuration.characterBlacklist);
    if (m_dictionary)
    {
        m_dictionary->setChecked(configuration.reviewOutsideDictionary);
    }
    PDFAppOcrRecognitionCardHelper::setFieldLines(m_userWords.data(), configuration.userWords);
    PDFAppOcrRecognitionCardHelper::setFieldLines(m_userPatterns.data(), configuration.userPatterns);

    // The engine as a text (no choice in this installation, frame convert-ocr-section-advanced)
    if (m_engine)
    {
        const std::shared_ptr<PDFOCREngineFactory> factory = PDFOCREngineRegistry::getInstance()->getFactory(configuration.engineId);
        m_engine->setText(factory ? QStringLiteral("%1 %2").arg(factory->getName(), factory->getVersion()) : configuration.engineId);
    }
    if (m_engineHint)
    {
        PDFAppOcrFeatures::apply(m_engineHint, PDFAppOcrFeature::RecognitionCard, PDFAppOcrSettingsBinder::createContext(workspace).availableEngines.size() == 1);
    }

    // Without an engine the card is shown disabled (frame convert-ocr-no-engine)
    setEnabled(workspace && workspace->isEngineAvailable() && !workspace->isShutDown());
}

void PDFAppOcrRecognitionCard::updateNote()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr;
    if (!m_note)
    {
        return;
    }

    // Only before a run: the kept plan of the workspace says what the checked pages get (read, not
    // copied or planned here - W03); without a plan of the pages there is no note
    if (!state || state->getPhase() != PDFOCRPhase::Setup || workspace->isShutDown())
    {
        PDFAppOcrFeatures::apply(m_note, PDFAppOcrFeature::RecognitionCard, false);
        return;
    }

    const PDFOCRRunPlan& plan = workspace->getRunPlan();
    if (plan.pages.empty())
    {
        PDFAppOcrFeatures::apply(m_note, PDFAppOcrFeature::RecognitionCard, false);
        return;
    }

    // The own layers recognized again (frame convert-ocr-replace-layer; the one rule of the note and the status);
    // bounded by the plan
    const std::vector<PDFInteger> replacedPages = PDFAppOcrWorkspace::getReplacedLayerPages(plan, state);

    const int checkedPages = int(qMin<size_t>(state->getCheckedPages().size(), size_t(std::numeric_limits<int>::max())));
    m_note->setText(getNoteText(plan, checkedPages, int(replacedPages.size()), replacedPages));
    PDFAppOcrFeatures::apply(m_note, PDFAppOcrFeature::RecognitionCard, true);
}

// -------------------------------------------------------------------------
// PDFAppOcrRecognitionSection
// -------------------------------------------------------------------------

QWidget* PDFAppOcrRecognitionSection::createBlock(PDFAppOcrWorkspace* workspace, QWidget* parent) const
{
    return new PDFAppOcrRecognitionCard(workspace, parent);
}

}   // namespace pdf

#include "moc_pdfappocrrecognitioncard.cpp"
