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

#include "pdfappocrbatchpanels.h"
#include "pdfapplocale.h"
#include "pdfappocrbatchdialogs.h"
#include "pdfappocrlanguagesmenu.h"
#include "pdfappocrprofilemenu.h"
#include "pdfapppagelayout.h"
#include "pdfappplaintext.h"
#include "pdfapptoolgui_ocrbatch.h"
#include "pdfapptoolpanelbuilder.h"
#include "pdfapptoolpanelparts.h"
#include "pdfcomponentbuttons.h"
#include "pdfcomponentpanels.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfocrengine.h"
#include "pdfocrruntime.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QSet>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <cmath>
#include <limits>

namespace pdf
{

/// Helpers of the panels of the batch
class PDFAppOcrBatchPanelsHelper
{
public:
    PDFAppOcrBatchPanelsHelper() = delete;

    /// A label over its control (the lists of the frames)
    static QWidget* createListField(const QString& label, QWidget* control, QWidget* parent)
    {
        QWidget* field = new QWidget(parent);
        QVBoxLayout* layout = new QVBoxLayout(field);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(PDFAppToolPanelBuilder::LABEL_GAP);
        layout->addWidget(new PDFLabel(label, PDFThemeFonts::Role::Body, PDFThemeColors::TextPrimary, field));
        control->setParent(field);
        control->setAccessibleName(label);
        control->setMinimumWidth(1);    // The longest choice does not widen the panel, a long text is elided
        layout->addWidget(control);
        return field;
    }

    /// A note of a card (Small, text/tertiary, plain text)
    static PDFLabel* createNote(const QString& text, const QString& objectName, QWidget* parent)
    {
        PDFLabel* note = new PDFLabel(text, PDFThemeFonts::Role::Small, PDFThemeColors::TextTertiary, parent);
        note->setObjectName(objectName);
        note->setTextFormat(Qt::PlainText);
        note->setWordWrap(true);
        return note;
    }

    /// The check of a box without its signal
    static void setChecked(QAbstractButton* button, bool isChecked)
    {
        if (button && button->isChecked() != isChecked)
        {
            const QSignalBlocker blocker(button);
            button->setChecked(isChecked);
        }
    }

