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

#include "pdfappocrregiondialog.h"
#include "pdfapplocale.h"
#include "pdfappocrpagesettings.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfappocrregions.h"
#include "pdfappocrsettingsbinder.h"
#include "pdfappocrworkspace.h"
#include "pdfappworkspace.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfocrregionedits.h"
#include "pdfocrruntime.h"
#include "pdfthemeiconengine.h"

#include <QHBoxLayout>
#include <QVBoxLayout>

#include <cmath>

namespace pdf
{

/// The rows of the lists of the region dialog
class PDFAppOcrRegionDialogHelper
{
public:
    PDFAppOcrRegionDialogHelper() = delete;

    /// The layouts of frame 28 in its order with the descriptions of frame 16 (the region: "Single block of text" is
    /// recommended)
    static std::vector<PDFAppOcrChoice> getLayoutChoices(PDFOCRLayout commonLayout)
    {
        std::vector<PDFAppOcrChoice> choices;
        choices.push_back(PDFAppOcrChoice{ PDFAppOcrRegionDialog::COMMON_LAYOUT, PDFAppOcrRegionDialog::tr("Common settings"),
                                           PDFAppOcrRegionDialog::tr("As in Settings › Recognition (%1)").arg(PDFAppOcrRegionTexts::getLayoutTitle(commonLayout)),
                                           QStringLiteral("settings"), QString() });
        choices.push_back(PDFAppOcrChoice::createDivider());

        struct Row
        {
            PDFOCRLayout layout;
            const char* description;
            const char* iconName;
        };
        static const Row rows[] = {
            { PDFOCRLayout::Automatic, QT_TRANSLATE_NOOP("pdf::PDFAppOcrRegionDialog", "Finds columns and blocks itself"), "layout" },
            { PDFOCRLayout::AutomaticWithOrientation, QT_TRANSLATE_NOOP("pdf::PDFAppOcrRegionDialog", "Also detects the orientation and the script"), "layout" },
            { PDFOCRLayout::SingleColumn, QT_TRANSLATE_NOOP("pdf::PDFAppOcrRegionDialog", "Column of text of variable sizes"), "columns" },
            { PDFOCRLayout::VerticalBlock, QT_TRANSLATE_NOOP("pdf::PDFAppOcrRegionDialog", "Uniform block of vertically aligned text"), "text-block" },
            { PDFOCRLayout::SingleBlock, QT_TRANSLATE_NOOP("pdf::PDFAppOcrRegionDialog", "Uniform block – recommended for a region"), "text-block" },
            { PDFOCRLayout::SingleLine, QT_TRANSLATE_NOOP("pdf::PDFAppOcrRegionDialog", "The image contains one text line"), "text-lines" },
            { PDFOCRLayout::SingleWord, QT_TRANSLATE_NOOP("pdf::PDFAppOcrRegionDialog", "The image contains one word"), "type" },
            { PDFOCRLayout::CircleWord, QT_TRANSLATE_NOOP("pdf::PDFAppOcrRegionDialog", "One word placed in a circle"), "type" },
            { PDFOCRLayout::SingleCharacter, QT_TRANSLATE_NOOP("pdf::PDFAppOcrRegionDialog", "The image contains one character"), "type" },
            { PDFOCRLayout::SparseText, QT_TRANSLATE_NOOP("pdf::PDFAppOcrRegionDialog", "As much text as possible, no order"), "grid" },
            { PDFOCRLayout::SparseTextWithOrientation, QT_TRANSLATE_NOOP("pdf::PDFAppOcrRegionDialog", "Sparse text, also detects the orientation"), "grid" },
            { PDFOCRLayout::RawLine, QT_TRANSLATE_NOOP("pdf::PDFAppOcrRegionDialog", "One text line without engine adjustments"), "text-lines" },
        };
        for (const Row& row : rows)
        {
            choices.push_back(PDFAppOcrChoice{ int(row.layout), PDFAppOcrRegionTexts::getLayoutTitle(row.layout), PDFAppOcrRegionDialog::tr(row.description),
                                               QString::fromLatin1(row.iconName), QString() });
        }
        return choices;
    }
};

PDFAppOcrRegionDialog::PDFAppOcrRegionDialog(PDFAppOcrCanvasRegions* regions,
                                             PDFInteger pageIndex,
                                             const PDFOCRRegion& region,
                                             PDFOCRLayout commonLayout,
                                             QWidget* parent) :
    BaseClass(PDFThemeIcons::Badge::Information, true, tr("Region"), getSubtitle(pageIndex, region.rect), WIDTH, parent),
    m_regions(regions),
    m_pageIndex(pageIndex),
    m_region(region)
{
    setObjectName(QStringLiteral("ocrRegionDialog"));

    // Name
    PDFLineEdit* nameField = new PDFLineEdit(this);
    nameField->setObjectName(QStringLiteral("ocrRegionName"));
    nameField->setMaxLength(PDFOCRRegionEdits::MaximumRegionNameLength);
    nameField->setText(region.name);
    m_nameField = nameField;
    addContent(createRow(tr("Name"), nameField, FIELD_WIDTH));

    // Type (frame 28, right)
    PDFAppOcrChoiceBox* typeBox = new PDFAppOcrChoiceBox(QStringLiteral("ocrRegionType"), LIST_WIDTH, this);
    typeBox->setChoices({ PDFAppOcrChoice{ int(PDFOCRRegionType::Recognize), tr("Recognize text"), tr("The region is recognized with its own settings"), QStringLiteral("region-add"), QString() },
                          PDFAppOcrChoice{ int(PDFOCRRegionType::Exclude), tr("Leave out"), tr("Excluded region – nothing in it is recognized"), QStringLiteral("region-excluded"), QString() } });
    typeBox->setValue(int(region.type));
    m_typeBox = typeBox;
    addContent(createRow(tr("Type"), typeBox, FIELD_WIDTH));

    // Reading order
    PDFSpinBox* orderBox = new PDFSpinBox(this);
    orderBox->setObjectName(QStringLiteral("ocrRegionOrder"));
    orderBox->setRange(0, PDFOCRRegionEdits::MaximumRegionOrder);
    orderBox->setValue(qBound(0, region.order, PDFOCRRegionEdits::MaximumRegionOrder));
    m_orderBox = orderBox;
    addContent(createRow(tr("Reading order"), orderBox, 100));

    // Languages (frame 28, right; C-3): the select of the page settings dialog with its languages panel - the row
    // "Common settings (…)", the search, several languages in their order
    if (!region.configuration.languages.isEmpty())
    {
        m_ownLanguages = region.configuration.languages;
    }
    PDFAppOcrPageLanguagesBox* languagesBox = new PDFAppOcrPageLanguagesBox(this, this);
    languagesBox->setObjectName(QStringLiteral("ocrRegionLanguages"));
    m_languagesBox = languagesBox;
    addContent(createRow(tr("Languages"), languagesBox, FIELD_WIDTH + 40));
    updateLanguagesText();

    // C-14: the names of the languages come with the model list of the runtime (its first refresh may end after the
    // dialog opened); the runtime is a foreign sender
    if (PDFAppOcrWorkspace* workspace = getLanguagesWorkspace())
    {
        if (PDFOCRRuntime* runtime = workspace->isShutDown() ? nullptr : workspace->getRuntime())
        {
            PDFDeferredDeletion::connect(runtime, &PDFOCRRuntime::modelsRefreshed, this, &PDFAppOcrRegionDialog::updateLanguagesText);
        }
    }

    // Layout (frame 28, left)
    PDFAppOcrChoiceBox* layoutBox = new PDFAppOcrChoiceBox(QStringLiteral("ocrRegionLayout"), LIST_WIDTH, this);
    layoutBox->setChoices(PDFAppOcrRegionDialogHelper::getLayoutChoices(commonLayout));
    if (!layoutBox->setValue(region.configuration.segmentation))
    {
        layoutBox->setValue(COMMON_LAYOUT);
    }
    m_layoutBox = layoutBox;
    addContent(createRow(tr("Layout"), layoutBox, FIELD_WIDTH));

    // The refusal of Save Region
    PDFAppParagraph* errorText = nullptr;
    QWidget* errorRow = createErrorRow(this, &errorText);
    m_errorRow = errorRow;
    m_errorText = errorText;
    addContent(errorRow);

    m_cancelButton = addActionButton(tr("Cancel"), false, false);
    m_cancelButton->setObjectName(QStringLiteral("ocrRegionCancel"));
    m_saveButton = addActionButton(tr("Save Region"), true, false);
    m_saveButton->setObjectName(QStringLiteral("ocrRegionSave"));
    m_saveButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("check")));

    // Children: plain connections. Enter clicks the default button (QDialog::keyPressEvent).
    connect(m_cancelButton.data(), &QPushButton::clicked, this, &PDFAppOcrRegionDialog::reject);
    connect(m_saveButton.data(), &QPushButton::clicked, this, &PDFAppOcrRegionDialog::onSaveClicked);
    connect(nameField, &QLineEdit::textEdited, this, &PDFAppOcrRegionDialog::onFieldChanged);
    connect(typeBox, &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrRegionDialog::onFieldChanged);
    connect(orderBox, &QSpinBox::valueChanged, this, &PDFAppOcrRegionDialog::onFieldChanged);
    connect(layoutBox, &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrRegionDialog::onFieldChanged);
    nameField->setFocus();
}

