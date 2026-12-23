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

#ifndef PDFAPPOCRLANGUAGEMANAGER_H
#define PDFAPPOCRLANGUAGEMANAGER_H

#include "pdfaccenthue.h"
#include "pdfappglobal.h"
#include "pdfapphomedialogs.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfocrmodelview.h"
#include "pdfocrruntime.h"

#include <QAbstractTableModel>
#include <QCoreApplication>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <functional>
#include <vector>

class QProgressBar;
class QPushButton;

namespace pdf
{

class PDFAppDocumentChoiceDialog;
class PDFAppItemViewSignalRelay;
class PDFAppOcrChoiceBox;
class PDFAppOcrLanguageImportDialog;
class PDFAppParagraph;
enum class PDFAppDocumentChoice;

/// THE TEXTS OF THE LANGUAGE MANAGER (frames convert-ocr-languages 118 - 124, navrh.md 2.10): pure functions of a model
/// or of a selection, so the rows test them without a dialog. Every text of a model or of the catalog they put into a
/// sentence is shown as plain text by its widget.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrLanguageTexts
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrLanguageTexts)

public:
    PDFAppOcrLanguageTexts() = delete;

    /// Models named in a sentence of the dialog (the detail line, the questions); the rest is "and N more"
    static constexpr int MAXIMUM_NAMED_MODELS = 6;

    static QString getTitle();
    static QString getSubtitle();
    static QString getSearchPlaceholder();

    /// "Fast", "Standard", "Quality" and their icons zap / models-standard / award
    static QString getProfileText(PDFOCRModelProfile profile);
    static QString getProfileIconName(PDFOCRModelProfile profile);

    /// "Built-in" (drive), "Downloaded" (download), "Not installed" (globe), "Imported · unverified" (import)
    static QString getOriginText(PDFOCRModelOrigin origin);
    static QString getOriginIconName(PDFOCRModelOrigin origin);

    /// The pill of the column State: "Built-in", "Installed", "Available for download", "Update available",
    /// "Downloading", "Verifying", "Error – <reason>", "Incompatible"
    static QString getStateText(const PDFOCRModelInfo& model);
    static QString getStateIconName(PDFOCRModelState state);
    static PDFAccentHue getStateHue(PDFOCRModelState state);

    /// "4.1.0", "4.0.0 → 4.1.0" of an update, "–" of an imported model
    static QString getVersionText(const PDFOCRModelInfo& model);

    /// "1.4 MB" (PDFAppLocale), "–" for an unknown size
    static QString getSizeText(qint64 bytes);

    /// "German (deu)"
    static QString getModelName(const PDFOCRModelInfo& model);

    /// The detail line of the selection: one model (frames 118 default, 123), several (frame 118), none
    static QString getDetailText(const std::vector<PDFOCRModelInfo>& selection);

    /// "Downloading 2 models… 62 %" (frame 118); the percentage only with a known total
    static QString getProgressText(const PDFOCRRuntime::DownloadProgress& progress);

    /// The footnote with the user folder of the models
    static QString getFootnote(const QString& userDirectory);

    /// "Download 15.9 MB" of the question of frame 120
    static QString getDownloadButtonText(qint64 bytes);

    /// A row of the list of frame 120: "French (fra) · Quality" with "update 4.0.0 → 4.1.0 · tessdata_best"
    static QString getDownloadItemDetail(const PDFOCRModelInfo& model, const QString& repository);

    /// The title and the text of the question of frame 124 ("Remove 2 user models?")
    static QString getRemoveTitle(int count);
    static QString getRemoveText(const std::vector<PDFOCRModelInfo>& models);

    /// The reasons of the disabled buttons
    static QString getNoDownloadReason();
    static QString getNoUpdateReason();
    static QString getNoCancelReason();
    static QString getNoRetryReason();
    static QString getNoRemoveReason();
    static QString getNoSelectionReason();
    static QString getTooManyReason();
};

