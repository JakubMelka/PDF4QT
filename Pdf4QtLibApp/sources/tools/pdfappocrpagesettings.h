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

#ifndef PDFAPPOCRPAGESETTINGS_H
#define PDFAPPOCRPAGESETTINGS_H

#include "pdfappglobal.h"
#include "pdfapphomedialogs.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfapptoolpanelpopup.h"
#include "pdffluentwidgets.h"
#include "pdfglobal.h"
#include "pdfocrconfiguration.h"
#include "pdfocrlanguages.h"
#include "pdfocrparts.h"
#include "pdfocrregionedits.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QModelIndex>
#include <QObject>
#include <QPointer>
#include <QPushButton>
#include <QStandardItemModel>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

class QMenu;
class QStandardItem;
class QStandardItemModel;

namespace pdf
{

class PDFAppItemViewSignalRelay;
class PDFAppOcrPageLanguagesPanel;
class PDFAppOcrPageSettingsDialog;
class PDFAppOcrWorkspace;
class PDFAppParagraph;
class PDFOCRDocumentState;
class PDFTileRow;

/// The texts of the page settings (frames convert-ocr-pages-context, -page-exception,
/// -page-exception-menus) and the texts of a page with own settings, which the page list of WIRE shows
/// (the tag and the detail of a row, the status of frame 11).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPageSettingsTexts
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrPageSettingsTexts)

public:
    PDFAppOcrPageSettingsTexts() = delete;

    // ------------------------------------------------------------------ the row menu (frame 11)

    static QString getPageSettingsItemText();           ///< "Page settings…"
    static QString getPageSettingsItemDescription();    ///< "Languages, layout, rotation and blank page"
    static QString getUseCommonItemText();              ///< "Use common settings"
    static QString getUseCommonItemDescription();       ///< "Removes the own settings of this page"

    /// The reason of a disabled "Use common settings": "Page 3 has no own settings." (\p pageIndex from 0)
    static QString getNoOwnSettingsText(PDFInteger pageIndex);

    // ------------------------------------------------------------------ the dialog (frames 12, 13)

    static QString getDialogTitle(PDFInteger pageIndex);    ///< "Page 3 settings" (\p pageIndex from 0)
    static QString getDialogSubtitle();
    static QString getLanguagesLabel();
    static QString getLayoutLabel();
    static QString getRotationLabel();
    static QString getRecognizeIfBlankText();               ///< "Recognize this page even if blank"
    static QString getCancelText();
    static QString getUseCommonButtonText();                ///< "Use Common Settings"
    static QString getSaveButtonText();                     ///< "Save Page Settings"

    /// The first row of a list: "Common settings (Czech + English)"
    static QString getCommonSettingsText(const QString& commonValue);
    static QString getCommonLanguagesDescription();         ///< "The languages checked in the toolbar"
    static QString getCommonLayoutDescription();            ///< "As in Settings › Recognition"

    /// The hint of the languages list when the last checked language of an own list is unchecked
    static QString getLastLanguageText();

    /// What the user sees when the open dialog is closed without a write (a new revision, a start of
    /// work on the page, a removed page): "Page 3 settings were closed without a change: <reason>"
    static QString getClosedText(PDFInteger pageIndex, const QString& reason);

    /// The reason of a close by a new revision: "The document has changed."
    static QString getDocumentChangedText();

    // ------------------------------------------------------------------ the texts of a page with own settings

    /// The title of a layout and of a rotation as the lists of the Settings tab name them
    static QString getLayoutTitle(PDFOCRLayout layout);
    static QString getRotationTitle(int rotation);

    /// The tag of the page row (frame 11, page 10): "German + English · 90°"; empty without an own value
    static QString getTagText(const QStringList& languageNames, const PDFOCRPageSettings& settings);

    /// The detail of the row and of the status: "own settings German + English, rotation 90°"; empty
    /// without an own value
    static QString getDetailText(const QStringList& languageNames, const PDFOCRPageSettings& settings);

    /// The status of frame 11: "Page 10: own settings German + English, rotation 90°" (\p pageIndex from 0)
    static QString getStatusText(PDFInteger pageIndex, const QStringList& languageNames, const PDFOCRPageSettings& settings);

    /// The names of the language codes from the model list of the runtime of the workspace, in their
    /// order; a code the list does not know is its own name. Linear in the languages of the catalog.
    static QStringList getLanguageNames(const PDFAppOcrWorkspace* workspace, const QStringList& codes);
};

