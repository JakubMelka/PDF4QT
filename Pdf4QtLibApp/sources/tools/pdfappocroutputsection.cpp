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

#include "pdfappocroutputsection.h"
#include "pdfapplocale.h"
#include "pdfappleaveflow.h"
#include "pdfappocrcompressionpreview.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrpagemenu.h"
#include "pdfappocrsettingsbinder.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolhost.h"
#include "pdfapptoolpanelbuilder.h"
#include "pdfapptoolpanelparts.h"
#include "pdfcomponentbuttons.h"
#include "pdfdeferreddeletion.h"
#include "pdfocrapplyplan.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrsession.h"
#include "pdfthemeiconengine.h"
#include "pdfthememanager.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLocale>
#include <QVBoxLayout>

#include <algorithm>

namespace pdf
{

/// Helpers of the Output block
class PDFAppOcrOutputBlockHelper
{
public:
    PDFAppOcrOutputBlockHelper() = delete;

    /// A check box with its hint under it, in one widget (the rule of the hidden controls hides both)
    static QWidget* createCheckField(const QString& objectName, const QString& text, const QString& hint, QWidget* parent, QCheckBox** checkBox)
    {
        QWidget* field = new QWidget(parent);
        QVBoxLayout* layout = new QVBoxLayout(field);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(2);
        QCheckBox* box = new QCheckBox(text, field);
        box->setObjectName(objectName);
        layout->addWidget(box);
        PDFLabel* hintLabel = new PDFLabel(hint, PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, field);
        hintLabel->setWordWrap(true);
        layout->addWidget(hintLabel);
        *checkBox = box;
        return field;
    }

    static QWidget* createListField(const QString& label, PDFAppOcrChoiceBox* box, QWidget* parent)
    {
        QWidget* field = new QWidget(parent);
        QVBoxLayout* layout = new QVBoxLayout(field);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(6);
        layout->addWidget(new PDFLabel(label, PDFThemeFonts::Role::Body, PDFThemeColors::TextPrimary, field));
        box->setParent(field);
        box->setAccessibleName(label);
        layout->addWidget(box);
        return field;
    }

    /// A spin of a value of the compression with its bounds
    static PDFSpinBox* createSpin(const QString& objectName, const QString& accessibleName, int minimum, int maximum, int step, const QString& suffix, QWidget* parent)
    {
        PDFSpinBox* spin = new PDFSpinBox(parent);
        spin->setObjectName(objectName);
        spin->setRange(minimum, maximum);
        spin->setSingleStep(step);
        if (!suffix.isEmpty())
        {
            spin->setDisplaySuffix(suffix);
        }
        spin->setAccessibleName(accessibleName);
        return spin;
    }

    /// A control enabled, or disabled with its reason as its tooltip and accessible description
    static void setEnabledWithReason(QWidget* control, const QString& reason)
    {
        if (!control)
        {
            return;
        }
        control->setEnabled(reason.isEmpty());
        control->setToolTip(reason);
        control->setAccessibleDescription(reason);
    }

    /// The pages a write takes now (the kept forecast of the workspace: nothing is planned here)
    static std::vector<PDFInteger> getPagesToWrite(const PDFAppOcrWorkspace* workspace)
    {
        if (!workspace || workspace->isShutDown() || !workspace->getState() || !workspace->getState()->getEnvironment())
        {
            return std::vector<PDFInteger>();
        }
        return workspace->getApplyForecast().pagesToWrite;
    }
};

PDFAppOcrOutputBlock::PDFAppOcrOutputBlock(PDFAppOcrWorkspace* workspace, QWidget* parent) :
    BaseClass(parent),
    m_workspace(workspace)
{
    using Helper = PDFAppOcrOutputBlockHelper;

    setObjectName(QStringLiteral("ocrOutputBlock"));
    PDFAppOcrSettingsBinder::loadOptions(workspace);

    // The excluded images of the preview belong to one revision (the rule of the binder)
    PDFAppOcrSettingsBinder::attachRevisionRule(workspace);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(PDFAppToolPanelBuilder::SECTION_GAP);

    // Apply to PDF
    layout->addWidget(new PDFAppToolSectionHeader(tr("Apply to PDF"), QString(), this));
    PDFAppToolCard* applyCard = new PDFAppToolCard(this);
    applyCard->setObjectName(QStringLiteral("ocrApplyOptions"));
    applyCard->setFieldSpacing();
    layout->addWidget(applyCard);

    QCheckBox* onlyReviewed = nullptr;
    m_onlyReviewedField = Helper::createCheckField(QStringLiteral("ocrOnlyReviewedWords"), tr("Write only reviewed words"),
                                                   tr("Words you have not confirmed or corrected are left out of the text layer."), applyCard, &onlyReviewed);
    m_onlyReviewed = onlyReviewed;
    applyCard->getBodyLayout()->addWidget(m_onlyReviewedField);

    // R11a-20: with the option on, how many words a write takes - before the write (the kept
    // forecast of the workspace; nothing walks the document for it)
    m_onlyReviewedCount = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, m_onlyReviewedField);
    m_onlyReviewedCount->setObjectName(QStringLiteral("ocrOnlyReviewedCount"));
    m_onlyReviewedCount->setTextFormat(Qt::PlainText);
    m_onlyReviewedCount->setWordWrap(true);
    m_onlyReviewedField->layout()->addWidget(m_onlyReviewedCount);

