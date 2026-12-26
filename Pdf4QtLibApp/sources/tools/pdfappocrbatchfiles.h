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

#ifndef PDFAPPOCRBATCHFILES_H
#define PDFAPPOCRBATCHFILES_H

#include "pdfappglobal.h"
#include "pdffluentwidgets.h"
#include "pdfocrbatchjob.h"

#include <QAbstractTableModel>
#include <QPointer>
#include <QPushButton>
#include <QStringList>
#include <QWidget>

class QMimeData;

namespace pdf
{

class PDFAppItemViewSignalRelay;
class PDFAppToolGUIOcrBatch;

/// THE TABLE OF THE FILES OF A BATCH (frames convert-ocr-batch, -running, -done): the columns File, Status, Pages,
/// Recognized, Failed, Words, To review, Time [s], Message over the records of the job. A view of the job: no copy of
/// the list. filesChanged resets the model (the count of the rows is read once), fileChanged(index) repaints that one
/// row - the list is never walked; a cell reads the record of its row when the view paints it (only the rows shown;
/// the record of the last row read is kept until a change). Numbers right-aligned by PDFAppLocale, "–" for none. A
/// name or a message is plain text; the File column elides in the middle, its tooltip is the whole path.
///
/// Bounds: at most PDFOCRBatchJob::MAXIMUM_FILES rows. Ownership: a child of the GUI of the tab; the job is held by
/// QPointer (a child of the same GUI, connected plainly).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrBatchFileModel : public QAbstractTableModel
{
    Q_OBJECT

private:
    using BaseClass = QAbstractTableModel;

public:
    enum Column
    {
        FileColumn,
        StatusColumn,
        PagesColumn,
        RecognizedColumn,
        FailedColumn,
        WordsColumn,
        ReviewColumn,
        TimeColumn,
        MessageColumn,
        ColumnCount
    };

    explicit PDFAppOcrBatchFileModel(PDFOCRBatchJob* job, QObject* parent);
    virtual ~PDFAppOcrBatchFileModel() override;

    virtual int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    virtual int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    virtual QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    virtual QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    /// The header of a column ("File", "Time [s]")
    static QString getHeaderText(int column);

    /// The alignment of a column: the numbers at the trailing edge
    static Qt::Alignment getAlignment(int column);

    /// The text of a cell of a record (frames 126, 131, 133)
    static QString getCellText(const PDFOCRBatchFileRecord& record, int column);

    /// What a screen reader hears instead of the dash of a cell: "not known yet" only for a file that waits or is in
    /// work, for a finished one that the value is not known or that there is none (R14b-3)
    static QString getMissingValueText(const PDFOCRBatchFileRecord& record, int column);

    /// The texts of the header again (a change of the language)
    void retranslate();

private:
    void onFilesChanged();
    void onFileChanged(int index);

    /// The record of a row (the last one read is kept)
    const PDFOCRBatchFileRecord& getRecord(int row) const;

    QPointer<PDFOCRBatchJob> m_job;
    int m_rowCount = 0;
    mutable int m_cachedRow = -1;
    mutable PDFOCRBatchFileRecord m_cachedRecord;
};

/// THE CANVAS OF BATCH RECOGNIZE TEXT: the table of the files with its hint ("Double-click a row to open its result.
/// Files and folders can be dropped onto the table.") or, with an empty list, the dashed drop zone of frame
/// convert-ocr-batch-empty with "Add Files…" (Primary) and "Add Folder…" (Secondary). Files and folders dropped onto
/// it are given to the GUI (PDFAppToolGUIOcrBatch::addDropped: the files are added, a folder is scanned). The slots of
/// the table react from the event loop (PDFAppItemViewSignalRelay): an activated row (a double click, Enter) opens
/// its result, the current row tells the toolbar (remove). The table has an accessible name.
///
/// A view: it reads the GUI when batchStateChanged comes (a foreign sender: PDFDeferredDeletion::connect) and calls
/// its commands as the last thing of a slot.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrBatchFilesView : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    static constexpr int MARGIN = 20;           ///< The table and the drop zone from the edges of the canvas
    static constexpr int FILE_COLUMN_WIDTH = 170;
    static constexpr int STATUS_COLUMN_WIDTH = 130;
    static constexpr int NUMBER_COLUMN_WIDTH = 70;
    static constexpr int DROP_ZONE_WIDTH = 540;
    static constexpr int DROP_ZONE_RADIUS = 16;

    explicit PDFAppOcrBatchFilesView(PDFAppToolGUIOcrBatch* gui, QWidget* parent);
    virtual ~PDFAppOcrBatchFilesView() override;

    PDFTreeView* getTable() const { return m_table.data(); }
    QWidget* getTableArea() const { return m_tableArea.data(); }
    QWidget* getDropZone() const { return m_dropZone.data(); }
    PDFLabel* getHintLabel() const { return m_hint.data(); }
    QPushButton* getAddFilesButton() const { return m_addFilesButton.data(); }
    QPushButton* getAddFolderButton() const { return m_addFolderButton.data(); }

    /// The current row of the table (-1 = none)
    int getCurrentRow() const;

    /// Makes \p row the current and selected row (tests, the keyboard)
    void setCurrentRow(int row);

    /// The focus after a removal (stage O7): the table with \p row (the last one, when it is gone) as its current row,
    /// "Add Files…" of the drop zone when the list is empty
    void focusRow(int row);

    /// The local files and folders of a drop: folders by the file system, the rest as names (the job takes only the
    /// names that end with ".pdf"); an address of another computer is a name (never asked on the disk). At most
    /// PDFAppFileDrop::MAXIMUM_ITEMS items are looked at.
    static void getDroppedItems(const QMimeData* mimeData, QStringList* files, QStringList* folders);

protected:
    virtual void dragEnterEvent(QDragEnterEvent* event) override;
    virtual void dragMoveEvent(QDragMoveEvent* event) override;
    virtual void dropEvent(QDropEvent* event) override;

private:
    void onStateChanged();
    void onAddFilesClicked();
    void onAddFolderClicked();
    void onRowActivated(const QModelIndex& index);
    void onCurrentChanged();

    /// A drop is taken now (local files over an editable batch)
    bool isDropAccepted(const QMimeData* mimeData) const;

    QPointer<PDFAppToolGUIOcrBatch> m_gui;
    QPointer<QWidget> m_tableArea;
    QPointer<PDFTreeView> m_table;
    QPointer<PDFLabel> m_hint;
    QPointer<QWidget> m_dropZone;
    QPointer<QPushButton> m_addFilesButton;
    QPointer<QPushButton> m_addFolderButton;
    QPointer<PDFAppItemViewSignalRelay> m_relay;
};

}   // namespace pdf

#endif // PDFAPPOCRBATCHFILES_H