    /// The text of a field without its signal (not while the user types in it)
    static void setText(QLineEdit* field, const QString& text)
    {
        if (field && field->text() != text && !field->hasFocus())
        {
            const QSignalBlocker blocker(field);
            field->setText(text);
        }
    }
};

void PDFAppOcrBatchControls::setEnabledWithReason(QWidget* control, const QString& reason)
{
    if (!control)
    {
        return;
    }
    control->setEnabled(reason.isEmpty());
    control->setToolTip(reason);
    control->setAccessibleDescription(reason);
}

// -------------------------------------------------------------------------
// PDFAppOcrBatchOutputPanel
// -------------------------------------------------------------------------

PDFAppOcrBatchOutputPanel::PDFAppOcrBatchOutputPanel(PDFAppToolGUIOcrBatch* gui, QWidget* parent) :
    BaseClass(parent),
    m_gui(gui)
{
    using Helper = PDFAppOcrBatchPanelsHelper;

    QVBoxLayout* outerLayout = new QVBoxLayout(this);
    outerLayout->setContentsMargins(0, 0, 0, 0);
    outerLayout->setSpacing(0);
    m_content = new QWidget(this);
    m_content->setObjectName(QStringLiteral("ocrBatchOutputContent"));
    outerLayout->addWidget(m_content);

    QVBoxLayout* layout = new QVBoxLayout(m_content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(PDFAppToolPanelBuilder::SECTION_GAP);

    // Frame convert-ocr-batch: "Output" / "Originals are never overwritten"
    layout->addWidget(new PDFAppToolPanelHeader(tr("Output"), tr("Originals are never overwritten"), m_content));

    // Where
    layout->addWidget(new PDFAppToolSectionHeader(tr("Where"), QString(), m_content));
    PDFAppToolCard* whereCard = new PDFAppToolCard(m_content);
    whereCard->setObjectName(QStringLiteral("ocrBatchWhere"));
    whereCard->setFieldSpacing();
    layout->addWidget(whereCard);
    QVBoxLayout* whereLayout = whereCard->getBodyLayout();

    m_nextToOriginal = new QRadioButton(tr("Next to the original file"), whereCard);
    m_nextToOriginal->setObjectName(QStringLiteral("ocrBatchNextToOriginal"));
    connect(m_nextToOriginal.data(), &QRadioButton::clicked, this, &PDFAppOcrBatchOutputPanel::onWhereClicked);
    whereLayout->addWidget(m_nextToOriginal);
    m_chosenFolder = new QRadioButton(tr("Into the folder"), whereCard);
    m_chosenFolder->setObjectName(QStringLiteral("ocrBatchIntoFolder"));
    connect(m_chosenFolder.data(), &QRadioButton::clicked, this, &PDFAppOcrBatchOutputPanel::onWhereClicked);
    whereLayout->addWidget(m_chosenFolder);

    QWidget* folderRow = new QWidget(whereCard);
    QHBoxLayout* folderLayout = new QHBoxLayout(folderRow);
    folderLayout->setContentsMargins(0, 0, 0, 0);
    folderLayout->setSpacing(8);
    m_folderField = new PDFLineEdit(folderRow);
    m_folderField->setObjectName(QStringLiteral("ocrBatchFolderField"));
    m_folderField->setAccessibleName(tr("Folder of the outputs"));
    m_folderField->setMaxLength(PDFOCRBatchSettings::MAXIMUM_FOLDER_LENGTH);
    connect(m_folderField.data(), &PDFLineEdit::editingFinished, this, &PDFAppOcrBatchOutputPanel::onFolderEdited);
    folderLayout->addWidget(m_folderField, 1);
    m_browseButton = PDFAppPageWidgets::createButton(tr("Browse…"), QStringLiteral("folder-open"), false, folderRow);
    m_browseButton->setObjectName(QStringLiteral("ocrBatchBrowse"));
    connect(m_browseButton.data(), &QPushButton::clicked, this, &PDFAppOcrBatchOutputPanel::onBrowseClicked);
    folderLayout->addWidget(m_browseButton);
    whereLayout->addWidget(folderRow);

    m_suffixField = new PDFLineEdit(whereCard);
    m_suffixField->setObjectName(QStringLiteral("ocrBatchSuffix"));
    connect(m_suffixField.data(), &PDFLineEdit::textEdited, this, &PDFAppOcrBatchOutputPanel::onSuffixEdited);
    whereLayout->addWidget(PDFAppToolCard::createFieldRow(tr("Suffix"), m_suffixField, whereCard));
    m_suffixError = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextDanger, whereCard);
    m_suffixError->setObjectName(QStringLiteral("ocrBatchSuffixError"));
    m_suffixError->setTextFormat(Qt::PlainText);
    m_suffixError->setWordWrap(true);
    m_suffixError->hide();
    whereLayout->addWidget(m_suffixError);

    // What
    layout->addWidget(new PDFAppToolSectionHeader(tr("What"), QString(), m_content));
    PDFAppToolCard* whatCard = new PDFAppToolCard(m_content);
    whatCard->setObjectName(QStringLiteral("ocrBatchWhat"));
    whatCard->setFieldSpacing();
    layout->addWidget(whatCard);
    QVBoxLayout* whatLayout = whatCard->getBodyLayout();

    m_documentBox = new QCheckBox(tr("Write the PDF with the text layer"), whatCard);
    m_documentBox->setObjectName(QStringLiteral("ocrBatchWriteDocument"));
    connect(m_documentBox.data(), &QCheckBox::clicked, this, &PDFAppOcrBatchOutputPanel::onDocumentClicked);
    whatLayout->addWidget(m_documentBox);

    m_imagesBox = new PDFAppOcrChoiceBox(QStringLiteral("ocrBatchImages"), IMAGES_LIST_WIDTH, whatCard);
    m_imagesBox->setChoices(getImagesChoices());
    connect(m_imagesBox.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrBatchOutputPanel::onImagesChosen);
    whatLayout->addWidget(PDFAppToolCard::createFieldRow(tr("Images"), m_imagesBox, whatCard));
    whatLayout->addWidget(Helper::createNote(tr("Lossy black and white conversion is offered only in Recognize Text, where its result can be checked in the preview."),
                                             QStringLiteral("ocrBatchImagesNote"), whatCard));

    whatLayout->addWidget(new PDFLabel(tr("Exports"), PDFThemeFonts::Role::Body, PDFThemeColors::TextPrimary, whatCard));
    QWidget* exports = new QWidget(whatCard);
    QGridLayout* exportsLayout = new QGridLayout(exports);
    exportsLayout->setContentsMargins(0, 0, 0, 0);
    exportsLayout->setHorizontalSpacing(12);
    exportsLayout->setVerticalSpacing(8);
    exportsLayout->addWidget(createExportBox(PDFOCRExportOptions::Format::Text, tr("Text"), exports), 0, 0);
    exportsLayout->addWidget(createExportBox(PDFOCRExportOptions::Format::Hocr, tr("hOCR"), exports), 0, 1);
    exportsLayout->addWidget(createExportBox(PDFOCRExportOptions::Format::Alto, tr("ALTO"), exports), 1, 0);
    exportsLayout->addWidget(createExportBox(PDFOCRExportOptions::Format::Tsv, tr("TSV"), exports), 1, 1);
    whatLayout->addWidget(exports);

    m_skipExistingBox = new QCheckBox(tr("Skip files whose outputs already exist"), whatCard);
    m_skipExistingBox->setObjectName(QStringLiteral("ocrBatchSkipExisting"));
    connect(m_skipExistingBox.data(), &QCheckBox::clicked, this, &PDFAppOcrBatchOutputPanel::onSkipExistingClicked);
    whatLayout->addWidget(m_skipExistingBox);
    layout->addStretch(1);

    // The GUI is outside of this subtree
    if (gui)
    {
        PDFDeferredDeletion::connect(gui, &PDFAppToolGUIOcrBatch::batchStateChanged, this, &PDFAppOcrBatchOutputPanel::onStateChanged);
    }
    onStateChanged();
}

PDFAppOcrBatchOutputPanel::~PDFAppOcrBatchOutputPanel()
{

}

QCheckBox* PDFAppOcrBatchOutputPanel::createExportBox(PDFOCRExportOptions::Format format, const QString& text, QWidget* parent)
{
    QCheckBox* box = new QCheckBox(text, parent);
    box->setObjectName(QStringLiteral("ocrBatchExport-") + text);
    connect(box, &QCheckBox::clicked, this, &PDFAppOcrBatchOutputPanel::onExportClicked);
    m_exportBoxes[format] = box;
    return box;
}

QCheckBox* PDFAppOcrBatchOutputPanel::getExportBox(PDFOCRExportOptions::Format format) const
{
    auto it = m_exportBoxes.find(format);
    return it != m_exportBoxes.cend() ? it->second.data() : nullptr;
}

std::vector<PDFAppOcrChoice> PDFAppOcrBatchOutputPanel::getImagesChoices()
{
    // Frame convert-ocr-batch-menus-lists, Images: nothing lossy is written unseen (PDFOCRHeadlessRun::isCompressionModeAllowed)
    return { PDFAppOcrChoice{ int(PDFOCRCompressionMode::Off), tr("Do not change the images"), tr("The scanned images stay as they are"), QStringLiteral("ban"), QString() },
             PDFAppOcrChoice{ int(PDFOCRCompressionMode::Lossless), tr("Lossless"), tr("JBIG2 generic region, CCITT G4 or Flate – only if smaller"), QStringLiteral("compress-auto"), QString() } };
}

QString PDFAppOcrBatchOutputPanel::getSuffixRefusal(const PDFOCRBatchSettings& settings)
{
    if (!PDFOCRBatchSettings::isValidSuffix(settings.suffix))
    {
        return tr("A suffix has at most %1 characters, no \\ / : * ? \" < > | and no control character, and does not end with a dot or a space.")
            .arg(PDFAppLocale::formatNumber(PDFOCRBatchSettings::MAXIMUM_SUFFIX_LENGTH));
    }
    if (settings.suffix.isEmpty() && settings.writeDocument && settings.folder == PDFOCRBatchSettings::Folder::NextToOriginal)
    {
        return tr("Without a suffix the copy next to the original would have the name of the original.");
    }
    return QString();
}

void PDFAppOcrBatchOutputPanel::onStateChanged()
{
    using Helper = PDFAppOcrBatchPanelsHelper;

    if (!m_gui)
    {
        return;
    }

    const PDFOCRBatchSettings& settings = m_gui->getSettings();
    const bool isChosenFolder = settings.folder == PDFOCRBatchSettings::Folder::Chosen;
    Helper::setChecked(m_nextToOriginal, !isChosenFolder);
    Helper::setChecked(m_chosenFolder, isChosenFolder);
    Helper::setText(m_folderField, settings.outputDirectory);
    Helper::setText(m_suffixField, settings.suffix);
    Helper::setChecked(m_documentBox, settings.writeDocument);
    if (m_imagesBox)
    {
        m_imagesBox->setValue(int(settings.compressionMode));
    }
    Helper::setChecked(getExportBox(PDFOCRExportOptions::Format::Text), settings.exportText);
    Helper::setChecked(getExportBox(PDFOCRExportOptions::Format::Hocr), settings.exportHocr);
    Helper::setChecked(getExportBox(PDFOCRExportOptions::Format::Alto), settings.exportAlto);
    Helper::setChecked(getExportBox(PDFOCRExportOptions::Format::Tsv), settings.exportTsv);
    Helper::setChecked(m_skipExistingBox, settings.skipExisting);

    // The reason of the suffix beside its field
    const QString suffixRefusal = getSuffixRefusal(settings);
    if (m_suffixError)
    {
        m_suffixError->setText(suffixRefusal);
        m_suffixError->setVisible(!suffixRefusal.isEmpty());
    }
    if (m_suffixField)
    {
        m_suffixField->setAccessibleDescription(suffixRefusal);
    }

    // The settings are locked while the batch runs; the folder only for "Into the folder", the images only for the PDF
    const QString runRefusal = m_gui->isRunning() ? PDFOCRBatchJob::getBlockText(PDFOCRBatchBlock::Running) : QString();
    PDFAppOcrBatchControls::setEnabledWithReason(m_content, runRefusal);
    if (runRefusal.isEmpty())
    {
        const QString folderRefusal = isChosenFolder ? QString() : tr("Choose Into the folder first");
        PDFAppOcrBatchControls::setEnabledWithReason(m_folderField, folderRefusal);
        PDFAppOcrBatchControls::setEnabledWithReason(m_browseButton, folderRefusal);
        PDFAppOcrBatchControls::setEnabledWithReason(m_imagesBox, settings.writeDocument ? QString() : tr("Only for the PDF with the text layer"));
    }
}

void PDFAppOcrBatchOutputPanel::onWhereClicked()
{
    if (!m_gui || !m_chosenFolder)
    {
        return;
    }
    PDFOCRBatchSettings settings = m_gui->getSettings();
    settings.folder = m_chosenFolder->isChecked() ? PDFOCRBatchSettings::Folder::Chosen : PDFOCRBatchSettings::Folder::NextToOriginal;
    m_gui->setSettings(settings);
}

void PDFAppOcrBatchOutputPanel::onFolderEdited()
{
    if (!m_gui || !m_folderField)
    {
        return;
    }
    PDFOCRBatchSettings settings = m_gui->getSettings();
    settings.outputDirectory = m_folderField->text();
    m_gui->setSettings(settings);
}

void PDFAppOcrBatchOutputPanel::onBrowseClicked()
{
    if (m_gui)
    {
        m_gui->requestOutputFolder();
    }
}

void PDFAppOcrBatchOutputPanel::onSuffixEdited(const QString& text)
{
    if (!m_gui)
    {
        return;
    }
    PDFOCRBatchSettings settings = m_gui->getSettings();
    settings.suffix = text;
    m_gui->setSettings(settings);
}

void PDFAppOcrBatchOutputPanel::onDocumentClicked(bool isChecked)
{
    if (!m_gui)
    {
        return;
    }
    PDFOCRBatchSettings settings = m_gui->getSettings();
    settings.writeDocument = isChecked;
    m_gui->setSettings(settings);
}

void PDFAppOcrBatchOutputPanel::onImagesChosen(int value)
{
    if (!m_gui)
    {
        return;
    }
    PDFOCRBatchSettings settings = m_gui->getSettings();
    settings.compressionMode = value == int(PDFOCRCompressionMode::Off) ? PDFOCRCompressionMode::Off : PDFOCRCompressionMode::Lossless;
    m_gui->setSettings(settings);
}

void PDFAppOcrBatchOutputPanel::onExportClicked(bool isChecked)
{
    // The four boxes share the slot; the sender says which one
    QCheckBox* box = qobject_cast<QCheckBox*>(sender());
    if (!m_gui || !box)
    {
        return;
    }

    PDFOCRBatchSettings settings = m_gui->getSettings();
    if (box == getExportBox(PDFOCRExportOptions::Format::Text))
    {
        settings.exportText = isChecked;
    }
    else if (box == getExportBox(PDFOCRExportOptions::Format::Hocr))
    {
        settings.exportHocr = isChecked;
    }
    else if (box == getExportBox(PDFOCRExportOptions::Format::Alto))
    {
        settings.exportAlto = isChecked;
    }
    else if (box == getExportBox(PDFOCRExportOptions::Format::Tsv))
    {
        settings.exportTsv = isChecked;
    }
    m_gui->setSettings(settings);
}

void PDFAppOcrBatchOutputPanel::onSkipExistingClicked(bool isChecked)
{
    if (!m_gui)
    {
        return;
    }
    PDFOCRBatchSettings settings = m_gui->getSettings();
    settings.skipExisting = isChecked;
    m_gui->setSettings(settings);
}

// -------------------------------------------------------------------------
// PDFAppOcrBatchLanguagesPanel
// -------------------------------------------------------------------------

PDFAppOcrBatchLanguagesPanel::PDFAppOcrBatchLanguagesPanel(const std::vector<PDFOCRLanguageEntry>& entries, const QStringList& checked, QWidget* parent) :
    BaseClass(nullptr, PANEL_WIDTH, parent),
    m_checked(checked)
{
    setObjectName(QStringLiteral("ocrBatchLanguagesPanel"));
    setAccessibleName(tr("Languages"));
    addGroupCaption(tr("LANGUAGES OF THE RECOGNITION"));

    // One box per language of the list (the checked ones first, in their order)
    for (const PDFOCRLanguageEntry& entry : entries)
    {
        QCheckBox* box = new QCheckBox(getLanguageText(entry), this);
        box->setObjectName(QStringLiteral("ocrBatchLanguage-") + entry.modelId);
        box->setProperty(LANGUAGE_PROPERTY, entry.modelId);
        box->setChecked(m_checked.contains(entry.modelId));
        connect(box, &QCheckBox::toggled, this, &PDFAppOcrBatchLanguagesPanel::onBoxToggled);
        getContentLayout()->addWidget(box);
        m_boxes.push_back(box);
    }

    m_hint = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextDanger, this);
    m_hint->setObjectName(QStringLiteral("ocrBatchLanguagesHint"));
    m_hint->setTextFormat(Qt::PlainText);
    m_hint->setWordWrap(true);
    m_hint->hide();
    getContentLayout()->addWidget(m_hint);
}