/// The table of the language manager: the rows PDFOCRModelView::filter gave (at most PDFOCRModelView::MAXIMUM_MODELS),
/// columns "Language · Code · Models · Origin · Version · Size · State". setRows replaces the rows (a reset, after
/// PDFOCRRuntime::modelsRefreshed or a change of the filter); updateRows takes the states of the same models and tells
/// only the rows that changed (dataChanged of the row: a progress tick repaints the cells of its row, never rebuilds
/// the table). GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrLanguageTableModel : public QAbstractTableModel
{
    Q_OBJECT

private:
    using BaseClass = QAbstractTableModel;

public:
    enum Column
    {
        LanguageColumn,
        CodeColumn,
        ModelsColumn,
        OriginColumn,
        VersionColumn,
        SizeColumn,
        StateColumn,
        ColumnCount
    };

    enum Role
    {
        ModelIdRole = Qt::UserRole + 1,
        IconNameRole,       ///< The icon of the cell (the tile of Language, the icons of Models and Origin, the pill of State)
        HueRole,            ///< The hue of the pill of State (int of PDFAccentHue)
        ProgressRole,       ///< The progress of a download in percent, -1 = none
        MutedRole           ///< The language is not installed (the tile and the name muted) or hidden
    };

    explicit PDFAppOcrLanguageTableModel(QObject* parent);
    virtual ~PDFAppOcrLanguageTableModel() override;

    virtual int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    virtual int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    virtual QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    virtual QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    /// A click on a column header (the view sorts): the rows by the column (stable - equal values keep the order of the
    /// filter); -1 = the order of the filter. The persistent indexes follow their rows, so the selection and the current
    /// row of the view stay on their models. n log n in the rows (at most PDFOCRModelView::MAXIMUM_MODELS).
    virtual void sort(int column, Qt::SortOrder order = Qt::AscendingOrder) override;

    /// The rows of the filter, sorted as the last sort asked
    void setRows(std::vector<PDFOCRModelInfo> rows);

    /// The states of the models of \p models for the rows (linear: a map of the rows made once). \returns the count of
    /// the rows that changed
    int updateRows(const std::vector<PDFOCRModelInfo>& models);

    const std::vector<PDFOCRModelInfo>& getRows() const { return m_rows; }

    /// The row of a model, -1 = none
    int findRow(const QString& modelId) const;

private:
    /// The rows sorted by m_sortColumn / m_sortOrder (nothing for -1)
    void sortRows();

    std::vector<PDFOCRModelInfo> m_rows;
    int m_sortColumn = -1;
    Qt::SortOrder m_sortOrder = Qt::AscendingOrder;
};

/// The cells of the table that are no plain text: the tile with the name, the code tag, the state pill with the small
/// bar of a download (frame convert-ocr-languages). Paints only through PDFComponentPainter (theme tokens).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrLanguageDelegate : public PDFItemDelegate
{
    Q_OBJECT

private:
    using BaseClass = PDFItemDelegate;

public:
    static constexpr int TILE_EXTENT = 24;
    static constexpr int BAR_WIDTH = 60;
    static constexpr int BAR_HEIGHT = 4;

    explicit PDFAppOcrLanguageDelegate(QObject* parent);
    virtual ~PDFAppOcrLanguageDelegate() override;

    virtual void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
};

/// THE LANGUAGE MANAGER (dialog dialog-languages, w 1040; frames 118 - 124): ONE per window, opened by
/// PDFAppOcrLanguageManagerOpener (the opener of PDFOCRRuntime) without a nested event loop; a second request raises the
/// open one and selects its models.
///
/// It reads the models through PDFOCRRuntime::getModelManager and PDFOCRModelView and changes them only through part (e)
/// of the runtime: Download / Update / Retry after the question of frame 120 (at most
/// PDFOCRRuntime::MAXIMUM_MODELS_PER_REQUEST), Cancel Download, Import from File… (frame 122, then the imported state
/// 123), Remove User Model after the question of frame 124, Hide / Show, Open Folder (the navigator of the window, a
/// local folder only; tests replace it by setFolderOpener). Close while a download runs asks the question of frame 121
/// (Cancel Downloads and Close / Continue Downloading); each answer is honored.
///
/// The table follows the runtime: modelsRefreshed rebuilds the rows from the event loop (the selection stays by the
/// identifiers), modelStatesChanged (coalesced by the runtime) repaints only the rows that changed and reads
/// getDownloadProgress for the progress line. Every button is enabled by PDFOCRModelView::getActions and the gates of the
/// runtime (a recognition that runs, a work that runs, the end of the application); a disabled one has its reason as its
/// tooltip and accessible description. A refused command shows the sentence of the runtime in the error row.
///
/// Ownership: the questions and the import dialog are parented to the window and owned by the dialog
/// (PDFDeferredDeletion::setOwner); the runtime is held by QPointer and connected by PDFDeferredDeletion::connect. The
/// dialog goes with its requester (setRequester): it is retired when the object that asked for it is retired - so with
/// its page, tool or tab - or deleted; the end of the runtime closes it too (its owner, the opener, is a child of the
/// runtime). The retire hook cuts the runtime and asks nothing: the downloads belong to the runtime and go on. Emits
/// nothing of its own. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrLanguageManagerDialog : public PDFAppCardDialog, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = PDFAppCardDialog;

