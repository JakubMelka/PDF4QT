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

#ifndef PDFAPPEDITCONTENTPANELS_LAYERS_H
#define PDFAPPEDITCONTENTPANELS_LAYERS_H

#include "pdfappglobal.h"
#include "pdfcontentlayers.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocument.h"
#include "pdfoperationcontrol.h"

#include <QFutureWatcher>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QWidget>

#include <atomic>
#include <map>
#include <memory>
#include <set>
#include <vector>

class QModelIndex;
class QPushButton;
class QShowEvent;
class QStandardItem;

namespace pdf
{

class PDFAppEditContentContext;
class PDFAppEditContentLayersModel;
class PDFAppEditContentRegistry;
class PDFAppHeaderText;
class PDFContentEditSession;
class PDFLineEdit;
class PDFMessageBox;
class PDFParagraph;
class PDFTreeView;
struct PDFContentChange;

// Edit Content, stage E4, package P42 (layers). Plan: zadani_gui.md 4.18 (the tab Layers); zadani.md QE.5, 12.2; the
// frames -layers, -layers-new, -layers-assign, -layers-hidden, -objects-context-menu. Core: pdfcontentlayers.h
// (contract 4), pdfcontentcommands_layers.h (contracts 5, 6), pdfoptionalcontentwriter.h (contract 7).
//
// What this file registers:
//  - the service PDFAppEditContentServiceIds::LAYERS (PDFAppEditContentLayersService): the state of the layers of the
//    GUI, which outlives the parts - the selected layer, the request of the model (PDFContentEditSession::requestLayers
//    when the tool opens and after sessionReplaced), the one background job of the counts and the one of the uses
//    (QtConcurrent::run with a PDFOperationControl; each reads only the document of
//    PDFContentEditSession::getDocumentWithReplacedObjects, held by a shared pointer; canceled and not waited for,
//    when the service is retired - a job, which ends later, is dropped with its watcher).
//  - the tab PDFAppEditContentTabEntry::TAB_LAYERS (PDFAppEditContentLayersTab): the tree of
//    PDFContentLayersModel::getOrder (labels, sublayers), then the layers the order does not name, the row of a new
//    layer, "Not in a layer"; the eye of a row is PDFContentEditSession::setLayerHidden (the editor only), the lock is
//    an indicator of /Locked (the frames-against-the-plan item 24); the counts of the edited container (the shown page,
//    the form or the cell of a level entered) come from ONE walk of it for all layers
//    (PDFAppEditContentLayersService::getPageCounts: PDFContentLayers::countLoaded, kept
//    while the version of the container stays; a page above PDFContentLayers::MAXIMUM_DIRECT_COUNT_NODES is counted by
//    PDFContentLayerCounter::countContainer in a background job, never in the GUI thread). The tab builds its rows
//    only while it is shown (a change while it is hidden marks it, the rows are built when it is shown again). The
//    slots of the item view react from the event loop (PDFAppItemViewSignalRelay, queued slots; the context menu too).
//  - the name of a new layer and of a renamed one is edited in its row: Enter or the loss of the focus gives the name
//    (one command), Esc cancels (the field takes Esc and Enter from the shortcuts of the tool by ShortcutOverride), a
//    pending name is given by PDFAppEditContentContext::commitPendingEdits (before Undo, Apply, a switch of the page
//    or of the tool) and by editingAboutToStop (Preview switched on, a run - R24-7); while the field is open, the rows
//    still follow the model (the field is placed again into the new rows with its text, cursor and selection - R24-6),
//    a change, which takes its layer or its session away, cancels it.
//  - the actions LAYER_NEW, LAYER_RENAME, LAYER_DELETE (the dialog by PDFAppDialogAnswer - no nested event loop -;
//    it opens at once, its page count from PDFContentLayerUsage is shown and its buttons enabled when the worker has
//    collected the uses), LAYER_SELECT_ON_PAGE.
//  - the drop of objects onto a row of a layer: the list of the tab accepts the MIME type NODES_MIME_TYPE of
//    pdfappeditcontentview.h from a drag of this tool (the canvas, the tab Objects; a drag of another document is
//    refused); the drop queues AssignLayer of the changeable selection (the dragged objects are the selection) and
//    dropMimeData answers false. While the drag is over a row of a layer, the row is drawn as the drop target and the
//    status text of the frame -layers-assign is set (setPartStatusText with isShownOverTools).
//  - the status text of the layers (PDFAppEditContentLayersService::updateStatusText, one function): the name edited
//    in a row (frame -layers-new), else a selected layer while no object is selected (frames -layers,
//    -layers-hidden); computed again at every change of the model, the page, the visibility, the selection of objects,
//    the session and when the tab is built (a change of the language builds the parts again).
//  - the overlay "layers-marks" of the layer Markers: the objects of the selected layer in the edited container
//    outlined (1.5 px bg/accent, 6 % fill, no handles; frame -layers) while no object is selected, and the label
//    "Hidden layer · <name>" above the first object of each layer hidden in the editor (frame -layers-hidden). The
//    objects are exactly those the status text and the rows count: PDFContentLayerContainerCounts::getObjects of
//    getPageCounts (the ONE walk per version of the container; above the bound the job - nothing is drawn until it
//    delivers); the overlay never walks a container. Its boxes are computed at a change (of the service, of the
//    selection, of the container) and kept while the counts and the layer stay, never per paint.
//
// The dashed outlines of the objects of a layer hidden in the editor come from the items of E1 by themselves
// (PDFContentEditSession::isNodeHidden answers for the content of a hidden layer).

/// The cancellation of a background job of the layers: shared by the service and the job (any thread)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentLayersJobControl : public PDFOperationControl
{
public:
    virtual bool isOperationCanceled() const override { return m_isCanceled.load(); }
    void cancel() { m_isCanceled.store(true); }

private:
    std::atomic_bool m_isCanceled = false;
};

/// The service of the layers (see the head of this file). GUI thread; a child of the context.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentLayersService : public QObject, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppEditContentLayersService(PDFAppEditContentContext* context, QObject* parent);
    virtual ~PDFAppEditContentLayersService() override;

