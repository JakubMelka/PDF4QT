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

#include "pdfapppreparepanel.h"
#include "pdfaccenthue.h"
#include "pdfappdocumentpermissions.h"
#include "pdfapplocale.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfdocument.h"
#include "pdfapppreparecanvas.h"
#include "pdfapptoolgui_preparescans.h"
#include "pdfapptoolpanelbuilder.h"
#include "pdfapptoolpanelparts.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfthemecolors.h"
#include "pdfthemefonts.h"
#include "pdfthemeiconengine.h"

#include <QCheckBox>
#include <QPushButton>
#include <QVBoxLayout>

#include <cmath>
#include <optional>

namespace pdf
{

/// The fields of the panel
class PDFAppPrepareSettingsPanelHelper
{
public:
    PDFAppPrepareSettingsPanelHelper() = delete;

    static constexpr int SPIN_WIDTH = 100;
    static constexpr int LIST_WIDTH = 250;

    /// A spin of a length or an angle: the suffix, the decimals, the range, the locale of the application; it commits
    /// on Enter and on leaving (valueEntered)
    static PDFDoubleSpinBox* createSpin(const QString& objectName, const QString& accessibleName, const QString& suffix, int decimals, double minimum, double maximum, double step, QWidget* parent)
    {
        PDFDoubleSpinBox* spin = new PDFDoubleSpinBox(parent);
        spin->setObjectName(objectName);
        spin->setLocale(PDFAppLocale::getUiLocale());
        spin->setDecimals(decimals);
        spin->setRange(minimum, maximum);
        spin->setSingleStep(step);
        spin->setKeyboardTracking(false);
        spin->setDisplaySuffix(suffix);
        spin->setAccessibleName(accessibleName);
        spin->setFixedWidth(SPIN_WIDTH);
        return spin;
    }

    /// The value of the session shown by the program (no signal): also in a field with the focus - a refused entry is
    /// never shown as set
    static void setSpinValue(PDFDoubleSpinBox* spin, double value)
    {
        if (spin && std::isfinite(value) && spin->value() != value)
        {
            spin->setValue(value);
        }
    }

    /// A disabled control says its reason
    static void setReason(QWidget* widget, bool isEnabled, const QString& reason)
    {
        if (!widget)
        {
            return;
        }
        widget->setEnabled(isEnabled);
        widget->setToolTip(isEnabled ? QString() : reason);
        widget->setAccessibleDescription(isEnabled ? QString() : reason);
    }

