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
#include "pdfappocrfeatures.h"
#include "pdfappocrsettingsbinder.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolpanelbuilder.h"
#include "pdfapptoolpanelparts.h"
#include "pdfdeferreddeletion.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrheadlessrun.h"

#include <QCheckBox>
#include <QVBoxLayout>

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
};

PDFAppOcrOutputBlock::PDFAppOcrOutputBlock(PDFAppOcrWorkspace* workspace, QWidget* parent) :
    BaseClass(parent),
    m_workspace(workspace)
{
    using Helper = PDFAppOcrOutputBlockHelper;

    setObjectName(QStringLiteral("ocrOutputBlock"));
    PDFAppOcrSettingsBinder::loadOptions(workspace);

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

    // Compress scanned images
    layout->addWidget(new PDFAppToolSectionHeader(tr("Compress scanned images"), QString(), this));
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
    m_modeText->setWordWrap(true);
    compressionLayout->addWidget(m_modeText);

    m_encoding = new PDFAppOcrChoiceBox(QStringLiteral("ocrCompressionEncoding"), ENCODING_LIST_WIDTH, compressionCard);
    m_encoding->setChoices(getEncodingChoices());
    m_encodingField = Helper::createListField(tr("Encoding"), m_encoding, compressionCard);
    compressionLayout->addWidget(m_encodingField);

    m_sharedImages = new QCheckBox(tr("Compress shared images too"), compressionCard);
    m_sharedImages->setObjectName(QStringLiteral("ocrCompressSharedImages"));
    compressionLayout->addWidget(m_sharedImages);

    // The controls are children: plain connections
    connect(m_onlyReviewed.data(), &QCheckBox::clicked, this, &PDFAppOcrOutputBlock::onOnlyReviewedClicked);
    connect(m_keepReviewData.data(), &QCheckBox::clicked, this, &PDFAppOcrOutputBlock::onKeepReviewDataClicked);
    connect(m_mode.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrOutputBlock::onModeChosen);
    connect(m_encoding.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrOutputBlock::onEncodingChosen);
    connect(m_sharedImages.data(), &QCheckBox::clicked, this, &PDFAppOcrOutputBlock::onSharedImagesClicked);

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
    // Frame convert-ocr-menus-output: the rows of the modes, offered by the one rule of stage O2
    std::vector<PDFAppOcrChoice> choices;
    for (const PDFOCRCompressionMode mode : { PDFOCRCompressionMode::Off, PDFOCRCompressionMode::Lossless, PDFOCRCompressionMode::BitonalTextScans, PDFOCRCompressionMode::Custom })
    {
        if (!PDFOCRHeadlessRun::isCompressionModeAllowed(mode))
        {
            continue;
        }

        switch (mode)
        {
            case PDFOCRCompressionMode::Off:
                choices.push_back(PDFAppOcrChoice{ int(mode), tr("Off"), tr("The scanned images are not changed"), QStringLiteral("ban"), QString() });
                break;
            case PDFOCRCompressionMode::Lossless:
                choices.push_back(PDFAppOcrChoice{ int(mode), tr("Lossless"), tr("JBIG2 generic region, CCITT G4 or Flate – only if smaller"), QStringLiteral("compress-auto"), QString() });
                break;
            case PDFOCRCompressionMode::BitonalTextScans:
                choices.push_back(PDFAppOcrChoice{ int(mode), tr("Black and white text scans"), tr("Lossy – gray and color scans become black and white · opens the preview"), QStringLiteral("ink-coverage"), QString() });
                break;
            case PDFOCRCompressionMode::Custom:
                choices.push_back(PDFAppOcrChoice{ int(mode), tr("Custom"), tr("Possibly lossy – image optimizer settings (JPEG, downsampling)"), QStringLiteral("sliders"), QString() });
                break;
        }
    }
    return choices;
}

std::vector<PDFAppOcrChoice> PDFAppOcrOutputBlock::getEncodingChoices()
{
    // Frame convert-ocr-compression-menus (Encoding)
    return { PDFAppOcrChoice{ int(PDFOCRBitonalEncoding::Smallest), tr("Smallest result"), tr("JBIG2, CCITT G4 or Flate, whichever is the smallest"), QStringLiteral("compress-auto"), QString() },
             PDFAppOcrChoice{ int(PDFOCRBitonalEncoding::JBIG2), tr("JBIG2 (generic region)"), tr("Lossless, usually the smallest for text"), QString(), QStringLiteral("JB2") },
             PDFAppOcrChoice{ int(PDFOCRBitonalEncoding::CCITTGroup4), tr("CCITT G4"), tr("Lossless, read by every PDF reader"), QString(), QStringLiteral("G4") },
             PDFAppOcrChoice{ int(PDFOCRBitonalEncoding::Flate), tr("Flate"), tr("Lossless, general purpose"), QString(), QStringLiteral("FL") } };
}

QString PDFAppOcrOutputBlock::getModeText(PDFOCRCompressionMode mode)
{
    switch (mode)
    {
        case PDFOCRCompressionMode::Off:
            return tr("The scanned images are not changed.");
        case PDFOCRCompressionMode::Lossless:
            return tr("Black and white images are encoded by JBIG2 (generic region) or CCITT G4, gray and color images by Flate, only if the result is smaller. The pages look exactly the same.");
        default:
            break;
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

void PDFAppOcrOutputBlock::writeConfiguration(const PDFOCRConfiguration& configuration)
{
    QPointer<PDFAppOcrOutputBlock> guard(this);
    const bool isWritten = PDFAppOcrSettingsBinder::setConfiguration(m_workspace.data(), configuration, nullptr);
    if (guard && !isWritten)
    {
        updateFromConfiguration();
    }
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
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    if (!PDFOCRHeadlessRun::isCompressionModeAllowed(PDFOCRCompressionMode(value)))
    {
        // Never a mode the rule does not allow (the list does not offer one)
        updateFromConfiguration();
        return;
    }
    configuration.compression.mode = PDFOCRCompressionMode(value);
    writeConfiguration(configuration);
}

void PDFAppOcrOutputBlock::onEncodingChosen(int value)
{
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    configuration.compression.bitonalEncoding = PDFOCRBitonalEncoding(value);
    writeConfiguration(configuration);
}

void PDFAppOcrOutputBlock::onSharedImagesClicked(bool isChecked)
{
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    configuration.compression.compressSharedImages = isChecked;
    writeConfiguration(configuration);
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

void PDFAppOcrOutputBlock::updateFromConfiguration()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(workspace);

    // What a write takes: a mode the rule does not allow is Off
    const PDFOCRCompressionSettings compression = PDFAppOcrSettingsBinder::getWriteCompression(configuration);
    const bool isLossless = compression.mode == PDFOCRCompressionMode::Lossless;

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
    if (m_mode)
    {
        m_mode->setValue(int(compression.mode));
    }
    if (m_modeText)
    {
        m_modeText->setText(getModeText(compression.mode));
    }
    if (m_encoding)
    {
        m_encoding->setValue(int(compression.bitonalEncoding));
    }
    if (m_encodingField)
    {
        PDFAppOcrFeatures::apply(m_encodingField, PDFAppOcrFeature::OutputSection, isLossless);
    }
    if (m_sharedImages)
    {
        m_sharedImages->setChecked(compression.compressSharedImages);
        PDFAppOcrFeatures::apply(m_sharedImages, PDFAppOcrFeature::OutputSection, isLossless);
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