    /// The service of a context (nullptr without it)
    static PDFAppEditContentLayersService* find(const PDFAppEditContentContext* context);

    /// The layers model of the session (nullptr while it is read)
    PDFContentLayersModelPointer getModel() const;

    /// The layer selected in the tab Layers (not valid: none); the card Layer is requested while it is valid
    PDFObjectReference getSelectedLayer() const { return m_selectedLayer; }
    void setSelectedLayer(PDFObjectReference layer);

    /// The objects of a layer on the shown page (not valid: the objects of no layer); 0 while the page is not counted
    PDFInteger getPageCount(PDFObjectReference layer) const;

    /// The objects of every layer in the edited container (the page shown, also while a group of it is entered; the
    /// form or the cell of a level entered), counted by ONE walk (PDFContentLayers::countLoaded) and kept while the
    /// container stays the same object (a new version is counted again). A container above
    /// PDFContentLayers::MAXIMUM_DIRECT_COUNT_NODES is counted by a background job (one at a time): nullptr until it
    /// delivers, changed() is emitted then. nullptr while the container is not loaded. The SAME answer gives the counts
    /// of the rows, the status text and the objects the overlay "layers-marks" outlines
    /// (PDFContentLayerContainerCounts::getObjects; decision 3 and 4 of the last fixes of stage E4).
    PDFContentLayerContainerCountsPointer getPageCounts() const;

    /// The name of a layer is edited in a row of the tab (the status text of the frame -layers-new)
    enum class NameEditing
    {
        None,
        NewLayer,
        Rename
    };

    /// The tab says, that a name is edited in its row (the status text follows; \p layer is the renamed layer)
    void setNameEditing(NameEditing editing, PDFObjectReference layer);

    /// Computes the status text of the layers again (the head of this file) and sets it by setPartStatusText (emits
    /// partStatusTextChanged of the context last, when it changed)
    void updateStatusText();

    /// The objects of a layer in the document: the loaded containers counted by the session, the others by the
    /// background job; \p isFinal false while the job of the current table of replaced objects has not delivered
    PDFInteger getDocumentCount(PDFObjectReference layer, bool* isFinal) const;

    /// A background job of the counts runs
    bool isCounting() const { return m_countsWatcher != nullptr; }

    /// The name, which a new layer gets: "Layer N" with the first free N
    QString getProposedName() const;

    /// Asks the tab for the row of a new layer, the name of the selected layer edited in its row
    void requestNewLayerRow();
    void requestRename();

    /// Delete Layer... of the selected layer: the uses are collected in a worker, then the dialog asks (the number
    /// of the pages, keep or delete the content); DeleteLayer by its answer
    void requestDelete(PDFObjectReference layer);

    /// The dialog of Delete Layer... (nullptr when none is open) - for the tests
    PDFMessageBox* getDeleteDialog() const { return m_deleteDialog.data(); }

    /// Select on Page: the objects of the layer on the shown page become the selection
    void selectOnPage(PDFObjectReference layer);