    static double toMillimeters(double points) { return points * 25.4 / 72.0; }
    static double toPoints(double millimeters) { return millimeters * 72.0 / 25.4; }
};

// -------------------------------------------------------------------------
// PDFAppPreparePanelTexts
// -------------------------------------------------------------------------

QString PDFAppPreparePanelTexts::getDetectedSkewText(const PDFScanPreparationPageFacts& facts, double deskewMinimum)
{
    if (!facts.isDetected || !std::isfinite(facts.detectedSkew))
    {
        return tr("Not detected yet.");
    }

    const QLocale locale = PDFAppLocale::getUiLocale();
    const QString angle = locale.toString(facts.detectedSkew, 'f', 2);
    if (std::isfinite(deskewMinimum) && std::abs(facts.detectedSkew) < deskewMinimum)
    {
        // Frame r1.4
        return tr("Detected %1°, below the ignored angle %2° – not straightened.").arg(angle, locale.toString(deskewMinimum, 'f', 2));
    }

    // Frame r1.0 (the confidence 0 - 100 of the core is shown as 0 - 1)
    const double confidence = std::isfinite(facts.skewConfidence) ? qBound(0.0, facts.skewConfidence / 100.0, 1.0) : 0.0;
    return tr("Detected %1°, confidence %2 · positive = lines descend to the right; the page is rotated by the opposite angle.").arg(angle, locale.toString(confidence, 'f', 2));
}

QString PDFAppPreparePanelTexts::getSpineText(const PDFScanPreparationPageFacts& facts, PDFScanPreparationPageSettings::SplitMode mode)
{
    // The candidate of the mode, else the other one (the text says which)
    std::optional<PDFScanPreparation::GutterCandidate> candidate = mode == PDFScanPreparationPageSettings::SplitMode::OneAboveAnother ? facts.gutterOneAboveAnother : facts.gutterSideBySide;
    bool isSideBySide = mode != PDFScanPreparationPageSettings::SplitMode::OneAboveAnother;
    if (!candidate)
    {
        candidate = isSideBySide ? facts.gutterOneAboveAnother : facts.gutterSideBySide;
        isSideBySide = !isSideBySide;
    }
    if (!facts.isDetected || !candidate || !std::isfinite(candidate->position) || !std::isfinite(candidate->confidence))
    {
        return tr("No spine was detected.");
    }

    // Frame r1.3 / r1.4
    const QLocale locale = PDFAppLocale::getUiLocale();
    const QString position = locale.toString(PDFAppPrepareSettingsPanelHelper::toMillimeters(candidate->position), 'f', 0);
    const QString confidence = locale.toString(qBound(0.0, candidate->confidence / 100.0, 1.0), 'f', 2);
    const QString kind = candidate->isShadow ? tr("shadow of the spine") : tr("white gap");
    return isSideBySide ? tr("Spine side by side detected at %1 mm (%2, confidence %3).").arg(position, kind, confidence)
                        : tr("Spine one above another detected at %1 mm (%2, confidence %3).").arg(position, kind, confidence);
}

QString PDFAppPreparePanelTexts::getSummaryText(const PDFScanPreparationForecast& forecast)
{
    if (!forecast.outcome.isDone())
    {
        return QString();
    }
    if (forecast.changedPages <= 0)
    {
        return tr("No page is changed yet. Detect the checked pages or change the settings of a page.");
    }

    // Frame r1.0 (English has its singular in the source: no translation file is loaded for it)
    const QString straightened = forecast.straightenedPages == 1 ? tr("%Ln page straightened", nullptr, forecast.straightenedPages)
                                                                 : tr("%Ln pages straightened", nullptr, forecast.straightenedPages);
    const QString split = tr("%Ln split", nullptr, forecast.splitPages);
    const QString total = forecast.outputPages == 1 ? tr("the document will have %Ln page", nullptr, forecast.outputPages)
                                                    : tr("the document will have %Ln pages", nullptr, forecast.outputPages);
    const QString cropped = tr("%Ln cropped", nullptr, forecast.croppedPages);
    return tr("%1, %2 (%3), %4. The content is not re-encoded.").arg(straightened, split, total, cropped);
}

QString PDFAppPreparePanelTexts::getLayerCalloutTitle(int changedPagesWithTextLayer, bool hasSignatures, int changedPages)
{
    if (changedPagesWithTextLayer > 0)
    {
        return changedPagesWithTextLayer == 1 ? tr("%Ln changed page has a text layer from PDF4QT", nullptr, changedPagesWithTextLayer)
                                              : tr("%Ln changed pages have a text layer from PDF4QT", nullptr, changedPagesWithTextLayer);
    }
    return hasSignatures && changedPages > 0 ? tr("The document is signed") : QString();
}

QString PDFAppPreparePanelTexts::getLayerCalloutText(int changedPagesWithTextLayer, bool hasSignatures, int changedPages)
{
    QStringList sentences;
    if (changedPagesWithTextLayer > 0)
    {
        sentences << tr("You will be asked what to do with them on Apply.");
        if (hasSignatures)
        {
            sentences << tr("The document is signed; the change of the pages invalidates the signatures.");
        }
    }
    else if (hasSignatures && changedPages > 0)
    {
        sentences << tr("The change of the pages invalidates the signatures.");
    }
    return sentences.join(QLatin1Char(' '));
}

QString PDFAppPreparePanelTexts::getProgressTitle(const PDFScanPreparationDetectionProgress& progress)
{
    return progress.totalPages == 1 ? tr("Detecting on %Ln checked page", nullptr, progress.totalPages) : tr("Detecting on %Ln checked pages", nullptr, progress.totalPages);
}

QString PDFAppPreparePanelTexts::getProgressStep(const PDFScanPreparationDetectionProgress& progress)
{
    // "page 31 of 48" with "Stop (31/48)" of the frame: the finished pages (at least the first page)
    const int page = progress.totalPages > 0 ? qBound(1, progress.finishedPages, progress.totalPages) : 0;
    return tr("Skew, content and spine · page %1 of %2 · Stop keeps the detected values").arg(PDFAppLocale::formatNumber(page), PDFAppLocale::formatNumber(progress.totalPages));
}

QString PDFAppPreparePanelTexts::getDetectingReason()
{
    return tr("Wait until the detection ends or stop it.");
}

QString PDFAppPreparePanelTexts::getNoPageReason()
{
    return tr("The document has no page to prepare.");
}

QString PDFAppPreparePanelTexts::getSplitOffReason()
{
    return tr("Choose a split mode first.");
}

QString PDFAppPreparePanelTexts::getMarginReason()
{
    return tr("The margin is used by the automatic crop and by the same size on all pages.");
}

QString PDFAppPreparePanelTexts::getOddEvenReason()
{
    return tr("Used by the crop mode Same size on all pages.");
}

QString PDFAppPreparePanelTexts::getUseDetectedReason()
{
    return tr("The skew of this page has not been detected yet.");
}

QString PDFAppPreparePanelTexts::getSplitPermissionText(bool canUnlock)
{
    return canUnlock ? tr("The document does not allow assembling pages: a split asks for its owner password when the pages are prepared.")
                     : tr("The document does not allow assembling pages: a split cannot be written.");
}

// -------------------------------------------------------------------------
// PDFAppPrepareSettingsPanel
// -------------------------------------------------------------------------

PDFAppPrepareSettingsPanel::PDFAppPrepareSettingsPanel(PDFAppToolGUIPrepareScans* gui, QWidget* parent) :
    BaseClass(parent),
    m_gui(gui)
{
    using Helper = PDFAppPrepareSettingsPanelHelper;
    using Mode = PDFScanPreparationPageSettings::SplitMode;
    using Crop = PDFScanPreparationPageSettings::CropMode;
    setObjectName(QLatin1String(PDFAppToolGUIPrepareScans::ZONE_PANEL));

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(14);

    // The progress card of the detection (frame r1.1)
    m_progressCard = new PDFAppToolProgressCard(this);
    m_progressCard->setObjectName(QStringLiteral("prepareProgressCard"));
    m_progressCard->hide();
    layout->addWidget(m_progressCard);

    m_sections = new QWidget(this);
    m_sections->setObjectName(QStringLiteral("prepareSections"));
    QVBoxLayout* sectionsLayout = new QVBoxLayout(m_sections);
    sectionsLayout->setContentsMargins(0, 0, 0, 0);
    sectionsLayout->setSpacing(14);
    layout->addWidget(m_sections);

    // ---- Straighten
    sectionsLayout->addWidget(new PDFAppToolSectionHeader(tr("Straighten"), QString(), m_sections));
    PDFAppToolCard* straighten = new PDFAppToolCard(m_sections);
    straighten->setObjectName(QStringLiteral("prepareStraighten"));
    straighten->setFieldSpacing();
    QVBoxLayout* straightenLayout = straighten->getBodyLayout();
    m_deskew = new QCheckBox(tr("Straighten the page"), straighten);
    m_deskew->setObjectName(QStringLiteral("prepareDeskew"));
    straightenLayout->addWidget(m_deskew);
    m_angle = Helper::createSpin(QStringLiteral("prepareAngle"), tr("Angle"), QStringLiteral("°"), 2, -PDFScanPreparation::MaximumDeskewAngle, PDFScanPreparation::MaximumDeskewAngle,
                                 PDFScanPreparationSession::ANGLE_STEP, straighten);
    straightenLayout->addWidget(PDFAppToolCard::createFieldRow(tr("Angle"), m_angle, straighten));
    m_detected = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, straighten);
    m_detected->setObjectName(QStringLiteral("prepareDetected"));
    m_detected->setTextFormat(Qt::PlainText);
    m_detected->setWordWrap(true);
    straightenLayout->addWidget(m_detected);
    m_useDetected = new QPushButton(PDFThemeIcons::getIcon(QStringLiteral("detect")), tr("Use detected"), straighten);
    m_useDetected->setObjectName(QStringLiteral("prepareUseDetected"));
    m_useDetected->setAccessibleName(tr("Use detected"));
    straightenLayout->addWidget(m_useDetected, 0, Qt::AlignLeading);
    m_minimum = Helper::createSpin(QStringLiteral("prepareMinimum"), tr("Ignore angles below"), QStringLiteral("°"), 2, 0.0, PDFScanPreparationDefaults::MAXIMUM_DESKEW_MINIMUM, 0.05, straighten);
    straightenLayout->addWidget(PDFAppToolCard::createFieldRow(tr("Ignore angles below"), m_minimum, straighten));
    sectionsLayout->addWidget(straighten);

