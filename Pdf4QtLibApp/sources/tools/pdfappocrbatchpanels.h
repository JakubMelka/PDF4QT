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

#ifndef PDFAPPOCRBATCHPANELS_H
#define PDFAPPOCRBATCHPANELS_H

#include "pdfappglobal.h"
#include "pdfappocrprofilemenu.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfapptoolpanelparts.h"
#include "pdfapptoolpanelpopup.h"
#include "pdfcomponentbuttons.h"
#include "pdfcomponentpanels.h"
#include "pdffluentwidgets.h"
#include "pdfocrbatchjob.h"
#include "pdfocrlanguages.h"

#include <QCheckBox>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QStringList>
#include <QStyleOptionComboBox>
#include <QWidget>

#include <map>
#include <vector>

namespace pdf
{

class PDFAppToolGUIOcrBatch;

/// A control enabled, or disabled with its reason as its tooltip and accessible description (the rule of the
/// stage: nothing is grayed silently)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrBatchControls
{
public:
    PDFAppOcrBatchControls() = delete;

    static void setEnabledWithReason(QWidget* control, const QString& reason);
};

/// THE LEFT PANEL "OUTPUT" OF BATCH RECOGNIZE TEXT (frame convert-ocr-batch): the header "Output" / "Originals are
/// never overwritten"; Where - "Next to the original file" / "Into the folder", the folder field with "Browse…" (both
/// enabled only for Into the folder), "Suffix" with its reason beside it when PDFOCRBatchSettings::isValidSuffix
/// refuses it or it would make the output the input; What - "Write the PDF with the text layer", "Images" (Do not
/// change the images / Lossless, frame -menus-lists; only for the PDF) with its note, "Exports" Text, hOCR, ALTO, TSV
/// in two columns, "Skip files whose outputs already exist".
///
/// Every change makes one PDFOCRBatchSettings and gives it to the GUI (PDFAppToolGUIOcrBatch::setSettings: stored and
/// planned there). The controls show the settings of the GUI when batchStateChanged comes (foreign sender:
/// PDFDeferredDeletion::connect); while the batch runs they are disabled with the reason. A text field commits as
/// it is typed (the suffix) or when it is left (the folder).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrBatchOutputPanel : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    static constexpr int IMAGES_LIST_WIDTH = 320;

    explicit PDFAppOcrBatchOutputPanel(PDFAppToolGUIOcrBatch* gui, QWidget* parent);
    virtual ~PDFAppOcrBatchOutputPanel() override;

    /// Frame convert-ocr-batch-menus-lists, Images: Off and Lossless (the two modes of a batch)
    static std::vector<PDFAppOcrChoice> getImagesChoices();

    /// Why the suffix cannot be used (the text beside the field); empty = it can
    static QString getSuffixRefusal(const PDFOCRBatchSettings& settings);

    QRadioButton* getNextToOriginalButton() const { return m_nextToOriginal; }
    QRadioButton* getChosenFolderButton() const { return m_chosenFolder; }
    PDFLineEdit* getFolderField() const { return m_folderField; }
    QPushButton* getBrowseButton() const { return m_browseButton; }
    PDFLineEdit* getSuffixField() const { return m_suffixField; }
    PDFLabel* getSuffixError() const { return m_suffixError; }
    QCheckBox* getDocumentBox() const { return m_documentBox; }
    PDFAppOcrChoiceBox* getImagesBox() const { return m_imagesBox; }
    QCheckBox* getExportBox(PDFOCRExportOptions::Format format) const;
    QCheckBox* getSkipExistingBox() const { return m_skipExistingBox; }

private:
    void onStateChanged();
    void onWhereClicked();
    void onFolderEdited();
    void onBrowseClicked();
    void onSuffixEdited(const QString& text);
    void onDocumentClicked(bool isChecked);
    void onImagesChosen(int value);
    void onExportClicked(bool isChecked);
    void onSkipExistingClicked(bool isChecked);

    QCheckBox* createExportBox(PDFOCRExportOptions::Format format, const QString& text, QWidget* parent);

    QPointer<PDFAppToolGUIOcrBatch> m_gui;
    QPointer<QWidget> m_content;
    QPointer<QRadioButton> m_nextToOriginal;
    QPointer<QRadioButton> m_chosenFolder;
    QPointer<PDFLineEdit> m_folderField;
    QPointer<QPushButton> m_browseButton;
    QPointer<PDFLineEdit> m_suffixField;
    QPointer<PDFLabel> m_suffixError;
    QPointer<QCheckBox> m_documentBox;
    QPointer<PDFAppOcrChoiceBox> m_imagesBox;
    std::map<PDFOCRExportOptions::Format, QPointer<QCheckBox>> m_exportBoxes;
    QPointer<QCheckBox> m_skipExistingBox;
};

