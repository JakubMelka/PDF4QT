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

#ifndef PDFAPPOCRLANGUAGESMENU_H
#define PDFAPPOCRLANGUAGESMENU_H

#include "pdfappdocumentpanels_common.h"
#include "pdfappglobal.h"
#include "pdfappocrcontributions.h"
#include "pdfapptoolpanelpopup.h"
#include "pdffluentwidgets.h"
#include "pdfocrlanguages.h"

#include <QModelIndex>
#include <QPointer>
#include <QStandardItemModel>
#include <QStringList>
#include <QToolButton>

#include <vector>

namespace pdf
{

class PDFAppOcrWorkspace;

/// THE LANGUAGES PANEL OF THE TOOLBAR (feature LanguagesMenu; frames convert-ocr-menus-languages,
/// -search, -three, -none): the panel of the button "Czech + English".
///
/// The search field ("Search 168 languages…"); one list (a model of rows, not a widget per
/// language): the caption "CHECKED · IN ORDER OF IMPORTANCE · 2" and the checked languages in their
/// order (✓), "INSTALLED · 6" and the other installed languages, "AVAILABLE TO DOWNLOAD · 160" and
/// the languages that are not installed (a model is never downloaded here: with a language manager of
/// the runtime a click opens it on the model - frame 3, note -, without one the row is disabled); with a search text one caption "MATCHING LANGUAGES · 2 of 168" and the
/// languages whose name or code contains it. A click (or Enter, Space) on a row checks the language
/// at the end of the order or unchecks it; Alt+Up / Alt+Down move the current checked language in
/// the order; Enter in the field checks the first match; Esc clears the search. At most
/// PDFOCRConfiguration::MaximumLanguageCount languages can be checked: the next one is refused with
/// the reason of the configuration in the hint line. The rows come from PDFOCRLanguageList (built by
/// the package of the run) over the model list of the runtime; without it the checked codes alone.
/// "Manage OCR languages…" below the list is the feature LanguageManager (stage O5): shown while the runtime has a
/// language manager, it opens it from the event loop.
///
/// The panel is a child of the button and keeps the text of the button: "Czech + English", "Czech +
/// 2 more", "No language" (getButtonText), the accessible name "Languages: …"; the button is
/// disabled without an engine (frame convert-ocr-no-engine). A choice reacts from the event loop
/// (PDFAppItemViewSignalRelay) and writes through PDFAppOcrSettingsBinder.
///
/// Follows the workspace (changed), the configuration of the session and the models of the runtime
/// (modelsRefreshed): foreign senders, PDFDeferredDeletion::connect. Bounds: the rows are the
/// languages of the catalog (PDFOCRLanguageList is linear in them); a search walks them once.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrLanguagesPanel : public PDFAppToolPanelPopup
{
    Q_OBJECT

private:
    using BaseClass = PDFAppToolPanelPopup;

public:
    static constexpr int PANEL_WIDTH = 340;
    static constexpr int LIST_HEIGHT = 410;     ///< The scroll list of the frame

    /// The role of the model id of a row (empty for a caption)
    static constexpr int MODEL_ID_ROLE = Qt::UserRole + 1;

    /// A row of a language that is not installed while the runtime has a language manager (true): a click opens the
    /// manager on its model (frame 3, note) instead of checking it
    static constexpr int OPENS_MANAGER_ROLE = Qt::UserRole + 2;

    explicit PDFAppOcrLanguagesPanel(PDFAppOcrWorkspace* workspace, QToolButton* button, QWidget* parent);
    virtual ~PDFAppOcrLanguagesPanel() override;

    /// "Czech + English", "Czech + 2 more", "No language" from the names of the checked languages
    static QString getButtonText(const QStringList& names);

    /// The description of a row: "ces · built-in · Fast", "slk · built-in", "afr · not installed · 6 MB"
    /// (the size of a model not installed by PDFAppLocale, when the list knows it)
    static QString getRowDescription(const PDFOCRLanguageEntry& entry, PDFOCRModelProfile profile);

    PDFLineEdit* getSearchField() const { return m_search; }
    PDFListView* getList() const { return m_list; }
    QStandardItemModel* getModel() const { return m_model; }
    PDFLabel* getHintLabel() const { return m_hint; }

    /// Stage O5: "Manage OCR languages…" below the list (frames 2, 3; feature LanguageManager, shown while the runtime
    /// has a language manager); a click closes the panel and opens the manager from the event loop
    PDFTileRow* getManageRow() const { return m_manageRow; }

    /// The model ids of the rows of the list in their order (captions left out)
    QStringList getRowIds() const;

    /// The row of a language (invalid = none)
    QModelIndex findRow(const QString& modelId) const;

    /// Checks or unchecks the language of the row as a click does. \returns the configuration took it
    bool toggleLanguage(const QString& modelId);

    /// Moves a checked language by \p delta places in the order. \returns it moved
    bool moveLanguage(const QString& modelId, int delta);

    /// The text of the button and the rows again (the configuration, the models)
    void refresh();

protected:
    virtual bool eventFilter(QObject* watched, QEvent* event) override;
    virtual void showEvent(QShowEvent* event) override;

private:
    void onRowChosen(const QModelIndex& index);
    void onSearchChanged();
    void onWorkspaceChanged();
    void onConfigurationChanged();
    void onModelsRefreshed();

    /// Stage O5: the rows again from the event loop after modelsRefreshed (a click the relay has queued is handled on
    /// the rows it was made on, as PDFAppOcrPageLanguagesPanel does)
    void onRefreshQueued();
    void onManageClicked();
    void onManageQueued();

    /// The runtime has a language manager and the feature is built
    bool hasLanguageManager() const;

    /// Closes the panel and opens the language manager from the event loop with \p modelIds selected (empty = the
    /// checked languages)
    void openManager(const QStringList& modelIds);

    void rebuildRows();
    void setHint(const QString& text);
    PDFOCRLanguageListData createData() const;
    void addCaption(const QString& text);
    void addRow(const PDFOCRLanguageEntry& entry, PDFOCRModelProfile profile, bool isOrdered);

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<QToolButton> m_button;
    QPointer<PDFLineEdit> m_search;
    QPointer<PDFListView> m_list;
    QPointer<QStandardItemModel> m_model;
    QPointer<PDFLabel> m_hint;
    QPointer<PDFAppItemViewSignalRelay> m_relay;
    QString m_refusal;              ///< The reason of the last refused check (shown until the next change)
    std::vector<QStandardItem*> m_newRows;  ///< The rows being built by rebuildRows (owned until they go to the model)
    QPointer<QWidget> m_manageDivider;      ///< Stage O5: the divider above "Manage OCR languages…"
    QPointer<PDFTileRow> m_manageRow;       ///< Stage O5: "Manage OCR languages…"
    bool m_isRefreshQueued = false;         ///< Stage O5: onRefreshQueued is queued (once)
    bool m_isManageQueued = false;          ///< Stage O5: onManageQueued is queued (once)
    QStringList m_manageModelIds;           ///< The model of a clicked row that is not installed (empty = the checked languages)
};

/// The toolbar contribution of the languages button (stage O2): attaches the panel to the button
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrLanguagesContribution : public PDFAppOcrToolbarContribution
{
public:
    virtual PDFAppOcrFeature getFeature() const override { return PDFAppOcrFeature::LanguagesMenu; }
    virtual void attach(QToolButton* button, PDFDocumentToolGUI* gui, PDFAppOcrWorkspace* workspace) const override;
};

}   // namespace pdf

#endif // PDFAPPOCRLANGUAGESMENU_H