    // ---- Split
    sectionsLayout->addWidget(new PDFAppToolSectionHeader(tr("Split"), QString(), m_sections));
    PDFAppToolCard* split = new PDFAppToolCard(m_sections);
    split->setObjectName(QStringLiteral("prepareSplit"));
    split->setFieldSpacing();
    QVBoxLayout* splitLayout = split->getBodyLayout();
    m_splitMode = new PDFAppOcrChoiceBox(QStringLiteral("prepareSplitMode"), Helper::LIST_WIDTH, split);
    m_splitMode->setChoices({ PDFAppOcrChoice{ int(Mode::None), tr("None"), QString(), QStringLiteral("ban"), QString() },
                              PDFAppOcrChoice{ int(Mode::SideBySide), tr("Two pages side by side"), QString(), QStringLiteral("split-spread"), QString() },
                              PDFAppOcrChoice{ int(Mode::OneAboveAnother), tr("Two pages one above another"), QString(), QStringLiteral("columns"), QString() } });
    m_splitMode->setAccessibleName(tr("Split mode"));
    m_splitMode->setFixedWidth(PDFAppToolCard::FIELD_WIDTH + 30);
    splitLayout->addWidget(PDFAppToolCard::createFieldRow(tr("Mode"), m_splitMode, split));
    m_splitFields = new QWidget(split);
    QVBoxLayout* splitFieldsLayout = new QVBoxLayout(m_splitFields);
    splitFieldsLayout->setContentsMargins(0, 0, 0, 0);
    splitFieldsLayout->setSpacing(PDFAppToolCard::FIELD_ROW_GAP);
    m_position = Helper::createSpin(QStringLiteral("preparePosition"), tr("Position"), tr("mm"), 0, 0.0, 10000.0, 1.0, m_splitFields);
    splitFieldsLayout->addWidget(PDFAppToolCard::createFieldRow(tr("Position"), m_position, m_splitFields));
    m_gutter = Helper::createSpin(QStringLiteral("prepareGutter"), tr("Gutter"), tr("mm"), 0, 0.0, Helper::toMillimeters(PDFScanPreparationSession::MAXIMUM_GUTTER), 1.0, m_splitFields);
    splitFieldsLayout->addWidget(PDFAppToolCard::createFieldRow(tr("Gutter"), m_gutter, m_splitFields));
    m_order = new PDFAppOcrChoiceBox(QStringLiteral("prepareOrder"), Helper::LIST_WIDTH, m_splitFields);
    m_order->setAccessibleName(tr("Order"));
    m_order->setFixedWidth(PDFAppToolCard::FIELD_WIDTH + 10);
    splitFieldsLayout->addWidget(PDFAppToolCard::createFieldRow(tr("Order"), m_order, m_splitFields));
    splitLayout->addWidget(m_splitFields);
    m_spine = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, split);
    m_spine->setObjectName(QStringLiteral("prepareSpine"));
    m_spine->setTextFormat(Qt::PlainText);
    m_spine->setWordWrap(true);
    splitLayout->addWidget(m_spine);
    m_splitPermission = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, split);
    m_splitPermission->setObjectName(QStringLiteral("prepareSplitPermission"));
    m_splitPermission->setTextFormat(Qt::PlainText);
    m_splitPermission->setWordWrap(true);
    m_splitPermission->hide();
    splitLayout->addWidget(m_splitPermission);
    sectionsLayout->addWidget(split);

    // ---- Crop (the header has the size of the crop)
    m_cropHeader = new PDFAppToolSectionHeader(tr("Crop"), QString(), m_sections);
    m_cropHeader->setObjectName(QStringLiteral("prepareCropHeader"));
    m_cropHeader->setCountStyle();
    sectionsLayout->addWidget(m_cropHeader);
    PDFAppToolCard* crop = new PDFAppToolCard(m_sections);
    crop->setObjectName(QStringLiteral("prepareCrop"));
    crop->setFieldSpacing();
    QVBoxLayout* cropLayout = crop->getBodyLayout();
    m_cropMode = new PDFAppOcrChoiceBox(QStringLiteral("prepareCropMode"), Helper::LIST_WIDTH, crop);
    m_cropMode->setChoices({ PDFAppOcrChoice{ int(Crop::None), tr("None"), QString(), QStringLiteral("ban"), QString() },
                             PDFAppOcrChoice{ int(Crop::Automatic), tr("Automatic to content"), tr("Needs the detection"), QStringLiteral("detect"), QString() },
                             PDFAppOcrChoice{ int(Crop::Manual), tr("Manual"), tr("Drag the green handles · not for split pages"), QStringLiteral("crop-manual"), QString() },
                             PDFAppOcrChoice{ int(Crop::SameSize), tr("Same size on all pages"), QString(), QStringLiteral("page-same"), QString() } });
    m_cropMode->setAccessibleName(tr("Crop mode"));
    m_cropMode->setFixedWidth(PDFAppToolCard::FIELD_WIDTH + 30);
    cropLayout->addWidget(PDFAppToolCard::createFieldRow(tr("Mode"), m_cropMode, crop));
    m_cropNote = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, crop);
    m_cropNote->setObjectName(QStringLiteral("prepareCropNote"));
    m_cropNote->setTextFormat(Qt::PlainText);
    m_cropNote->setWordWrap(true);
    m_cropNote->hide();
    cropLayout->addWidget(m_cropNote);
    m_margin =Helper::createSpin(QStringLiteral("prepareMargin"), tr("Margin"), tr("mm"), 0, 0.0, Helper::toMillimeters(PDFScanPreparationSession::MAXIMUM_MARGIN), 1.0, crop);
    cropLayout->addWidget(PDFAppToolCard::createFieldRow(tr("Margin"), m_margin, crop));
    m_oddEven = new QCheckBox(tr("Separate for odd and even pages"), crop);
    m_oddEven->setObjectName(QStringLiteral("prepareOddEven"));
    cropLayout->addWidget(m_oddEven);
    sectionsLayout->addWidget(crop);

    // The summary and the callout (frame r1.0)
    m_summary = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, this);
    m_summary->setObjectName(QStringLiteral("prepareSummary"));
    m_summary->setTextFormat(Qt::PlainText);
    m_summary->setWordWrap(true);
    layout->addWidget(m_summary);
    m_callout = new PDFAppToolCallout(PDFAccentHue::Amber, QStringLiteral("alert-triangle"), QString(), QString(), this);
    m_callout->setObjectName(QStringLiteral("prepareLayerCallout"));
    m_callout->hide();
    layout->addWidget(m_callout);
    layout->addStretch(1);

    // The controls are children: plain connections
    connect(m_deskew.data(), &QCheckBox::clicked, this, &PDFAppPrepareSettingsPanel::onDeskewClicked);
    connect(m_angle.data(), &PDFDoubleSpinBox::valueEntered, this, &PDFAppPrepareSettingsPanel::onAngleEntered);
    connect(m_useDetected.data(), &QPushButton::clicked, this, &PDFAppPrepareSettingsPanel::onUseDetectedClicked);
    connect(m_minimum.data(), &PDFDoubleSpinBox::valueEntered, this, &PDFAppPrepareSettingsPanel::onMinimumEntered);
    connect(m_splitMode.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppPrepareSettingsPanel::onSplitModeChosen);
    connect(m_position.data(), &PDFDoubleSpinBox::valueEntered, this, &PDFAppPrepareSettingsPanel::onPositionEntered);
    connect(m_gutter.data(), &PDFDoubleSpinBox::valueEntered, this, &PDFAppPrepareSettingsPanel::onGutterEntered);
    connect(m_order.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppPrepareSettingsPanel::onOrderChosen);
    connect(m_cropMode.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppPrepareSettingsPanel::onCropModeChosen);
    connect(m_margin.data(), &PDFDoubleSpinBox::valueEntered, this, &PDFAppPrepareSettingsPanel::onMarginEntered);
    connect(m_oddEven.data(), &QCheckBox::clicked, this, &PDFAppPrepareSettingsPanel::onOddEvenClicked);

    // The GUI and the session are outside of the subtree
    if (gui)
    {
        PDFDeferredDeletion::connect(gui, &PDFAppToolGUIPrepareScans::currentPageChanged, this, &PDFAppPrepareSettingsPanel::onStateChanged);
        PDFDeferredDeletion::connect(gui, &PDFAppToolGUIPrepareScans::detectionStateChanged, this, &PDFAppPrepareSettingsPanel::onStateChanged);
        if (PDFScanPreparationSession* session = gui->getSession())
        {
            PDFDeferredDeletion::connect(session, &PDFScanPreparationSession::revisionChanged, this, &PDFAppPrepareSettingsPanel::onStateChanged);
            PDFDeferredDeletion::connect(session, &PDFScanPreparationSession::pageChanged, this, &PDFAppPrepareSettingsPanel::onPageChanged);
            PDFDeferredDeletion::connect(session, &PDFScanPreparationSession::pagesChanged, this, &PDFAppPrepareSettingsPanel::onStateChanged);
        }
    }

    updateFromSession();
}

