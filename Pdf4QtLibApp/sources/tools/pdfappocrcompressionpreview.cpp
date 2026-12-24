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

#include "pdfappocrcompressionpreview.h"
#include "pdfapplocale.h"
#include "pdfappocrfeatures.h"
#include "pdfappocroutputsection.h"
#include "pdfappocrsettingsbinder.h"
#include "pdfappocrworkspace.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrsession.h"
#include "pdfpainterutils.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"
#include "pdfthemefonts.h"
#include "pdfthemeiconengine.h"

#include <QCheckBox>
#include <QFocusEvent>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace pdf
{

/// Helpers of the preview of the compression
class PDFAppOcrCompressionPreviewHelper
{
public:
    PDFAppOcrCompressionPreviewHelper() = delete;

    /// A chip with a text centered at \p center (\p isDark: bg/scrim with icon/on-accent text - a
    /// caption; else the surface with its border - a message), wrapped to \p maximumWidth
    static void paintChip(QPainter* painter, const QPointF& anchor, bool isCentered, const QString& text, bool isDark, qreal maximumWidth)
    {
        const QFont font = PDFThemeFonts::getFont(QFont::Medium, 12);
        const qreal padding = 8.0;
        const qreal textWidth = std::min(PDFStylePainter::textWidth(text, font), std::max(40.0, maximumWidth - 2.0 * padding));
        const QRectF textBounds = QFontMetricsF(font).boundingRect(QRectF(0.0, 0.0, textWidth, 10000.0), int(Qt::AlignCenter | Qt::TextWordWrap), text);
        const QSizeF size(textWidth + 2.0 * padding, std::max(24.0, textBounds.height() + 8.0));
        const QPointF topLeft = isCentered ? anchor - QPointF(size.width() * 0.5, size.height() * 0.5) : anchor;

        const QRectF chip(topLeft, size);
        const PDFStylePainter::Radii radii(6);
        if (isDark)
        {
            PDFStylePainter::fill(painter, chip, radii, PDFThemeColors::BgScrim);
        }
        else
        {
            PDFStylePainter::fill(painter, chip, radii, PDFThemeColors::BgSurface);
            PDFStylePainter::strokeInside(painter, chip, radii, PDFThemeColors::BorderDefault);
        }
        PDFStylePainter::text(painter, chip.adjusted(padding, 0.0, -padding, 0.0), int(Qt::AlignCenter | Qt::TextWordWrap), text, font,
                              PDFStylePainter::color(isDark ? PDFThemeColors::IconOnAccent : PDFThemeColors::TextPrimary));
    }

    /// A control enabled, or disabled with its reason as its tooltip and accessible description
    static void setEnabledWithReason(QWidget* control, const QString& reason, const QString& tooltip)
    {
        if (!control)
        {
            return;
        }
        control->setEnabled(reason.isEmpty());
        control->setToolTip(reason.isEmpty() ? tooltip : reason);
        control->setAccessibleDescription(reason);
    }

    static QString formatSize(qint64 bytes)
    {
        return PDFAppLocale::formatDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
    }

    /// "Text scan" / "Picture" (the title of a row of the list Image)
    static QString getKindTitle(PDFOCRCompressionImagePreview::Kind kind)
    {
        return kind == PDFOCRCompressionImagePreview::Kind::TextScan ? PDFAppOcrCompressionPreviewDialog::tr("Text scan") : PDFAppOcrCompressionPreviewDialog::tr("Picture");
    }
};

// -------------------------------------------------------------------------
// PDFAppOcrCompressionComparison
// -------------------------------------------------------------------------

PDFAppOcrCompressionComparison::PDFAppOcrCompressionComparison(QWidget* parent) :
    BaseClass(parent)
{
    setObjectName(QStringLiteral("ocrCompressionComparison"));
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(tr("Comparison of the original and the compressed image"));
    updateAccessibleDescription();
}

PDFAppOcrCompressionComparison::~PDFAppOcrCompressionComparison()
{

}

void PDFAppOcrCompressionComparison::setImages(const QImage& before, const QImage& after, int reduction)
{
    m_before = before;
    m_after = after.isNull() ? before : after;
    m_reduction = std::max(1, reduction);
    clampPan();
    update();
}

void PDFAppOcrCompressionComparison::clearImages()
{
    m_before = QImage();
    m_after = QImage();
    m_reduction = 1;
    update();
}

void PDFAppOcrCompressionComparison::setMessage(const QString& message, bool isOverImages)
{
    m_message = message;
    m_isMessageOverImages = isOverImages;
    update();
}

const std::vector<int>& PDFAppOcrCompressionComparison::getZoomLevels()
{
    static const std::vector<int> levels = { 50, 100, 200, 400 };
    return levels;
}

void PDFAppOcrCompressionComparison::setZoom(int zoom)
{
    const std::vector<int>& levels = getZoomLevels();
    if (zoom != ZOOM_FIT && std::find(levels.cbegin(), levels.cend(), zoom) == levels.cend())
    {
        return;
    }

    const double oldScale = getScale();
    m_zoom = zoom;
    const double newScale = getScale();
    if (zoom == ZOOM_FIT)
    {
        m_pan = QPointF();
    }
    else if (oldScale > 0.0)
    {
        // The point in the middle stays in the middle
        m_pan *= newScale / oldScale;
    }
    clampPan();
    update();
}

void PDFAppOcrCompressionComparison::setDividerPosition(double position)
{
    const double bounded = std::isfinite(position) ? std::clamp(position, 0.0, 1.0) : 0.5;
    if (bounded != m_divider)
    {
        m_divider = bounded;
        updateAccessibleDescription();
        update();
    }
}

double PDFAppOcrCompressionComparison::getDividerX() const
{
    return m_divider * double(width());
}

QSizeF PDFAppOcrCompressionComparison::getDocumentImageSize() const
{
    return QSizeF(double(m_before.width()) * double(m_reduction), double(m_before.height()) * double(m_reduction));
}

double PDFAppOcrCompressionComparison::getScale() const
{
    if (m_zoom != ZOOM_FIT)
    {
        return double(m_zoom) / 100.0;
    }

    const QSizeF size = getDocumentImageSize();
    if (size.isEmpty() || width() <= 0 || height() <= 0)
    {
        return 1.0;
    }
    return std::min(double(width()) / size.width(), double(height()) / size.height());
}

QRectF PDFAppOcrCompressionComparison::getImageRect() const
{
    if (!hasImages())
    {
        return QRectF();
    }

    const QSizeF size = getDocumentImageSize() * getScale();
    const QPointF center = QRectF(rect()).center() + m_pan;
    return QRectF(center - QPointF(size.width() * 0.5, size.height() * 0.5), size);
}

void PDFAppOcrCompressionComparison::clampPan()
{
    // At least a strip of the images stays in the widget
    const QSizeF size = hasImages() ? getDocumentImageSize() * getScale() : QSizeF();
    const double limitX = std::max(0.0, (size.width() + double(width())) * 0.5 - 16.0);
    const double limitY = std::max(0.0, (size.height() + double(height())) * 0.5 - 16.0);
    m_pan.setX(std::clamp(m_pan.x(), -limitX, limitX));
    m_pan.setY(std::clamp(m_pan.y(), -limitY, limitY));
}

void PDFAppOcrCompressionComparison::updateAccessibleDescription()
{
    setAccessibleDescription(tr("The divider is at %1 % of the width: the original is on the left, the compressed image on the right.").arg(PDFAppLocale::formatNumber(qRound(m_divider * 100.0))));
}

void PDFAppOcrCompressionComparison::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    PDFStylePainter::fill(&painter, QRectF(rect()), PDFStylePainter::Radii(0), PDFThemeColors::BgTrack);

    const double dividerX = getDividerX();
    if (hasImages())
    {
        // The SAME rectangle for both images: the halves are the same pixels of the same zoom
        const QRectF imageRect = getImageRect();
        const bool isSmooth = getScale() * double(m_reduction) < 1.0;
        {
            PDFPainterStateGuard guard(&painter);
            painter.setRenderHint(QPainter::SmoothPixmapTransform, isSmooth);
            painter.setClipRect(QRectF(0.0, 0.0, dividerX, double(height())));
            painter.drawImage(imageRect, m_before);
        }
        {
            PDFPainterStateGuard guard(&painter);
            painter.setRenderHint(QPainter::SmoothPixmapTransform, isSmooth);
            painter.setClipRect(QRectF(dividerX, 0.0, double(width()) - dividerX, double(height())));
            painter.drawImage(imageRect, m_after);
        }

        // The orange divider with its round knob; the focus ring around the knob
        const QColor dividerColor = PDFStylePainter::color(PDFThemeColors::AccentAmberIcon);
        const QPointF knob(dividerX, double(height()) * 0.5);
        {
            PDFPainterStateGuard guard(&painter);
            painter.setRenderHint(QPainter::Antialiasing, true);
            painter.setPen(QPen(dividerColor, 2.0));
            painter.drawLine(QPointF(dividerX, 0.0), QPointF(dividerX, double(height())));
            painter.setBrush(dividerColor);
            painter.setPen(Qt::NoPen);
            painter.drawEllipse(knob, double(KNOB_RADIUS), double(KNOB_RADIUS));
            if (hasFocus())
            {
                painter.setBrush(Qt::NoBrush);
                painter.setPen(QPen(PDFStylePainter::color(PDFThemeColors::BorderFocus), 2.0));
                painter.drawEllipse(knob, double(KNOB_RADIUS) + 4.0, double(KNOB_RADIUS) + 4.0);
            }
        }

        // The captions (the images are content: the same sides in both directions)
        PDFAppOcrCompressionPreviewHelper::paintChip(&painter, QPointF(8.0, 8.0), false, tr("Original"), true, double(width()));
        PDFAppOcrCompressionPreviewHelper::paintChip(&painter, QPointF(dividerX + 8.0, 8.0), false, tr("Compressed"), true, double(width()));
    }

    if (!m_message.isEmpty())
    {
        PDFAppOcrCompressionPreviewHelper::paintChip(&painter, QRectF(rect()).center(), true, m_message, false, double(width()) - 32.0);
    }
}

