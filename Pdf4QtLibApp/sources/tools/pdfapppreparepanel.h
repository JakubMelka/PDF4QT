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

#ifndef PDFAPPPREPAREPANEL_H
#define PDFAPPPREPAREPANEL_H

#include "pdfappglobal.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfapptoolpanelparts.h"
#include "pdffluentwidgets.h"
#include "pdfglobal.h"
#include "pdfocrdocumentstate.h"
#include "pdfscanpreparationsession.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QPointer>
#include <QPushButton>
#include <QString>
#include <QWidget>

namespace pdf
{

class PDFAppToolGUIPrepareScans;

/// The texts of the right panel of Prepare Scanned Pages (frames r1.0, r1.1, r1.4; the lists of r1.6)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPreparePanelTexts
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppPreparePanelTexts)

public:
    PDFAppPreparePanelTexts() = delete;

    /// "Detected 1.84°, confidence 0.92 · positive = lines descend to the right; the page is rotated by the opposite
    /// angle." / "Detected 0.10°, below the ignored angle 0.10° – not straightened." / no detection: "Not detected yet."
    static QString getDetectedSkewText(const PDFScanPreparationPageFacts& facts, double deskewMinimum);

    /// "Spine side by side detected at 148 mm (shadow of the spine, confidence 0.88)." / "No spine was detected."
    static QString getSpineText(const PDFScanPreparationPageFacts& facts, PDFScanPreparationPageSettings::SplitMode mode);

    /// "12 pages straightened, 4 split (the document will have 52 pages), 40 cropped. The content is not re-encoded."
    static QString getSummaryText(const PDFScanPreparationForecast& forecast);

    /// The amber callout of r1.0: the title and the text (an empty title = no callout)
    static QString getLayerCalloutTitle(int changedPagesWithTextLayer, bool hasSignatures, int changedPages);
    static QString getLayerCalloutText(int changedPagesWithTextLayer, bool hasSignatures, int changedPages);

    /// r1.1: "Detecting on 48 checked pages" and "Skew, content and spine · page 31 of 48 · Stop keeps the detected values"
    static QString getProgressTitle(const PDFScanPreparationDetectionProgress& progress);
    static QString getProgressStep(const PDFScanPreparationDetectionProgress& progress);

    /// The reasons of the disabled controls (no frame)
    static QString getDetectingReason();
    static QString getNoPageReason();
    static QString getSplitOffReason();
    static QString getMarginReason();
    static QString getOddEvenReason();
    static QString getUseDetectedReason();

    /// R13c-2 (no frame): the Split section of a document that does not allow assembling pages (ISO 32000-2 Table 22,
    /// bit 11) - \p canUnlock: the owner password can allow it (PDFAppDocumentPermissions::canUnlock)
    static QString getSplitPermissionText(bool canUnlock);
};