public:
    static constexpr int WIDTH = 1040;
    static constexpr int TABLE_HEIGHT = 440;
    static constexpr int MODELS_LIST_WIDTH = 190;
    static constexpr int STATE_LIST_WIDTH = 260;

    /// The values of the two lists of frame 119 (int of PDFOCRModelViewProfile / PDFOCRModelViewState)
    static std::vector<PDFAppOcrChoice> getModelsChoices();
    static std::vector<PDFAppOcrChoice> getStateChoices();

    explicit PDFAppOcrLanguageManagerDialog(PDFOCRRuntime* runtime, const PDFOCRLanguageManagerRequest& request, QWidget* parent);
    virtual ~PDFAppOcrLanguageManagerDialog() override;

    /// A new request of the opener: the models of \p request are selected (those the table shows)
    void applyRequest(const PDFOCRLanguageManagerRequest& request);

    /// The dialog goes with \p requester from now on, the previous one is forgotten; nullptr = it stays until its answer
    void setRequester(QObject* requester);

    /// The identifiers of the selected rows, in the order of the rows
    QStringList getSelectedIds() const;

    /// Selects the rows of the models (the others are deselected); \returns the count of the selected rows
    int selectModels(const QStringList& modelIds);

    /// The filter of the controls
    PDFOCRModelViewFilter getFilter() const;

    /// The rows again from the list of the runtime now (tests; the dialog does it from the event loop by itself)
    void refresh();

    /// Close: the question of frame 121 while a download runs, else the end of the dialog
    void requestClose();

    /// Escape: as Close
    virtual void reject() override;

    /// The commands of the buttons (a disabled button does nothing): the question or the call of the runtime
    void requestDownload();
    void requestUpdate();
    void requestRetry();
    void requestCancelDownload();
    void requestImport();
    void requestRemove();
    void requestHideShow();
    bool requestOpenFolder();

    /// Opens a folder instead of the navigator of the window (tests; an empty function gives the navigator back)
    using FolderOpener = std::function<bool(const QUrl&)>;
    static void setFolderOpener(FolderOpener opener);

    PDFOCRRuntime* getRuntime() const { return m_runtime.data(); }
    PDFLineEdit* getSearchField() const { return m_search.data(); }
    PDFAppOcrChoiceBox* getModelsBox() const { return m_modelsBox.data(); }
    PDFAppOcrChoiceBox* getStateBox() const { return m_stateBox.data(); }
    PDFTreeView* getView() const { return m_view.data(); }
    PDFAppOcrLanguageTableModel* getModel() const { return m_model.data(); }
    PDFLabel* getDetailLabel() const { return m_detail.data(); }
    PDFLabel* getProgressLabel() const { return m_progressLabel.data(); }
    QProgressBar* getProgressBar() const { return m_progressBar.data(); }
    QWidget* getErrorRow() const { return m_errorRow.data(); }
    QString getErrorText() const;
    PDFLabel* getFootnote() const { return m_footnote.data(); }
    QPushButton* getDownloadButton() const { return m_downloadButton.data(); }
    QPushButton* getUpdateButton() const { return m_updateButton.data(); }
    QPushButton* getCancelDownloadButton() const { return m_cancelButton.data(); }
    QPushButton* getRetryButton() const { return m_retryButton.data(); }
    QPushButton* getImportButton() const { return m_importButton.data(); }
    QPushButton* getRemoveButton() const { return m_removeButton.data(); }
    QPushButton* getHideButton() const { return m_hideButton.data(); }
    QPushButton* getOpenFolderButton() const { return m_openFolderButton.data(); }
    QPushButton* getCloseButton() const { return m_closeButton.data(); }

    /// The open question (frames 120, 121, 124) or the import dialog (122), nullptr = none
    PDFAppDocumentChoiceDialog* getQuestion() const;
    PDFAppOcrLanguageImportDialog* getImportDialog() const;

    /// The models the open question of frame 120 would download
    const QStringList& getPendingDownloadIds() const { return m_pendingDownloadIds; }