PDFAppOcrBatchLanguagesPanel::~PDFAppOcrBatchLanguagesPanel()
{

}

std::vector<QCheckBox*> PDFAppOcrBatchLanguagesPanel::getBoxes() const
{
    std::vector<QCheckBox*> boxes;
    for (const QPointer<QCheckBox>& box : m_boxes)
    {
        if (box)
        {
            boxes.push_back(box.data());
        }
    }
    return boxes;
}

QString PDFAppOcrBatchLanguagesPanel::getLanguageText(const PDFOCRLanguageEntry& entry)
{
    return entry.name.isEmpty() || entry.name == entry.modelId ? entry.modelId : tr("%1 (%2)").arg(entry.name, entry.modelId);
}

void PDFAppOcrBatchLanguagesPanel::onBoxToggled(bool isChecked)
{
    // The boxes share the slot; the sender says which language
    QCheckBox* box = qobject_cast<QCheckBox*>(sender());
    if (!box)
    {
        return;
    }

    const QString language = box->property(LANGUAGE_PROPERTY).toString();
    if (isChecked && !m_checked.contains(language))
    {
        if (m_checked.size() >= PDFOCRConfiguration::MaximumLanguageCount)
        {
            // Refused: the box returns, the hint says why
            const QSignalBlocker blocker(box);
            box->setChecked(false);
            m_hint->setText(tr("At most %1 languages can be checked.").arg(PDFAppLocale::formatNumber(PDFOCRConfiguration::MaximumLanguageCount)));
            m_hint->show();
            return;
        }
        m_checked << language;
    }
    else if (!isChecked)
    {
        m_checked.removeAll(language);
    }
    m_hint->hide();
    Q_EMIT languagesChosen(m_checked);
}