/// The items of the page row menu of the page settings (PDFAppOcrMenuPoint::PageRow, order 50, before
/// the items of stage O2; frame 11): "Page settings…" and "Use common settings" of the page of the row
/// (one page: the settings belong to one page). Each is disabled with the reason of
/// PDFOCRRegionEdits::getPageSettingsGuard as its tooltip; "Use common settings" also when the page has
/// no own setting (PDFOCRRegionEdits::isPageExceptionOn), with its reason. An enabled item has the
/// description of the frame as its tooltip. A triggered item queues its work in the part
/// (PDFAppOcrPageSettingsPart).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPageSettingsMenu : public PDFAppOcrMenuContribution
{
public:
    static constexpr int ORDER = 50;

    PDFAppOcrPageSettingsMenu() = default;
    virtual ~PDFAppOcrPageSettingsMenu() override;

    virtual int getOrder() const override { return ORDER; }
    virtual int populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const override;
};

/// THE PAGE SETTINGS OF ONE OPEN TOOL (stage O4, package PAGESET): a child of the workspace, created by
/// get() at the first need and found again by its object name (as the commands of the page rows).
///
///  - THE MENU ITEMS (populateMenu): see PDFAppOcrPageSettingsMenu. A triggered item only takes its page
///    and the window of the menu and queues the work (Qt reads the menu after QAction::triggered).
///  - "USE COMMON SETTINGS" (useCommonSettings): PDFOCRRegionEdits::clearPageSettings - every own value
///    goes, the corners of the perspective stay (the contract). A refusal is shown (getLastMessage, the
///    transient message of the host of the tool).
///  - THE DIALOG "Page N settings" (openDialog; frames 12, 13): one at a time, parented to the window and
///    owned by this part (PDFDeferredDeletion::setOwner), opened by PDFAppDialogAnswer::show (no nested
///    event loop). Its answer: Save Page Settings -> PDFOCRRegionEdits::setPageSettings, Use Common
///    Settings -> clearPageSettings, Cancel -> nothing. The dialog checks the guard and the settings
///    before it answers (a refusal stays in the dialog); the write asks the guard again.
///  - A NEW REVISION closes the open dialog without a write; so does the guard of its page turning to a
///    refusal (a start of work on the page, the writing of the text layer, a stopping recognition, a page
///    that is not in the document any more). The user sees the dialog close and the transient message
///    "Page 3 settings were closed without a change: <reason>" (getLastMessage).
///
/// Page settings are no undo steps (the contract): nothing here speaks of Undo. Nothing walks the pages
/// of the document: every call reads one page. Ownership: the workspace and the state are held by
/// QPointer and connected by PDFDeferredDeletion::connect (outside of the subtree); the destructor
/// touches nothing (the workspace deletes the state before its later children). Emits nothing. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPageSettingsPart : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppOcrPageSettingsPart(PDFAppOcrWorkspace* workspace);
    virtual ~PDFAppOcrPageSettingsPart() override;

    static constexpr const char* OBJECT_NAME = "ocrPageSettingsPart";

    /// The part of the workspace (created as its child at the first call); nullptr without a workspace
    /// or after its end
    static PDFAppOcrPageSettingsPart* get(PDFAppOcrWorkspace* workspace);

    /// THE ONE ENTRY OF THE PACKAGE FOR WIRE (PDFAppToolGUIOcr::registerOcrTools): the items of the page
    /// row menu, the section "Perspective correction" of the segment Image and the tool contribution of
    /// the corners of the perspective (PDFAppOcrPerspectiveCorners::registerContributions)
    static void registerPart();

    /// What an item of the menu does
    enum class Command
    {
        None,
        OpenDialog,
        UseCommon
    };

    /// Adds the two items for the target (PDFAppOcrPageSettingsMenu). \returns the number of the actions
    int populateMenu(QMenu* menu, const PDFAppOcrMenuTarget& target);

    /// The guard of "Page settings…" (PDFOCRRegionEdits::getPageSettingsGuard)
    PDFOCRPartOutcome getDialogGuard(PDFInteger pageIndex) const;

    /// The guard of "Use common settings": the guard of the page, then an own setting of the page
    PDFOCRPartOutcome getUseCommonGuard(PDFInteger pageIndex) const;

    /// Opens the dialog of the page (see the class); Refused with the reason of the guard (shown)
    PDFOCRPartOutcome openDialog(PDFInteger pageIndex, QWidget* dialogParent);

    /// "Use common settings" (see the class); Refused with the reason (shown)
    PDFOCRPartOutcome useCommonSettings(PDFInteger pageIndex);

    /// The open dialog (nullptr = none) and its page (-1 = none)
    PDFAppOcrPageSettingsDialog* getDialog() const;
    PDFInteger getDialogPage() const { return m_dialogPage; }

    /// The text told to the user last (a refusal, the close of the dialog)
    const QString& getLastMessage() const { return m_lastMessage; }