    // The review is stage O3: without it no word can be confirmed and the option would refuse every
    // write (owner 2026-12-17: hidden until then, the rule of the hidden controls)
    PDFAppOcrFeatures::apply(m_onlyReviewedField, PDFAppOcrFeature::OnlyReviewedWords);

    QCheckBox* keepReviewData = nullptr;
    applyCard->getBodyLayout()->addWidget(Helper::createCheckField(QStringLiteral("ocrKeepReviewData"), tr("Keep review data in the document"),
                                                                   tr("Confidence and corrections are stored in the PDF, so the review can continue after reopening (larger file)."),
                                                                   applyCard, &keepReviewData));
    m_keepReviewData = keepReviewData;

    // Compress scanned images, with the tag "Lossy" of a lossy mode (frame convert-ocr-compression)
    PDFAppToolSectionHeader* compressionHeader = new PDFAppToolSectionHeader(tr("Compress scanned images"), QString(), this);
    m_lossyTag = new PDFTag(tr("Lossy"), compressionHeader);
    m_lossyTag->setObjectName(QStringLiteral("ocrCompressionLossyTag"));
    compressionHeader->addTitleWidget(m_lossyTag);
    layout->addWidget(compressionHeader);

    PDFAppToolCard* compressionCard = new PDFAppToolCard(this);
    compressionCard->setObjectName(QStringLiteral("ocrCompressionOptions"));
    compressionCard->setFieldSpacing();
    layout->addWidget(compressionCard);
    QVBoxLayout* compressionLayout = compressionCard->getBodyLayout();

    m_mode = new PDFAppOcrChoiceBox(QStringLiteral("ocrCompressionMode"), MODE_LIST_WIDTH, compressionCard);
    m_mode->setChoices(getModeChoices());
    compressionLayout->addWidget(Helper::createListField(tr("Mode"), m_mode, compressionCard));

