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

#include "pdfappocrimagesection.h"
#include "pdfaccenthue.h"
#include "pdfapplocale.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrsettingsbinder.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolpanelbuilder.h"
#include "pdfapptoolpanelparts.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocument.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrpagepreparer.h"

#include <QCheckBox>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace pdf
{

PDFAppOcrImageBlock::PDFAppOcrImageBlock(PDFAppOcrWorkspace* workspace, QWidget* parent) :
    BaseClass(parent),
    m_workspace(workspace)
{
    setObjectName(QStringLiteral("ocrImageBlock"));
    PDFAppOcrSettingsBinder::loadOptions(workspace);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(PDFAppToolPanelBuilder::SECTION_GAP);
    layout->addWidget(new PDFAppToolSectionHeader(tr("Image"), QString(), this));

    PDFAppToolCard* card = new PDFAppToolCard(this);
    card->setObjectName(QStringLiteral("ocrImageFields"));
    card->setFieldSpacing();
    layout->addWidget(card);
    QVBoxLayout* cardLayout = card->getBodyLayout();

    // A list: the label above it, the label is its accessible name
    m_resolution = new PDFAppOcrChoiceBox(QStringLiteral("ocrResolution"), LIST_WIDTH, card);
    m_resolution->setChoices(getResolutionChoices());
    QWidget* resolutionField = new QWidget(card);
    {
        QVBoxLayout* fieldLayout = new QVBoxLayout(resolutionField);
        fieldLayout->setContentsMargins(0, 0, 0, 0);
        fieldLayout->setSpacing(6);
        fieldLayout->addWidget(new PDFLabel(tr("Resolution"), PDFThemeFonts::Role::Body, PDFThemeColors::TextPrimary, resolutionField));
        m_resolution->setParent(resolutionField);
        m_resolution->setAccessibleName(tr("Resolution"));
        fieldLayout->addWidget(m_resolution);
    }
    cardLayout->addWidget(resolutionField);

    // "Custom resolution" (frame convert-ocr-menus-image): the bounds of PDFOCRConfiguration
    m_customResolution = new PDFSpinBox(card);
    m_customResolution->setObjectName(QStringLiteral("ocrCustomResolution"));
    m_customResolution->setRange(int(PDFOCRConfiguration::MinimumDpi), int(PDFOCRConfiguration::MaximumDpi));
    m_customResolution->setSingleStep(RESOLUTION_STEP);
    m_customResolution->setDisplaySuffix(tr("DPI"));
    m_customResolution->setAccessibleName(tr("Custom resolution"));
    m_customResolution->setFixedWidth(PDFAppToolCard::FIELD_WIDTH - 40);
    m_customRow = PDFAppToolCard::createFieldRow(tr("Custom resolution"), m_customResolution, card);
    cardLayout->addWidget(m_customRow);

    for (const auto& [box, label] : { std::make_pair(&m_rotation, tr("Rotation")), std::make_pair(&m_binarization, tr("Binarization")) })
    {
        const bool isRotation = box == &m_rotation;
        PDFAppOcrChoiceBox* choiceBox = new PDFAppOcrChoiceBox(isRotation ? QStringLiteral("ocrRotation") : QStringLiteral("ocrBinarization"), isRotation ? LIST_WIDTH : BINARIZATION_LIST_WIDTH, card);
        choiceBox->setChoices(isRotation ? getRotationChoices() : getBinarizationChoices());
        choiceBox->setAccessibleName(label);
        QWidget* field = new QWidget(card);
        QVBoxLayout* fieldLayout = new QVBoxLayout(field);
        fieldLayout->setContentsMargins(0, 0, 0, 0);
        fieldLayout->setSpacing(6);
        fieldLayout->addWidget(new PDFLabel(label, PDFThemeFonts::Role::Body, PDFThemeColors::TextPrimary, field));
        choiceBox->setParent(field);
        fieldLayout->addWidget(choiceBox);
        cardLayout->addWidget(field);
        *box = choiceBox;
    }

    m_pageSize = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, card);
    m_pageSize->setObjectName(QStringLiteral("ocrPageSize"));
    m_pageSize->setTextFormat(Qt::PlainText);
    m_pageSize->setWordWrap(true);
    cardLayout->addWidget(m_pageSize);

    m_reduce = createCheckBox(QStringLiteral("ocrReduceLargePages"), tr("Reduce resolution of large pages"), card);
    cardLayout->addWidget(m_reduce);
    PDFLabel* reduceHint = new PDFLabel(tr("When off, a page too large for the memory fails with an error."), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, card);
    reduceHint->setWordWrap(true);
    cardLayout->addWidget(reduceHint);

    m_tooLarge = new PDFAppToolCallout(PDFAccentHue::Amber, QStringLiteral("alert-triangle"), QString(), QString(), card);
    m_tooLarge->setObjectName(QStringLiteral("ocrTooLarge"));
    m_tooLarge->hide();
    cardLayout->addWidget(m_tooLarge);

    m_autoOrientation = createCheckBox(QStringLiteral("ocrAutoOrientation"), tr("Detect the orientation automatically"), card);
    m_deskew = createCheckBox(QStringLiteral("ocrDeskew"), tr("Straighten skewed pages (deskew)"), card);
    m_grayscale = createCheckBox(QStringLiteral("ocrGrayscale"), tr("Convert to grayscale"), card);
    m_denoise = createCheckBox(QStringLiteral("ocrDenoise"), tr("Remove noise (mild)"), card);
    m_invert = createCheckBox(QStringLiteral("ocrInvert"), tr("Invert light text on dark"), card);
    m_blankPages = createCheckBox(QStringLiteral("ocrDetectBlankPages"), tr("Detect blank pages"), card);
    for (QCheckBox* checkBox : { m_autoOrientation.data(), m_deskew.data(), m_grayscale.data(), m_denoise.data(), m_invert.data(), m_blankPages.data() })
    {
        cardLayout->addWidget(checkBox);
        connect(checkBox, &QCheckBox::clicked, this, &PDFAppOcrImageBlock::onPreprocessingClicked);
    }

    // The footer note is the last block of the section (PDFAppOcrImageFooterSection): after "Perspective correction"
    // of stage O4 (frames 29 / 31)

    // The controls are children: plain connections
    connect(m_resolution.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrImageBlock::onResolutionChosen);
    connect(m_customResolution.data(), &PDFSpinBox::valueEntered, this, &PDFAppOcrImageBlock::onCustomResolutionEntered);
    connect(m_rotation.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrImageBlock::onRotationChosen);
    connect(m_binarization.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrImageBlock::onBinarizationChosen);
    connect(m_reduce.data(), &QCheckBox::clicked, this, &PDFAppOcrImageBlock::onReduceClicked);

    if (workspace)
    {
        // The workspace and the session are outside of the subtree
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::changed, this, &PDFAppOcrImageBlock::onWorkspaceChanged);
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::currentPageChanged, this, &PDFAppOcrImageBlock::onWorkspaceChanged);
        if (PDFOCRDocumentState* state = workspace->getState())
        {
            PDFDeferredDeletion::connect(state->getSession(), &PDFOCRSession::configurationChanged, this, &PDFAppOcrImageBlock::onConfigurationChanged);
        }
    }

    updateFromConfiguration();
    updatePageFacts();
}