/// The panel of the box Languages of the batch (not drawn open, navrh.md 3.5): the installed languages and the
/// checked ones as check boxes, the checked first in their order. A check adds the language at the end of the order,
/// an uncheck removes it; more than PDFOCRConfiguration::MaximumLanguageCount are refused with the reason in the hint
/// line. The panel stays open while the boxes are clicked (a check box of a panel keeps it open). Its choice is
/// languagesChosen (emitted last). Bounds: the languages of the model list (PDFOCRLanguageList, linear in them).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrBatchLanguagesPanel : public PDFAppToolPanelPopup
{
    Q_OBJECT

private:
    using BaseClass = PDFAppToolPanelPopup;

public:
    static constexpr int PANEL_WIDTH = 320;

    /// The role of the language identifier of a box (a dynamic property)
    static constexpr const char* LANGUAGE_PROPERTY = "ocrBatchLanguage";

    explicit PDFAppOcrBatchLanguagesPanel(const std::vector<PDFOCRLanguageEntry>& entries, const QStringList& checked, QWidget* parent);
    virtual ~PDFAppOcrBatchLanguagesPanel() override;

    const QStringList& getChecked() const { return m_checked; }
    std::vector<QCheckBox*> getBoxes() const;
    PDFLabel* getHintLabel() const { return m_hint; }

    /// The text of a language: "Czech (ces)", the code without a name
    static QString getLanguageText(const PDFOCRLanguageEntry& entry);

Q_SIGNALS:
    void languagesChosen(const QStringList& languages);

private:
    void onBoxToggled(bool isChecked);

    QStringList m_checked;
    std::vector<QPointer<QCheckBox>> m_boxes;
    QPointer<PDFLabel> m_hint;
};

/// The list Models of the batch (frames convert-ocr-batch 126 / 131): the closed list reads "Fast (built-in)" while its
/// open list keeps the items of frame 128 ("Fast" / "Built-in models · fastest"). Only the text of the closed box differs
/// (QComboBox::initStyleOption); the value, the items and the accessible value are those of PDFAppOcrChoiceBox.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrBatchModelsBox : public PDFAppOcrChoiceBox
{
private:
    using BaseClass = PDFAppOcrChoiceBox;

public:
    explicit PDFAppOcrBatchModelsBox(const QString& objectName, int listWidth, QWidget* parent);

    /// The text of the closed box for the chosen \p value: "Fast (built-in)" for the built-in profile, else the title of
    /// the item (\p title)
    static QString getClosedText(int value, const QString& title);

    /// The text the closed box shows now
    QString getShownText() const;

protected:
    virtual void initStyleOption(QStyleOptionComboBox* option) const override;
};