    m_modeText = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, compressionCard);
    m_modeText->setObjectName(QStringLiteral("ocrCompressionText"));
    m_modeText->setTextFormat(Qt::PlainText);
    m_modeText->setWordWrap(true);
    compressionLayout->addWidget(m_modeText);

    m_encoding = new PDFAppOcrChoiceBox(QStringLiteral("ocrCompressionEncoding"), ENCODING_LIST_WIDTH, compressionCard);
    m_encoding->setChoices(getEncodingChoices());
    m_encodingField = Helper::createListField(tr("Encoding"), m_encoding, compressionCard);
    compressionLayout->addWidget(m_encodingField);

    // Threshold: the list and the value of the manual method side by side (frame convert-ocr-compression)
    m_thresholdField = new QWidget(compressionCard);
    m_thresholdField->setObjectName(QStringLiteral("ocrCompressionThresholdField"));
    {
        QVBoxLayout* fieldLayout = new QVBoxLayout(m_thresholdField);
        fieldLayout->setContentsMargins(0, 0, 0, 0);
        fieldLayout->setSpacing(6);
        fieldLayout->addWidget(new PDFLabel(tr("Threshold"), PDFThemeFonts::Role::Body, PDFThemeColors::TextPrimary, m_thresholdField));
        QHBoxLayout* rowLayout = new QHBoxLayout();
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(8);
        m_threshold = new PDFAppOcrChoiceBox(QStringLiteral("ocrCompressionThreshold"), THRESHOLD_LIST_WIDTH, m_thresholdField);
        m_threshold->setChoices(getThresholdChoices());
        m_threshold->setAccessibleName(tr("Threshold"));
        rowLayout->addWidget(m_threshold, 1);
        m_thresholdValue = Helper::createSpin(QStringLiteral("ocrCompressionThresholdValue"), tr("Threshold value"), 0, 255, 1, QString(), m_thresholdField);
        m_thresholdValue->setFixedWidth(70);
        rowLayout->addWidget(m_thresholdValue);
        fieldLayout->addLayout(rowLayout);
    }
    compressionLayout->addWidget(m_thresholdField);

    m_sharedImages = new QCheckBox(tr("Compress shared images too"), compressionCard);
    m_sharedImages->setObjectName(QStringLiteral("ocrCompressSharedImages"));
    compressionLayout->addWidget(m_sharedImages);

    // Custom: the settings of the image optimizer (drawn in no frame; the bounds of validate, the
    // defaults and bounds of the old dialog: 72 - 2 400 DPI, quality 1 - 100)
    m_customField = new QWidget(compressionCard);
    m_customField->setObjectName(QStringLiteral("ocrCompressionCustomField"));
    {
        QVBoxLayout* fieldLayout = new QVBoxLayout(m_customField);
        fieldLayout->setContentsMargins(0, 0, 0, 0);
        fieldLayout->setSpacing(6);
        QHBoxLayout* downsampleLayout = new QHBoxLayout();
        downsampleLayout->setContentsMargins(0, 0, 0, 0);
        downsampleLayout->setSpacing(8);
        m_downsample = new QCheckBox(tr("Downsample above"), m_customField);
        m_downsample->setObjectName(QStringLiteral("ocrCompressionDownsample"));
        downsampleLayout->addWidget(m_downsample, 1);
        m_downsampleDpi = Helper::createSpin(QStringLiteral("ocrCompressionDownsampleDpi"), tr("Downsample above"), 72, 2400, DPI_STEP, tr("DPI"), m_customField);
        m_downsampleDpi->setFixedWidth(110);
        downsampleLayout->addWidget(m_downsampleDpi);
        fieldLayout->addLayout(downsampleLayout);

        m_jpegQuality = Helper::createSpin(QStringLiteral("ocrCompressionJpegQuality"), tr("JPEG quality"), 1, 100, QUALITY_STEP, QString(), m_customField);
        m_jpegQuality->setFixedWidth(110);
        fieldLayout->addWidget(PDFAppToolCard::createFieldRow(tr("JPEG quality"), m_jpegQuality, m_customField));
    }
    compressionLayout->addWidget(m_customField);

    // Preview…, the row of the confirmation and the line of the estimate (frames 34, 35, 39)
    m_previewButton = new QPushButton(PDFThemeIcons::getIcon(QStringLiteral("eye")), tr("Preview…"), compressionCard);
    m_previewButton->setObjectName(QStringLiteral("ocrCompressionPreview"));
    QHBoxLayout* previewLayout = new QHBoxLayout();
    previewLayout->setContentsMargins(0, 0, 0, 0);
    previewLayout->addWidget(m_previewButton);
    previewLayout->addStretch(1);
    compressionLayout->addLayout(previewLayout);

    m_confirmedRow = new QWidget(compressionCard);
    m_confirmedRow->setObjectName(QStringLiteral("ocrCompressionConfirmed"));
    {
        QHBoxLayout* rowLayout = new QHBoxLayout(m_confirmedRow);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(6);
        QLabel* icon = new QLabel(m_confirmedRow);
        icon->setAccessibleName(QString());
        rowLayout->addWidget(icon);
        m_confirmedIcon = icon;
        m_confirmedText = new PDFLabel(QString(), PDFThemeFonts::Role::Body, PDFThemeColors::TextPrimary, m_confirmedRow);
        m_confirmedText->setObjectName(QStringLiteral("ocrCompressionConfirmedText"));
        m_confirmedText->setTextFormat(Qt::PlainText);
        m_confirmedText->setWordWrap(true);
        rowLayout->addWidget(m_confirmedText, 1);
    }
    compressionLayout->addWidget(m_confirmedRow);
    onThemeChanged();

    m_estimateText = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, compressionCard);
    m_estimateText->setObjectName(QStringLiteral("ocrCompressionEstimate"));
    m_estimateText->setTextFormat(Qt::PlainText);
    m_estimateText->setWordWrap(true);
    compressionLayout->addWidget(m_estimateText);

    // The estimate of the block: its own work (a child; it holds the state by a guarded pointer)
    m_compressionPreview = new PDFOCRCompressionPreview(workspace ? workspace->getState() : nullptr, this);

    // The controls and the estimate are children: plain connections
    connect(m_onlyReviewed.data(), &QCheckBox::clicked, this, &PDFAppOcrOutputBlock::onOnlyReviewedClicked);
    connect(m_keepReviewData.data(), &QCheckBox::clicked, this, &PDFAppOcrOutputBlock::onKeepReviewDataClicked);
    connect(m_mode.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrOutputBlock::onModeChosen);
    connect(m_encoding.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrOutputBlock::onEncodingChosen);
    connect(m_threshold.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrOutputBlock::onThresholdChosen);
    connect(m_thresholdValue.data(), &PDFSpinBox::valueEntered, this, &PDFAppOcrOutputBlock::onThresholdEntered);
    connect(m_sharedImages.data(), &QCheckBox::clicked, this, &PDFAppOcrOutputBlock::onSharedImagesClicked);
    connect(m_downsample.data(), &QCheckBox::clicked, this, &PDFAppOcrOutputBlock::onDownsampleClicked);
    connect(m_downsampleDpi.data(), &PDFSpinBox::valueEntered, this, &PDFAppOcrOutputBlock::onDownsampleDpiEntered);
    connect(m_jpegQuality.data(), &PDFSpinBox::valueEntered, this, &PDFAppOcrOutputBlock::onJpegQualityEntered);
    connect(m_previewButton.data(), &QPushButton::clicked, this, &PDFAppOcrOutputBlock::onPreviewClicked);
    connect(m_compressionPreview, &PDFOCRCompressionPreview::estimateReady, this, &PDFAppOcrOutputBlock::onEstimateReady);

    // The icon follows the theme (the manager belongs to the application: a foreign sender)
    PDFDeferredDeletion::connect(PDFThemeManager::getInstance(), &PDFThemeManager::themeChanged, this, &PDFAppOcrOutputBlock::onThemeChanged);

    if (workspace)
    {
        // The workspace and the session are outside of the subtree
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::changed, this, &PDFAppOcrOutputBlock::onWorkspaceChanged);
        if (PDFOCRDocumentState* state = workspace->getState())
        {
            PDFDeferredDeletion::connect(state->getSession(), &PDFOCRSession::configurationChanged, this, &PDFAppOcrOutputBlock::onConfigurationChanged);
        }
    }
    updateFromConfiguration();
}