void PDFAppOcrCompressionComparison::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
    {
        m_dragMode = DragMode::Divider;
        setDividerPosition(width() > 0 ? event->position().x() / double(width()) : 0.5);
        event->accept();
        return;
    }
    if (event->button() == Qt::RightButton || event->button() == Qt::MiddleButton)
    {
        m_dragMode = DragMode::Pan;
        m_dragStart = event->position();
        m_panStart = m_pan;
        event->accept();
        return;
    }
    BaseClass::mousePressEvent(event);
}

void PDFAppOcrCompressionComparison::mouseMoveEvent(QMouseEvent* event)
{
    switch (m_dragMode)
    {
        case DragMode::Divider:
            setDividerPosition(width() > 0 ? event->position().x() / double(width()) : 0.5);
            event->accept();
            return;

        case DragMode::Pan:
            m_pan = m_panStart + (event->position() - m_dragStart);
            clampPan();
            update();
            event->accept();
            return;

        case DragMode::None:
            break;
    }
    BaseClass::mouseMoveEvent(event);
}

void PDFAppOcrCompressionComparison::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_dragMode != DragMode::None)
    {
        m_dragMode = DragMode::None;
        event->accept();
        return;
    }
    BaseClass::mouseReleaseEvent(event);
}

void PDFAppOcrCompressionComparison::wheelEvent(QWheelEvent* event)
{
    const int delta = event->angleDelta().y();
    if (delta == 0 || !hasImages())
    {
        BaseClass::wheelEvent(event);
        return;
    }

    // The next level of the list from the zoom of now (Fit included), bounded by the list
    const double percent = getScale() * 100.0;
    const std::vector<int>& levels = getZoomLevels();
    int zoom = delta > 0 ? levels.back() : levels.front();
    for (const int level : levels)
    {
        if (delta > 0 && double(level) > percent + 0.5)
        {
            zoom = level;
            break;
        }
        if (delta < 0 && double(level) < percent - 0.5)
        {
            zoom = level;
        }
    }
    event->accept();

    if (zoom != m_zoom)
    {
        setZoom(zoom);
        Q_EMIT zoomStepped(zoom);
    }
}