/// THE RIGHT PANEL OF BATCH RECOGNIZE TEXT (frames convert-ocr-batch, -blocked, -running, -done): at the top the
/// callout of a blocked start (amber, "The batch cannot be started" with the sentence of PDFOCRBatchJob::getBlockText),
/// the progress card of the run ("File 3 of 6: …", the bar, "Page 3 of 5 · recognition 41 % · …") or the callout of
/// the end (green "Finished" / amber "Stopped" with the counts); then Recognition - Languages (a box with the panel
/// above, "Manage…" calls PDFOCRRuntime::openLanguageManager through the GUI), Models, the two lists of pages with the
/// items and second lines of frame -menus-lists, the note "The same choices as in Recognize Text.", "Write results
/// even if pages fail", "Reduce resolution of large pages"; Settings in use (Source, Engine, Resolution, Layout,
/// Preprocessing, User words - of the source of the settings); Batch (Files "6 · 109 pages" from the job, Outputs,
/// Folder).
///
/// A value of Recognition over the source is an optional value of the settings: the control shows the setting when
/// it is stored, else the value of the source; a change stores it. A view of the GUI (batchStateChanged, a foreign
/// sender: PDFDeferredDeletion::connect); the controls are disabled with the reason while the batch runs.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrBatchRecognitionPanel : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    static constexpr int LIST_WIDTH = 320;
    static constexpr int MODELS_LIST_WIDTH = 300;

    explicit PDFAppOcrBatchRecognitionPanel(PDFAppToolGUIOcrBatch* gui, QWidget* parent);
    virtual ~PDFAppOcrBatchRecognitionPanel() override;

    /// Frame convert-ocr-batch-menus-lists: Models, Pages that already have text, Pages with text and scanned images
    static std::vector<PDFAppOcrChoice> getModelChoices();
    static std::vector<PDFAppOcrChoice> getExistingTextChoices();
    static std::vector<PDFAppOcrChoice> getMixedPagesChoices();

    /// "Grayscale", "Grayscale, Deskew"; "None"
    static QString getPreprocessingText(const PDFOCRPreprocessing& preprocessing);

    /// The name of the layout of the list of Recognize Text ("Automatic")
    static QString getLayoutText(PDFOCRLayout layout);

    /// "Tesseract 5.5.2": the name and the version of the engine of the registry; its identifier without one
    static QString getEngineText(const QString& engineId);

    PDFAppToolCallout* getBlockedCallout() const { return m_blockedCallout; }
    PDFAppToolCallout* getFinishedCallout() const { return m_finishedCallout; }
    PDFAppToolCallout* getStoppedCallout() const { return m_stoppedCallout; }
    PDFAppToolProgressCard* getProgressCard() const { return m_progressCard; }
    PDFAppOcrProfileBox* getLanguagesBox() const { return m_languagesBox; }
    PDFTextLink* getManageLink() const { return m_manageLink; }
    PDFAppOcrBatchModelsBox* getModelsBox() const { return m_modelsBox; }
    PDFAppOcrChoiceBox* getExistingTextBox() const { return m_existingTextBox; }
    PDFAppOcrChoiceBox* getMixedPagesBox() const { return m_mixedPagesBox; }
    QCheckBox* getPageErrorsBox() const { return m_pageErrorsBox; }
    QCheckBox* getReducedResolutionBox() const { return m_reducedResolutionBox; }
    PDFKeyValueList* getSettingsFacts() const { return m_settingsFacts; }
    PDFKeyValueList* getBatchFacts() const { return m_batchFacts; }

    /// The open panel of the languages (nullptr = none)
    PDFAppOcrBatchLanguagesPanel* getLanguagesPanel() const;

    /// Opens the panel of the languages under its box
    void openLanguagesPanel();

private:
    void onStateChanged();
    void onLanguagesPopupRequested();
    void onLanguagesChosen(const QStringList& languages);
    void onManageClicked();
    void onModelsChosen(int value);
    void onExistingTextChosen(int value);
    void onMixedPagesChosen(int value);
    void onPageErrorsClicked(bool isChecked);
    void onReducedResolutionClicked(bool isChecked);

    void updateTop();
    void updateRecognition();
    void updateFacts();

    /// The languages of the batch: the setting, else the source
    QStringList getLanguages() const;

    /// The entries of the languages for the configuration with \p languages (the model list of the runtime)
    std::vector<PDFOCRLanguageEntry> getLanguageEntries(const QStringList& languages) const;

    QPointer<PDFAppToolGUIOcrBatch> m_gui;
    QPointer<PDFAppToolCallout> m_blockedCallout;
    QPointer<PDFAppToolCallout> m_finishedCallout;
    QPointer<PDFAppToolCallout> m_stoppedCallout;
    QPointer<PDFAppToolProgressCard> m_progressCard;
    QPointer<QWidget> m_recognitionCard;
    QPointer<PDFAppOcrProfileBox> m_languagesBox;
    QPointer<PDFTextLink> m_manageLink;
    QPointer<PDFAppOcrBatchModelsBox> m_modelsBox;
    QPointer<PDFAppOcrChoiceBox> m_existingTextBox;
    QPointer<PDFAppOcrChoiceBox> m_mixedPagesBox;
    QPointer<QCheckBox> m_pageErrorsBox;
    QPointer<QCheckBox> m_reducedResolutionBox;
    QPointer<PDFKeyValueList> m_settingsFacts;
    QPointer<PDFKeyValueList> m_batchFacts;
    QPointer<PDFAppOcrBatchLanguagesPanel> m_languagesPanel;
    QStringList m_shownLanguages;       ///< The languages the text of the box was made of
    quint64 m_shownModelListGeneration = 0;     ///< The model list the text of the box was made of (R13b-3)
    bool m_isLanguagesTextValid = false;
};

}   // namespace pdf

#endif // PDFAPPOCRBATCHPANELS_H
