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

#ifndef PDFAPPOCRRECOGNITIONCARD_H
#define PDFAPPOCRRECOGNITIONCARD_H

#include "pdfappglobal.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrprofilemenu.h"
#include "pdffluentwidgets.h"
#include "pdfocrrunplanner.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QPointer>
#include <QString>
#include <QToolButton>
#include <QWidget>

#include <utility>
#include <vector>

namespace pdf
{

class PDFAppOcrWorkspace;

/// One item of a list of the Settings tab: the value it writes and its row of the panel
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrChoice
{
    /// The kind of a row of the list (C-8): a choice, a caption of a group ("43 PAGES TO WRITE") or a divider of
    /// the frames - the two last have no value, cannot be chosen and are skipped by the arrow keys, by typing and by
    /// setValue (the values of the choices find their rows as before)
    enum class Kind
    {
        Item,
        Caption,
        Divider
    };

    int value = 0;
    QString title;
    QString description;
    QString iconName;
    QString tileText;       ///< A text of the tile instead of the icon ("1" of the engine mode)
    Kind kind = Kind::Item;

    static PDFAppOcrChoice createCaption(const QString& text);
    static PDFAppOcrChoice createDivider();
};

/// A list of the Settings tab (frames convert-ocr-menus-*): a select whose list has the tile rows of
/// the design (PDFTileRowDelegate, MenuItem) with the check mark of the chosen item. The program sets
/// the value without a signal (setValue); the user's choice is valueChosen (emitted last, from the
/// slot of QComboBox::activated). The accessible name is the label of its field.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrChoiceBox : public PDFComboBox
{
    Q_OBJECT

private:
    using BaseClass = PDFComboBox;

public:
    /// \param listWidth Width of the list of the frame (320 most of them)
    explicit PDFAppOcrChoiceBox(const QString& objectName, int listWidth, QWidget* parent);
    virtual ~PDFAppOcrChoiceBox() override;

    /// Replaces the items (no signal); the value stays chosen when an item has it
    void setChoices(const std::vector<PDFAppOcrChoice>& choices);

    /// The value of the current item; \p defaultValue without one
    int getValue(int defaultValue) const;

    /// Chooses the item of the value (no signal). \returns an item has it
    bool setValue(int value);

    /// The index of the item of the value, -1 = none
    int findValue(int value) const;

    /// The number of the choices (captions and dividers left out)
    int getChoiceCount() const;

    /// The row is a caption or a divider (no value)
    bool isDecorationRow(int index) const;

    /// The item of the value is a switch, not a choice ("Show all layouts"): its check mark is
    /// \p isChecked, whatever item is current
    void setToggle(int value, bool isChecked);

Q_SIGNALS:
    void valueChosen(int value);

private:
    void onActivated(int index);
    void updateChecks();

    std::vector<std::pair<int, bool>> m_toggles;
};

/// THE CARD "RECOGNITION" OF THE SETTINGS TAB (feature RecognitionCard; frames convert-ocr,
/// -menus-quality, -menus-layout, -menus-layout-all, -menus-existing-text, -replace-layer,
/// -menus-mixed, -section-advanced, -section-advanced-menus): the block of the section slot
/// Recognition.
///
/// Top to bottom: the title "Recognition"; the card with Profile (PDFAppOcrProfileField, feature
/// ProfileMenu), Models, Page layout (five layouts or all twelve with "Show all layouts"), Pages that
/// already have text, Pages with text and scanned images and the note of the plan ("48 checked
/// pages: 45 to recognize, 3 to skip (…)", only before a run - it needs the plan of the run, a
/// linear computation, made at most once per change of the workspace); "Advanced" collapsed with its
/// hint; expanded: the sections Engine (the engine as text, Engine mode, Review threshold, Parallel
/// workers, Memory for images, Page time limit), Restrictions (Allowed characters, Forbidden
/// characters, Review words not in the dictionary) and User words and patterns.
///
/// Every control writes ONE value through PDFAppOcrSettingsBinder (the configuration, or the
/// decision of the mixed pages) and shows the value of the session again after every change of it
/// (a profile, the load of the settings, a refused value). A value the binder refuses shows its
/// reason in the error line of the card and the control returns to the stored value. A text field
/// is committed when the user leaves it (Enter for one line); the field does not take a value of
/// the session while it has the focus.
///
/// "Recognize only the drawn regions" is offered only with the feature RegionsMenu (stage O4) or
/// when it is the stored value. Without an engine the card is disabled (frame convert-ocr-no-engine).
///
/// Follows the workspace (changed) and the configuration of the session (foreign senders:
/// PDFDeferredDeletion::connect). Signals: none.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRecognitionCard : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    static constexpr int LIST_WIDTH = 320;
    static constexpr int MIXED_LIST_WIDTH = 340;
    static constexpr int ENGINE_MODE_LIST_WIDTH = 300;
    static constexpr int SHOW_ALL_LAYOUTS = -1;     ///< The value of the item "Show all layouts"
    static constexpr int MEMORY_STEP = 128;         ///< MB (the old dialog)
    static constexpr int MINIMUM_MEMORY = 64;       ///< MB, the minimum of PDFOCRConfiguration::validate
    static constexpr int NOTE_PAGES = 6;            ///< Skipped pages named in the note, then "…"

    explicit PDFAppOcrRecognitionCard(PDFAppOcrWorkspace* workspace, QWidget* parent);
    virtual ~PDFAppOcrRecognitionCard() override;

    /// Registers the block of the section slot Recognition (called by PDFAppOcrPanelPart::registerPart)
    static void registerContribution();

    // ------------------------------------------------------------------ the items of the frames