PDFAppOcrImageBlock::~PDFAppOcrImageBlock()
{

}

QCheckBox* PDFAppOcrImageBlock::createCheckBox(const QString& objectName, const QString& text, QWidget* parent)
{
    QCheckBox* checkBox = new QCheckBox(text, parent);
    checkBox->setObjectName(objectName);
    return checkBox;
}

void PDFAppOcrImageBlock::registerContribution()
{
    PDFAppOcrContributions::addSection(PDFAppOcrSectionSlot::Image, std::make_shared<PDFAppOcrImageSection>());
    PDFAppOcrContributions::addSection(PDFAppOcrSectionSlot::Image, std::make_shared<PDFAppOcrImageFooterSection>());
}

QString PDFAppOcrImageBlock::getFooterText()
{
    return tr("These settings change only the working image, never the PDF; annotations and form fields are not part of it.");
}

QWidget* PDFAppOcrImageFooterSection::createBlock(PDFAppOcrWorkspace* workspace, QWidget* parent) const
{
    Q_UNUSED(workspace);

    // A part of its section (closed with the panel); shown with the section Image
    PDFLabel* footer = new PDFLabel(PDFAppOcrImageBlock::getFooterText(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, parent);
    footer->setObjectName(QStringLiteral("ocrImageFooter"));
    footer->setWordWrap(true);
    PDFAppOcrFeatures::apply(footer, PDFAppOcrFeature::ImageSection);
    return footer;
}

const std::vector<int>& PDFAppOcrImageBlock::getListedResolutions()
{
    static const std::vector<int> resolutions = { 200, 300, 400, 600 };
    return resolutions;
}

std::vector<PDFAppOcrChoice> PDFAppOcrImageBlock::getResolutionChoices()
{
    // Frame convert-ocr-menus-image
    return { PDFAppOcrChoice{ 200, tr("200 DPI"), tr("Draft, fastest"), QStringLiteral("dpi"), QString() },
             PDFAppOcrChoice{ 300, tr("300 DPI"), tr("Recommended"), QStringLiteral("dpi"), QString() },
             PDFAppOcrChoice{ 400, tr("400 DPI"), tr("Small print"), QStringLiteral("dpi"), QString() },
             PDFAppOcrChoice{ 600, tr("600 DPI"), tr("Very small print, four times the memory"), QStringLiteral("dpi"), QString() },
             PDFAppOcrChoice{ CUSTOM_RESOLUTION, tr("Custom"), tr("%1 – %2 DPI").arg(PDFAppLocale::formatNumber(qint64(PDFOCRConfiguration::MinimumDpi)), PDFAppLocale::formatNumber(qint64(PDFOCRConfiguration::MaximumDpi))), QStringLiteral("sliders"), QString() } };
}

std::vector<PDFAppOcrChoice> PDFAppOcrImageBlock::getRotationChoices()
{
    return { PDFAppOcrChoice{ 0, tr("No rotation"), QString(), QStringLiteral("rotation-reset"), QString() },
             PDFAppOcrChoice{ 90, tr("90° clockwise"), QString(), QStringLiteral("rotate-cw"), QString() },
             PDFAppOcrChoice{ 180, tr("180°"), QString(), QStringLiteral("rotate-180"), QString() },
             PDFAppOcrChoice{ 270, tr("90° counterclockwise"), QString(), QStringLiteral("rotate-ccw"), QString() } };
}

std::vector<PDFAppOcrChoice> PDFAppOcrImageBlock::getBinarizationChoices()
{
    return { PDFAppOcrChoice{ int(PDFOCRBinarization::Automatic), tr("Automatic (engine)"), tr("Recommended"), QStringLiteral("ink-coverage"), QString() },
             PDFAppOcrChoice{ int(PDFOCRBinarization::Otsu), tr("Otsu (PDF4QT)"), tr("One threshold for the whole page"), QStringLiteral("ink-coverage"), QString() },
             PDFAppOcrChoice{ int(PDFOCRBinarization::AdaptiveOtsu), tr("Adaptive Otsu (engine)"), tr("A threshold per area, for uneven lighting"), QStringLiteral("ink-coverage"), QString() },
             PDFAppOcrChoice{ int(PDFOCRBinarization::Sauvola), tr("Sauvola (engine)"), tr("Local threshold, for faint or stained paper"), QStringLiteral("ink-coverage"), QString() } };
}

QString PDFAppOcrImageBlock::getPageSizeText(const QSize& pixels, qint64 bytes)
{
    const double megapixels = double(qint64(pixels.width()) * qint64(pixels.height())) / 1000000.0;
    return tr("Current page: %1 × %2 pixels (%3 megapixels), about %4 of memory.")
            .arg(PDFAppLocale::formatNumber(pixels.width()), PDFAppLocale::formatNumber(pixels.height()),
                 PDFAppLocale::getUiLocale().toString(megapixels, 'f', 1), PDFAppLocale::formatDataSize(bytes, 0, QLocale::DataSizeSIFormat));
}

QString PDFAppOcrImageBlock::getTooLargeTitle(const PDFOCRRunPlan& plan)
{
    int count = 0;
    for (const PDFOCRRunPagePlan& page : plan.pages)
    {
        if (page.isResolutionReduced || page.skipReason == PDFOCRRunPagePlan::SkipReason::TooLarge)
        {
            ++count;
        }
    }
    return count > 0 ? tr("%Ln pages are too large for %1 DPI", nullptr, count).arg(PDFAppLocale::formatNumber(qRound64(plan.configuration.dpi))) : QString();
}

QString PDFAppOcrImageBlock::getTooLargeText(const PDFOCRRunPlan& plan)
{
    // Frame convert-ocr-too-large: one line per page, at most TOO_LARGE_LINES, then "…"
    QStringList lines;
    for (const PDFOCRRunPagePlan& page : plan.pages)
    {
        const bool isTooLarge = page.skipReason == PDFOCRRunPagePlan::SkipReason::TooLarge;
        if (!page.isResolutionReduced && !isTooLarge)
        {
            continue;
        }
        if (lines.size() >= TOO_LARGE_LINES)
        {
            lines << QStringLiteral("…");
            break;
        }

        const QString pageNumber = PDFAppLocale::formatNumber(page.pageIndex + 1);
        const double requested = page.requestedDpi > 0.0 ? page.requestedDpi : plan.configuration.dpi;
        if (isTooLarge)
        {
            lines << tr("Page %1: skipped, too large for %2 DPI").arg(pageNumber, PDFAppLocale::formatNumber(qRound64(requested)));
        }
        else
        {
            lines << tr("Page %1: %2 DPI instead of %3 DPI").arg(pageNumber, PDFAppLocale::formatNumber(qRound64(page.usedDpi)), PDFAppLocale::formatNumber(qRound64(requested)));
        }
    }
    return lines.join(QLatin1Char('\n'));
}

void PDFAppOcrImageBlock::writeConfiguration(const PDFOCRConfiguration& configuration)
{
    QPointer<PDFAppOcrImageBlock> guard(this);
    const bool isWritten = PDFAppOcrSettingsBinder::setConfiguration(m_workspace.data(), configuration, nullptr);
    if (guard && !isWritten)
    {
        // A refused value: the controls show the stored one again
        updateFromConfiguration();
    }
}

void PDFAppOcrImageBlock::commitPendingValues()
{
    if (m_customResolution && !PDFDeferredDeletion::isRetired(this))
    {
        // The last call: valueEntered writes the configuration
        m_customResolution->commitEntry();
    }
}

void PDFAppOcrImageBlock::onResolutionChosen(int value)
{
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    if (value == CUSTOM_RESOLUTION)
    {
        // The field of the custom resolution is shown with the resolution of now
        m_isCustomChosen = true;
        updateFromConfiguration();
        if (m_customResolution)
        {
            m_customResolution->setFocus();
        }
        return;
    }

    m_isCustomChosen = false;
    configuration.dpi = value;
    writeConfiguration(configuration);
}

void PDFAppOcrImageBlock::onCustomResolutionEntered(int value)
{
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    configuration.dpi = value;
    writeConfiguration(configuration);
}

void PDFAppOcrImageBlock::onRotationChosen(int value)
{
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    configuration.preprocessing.rotation = value;
    writeConfiguration(configuration);
}

void PDFAppOcrImageBlock::onBinarizationChosen(int value)
{
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    configuration.preprocessing.binarization = PDFOCRBinarization(value);
    writeConfiguration(configuration);
}

void PDFAppOcrImageBlock::onReduceClicked(bool isChecked)
{
    PDFOCRRunPolicy policy = PDFAppOcrSettingsBinder::getRunPolicy(m_workspace.data());
    policy.allowReducedResolution = isChecked;

    // The last call: the facts of the frame are marked old, the callout follows the next change
    PDFAppOcrSettingsBinder::setRunPolicy(m_workspace.data(), policy);
}

void PDFAppOcrImageBlock::onPreprocessingClicked()
{
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data());
    PDFOCRPreprocessing& preprocessing = configuration.preprocessing;
    preprocessing.autoOrientation = m_autoOrientation && m_autoOrientation->isChecked();
    preprocessing.deskew = m_deskew && m_deskew->isChecked();
    preprocessing.grayscale = m_grayscale && m_grayscale->isChecked();
    preprocessing.denoise = m_denoise && m_denoise->isChecked();
    preprocessing.invert = m_invert && m_invert->isChecked();
    configuration.detectBlankPages = m_blankPages && m_blankPages->isChecked();
    writeConfiguration(configuration);
}

