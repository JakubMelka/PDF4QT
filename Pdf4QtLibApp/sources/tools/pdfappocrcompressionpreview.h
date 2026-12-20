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

#ifndef PDFAPPOCRCOMPRESSIONPREVIEW_H
#define PDFAPPOCRCOMPRESSIONPREVIEW_H

#include "pdfappglobal.h"
#include "pdfapphomedialogs.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfglobal.h"
#include "pdfocrapplyplan.h"
#include "pdfocrcompression.h"
#include "pdfocrcompressionpreview.h"

#include <QCheckBox>
#include <QImage>
#include <QPointer>
#include <QPushButton>
#include <QString>
#include <QToolButton>
#include <QWidget>

#include <vector>

namespace pdf
{

class PDFAppOcrWorkspace;

/// THE SPLIT COMPARISON OF THE PREVIEW (frame convert-ocr-compression-preview): the original image
/// left of an orange vertical divider with a round knob, the compressed image right of it - the SAME
/// rectangle of the widget for both, so the two halves are the same pixels of the same zoom (a
/// compressed image of another size, downsampled, is scaled to the rectangle of the original). The
/// captions "Original" (top leading corner) and "Compressed" (next to the divider). The images are
/// content: not mirrored for a right-to-left layout.
///
/// Mouse: the left button moves the divider (press and drag), the right or the middle button pans,
/// the wheel zooms by the steps of the list Zoom (zoomStepped). Keyboard (the widget takes the focus
/// by Tab and by a click): Left / Right move the divider by DIVIDER_STEP, Home / End to the edges;
/// Page Up / Page Down are left to the dialog (the page). A message (the reason of an image that is
/// not previewed, "Computing…") is drawn in the middle instead of the images or over them.
///
/// Drawn by QPainter with the colors of the theme (no QPalette); the state of the painter only by
/// PDFPainterStateGuard. GUI thread. Signals: zoomStepped (emitted last).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrCompressionComparison : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    static constexpr double DIVIDER_STEP = 0.05;
    static constexpr int KNOB_RADIUS = 6;

    /// The zoom levels of the list (percent; 0 = Fit)
    static constexpr int ZOOM_FIT = 0;

    explicit PDFAppOcrCompressionComparison(QWidget* parent);
    virtual ~PDFAppOcrCompressionComparison() override;

    /// The images of the comparison; \p reduction > 1: both were reduced by this whole factor
    /// (one pixel of them is \p reduction pixels of the image of the document)
    void setImages(const QImage& before, const QImage& after, int reduction);
    void clearImages();
    bool hasImages() const { return !m_before.isNull(); }

    /// The text in the middle (empty = none); \p isOverImages draws it as a chip over the images
    void setMessage(const QString& message, bool isOverImages);
    const QString& getMessage() const { return m_message; }

    /// The zoom in percent of the pixels of the image of the document, ZOOM_FIT = the image fits
    void setZoom(int zoom);
    int getZoom() const { return m_zoom; }

    /// The levels of the list Zoom without Fit, ascending
    static const std::vector<int>& getZoomLevels();

    /// The divider as a part of the width of the widget (0 - 1)
    double getDividerPosition() const { return m_divider; }
    void setDividerPosition(double position);

    /// The x of the divider in the widget
    double getDividerX() const;

    /// The rectangle of both images in the widget (empty without images)
    QRectF getImageRect() const;

    /// The pan of the images (tests)
    QPointF getPan() const { return m_pan; }

    bool isDraggingDivider() const { return m_dragMode == DragMode::Divider; }
    bool isPanning() const { return m_dragMode == DragMode::Pan; }

Q_SIGNALS:
    /// The wheel asked another level of the zoom (the dialog shows it in its list)
    void zoomStepped(int zoom);

protected:
    virtual void paintEvent(QPaintEvent* event) override;
    virtual void mousePressEvent(QMouseEvent* event) override;
    virtual void mouseMoveEvent(QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QMouseEvent* event) override;
    virtual void wheelEvent(QWheelEvent* event) override;
    virtual void keyPressEvent(QKeyEvent* event) override;
    virtual void focusOutEvent(QFocusEvent* event) override;

private:
    enum class DragMode
    {
        None,
        Divider,
        Pan
    };

    /// The pixels of the widget per pixel of the image of the document
    double getScale() const;

    /// The size of the image of the document (the reduced image times the reduction)
    QSizeF getDocumentImageSize() const;

    void updateAccessibleDescription();
    void clampPan();

    QImage m_before;
    QImage m_after;
    int m_reduction = 1;
    QString m_message;
    bool m_isMessageOverImages = false;
    int m_zoom = ZOOM_FIT;
    double m_divider = 0.5;
    QPointF m_pan;
    DragMode m_dragMode = DragMode::None;
    QPointF m_dragStart;
    QPointF m_panStart;
};