    static std::vector<PDFAppOcrChoice> getModelChoices();
    static std::vector<PDFAppOcrChoice> getLayoutChoices(bool isAll);
    static std::vector<PDFAppOcrChoice> getExistingTextChoices(bool withRegions);
    static std::vector<PDFAppOcrChoice> getMixedPagesChoices();
    static std::vector<PDFAppOcrChoice> getEngineModeChoices();

    /// The basic layouts (the five of frame convert-ocr-menus-layout)
    static bool isBasicLayout(PDFOCRLayout layout);

    /// The note of the card from the plan of the run (frames convert-ocr, -replace-layer)
    static QString getNoteText(const PDFOCRRunPlan& plan, int checkedPages, int replacedLayers, const std::vector<PDFInteger>& replacedPages);

    /// The name of a reason of a skipped page in the note ("visible text")
    static QString getSkipReasonText(PDFOCRRunPagePlan::SkipReason reason);

    // ------------------------------------------------------------------ the controls

    PDFAppOcrProfileField* getProfileField() const { return m_profileField; }
    PDFAppOcrChoiceBox* getModelsBox() const { return m_models; }
    PDFAppOcrChoiceBox* getLayoutBox() const { return m_layout; }
    PDFAppOcrChoiceBox* getExistingTextBox() const { return m_existingText; }
    PDFAppOcrChoiceBox* getMixedPagesBox() const { return m_mixedPages; }
    PDFLabel* getNoteLabel() const { return m_note; }
    PDFLabel* getErrorLabel() const { return m_error; }
    QToolButton* getAdvancedButton() const { return m_advancedButton; }
    QWidget* getAdvancedContent() const { return m_advancedContent; }
    PDFLabel* getEngineLabel() const { return m_engine; }
    PDFAppOcrChoiceBox* getEngineModeBox() const { return m_engineMode; }
    PDFSpinBox* getReviewThresholdBox() const { return m_reviewThreshold; }
    PDFSpinBox* getWorkersBox() const { return m_workers; }
    PDFSpinBox* getMemoryBox() const { return m_memory; }
    PDFSpinBox* getPageTimeLimitBox() const { return m_pageTimeLimit; }
    PDFLineEdit* getAllowedCharactersField() const { return m_allowedCharacters; }
    PDFLineEdit* getForbiddenCharactersField() const { return m_forbiddenCharacters; }
    QCheckBox* getDictionaryCheckBox() const { return m_dictionary; }
    PDFPlainTextEdit* getUserWordsField() const { return m_userWords; }
    PDFPlainTextEdit* getUserPatternsField() const { return m_userPatterns; }

    bool isAllLayoutsShown() const { return m_isAllLayoutsShown; }

    /// Commits what the user has typed and not confirmed yet, as leaving the field would: the spin
    /// boxes of the card and of Advanced (PDFSpinBox::commitEntry), the character fields and the
    /// lists of user words and patterns. Each value goes through the binder as the user's own entry
    /// (a refused one shows its reason). Re-checks this after every write.
    void commitPendingValues();

protected:
    virtual bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void createAdvanced(QWidget* parent);

    void onModelsChosen(int value);
    void onLayoutChosen(int value);
    void onLayoutToggleQueued();
    void onExistingTextChosen(int value);
    void onMixedPagesChosen(int value);
    void onEngineModeChosen(int value);
    void onReviewThresholdEntered(int value);
    void onWorkersEntered(int value);
    void onMemoryEntered(int value);
    void onPageTimeLimitEntered(int value);
    void onAllowedCharactersEdited();
    void onForbiddenCharactersEdited();
    void onDictionaryClicked(bool isChecked);
    void onAdvancedToggled(bool isExpanded);
    void onWorkspaceChanged();
    void onConfigurationChanged();

    /// Writes the configuration through the binder; a refusal shows its reason and the stored value
    void writeConfiguration(const PDFOCRConfiguration& configuration);
    void commitTextList(PDFPlainTextEdit* field);
    void updateFromConfiguration();
    void updateNote();
    void updateLayoutChoices(PDFOCRLayout layout);

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<PDFAppOcrProfileField> m_profileField;
    QPointer<PDFAppOcrChoiceBox> m_models;
    QPointer<PDFAppOcrChoiceBox> m_layout;
    QPointer<PDFAppOcrChoiceBox> m_existingText;
    QPointer<PDFAppOcrChoiceBox> m_mixedPages;
    QPointer<PDFLabel> m_note;
    QPointer<PDFLabel> m_error;
    QPointer<QToolButton> m_advancedButton;
    QPointer<QWidget> m_advancedContent;
    QPointer<PDFLabel> m_engine;
    QPointer<PDFLabel> m_engineHint;
    QPointer<PDFAppOcrChoiceBox> m_engineMode;
    QPointer<PDFSpinBox> m_reviewThreshold;
    QPointer<PDFSpinBox> m_workers;
    QPointer<PDFSpinBox> m_memory;
    QPointer<PDFSpinBox> m_pageTimeLimit;
    QPointer<PDFLineEdit> m_allowedCharacters;
    QPointer<PDFLineEdit> m_forbiddenCharacters;
    QPointer<QCheckBox> m_dictionary;
    QPointer<PDFPlainTextEdit> m_userWords;
    QPointer<PDFPlainTextEdit> m_userPatterns;
    bool m_isAllLayoutsShown = false;
    bool m_isLayoutToggleQueued = false;
};

/// The block of the section slot Recognition: the card above, one per open tool
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRecognitionSection : public PDFAppOcrSectionContribution
{
public:
    static constexpr int ORDER = 100;

    virtual int getOrder() const override { return ORDER; }
    virtual QWidget* createBlock(PDFAppOcrWorkspace* workspace, QWidget* parent) const override;
};

}   // namespace pdf

#endif // PDFAPPOCRRECOGNITIONCARD_H