void PDFAppOcrImageBlock::onWorkspaceChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        updateFromConfiguration();
        updatePageFacts();
    }
}

void PDFAppOcrImageBlock::onConfigurationChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        updateFromConfiguration();
        updatePageFacts();
    }
}

void PDFAppOcrImageBlock::updateFromConfiguration()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(workspace);
    const int dpi = qRound(configuration.dpi);
    const std::vector<int>& listed = getListedResolutions();
    const bool isListed = std::find(listed.cbegin(), listed.cend(), dpi) != listed.cend();
    const bool isCustom = m_isCustomChosen || !isListed;

    if (m_resolution)
    {
        m_resolution->setValue(isCustom ? CUSTOM_RESOLUTION : dpi);
    }
    if (m_customRow)
    {
        PDFAppOcrFeatures::apply(m_customRow, PDFAppOcrFeature::ImageSection, isCustom);
    }
    if (m_customResolution && !m_customResolution->hasFocus() && m_customResolution->value() != dpi)
    {
        m_customResolution->setValue(dpi);
    }
    if (m_rotation)
    {
        m_rotation->setValue(configuration.preprocessing.rotation);
    }
    if (m_binarization)
    {
        m_binarization->setValue(int(configuration.preprocessing.binarization));
    }
    if (m_reduce)
    {
        m_reduce->setChecked(PDFAppOcrSettingsBinder::getRunPolicy(workspace).allowReducedResolution);
    }

    const PDFOCRPreprocessing& preprocessing = configuration.preprocessing;
    const std::pair<QCheckBox*, bool> checks[] = { { m_autoOrientation.data(), preprocessing.autoOrientation }, { m_deskew.data(), preprocessing.deskew },
                                                   { m_grayscale.data(), preprocessing.grayscale }, { m_denoise.data(), preprocessing.denoise },
                                                   { m_invert.data(), preprocessing.invert }, { m_blankPages.data(), configuration.detectBlankPages } };
    for (const std::pair<QCheckBox*, bool>& check : checks)
    {
        if (check.first)
        {
            check.first->setChecked(check.second);
        }
    }

    setEnabled(workspace && workspace->isEngineAvailable() && !workspace->isShutDown());
}