protected:
    /// The hook of PDFDeferredDeletion::retire: nothing of the runtime reaches the dialog any more
    virtual void retire() override;

private:
    QWidget* createFilterRow();
    QWidget* createButtonRows();

    /// The rows from the list of the runtime with the filter; the selection stays by the identifiers
    void rebuildRows();
    void queueRebuild();
    void onRebuildQueued();

    /// The enabled states, the reasons, the detail line, the progress line
    void updateState();

    /// The models of the identifiers in the order of the list (a map made once)
    std::vector<PDFOCRModelInfo> getModelsOf(const QStringList& modelIds) const;

    /// The question of frame 120 for the models (the ids the user confirms)
    void askDownload(const QStringList& modelIds);

    /// Shows the error row (empty = hides it)
    void setError(const QString& text);

    /// The runtime still works (not gone, not shut down); \p reason gets why not
    bool isRuntimeUsable(QString* reason) const;

    void onFilterChanged();
    void onModelsChosen(int value);
    void onStateChosen(int value);
    void onSelectionChanged();
    void onModelsRefreshed();
    void onModelStatesChanged();
    void onRecognitionCountChanged();
    void onDownloadFinished(const QString& modelId, bool isSuccess, const QString& message);
    void onImportFinished(const pdf::PDFOCRError& error, const QString& modelId);
    void onRemovalFinished(const pdf::PDFOCRError& error, int removedModels);
    void onDownloadClicked();
    void onUpdateClicked();
    void onRetryClicked();
    void onCancelClicked();
    void onImportClicked();
    void onRemoveClicked();
    void onHideClicked();
    void onOpenFolderClicked();
    void onCloseClicked();
    void onDownloadAnswered(pdf::PDFAppDocumentChoice choice);
    void onCloseAnswered(pdf::PDFAppDocumentChoice choice);
    void onRemoveAnswered(pdf::PDFAppDocumentChoice choice);
    void onImportAnswered(int code);
    void onRequesterGone(QObject* requester);
    void onRequesterDeleted();

    static FolderOpener& getFolderOpener();

    QPointer<PDFOCRRuntime> m_runtime;
    QString m_engineId;
    std::vector<PDFOCRModelInfo> m_models;      ///< The list of the runtime at the last refresh or state change
    QStringList m_pendingSelection;             ///< Selected at the next rebuild (a request, the model of an import)
    QStringList m_pendingDownloadIds;           ///< The models of the open question of frame 120
    QStringList m_pendingRemoveIds;             ///< The models of the open question of frame 124
    bool m_isRebuildQueued = false;
    bool m_isCloseRequested = false;            ///< The dialog ends (done was called): nothing starts any more
    bool m_isRequesterDeleted = false;          ///< The requester was deleted without retire: the retire is on its way
    QMetaObject::Connection m_requesterConnection;  ///< The end of the requester (the requester itself is not kept)

    QPointer<PDFLineEdit> m_search;
    QPointer<PDFAppOcrChoiceBox> m_modelsBox;
    QPointer<PDFAppOcrChoiceBox> m_stateBox;
    QPointer<PDFTreeView> m_view;
    QPointer<PDFAppOcrLanguageTableModel> m_model;
    QPointer<PDFAppItemViewSignalRelay> m_relay;
    QPointer<PDFLabel> m_detail;
    QPointer<QWidget> m_progressRow;
    QPointer<QProgressBar> m_progressBar;
    QPointer<PDFLabel> m_progressLabel;
    QPointer<QWidget> m_errorRow;
    QPointer<PDFAppParagraph> m_errorText;
    QPointer<PDFLabel> m_footnote;
    QPointer<QPushButton> m_downloadButton;
    QPointer<QPushButton> m_updateButton;
    QPointer<QPushButton> m_cancelButton;
    QPointer<QPushButton> m_retryButton;
    QPointer<QPushButton> m_importButton;
    QPointer<QPushButton> m_removeButton;
    QPointer<QPushButton> m_hideButton;
    QPointer<QPushButton> m_openFolderButton;
    QPointer<QPushButton> m_closeButton;
    QPointer<PDFAppDocumentChoiceDialog> m_question;        ///< Parented to the window, owned by the dialog (setOwner)
    QPointer<PDFAppOcrLanguageImportDialog> m_importDialog; ///< Parented to the window, owned by the dialog (setOwner)
};