PDFAppOcrOutputBlock::~PDFAppOcrOutputBlock()
{

}

void PDFAppOcrOutputBlock::registerContribution()
{
    PDFAppOcrContributions::addSection(PDFAppOcrSectionSlot::Output, std::make_shared<PDFAppOcrOutputSection>());
}

std::vector<PDFAppOcrChoice> PDFAppOcrOutputBlock::getModeChoices()
{
    // Frame convert-ocr-menus-output: the four modes; a lossy one is written only after the
    // confirmation of the preview (the gate of the planner)
    return { PDFAppOcrChoice{ int(PDFOCRCompressionMode::Off), tr("Off"), tr("The scanned images are not changed"), QStringLiteral("ban"), QString() },
             PDFAppOcrChoice{ int(PDFOCRCompressionMode::Lossless), tr("Lossless"), tr("JBIG2 generic region, CCITT G4 or Flate – only if smaller"), QStringLiteral("compress-auto"), QString() },
             PDFAppOcrChoice{ int(PDFOCRCompressionMode::BitonalTextScans), tr("Black and white text scans"), tr("Lossy – gray and color scans become black and white · opens the preview"), QStringLiteral("ink-coverage"), QString() },
             PDFAppOcrChoice{ int(PDFOCRCompressionMode::Custom), tr("Custom"), tr("Possibly lossy – image optimizer settings (JPEG, downsampling)"), QStringLiteral("sliders"), QString() } };
}

std::vector<PDFAppOcrChoice> PDFAppOcrOutputBlock::getEncodingChoices()
{
    // Frame convert-ocr-compression-menus (Encoding)
    return { PDFAppOcrChoice{ int(PDFOCRBitonalEncoding::Smallest), tr("Smallest result"), tr("JBIG2, CCITT G4 or Flate, whichever is the smallest"), QStringLiteral("compress-auto"), QString() },
             PDFAppOcrChoice{ int(PDFOCRBitonalEncoding::JBIG2), tr("JBIG2 (generic region)"), tr("Lossless, usually the smallest for text"), QString(), QStringLiteral("JB2") },
             PDFAppOcrChoice{ int(PDFOCRBitonalEncoding::CCITTGroup4), tr("CCITT G4"), tr("Lossless, read by every PDF reader"), QString(), QStringLiteral("G4") },
             PDFAppOcrChoice{ int(PDFOCRBitonalEncoding::Flate), tr("Flate"), tr("Lossless, general purpose"), QString(), QStringLiteral("FL") } };
}