void PDFAppOcrCompressionComparison::keyPressEvent(QKeyEvent* event)
{
    switch (event->key())
    {
        case Qt::Key_Left:
            setDividerPosition(m_divider - DIVIDER_STEP);
            event->accept();
            return;
        case Qt::Key_Right:
            setDividerPosition(m_divider + DIVIDER_STEP);
            event->accept();
            return;
        case Qt::Key_Home:
            setDividerPosition(0.0);
            event->accept();
            return;
        case Qt::Key_End:
            setDividerPosition(1.0);
            event->accept();
            return;
        default:
            break;
    }

    // Page Up / Page Down and the rest go to the dialog
    BaseClass::keyPressEvent(event);
}

void PDFAppOcrCompressionComparison::focusOutEvent(QFocusEvent* event)
{
    m_dragMode = DragMode::None;
    BaseClass::focusOutEvent(event);
    update();
}

// -------------------------------------------------------------------------
// PDFAppOcrCompressionPreviewDialog
// -------------------------------------------------------------------------

PDFAppOcrCompressionPreviewDialog::PDFAppOcrCompressionPreviewDialog(PDFAppOcrWorkspace* workspace, QWidget* parent) :
    BaseClass(PDFThemeIcons::Badge::Information, true, getTitle(), QString(), WIDTH, parent),
    m_workspace(workspace)
{
    setObjectName(QStringLiteral("ocrCompressionPreviewDialog"));

    // The excluded images this dialog writes belong to one revision (the rule of the binder)
    PDFAppOcrSettingsBinder::attachRevisionRule(workspace);
    PDFOCRDocumentState* state = workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
    m_preview = new PDFOCRCompressionPreview(state, this);
    m_request = PDFAppOcrSettingsBinder::getApplyRequest(workspace);
    m_settings = PDFAppOcrSettingsBinder::getConfiguration(workspace).compression;

    // The row of the navigation: Page with its chevrons, Image, Zoom (frame 37)
    QWidget* navigation = new QWidget(this);
    navigation->setObjectName(QStringLiteral("ocrPreviewNavigation"));
    QHBoxLayout* navigationLayout = new QHBoxLayout(navigation);
    navigationLayout->setContentsMargins(0, 0, 0, 0);
    navigationLayout->setSpacing(8);

    m_previous = new QToolButton(navigation);
    m_previous->setObjectName(QStringLiteral("ocrPreviewPreviousPage"));
    m_previous->setIcon(PDFThemeIcons::getIcon(QStringLiteral("chevron-left")));
    m_previous->setAutoRaise(true);
    m_previous->setAccessibleName(tr("Previous page"));
    navigationLayout->addWidget(m_previous);

    m_pageBox = new PDFAppOcrChoiceBox(QStringLiteral("ocrPreviewPage"), PAGE_LIST_WIDTH, navigation);
    m_pageBox->setAccessibleName(tr("Page"));
    navigationLayout->addWidget(m_pageBox);

    m_next = new QToolButton(navigation);
    m_next->setObjectName(QStringLiteral("ocrPreviewNextPage"));
    m_next->setIcon(PDFThemeIcons::getIcon(QStringLiteral("chevron-right")));
    m_next->setAutoRaise(true);
    m_next->setAccessibleName(tr("Next page"));
    navigationLayout->addWidget(m_next);

    navigationLayout->addSpacing(8);
    navigationLayout->addWidget(new PDFLabel(tr("Image"), PDFThemeFonts::Role::Body, PDFThemeColors::TextSecondary, navigation));
    m_imageBox = new PDFAppOcrChoiceBox(QStringLiteral("ocrPreviewImage"), IMAGE_LIST_WIDTH, navigation);
    m_imageBox->setAccessibleName(tr("Image"));
    navigationLayout->addWidget(m_imageBox);
    navigationLayout->addStretch(1);

    navigationLayout->addWidget(new PDFLabel(tr("Zoom"), PDFThemeFonts::Role::Body, PDFThemeColors::TextSecondary, navigation));
    m_zoomBox = new PDFAppOcrChoiceBox(QStringLiteral("ocrPreviewZoom"), ZOOM_LIST_WIDTH, navigation);
    m_zoomBox->setAccessibleName(tr("Zoom"));
    m_zoomBox->setChoices(getZoomChoices());
    m_zoomBox->setValue(100);
    navigationLayout->addWidget(m_zoomBox);
    addContent(navigation);

    // The comparison (h 380), at 100 % as drawn
    m_comparison = new PDFAppOcrCompressionComparison(this);
    m_comparison->setFixedHeight(COMPARISON_HEIGHT);
    m_comparison->setZoom(100);
    addContent(m_comparison);

    // The facts name the filter of the image of the document, the hint quotes reasons of the core:
    // text not written by the tool is never rich text
    m_facts = new PDFLabel(QString(), PDFThemeFonts::Role::Body, PDFThemeColors::TextPrimary, this);
    m_facts->setObjectName(QStringLiteral("ocrPreviewFacts"));
    m_facts->setTextFormat(Qt::PlainText);
    m_facts->setWordWrap(true);
    addContent(m_facts);

    // Threshold (the black and white text scans) and "Exclude this image from the compression"
    QWidget* options = new QWidget(this);
    options->setObjectName(QStringLiteral("ocrPreviewOptions"));
    QHBoxLayout* optionsLayout = new QHBoxLayout(options);
    optionsLayout->setContentsMargins(0, 0, 0, 0);
    optionsLayout->setSpacing(8);
    m_thresholdField = new QWidget(options);
    m_thresholdField->setObjectName(QStringLiteral("ocrPreviewThresholdField"));
    {
        QHBoxLayout* fieldLayout = new QHBoxLayout(m_thresholdField);
        fieldLayout->setContentsMargins(0, 0, 0, 0);
        fieldLayout->setSpacing(8);
        fieldLayout->addWidget(new PDFLabel(tr("Threshold"), PDFThemeFonts::Role::Body, PDFThemeColors::TextSecondary, m_thresholdField));
        m_threshold = new PDFAppOcrChoiceBox(QStringLiteral("ocrPreviewThreshold"), PDFAppOcrOutputBlock::THRESHOLD_LIST_WIDTH, m_thresholdField);
        m_threshold->setChoices(PDFAppOcrOutputBlock::getThresholdChoices());
        m_threshold->setAccessibleName(tr("Threshold"));
        fieldLayout->addWidget(m_threshold);
        m_thresholdValue = new PDFSpinBox(m_thresholdField);
        m_thresholdValue->setObjectName(QStringLiteral("ocrPreviewThresholdValue"));
        m_thresholdValue->setRange(0, 255);
        m_thresholdValue->setAccessibleName(tr("Threshold value"));
        m_thresholdValue->setFixedWidth(70);
        fieldLayout->addWidget(m_thresholdValue);
    }
    optionsLayout->addWidget(m_thresholdField);
    optionsLayout->addStretch(1);
    m_exclude = new QCheckBox(tr("Exclude this image from the compression"), options);
    m_exclude->setObjectName(QStringLiteral("ocrPreviewExclude"));
    optionsLayout->addWidget(m_exclude);
    addContent(options);

    m_hint = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, this);
    m_hint->setObjectName(QStringLiteral("ocrPreviewHint"));
    m_hint->setTextFormat(Qt::PlainText);
    m_hint->setWordWrap(true);
    addContent(m_hint);

    m_cancelButton = addActionButton(tr("Cancel"), false, false);
    m_cancelButton->setObjectName(QStringLiteral("ocrPreviewCancel"));
    m_confirmButton = addActionButton(getConfirmText(0), true, false);
    m_confirmButton->setObjectName(QStringLiteral("ocrPreviewConfirm"));
    m_confirmButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("check")));

    // The controls and the preview are children: plain connections
    connect(m_previous.data(), &QToolButton::clicked, this, &PDFAppOcrCompressionPreviewDialog::onPreviousClicked);
    connect(m_next.data(), &QToolButton::clicked, this, &PDFAppOcrCompressionPreviewDialog::onNextClicked);
    connect(m_pageBox.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrCompressionPreviewDialog::onPageChosen);
    connect(m_imageBox.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrCompressionPreviewDialog::onImageChosen);
    connect(m_zoomBox.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrCompressionPreviewDialog::onZoomChosen);
    connect(m_comparison.data(), &PDFAppOcrCompressionComparison::zoomStepped, this, &PDFAppOcrCompressionPreviewDialog::onZoomStepped);
    connect(m_threshold.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrCompressionPreviewDialog::onThresholdChosen);
    connect(m_thresholdValue.data(), &PDFSpinBox::valueEntered, this, &PDFAppOcrCompressionPreviewDialog::onThresholdEntered);
    connect(m_exclude.data(), &QCheckBox::clicked, this, &PDFAppOcrCompressionPreviewDialog::onExcludeClicked);
    connect(m_cancelButton.data(), &QPushButton::clicked, this, &PDFAppOcrCompressionPreviewDialog::onCancelClicked);
    connect(m_confirmButton.data(), &QPushButton::clicked, this, &PDFAppOcrCompressionPreviewDialog::onConfirmClicked);
    connect(m_preview, &PDFOCRCompressionPreview::imagePreviewReady, this, &PDFAppOcrCompressionPreviewDialog::onImagePreviewReady);

    if (workspace && state)
    {
        // The workspace, the state and the session are outside of the subtree
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::changed, this, &PDFAppOcrCompressionPreviewDialog::onWorkspaceChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFAppOcrCompressionPreviewDialog::onRevisionChanged);
        PDFDeferredDeletion::connect(state->getSession(), &PDFOCRSession::configurationChanged, this, &PDFAppOcrCompressionPreviewDialog::onConfigurationChanged);
    }

    updatePages();
    requestPreview();
    m_comparison->setFocus();
}