    /// Starts the job of the counts, when its result is not of the current table of replaced objects (one job at a
    /// time: a running one is canceled and the next starts, when it has ended); nothing for a document without layers
    void startCounts();

    virtual void retire() override;

Q_SIGNALS:
    /// The model, the counts, the visibility in the editor or the selected layer may have changed
    void changed();

    /// requestNewLayerRow / requestRename
    void newLayerRowRequested();
    void renameRequested(const pdf::PDFObjectReference& layer);

private:
    void connectSession();
    void onSessionReplaced();
    void onLayersLoaded();
    void onModelChanged(const pdf::PDFContentChange& change);
    void onLayerVisibilityChanged(const pdf::PDFObjectReference& layer);
    void onPageChanged();
    void onObjectSelectionChanged();
    void onCountsFinished();
    void onPageCountsFinished();
    void onUsageFinished();
    void onDeleteKeepClicked();
    void onDeleteContentClicked();
    void onDeleteAnswered(int code);

    void openDeleteDialog();
    void startPageCounts();

    static PDFContentLayerCountsPointer countJob(PDFDocumentPointer document, std::shared_ptr<PDFAppEditContentLayersJobControl> control);
    static PDFContentLayerContainerCountsPointer pageCountJob(PDFContentContainerPointer container, PDFDocumentPointer document,
                                                              std::shared_ptr<PDFAppEditContentLayersJobControl> control);
    static PDFContentLayerUsagePointer usageJob(PDFDocumentPointer document, quint64 revision, std::shared_ptr<PDFAppEditContentLayersJobControl> control);

    QPointer<PDFAppEditContentContext> m_context;
    QPointer<PDFContentEditSession> m_session;
    PDFObjectReference m_selectedLayer;
    NameEditing m_nameEditing = NameEditing::None;
    PDFObjectReference m_renamedLayer;

    // The counts of the edited container (getPageCounts): the container object they are of (a reloaded session has
    // other objects with the same keys and versions), the job of a container above the bound
    mutable PDFContentLayerContainerCountsPointer m_pageCounts;
    mutable std::weak_ptr<const PDFContentContainer> m_pageCountsContainer;
    std::weak_ptr<const PDFContentContainer> m_pageCountsJobContainer;
    QFutureWatcher<PDFContentLayerContainerCountsPointer>* m_pageCountsWatcher = nullptr;
    std::shared_ptr<PDFAppEditContentLayersJobControl> m_pageCountsControl;
    bool m_isPageCountsRequested = false;

    PDFContentLayerCountsPointer m_counts;
    quint64 m_countsRevision = 0;
    bool m_hasCounts = false;
    bool m_isCountsRestartPending = false;
    QFutureWatcher<PDFContentLayerCountsPointer>* m_countsWatcher = nullptr;
    std::shared_ptr<PDFAppEditContentLayersJobControl> m_countsControl;
    quint64 m_countsJobRevision = 0;

    PDFObjectReference m_deleteLayer;
    QFutureWatcher<PDFContentLayerUsagePointer>* m_usageWatcher = nullptr;
    std::shared_ptr<PDFAppEditContentLayersJobControl> m_usageControl;
    PDFContentLayerUsagePointer m_deleteUsage;
    PDFContentLayerContentMode m_deleteMode = PDFContentLayerContentMode::KeepContent;
    QPointer<PDFMessageBox> m_deleteDialog;
    QPointer<QPushButton> m_deleteKeepButton;
    QPointer<QPushButton> m_deleteContentButton;
};