PDFAppOcrRegionDialog::~PDFAppOcrRegionDialog() = default;

QWidget* PDFAppOcrRegionDialog::createRow(const QString& label, QWidget* control, int width)
{
    // Frame 27: the label at the leading edge, the control at the trailing edge; the label is its accessible name
    QWidget* row = new QWidget(this);
    QHBoxLayout* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    layout->addWidget(new PDFLabel(label, PDFThemeFonts::Role::Body, PDFThemeColors::TextPrimary, row), 1);
    control->setParent(row);
    control->setAccessibleName(label);
    control->setFixedWidth(width);
    layout->addWidget(control, 0);
    return row;
}

QString PDFAppOcrRegionDialog::getSubtitle(PDFInteger pageIndex, const QRectF& rect)
{
    // Frame 27: "Page 3 · 483 × 186 pt" (the size of the region in points, whole numbers)
    const QRectF normalized = rect.normalized();
    const qreal width = std::isfinite(normalized.width()) ? qBound<qreal>(0.0, normalized.width(), 1.0e6) : 0.0;
    const qreal height = std::isfinite(normalized.height()) ? qBound<qreal>(0.0, normalized.height(), 1.0e6) : 0.0;
    return tr("Page %1 · %2 × %3 pt").arg(PDFAppLocale::formatNumber(pageIndex + 1), PDFAppLocale::formatNumber(qRound(width)), PDFAppLocale::formatNumber(qRound(height)));
}

