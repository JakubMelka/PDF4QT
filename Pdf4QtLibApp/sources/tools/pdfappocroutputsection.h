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
#include "pdfappocrcontributions.h"
#include "pdfappocrrecognitioncard.h"
#include "pdffluentwidgets.h"
#include "pdfocrcompression.h"

#include <QCheckBox>
#include <QPointer>
#include <QWidget>

#include <vector>

namespace pdf
{

class PDFAppOcrWorkspace;

/// THE BLOCK OF O2 OF THE SECTION OUTPUT (feature OutputSection; frames convert-ocr-section-output,
/// -menus-output): "Apply to PDF" - "Write only reviewed words" (feature OnlyReviewedWords of stage
/// O3: nothing can be reviewed before it, so it is hidden and writes nothing; owner 2026-12-17) and
/// "Keep review data in the document", each with its
/// hint - and "Compress scanned images": Mode with the modes PDFOCRHeadlessRun::isCompressionModeAllowed
/// accepts (owner E: Off and Lossless in stage O2), the text of the mode, and for Lossless the
/// Encoding and "Compress shared images too". The lossy modes, the preview and the estimate are
/// blocks of stage O4 (frames 35 - 39).
///
/// The mode, the encoding, "Compress shared images too" and "Keep review data" are values of the
/// configuration, their one home (stored with it; the planner of a write reads them there,
/// PDFOCRApplyPlanner::getWriteCompression); "Write only reviewed words" is the request's
/// (stored as the options of a write). A stored mode that is not offered (a lossy one) is shown as
/// Off: Off is what a write takes then. Signals: none.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrOutputBlock : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    static constexpr int MODE_LIST_WIDTH = 400;
    static constexpr int ENCODING_LIST_WIDTH = 340;

    explicit PDFAppOcrOutputBlock(PDFAppOcrWorkspace* workspace, QWidget* parent);
    virtual ~PDFAppOcrOutputBlock() override;

    static void registerContribution();

    /// The modes of the list: the modes of PDFOCRCompressionMode the one rule allows, in their order
    static std::vector<PDFAppOcrChoice> getModeChoices();
    static std::vector<PDFAppOcrChoice> getEncodingChoices();

    /// The text under the mode (frames 33, 34)
    static QString getModeText(PDFOCRCompressionMode mode);

    /// "1 200 of 3 400 words are written: …" with the option on and words to write, else empty
    /// (R11a-20; the kept forecast of the workspace)
    static QString getOnlyReviewedCountText(const PDFAppOcrWorkspace* workspace, bool isOnlyReviewed);

    QWidget* getOnlyReviewedField() const { return m_onlyReviewedField; }
    QCheckBox* getOnlyReviewedCheckBox() const { return m_onlyReviewed; }
    PDFLabel* getOnlyReviewedCountLabel() const { return m_onlyReviewedCount; }
    QCheckBox* getKeepReviewDataCheckBox() const { return m_keepReviewData; }
    PDFAppOcrChoiceBox* getModeBox() const { return m_mode; }
    PDFLabel* getModeLabel() const { return m_modeText; }
    QWidget* getEncodingField() const { return m_encodingField; }
    PDFAppOcrChoiceBox* getEncodingBox() const { return m_encoding; }
    QCheckBox* getSharedImagesCheckBox() const { return m_sharedImages; }

private:
    void onOnlyReviewedClicked(bool isChecked);
    void onKeepReviewDataClicked(bool isChecked);
    void onModeChosen(int value);
    void onEncodingChosen(int value);
    void onSharedImagesClicked(bool isChecked);
    void onWorkspaceChanged();
    void onConfigurationChanged();

    void writeConfiguration(const PDFOCRConfiguration& configuration);
    void updateFromConfiguration();

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<QWidget> m_onlyReviewedField;
    QPointer<QCheckBox> m_onlyReviewed;
    QPointer<PDFLabel> m_onlyReviewedCount;
    QPointer<QCheckBox> m_keepReviewData;
    QPointer<PDFAppOcrChoiceBox> m_mode;
    QPointer<PDFLabel> m_modeText;
    QPointer<QWidget> m_encodingField;
    QPointer<PDFAppOcrChoiceBox> m_encoding;
    QPointer<QCheckBox> m_sharedImages;
};

/// The block of the section slot Output (O2)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrOutputSection : public PDFAppOcrSectionContribution
{
public:
    static constexpr int ORDER = 100;

    virtual int getOrder() const override { return ORDER; }
    virtual QWidget* createBlock(PDFAppOcrWorkspace* workspace, QWidget* parent) const override;
};

}   // namespace pdf

#endif // PDFAPPOCROUTPUTSECTION_H