// -------------------------------------------------------------------------
// PDFAppOcrBatchModelsBox
// -------------------------------------------------------------------------

PDFAppOcrBatchModelsBox::PDFAppOcrBatchModelsBox(const QString& objectName, int listWidth, QWidget* parent) :
    BaseClass(objectName, listWidth, parent)
{

}

QString PDFAppOcrBatchModelsBox::getClosedText(int value, const QString& title)
{
    // Frames 126 / 131: "Fast (built-in)"; the open list of frame 128 keeps "Fast"
    return value == int(PDFOCRModelProfile::Fast) ? PDFAppOcrBatchRecognitionPanel::tr("Fast (built-in)") : title;
}

QString PDFAppOcrBatchModelsBox::getShownText() const
{
    QStyleOptionComboBox option;
    initStyleOption(&option);
    return option.currentText;
}

void PDFAppOcrBatchModelsBox::initStyleOption(QStyleOptionComboBox* option) const
{
    BaseClass::initStyleOption(option);
    if (option && currentIndex() >= 0)
    {
        option->currentText = getClosedText(currentData().toInt(), option->currentText);
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrBatchRecognitionPanel
// -------------------------------------------------------------------------

PDFAppOcrBatchRecognitionPanel::PDFAppOcrBatchRecognitionPanel(PDFAppToolGUIOcrBatch* gui, QWidget* parent) :
    BaseClass(parent),
    m_gui(gui)
{
    using Helper = PDFAppOcrBatchPanelsHelper;

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(PDFAppToolPanelBuilder::SECTION_GAP);

    // The top: the callouts and the progress card (one of them at a time)
    m_blockedCallout = new PDFAppToolCallout(PDFAccentHue::Amber, QStringLiteral("alert-triangle"), PDFAppOcrBatchTexts::getBlockedTitle(), QString(), this);
    m_blockedCallout->setObjectName(QStringLiteral("ocrBatchBlockedCallout"));
    m_blockedCallout->hide();
    layout->addWidget(m_blockedCallout);
    m_finishedCallout = new PDFAppToolCallout(PDFAccentHue::Green, QStringLiteral("check-circle"), QString(), QString(), this);
    m_finishedCallout->setObjectName(QStringLiteral("ocrBatchFinishedCallout"));
    m_finishedCallout->hide();
    layout->addWidget(m_finishedCallout);
    m_stoppedCallout = new PDFAppToolCallout(PDFAccentHue::Amber, QStringLiteral("alert-triangle"), QString(), QString(), this);
    m_stoppedCallout->setObjectName(QStringLiteral("ocrBatchStoppedCallout"));
    m_stoppedCallout->hide();
    layout->addWidget(m_stoppedCallout);
    m_progressCard = new PDFAppToolProgressCard(this);
    m_progressCard->setObjectName(QStringLiteral("ocrBatchProgress"));
    m_progressCard->hide();
    layout->addWidget(m_progressCard);

    // Recognition
    layout->addWidget(new PDFAppToolSectionHeader(tr("Recognition"), QString(), this));
    PDFAppToolCard* card = new PDFAppToolCard(this);
    card->setObjectName(QStringLiteral("ocrBatchRecognition"));
    card->setFieldSpacing();
    layout->addWidget(card);
    m_recognitionCard = card;
    QVBoxLayout* cardLayout = card->getBodyLayout();

    QWidget* languagesField = new QWidget(card);
    QVBoxLayout* languagesLayout = new QVBoxLayout(languagesField);
    languagesLayout->setContentsMargins(0, 0, 0, 0);
    languagesLayout->setSpacing(PDFAppToolPanelBuilder::LABEL_GAP);
    languagesLayout->addWidget(new PDFLabel(tr("Languages"), PDFThemeFonts::Role::Body, PDFThemeColors::TextPrimary, languagesField));
    QHBoxLayout* languagesRow = new QHBoxLayout();
    languagesRow->setContentsMargins(0, 0, 0, 0);
    languagesRow->setSpacing(10);
    m_languagesBox = new PDFAppOcrProfileBox(languagesField);
    m_languagesBox->setObjectName(QStringLiteral("ocrBatchLanguages"));
    m_languagesBox->setAccessibleName(tr("Languages"));
    connect(m_languagesBox.data(), &PDFAppOcrProfileBox::popupRequested, this, &PDFAppOcrBatchRecognitionPanel::onLanguagesPopupRequested);
    languagesRow->addWidget(m_languagesBox, 1);
    m_manageLink = new PDFTextLink(tr("Manage…"), languagesField);
    m_manageLink->setObjectName(QStringLiteral("ocrBatchManageLanguages"));
    connect(m_manageLink.data(), &PDFTextLink::clicked, this, &PDFAppOcrBatchRecognitionPanel::onManageClicked);
    languagesRow->addWidget(m_manageLink);
    languagesLayout->addLayout(languagesRow);
    cardLayout->addWidget(languagesField);

    m_modelsBox = new PDFAppOcrBatchModelsBox(QStringLiteral("ocrBatchModels"), MODELS_LIST_WIDTH, card);
    m_modelsBox->setChoices(getModelChoices());
    connect(m_modelsBox.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrBatchRecognitionPanel::onModelsChosen);
    cardLayout->addWidget(PDFAppToolCard::createFieldRow(tr("Models"), m_modelsBox, card));

    m_existingTextBox = new PDFAppOcrChoiceBox(QStringLiteral("ocrBatchExistingText"), LIST_WIDTH, card);
    m_existingTextBox->setChoices(getExistingTextChoices());
    connect(m_existingTextBox.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrBatchRecognitionPanel::onExistingTextChosen);
    cardLayout->addWidget(Helper::createListField(tr("Pages that already have text"), m_existingTextBox, card));

    m_mixedPagesBox = new PDFAppOcrChoiceBox(QStringLiteral("ocrBatchMixedPages"), MODELS_LIST_WIDTH, card);
    m_mixedPagesBox->setChoices(getMixedPagesChoices());
    connect(m_mixedPagesBox.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrBatchRecognitionPanel::onMixedPagesChosen);
    cardLayout->addWidget(Helper::createListField(tr("Pages with text and scanned images"), m_mixedPagesBox, card));

    cardLayout->addWidget(Helper::createNote(tr("The same choices as in Recognize Text."), QStringLiteral("ocrBatchRecognitionNote"), card));
    m_pageErrorsBox = new QCheckBox(tr("Write results even if pages fail"), card);
    m_pageErrorsBox->setObjectName(QStringLiteral("ocrBatchPageErrors"));
    connect(m_pageErrorsBox.data(), &QCheckBox::clicked, this, &PDFAppOcrBatchRecognitionPanel::onPageErrorsClicked);
    cardLayout->addWidget(m_pageErrorsBox);
    m_reducedResolutionBox = new QCheckBox(tr("Reduce resolution of large pages"), card);
    m_reducedResolutionBox->setObjectName(QStringLiteral("ocrBatchReducedResolution"));
    connect(m_reducedResolutionBox.data(), &QCheckBox::clicked, this, &PDFAppOcrBatchRecognitionPanel::onReducedResolutionClicked);
    cardLayout->addWidget(m_reducedResolutionBox);

    // Settings in use (the source of the settings)
    layout->addWidget(new PDFAppToolSectionHeader(tr("Settings in use"), QString(), this));
    PDFAppToolCard* settingsCard = new PDFAppToolCard(this);
    settingsCard->setObjectName(QStringLiteral("ocrBatchSettingsInUse"));
    m_settingsFacts = new PDFKeyValueList(settingsCard);
    m_settingsFacts->setObjectName(QStringLiteral("ocrBatchSettingsFacts"));
    m_settingsFacts->addRow(tr("Source"), QString());
    m_settingsFacts->addRow(tr("Engine"), QString());
    m_settingsFacts->addRow(tr("Resolution"), QString());
    m_settingsFacts->addRow(tr("Layout"), QString());
    m_settingsFacts->addRow(tr("Preprocessing"), QString());
    m_settingsFacts->addRow(tr("User words"), QString());
    settingsCard->getBodyLayout()->addWidget(m_settingsFacts);
    layout->addWidget(settingsCard);

    // Batch
    layout->addWidget(new PDFAppToolSectionHeader(tr("Batch"), QString(), this));
    PDFAppToolCard* batchCard = new PDFAppToolCard(this);
    batchCard->setObjectName(QStringLiteral("ocrBatchFacts"));
    m_batchFacts = new PDFKeyValueList(batchCard);
    m_batchFacts->setObjectName(QStringLiteral("ocrBatchBatchFacts"));
    m_batchFacts->addRow(tr("Files"), QString());
    m_batchFacts->addRow(tr("Outputs"), QString());
    m_batchFacts->addRow(tr("Folder"), QString(), PDFComponentPainter::TextKind::Path);
    batchCard->getBodyLayout()->addWidget(m_batchFacts);
    layout->addWidget(batchCard);
    layout->addStretch(1);

    // The GUI is outside of this subtree
    if (gui)
    {
        PDFDeferredDeletion::connect(gui, &PDFAppToolGUIOcrBatch::batchStateChanged, this, &PDFAppOcrBatchRecognitionPanel::onStateChanged);
    }
    onStateChanged();
}

PDFAppOcrBatchRecognitionPanel::~PDFAppOcrBatchRecognitionPanel()
{

}

std::vector<PDFAppOcrChoice> PDFAppOcrBatchRecognitionPanel::getModelChoices()
{
    // Frame convert-ocr-batch-menus-lists, Models (w 300)
    return { PDFAppOcrChoice{ int(PDFOCRModelProfile::Fast), tr("Fast"), tr("Built-in models · fastest"), QStringLiteral("zap"), QString() },
             PDFAppOcrChoice{ int(PDFOCRModelProfile::Standard), tr("Standard"), tr("Larger models · download needed"), QStringLiteral("models-standard"), QString() },
             PDFAppOcrChoice{ int(PDFOCRModelProfile::Best), tr("Quality"), tr("Largest models · download needed"), QStringLiteral("award"), QString() } };
}

std::vector<PDFAppOcrChoice> PDFAppOcrBatchRecognitionPanel::getExistingTextChoices()
{
    // Frame convert-ocr-batch-menus-lists, Pages that already have text (w 320; a batch has no regions)
    return { PDFAppOcrChoice{ int(PDFOCRExistingTextPolicy::OnlyPagesWithoutText), tr("Skip them"), tr("Pages with digital text, also with a text layer from PDF4QT, are left out"), QStringLiteral("skip"), QString() },
             PDFAppOcrChoice{ int(PDFOCRExistingTextPolicy::ReplaceOwnLayer), tr("Replace the text layer from PDF4QT"), tr("Text layers written by PDF4QT earlier are recognized again"), QStringLiteral("replace"), QString() },
             PDFAppOcrChoice{ int(PDFOCRExistingTextPolicy::ReviewOnly), tr("Recognize for export only"), tr("Only the exports are written, not the PDF"), QStringLiteral("review"), QString() } };
}

std::vector<PDFAppOcrChoice> PDFAppOcrBatchRecognitionPanel::getMixedPagesChoices()
{
    // Frame convert-ocr-batch-menus-lists, Pages with text and scanned images (w 300)
    return { PDFAppOcrChoice{ int(PDFOCRRunPolicy::MixedPages::Skip), tr("Skip them"), tr("Left out, also pages whose content is ambiguous"), QStringLiteral("skip"), QString() },
             PDFAppOcrChoice{ int(PDFOCRRunPolicy::MixedPages::MaskExistingText), tr("Recognize the images with the text masked"), tr("The existing text is kept and masked"), QStringLiteral("text-hidden"), QString() },
             PDFAppOcrChoice{ int(PDFOCRRunPolicy::MixedPages::ReviewOnly), tr("Recognize for export only"), tr("Only the exports are written, not the PDF"), QStringLiteral("review"), QString() } };
}

QString PDFAppOcrBatchRecognitionPanel::getPreprocessingText(const PDFOCRPreprocessing& preprocessing)
{
    QStringList parts;
    if (preprocessing.grayscale)
    {
        parts << tr("Grayscale");
    }
    if (preprocessing.binarization != PDFOCRBinarization::Automatic)
    {
        parts << tr("Binarization");
    }
    if (preprocessing.deskew)
    {
        parts << tr("Deskew");
    }
    if (preprocessing.autoOrientation)
    {
        parts << tr("Orientation");
    }
    if (preprocessing.denoise)
    {
        parts << tr("Denoise");
    }
    if (preprocessing.invert)
    {
        parts << tr("Invert");
    }
    if (preprocessing.rotation != 0)
    {
        parts << tr("Rotation %1°").arg(PDFAppLocale::formatNumber(preprocessing.rotation));
    }
    return parts.isEmpty() ? tr("None") : parts.join(QStringLiteral(", "));
}

QString PDFAppOcrBatchRecognitionPanel::getLayoutText(PDFOCRLayout layout)
{
    // The names of the list of Recognize Text (all twelve)
    for (const PDFAppOcrChoice& choice : PDFAppOcrRecognitionCard::getLayoutChoices(true))
    {
        if (choice.kind == PDFAppOcrChoice::Kind::Item && choice.value == int(layout))
        {
            return choice.title;
        }
    }
    return PDFOCRConfiguration::getLayoutName(layout);
}

QString PDFAppOcrBatchRecognitionPanel::getEngineText(const QString& engineId)
{
    const std::shared_ptr<PDFOCREngineFactory> factory = PDFOCREngineRegistry::getInstance()->getFactory(engineId);
    return factory ? tr("%1 %2").arg(factory->getName(), factory->getVersion()) : engineId;
}

PDFAppOcrBatchLanguagesPanel* PDFAppOcrBatchRecognitionPanel::getLanguagesPanel() const
{
    return m_languagesPanel && m_languagesPanel->isVisible() ? m_languagesPanel.data() : nullptr;
}

QStringList PDFAppOcrBatchRecognitionPanel::getLanguages() const
{
    if (!m_gui)
    {
        return QStringList();
    }
    const std::optional<QStringList>& languages = m_gui->getSettings().languages;
    return languages ? *languages : m_gui->getSourceConfiguration().languages;
}

std::vector<PDFOCRLanguageEntry> PDFAppOcrBatchRecognitionPanel::getLanguageEntries(const QStringList& languages) const
{
    const PDFOCRBatchJob* job = m_gui ? m_gui->getJob() : nullptr;
    const PDFOCRRuntime* runtime = job ? job->getRuntime() : nullptr;
    PDFOCRConfiguration configuration = m_gui ? m_gui->getSourceConfiguration() : PDFOCRConfiguration();
    configuration.languages = languages;

    // The model list of the runtime (linear in the languages): its installed and checked languages. A checked
    // language the list does not name (no engine with managed models, no list) is shown by its code, first - a
    // checked language can always be unchecked.
    std::vector<PDFOCRLanguageEntry> listed;
    QSet<QString> listedIds;
    const PDFOCRLanguageListData list = PDFOCRLanguageList::create(runtime ? runtime->getModelManager() : nullptr, configuration);
    if (list.outcome.isDone())
    {
        for (const PDFOCRLanguageEntry& entry : list.languages)
        {
            if (entry.isSelected || entry.isInstalled)
            {
                listed.push_back(entry);
                listedIds.insert(entry.modelId);
            }
        }
    }

    std::vector<PDFOCRLanguageEntry> entries;
    for (const QString& language : languages)
    {
        if (!listedIds.contains(language))
        {
            PDFOCRLanguageEntry entry;
            entry.modelId = language;
            entry.isSelected = true;
            entries.push_back(entry);
        }
    }
    entries.insert(entries.end(), listed.begin(), listed.end());
    return entries;
}

void PDFAppOcrBatchRecognitionPanel::openLanguagesPanel()
{
    if (!m_gui || !m_languagesBox || !m_gui->getAddRefusal().isEmpty() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // A new panel each time (the models of this moment); the old one is retired
    if (m_languagesPanel)
    {
        QWidget* oldPanel = m_languagesPanel.data();
        m_languagesPanel = nullptr;
        oldPanel->hide();
        PDFDeferredDeletion::retire(oldPanel);
    }

    const QStringList languages = getLanguages();
    PDFAppOcrBatchLanguagesPanel* panel = new PDFAppOcrBatchLanguagesPanel(getLanguageEntries(languages), languages, this);
    connect(panel, &PDFAppOcrBatchLanguagesPanel::languagesChosen, this, &PDFAppOcrBatchRecognitionPanel::onLanguagesChosen);
    m_languagesPanel = panel;
    panel->setLayoutDirection(layoutDirection());
    panel->popup(m_languagesBox, m_languagesBox->mapToGlobal(QPoint(0, m_languagesBox->height())).y() + 4);
}

void PDFAppOcrBatchRecognitionPanel::onLanguagesPopupRequested()
{
    openLanguagesPanel();
}

void PDFAppOcrBatchRecognitionPanel::onLanguagesChosen(const QStringList& languages)
{
    if (!m_gui)
    {
        return;
    }
    PDFOCRBatchSettings settings = m_gui->getSettings();
    settings.languages = languages;
    m_gui->setSettings(settings);
}

void PDFAppOcrBatchRecognitionPanel::onManageClicked()
{
    // The language manager of the application (foreign code): the last call
    if (m_gui)
    {
        m_gui->requestLanguageManager();
    }
}

void PDFAppOcrBatchRecognitionPanel::onModelsChosen(int value)
{
    if (!m_gui)
    {
        return;
    }
    PDFOCRBatchSettings settings = m_gui->getSettings();
    settings.modelProfile = PDFOCRModelProfile(value);
    m_gui->setSettings(settings);
}

void PDFAppOcrBatchRecognitionPanel::onExistingTextChosen(int value)
{
    if (!m_gui)
    {
        return;
    }
    PDFOCRBatchSettings settings = m_gui->getSettings();
    settings.existingText = PDFOCRExistingTextPolicy(value);
    m_gui->setSettings(settings);
}

void PDFAppOcrBatchRecognitionPanel::onMixedPagesChosen(int value)
{
    if (!m_gui)
    {
        return;
    }
    PDFOCRBatchSettings settings = m_gui->getSettings();
    settings.mixedPages = PDFOCRRunPolicy::MixedPages(value);
    m_gui->setSettings(settings);
}

void PDFAppOcrBatchRecognitionPanel::onPageErrorsClicked(bool isChecked)
{
    if (!m_gui)
    {
        return;
    }
    PDFOCRBatchSettings settings = m_gui->getSettings();
    settings.allowPageErrors = isChecked;
    m_gui->setSettings(settings);
}

void PDFAppOcrBatchRecognitionPanel::onReducedResolutionClicked(bool isChecked)
{
    if (!m_gui)
    {
        return;
    }
    PDFOCRBatchSettings settings = m_gui->getSettings();
    settings.allowReducedResolution = isChecked;
    m_gui->setSettings(settings);
}

void PDFAppOcrBatchRecognitionPanel::onStateChanged()
{
    if (!m_gui)
    {
        return;
    }
    updateTop();
    updateRecognition();
    updateFacts();
}

void PDFAppOcrBatchRecognitionPanel::updateTop()
{
    using Texts = PDFAppOcrBatchTexts;

    const PDFOCRBatchJob* job = m_gui->getJob();
    const bool isRunning = m_gui->isRunning();
    const bool isFinished = !isRunning && m_gui->isResultCurrent();
    const bool isCanceled = isFinished && m_gui->getSummary().outcome.status == PDFOCRPartStatus::Canceled;
    const PDFOCRBatchBlock block = isRunning || isFinished || !job || job->getFileCount() <= 0 ? PDFOCRBatchBlock::None : m_gui->getBlock();

    // Frame convert-ocr-batch-blocked
    if (m_blockedCallout)
    {
        if (block != PDFOCRBatchBlock::None)
        {
            m_blockedCallout->setTexts(Texts::getBlockedTitle(), Texts::getBlockedText(block, m_gui->getBlockNames()));
        }
        m_blockedCallout->setVisible(block != PDFOCRBatchBlock::None);
    }

    // Frame convert-ocr-batch-done (a stopped batch amber)
    if (m_finishedCallout)
    {
        if (isFinished && !isCanceled)
        {
            m_finishedCallout->setTexts(Texts::getFinishedTitle(m_gui->getSummary()), Texts::getFinishedText(m_gui->getSummary()));
        }
        m_finishedCallout->setVisible(isFinished && !isCanceled);
    }
    if (m_stoppedCallout)
    {
        if (isCanceled)
        {
            m_stoppedCallout->setTexts(Texts::getFinishedTitle(m_gui->getSummary()), Texts::getFinishedText(m_gui->getSummary()));
        }
        m_stoppedCallout->setVisible(isCanceled);
    }

    // Frame convert-ocr-batch-running: the card of the polled progress (its texts are its accessible text)
    if (m_progressCard)
    {
        if (isRunning && job)
        {
            const PDFOCRBatchProgress& progress = m_gui->getLastProgress();
            const QString name = progress.currentFile >= 0 && progress.currentFile < job->getFileCount() ? Texts::getFileName(job->getFile(progress.currentFile).fileName) : QString();
            const QString title = Texts::getProgressTitle(progress, name);
            const QString step = Texts::getProgressStep(progress);
            m_progressCard->setProgress(Texts::getProgressPercentage(progress), title, step, QString());
            m_progressCard->setAccessibleName(title);
            m_progressCard->setAccessibleDescription(step);
        }
        m_progressCard->setVisible(isRunning);
    }
}

void PDFAppOcrBatchRecognitionPanel::updateRecognition()
{
    using Helper = PDFAppOcrBatchPanelsHelper;

    const PDFOCRBatchSettings& settings = m_gui->getSettings();
    const PDFOCRConfiguration& source = m_gui->getSourceConfiguration();

    // The text of the box of the languages: made again only when the languages or the model list change (it reads the
    // model list; R13b-3: a list read after the box was made gives the names)
    const QStringList languages = getLanguages();
    const quint64 modelListGeneration = m_gui->getModelListGeneration();
    if (m_languagesBox && (!m_isLanguagesTextValid || languages != m_shownLanguages || modelListGeneration != m_shownModelListGeneration))
    {
        m_shownModelListGeneration = modelListGeneration;
        QStringList names;
        for (const PDFOCRLanguageEntry& entry : getLanguageEntries(languages))
        {
            if (entry.isSelected)
            {
                names << (entry.name.isEmpty() ? entry.modelId : entry.name);
            }
        }
        const QString text = PDFAppOcrLanguagesPanel::getButtonText(names);
        m_languagesBox->setItemText(0, text);
        // Plain text (R13b-2): a language without a name in the list is its code from the stored settings
        m_languagesBox->setToolTip(PDFAppPlainText::toToolTip(text));
        m_shownLanguages = languages;
        m_isLanguagesTextValid = true;
    }

    if (m_modelsBox)
    {
        m_modelsBox->setValue(int(settings.modelProfile.value_or(source.profile)));
    }
    if (m_existingTextBox)
    {
        PDFOCRExistingTextPolicy policy = settings.existingText.value_or(source.existingTextPolicy);
        if (policy == PDFOCRExistingTextPolicy::AddInRegions)
        {
            policy = PDFOCRExistingTextPolicy::OnlyPagesWithoutText;
        }
        m_existingTextBox->setValue(int(policy));
    }
    if (m_mixedPagesBox)
    {
        m_mixedPagesBox->setValue(int(settings.mixedPages));
    }
    Helper::setChecked(m_pageErrorsBox, settings.allowPageErrors);
    Helper::setChecked(m_reducedResolutionBox, settings.allowReducedResolution);

    // Locked while the batch runs; "Manage…" needs the language manager of the application
    const QString runRefusal = m_gui->isRunning() ? PDFOCRBatchJob::getBlockText(PDFOCRBatchBlock::Running) : QString();
    PDFAppOcrBatchControls::setEnabledWithReason(m_recognitionCard, runRefusal);
    const PDFOCRBatchJob* job = m_gui->getJob();
    const PDFOCRRuntime* runtime = job ? job->getRuntime() : nullptr;
    if (runRefusal.isEmpty())
    {
        PDFAppOcrBatchControls::setEnabledWithReason(m_manageLink, runtime && runtime->hasLanguageManager() ? QString() : tr("The language manager is not available"));
    }
}

void PDFAppOcrBatchRecognitionPanel::updateFacts()
{
    const PDFOCRBatchSettings& settings = m_gui->getSettings();
    const PDFOCRConfiguration& source = m_gui->getSourceConfiguration();

    if (m_settingsFacts)
    {
        QString sourceText = tr("Last settings");
        if (m_gui->isProfileSource())
        {
            sourceText = tr("Profile %1").arg(settings.profileName);
        }
        else if (!settings.profileName.isEmpty())
        {
            sourceText = tr("Last settings – the profile %1 is not available").arg(settings.profileName);
        }
        m_settingsFacts->setValue(0, sourceText);
        m_settingsFacts->setValue(1, getEngineText(source.engineId));
        m_settingsFacts->setValue(2, std::isfinite(source.dpi) ? tr("%1 DPI").arg(PDFAppLocale::formatNumber(qRound(source.dpi))) : PDFAppOcrBatchTexts::getNoneText());
        m_settingsFacts->setValue(3, getLayoutText(source.layout));
        m_settingsFacts->setValue(4, getPreprocessingText(source.preprocessing));
        m_settingsFacts->setValue(5, PDFAppLocale::formatNumber(source.userWords.size()));
    }

    if (m_batchFacts)
    {
        // "6 · 109 pages": the counts the job keeps (no walk over the list)
        const PDFOCRBatchJob* job = m_gui->getJob();
        const int fileCount = job ? job->getFileCount() : 0;
        const qint64 pageCount = job ? job->getKnownPageCount() : 0;
        QString filesText = PDFAppLocale::formatNumber(fileCount);
        if (pageCount > 0)
        {
            const int pages = int(qMin<qint64>(pageCount, std::numeric_limits<int>::max()));
            filesText = tr("%1 · %2").arg(filesText, pages == 1 ? tr("%Ln page", nullptr, pages) : tr("%Ln pages", nullptr, pages));
        }
        m_batchFacts->setValue(0, filesText);
        m_batchFacts->setValue(1, PDFAppOcrBatchTexts::getOutputsText(settings, true));
        m_batchFacts->setValue(2, settings.folder == PDFOCRBatchSettings::Folder::Chosen ? tr("Chosen folder") : tr("Next to originals"));
    }
}

}   // namespace pdf

#include "moc_pdfappocrbatchpanels.cpp"
