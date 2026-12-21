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

#include "pdfappprepareresult.h"
#include "pdfapplocale.h"
#include "pdfpainterutils.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"
#include "pdfthemefonts.h"

#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QPainter>
#include <QResizeEvent>
#include <QStringList>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace pdf
{

/// The painting of the caption chip of a picture
class PDFAppPrepareResultHelper
{
public:
    PDFAppPrepareResultHelper() = delete;

    /// The largest side of a requested picture in device pixels (before the bound of the pixels)
    static constexpr double MAXIMUM_SIDE = 32768.0;

    /// A dark chip with \p text at \p anchor (its top leading corner), at most \p maximumWidth wide
    static void paintChip(QPainter* painter, const QPointF& anchor, bool isRightToLeft, const QString& text, qreal maximumWidth)
    {
        const QFont font = PDFThemeFonts::getFont(QFont::Medium, 12);
        const qreal padding = 8.0;
        const qreal textWidth = std::max(qreal(0.0), std::min(PDFStylePainter::textWidth(text, font), maximumWidth - 2.0 * padding));
        const QSizeF size(textWidth + 2.0 * padding, 22.0);
        const QPointF topLeft = isRightToLeft ? anchor - QPointF(size.width(), 0.0) : anchor;
        const QRectF chip(topLeft, size);
        const PDFStylePainter::Radii radii(6);
        PDFStylePainter::fill(painter, chip, radii, PDFThemeColors::BgScrim);
        PDFStylePainter::text(painter, chip.adjusted(padding, 0.0, -padding, 0.0), int(Qt::AlignCenter), QFontMetricsF(font).elidedText(text, Qt::ElideRight, textWidth), font,
                              PDFStylePainter::color(PDFThemeColors::IconOnAccent));
    }
};

// -------------------------------------------------------- PDFAppPrepareResultPicture

PDFAppPrepareResultPicture::PDFAppPrepareResultPicture(QWidget* parent) :
    BaseClass(parent)
{
    setMinimumSize(48, 48);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

PDFAppPrepareResultPicture::~PDFAppPrepareResultPicture() = default;

void PDFAppPrepareResultPicture::setImage(const QImage& image)
{
    m_image = image;
    update();
}

void PDFAppPrepareResultPicture::setCaption(const QString& caption)
{
    if (m_caption != caption)
    {
        m_caption = caption;
        setAccessibleName(caption);
        update();
    }
}

QRectF PDFAppPrepareResultPicture::getImageRect() const
{
    if (m_image.isNull() || width() <= 0 || height() <= 0)
    {
        return QRectF();
    }

    // Fitted, the aspect ratio kept, at the top and in the middle of the width
    const QSizeF imageSize = QSizeF(m_image.size()).scaled(QSizeF(size()), Qt::KeepAspectRatio);
    return QRectF(QPointF((double(width()) - imageSize.width()) * 0.5, 0.0), imageSize);
}

void PDFAppPrepareResultPicture::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    const QRectF imageRect = getImageRect();
    if (imageRect.isEmpty())
    {
        return;
    }

    QPainter painter(this);
    {
        PDFPainterStateGuard guard(&painter);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawImage(imageRect, m_image);
    }
    PDFStylePainter::strokeInside(&painter, imageRect, PDFStylePainter::Radii(0), PDFThemeColors::BorderDefault);

    if (!m_caption.isEmpty())
    {
        const bool isRightToLeft = layoutDirection() == Qt::RightToLeft;
        const QPointF anchor = isRightToLeft ? imageRect.topRight() + QPointF(-8.0, 8.0) : imageRect.topLeft() + QPointF(8.0, 8.0);
        PDFAppPrepareResultHelper::paintChip(&painter, anchor, isRightToLeft, m_caption, imageRect.width() - 16.0);
    }
}

// -------------------------------------------------------- PDFAppPrepareResultView

PDFAppPrepareResultView::PDFAppPrepareResultView(PDFScanPreparationSession* session, QWidget* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_session(session)
{
    setObjectName(QStringLiteral("prepareResultView"));

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(MARGIN, MARGIN, MARGIN, MARGIN);
    layout->setSpacing(12);

    // The output pages are content: their order does not follow the direction of the layout
    m_pictureRow = new QWidget(this);
    m_pictureRow->setObjectName(QStringLiteral("prepareResultPictures"));
    m_pictureRow->setLayoutDirection(Qt::LeftToRight);
    QHBoxLayout* pictureLayout = new QHBoxLayout(m_pictureRow);
    pictureLayout->setContentsMargins(0, 0, 0, 0);
    pictureLayout->setSpacing(PICTURE_GAP);
    for (int i = 0; i < 2; ++i)
    {
        PDFAppPrepareResultPicture* picture = new PDFAppPrepareResultPicture(m_pictureRow);
        picture->setObjectName(QStringLiteral("prepareResultPicture%1").arg(i + 1));
        picture->hide();
        pictureLayout->addWidget(picture, 1);
        m_pictures[i] = picture;
    }
    m_pictureRow->hide();
    layout->addWidget(m_pictureRow, 1);

    // Waiting, the reason of a refusal
    m_messageLabel = new PDFLabel(QString(), PDFThemeFonts::Role::Body, PDFThemeColors::TextMuted, this);
    m_messageLabel->setObjectName(QStringLiteral("prepareResultMessage"));
    m_messageLabel->setTextFormat(Qt::PlainText);
    m_messageLabel->setWordWrap(true);
    m_messageLabel->setAlignment(Qt::AlignCenter);
    m_messageLabel->hide();
    layout->addWidget(m_messageLabel, 1);

    // The sentence of the frame r1.3
    m_sentenceLabel = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextMuted, this);
    m_sentenceLabel->setObjectName(QStringLiteral("prepareResultSentence"));
    m_sentenceLabel->setTextFormat(Qt::PlainText);
    m_sentenceLabel->setWordWrap(true);
    layout->addWidget(m_sentenceLabel);

    PDFScanPreparationSession* sessionObject = m_session.data();
    if (sessionObject && !PDFDeferredDeletion::isRetired(sessionObject))
    {
        // The session is outside of the subtree of the view
        PDFDeferredDeletion::connect(sessionObject, &PDFScanPreparationSession::revisionChanged, this, &PDFAppPrepareResultView::onRevisionChanged);
        PDFDeferredDeletion::connect(sessionObject, &PDFScanPreparationSession::pageChanged, this, &PDFAppPrepareResultView::onPageChanged);
        PDFDeferredDeletion::connect(sessionObject, &PDFScanPreparationSession::pagesChanged, this, &PDFAppPrepareResultView::onPagesChanged);
        PDFDeferredDeletion::connect(sessionObject, &PDFScanPreparationSession::previewFinished, this, &PDFAppPrepareResultView::onPreviewFinished);
    }
}

PDFAppPrepareResultView::~PDFAppPrepareResultView() = default;

void PDFAppPrepareResultView::setCurrentPage(PDFInteger pageIndex)
{
    if (m_currentPage == pageIndex)
    {
        return;
    }

    // The pictures of the old page go at once; the new ones are asked from the event loop
    m_currentPage = pageIndex;
    cancelAwaited();
    showState(State::Waiting, tr("Rendering the output pages…"));
    updateTexts();
    scheduleRequest();
    Q_EMIT statusTextChanged();
}

QString PDFAppPrepareResultView::getMessageText() const
{
    return (m_messageLabel && m_state != State::Shown) ? m_messageLabel->text() : QString();
}

QString PDFAppPrepareResultView::getSentenceText() const
{
    return m_sentenceLabel ? m_sentenceLabel->text() : QString();
}

PDFAppPrepareResultPicture* PDFAppPrepareResultView::getPicture(int index) const
{
    return (index >= 0 && index < 2) ? m_pictures[index].data() : nullptr;
}

int PDFAppPrepareResultView::getShownPictureCount() const
{
    return m_state == State::Shown ? m_shownPictureCount : 0;
}

QString PDFAppPrepareResultView::getStatusText() const
{
    // r1.3: "Result view · output pages of page 4"
    if (m_currentPage < 0)
    {
        return tr("Result view");
    }
    return tr("Result view · output pages of page %1").arg(PDFAppLocale::formatNumber(m_currentPage + 1));
}

QString PDFAppPrepareResultView::getCaption(PDFInteger outputPageIndex)
{
    return tr("Output page %1").arg(PDFAppLocale::formatNumber(outputPageIndex + 1));
}

QString PDFAppPrepareResultView::getSentence(PDFInteger pageIndex, const PDFScanPreparationPageFacts& facts, const PDFScanPreparationPageSettings& settings)
{
    QStringList parts;
    if (facts.isSplit)
    {
        switch (settings.splitMode)
        {
            case PDFScanPreparationPageSettings::SplitMode::SideBySide:
                parts << tr("split side by side");
                break;
            case PDFScanPreparationPageSettings::SplitMode::OneAboveAnother:
                parts << tr("split one above another");
                break;
            case PDFScanPreparationPageSettings::SplitMode::None:
                parts << tr("split");
                break;
        }
    }
    if (facts.isStraightened)
    {
        parts << tr("straightened");
    }
    if (facts.isCropped)
    {
        parts << tr("cropped");
    }

    const QString page = PDFAppLocale::formatNumber(pageIndex + 1);
    switch (parts.size())
    {
        case 0:
            return tr("Rendered from the really prepared document: page %1 is not changed.").arg(page);
        case 1:
            return tr("Rendered from the really prepared document: page %1 %2.").arg(page, parts[0]);
        case 2:
            return tr("Rendered from the really prepared document: page %1 %2 and %3.").arg(page, parts[0], parts[1]);
        default:
            break;
    }
    return tr("Rendered from the really prepared document: page %1 %2, %3 and %4.").arg(page, parts[0], parts[1], parts[2]);
}

QSize PDFAppPrepareResultView::getRequestSize(QSize area, qreal devicePixelRatio, int pictureCount)
{
    const double ratio = (std::isfinite(devicePixelRatio) && devicePixelRatio > 0.0) ? double(devicePixelRatio) : 1.0;
    const int count = std::clamp(pictureCount, 1, 2);

    // The place of one picture in device pixels; each side bounded before the bound of the pixels
    const double logicalWidth = std::max(1.0, double(area.width() - (count - 1) * PICTURE_GAP) / double(count));
    const double logicalHeight = std::max(1.0, double(area.height()));
    double width = std::clamp(logicalWidth * ratio, 1.0, PDFAppPrepareResultHelper::MAXIMUM_SIDE);
    double height = std::clamp(logicalHeight * ratio, 1.0, PDFAppPrepareResultHelper::MAXIMUM_SIDE);

    const double maximumPixels = double(PDFScanPreparationSession::MAXIMUM_PREVIEW_PIXELS);
    if (width * height > maximumPixels)
    {
        const double scale = std::sqrt(maximumPixels / (width * height));
        width = std::floor(width * scale);
        height = std::floor(height * scale);
    }
    return QSize(std::max(1, int(width)), std::max(1, int(height)));
}

void PDFAppPrepareResultView::retire()
{
    // The render of the session is the outside work of the view
    cancelAwaited();
}

void PDFAppPrepareResultView::resizeEvent(QResizeEvent* event)
{
    BaseClass::resizeEvent(event);

    // A size of another request asks again (the request of the same size is kept)
    PDFScanPreparationSession* session = m_session.data();
    if (!isVisible() || !session || m_currentPage < 0)
    {
        return;
    }
    const PDFScanPreparationPageFacts facts = session->getPageFacts(m_currentPage);
    if (getRequestSize(getPictureArea(), devicePixelRatioF(), facts.outputPageCount) != m_requestedSize)
    {
        scheduleRequest();
    }
}

void PDFAppPrepareResultView::showEvent(QShowEvent* event)
{
    BaseClass::showEvent(event);

    // The pictures shown are of the settings of now: nothing to ask
    const PDFScanPreparationSession* session = m_session.data();
    const bool isCurrent = m_state == State::Shown && session && m_awaitedPage == m_currentPage && m_awaitedRevision == session->getRevision() &&
                           m_awaitedGeneration == session->getSettingsGeneration();
    if (!isCurrent)
    {
        scheduleRequest();
    }
}

void PDFAppPrepareResultView::hideEvent(QHideEvent* event)
{
    // A hidden view awaits nothing; it asks again when it is shown
    cancelAwaited();
    BaseClass::hideEvent(event);
}

void PDFAppPrepareResultView::onRevisionChanged()
{
    // The pictures of the old revision go (the session drops its late render itself)
    m_isAwaiting = false;
    showState(State::Waiting, tr("Rendering the output pages…"));
    updateTexts();
    scheduleRequest();
}

void PDFAppPrepareResultView::onPageChanged(qint64 pageIndex)
{
    if (PDFInteger(pageIndex) == m_currentPage)
    {
        scheduleRequest();
        return;
    }

    // Another page changed: the numbers of the output pages may follow (one read of the facts of the current page)
    updateTexts();
}

void PDFAppPrepareResultView::onPagesChanged()
{
    updateTexts();
    scheduleRequest();
}

void PDFAppPrepareResultView::onPreviewFinished(const PDFScanPreparationPreview& preview)
{
    // Only the awaited answer: the page, the revision and the generation of the request
    const PDFScanPreparationSession* session = m_session.data();
    if (!m_isAwaiting || !session || preview.pageIndex != m_awaitedPage || preview.revision != m_awaitedRevision || preview.generation != m_awaitedGeneration ||
        preview.revision != session->getRevision())
    {
        return;
    }
    m_isAwaiting = false;

    if (!preview.outcome.isDone())
    {
        showState(State::Refused, preview.outcome.reason.isEmpty() ? tr("The output pages cannot be rendered.") : preview.outcome.reason);
        return;
    }

    // At most two pictures, each within the bound of the session
    int count = 0;
    for (const QImage& image : preview.images)
    {
        if (count >= 2)
        {
            break;
        }
        if (image.isNull() || qint64(image.width()) * qint64(image.height()) > PDFScanPreparationSession::MAXIMUM_PREVIEW_PIXELS)
        {
            continue;
        }
        m_pictures[count]->setImage(image);
        m_pictures[count]->show();
        ++count;
    }
    if (count == 0)
    {
        showState(State::Refused, tr("The output pages cannot be rendered."));
        return;
    }
    for (int i = count; i < 2; ++i)
    {
        m_pictures[i]->setImage(QImage());
        m_pictures[i]->hide();
    }

    m_shownPictureCount = count;
    m_state = State::Shown;
    m_messageLabel->hide();
    m_pictureRow->show();
    updateTexts();
}

void PDFAppPrepareResultView::onRequestQueued()
{
    m_isRequestQueued = false;
    PDFScanPreparationSession* session = m_session.data();
    if (PDFDeferredDeletion::isRetired(this) || !isVisible())
    {
        return;
    }

    if (!session || m_currentPage < 0 || m_currentPage >= session->getPageCount())
    {
        cancelAwaited();
        showState(State::Empty, QString());
        updateTexts();
        return;
    }

    const PDFScanPreparationPageFacts facts = session->getPageFacts(m_currentPage);
    const QSize size = getRequestSize(getPictureArea(), devicePixelRatioF(), facts.outputPageCount);

    // The request is remembered before the call: an answer may come at any later moment
    const PDFInteger pageIndex = m_currentPage;
    m_isAwaiting = true;
    m_awaitedPage = pageIndex;
    m_awaitedRevision = session->getRevision();
    m_awaitedGeneration = session->getSettingsGeneration();
    m_requestedSize = size;
    ++m_requestCount;
    if (m_state != State::Shown)
    {
        showState(State::Waiting, tr("Rendering the output pages…"));
    }

    QPointer<PDFAppPrepareResultView> guard(this);
    const PDFOCRPartOutcome outcome = session->requestPreview(pageIndex, size);
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    if (!outcome.isDone() && m_isAwaiting && m_awaitedPage == pageIndex)
    {
        m_isAwaiting = false;
        showState(State::Refused, outcome.reason);
    }
}

void PDFAppPrepareResultView::scheduleRequest()
{
    if (!m_isRequestQueued && !PDFDeferredDeletion::isRetired(this))
    {
        m_isRequestQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppPrepareResultView::onRequestQueued, Qt::QueuedConnection);
    }
}