/// THE RIGHT PANEL OF PREPARE SCANNED PAGES (the zone PDFAppToolGUIPrepareScans::ZONE_PANEL; frames r1.0, r1.1, r1.4):
///  - the progress card of "Detect on checked" (r1.1) at the top while the detection runs; the sections below are
///    disabled then with the reason;
///  - "Straighten": the check box, the angle spin, the detected text with the confidence and the sign rule, "Use
///    detected", "Ignore angles below" (a default of the session);
///  - "Split": the mode, the position, the gutter (millimeters), the order, the text of the detected spine; disabled
///    with the reason while the mode is None; on a document that does not allow assembling pages a line says that a
///    split asks for the owner password at "Prepare Pages" (R13c-2);
///  - "Crop" (its header has the size of the crop): the mode, the margin, "Separate for odd and even pages" (a default
///    of the session, for Same size);
///  - the summary sentence of getForecast, the amber callout of the changed pages with a text layer from PDF4QT and of
///    a signed document.
/// Every value is a setting of the current page (setPageSettings - one undo step per entry; a spin commits on Enter
/// and on leaving) or a default (PDFAppToolGUIPrepareScans::setDefaults). The panel shows what getPageSettings answers
/// after every change, also after a refusal (its reason goes to the status bar), an undo and Copy to checked.
/// Millimeters and degrees by PDFAppLocale. The GUI and the session are connected by PDFDeferredDeletion::connect.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPrepareSettingsPanel : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppPrepareSettingsPanel(PDFAppToolGUIPrepareScans* gui, QWidget* parent);
    virtual ~PDFAppPrepareSettingsPanel() override;

    PDFAppToolProgressCard* getProgressCard() const { return m_progressCard.data(); }
    QWidget* getSections() const { return m_sections.data(); }
    QCheckBox* getDeskewCheck() const { return m_deskew.data(); }
    PDFDoubleSpinBox* getAngleSpin() const { return m_angle.data(); }
    PDFLabel* getDetectedLabel() const { return m_detected.data(); }
    QPushButton* getUseDetectedButton() const { return m_useDetected.data(); }
    PDFDoubleSpinBox* getMinimumSpin() const { return m_minimum.data(); }
    PDFAppOcrChoiceBox* getSplitModeBox() const { return m_splitMode.data(); }
    PDFDoubleSpinBox* getPositionSpin() const { return m_position.data(); }
    PDFDoubleSpinBox* getGutterSpin() const { return m_gutter.data(); }
    PDFAppOcrChoiceBox* getOrderBox() const { return m_order.data(); }
    PDFLabel* getSpineLabel() const { return m_spine.data(); }
    PDFLabel* getSplitPermissionLabel() const { return m_splitPermission.data(); }
    PDFAppToolSectionHeader* getCropHeader() const { return m_cropHeader.data(); }
    PDFAppOcrChoiceBox* getCropModeBox() const { return m_cropMode.data(); }
    PDFLabel* getCropNoteLabel() const { return m_cropNote.data(); }
    PDFDoubleSpinBox* getMarginSpin() const { return m_margin.data(); }
    QCheckBox* getOddEvenCheck() const { return m_oddEven.data(); }
    PDFLabel* getSummaryLabel() const { return m_summary.data(); }
    PDFAppToolCallout* getCallout() const { return m_callout.data(); }

    /// Commits what the user typed and did not confirm yet (the spins)
    void commitPendingValues();

    /// The split position a mode starts with: the detected spine of that mode (at least PROPOSAL_CONFIDENCE), else
    /// the middle of the page
    static double getStartSplitPosition(const PDFScanPreparationPageFacts& facts, PDFScanPreparationPageSettings::SplitMode mode);

private:
    void onDeskewClicked(bool isChecked);
    void onAngleEntered(double value);
    void onUseDetectedClicked();
    void onMinimumEntered(double value);
    void onSplitModeChosen(int value);
    void onPositionEntered(double value);
    void onGutterEntered(double value);
    void onOrderChosen(int value);
    void onCropModeChosen(int value);
    void onMarginEntered(double value);
    void onOddEvenClicked(bool isChecked);
    void onPageChanged(qint64 pageIndex);
    void onStateChanged();

    /// The controls again from the session (the settings and the facts of the current page, the forecast)
    void updateFromSession();

    /// Writes the settings of the current page (one undo step); a refusal shows the session's values and its reason
    void writeSettings(const PDFScanPreparationPageSettings& settings);

    /// Writes a default through the GUI; a refusal shows the session's values and its reason
    void writeDefaults(const PDFScanPreparationDefaults& defaults);

    PDFScanPreparationSession* getSession() const;
    PDFInteger getPage() const;

    QPointer<PDFAppToolGUIPrepareScans> m_gui;
    QPointer<PDFAppToolProgressCard> m_progressCard;
    QPointer<QWidget> m_sections;
    QPointer<QCheckBox> m_deskew;
    QPointer<PDFDoubleSpinBox> m_angle;
    QPointer<PDFLabel> m_detected;
    QPointer<QPushButton> m_useDetected;
    QPointer<PDFDoubleSpinBox> m_minimum;
    QPointer<QWidget> m_splitFields;
    QPointer<PDFAppOcrChoiceBox> m_splitMode;
    QPointer<PDFDoubleSpinBox> m_position;
    QPointer<PDFDoubleSpinBox> m_gutter;
    QPointer<PDFAppOcrChoiceBox> m_order;
    QPointer<PDFLabel> m_spine;
    QPointer<PDFLabel> m_splitPermission;           ///< R13c-2: shown on a document without Assemble
    QPointer<PDFAppToolSectionHeader> m_cropHeader;
    QPointer<PDFAppOcrChoiceBox> m_cropMode;
    QPointer<PDFLabel> m_cropNote;                  ///< R13a-14: why Automatic / Same size crop nothing on this page
    QPointer<PDFDoubleSpinBox> m_margin;
    QPointer<QCheckBox> m_oddEven;
    QPointer<PDFLabel> m_summary;
    QPointer<PDFAppToolCallout> m_callout;
};

}   // namespace pdf

#endif // PDFAPPPREPAREPANEL_H