std::vector<PDFAppOcrChoice> PDFAppOcrOutputBlock::getThresholdChoices()
{
    // Frame convert-ocr-compression-menus (Threshold)
    return { PDFAppOcrChoice{ int(PDFOCRThresholdMethod::Automatic), tr("Automatic (Otsu)"), tr("One threshold computed for every image"), QStringLiteral("threshold-auto"), QString() },
             PDFAppOcrChoice{ int(PDFOCRThresholdMethod::Adaptive), tr("Adaptive"), tr("A threshold for each area, for uneven lighting"), QStringLiteral("threshold-adaptive"), QString() },
             PDFAppOcrChoice{ int(PDFOCRThresholdMethod::Manual), tr("Manual"), tr("The value in the field next to the list, 0 – 255"), QStringLiteral("sliders"), QString() } };
}

QString PDFAppOcrOutputBlock::getModeText(PDFOCRCompressionMode mode)
{
    switch (mode)
    {
        case PDFOCRCompressionMode::Off:
            return tr("The scanned images are not changed.");
        case PDFOCRCompressionMode::Lossless:
            return tr("Black and white images are encoded by JBIG2 (generic region) or CCITT G4, gray and color images by Flate, only if the result is smaller. The pages look exactly the same.");
        case PDFOCRCompressionMode::BitonalTextScans:
            return tr("Gray and color text scans become black and white (JBIG2 or CCITT G4); pictures stay lossless.");
        case PDFOCRCompressionMode::Custom:
            return tr("The image optimizer chooses the encoding of each image (JPEG for photos) and may downsample it; the result can differ from the original.");
    }
    return QString();
}

QString PDFAppOcrOutputBlock::getOnlyReviewedCountText(const PDFAppOcrWorkspace* workspace, bool isOnlyReviewed)
{
    // Only with the option on and recognized words (the counts of the kept forecast). "Of N" are the
    // recognized words of all pages the request names, also of those left out because no word of
    // them is reviewed - the number of the result card (R11c-5)
    if (!isOnlyReviewed || !workspace || workspace->isShutDown() || !workspace->getState()->hasResults())
    {
        return QString();
    }

    const PDFOCRApplyForecast& forecast = workspace->getApplyForecast();
    if (forecast.recognizedWordCount <= 0)
    {
        return QString();
    }
    return tr("%1 of %Ln words are written: the words you have confirmed or corrected.", "", forecast.recognizedWordCount).arg(PDFAppLocale::formatNumber(forecast.writtenWordCount));
}

QString PDFAppOcrOutputBlock::getEstimateText(const PDFOCRCompressionEstimate& estimate, int pageCount)
{
    const int sampleCount = qMin(pageCount, PDFOCRCompressionPreview::EstimateSamplePages);
    const QString before = PDFAppLocale::formatDataSize(estimate.bytesBefore, 1, QLocale::DataSizeTraditionalFormat);
    const QString after = PDFAppLocale::formatDataSize(estimate.bytesAfter, 1, QLocale::DataSizeTraditionalFormat);
    const QString imagesText = pageCount == 1 ? tr("Images of 1 page to write: %1 → about %2") : tr("Images of %Ln pages to write: %1 → about %2", "", pageCount);
    return imagesText.arg(before, after) + QLatin1Char(' ') + (sampleCount == 1 ? tr("(estimated from 1 page).") : tr("(estimated from %Ln pages).", "", sampleCount));
}

QString PDFAppOcrOutputBlock::getEstimatingText()
{
    return tr("Estimating the size of the images…");
}

QString PDFAppOcrOutputBlock::getPreviewAfterRecognitionText()
{
    return tr("The size is estimated and the preview opens after the recognition.");
}

QString PDFAppOcrOutputBlock::getPreviewWhileApplyingText()
{
    return tr("The preview is not available while the text layer is being written.");
}

QString PDFAppOcrOutputBlock::getConfirmedText(int pageCount)
{
    return pageCount == 1 ? tr("Confirmed in the preview for 1 page") : tr("Confirmed in the preview for %Ln pages", "", pageCount);
}

QString PDFAppOcrOutputBlock::getNotConfirmedTitle()
{
    return tr("Lossy compression is not confirmed");
}

QString PDFAppOcrOutputBlock::getNotConfirmedStatusText()
{
    return tr("Apply to PDF: the lossy compression must be checked and confirmed in the preview first");
}

QString PDFAppOcrOutputBlock::getConfirmedStatusText(int pageCount)
{
    return pageCount == 1 ? tr("Lossy compression confirmed in the preview for 1 page") : tr("Lossy compression confirmed in the preview for %Ln pages", "", pageCount);
}

QString PDFAppOcrOutputBlock::getManualThresholdOnlyText()
{
    return tr("The value is used by the manual threshold only.");
}

QString PDFAppOcrOutputBlock::getDownsampleOffText()
{
    return tr("Turn on “Downsample above” to change the resolution.");
}