void PDFAppOcrImageBlock::updatePageFacts()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr;
    const PDFOCRRevisionEnvironmentPointer environment = state ? state->getEnvironment() : PDFOCRRevisionEnvironmentPointer();
    const PDFDocument* document = environment ? environment->getDocument() : nullptr;
    const PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(workspace);

    // The size of the current page at the resolution (frame convert-ocr-section-image)
    const PDFPage* page = document && workspace->getCurrentPage() >= 0 ? document->getCatalog()->getPage(size_t(workspace->getCurrentPage())) : nullptr;
    if (m_pageSize)
    {
        if (page)
        {
            m_pageSize->setText(getPageSizeText(PDFOCRPagePreparer::getRasterSize(page, configuration.dpi), PDFOCRPagePreparer::estimateRasterBytes(page, configuration.dpi)));
        }
        PDFAppOcrFeatures::apply(m_pageSize, PDFAppOcrFeature::ImageSection, page != nullptr);
    }

    // The pages too large for the resolution (frame convert-ocr-too-large): from the kept plan of
    // the workspace (read, not copied - W03) - only before a run
    if (m_tooLarge)
    {
        QString title;
        QString text;
        if (state && state->getPhase() == PDFOCRPhase::Setup && !workspace->isShutDown())
        {
            const PDFOCRRunPlan& plan = workspace->getRunPlan();
            title = getTooLargeTitle(plan);
            text = getTooLargeText(plan);
        }
        m_tooLarge->setTexts(title, text);
        PDFAppOcrFeatures::apply(m_tooLarge, PDFAppOcrFeature::ImageSection, !title.isEmpty());
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrImageSection
// -------------------------------------------------------------------------

QWidget* PDFAppOcrImageSection::createBlock(PDFAppOcrWorkspace* workspace, QWidget* parent) const
{
    return new PDFAppOcrImageBlock(workspace, parent);
}

}   // namespace pdf

#include "moc_pdfappocrimagesection.cpp"