private:
    void onMenuActionTriggered();
    void onCommandQueued();
    void onDialogAnswered(int code);
    void onRevisionChanged();
    void onWorkChanged();

    /// Closes the open dialog without a write and tells why
    void closeDialog(const QString& reason);

    /// Tells the text as the commands of the page tell it (a transient message of the host); the last call
    void showMessage(const QString& text);

    PDFOCRDocumentState* getState() const;

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<PDFOCRDocumentState> m_state;
    QPointer<PDFAppOcrPageSettingsDialog> m_dialog;     ///< Parented to the window, owned by this part
    QPointer<QObject> m_answer;                         ///< The answer of the open dialog (a replaced or closed dialog answers nobody)
    PDFInteger m_dialogPage = -1;
    Command m_pendingCommand = Command::None;
    PDFInteger m_pendingPage = -1;
    QPointer<QWidget> m_pendingParent;                  ///< The window of the menu of the pending item
    bool m_isCommandQueued = false;
    QString m_lastMessage;
};

/// THE OWNER OF A LIST OF OWN LANGUAGES (C-3): the dialog whose select of languages opens the languages panel
/// (PDFAppOcrPageLanguagesBox, PDFAppOcrPageLanguagesPanel) - the dialog of the page settings (frame 12) and the
/// region dialog (frame 28). The panel changes the languages of the OWNER only; the owner writes them by its own
/// answer. A plain interface of a QObject dialog: the box and the panel are its descendants and hold the dialog by
/// QPointer (getLanguagesObject), so they never call a dead owner.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrLanguagesOwner
{
public:
    virtual ~PDFAppOcrLanguagesOwner();

    /// The object of the owner (the dialog)
    virtual QObject* getLanguagesObject() = 0;

    /// The workspace of the tool (the models, the configuration)
    virtual PDFAppOcrWorkspace* getLanguagesWorkspace() const = 0;

    /// The own languages in their order (nullopt = the common ones)
    virtual const std::optional<QStringList>& getOwnLanguages() const = 0;
    virtual void setOwnLanguages(const std::optional<QStringList>& languages) = 0;

    /// The codes of the common languages of now (the toolbar)
    virtual QStringList getCommonLanguageCodes() const = 0;
};