PDFAppPrepareSettingsPanel::~PDFAppPrepareSettingsPanel()
{

}

PDFScanPreparationSession* PDFAppPrepareSettingsPanel::getSession() const
{
    return m_gui && !PDFDeferredDeletion::isRetired(this) ? m_gui->getSession() : nullptr;
}

PDFInteger PDFAppPrepareSettingsPanel::getPage() const
{
    const PDFScanPreparationSession* session = getSession();
    const PDFInteger page = m_gui ? m_gui->getCurrentPage() : -1;
    return session && page >= 0 && page < session->getPageCount() ? page : -1;
}

double PDFAppPrepareSettingsPanel::getStartSplitPosition(const PDFScanPreparationPageFacts& facts, PDFScanPreparationPageSettings::SplitMode mode)
{
    const bool isSideBySide = mode == PDFScanPreparationPageSettings::SplitMode::SideBySide;
    const std::optional<PDFScanPreparation::GutterCandidate>& candidate = isSideBySide ? facts.gutterSideBySide : facts.gutterOneAboveAnother;
    if (candidate && std::isfinite(candidate->position) && std::isfinite(candidate->confidence) && candidate->confidence >= PDFScanPreparationSession::PROPOSAL_CONFIDENCE)
    {
        return candidate->position;
    }

    const double length = isSideBySide ? facts.visibleSize.width() : facts.visibleSize.height();
    return std::isfinite(length) && length > 0.0 ? length * 0.5 : 0.0;
}