/// THE OPENER OF THE LANGUAGE MANAGER (PDFOCRLanguageManagerOpener of the runtime, part (d)): a child of the runtime,
/// installed once per runtime (install). A request finds the window of its requester (the active window without one)
/// and raises the dialog of that window, or creates it (parented to the window, owned by the opener) and shows it modal
/// to the window without a nested event loop (PDFAppDialogAnswer::show); the answer of the dialog retires it, and so does
/// the end of its requester (PDFAppOcrLanguageManagerDialog::setRequester; the requester of the last request decides). A
/// retired requester opens nothing. The end of the runtime ends the opener and so its dialogs. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrLanguageManagerOpener : public QObject, public PDFOCRLanguageManagerOpener
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    virtual ~PDFAppOcrLanguageManagerOpener() override;

    /// Installs the opener of the application into the runtime, when the runtime has none. \returns the runtime has an
    /// opener now (false after its shutdown)
    static bool install(PDFOCRRuntime* runtime);

    /// The feature LanguageManager and the contribution that installs the opener for every toolbar of Recognize Text
    /// (the line LANG of PDFAppToolGUIOcr::registerParts)
    static void registerPart();

    virtual bool openLanguageManager(const PDFOCRLanguageManagerRequest& request) override;

    /// The open dialog of the window, nullptr = none
    PDFAppOcrLanguageManagerDialog* getDialog(const QWidget* window) const;

    /// The opener of the runtime (nullptr = none or another one)
    static PDFAppOcrLanguageManagerOpener* get(const PDFOCRRuntime* runtime);

    /// A DOWNLOAD THE USER CANCELED (Cancel Download, Cancel Downloads and Close) ends in the model manager as the error
    /// "Download was canceled." - its rule for its older callers, not changed. The language manager shows such a model as
    /// it was before the download: "Available for download", or "Update available" for an installed one (stage O5,
    /// WIRE). The dialog notes the models before it cancels them; a model is forgotten when its download is asked again
    /// or when it leaves the states of a download and the error by another way. Kept by the opener of the runtime, so a
    /// dialog opened later shows the same. At most PDFOCRModelView::MAXIMUM_MODELS models are noted.
    void noteCanceledDownloads(const QStringList& modelIds);
    void forgetCanceledDownloads(const QStringList& modelIds);

    /// \p models with the canceled downloads shown as before them (linear in the models)
    void showCanceledDownloads(std::vector<PDFOCRModelInfo>* models);

    /// The model is noted as a download the user canceled
    bool isCanceledDownload(const QString& modelId) const { return m_canceledDownloads.contains(modelId); }

private:
    explicit PDFAppOcrLanguageManagerOpener(PDFOCRRuntime* runtime);

    void onDialogAnswered(int code);

    QPointer<PDFOCRRuntime> m_runtime;
    std::vector<QPointer<PDFAppOcrLanguageManagerDialog>> m_dialogs;  ///< One per window (bounded by the windows)
    QSet<QString> m_canceledDownloads;                                ///< The models whose download the user canceled
};

/// The toolbar contribution of the feature LanguagesMenu that installs the opener of the language manager into the
/// runtime of the tool (the toolbar is built before the panels, so the callouts of the missing models see it)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrLanguageManagerContribution : public PDFAppOcrToolbarContribution
{
public:
    virtual PDFAppOcrFeature getFeature() const override { return PDFAppOcrFeature::LanguagesMenu; }
    virtual void attach(QToolButton* button, PDFDocumentToolGUI* gui, PDFAppOcrWorkspace* workspace) const override;
};

}   // namespace pdf

#endif // PDFAPPOCRLANGUAGEMANAGER_H