QString PDFAppOcrOutputBlock::getPreviewRefusal(const PDFAppOcrWorkspace* workspace)
{
    const PDFOCRDocumentState* state = workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
    if (!state || !state->getEnvironment() || !state->hasResults())
    {
        return getPreviewAfterRecognitionText();
    }
    if (state->getActivity() == PDFOCRActivity::Applying)
    {
        return getPreviewWhileApplyingText();
    }
    if (PDFAppOcrOutputBlockHelper::getPagesToWrite(workspace).empty())
    {
        return PDFOCRApplyPlanner::getNothingToWriteText();
    }
    return QString();
}

void PDFAppOcrOutputBlock::requestPreview()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (!workspace || PDFDeferredDeletion::isRetired(this) || m_previewDialog || !getPreviewRefusal(workspace).isEmpty())
    {
        return;
    }

    // Parented to the window, the dialog belongs to the block: its end closes the dialog unanswered
    PDFAppOcrCompressionPreviewDialog* dialog = new PDFAppOcrCompressionPreviewDialog(workspace, window());
    PDFDeferredDeletion::setOwner(dialog, this);
    m_previewDialog = dialog;

    // The dialog is parented to the window: a foreign sender
    PDFDeferredDeletion::connect(dialog, &PDFAppOcrCompressionPreviewDialog::confirmationChanged, this, &PDFAppOcrOutputBlock::onPreviewConfirmed);
    if (PDFAppDialogAnswer* answer = PDFAppDialogAnswer::show(dialog, this, &PDFAppOcrOutputBlock::onPreviewAnswered))
    {
        answer->setDeleteDialog(true);
    }
}

void PDFAppOcrOutputBlock::writeConfiguration(const PDFOCRConfiguration& configuration)
{
    QPointer<PDFAppOcrOutputBlock> guard(this);
    const bool isWritten = PDFAppOcrSettingsBinder::setConfiguration(m_workspace.data(), configuration, nullptr);
    if (guard && !isWritten)
    {
        updateFromConfiguration();
    }
}

void PDFAppOcrOutputBlock::writeCompression(const PDFOCRCompressionSettings& compression)
{
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    configuration.compression = compression;
    writeConfiguration(configuration);
}

void PDFAppOcrOutputBlock::onOnlyReviewedClicked(bool isChecked)
{
    // A hidden control writes nothing (the feature of stage O3); the last call: the request of a
    // write and its storage
    if (PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::OnlyReviewedWords))
    {
        PDFAppOcrSettingsBinder::setOnlyReviewedWords(m_workspace.data(), isChecked);
    }
}

void PDFAppOcrOutputBlock::onKeepReviewDataClicked(bool isChecked)
{
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    configuration.keepReviewDataInDocument = isChecked;
    writeConfiguration(configuration);
}

void PDFAppOcrOutputBlock::onModeChosen(int value)
{
    if (value < int(PDFOCRCompressionMode::Off) || value > int(PDFOCRCompressionMode::Custom))
    {
        updateFromConfiguration();
        return;
    }

    PDFOCRCompressionSettings compression = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data()).compression;
    const PDFOCRCompressionMode oldMode = compression.mode;
    compression.mode = PDFOCRCompressionMode(value);
    QPointer<PDFAppOcrOutputBlock> guard(this);
    writeCompression(compression);

    // A lossy mode chosen opens the preview (frame convert-ocr-menus-output, "opens the preview"):
    // from the event loop - the list is still in its activation
    if (guard && compression.isLossy() && compression.mode != oldMode && getPreviewRefusal(m_workspace.data()).isEmpty())
    {
        QMetaObject::invokeMethod(this, &PDFAppOcrOutputBlock::requestPreview, Qt::QueuedConnection);
    }
}

void PDFAppOcrOutputBlock::onEncodingChosen(int value)
{
    PDFOCRCompressionSettings compression = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data()).compression;
    compression.bitonalEncoding = PDFOCRBitonalEncoding(value);
    writeCompression(compression);
}

void PDFAppOcrOutputBlock::onThresholdChosen(int value)
{
    PDFOCRCompressionSettings compression = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data()).compression;
    compression.thresholdMethod = PDFOCRThresholdMethod(value);
    writeCompression(compression);
}

void PDFAppOcrOutputBlock::onThresholdEntered(int value)
{
    PDFOCRCompressionSettings compression = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data()).compression;
    compression.manualThreshold = value;
    writeCompression(compression);
}

void PDFAppOcrOutputBlock::onSharedImagesClicked(bool isChecked)
{
    PDFOCRCompressionSettings compression = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data()).compression;
    compression.compressSharedImages = isChecked;
    writeCompression(compression);
}