/// PREVIEW OF THE COMPRESSION (frames convert-ocr-compression-preview 37, -preview-menus 38; w 900,
/// blue): the subtitle "Page 3 · image 1 of 1 · 2,480 × 3,508 px, text scan"; the row Page (the
/// pages to write, chevrons, Page Up / Page Down), Image (the images of the page), Zoom (Fit,
/// 50 - 400 %); the comparison (PDFAppOcrCompressionComparison, h 380); the facts line "Kind: text
/// scan · Original: 1.42 MB, JPEG · New: 164 KB, JBIG2 (generic region) · Result: compressed"; the row
/// Threshold (list + value, enabled only for Manual; only for the black and white text scans) and
/// "Exclude this image from the compression"; the hint "Images of the page: … Drag the orange line…";
/// "Cancel" | "Confirm for N Pages" (Primary, check).
///
/// The pages are those of the write of the request of the page (PDFOCRApplyPlanner::getPagesToWrite
/// of PDFAppOcrSettingsBinder::getApplyRequest - the ONE rule). Every preview is a request of its own
/// PDFOCRCompressionPreview (a child): one work off the thread, the newest request wins; while it is
/// computed the comparison says so over the last images and the dialog stays usable. An image above
/// the bound (80 megapixels) shows the reason instead of a picture. The dialog holds at most two
/// images of at most MaximumPreviewPixels pixels each (its comparison; the core object shares them).
///
/// The threshold and "Exclude this image" change the OWN COPY of the settings of the dialog and ask
/// a new preview; the configuration is not touched. "Confirm for N Pages": the settings are stored
/// into the configuration THEN PDFOCRCompressionPreview::confirm(request, the settings of the
/// configuration) - on success the workspace is invalidated (the forecast is asked again), the dialog
/// is accepted and confirmationChanged is emitted last; a refusal shows its reason in the hint.
/// "Cancel" and Esc change nothing (an existing confirmation stays). The button is disabled with its
/// reason for a mode that is not lossy, without a page to write and while the preview of the settings
/// of the dialog is computed; Enter in the threshold value only enters the value. A new revision
/// closes the dialog without a confirmation (getClosedReason, told by its owner).
///
/// Shown without a nested event loop by its owner (PDFAppDialogAnswer::show, the dialog deleted after
/// its answer); its connections to the workspace, the state and the session are made by
/// PDFDeferredDeletion::connect. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrCompressionPreviewDialog : public PDFAppCardDialog
{
    Q_OBJECT

private:
    using BaseClass = PDFAppCardDialog;

public:
    static constexpr int WIDTH = 900;
    static constexpr int COMPARISON_HEIGHT = 380;
    static constexpr int PAGE_LIST_WIDTH = 190;
    static constexpr int IMAGE_LIST_WIDTH = 280;
    static constexpr int ZOOM_LIST_WIDTH = 200;

    explicit PDFAppOcrCompressionPreviewDialog(PDFAppOcrWorkspace* workspace, QWidget* parent);
    virtual ~PDFAppOcrCompressionPreviewDialog() override;

    // ------------------------------------------------------------------ texts

    static QString getTitle();
    static QString getKindText(PDFOCRCompressionImagePreview::Kind kind);
    static QString getEncodingText(const QString& encoding);

    /// "Page 3 · image 1 of 1 · 2,480 × 3,508 px, text scan" (the page alone before an answer)
    static QString getSubtitle(PDFInteger pageIndex, const PDFOCRCompressionImagePreview* preview);

    /// "Kind: text scan · Original: 1.42 MB, JPEG · New: 164 KB, JBIG2 (generic region) · Result: compressed"
    static QString getFactsText(const PDFOCRCompressionImagePreview& preview);

    /// "Images of the page: 1.42 MB → 164 KB. Drag the orange line…" (\p preview nullptr: the help alone)
    static QString getHintText(const PDFOCRCompressionImagePreview* preview);

    static QString getConfirmText(int pageCount);
    static QString getComputingText();

    /// The caption of the list Page (frame 38): "43 PAGES TO WRITE"
    static QString getPagesCaption(int pageCount);

    /// C-1: the start of the hint for \p count images of the page a lossy write keeps as they are (the preview cannot
    /// show them; PDFOCRCompressionPreview::getKeptImagesReason)
    static QString getKeptImagesText(int count);

    /// The reason of the disabled "Confirm for N Pages" while the preview of the settings of the dialog
    /// is computed (or the shown one is of other settings)
    static QString getPreviewComputedText();

    /// The transient message after a new revision closed the dialog
    static QString getClosedByRevisionText();

    /// The zoom list (frame 38)
    static std::vector<PDFAppOcrChoice> getZoomChoices();

    // ------------------------------------------------------------------ state

    /// The pages of the list (the pages to write), ascending
    const std::vector<PDFInteger>& getPages() const { return m_pages; }
    PDFInteger getCurrentPage() const { return m_pageIndex; }
    int getCurrentImage() const { return m_imageIndex; }

    /// The number of the request whose answer the dialog waits for (0 = none)
    quint64 getPendingRequest() const { return m_pendingRequest; }

    /// The answer the dialog shows (outcome NotBuilt / Canceled before one)
    const PDFOCRCompressionImagePreview& getShownPreview() const { return m_shown; }

    /// The settings the dialog previews: its own copy (the configuration of the opening, the threshold
    /// and the exclusions changed in the dialog); written only by "Confirm for N Pages"
    const PDFOCRCompressionSettings& getSettings() const { return m_settings; }

    /// The reason "Confirm for N Pages" is disabled (empty = enabled)
    QString getConfirmRefusal() const;

    /// Why the dialog closed itself (a new revision; empty otherwise) - read by its owner in the answer
    const QString& getClosedReason() const { return m_closedReason; }

    /// Shows the page (one of getPages) with its first image; \returns it is a page of the list
    bool setPage(PDFInteger pageIndex);

    /// The previous (-1) or the next (+1) page of the list, bounded by its ends
    void stepPage(int step);

    PDFOCRCompressionPreview* getPreview() const { return m_preview; }
    QToolButton* getPreviousButton() const { return m_previous; }
    QToolButton* getNextButton() const { return m_next; }
    PDFAppOcrChoiceBox* getPageBox() const { return m_pageBox; }
    PDFAppOcrChoiceBox* getImageBox() const { return m_imageBox; }
    PDFAppOcrChoiceBox* getZoomBox() const { return m_zoomBox; }
    PDFAppOcrCompressionComparison* getComparison() const { return m_comparison; }
    PDFLabel* getFactsLabel() const { return m_facts; }
    QWidget* getThresholdField() const { return m_thresholdField; }
    PDFAppOcrChoiceBox* getThresholdBox() const { return m_threshold; }
    PDFSpinBox* getThresholdSpin() const { return m_thresholdValue; }
    QCheckBox* getExcludeCheckBox() const { return m_exclude; }
    PDFLabel* getHintLabel() const { return m_hint; }
    QPushButton* getConfirmButton() const { return m_confirmButton; }
    QPushButton* getCancelButton() const { return m_cancelButton; }

Q_SIGNALS:
    /// "Confirm for N Pages" stored the confirmation (the dialog is accepted before it)
    void confirmationChanged();

protected:
    virtual void keyPressEvent(QKeyEvent* event) override;

private:
    void onPageChosen(int value);
    void onPreviousClicked();
    void onNextClicked();
    void onImageChosen(int value);
    void onZoomChosen(int value);
    void onZoomStepped(int zoom);
    void onThresholdChosen(int value);
    void onThresholdEntered(int value);
    void onExcludeClicked(bool isChecked);
    void onConfirmClicked();
    void onCancelClicked();
    void onImagePreviewReady(quint64 request);
    void onConfigurationChanged();
    void onWorkspaceChanged();
    void onRevisionChanged();

    /// Asks the preview of the current page and image with the settings of now
    void requestPreview();

    /// Takes the pages to write of now (the list is built again only when they differ)
    void updatePages();

    void updateControls();
    void updateImageList();
    void writeSettings(const PDFOCRCompressionSettings& settings);

    QPointer<PDFAppOcrWorkspace> m_workspace;
    PDFOCRCompressionPreview* m_preview = nullptr;  ///< A child
    PDFOCRApplyRequest m_request;
    PDFOCRCompressionSettings m_settings;           ///< The own copy of the dialog
    PDFOCRCompressionSettings m_requestedSettings;  ///< The settings of the last request
    PDFOCRCompressionSettings m_shownSettings;      ///< The settings of the answer shown
    bool m_isEdited = false;                        ///< The threshold or the exclusions were changed in the dialog
    QString m_closedReason;
    std::vector<PDFInteger> m_pages;
    PDFInteger m_pageIndex = -1;
    int m_imageIndex = 0;
    quint64 m_pendingRequest = 0;
    PDFOCRCompressionImagePreview m_shown;
    QString m_error;                                ///< A refused confirmation, shown in the hint

    QPointer<QToolButton> m_previous;
    QPointer<QToolButton> m_next;
    QPointer<PDFAppOcrChoiceBox> m_pageBox;
    QPointer<PDFAppOcrChoiceBox> m_imageBox;
    QPointer<PDFAppOcrChoiceBox> m_zoomBox;
    QPointer<PDFAppOcrCompressionComparison> m_comparison;
    QPointer<PDFLabel> m_facts;
    QPointer<QWidget> m_thresholdField;
    QPointer<PDFAppOcrChoiceBox> m_threshold;
    QPointer<PDFSpinBox> m_thresholdValue;
    QPointer<QCheckBox> m_exclude;
    QPointer<PDFLabel> m_hint;
    QPointer<QPushButton> m_confirmButton;
    QPointer<QPushButton> m_cancelButton;
};

}   // namespace pdf

#endif // PDFAPPOCRCOMPRESSIONPREVIEW_H