PDFOCRRegion PDFAppOcrRegionDialog::getRegion() const
{
    // The region of the dialog with the values of the fields
    PDFOCRRegion region = m_region;
    if (m_nameField)
    {
        region.name = m_nameField->text().trimmed();
    }
    if (m_typeBox)
    {
        region.type = m_typeBox->getValue(int(PDFOCRRegionType::Recognize)) == int(PDFOCRRegionType::Exclude) ? PDFOCRRegionType::Exclude : PDFOCRRegionType::Recognize;
    }
    if (m_orderBox)
    {
        region.order = m_orderBox->value();
    }
    region.configuration.languages = m_ownLanguages.value_or(QStringList());
    if (m_layoutBox)
    {
        region.configuration.segmentation = m_layoutBox->getValue(COMMON_LAYOUT);
    }
    return region;
}

QString PDFAppOcrRegionDialog::getErrorText() const
{
    return m_errorRow && !m_errorRow->isHidden() && m_errorText ? m_errorText->text() : QString();
}

void PDFAppOcrRegionDialog::setError(const QString& text)
{
    if (m_errorText)
    {
        m_errorText->setText(text);
    }
    if (m_errorRow)
    {
        m_errorRow->setVisible(!text.isEmpty());
    }
}

void PDFAppOcrRegionDialog::onFieldChanged()
{
    // A changed field is a new try: the old refusal goes
    setError(QString());
}

PDFAppOcrWorkspace* PDFAppOcrRegionDialog::getLanguagesWorkspace() const
{
    const PDFAppOcrCanvasRegions* regions = m_regions.data();
    return regions ? regions->getWorkspace() : nullptr;
}

void PDFAppOcrRegionDialog::setOwnLanguages(const std::optional<QStringList>& languages)
{
    // The panel keeps an own list non-empty (and bounded by the rule of the page settings, the same for a region)
    m_ownLanguages = languages && !languages->isEmpty() ? languages : std::nullopt;
    updateLanguagesText();
    onFieldChanged();
}

QStringList PDFAppOcrRegionDialog::getCommonLanguageCodes() const
{
    return PDFAppOcrSettingsBinder::getConfiguration(getLanguagesWorkspace()).languages;
}

void PDFAppOcrRegionDialog::updateLanguagesText()
{
    if (m_languagesBox)
    {
        const QString text = PDFAppOcrPageLanguagesBox::getValueText(this);
        m_languagesBox->setValueText(text);
        m_languagesBox->setToolTip(text);
    }
}

PDFAppOcrPageLanguagesPanel* PDFAppOcrRegionDialog::getLanguagesPanel() const
{
    return m_languagesBox ? m_languagesBox->getPanel() : nullptr;
}

void PDFAppOcrRegionDialog::onSaveClicked()
{
    // The rule of a region (and the guard of the page): a refusal stays in the dialog with its text
    PDFAppOcrCanvasRegions* regions = m_regions.data();
    const PDFOCRPartOutcome outcome = regions ? regions->checkEditedRegion(m_pageIndex, getRegion()) : PDFOCRPartOutcome::refused(PDFOCRRegionEdits::getNoRegionText());
    if (!outcome.isDone())
    {
        setError(outcome.reason);
        return;
    }

    // The last call: the requester writes the region
    setError(QString());
    accept();
}

}   // namespace pdf

#include "moc_pdfappocrregiondialog.cpp"