void PDFAppOcrOutputBlock::onDownsampleClicked(bool isChecked)
{
    PDFOCRCompressionSettings compression = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data()).compression;
    compression.downsample = isChecked;
    writeCompression(compression);
}

void PDFAppOcrOutputBlock::onDownsampleDpiEntered(int value)
{
    PDFOCRCompressionSettings compression = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data()).compression;
    compression.downsampleDpi = value;
    writeCompression(compression);
}

void PDFAppOcrOutputBlock::onJpegQualityEntered(int value)
{
    PDFOCRCompressionSettings compression = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data()).compression;
    compression.jpegQuality = value;
    writeCompression(compression);
}

void PDFAppOcrOutputBlock::onPreviewClicked()
{
    requestPreview();
}

void PDFAppOcrOutputBlock::onPreviewAnswered(int code)
{
    // The dialog stored its confirmation itself (onPreviewConfirmed); the answer only ends it. The
    // answer comes from QDialog::done of the dialog (alive, deleted later): a dialog closed by a new
    // revision tells why
    Q_UNUSED(code);
    const QString reason = m_previewDialog ? m_previewDialog->getClosedReason() : QString();
    m_previewDialog.clear();
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    QPointer<PDFAppOcrOutputBlock> guard(this);
    updateFromConfiguration();
    if (guard && !reason.isEmpty())
    {
        // The last call: a transient message of the host of the tool
        m_lastMessage = reason;
        if (PDFAppToolHost* host = PDFAppOcrPageCommands::getHost(m_workspace.data()))
        {
            host->showTransientMessage(reason);
        }
    }
}

void PDFAppOcrOutputBlock::onPreviewConfirmed()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    updateFromConfiguration();
    Q_EMIT confirmationChanged();
}

void PDFAppOcrOutputBlock::onWorkspaceChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        updateFromConfiguration();
    }
}

void PDFAppOcrOutputBlock::onConfigurationChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        updateFromConfiguration();
    }
}

void PDFAppOcrOutputBlock::onEstimateReady()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        m_isEstimating = false;
        updateFromConfiguration();
    }
}

void PDFAppOcrOutputBlock::onThemeChanged()
{
    if (m_confirmedIcon)
    {
        m_confirmedIcon->setPixmap(PDFThemeIcons::getIcon(QStringLiteral("check")).pixmap(QSize(16, 16), devicePixelRatioF()));
    }
}

void PDFAppOcrOutputBlock::updateEstimate()
{
    // The estimate of the settings and the pages of now - asked again only when they differ from
    // the last asked ones and nothing runs (the pages of a run change at every page)
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRDocumentState* state = workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
    const PDFOCRCompressionSettings compression = PDFAppOcrSettingsBinder::getConfiguration(workspace).compression;
    if (!state || !state->getEnvironment() || !compression.isEnabled() || state->getActivity() != PDFOCRActivity::None)
    {
        return;
    }

    EstimateKey key;
    key.revision = state->getRevision();
    key.settings = compression;
    key.pages = PDFAppOcrOutputBlockHelper::getPagesToWrite(workspace);
    if (key.pages.empty() || (m_hasEstimateKey && key == m_estimateKey))
    {
        return;
    }

    m_estimateKey = std::move(key);
    m_hasEstimateKey = true;
    const PDFOCRPartOutcome outcome = m_compressionPreview->requestEstimate(compression);
    m_isEstimating = outcome.isDone();
    m_estimateRefusal = outcome.isDone() ? QString() : outcome.reason;
}