void PDFAppPrepareSettingsPanel::commitPendingValues()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Each commit may change the panel: the spins are read by their guards
    for (const QPointer<PDFDoubleSpinBox>& spin : { m_angle, m_minimum, m_position, m_gutter, m_margin })
    {
        if (spin)
        {
            spin->commitEntry();
        }
    }
}

void PDFAppPrepareSettingsPanel::updateFromSession()
{
    using Helper = PDFAppPrepareSettingsPanelHelper;
    using Mode = PDFScanPreparationPageSettings::SplitMode;
    using Crop = PDFScanPreparationPageSettings::CropMode;
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const PDFScanPreparationSession* session = getSession();
    const PDFInteger page = session ? getPage() : -1;
    // The detection of the page of the tool: also between two calls of its chain (WIRE)
    const bool isDetecting = session && m_gui && m_gui->isOwnRunActive();
    const PDFScanPreparationPageSettings settings = page >= 0 ? session->getPageSettings(page) : PDFScanPreparationPageSettings();
    const PDFScanPreparationPageFacts facts = page >= 0 ? session->getPageFacts(page) : PDFScanPreparationPageFacts();
    const PDFScanPreparationDefaults defaults = session ? session->getDefaults() : PDFScanPreparationDefaults();
    const PDFScanPreparationForecast forecast = session ? session->getForecast() : PDFScanPreparationForecast();

    // The progress card and the sections (frame r1.1)
    if (m_progressCard)
    {
        if (isDetecting)
        {
            const PDFScanPreparationDetectionProgress& progress = m_gui->getDetectionProgress();
            const int percentage = progress.totalPages > 0 ? qBound(0, int(qint64(progress.finishedPages) * 100 / progress.totalPages), 100) : 0;
            m_progressCard->setProgress(percentage, PDFAppPreparePanelTexts::getProgressTitle(progress), PDFAppPreparePanelTexts::getProgressStep(progress), QString());
        }
        m_progressCard->setVisible(isDetecting);
    }
    Helper::setReason(m_sections, page >= 0 && !isDetecting, isDetecting ? PDFAppPreparePanelTexts::getDetectingReason() : PDFAppPreparePanelTexts::getNoPageReason());

    // Straighten
    if (m_deskew)
    {
        m_deskew->setChecked(settings.isDeskewOn);
    }
    Helper::setSpinValue(m_angle, settings.deskewAngle);
    Helper::setReason(m_angle, settings.isDeskewOn, tr("Switch on Straighten the page first."));
    if (m_detected)
    {
        m_detected->setText(PDFAppPreparePanelTexts::getDetectedSkewText(facts, defaults.deskewMinimum));
    }
    Helper::setReason(m_useDetected, facts.isDetected && std::isfinite(facts.detectedSkew), PDFAppPreparePanelTexts::getUseDetectedReason());
    Helper::setSpinValue(m_minimum, defaults.deskewMinimum);

    // Split
    const bool isSplit = settings.splitMode != Mode::None;
    if (m_splitMode)
    {
        m_splitMode->setValue(int(settings.splitMode));
    }
    if (m_order)
    {
        // The items change only with the direction of the split (a list open stays as it is otherwise)
        const bool isVertical = settings.splitMode == Mode::OneAboveAnother;
        const QString firstText = isVertical ? tr("Top page first") : tr("Left page first");
        if (m_order->count() != 2 || m_order->itemText(0) != firstText)
        {
            m_order->setChoices({ PDFAppOcrChoice{ 0, firstText, QString(), QString(), QString() },
                                  PDFAppOcrChoice{ 1, isVertical ? tr("Bottom page first") : tr("Right page first"), QString(), QString(), QString() } });
        }
        m_order->setValue(settings.isSecondFirst ? 1 : 0);
    }
    if (m_position)
    {
        const double length = settings.splitMode == Mode::OneAboveAnother ? facts.visibleSize.height() : facts.visibleSize.width();
        if (std::isfinite(length) && length > 0.0)
        {
            m_position->setMaximum(Helper::toMillimeters(length));
        }
    }
    Helper::setSpinValue(m_position, Helper::toMillimeters(settings.splitPosition));
    Helper::setSpinValue(m_gutter, Helper::toMillimeters(settings.gutterWidth));
    Helper::setReason(m_splitFields, isSplit, PDFAppPreparePanelTexts::getSplitOffReason());
    if (m_spine)
    {
        m_spine->setText(PDFAppPreparePanelTexts::getSpineText(facts, settings.splitMode));
    }
    if (m_splitPermission)
    {
        // R13c-2: a document without Assemble (ISO 32000-2 Table 22, bit 11) says before the run that a split needs it
        const PDFDocument* document = m_gui && m_gui->getEnvironment() ? m_gui->getEnvironment()->getDocument() : nullptr;
        const bool isAssembleAllowed = !document || PDFAppDocumentPermissions::isAllowed(document, PDFSecurityHandler::Permission::Assemble);
        m_splitPermission->setText(isAssembleAllowed ? QString() : PDFAppPreparePanelTexts::getSplitPermissionText(PDFAppDocumentPermissions::canUnlock(document)));
        m_splitPermission->setVisible(!isAssembleAllowed);
    }

    // Crop: the size of the first output page in the header
    if (m_cropHeader)
    {
        m_cropHeader->setHint(page >= 0 && facts.outputRects[0].isValid() ? PDFAppPreparePageCanvas::getSizeText(facts.outputRects[0].size()) : QString());
    }
    if (m_cropMode)
    {
        m_cropMode->setValue(int(settings.cropMode));
    }
    if (m_cropNote)
    {
        // R13a-14 (b), (c): beside the mode that needs the detection, why it crops nothing on this page (the sentence of
        // the detection: a page too large to analyze, a /UserUnit above 1)
        const bool isContentMode = settings.cropMode == Crop::Automatic || settings.cropMode == Crop::SameSize;
        const QString note = isContentMode ? facts.detectionNote : QString();
        m_cropNote->setText(note);
        m_cropNote->setVisible(!note.isEmpty());
    }
    Helper::setSpinValue(m_margin, Helper::toMillimeters(settings.cropMargin));
    Helper::setReason(m_margin, settings.cropMode == Crop::Automatic || settings.cropMode == Crop::SameSize, PDFAppPreparePanelTexts::getMarginReason());
    if (m_oddEven)
    {
        m_oddEven->setChecked(defaults.isCropOddEven);
    }
    Helper::setReason(m_oddEven, settings.cropMode == Crop::SameSize, PDFAppPreparePanelTexts::getOddEvenReason());

    // The summary and the callout (the kept counts of the session)
    if (m_summary)
    {
        const QString summary = PDFAppPreparePanelTexts::getSummaryText(forecast);
        m_summary->setText(summary);
        m_summary->setVisible(!summary.isEmpty());
    }
    if (m_callout)
    {
        const bool hasSignatures = m_gui && m_gui->getFacts().hasSignatures;
        const int layerPages = forecast.outcome.isDone() ? forecast.changedPagesWithTextLayer : 0;
        const int changedPages = forecast.outcome.isDone() ? forecast.changedPages : 0;
        const QString title = PDFAppPreparePanelTexts::getLayerCalloutTitle(layerPages, hasSignatures, changedPages);
        m_callout->setTexts(title, PDFAppPreparePanelTexts::getLayerCalloutText(layerPages, hasSignatures, changedPages));
        m_callout->setVisible(!title.isEmpty());
    }
}

