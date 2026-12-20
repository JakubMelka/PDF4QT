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

#ifndef PDFAPPOCROUTPUTSECTION_H
#define PDFAPPOCROUTPUTSECTION_H

#include "pdfappglobal.h"
#include "pdfappocrcompressionpreview.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfcomponentbuttons.h"
#include "pdffluentwidgets.h"
#include "pdfocrcompression.h"
#include "pdfocrcompressionpreview.h"

#include <QCheckBox>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QWidget>

#include <vector>

namespace pdf
{

class PDFAppOcrWorkspace;

/// THE SECTION OUTPUT (feature OutputSection; frames convert-ocr-section-output, -menus-output,
/// -compression, -compression-menus, -compression-confirmed): "Apply to PDF" - "Write only reviewed
/// words" (feature OnlyReviewedWords of stage O3) and "Keep review data in the document", each with
/// its hint - and "Compress scanned images" (the tag "Lossy" of its header with a lossy mode): Mode
/// with the four modes (Off, Lossless, Black and white text scans, Custom) and the text of the mode;
/// for every mode but Off the Encoding and "Compress shared images too"; for the black and white text
/// scans the Threshold (list + the value, enabled only for Manual); for Custom "Downsample above" +
/// DPI and "JPEG quality" (drawn in no frame; the bounds of PDFOCRCompressionSettings::validate);
/// the button "Preview…" (disabled with its reason before a page can be written), the row
/// "Confirmed in the preview for N pages" (from PDFOCRApplyPlanner::getConfirmedPageCount: nobody
/// keeps a flag) and the line of the estimate ("Images of 43 pages to write: 59.8 MB → about 9.6 MB
/// (estimated from 4 pages).", PDFOCRCompressionPreview::requestEstimate of the block, sizes by
/// PDFAppLocale).
///
/// Every value is a value of the configuration, its one home, written through
/// PDFAppOcrSettingsBinder; "Write only reviewed words" is the request's. A change of a value of the
/// compression ends the confirmation by the rule of the planner (nothing is done for it here). THE
/// GATE: a lossy mode is written only when the confirmation of the preview covers the write
/// (PDFOCRApplyPlanner::forecast); the callout of the result card and the status are the tool's.
///
/// The estimate is asked when the settings, the pages to write or the revision differ from the last
/// asked ones and nothing runs (a run changes the pages at every page: it is asked after it); ONE work
/// of PDFOCRCompressionPreview, the newest request wins. Choosing a lossy mode opens the preview
/// (from the event loop) when a page can be written.
///
/// The preview (requestPreview, the slot of "Preview…" and of the callout of the tool) is the dialog
/// PDFAppOcrCompressionPreviewDialog owned by this block. Signals: confirmationChanged (the dialog
/// confirmed; emitted last).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrOutputBlock : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    static constexpr int MODE_LIST_WIDTH = 400;
    static constexpr int ENCODING_LIST_WIDTH = 340;
    static constexpr int THRESHOLD_LIST_WIDTH = 300;

    /// The steps of the spins of Custom
    static constexpr int DPI_STEP = 50;
    static constexpr int QUALITY_STEP = 5;

    explicit PDFAppOcrOutputBlock(PDFAppOcrWorkspace* workspace, QWidget* parent);
    virtual ~PDFAppOcrOutputBlock() override;

    static void registerContribution();

    /// The modes of the list (frame convert-ocr-menus-output), in their order
    static std::vector<PDFAppOcrChoice> getModeChoices();
    static std::vector<PDFAppOcrChoice> getEncodingChoices();

    /// The list Threshold (frames convert-ocr-compression-menus, -preview-menus)
    static std::vector<PDFAppOcrChoice> getThresholdChoices();

    /// The text under the mode (frames 33 - 35)
    static QString getModeText(PDFOCRCompressionMode mode);

    /// "1 200 of 3 400 words are written: …" with the option on and words to write, else empty
    /// (R11a-20; the kept forecast of the workspace)
    static QString getOnlyReviewedCountText(const PDFAppOcrWorkspace* workspace, bool isOnlyReviewed);

    /// "Images of 43 pages to write: 59.8 MB → about 9.6 MB (estimated from 4 pages)." of an estimate
    /// over \p pageCount pages to write
    static QString getEstimateText(const PDFOCRCompressionEstimate& estimate, int pageCount);

    /// The texts of the line of the estimate and of the reason of a disabled "Preview…"
    static QString getEstimatingText();
    static QString getPreviewAfterRecognitionText();
    static QString getPreviewWhileApplyingText();

    /// "Confirmed in the preview for 43 pages" (frame 39)
    static QString getConfirmedText(int pageCount);

    /// The texts of the tool (WIRE): the title of the callout of frame 35 "Lossy compression is not
    /// confirmed", the status of frame 35 and the status of frame 39 "Lossy compression confirmed in
    /// the preview for 43 pages"
    static QString getNotConfirmedTitle();
    static QString getNotConfirmedStatusText();
    static QString getConfirmedStatusText(int pageCount);

    /// The reasons of the disabled value fields
    static QString getManualThresholdOnlyText();
    static QString getDownsampleOffText();

    /// The reason "Preview…" is disabled now; empty = it can be opened (a mode other than Off,
    /// a page to write, no write running)
    static QString getPreviewRefusal(const PDFAppOcrWorkspace* workspace);

    /// THE SLOT OF THE PREVIEW ("Preview…" and the callout "Lossy compression is not confirmed"):
    /// opens the dialog of the preview owned by this block, nothing when it is open or refused
    void requestPreview();