/// The tab Layers (see the head of this file). A part: it keeps no state, reads the service and the context.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentLayersTab : public QWidget, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    /// Roles of the items of the tree
    enum Role
    {
        LayerRole = Qt::UserRole + 1,   ///< PDFObjectReference of a layer row (not valid: a label, "Not in a layer")
        KindRole,                       ///< int: Kind
        CountTextRole,                  ///< The count of the row ("2 objects", "not on this page")
        IsHiddenRole,                   ///< The layer is hidden in the editor
        IsLockedRole,                   ///< /Locked of the layer
        IsDropTargetRole,               ///< The row is the target of a drag of objects (frame -layers-assign)
        DepthRole                       ///< int: the level of the row in the tree (0: the top level)
    };

    enum Kind
    {
        LayerKind = 1,
        LabelKind,
        NoLayerKind,
        NewLayerKind
    };

    explicit PDFAppEditContentLayersTab(PDFAppEditContentContext* context, QWidget* parent);
    virtual ~PDFAppEditContentLayersTab() override;

    PDFTreeView* getTree() const { return m_tree.data(); }
    PDFAppHeaderText* getSubtitle() const { return m_subtitle.data(); }
    PDFLineEdit* getNameEditor() const { return m_nameEditor.data(); }

    /// The index of the row of a layer (invalid: none)
    QModelIndex findLayer(PDFObjectReference layer) const;

    /// The rows wait to be built, because the tab was hidden at a change (the rows are built when it is shown)
    bool isRowsBuildPending() const { return m_isRowsDirty; }

    /// The drag of objects over the row of a layer (frame -layers-assign): the row of \p layer is drawn as the drop
    /// target and the status text says it (shown over the tools); a reference, which is not valid, ends it. Called by
    /// the filter of the list for a drag of this tool (and by the tests: a drag cannot be run in a test)
    void setDropTarget(PDFObjectReference layer, int objectCount);

    /// The list of the tab Layers of \p context lies under the point of the screen (QApplication::widgetAt; the tab of
    /// another context, a hidden or a retired tab: false). The tool Select turns a move of the selection into a drag of
    /// its objects only while its pointer is there (decision 7 of the last fixes of stage E4).
    static bool isTreeAt(const PDFAppEditContentContext* context, const QPoint& globalPosition);

    virtual void retire() override;

protected:
    virtual void changeEvent(QEvent* event) override;
    virtual void showEvent(QShowEvent* event) override;
    virtual bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void updateRows();
    void updateTexts();
    void appendItems(const std::vector<PDFContentLayerOrderItem>& items, QStandardItem* parent, std::set<PDFObjectReference>* shown, int depth);
    QStandardItem* createLayerItem(const PDFContentLayer& layer, const PDFContentLayerContainerCounts* counts, int depth) const;

    void onChanged();
    void onNewLayerRowRequested();
    void onRenameRequested(const pdf::PDFObjectReference& layer);
    void onSelectionChanged();
    void onActionTriggered(const QModelIndex& index, int action);
    void onToggleHidden();
    void onContextMenuRequested(const QPoint& position);
    void onContextMenuQueued();
    void onNameEditingFinished();
    void onNameFocusLost();
    void onNameEditCanceled();
    void onPendingEditsCommitRequested();
    void onNewLayerClicked();

    /// The name in the row: opened (a new layer: \p layer not valid), given (one command - \p isNow: executed now,
    /// for commitPendingEdits; else queued), canceled
    void openNameEditor(PDFObjectReference layer);
    void finishNameEditor(bool isNow);
    void cancelNameEditor();

    /// The field of the name placed into its row (the row of a new layer is inserted) with \p text; false: the row of
    /// the renamed layer is gone
    bool placeNameEditor(const QString& text, bool hasFocus);

    /// The field of the name taken out of its row (the view deletes it with its row; never deleted here)
    void releaseNameEditor();

    /// The naming ended: the state is forgotten, the service is told (the status text)
    void endNaming();

    /// The drag of objects over the list (frame -layers-assign): the row under the pointer drawn as the drop target,
    /// the status text; a drag of another tool refused
    bool handleDragEvent(QEvent* event);
    bool isDragOfTool(const QObject* source) const;

    QPointer<PDFAppEditContentContext> m_context;
    QPointer<PDFAppEditContentLayersService> m_service;
    QPointer<PDFAppHeaderText> m_title;
    QPointer<PDFAppHeaderText> m_subtitle;
    QPointer<PDFTreeView> m_tree;
    QPointer<PDFAppEditContentLayersModel> m_model;
    QPointer<PDFLineEdit> m_nameEditor;
    QPointer<PDFLineEdit> m_lostFocusEditor;    ///< The field, whose loss of the focus gives the name from the event loop
    QPointer<QWidget> m_emptyText;
    QPointer<QWidget> m_note;
    QPointer<PDFContentEditSession> m_nameSession;  ///< The session, in which the name is edited (a replaced one cancels it)
    PDFObjectReference m_renamedLayer;      ///< The layer, whose name is edited (not valid: a new layer)
    PDFObjectReference m_pendingToggle;     ///< The eye clicked, toggled from the event loop
    PDFObjectReference m_contextMenuLayer;  ///< The row of the context menu, opened from the event loop
    QPoint m_contextMenuPosition;
    PDFObjectReference m_dropTarget;        ///< The layer of the row under a drag
    bool m_isUpdating = false;
    bool m_isNameEditorOpen = false;
    bool m_isRowsDirty = false;
};

/// The entries of this file for the registry: the service of the layers, the tab Layers, its actions
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentLayersPanel
{
public:
    PDFAppEditContentLayersPanel() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTPANELS_LAYERS_H