/// THE DIALOG "Page N settings" (frame convert-ocr-page-exception, w 540, badge blue info; the lists of
/// frame -page-exception-menus): the title "Page 3 settings", the subtitle; Languages, Layout and Rotation
/// (label at the leading side, the list at the trailing side), each with the first row "Common settings
/// (…)" shown exactly while the value of PDFOCRPageSettings is not set; the check box "Recognize this
/// page even if blank". Buttons: Cancel and Use Common Settings (Secondary) at the leading side, Save Page
/// Settings (Primary, check) at the trailing side.
///
///  - Languages: a select whose list is PDFAppOcrPageLanguagesPanel (the row "Common settings (…)", the
///    search, the checked languages in their order, the installed ones).
///  - Layout: "Common settings (Automatic)", the five layouts and "Show all layouts" as the list of the
///    Settings tab (frames 15 / 16: the twelve with their numbers when it is on; a layout of the twelve
///    shows them).
///  - Rotation: "Common settings (No rotation)" and the four rotations.
///
/// Save Page Settings asks the guard of the page and PDFOCRRegionEdits::checkPageSettings: a refusal is
/// shown in the error row of the dialog and the dialog stays; else the dialog is accepted and the part
/// writes. Use Common Settings asks the guard and ends the dialog with USE_COMMON_CODE. Cancel rejects.
/// The dialog writes nothing itself. GUI thread; the workspace is held by QPointer.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPageSettingsDialog : public PDFAppCardDialog, public PDFAppOcrLanguagesOwner
{
    Q_OBJECT

private:
    using BaseClass = PDFAppCardDialog;

public:
    static constexpr int WIDTH = 540;
    static constexpr int USE_COMMON_CODE = 2;           ///< The answer of Use Common Settings
    static constexpr int COMMON_VALUE = -100;           ///< The value of "Common settings (…)" of Layout and Rotation
    static constexpr int LAYOUT_LIST_WIDTH = 300;
    static constexpr int ROTATION_LIST_WIDTH = 300;
    static constexpr int FIELD_WIDTH = 220;

    explicit PDFAppOcrPageSettingsDialog(PDFAppOcrWorkspace* workspace, PDFInteger pageIndex, QWidget* parent);
    virtual ~PDFAppOcrPageSettingsDialog() override;

    PDFInteger getPageIndex() const { return m_pageIndex; }
    PDFAppOcrWorkspace* getWorkspace() const;

    /// The settings the dialog shows (what Save Page Settings writes)
    PDFOCRPageSettings getSettings() const;

    /// The own languages (nullopt = the common ones); the languages list sets them
    const std::optional<QStringList>& getLanguages() const { return m_languages; }
    void setLanguages(const std::optional<QStringList>& languages);

    /// The common languages of now (the toolbar)
    QStringList getCommonLanguages() const;

    // PDFAppOcrLanguagesOwner (the languages panel)
    virtual QObject* getLanguagesObject() override { return this; }
    virtual PDFAppOcrWorkspace* getLanguagesWorkspace() const override { return getWorkspace(); }
    virtual const std::optional<QStringList>& getOwnLanguages() const override { return m_languages; }
    virtual void setOwnLanguages(const std::optional<QStringList>& languages) override { setLanguages(languages); }
    virtual QStringList getCommonLanguageCodes() const override { return getCommonLanguages(); }

    PDFAppOcrPageLanguagesPanel* getLanguagesPanel() const;
    PDFComboBox* getLanguagesBox() const { return m_languagesBox.data(); }
    PDFAppOcrChoiceBox* getLayoutBox() const { return m_layoutBox.data(); }
    PDFAppOcrChoiceBox* getRotationBox() const { return m_rotationBox.data(); }
    QCheckBox* getBlankCheckBox() const { return m_blankCheckBox.data(); }
    QPushButton* getSaveButton() const { return m_saveButton.data(); }
    QPushButton* getUseCommonButton() const { return m_useCommonButton.data(); }
    QPushButton* getCancelButton() const { return m_cancelButton.data(); }
    bool isAllLayoutsShown() const { return m_isAllLayoutsShown; }

    /// The text of the error row (empty = hidden)
    QString getErrorText() const;

    /// The items of the lists: "Common settings (<common>)" (COMMON_VALUE) first
    static std::vector<PDFAppOcrChoice> getLayoutChoices(PDFOCRLayout commonLayout, bool isAll);
    static std::vector<PDFAppOcrChoice> getRotationChoices(int commonRotation);

private:
    void onSaveClicked();
    void onUseCommonClicked();
    void onLayoutChosen(int value);
    void onLayoutToggleQueued();

    /// The guard of the page and the check of \p settings (nullptr = the guard only); a refusal is shown
    /// in the error row. \returns the dialog may answer
    bool checkBeforeAnswer(const PDFOCRPageSettings* settings);
    void setError(const QString& error);
    void updateLanguagesText();
    void updateLayoutChoices();

    QPointer<PDFAppOcrWorkspace> m_workspace;
    PDFInteger m_pageIndex = -1;
    std::optional<QStringList> m_languages;
    PDFOCRLayout m_commonLayout = PDFOCRLayout::Automatic;
    int m_commonRotation = 0;
    int m_layoutValue = COMMON_VALUE;                   ///< The value of the list Layout (COMMON_VALUE or a layout)
    bool m_isAllLayoutsShown = false;
    bool m_isLayoutToggleQueued = false;
    QPointer<PDFComboBox> m_languagesBox;
    QPointer<PDFAppOcrChoiceBox> m_layoutBox;
    QPointer<PDFAppOcrChoiceBox> m_rotationBox;
    QPointer<QCheckBox> m_blankCheckBox;
    QPointer<QWidget> m_errorRow;
    QPointer<PDFAppParagraph> m_errorText;
    QPointer<QPushButton> m_saveButton;
    QPointer<QPushButton> m_useCommonButton;
    QPointer<QPushButton> m_cancelButton;
};