PDFAppOcrCompressionPreviewDialog::~PDFAppOcrCompressionPreviewDialog()
{

}

QString PDFAppOcrCompressionPreviewDialog::getTitle()
{
    return tr("Preview of the compression");
}

QString PDFAppOcrCompressionPreviewDialog::getKindText(PDFOCRCompressionImagePreview::Kind kind)
{
    return kind == PDFOCRCompressionImagePreview::Kind::TextScan ? tr("text scan") : tr("picture");
}

QString PDFAppOcrCompressionPreviewDialog::getEncodingText(const QString& encoding)
{
    // The compressor writes JBIG2 as one generic region (frame 37: "JBIG2 (generic region)")
    if (encoding == QLatin1String("JBIG2"))
    {
        return tr("JBIG2 (generic region)");
    }
    return encoding;
}

QString PDFAppOcrCompressionPreviewDialog::getSubtitle(PDFInteger pageIndex, const PDFOCRCompressionImagePreview* preview)
{
    if (pageIndex < 0)
    {
        return tr("No page is written into the PDF.");
    }

    const QString page = PDFAppLocale::formatNumber(pageIndex + 1);
    if (!preview || !preview->outcome.isDone() || preview->pageIndex != pageIndex)
    {
        return tr("Page %1").arg(page);
    }

    return tr("Page %1 · image %2 of %3 · %4 × %5 px, %6").arg(page, PDFAppLocale::formatNumber(preview->imageIndex + 1), PDFAppLocale::formatNumber(preview->imageCount),
                                                               PDFAppLocale::formatNumber(preview->pixelSize.width()), PDFAppLocale::formatNumber(preview->pixelSize.height()),
                                                               getKindText(preview->kind));
}

