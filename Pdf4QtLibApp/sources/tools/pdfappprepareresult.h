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

#ifndef PDFAPPPREPARERESULT_H
#define PDFAPPPREPARERESULT_H

#include "pdfappglobal.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfglobal.h"
#include "pdfscanpreparationsession.h"

#include <QImage>
#include <QPointer>
#include <QSize>
#include <QString>
#include <QWidget>

namespace pdf
{

/// One output page of the result view: the picture fitted into the widget with its caption chip
/// "Output page 5" in the top leading corner of the picture (frame r1.3); the caption is also the
/// accessible name of the widget. The picture is content: not mirrored for a right-to-left layout.
/// Drawn by QPainter with the colors of the theme. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPrepareResultPicture : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppPrepareResultPicture(QWidget* parent);
    virtual ~PDFAppPrepareResultPicture() override;

    const QImage& getImage() const { return m_image; }
    void setImage(const QImage& image);

    const QString& getCaption() const { return m_caption; }
    void setCaption(const QString& caption);

    /// The rectangle of the picture in the widget (empty without one)
    QRectF getImageRect() const;

protected:
    virtual void paintEvent(QPaintEvent* event) override;

private:
    QImage m_image;
    QString m_caption;
};

/// THE RESULT VIEW OF PREPARE SCANNED PAGES (frame convert-prepare-scans-result, r1.3): the one or two
/// output pages of the current page side by side - rendered by the session from the really prepared
/// document (requestPreview / previewFinished) - with the captions "Output page 5" / "Output page 6"
/// (the numbers follow the splits before the page: PDFScanPreparationPageFacts::firstOutputPage, kept
/// by the session) and the sentence under them made from the facts of the page ("Rendered from the
/// really prepared document: page 4 split side by side, straightened and cropped."). A self-contained
/// piece: constructed with a session, shown in any parent, retired at any moment.
///
/// THE REQUEST: a change of the current page (setCurrentPage), of its settings or facts (pageChanged
/// of that page, pagesChanged), of the revision, of the size and a show ask again - always from the
/// event loop (one queued request however many changes came) and only while the view is visible. The
/// size is that of the place of one picture in device pixels, bounded by
/// PDFScanPreparationSession::MAXIMUM_PREVIEW_PIXELS (getRequestSize). While the render runs the view
/// says so ("Rendering the output pages…"); a refusal of the session or a failed render shows its
/// reason. An answer that is not the one awaited (another page, an older generation of the settings,
/// another revision) is dropped. Hidden or retired, the view cancels an awaited render
/// (PDFScanPreparationSession::cancelPreview; the retire hook). The view keeps at most two pictures.
///
/// THE STATUS: getStatusText "Result view · output pages of page 4"; statusTextChanged when the
/// current page changes (emitted last). The session is outside of the subtree: connected by
/// PDFDeferredDeletion::connect, held by a QPointer. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPrepareResultView : public QWidget, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppPrepareResultView(PDFScanPreparationSession* session, QWidget* parent);
    virtual ~PDFAppPrepareResultView() override;

    static constexpr int PICTURE_GAP = 16;
    static constexpr int MARGIN = 20;

    /// What the view shows
    enum class State
    {
        Empty,      ///< No page (or no session)
        Waiting,    ///< A render is awaited (or queued)
        Shown,      ///< The pictures of the current page
        Refused     ///< The reason of a refusal or of a failed render
    };

    PDFInteger getCurrentPage() const { return m_currentPage; }
    void setCurrentPage(PDFInteger pageIndex);

    State getState() const { return m_state; }

    /// The text in the middle (waiting, the reason of a refusal); empty when the pictures are shown
    QString getMessageText() const;

    /// The sentence under the pictures (frame r1.3)
    QString getSentenceText() const;

    /// The pictures (two widgets; the second one is hidden for one output page)
    PDFAppPrepareResultPicture* getPicture(int index) const;

    /// The pictures shown now (0 - 2)
    int getShownPictureCount() const;

    /// "Result view · output pages of page 4" (frame r1.3)
    QString getStatusText() const;

    /// "Output page 5"
    static QString getCaption(PDFInteger outputPageIndex);

    /// "Rendered from the really prepared document: page 4 split side by side, straightened and cropped."
    static QString getSentence(PDFInteger pageIndex, const PDFScanPreparationPageFacts& facts, const PDFScanPreparationPageSettings& settings);

    /// R13a-14 (a), no frame: the second sentence under the pictures of a changed page with a text layer from PDF4QT
    /// (PDFScanPreparationWarning::OwnTextLayer) - the preview shows it with its layer removed, the answer of r1.7
    /// decides what is written
    static QString getLayerPageText();

    /// The size of one picture of a request: \p area (logical pixels of the place of the pictures),
    /// \p devicePixelRatio (1 when it is not finite or not positive), \p pictureCount (1 or 2) - in
    /// device pixels, at least 1 x 1, at most MAXIMUM_PREVIEW_PIXELS pixels
    static QSize getRequestSize(QSize area, qreal devicePixelRatio, int pictureCount);

    /// The renders asked since the creation (tests)
    int getRequestCount() const { return m_requestCount; }

Q_SIGNALS:
    /// getStatusText changed
    void statusTextChanged();

protected:
    virtual void retire() override;
    virtual void resizeEvent(QResizeEvent* event) override;
    virtual void showEvent(QShowEvent* event) override;
    virtual void hideEvent(QHideEvent* event) override;

private:
    void onRevisionChanged();
    void onPageChanged(qint64 pageIndex);
    void onPagesChanged();
    void onPreviewFinished(const PDFScanPreparationPreview& preview);
    void onRequestQueued();

    /// Queues one request (nothing when one is queued)
    void scheduleRequest();

    /// Cancels an awaited render of the session
    void cancelAwaited();

    /// The pictures removed, the state and its text shown
    void showState(State state, const QString& message);

    /// The captions and the sentence from the facts of the current page (one read)
    void updateTexts();

    /// The size of the place of the pictures (logical pixels)
    QSize getPictureArea() const;

    QPointer<PDFScanPreparationSession> m_session;
    QPointer<QWidget> m_pictureRow;
    QPointer<PDFAppPrepareResultPicture> m_pictures[2];
    QPointer<PDFLabel> m_messageLabel;
    QPointer<PDFLabel> m_sentenceLabel;
    PDFInteger m_currentPage = -1;
    State m_state = State::Empty;
    int m_shownPictureCount = 0;
    bool m_isRequestQueued = false;
    int m_requestCount = 0;

    // The awaited render
    bool m_isAwaiting = false;
    PDFInteger m_awaitedPage = -1;
    quint64 m_awaitedRevision = 0;
    quint64 m_awaitedGeneration = 0;
    QSize m_requestedSize;
};

}   // namespace pdf

#endif // PDFAPPPREPARERESULT_H