/// The select of the languages of a dialog (the owner): one item with the text of the value ("German +
/// English", "Common settings (Czech + English)" - getValueText); its list is the languages panel, a child of
/// the select made at the first showPopup (a popup window, no nested event loop). The page settings dialog and
/// the region dialog (C-3).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPageLanguagesBox : public PDFComboBox
{
    Q_OBJECT

private:
    using BaseClass = PDFComboBox;

public:
    explicit PDFAppOcrPageLanguagesBox(PDFAppOcrLanguagesOwner* owner, QWidget* parent);
    virtual ~PDFAppOcrPageLanguagesBox() override;

    /// The text of the one item
    void setValueText(const QString& text);

    /// The text of the value of \p owner (see the class)
    static QString getValueText(const PDFAppOcrLanguagesOwner* owner);

    /// The panel of the select (nullptr before the first showPopup)
    PDFAppOcrPageLanguagesPanel* getPanel() const;

    virtual void showPopup() override;

private:
    PDFAppOcrLanguagesOwner* getOwner() const;

    PDFAppOcrLanguagesOwner* m_owner = nullptr;     ///< Valid while m_ownerObject lives
    QPointer<QObject> m_ownerObject;
    QPointer<PDFAppOcrPageLanguagesPanel> m_panel;
};

/// THE LANGUAGES LIST OF THE DIALOG (frame convert-ocr-page-exception-menus, w 330): the row "Common
/// settings (Czech + English)" / "The languages checked in the toolbar" (checked while the page has no
/// own list), a divider, the search "Search 168 languages…" and one list (a model of rows): "CHECKED · IN
/// ORDER OF IMPORTANCE" with the own languages in their order, "INSTALLED" and "AVAILABLE TO DOWNLOAD"
/// (disabled: a model is never downloaded here). The rows come from PDFOCRLanguageList over the model
/// list of the runtime, as in the toolbar (the order and the texts of a row:
/// PDFAppOcrLanguagesPanel::getRowDescription, getButtonText).
///
/// It changes the languages of the DIALOG only (written by Save Page Settings): a click (Enter, Space) on
/// a language checks it at the end of the order or unchecks it - with the common settings no language of
/// the list is checked, so the first click starts the own list with that language; Alt+Up / Alt+Down move
/// the current checked language; the row "Common settings" gives the common languages back. An own list
/// keeps one language at least, and
/// PDFOCRRegionEdits::checkPageSettings bounds it: a refusal is the hint line of the panel. A choice
/// reacts from the event loop (PDFAppItemViewSignalRelay). A child of the select (closed with the dialog).
/// The rows follow PDFOCRRuntime::modelsRefreshed (the names of a list that came while the panel was open;
/// PDFDeferredDeletion::connect), rebuilt from the event loop after a choice queued before.
/// Bounds: the rows are the languages of the catalog; a search walks them once.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPageLanguagesPanel : public PDFAppToolPanelPopup
{
    Q_OBJECT

private:
    using BaseClass = PDFAppToolPanelPopup;

public:
    static constexpr int PANEL_WIDTH = 330;
    static constexpr int LIST_HEIGHT = 300;
    static constexpr int MODEL_ID_ROLE = Qt::UserRole + 1;

    explicit PDFAppOcrPageLanguagesPanel(PDFAppOcrLanguagesOwner* owner, QWidget* parent);
    virtual ~PDFAppOcrPageLanguagesPanel() override;

    PDFTileRow* getCommonRow() const { return m_commonRow.data(); }
    PDFLineEdit* getSearchField() const { return m_search.data(); }
    PDFListView* getList() const { return m_list.data(); }
    QStandardItemModel* getModel() const { return m_model.data(); }
    PDFLabel* getHintLabel() const { return m_hint.data(); }

    /// The model ids of the rows in their order (captions left out)
    QStringList getRowIds() const;
    QModelIndex findRow(const QString& modelId) const;

    /// Checks or unchecks the language as a click does. \returns the languages of the dialog changed
    bool toggleLanguage(const QString& modelId);

    /// Moves a checked language by \p delta places. \returns it moved
    bool moveLanguage(const QString& modelId, int delta);

    /// The row "Common settings": the page has no own languages
    void chooseCommon();

    /// The rows again (the languages of the dialog, the models)
    void refresh();

protected:
    virtual bool eventFilter(QObject* watched, QEvent* event) override;
    virtual void showEvent(QShowEvent* event) override;

private:
    void onRowChosen(const QModelIndex& index);
    void onSearchChanged();
    void onCommonClicked();

    /// C-14: the model list of the runtime changed (the names came): the rows again, from the event loop
    void onModelsRefreshed();
    void onRefreshQueued();

    void rebuildRows();
    void setHint(const QString& text);
    void addCaption(const QString& text);
    void addRow(const PDFOCRLanguageEntry& entry, PDFOCRModelProfile profile, bool isChecked);

    /// The languages of the list: the checked ones in their order first, then the others (see the class)
    std::vector<PDFOCRLanguageEntry> createEntries(PDFOCRModelProfile* profile) const;

    /// The owner while it lives (nullptr after)
    PDFAppOcrLanguagesOwner* getOwner() const;

    PDFAppOcrLanguagesOwner* m_owner = nullptr;     ///< Valid while m_ownerObject lives
    QPointer<QObject> m_ownerObject;
    QPointer<PDFTileRow> m_commonRow;
    QPointer<PDFLineEdit> m_search;
    QPointer<PDFListView> m_list;
    QPointer<QStandardItemModel> m_model;
    QPointer<PDFLabel> m_hint;
    QPointer<PDFAppItemViewSignalRelay> m_relay;
    QString m_refusal;                          ///< The hint of the last refused change (until the next change)
    bool m_isRefreshQueued = false;             ///< onRefreshQueued is queued (once)
    std::vector<QStandardItem*> m_newRows;      ///< The rows being built by rebuildRows (owned until they go to the model)
};

}   // namespace pdf

#endif // PDFAPPOCRPAGESETTINGS_H