QString PDFAppOcrCompressionPreviewDialog::getFactsText(const PDFOCRCompressionImagePreview& preview)
{
    using Helper = PDFAppOcrCompressionPreviewHelper;

    QString result;
    if (preview.isCompressed)
    {
        result = tr("compressed");
    }
    else if (preview.isExcluded)
    {
        result = tr("excluded, kept as it is");
    }
    else
    {
        result = tr("kept as it is");
    }

    return tr("Kind: %1 · Original: %2, %3 · New: %4, %5 · Result: %6").arg(getKindText(preview.kind), Helper::formatSize(preview.originalBytes), preview.originalEncoding,
                                                                            Helper::formatSize(preview.newBytes), getEncodingText(preview.newEncoding), result);
}

QString PDFAppOcrCompressionPreviewDialog::getHintText(const PDFOCRCompressionImagePreview* preview)
{
    using Helper = PDFAppOcrCompressionPreviewHelper;

    const QString help = tr("Drag the orange line to compare; the right or middle button pans, the wheel zooms, Page Up and Page Down change the page.");
    if (!preview || !preview->outcome.isDone())
    {
        return help;
    }

    QString text = tr("Images of the page: %1 → %2.").arg(Helper::formatSize(preview->pageBytesBefore), Helper::formatSize(preview->pageBytesAfter)) + QLatin1Char(' ') + help;
    if (preview->reduction > 1)
    {
        text += QLatin1Char(' ') + tr("The images are shown reduced to 1/%1 of their size.").arg(PDFAppLocale::formatNumber(preview->reduction));
    }
    return text;
}

QString PDFAppOcrCompressionPreviewDialog::getConfirmText(int pageCount)
{
    return pageCount == 1 ? tr("Confirm for 1 Page") : tr("Confirm for %Ln Pages", "", pageCount);
}

QString PDFAppOcrCompressionPreviewDialog::getComputingText()
{
    return tr("Computing the preview…");
}

QString PDFAppOcrCompressionPreviewDialog::getKeptImagesText(int count)
{
    // C-1: "2 images of this page stay as they are: An image of more than 80 megapixels, … keeps it as it is."
    return (count == 1 ? tr("1 image of this page stays as it is: %1") : tr("%Ln images of this page stay as they are: %1", "", count)).arg(PDFOCRCompressionPreview::getKeptImagesReason());
}

QString PDFAppOcrCompressionPreviewDialog::getPagesCaption(int pageCount)
{
    // Frame 38: "43 PAGES TO WRITE"
    return pageCount == 1 ? tr("1 PAGE TO WRITE") : tr("%Ln PAGES TO WRITE", "", pageCount);
}

QString PDFAppOcrCompressionPreviewDialog::getPreviewComputedText()
{
    return tr("The preview of these settings is being computed.");
}

QString PDFAppOcrCompressionPreviewDialog::getClosedByRevisionText()
{
    return tr("The preview of the compression was closed without a confirmation: The document has changed.");
}

std::vector<PDFAppOcrChoice> PDFAppOcrCompressionPreviewDialog::getZoomChoices()
{
    // Frame convert-ocr-compression-preview-menus (Zoom)
    return { PDFAppOcrChoice{ PDFAppOcrCompressionComparison::ZOOM_FIT, tr("Fit"), QString(), QStringLiteral("fit-image"), QString() },
             PDFAppOcrChoice{ 50, tr("50 %"), QString(), QString(), QStringLiteral("50") },
             PDFAppOcrChoice{ 100, tr("100 % (1:1)"), QString(), QString(), QStringLiteral("100") },
             PDFAppOcrChoice{ 200, tr("200 %"), QString(), QString(), QStringLiteral("200") },
             PDFAppOcrChoice{ 400, tr("400 %"), QString(), QString(), QStringLiteral("400") } };
}

