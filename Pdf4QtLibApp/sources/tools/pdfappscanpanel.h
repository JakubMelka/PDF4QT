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

#ifndef PDFAPPSCANPANEL_H
#define PDFAPPSCANPANEL_H

#include "pdfappglobal.h"
#include "pdfappscantexts.h"
#include "pdfappscanworkspace.h"
#include "pdffluentwidgets.h"

#include <QPointer>
#include <QWidget>

#include <vector>

class QRadioButton;

namespace pdf
{

class PDFAppOcrChoiceBox;
class PDFAppParagraph;
class PDFAppToolCallout;
class PDFAppToolProgressCard;
class PDFIconBadge;
class PDFKeyValueList;
class PDFTag;
class PDFTextLink;

/// The field Resolution of the right panel: any number can be typed, the arrows go through the resolutions, which the
/// scanner offers (300, 400, 600 - no scanner has 301).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanResolutionBox : public PDFSpinBox
{
    Q_OBJECT

private:
    using BaseClass = PDFSpinBox;

public:
    explicit PDFAppScanResolutionBox(QWidget* parent);

    /// The offered resolutions in ascending order, empty = not known (nothing to step to)
    void setResolutions(const std::vector<int>& resolutions);
    const std::vector<int>& getResolutions() const { return m_resolutions; }

    /// The resolution \p steps places from \p resolution (which need not be offered), within the list
    static int getNeighbor(const std::vector<int>& resolutions, int resolution, int steps);

    virtual void stepBy(int steps) override;

private:
    std::vector<int> m_resolutions;
};

/// THE RIGHT PANEL of Scan to PDF (package S6; the frames convert-scan, -scanning, -not-responding, -own-tab, -locked,
/// -feeder-both-sides, -1200-dpi): the card of the progress and the callout of a silent scanner (only while the tool
/// scans), Destination, Scanner (the recap, Resolution, Sheets of a feeder, Quality, the line of the state, Reload
/// devices), Selected page (-page) and Result.
///
/// It reads PDFAppScanWorkspace and calls setSettings; what the scanner cannot do is adjusted there, so a field always
/// shows the settings again after its entry. The destination belongs to the GUI (setDestination, destinationChosen).
/// The parts are made once and only filled; the panel is made again by the shell after a change of the language.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanPanel : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    /// Most sheets of one scan
    static constexpr int MAXIMUM_SHEET_COUNT = 999;

    explicit PDFAppScanPanel(PDFAppScanWorkspace* workspace, QWidget* parent);
    virtual ~PDFAppScanPanel() override;

    void setDestination(const PDFAppScanDestination& destination);
    const PDFAppScanDestination& getDestination() const { return m_destination; }

    /// A number typed into Resolution or Sheets and not confirmed yet becomes the setting (the scan starts from the
    /// toolbar or by its key, the field keeps the focus then). Slots of the workspace run.
    void commitEntries();

    /// The field Resolution gets the focus (Custom of the menu)
    void focusResolution();

    PDFAppScanResolutionBox* getResolutionBox() const { return m_resolutionBox.data(); }
    PDFSpinBox* getSheetsBox() const { return m_sheetsBox.data(); }
    PDFAppOcrChoiceBox* getQualityBox() const;
    QRadioButton* getNewDocumentRadio() const;
    QRadioButton* getAddRadio() const;
    PDFTextLink* getReloadLink() const;

Q_SIGNALS:
    /// The user has chosen the destination
    void destinationChosen(bool isAddedToDocument);

protected:
    virtual void resizeEvent(QResizeEvent* event) override;

private:
    void createProgress();
    void createDestination();
    void createScanner();
    void createSelectedPage();
    void createResult();

    void updateState();
    void updateProgress();
    void updateDestination();
    void updateSettings();
    void updateSelectedPage();
    void updateResult();

    /// The name of the document in the radio button is elided to the width of the card
    void updateDocumentName();

    void onProgressChanged();
    void onDestinationClicked();
    void onResolutionEntered(int value);
    void onSheetsEntered(int value);
    void onQualityChosen(int value);
    void onReloadClicked();

    /// Gives the settings to the workspace and shows, what came of them. The last call: slots of the workspace run.
    void changeSettings(const PDFAppScanSettings& settings);

    QPointer<PDFAppScanWorkspace> m_workspace;
    PDFAppScanDestination m_destination;

    QPointer<PDFAppToolProgressCard> m_progressCard;
    QPointer<PDFAppToolCallout> m_noAnswerCallout;

    QPointer<QWidget> m_documentCard;           ///< Both destinations (the tab of a document)
    QPointer<QRadioButton> m_newDocumentRadio;
    QPointer<QRadioButton> m_addRadio;
    QPointer<PDFAppParagraph> m_addNote;
    QPointer<QWidget> m_newDocumentCard;        ///< The one destination of the own tab

    QPointer<PDFTextLink> m_reloadLink;
    QPointer<PDFKeyValueList> m_recap;
    QPointer<PDFAppScanResolutionBox> m_resolutionBox;
    QPointer<PDFAppToolCallout> m_hugeCallout;
    QPointer<QWidget> m_sheetsRow;
    QPointer<PDFSpinBox> m_sheetsBox;
    QPointer<PDFAppParagraph> m_sheetsHint;
    QPointer<PDFAppOcrChoiceBox> m_qualityBox;
    QPointer<PDFIconBadge> m_stateIcon;
    QPointer<PDFAppParagraph> m_stateText;

    QPointer<QWidget> m_selectedPageSection;    ///< Of the current page (convert-scan-page), hidden without one
    QPointer<PDFTag> m_selectedPageTag;         ///< "2 of 3"
    QPointer<PDFKeyValueList> m_selectedPage;
    QPointer<PDFKeyValueList> m_result;
};

}   // namespace pdf

#endif // PDFAPPSCANPANEL_H