void PDFAppPrepareSettingsPanel::writeSettings(const PDFScanPreparationPageSettings& settings)
{
    PDFScanPreparationSession* session = getSession();
    const PDFInteger page = getPage();
    if (!session || page < 0)
    {
        return;
    }

    // One undo step; the session's pageChanged shows what it took
    QPointer<PDFAppPrepareSettingsPanel> self(this);
    const PDFOCRPartOutcome outcome = session->setPageSettings(page, settings);
    if (!self || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    if (!outcome.isDone())
    {
        // A refused value is never shown as set: the values of the session again, the reason in the status bar
        updateFromSession();
        if (m_gui)
        {
            // The last call
            m_gui->showMessage(outcome.reason);
        }
    }
}

void PDFAppPrepareSettingsPanel::writeDefaults(const PDFScanPreparationDefaults& defaults)
{
    if (!m_gui || !getSession())
    {
        return;
    }

    QPointer<PDFAppPrepareSettingsPanel> self(this);
    QPointer<PDFAppToolGUIPrepareScans> gui = m_gui;
    const PDFOCRPartOutcome outcome = gui->setDefaults(defaults);
    if (!self || !gui || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    updateFromSession();
    if (!outcome.isDone())
    {
        // The last call
        gui->showMessage(outcome.reason);
    }
}

void PDFAppPrepareSettingsPanel::onDeskewClicked(bool isChecked)
{
    const PDFScanPreparationSession* session = getSession();
    const PDFInteger page = getPage();
    if (!session || page < 0)
    {
        return;
    }

    PDFScanPreparationPageSettings settings = session->getPageSettings(page);
    settings.isDeskewOn = isChecked;
    settings.isDeskewEdited = true;
    writeSettings(settings);
}

void PDFAppPrepareSettingsPanel::onAngleEntered(double value)
{
    const PDFScanPreparationSession* session = getSession();
    const PDFInteger page = getPage();
    if (!session || page < 0)
    {
        return;
    }

    PDFScanPreparationPageSettings settings = session->getPageSettings(page);
    settings.isDeskewOn = true;
    settings.deskewAngle = value;
    settings.isDeskewEdited = true;
    writeSettings(settings);
}

void PDFAppPrepareSettingsPanel::onUseDetectedClicked()
{
    const PDFScanPreparationSession* session = getSession();
    const PDFInteger page = getPage();
    if (!session || page < 0)
    {
        return;
    }

    const PDFScanPreparationPageFacts facts = session->getPageFacts(page);
    if (!facts.isDetected || !std::isfinite(facts.detectedSkew))
    {
        return;
    }

    // The detected angle rounded to the step of the angle (as the proposals of the session)
    PDFScanPreparationPageSettings settings = session->getPageSettings(page);
    settings.isDeskewOn = true;
    settings.deskewAngle = PDFAppPreparePageCanvas::getSteppedAngle(facts.detectedSkew, 0);
    settings.isDeskewEdited = true;
    writeSettings(settings);
}

void PDFAppPrepareSettingsPanel::onMinimumEntered(double value)
{
    PDFScanPreparationSession* session = getSession();
    if (!session)
    {
        return;
    }

    PDFScanPreparationDefaults defaults = session->getDefaults();
    defaults.deskewMinimum = value;
    writeDefaults(defaults);
}

void PDFAppPrepareSettingsPanel::onSplitModeChosen(int value)
{
    const PDFScanPreparationSession* session = getSession();
    const PDFInteger page = getPage();
    if (!session || page < 0)
    {
        return;
    }

    // A mode starts with the detected spine or the middle of the page
    const PDFScanPreparationPageSettings::SplitMode mode = PDFScanPreparationPageSettings::SplitMode(value);
    PDFScanPreparationPageSettings settings = session->getPageSettings(page);
    if (settings.splitMode == mode)
    {
        return;
    }
    settings.splitMode = mode;
    if (mode != PDFScanPreparationPageSettings::SplitMode::None)
    {
        settings.splitPosition = getStartSplitPosition(session->getPageFacts(page), mode);
    }
    settings.isSplitEdited = true;
    writeSettings(settings);
}

void PDFAppPrepareSettingsPanel::onPositionEntered(double value)
{
    const PDFScanPreparationSession* session = getSession();
    const PDFInteger page = getPage();
    if (!session || page < 0)
    {
        return;
    }

    PDFScanPreparationPageSettings settings = session->getPageSettings(page);
    settings.splitPosition = PDFAppPrepareSettingsPanelHelper::toPoints(value);
    settings.isSplitEdited = true;
    writeSettings(settings);
}

void PDFAppPrepareSettingsPanel::onGutterEntered(double value)
{
    const PDFScanPreparationSession* session = getSession();
    const PDFInteger page = getPage();
    if (!session || page < 0)
    {
        return;
    }

    PDFScanPreparationPageSettings settings = session->getPageSettings(page);
    settings.gutterWidth = PDFAppPrepareSettingsPanelHelper::toPoints(value);
    settings.isSplitEdited = true;
    writeSettings(settings);
}

void PDFAppPrepareSettingsPanel::onOrderChosen(int value)
{
    const PDFScanPreparationSession* session = getSession();
    const PDFInteger page = getPage();
    if (!session || page < 0)
    {
        return;
    }

    PDFScanPreparationPageSettings settings = session->getPageSettings(page);
    settings.isSecondFirst = value == 1;
    settings.isSplitEdited = true;
    writeSettings(settings);
}

void PDFAppPrepareSettingsPanel::onCropModeChosen(int value)
{
    const PDFScanPreparationSession* session = getSession();
    const PDFInteger page = getPage();
    if (!session || page < 0)
    {
        return;
    }

    const PDFScanPreparationPageSettings::CropMode mode = PDFScanPreparationPageSettings::CropMode(value);
    PDFScanPreparationPageSettings settings = session->getPageSettings(page);
    if (settings.cropMode == mode)
    {
        return;
    }
    settings.cropMode = mode;
    if (mode == PDFScanPreparationPageSettings::CropMode::Manual && !settings.manualCrop.isValid())
    {
        // Manual starts with the rectangle shown now (the output rectangle, else the whole page)
        const PDFScanPreparationPageFacts facts = session->getPageFacts(page);
        settings.manualCrop = facts.outputRects[0].isValid() ? facts.outputRects[0] : QRectF(QPointF(0.0, 0.0), facts.visibleSize);
    }
    settings.isCropEdited = true;
    writeSettings(settings);
}

void PDFAppPrepareSettingsPanel::onMarginEntered(double value)
{
    const PDFScanPreparationSession* session = getSession();
    const PDFInteger page = getPage();
    if (!session || page < 0)
    {
        return;
    }

    PDFScanPreparationPageSettings settings = session->getPageSettings(page);
    settings.cropMargin = PDFAppPrepareSettingsPanelHelper::toPoints(value);
    settings.isCropEdited = true;
    writeSettings(settings);
}

void PDFAppPrepareSettingsPanel::onOddEvenClicked(bool isChecked)
{
    PDFScanPreparationSession* session = getSession();
    if (!session)
    {
        return;
    }

    PDFScanPreparationDefaults defaults = session->getDefaults();
    defaults.isCropOddEven = isChecked;
    writeDefaults(defaults);
}

void PDFAppPrepareSettingsPanel::onPageChanged(qint64 pageIndex)
{
    // The current page changed, or a count of the forecast did (the summary, the callout)
    Q_UNUSED(pageIndex);
    updateFromSession();
}

void PDFAppPrepareSettingsPanel::onStateChanged()
{
    updateFromSession();
}

}   // namespace pdf

#include "moc_pdfapppreparepanel.cpp"