bool PDFAppOcrCompressionPreviewDialog::setPage(PDFInteger pageIndex)
{
    if (!std::binary_search(m_pages.cbegin(), m_pages.cend(), pageIndex))
    {
        return false;
    }

    if (pageIndex != m_pageIndex)
    {
        m_pageIndex = pageIndex;
        m_imageIndex = 0;
        if (m_pageBox)
        {
            m_pageBox->setValue(int(pageIndex));
        }
        requestPreview();
    }
    return true;
}

void PDFAppOcrCompressionPreviewDialog::stepPage(int step)
{
    auto it = std::lower_bound(m_pages.cbegin(), m_pages.cend(), m_pageIndex);
    if (it == m_pages.cend() || *it != m_pageIndex)
    {
        return;
    }

    const std::ptrdiff_t index = std::clamp<std::ptrdiff_t>(std::distance(m_pages.cbegin(), it) + step, 0, std::ptrdiff_t(m_pages.size()) - 1);
    setPage(m_pages[size_t(index)]);
}

void PDFAppOcrCompressionPreviewDialog::keyPressEvent(QKeyEvent* event)
{
    // Page Up and Page Down change the page (a list with the focus takes them itself)
    if (event->key() == Qt::Key_PageUp || event->key() == Qt::Key_PageDown)
    {
        stepPage(event->key() == Qt::Key_PageUp ? -1 : 1);
        event->accept();
        return;
    }

    // Enter in the threshold value only enters the value (the spin box has emitted valueEntered
    // and ignored the key): it never clicks "Confirm for N Pages"
    QWidget* focus = focusWidget();
    const bool isEnter = event->key() == Qt::Key_Enter || event->key() == Qt::Key_Return;
    if (isEnter && m_thresholdValue && focus && (focus == m_thresholdValue.data() || m_thresholdValue->isAncestorOf(focus)))
    {
        event->accept();
        return;
    }
    BaseClass::keyPressEvent(event);
}

void PDFAppOcrCompressionPreviewDialog::onPageChosen(int value)
{
    setPage(PDFInteger(value));
}

void PDFAppOcrCompressionPreviewDialog::onPreviousClicked()
{
    stepPage(-1);
}

void PDFAppOcrCompressionPreviewDialog::onNextClicked()
{
    stepPage(1);
}

void PDFAppOcrCompressionPreviewDialog::onImageChosen(int value)
{
    if (value >= 0 && value != m_imageIndex)
    {
        m_imageIndex = value;
        requestPreview();
    }
}

void PDFAppOcrCompressionPreviewDialog::onZoomChosen(int value)
{
    if (m_comparison)
    {
        m_comparison->setZoom(value);
    }
}

void PDFAppOcrCompressionPreviewDialog::onZoomStepped(int zoom)
{
    if (m_zoomBox)
    {
        m_zoomBox->setValue(zoom);
    }
}

void PDFAppOcrCompressionPreviewDialog::onThresholdChosen(int value)
{
    PDFOCRCompressionSettings settings = m_settings;
    settings.thresholdMethod = PDFOCRThresholdMethod(value);
    writeSettings(settings);
}

void PDFAppOcrCompressionPreviewDialog::onThresholdEntered(int value)
{
    PDFOCRCompressionSettings settings = m_settings;
    settings.manualThreshold = value;
    writeSettings(settings);
}

void PDFAppOcrCompressionPreviewDialog::onExcludeClicked(bool isChecked)
{
    const bool isShownImage = m_shown.outcome.isDone() && m_shown.pageIndex == m_pageIndex && m_shown.imageIndex == m_imageIndex && m_shown.image.isValid();
    if (!isShownImage)
    {
        updateControls();
        return;
    }

    PDFOCRCompressionSettings settings = m_settings;
    std::vector<PDFObjectReference>& excluded = settings.excludedImages;
    excluded.erase(std::remove(excluded.begin(), excluded.end(), m_shown.image), excluded.end());
    if (isChecked)
    {
        excluded.push_back(m_shown.image);
    }
    writeSettings(settings);
}

void PDFAppOcrCompressionPreviewDialog::writeSettings(const PDFOCRCompressionSettings& settings)
{
    // The OWN settings of the dialog: the configuration is written only by "Confirm for N Pages",
    // so Cancel changes nothing; the new preview is asked
    if (settings == m_settings)
    {
        updateControls();
        return;
    }

    m_settings = settings;
    m_isEdited = true;
    requestPreview();
}

void PDFAppOcrCompressionPreviewDialog::onConfirmClicked()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (!workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(this) || !getConfirmRefusal().isEmpty())
    {
        return;
    }

    // First the settings of the dialog into the configuration (no listener of it sees a
    // confirmation of other settings), then the confirmation of exactly those settings
    QPointer<PDFAppOcrCompressionPreviewDialog> guard(this);
    QString error;
    if (!PDFAppOcrSettingsBinder::setCompression(workspace, m_settings, &error))
    {
        if (guard)
        {
            m_error = error;
            updateControls();
        }
        return;
    }
    if (!guard || !m_workspace)
    {
        return;
    }

    const PDFOCRCompressionSettings settings = PDFAppOcrSettingsBinder::getConfiguration(workspace).compression;
    int pageCount = 0;
    const PDFOCRPartOutcome outcome = m_preview->confirm(m_request, settings, &pageCount);
    if (!outcome.isDone())
    {
        m_error = outcome.reason;
        updateControls();
        return;
    }

    // The forecast of the apply is asked again (the confirm button, the callout, the status)
    workspace->invalidate();
    accept();
    if (guard)
    {
        Q_EMIT confirmationChanged();
    }
}