    /// The open dialog of the preview (nullptr = none)
    PDFAppOcrCompressionPreviewDialog* getPreviewDialog() const { return m_previewDialog.data(); }

    /// The last transient message of the block (a preview closed by a new revision; tests)
    const QString& getLastMessage() const { return m_lastMessage; }

    /// The estimate of the block (its own work)
    PDFOCRCompressionPreview* getCompressionPreview() const { return m_compressionPreview; }

    QWidget* getOnlyReviewedField() const { return m_onlyReviewedField; }
    QCheckBox* getOnlyReviewedCheckBox() const { return m_onlyReviewed; }
    PDFLabel* getOnlyReviewedCountLabel() const { return m_onlyReviewedCount; }
    QCheckBox* getKeepReviewDataCheckBox() const { return m_keepReviewData; }
    PDFTag* getLossyTag() const { return m_lossyTag; }
    PDFAppOcrChoiceBox* getModeBox() const { return m_mode; }
    PDFLabel* getModeLabel() const { return m_modeText; }
    QWidget* getEncodingField() const { return m_encodingField; }
    PDFAppOcrChoiceBox* getEncodingBox() const { return m_encoding; }
    QWidget* getThresholdField() const { return m_thresholdField; }
    PDFAppOcrChoiceBox* getThresholdBox() const { return m_threshold; }
    PDFSpinBox* getThresholdSpin() const { return m_thresholdValue; }
    QCheckBox* getSharedImagesCheckBox() const { return m_sharedImages; }
    QWidget* getCustomField() const { return m_customField; }
    QCheckBox* getDownsampleCheckBox() const { return m_downsample; }
    PDFSpinBox* getDownsampleSpin() const { return m_downsampleDpi; }
    PDFSpinBox* getJpegQualitySpin() const { return m_jpegQuality; }
    QPushButton* getPreviewButton() const { return m_previewButton; }
    QWidget* getConfirmedRow() const { return m_confirmedRow; }
    PDFLabel* getConfirmedLabel() const { return m_confirmedText; }
    PDFLabel* getEstimateLabel() const { return m_estimateText; }

Q_SIGNALS:
    /// The dialog of the preview stored a confirmation
    void confirmationChanged();

private:
    void onOnlyReviewedClicked(bool isChecked);
    void onKeepReviewDataClicked(bool isChecked);
    void onModeChosen(int value);
    void onEncodingChosen(int value);
    void onThresholdChosen(int value);
    void onThresholdEntered(int value);
    void onSharedImagesClicked(bool isChecked);
    void onDownsampleClicked(bool isChecked);
    void onDownsampleDpiEntered(int value);
    void onJpegQualityEntered(int value);
    void onPreviewClicked();
    void onPreviewAnswered(int code);
    void onPreviewConfirmed();
    void onWorkspaceChanged();
    void onConfigurationChanged();
    void onEstimateReady();
    void onThemeChanged();

    void writeConfiguration(const PDFOCRConfiguration& configuration);
    void writeCompression(const PDFOCRCompressionSettings& compression);
    void updateFromConfiguration();
    void updateEstimate();

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<QWidget> m_onlyReviewedField;
    QPointer<QCheckBox> m_onlyReviewed;
    QPointer<PDFLabel> m_onlyReviewedCount;
    QPointer<QCheckBox> m_keepReviewData;
    QPointer<PDFTag> m_lossyTag;
    QPointer<PDFAppOcrChoiceBox> m_mode;
    QPointer<PDFLabel> m_modeText;
    QPointer<QWidget> m_encodingField;
    QPointer<PDFAppOcrChoiceBox> m_encoding;
    QPointer<QWidget> m_thresholdField;
    QPointer<PDFAppOcrChoiceBox> m_threshold;
    QPointer<PDFSpinBox> m_thresholdValue;
    QPointer<QCheckBox> m_sharedImages;
    QPointer<QWidget> m_customField;
    QPointer<QCheckBox> m_downsample;
    QPointer<PDFSpinBox> m_downsampleDpi;
    QPointer<PDFSpinBox> m_jpegQuality;
    QPointer<QPushButton> m_previewButton;
    QPointer<QWidget> m_confirmedRow;
    QPointer<QLabel> m_confirmedIcon;
    QPointer<PDFLabel> m_confirmedText;
    QPointer<PDFLabel> m_estimateText;
    PDFOCRCompressionPreview* m_compressionPreview = nullptr;  ///< A child: the estimate
    QPointer<PDFAppOcrCompressionPreviewDialog> m_previewDialog;
    QString m_lastMessage;

    /// What the last estimate was asked for (the same is not asked again)
    struct EstimateKey
    {
        quint64 revision = 0;
        PDFOCRCompressionSettings settings;
        std::vector<PDFInteger> pages;

        bool operator==(const EstimateKey&) const = default;
    };
    EstimateKey m_estimateKey;
    bool m_hasEstimateKey = false;
    bool m_isEstimating = false;
    QString m_estimateRefusal;      ///< The reason of a refused request of the estimate
};

/// The block of the section slot Output
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrOutputSection : public PDFAppOcrSectionContribution
{
public:
    static constexpr int ORDER = 100;

    virtual int getOrder() const override { return ORDER; }
    virtual QWidget* createBlock(PDFAppOcrWorkspace* workspace, QWidget* parent) const override;
};

}   // namespace pdf

#endif // PDFAPPOCROUTPUTSECTION_H