void PDFAppPrepareResultView::cancelAwaited()
{
    if (!m_isAwaiting)
    {
        return;
    }

    m_isAwaiting = false;
    if (PDFScanPreparationSession* session = m_session.data())
    {
        session->cancelPreview();
    }
}

void PDFAppPrepareResultView::showState(State state, const QString& message)
{
    m_state = state;
    m_shownPictureCount = 0;
    for (const QPointer<PDFAppPrepareResultPicture>& picture : m_pictures)
    {
        if (picture)
        {
            picture->setImage(QImage());
            picture->hide();
        }
    }
    if (m_pictureRow)
    {
        m_pictureRow->hide();
    }
    if (m_messageLabel)
    {
        m_messageLabel->setText(message);
        m_messageLabel->setVisible(!message.isEmpty());
    }
}

void PDFAppPrepareResultView::updateTexts()
{
    const PDFScanPreparationSession* session = m_session.data();
    if (!session || m_currentPage < 0 || m_currentPage >= session->getPageCount())
    {
        m_sentenceLabel->setText(QString());
        for (const QPointer<PDFAppPrepareResultPicture>& picture : m_pictures)
        {
            picture->setCaption(QString());
        }
        return;
    }

    const PDFScanPreparationPageFacts facts = session->getPageFacts(m_currentPage);
    const PDFScanPreparationPageSettings settings = session->getPageSettings(m_currentPage);
    const PDFInteger firstOutputPage = facts.firstOutputPage >= 0 ? facts.firstOutputPage : m_currentPage;
    for (int i = 0; i < 2; ++i)
    {
        m_pictures[i]->setCaption(getCaption(firstOutputPage + i));
    }

    // R13a-14 (a): the preview of a changed page with a text layer from PDF4QT is the page with its layer removed (the
    // session renders it so); the view says it, the answer of "Prepare Pages" decides the write
    const QString sentence = getSentence(m_currentPage, facts, settings);
    const bool isLayerPage = facts.isChanged && (facts.warnings & quint32(PDFScanPreparationWarning::OwnTextLayer));
    m_sentenceLabel->setText(isLayerPage ? tr("%1 %2").arg(sentence, getLayerPageText()) : sentence);
}

QString PDFAppPrepareResultView::getLayerPageText()
{
    return tr("The output pages are shown without the text layer from PDF4QT; \"Prepare Pages\" asks whether to remove it or to leave this page as it is.");
}

QSize PDFAppPrepareResultView::getPictureArea() const
{
    // The view without its margins and without the sentence under the pictures
    const int sentenceHeight = m_sentenceLabel ? m_sentenceLabel->sizeHint().height() + 12 : 0;
    return QSize(std::max(1, width() - 2 * MARGIN), std::max(1, height() - 2 * MARGIN - sentenceHeight));
}

}   // namespace pdf

#include "moc_pdfappprepareresult.cpp"