void PDFAppOcrCompressionPreviewDialog::onCancelClicked()
{
    reject();
}

void PDFAppOcrCompressionPreviewDialog::onImagePreviewReady(quint64 request)
{
    if (request == 0 || request != m_pendingRequest || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    m_pendingRequest = 0;
    m_shown = m_preview->getImagePreview();
    m_shownSettings = m_requestedSettings;
    if (m_comparison)
    {
        if (m_shown.outcome.isDone())
        {
            m_comparison->setImages(m_shown.before, m_shown.after, m_shown.reduction);
            m_comparison->setMessage(QString(), false);
        }
        else
        {
            // An image above the bound, a page without an image: the reason instead of a picture
            m_comparison->clearImages();
            m_comparison->setMessage(m_shown.outcome.reason, false);
        }
    }
    updateImageList();
    updateControls();
}

void PDFAppOcrCompressionPreviewDialog::onConfigurationChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // A change of the configuration made elsewhere (the mode, an emptied exclusion list): the dialog
    // takes it, but keeps the threshold and the exclusions the user changed in it
    PDFOCRCompressionSettings settings = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data()).compression;
    if (m_isEdited)
    {
        settings.thresholdMethod = m_settings.thresholdMethod;
        settings.manualThreshold = m_settings.manualThreshold;
        settings.excludedImages = m_settings.excludedImages;
    }
    if (settings == m_settings)
    {
        updateControls();
        return;
    }

    m_settings = settings;
    m_error.clear();
    requestPreview();
}

void PDFAppOcrCompressionPreviewDialog::onWorkspaceChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The pages to write may change while the dialog is open (a page recognized, unchecked)
    m_request = PDFAppOcrSettingsBinder::getApplyRequest(m_workspace.data());
    const PDFInteger oldPage = m_pageIndex;
    updatePages();
    if (m_pageIndex != oldPage)
    {
        requestPreview();
    }
    else
    {
        updateControls();
    }
}

void PDFAppOcrCompressionPreviewDialog::onRevisionChanged()
{
    // The images are other objects now: the dialog closes without a confirmation; its owner tells
    // why (getClosedReason, read in the answer)
    if (!PDFDeferredDeletion::isRetired(this))
    {
        m_preview->cancel();
        m_pendingRequest = 0;
        m_closedReason = getClosedByRevisionText();
        reject();
    }
}

void PDFAppOcrCompressionPreviewDialog::requestPreview()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (!workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    m_error.clear();
    quint64 number = 0;
    const PDFOCRPartOutcome outcome = m_pageIndex >= 0 ? m_preview->requestImagePreview(m_request, m_settings, m_pageIndex, m_imageIndex, &number)
                                                       : PDFOCRPartOutcome::refused(PDFOCRApplyPlanner::getNothingToWriteText());
    m_pendingRequest = number;
    m_requestedSettings = m_settings;
    if (!outcome.isDone())
    {
        // Refused at once: the refusal is what the dialog shows for these settings
        m_shownSettings = m_settings;
    }
    if (outcome.isDone())
    {
        // The last images stay while the new ones are computed; the dialog stays usable
        if (m_comparison)
        {
            m_comparison->setMessage(getComputingText(), true);
        }
    }
    else
    {
        m_shown = PDFOCRCompressionImagePreview();
        m_shown.outcome = outcome;
        if (m_comparison)
        {
            m_comparison->clearImages();
            m_comparison->setMessage(outcome.reason, false);
        }
        updateImageList();
    }
    updateControls();
}

void PDFAppOcrCompressionPreviewDialog::updatePages()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRDocumentState* state = workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
    std::vector<PDFInteger> pages = state && state->getEnvironment() ? PDFOCRApplyPlanner::getPagesToWrite(state, m_request) : std::vector<PDFInteger>();
    std::sort(pages.begin(), pages.end());
    if (pages == m_pages && (m_pageIndex >= 0 || pages.empty()))
    {
        return;
    }

    // The rows of the pages to write (bounded by them; no widget per page) under the caption of frame 38
    m_pages = std::move(pages);
    std::vector<PDFAppOcrChoice> choices;
    choices.reserve(m_pages.size() + 1);
    choices.push_back(PDFAppOcrChoice::createCaption(getPagesCaption(int(m_pages.size()))));
    for (const PDFInteger pageIndex : m_pages)
    {
        const QString number = PDFAppLocale::formatNumber(pageIndex + 1);
        choices.push_back(PDFAppOcrChoice{ int(pageIndex), tr("Page %1").arg(number), QString(), QString(), number });
    }
    if (m_pageBox)
    {
        m_pageBox->setChoices(choices);
        m_pageBox->setAccessibleDescription(m_pages.size() == 1 ? tr("1 page to write") : tr("%Ln pages to write", "", int(m_pages.size())));
    }

    // The page shown stays; else the current page of the tool, else the first page to write
    if (!std::binary_search(m_pages.cbegin(), m_pages.cend(), m_pageIndex))
    {
        const PDFInteger currentPage = workspace ? workspace->getCurrentPage() : -1;
        m_pageIndex = std::binary_search(m_pages.cbegin(), m_pages.cend(), currentPage) ? currentPage : (m_pages.empty() ? -1 : m_pages.front());
        m_imageIndex = 0;
    }
    if (m_pageBox)
    {
        m_pageBox->setValue(int(m_pageIndex));
    }
}