void PDFAppOcrOutputBlock::updateFromConfiguration()
{
    using Helper = PDFAppOcrOutputBlockHelper;

    PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(workspace);
    const PDFOCRCompressionSettings& compression = configuration.compression;
    const PDFOCRCompressionMode mode = compression.mode;
    const bool isEnabled = compression.isEnabled();

    const bool isOnlyReviewed = PDFAppOcrSettingsBinder::getApplyRequest(workspace).onlyReviewedWords;
    if (m_onlyReviewed)
    {
        m_onlyReviewed->setChecked(isOnlyReviewed);
    }
    if (m_onlyReviewedCount)
    {
        m_onlyReviewedCount->setText(getOnlyReviewedCountText(workspace, isOnlyReviewed));
        m_onlyReviewedCount->setVisible(!m_onlyReviewedCount->text().isEmpty());
    }
    if (m_keepReviewData)
    {
        m_keepReviewData->setChecked(configuration.keepReviewDataInDocument);
    }

    // The mode of the configuration as it is: a lossy one is shown (and written only when confirmed)
    if (m_lossyTag)
    {
        PDFAppOcrFeatures::apply(m_lossyTag, PDFAppOcrFeature::OutputSection, compression.isLossy());
    }
    if (m_mode)
    {
        m_mode->setValue(int(mode));
    }
    if (m_modeText)
    {
        m_modeText->setText(getModeText(mode));
    }
    if (m_encoding)
    {
        m_encoding->setValue(int(compression.bitonalEncoding));
    }
    PDFAppOcrFeatures::apply(m_encodingField, PDFAppOcrFeature::OutputSection, isEnabled);
    if (m_threshold && m_thresholdValue)
    {
        m_threshold->setValue(int(compression.thresholdMethod));
        if (!m_thresholdValue->hasFocus())
        {
            m_thresholdValue->setValue(compression.manualThreshold);
        }
        Helper::setEnabledWithReason(m_thresholdValue, compression.thresholdMethod == PDFOCRThresholdMethod::Manual ? QString() : getManualThresholdOnlyText());
    }
    PDFAppOcrFeatures::apply(m_thresholdField, PDFAppOcrFeature::OutputSection, mode == PDFOCRCompressionMode::BitonalTextScans);
    if (m_sharedImages)
    {
        m_sharedImages->setChecked(compression.compressSharedImages);
        PDFAppOcrFeatures::apply(m_sharedImages, PDFAppOcrFeature::OutputSection, isEnabled);
    }
    if (m_downsample && m_downsampleDpi && m_jpegQuality)
    {
        m_downsample->setChecked(compression.downsample);
        if (!m_downsampleDpi->hasFocus())
        {
            m_downsampleDpi->setValue(compression.downsampleDpi);
        }
        if (!m_jpegQuality->hasFocus())
        {
            m_jpegQuality->setValue(compression.jpegQuality);
        }
        Helper::setEnabledWithReason(m_downsampleDpi, compression.downsample ? QString() : getDownsampleOffText());
    }
    PDFAppOcrFeatures::apply(m_customField, PDFAppOcrFeature::OutputSection, mode == PDFOCRCompressionMode::Custom);

    // Preview… with its reason (frame 34 before the result)
    const QString previewRefusal = getPreviewRefusal(workspace);
    Helper::setEnabledWithReason(m_previewButton, previewRefusal);
    PDFAppOcrFeatures::apply(m_previewButton, PDFAppOcrFeature::OutputSection, isEnabled);

    // The row of the confirmation: the rule of the planner over the pages of now (frame 39)
    const PDFOCRDocumentState* state = workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
    const std::vector<PDFInteger> pages = Helper::getPagesToWrite(workspace);
    const int confirmedCount = state && compression.isLossy() ? PDFOCRApplyPlanner::getConfirmedPageCount(state, compression, pages) : 0;
    if (m_confirmedText)
    {
        m_confirmedText->setText(confirmedCount > 0 ? getConfirmedText(confirmedCount) : QString());
    }
    PDFAppOcrFeatures::apply(m_confirmedRow, PDFAppOcrFeature::OutputSection, confirmedCount > 0);

    // The line of the estimate
    updateEstimate();
    QString estimateText;
    if (!previewRefusal.isEmpty() && pages.empty())
    {
        estimateText = previewRefusal;
    }
    else if (m_isEstimating)
    {
        estimateText = getEstimatingText();
    }
    else if (!m_estimateRefusal.isEmpty())
    {
        estimateText = m_estimateRefusal;
    }
    else if (m_hasEstimateKey && m_estimateKey.settings == compression && m_estimateKey.pages == pages)
    {
        const PDFOCRCompressionEstimate estimate = m_compressionPreview->getEstimate();
        if (estimate.outcome.isDone() && state && state->isCurrentRevision(estimate.revision))
        {
            estimateText = getEstimateText(estimate, int(pages.size()));
        }
        else if (estimate.outcome.status == PDFOCRPartStatus::Failed || estimate.outcome.status == PDFOCRPartStatus::Refused)
        {
            estimateText = estimate.outcome.reason;
        }
    }
    if (m_estimateText)
    {
        m_estimateText->setText(estimateText);
        PDFAppOcrFeatures::apply(m_estimateText, PDFAppOcrFeature::OutputSection, isEnabled && !estimateText.isEmpty());
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrOutputSection
// -------------------------------------------------------------------------

QWidget* PDFAppOcrOutputSection::createBlock(PDFAppOcrWorkspace* workspace, QWidget* parent) const
{
    return new PDFAppOcrOutputBlock(workspace, parent);
}

}   // namespace pdf

#include "moc_pdfappocroutputsection.cpp"
