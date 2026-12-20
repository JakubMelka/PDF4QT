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

#ifndef PDFAPPOCRIMAGESECTION_H
#define PDFAPPOCRIMAGESECTION_H

#include "pdfappglobal.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfapptoolpanelparts.h"
#include "pdffluentwidgets.h"
#include "pdfocrrunplanner.h"

#include <QCheckBox>
#include <QPointer>
#include <QSize>
#include <QWidget>

#include <vector>

namespace pdf
{

class PDFAppOcrWorkspace;

/// THE BLOCK OF O2 OF THE SECTION IMAGE (feature ImageSection; frames convert-ocr-section-image,
/// -menus-image, -too-large): the title "Image" and the card with Resolution (200 / 300 / 400 /
/// 600 DPI or Custom with the field "Custom resolution", 150 - 1200 DPI by 50), Rotation,
/// Binarization, the size of the current page at the resolution, "Reduce resolution of large
/// pages" with its hint and the callout of the pages that are too large (from the plan of the run:
/// at most TOO_LARGE_LINES pages named), the check boxes of the preprocessing and blank pages, and
/// the footer note. Perspective (frame 31) and the page exceptions are blocks of stage O4 in the same
/// slot, after this one.
///
/// Each control writes one value through PDFAppOcrSettingsBinder (the configuration; "Reduce
/// resolution of large pages" is PDFOCRRunPolicy::allowReducedResolution) and shows the value of the
/// session after every change of it. Follows the workspace (changed, currentPageChanged) and the
/// configuration (foreign senders: PDFDeferredDeletion::connect). Signals: none.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrImageBlock : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    static constexpr int CUSTOM_RESOLUTION = -1;    ///< The value of "Custom" of the list Resolution
    static constexpr int RESOLUTION_STEP = 50;      ///< The step of the custom resolution (the old dialog)
    static constexpr int LIST_WIDTH = 250;
    static constexpr int BINARIZATION_LIST_WIDTH = 300;
    static constexpr int TOO_LARGE_LINES = 5;       ///< Pages named in the callout, then "…"

    explicit PDFAppOcrImageBlock(PDFAppOcrWorkspace* workspace, QWidget* parent);
    virtual ~PDFAppOcrImageBlock() override;

    static void registerContribution();

    static std::vector<PDFAppOcrChoice> getResolutionChoices();
    static std::vector<PDFAppOcrChoice> getRotationChoices();
    static std::vector<PDFAppOcrChoice> getBinarizationChoices();

    /// The resolutions of the list (200, 300, 400, 600)
    static const std::vector<int>& getListedResolutions();

    /// The footer note of the section (frame 29), the last block of the slot (PDFAppOcrImageFooterSection)
    static QString getFooterText();

    /// "Current page: 2,480 × 3,508 pixels (8.7 megapixels), about 35 MB of memory."
    static QString getPageSizeText(const QSize& pixels, qint64 bytes);

    /// The callout of frame convert-ocr-too-large from the plan: its title ("3 pages are too large
    /// for 600 DPI") and its lines ("Page 12: 450 DPI instead of 600 DPI"); an empty title = no page
    static QString getTooLargeTitle(const PDFOCRRunPlan& plan);
    static QString getTooLargeText(const PDFOCRRunPlan& plan);

    PDFAppOcrChoiceBox* getResolutionBox() const { return m_resolution; }
    QWidget* getCustomResolutionRow() const { return m_customRow; }
    PDFSpinBox* getCustomResolutionBox() const { return m_customResolution; }
    PDFAppOcrChoiceBox* getRotationBox() const { return m_rotation; }
    PDFAppOcrChoiceBox* getBinarizationBox() const { return m_binarization; }
    PDFLabel* getPageSizeLabel() const { return m_pageSize; }
    QCheckBox* getReduceCheckBox() const { return m_reduce; }
    PDFAppToolCallout* getTooLargeCallout() const { return m_tooLarge; }
    QCheckBox* getAutoOrientationCheckBox() const { return m_autoOrientation; }
    QCheckBox* getDeskewCheckBox() const { return m_deskew; }
    QCheckBox* getGrayscaleCheckBox() const { return m_grayscale; }
    QCheckBox* getDenoiseCheckBox() const { return m_denoise; }
    QCheckBox* getInvertCheckBox() const { return m_invert; }
    QCheckBox* getBlankPagesCheckBox() const { return m_blankPages; }

    /// Commits a custom resolution the user has typed and not confirmed yet, as Enter would
    /// (PDFSpinBox::commitEntry; nothing without a typed entry). The write is the last call.
    void commitPendingValues();

private:
    void onResolutionChosen(int value);
    void onCustomResolutionEntered(int value);
    void onRotationChosen(int value);
    void onBinarizationChosen(int value);
    void onReduceClicked(bool isChecked);
    void onPreprocessingClicked();
    void onWorkspaceChanged();
    void onConfigurationChanged();

    QCheckBox* createCheckBox(const QString& objectName, const QString& text, QWidget* parent);
    void writeConfiguration(const PDFOCRConfiguration& configuration);
    void updateFromConfiguration();
    void updatePageFacts();

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<PDFAppOcrChoiceBox> m_resolution;
    QPointer<QWidget> m_customRow;
    QPointer<PDFSpinBox> m_customResolution;
    QPointer<PDFAppOcrChoiceBox> m_rotation;
    QPointer<PDFAppOcrChoiceBox> m_binarization;
    QPointer<PDFLabel> m_pageSize;
    QPointer<QCheckBox> m_reduce;
    QPointer<PDFAppToolCallout> m_tooLarge;
    QPointer<QCheckBox> m_autoOrientation;
    QPointer<QCheckBox> m_deskew;
    QPointer<QCheckBox> m_grayscale;
    QPointer<QCheckBox> m_denoise;
    QPointer<QCheckBox> m_invert;
    QPointer<QCheckBox> m_blankPages;
    bool m_isCustomChosen = false;  ///< "Custom" was chosen with a listed resolution (the field is shown)
};

/// The block of the section slot Image (O2)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrImageSection : public PDFAppOcrSectionContribution
{
public:
    static constexpr int ORDER = 100;

    virtual int getOrder() const override { return ORDER; }
    virtual QWidget* createBlock(PDFAppOcrWorkspace* workspace, QWidget* parent) const override;
};

/// The footer note of the section Image (stage O4, frames 29 / 31): its own block, the last one of the slot - after
/// the block of the perspective (order 200) - "These settings change only the working image…"
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrImageFooterSection : public PDFAppOcrSectionContribution
{
public:
    static constexpr int ORDER = 900;

    virtual int getOrder() const override { return ORDER; }
    virtual QWidget* createBlock(PDFAppOcrWorkspace* workspace, QWidget* parent) const override;
};

}   // namespace pdf

#endif // PDFAPPOCRIMAGESECTION_H