void PDFAppOcrCompressionPreviewDialog::updateImageList()
{
    if (!m_imageBox)
    {
        return;
    }

    // The images of the page as the answer counts them (at most the bound of the core per page)
    const bool isAnswerOfPage = m_shown.pageIndex == m_pageIndex && m_shown.imageCount > 0;
    const int count = isAnswerOfPage ? m_shown.imageCount : 0;
    const QString page = PDFAppLocale::formatNumber(m_pageIndex + 1);
    std::vector<PDFAppOcrChoice> choices;
    choices.reserve(size_t(count));
    for (int i = 0; i < count; ++i)
    {
        const QString number = PDFAppLocale::formatNumber(i + 1);
        PDFAppOcrChoice choice{ i, tr("Image %1").arg(number), tr("Image %1 of page %2").arg(number, page), QString(), number };
        if (i == m_shown.imageIndex && m_shown.outcome.isDone())
        {
            const QString kind = PDFAppOcrCompressionPreviewHelper::getKindTitle(m_shown.kind);
            choice.title = tr("%1 × %2 px").arg(PDFAppLocale::formatNumber(m_shown.pixelSize.width()), PDFAppLocale::formatNumber(m_shown.pixelSize.height()));
            choice.description = count == 1 ? tr("%1 · the only image of page %2").arg(kind, page) : tr("%1 · image %2 of page %3").arg(kind, number, page);
        }
        choices.push_back(std::move(choice));
    }
    m_imageBox->setChoices(choices);
    m_imageBox->setValue(m_imageIndex);
    PDFAppOcrCompressionPreviewHelper::setEnabledWithReason(m_imageBox, count > 0 ? QString() : tr("The images of the page are listed when its preview is ready."), QString());
}

void PDFAppOcrCompressionPreviewDialog::updateControls()
{
    using Helper = PDFAppOcrCompressionPreviewHelper;

    const bool isShownImage = m_shown.outcome.isDone() && m_shown.pageIndex == m_pageIndex && m_shown.imageIndex == m_imageIndex;
    setText(getSubtitle(m_pageIndex, isShownImage ? &m_shown : nullptr));

    // The chevrons with the reason at the ends of the list
    auto it = std::lower_bound(m_pages.cbegin(), m_pages.cend(), m_pageIndex);
    const bool isFirst = it == m_pages.cbegin();
    const bool isLast = it == m_pages.cend() || std::next(it) == m_pages.cend();
    Helper::setEnabledWithReason(m_previous, isFirst ? tr("This is the first page to write.") : QString(), tr("Previous page"));
    Helper::setEnabledWithReason(m_next, isLast ? tr("This is the last page to write.") : QString(), tr("Next page"));

    // C-1: an image the preview cannot show is kept as it is by a lossy write - the facts line says so
    const bool isAnswerOfPage = m_shown.pageIndex == m_pageIndex;
    const bool isKeptImage = isAnswerOfPage && m_shown.imageIndex == m_imageIndex && m_shown.isKept;
    if (m_facts)
    {
        m_facts->setText(isShownImage ? getFactsText(m_shown) : (isKeptImage ? m_shown.outcome.reason : QString()));
        m_facts->setVisible(isShownImage || isKeptImage);
    }

    // Threshold: the black and white text scans only; the value for Manual only
    if (m_threshold && m_thresholdValue)
    {
        m_threshold->setValue(int(m_settings.thresholdMethod));
        if (!m_thresholdValue->hasFocus())
        {
            m_thresholdValue->setValue(m_settings.manualThreshold);
        }
        Helper::setEnabledWithReason(m_thresholdValue, m_settings.thresholdMethod == PDFOCRThresholdMethod::Manual ? QString() : PDFAppOcrOutputBlock::getManualThresholdOnlyText(), QString());
    }
    PDFAppOcrFeatures::apply(m_thresholdField, PDFAppOcrFeature::OutputSection, m_settings.mode == PDFOCRCompressionMode::BitonalTextScans);

    if (m_exclude)
    {
        const bool canExclude = isShownImage && m_shown.image.isValid();
        m_exclude->setChecked(canExclude && m_settings.isExcluded(m_shown.image));
        Helper::setEnabledWithReason(m_exclude, canExclude ? QString() : tr("The image can be excluded when its preview is ready."), QString());
    }

    if (m_hint)
    {
        QString hint = m_error.isEmpty() ? getHintText(isShownImage ? &m_shown : nullptr) : m_error;
        if (m_error.isEmpty() && isAnswerOfPage && m_shown.keptImages > 0 && m_settings.isLossy())
        {
            hint = getKeptImagesText(m_shown.keptImages) + QLatin1Char(' ') + hint;
        }
        m_hint->setText(hint);
    }

    // "Confirm for N Pages": a lossy mode, a page to write and the preview of these settings shown
    if (m_confirmButton)
    {
        m_confirmButton->setText(getConfirmText(int(m_pages.size())));
        const QString reason = getConfirmRefusal();
        Helper::setEnabledWithReason(m_confirmButton, reason, QString());
        m_confirmButton->setStatusTip(reason);
    }
}

QString PDFAppOcrCompressionPreviewDialog::getConfirmRefusal() const
{
    if (!m_settings.isLossy())
    {
        return PDFOCRApplyPlanner::getCompressionNotLossyText();
    }
    if (m_pages.empty())
    {
        return PDFOCRApplyPlanner::getNothingToWriteText();
    }
    if (m_pendingRequest != 0 || !(m_shownSettings == m_settings))
    {
        // Only what the preview showed is confirmed
        return getPreviewComputedText();
    }
    return QString();
}

}   // namespace pdf

#include "moc_pdfappocrcompressionpreview.cpp"
