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

#include "pdfappocrbatchfiles.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfappfiledrop.h"
#include "pdfappocrbatchdialogs.h"
#include "pdfapppagelayout.h"
#include "pdfappplaintext.h"
#include "pdfapptoolgui_ocrbatch.h"
#include "pdfcomponentbadges.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfstylepainter.h"
#include "pdfstylepainterguard.h"

#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QMimeData>
#include <QPainter>
#include <QUrl>
#include <QVBoxLayout>

namespace pdf
{

/// The dashed card of the drop zone of frame convert-ocr-batch-empty (bg/surface, border/strong dashed)
class PDFAppOcrBatchDropCard : public QWidget
{
public:
    explicit PDFAppOcrBatchDropCard(QWidget* parent) :
        QWidget(parent)
    {

    }

protected:
    virtual void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);

        QPainter painter(this);
        const PDFStylePainterGuard guard(&painter);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF shape = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const PDFStylePainter::Radii radii(PDFAppOcrBatchFilesView::DROP_ZONE_RADIUS);
        PDFStylePainter::fill(&painter, shape, radii, PDFThemeColors::BgSurface);
        QPen pen(PDFStylePainter::color(PDFThemeColors::BorderStrong), 1.0);
        pen.setDashPattern({ 4.0, 3.0 });
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(PDFStylePainter::roundedPath(shape, radii));
    }
};

// -------------------------------------------------------------------------
// PDFAppOcrBatchFileModel
// -------------------------------------------------------------------------

PDFAppOcrBatchFileModel::PDFAppOcrBatchFileModel(PDFOCRBatchJob* job, QObject* parent) :
    BaseClass(parent),
    m_job(job)
{
    if (job)
    {
        m_rowCount = qBound(0, job->getFileCount(), PDFOCRBatchJob::MAXIMUM_FILES);
        connect(job, &PDFOCRBatchJob::filesChanged, this, &PDFAppOcrBatchFileModel::onFilesChanged);
        connect(job, &PDFOCRBatchJob::fileChanged, this, &PDFAppOcrBatchFileModel::onFileChanged);
    }
}

PDFAppOcrBatchFileModel::~PDFAppOcrBatchFileModel()
{

}

int PDFAppOcrBatchFileModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : m_rowCount;
}

int PDFAppOcrBatchFileModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

const PDFOCRBatchFileRecord& PDFAppOcrBatchFileModel::getRecord(int row) const
{
    if (row != m_cachedRow)
    {
        m_cachedRecord = m_job ? m_job->getFile(row) : PDFOCRBatchFileRecord();
        m_cachedRow = row;
    }
    return m_cachedRecord;
}

QVariant PDFAppOcrBatchFileModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rowCount || index.column() < 0 || index.column() >= ColumnCount || !m_job)
    {
        return QVariant();
    }

    switch (role)
    {
        case Qt::DisplayRole:
            return getCellText(getRecord(index.row()), index.column());

        case Qt::AccessibleTextRole:
        {
            // The dash of a missing value in words
            const PDFOCRBatchFileRecord& record = getRecord(index.row());
            const QString text = getCellText(record, index.column());
            return text == PDFAppOcrBatchTexts::getNoneText() ? getMissingValueText(record, index.column()) : text;
        }

        case Qt::ToolTipRole:
        {
            // The whole path of the file, the whole message - plain text (R13b-1): a name with "&lt;" or a tag would be
            // rendered as HTML by the tooltip of Qt
            const PDFOCRBatchFileRecord& record = getRecord(index.row());
            switch (index.column())
            {
                case FileColumn:
                    return PDFAppPlainText::toToolTip(record.fileName);
                case MessageColumn:
                    return PDFAppPlainText::toToolTip(record.message);
                default:
                    break;
            }
            return QVariant();
        }

        case Qt::TextAlignmentRole:
            return int(getAlignment(index.column()) | Qt::AlignVCenter);

        default:
            break;
    }
    return QVariant();
}

QVariant PDFAppOcrBatchFileModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || section < 0 || section >= ColumnCount)
    {
        return QVariant();
    }

    switch (role)
    {
        case Qt::DisplayRole:
            return getHeaderText(section);
        case Qt::TextAlignmentRole:
            return int(getAlignment(section) | Qt::AlignVCenter);
        default:
            break;
    }
    return QVariant();
}

QString PDFAppOcrBatchFileModel::getHeaderText(int column)
{
    // Frame convert-ocr-batch: "File · Status · Pages · Recognized · Failed · Words · To review · Time [s] · Message"
    switch (column)
    {
        case FileColumn:
            return tr("File");
        case StatusColumn:
            return tr("Status");
        case PagesColumn:
            return tr("Pages");
        case RecognizedColumn:
            return tr("Recognized");
        case FailedColumn:
            return tr("Failed");
        case WordsColumn:
            return tr("Words");
        case ReviewColumn:
            return tr("To review");
        case TimeColumn:
            return tr("Time [s]");
        case MessageColumn:
            return tr("Message");
        default:
            break;
    }
    return QString();
}

Qt::Alignment PDFAppOcrBatchFileModel::getAlignment(int column)
{
    switch (column)
    {
        case FileColumn:
        case StatusColumn:
        case MessageColumn:
            return Qt::AlignLeading;
        default:
            break;
    }
    return Qt::AlignTrailing;
}

QString PDFAppOcrBatchFileModel::getCellText(const PDFOCRBatchFileRecord& record, int column)
{
    using Texts = PDFAppOcrBatchTexts;

    const bool hasPageCounts = Texts::hasPageCounts(record);
    switch (column)
    {
        case FileColumn:
            return QFileInfo(record.fileName).fileName();
        case StatusColumn:
            return Texts::getStatusText(record);
        case PagesColumn:
            return Texts::formatCount(record.pageCount);
        case RecognizedColumn:
            return hasPageCounts ? Texts::formatCount(record.recognizedPages) : Texts::getNoneText();
        case FailedColumn:
            return hasPageCounts ? Texts::formatCount(record.failedPages) : Texts::getNoneText();
        case WordsColumn:
            return Texts::formatCount(record.words);
        case ReviewColumn:
            return Texts::formatCount(record.reviewWords);
        case TimeColumn:
            return Texts::formatSeconds(record.elapsedMilliseconds);
        case MessageColumn:
            return record.message;
        default:
            break;
    }
    return QString();
}

QString PDFAppOcrBatchFileModel::getMissingValueText(const PDFOCRBatchFileRecord& record, int column)
{
    switch (record.status)
    {
        case PDFOCRBatchFileStatus::Waiting:
        case PDFOCRBatchFileStatus::Opening:
        case PDFOCRBatchFileStatus::Recognizing:
        case PDFOCRBatchFileStatus::Writing:
            return tr("not known yet");

        default:
            break;
    }

    // The file is finished, the value never comes: its pages were not counted and its time was not measured, or nothing
    // of it was recognized
    return column == PagesColumn || column == TimeColumn ? tr("not known") : tr("none");
}

void PDFAppOcrBatchFileModel::retranslate()
{
    m_cachedRow = -1;
    Q_EMIT headerDataChanged(Qt::Horizontal, 0, ColumnCount - 1);
}

void PDFAppOcrBatchFileModel::onFilesChanged()
{
    // The rows are new: the count is read once (the job keeps its bound)
    beginResetModel();
    m_rowCount = m_job ? qBound(0, m_job->getFileCount(), PDFOCRBatchJob::MAXIMUM_FILES) : 0;
    m_cachedRow = -1;
    endResetModel();
}

void PDFAppOcrBatchFileModel::onFileChanged(int index)
{
    if (index < 0 || index >= m_rowCount)
    {
        return;
    }

    // One row is painted again
    if (index == m_cachedRow)
    {
        m_cachedRow = -1;
    }
    Q_EMIT dataChanged(this->index(index, 0), this->index(index, ColumnCount - 1));
}

// -------------------------------------------------------------------------
// PDFAppOcrBatchFilesView
// -------------------------------------------------------------------------

PDFAppOcrBatchFilesView::PDFAppOcrBatchFilesView(PDFAppToolGUIOcrBatch* gui, QWidget* parent) :
    BaseClass(parent),
    m_gui(gui)
{
    setAcceptDrops(true);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(MARGIN, MARGIN, MARGIN, MARGIN);
    layout->setSpacing(0);

    // The table in its card and the hint under it (frame convert-ocr-batch)
    m_tableArea = new QWidget(this);
    m_tableArea->setObjectName(QStringLiteral("ocrBatchTableArea"));
    QVBoxLayout* tableLayout = new QVBoxLayout(m_tableArea);
    tableLayout->setContentsMargins(0, 0, 0, 0);
    tableLayout->setSpacing(12);

    PDFAppCard* card = PDFAppPageWidgets::createCard(8, 0, m_tableArea);
    card->setObjectName(QStringLiteral("ocrBatchTableCard"));
    tableLayout->addWidget(card, 1);

    PDFTreeView* table = new PDFTreeView(card);
    table->setObjectName(QStringLiteral("ocrBatchTable"));
    table->setRootIsDecorated(false);
    table->setItemsExpandable(false);
    table->setUniformRowHeights(true);
    table->setFrameShape(QFrame::NoFrame);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setTextElideMode(Qt::ElideMiddle);
    table->setAccessibleName(tr("Files of the batch"));
    table->setModel(gui ? gui->getFileModel() : nullptr);
    QHeaderView* header = table->header();
    header->setStretchLastSection(true);
    header->setSectionsMovable(false);
    header->setSectionResizeMode(QHeaderView::Interactive);
    header->resizeSection(PDFAppOcrBatchFileModel::FileColumn, FILE_COLUMN_WIDTH);
    header->resizeSection(PDFAppOcrBatchFileModel::StatusColumn, STATUS_COLUMN_WIDTH);
    for (int column = PDFAppOcrBatchFileModel::PagesColumn; column <= PDFAppOcrBatchFileModel::TimeColumn; ++column)
    {
        header->resizeSection(column, NUMBER_COLUMN_WIDTH);
    }
    card->getLayout()->addWidget(table);
    m_table = table;

    // The signals of the view from the event loop (a row may open a tab)
    if (table->model())
    {
        m_relay = new PDFAppItemViewSignalRelay(table, this);
        connect(m_relay.data(), &PDFAppItemViewSignalRelay::activated, this, &PDFAppOcrBatchFilesView::onRowActivated);
        connect(m_relay.data(), &PDFAppItemViewSignalRelay::currentChanged, this, &PDFAppOcrBatchFilesView::onCurrentChanged);
    }

    m_hint = new PDFLabel(tr("Double-click a row to open its result. Files and folders can be dropped onto the table."), PDFThemeFonts::Role::Small, PDFThemeColors::TextTertiary, m_tableArea);
    m_hint->setObjectName(QStringLiteral("ocrBatchTableHint"));
    m_hint->setTextFormat(Qt::PlainText);
    m_hint->setWordWrap(true);
    tableLayout->addWidget(m_hint);
    layout->addWidget(m_tableArea, 1);

    // The drop zone of an empty list (frame convert-ocr-batch-empty), in the middle of the canvas
    m_dropZone = new QWidget(this);
    m_dropZone->setObjectName(QStringLiteral("ocrBatchEmptyState"));
    QVBoxLayout* outer = new QVBoxLayout(m_dropZone);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addStretch(1);
    QHBoxLayout* center = new QHBoxLayout();
    center->addStretch(1);
    PDFAppOcrBatchDropCard* dropCard = new PDFAppOcrBatchDropCard(m_dropZone);
    dropCard->setObjectName(QStringLiteral("ocrBatchDropZone"));
    dropCard->setFixedWidth(DROP_ZONE_WIDTH);
    center->addWidget(dropCard);
    center->addStretch(1);
    outer->addLayout(center);
    outer->addStretch(1);

    QVBoxLayout* cardLayout = new QVBoxLayout(dropCard);
    cardLayout->setContentsMargins(29, 29, 29, 25);
    cardLayout->setSpacing(12);

    PDFIconBadge* icon = new PDFIconBadge(QStringLiteral("files"), 44, 16, dropCard);
    icon->setRadius(8);
    icon->setColors(PDFThemeColors::BgAccentSubtle, PDFThemeColors::IconAccent);
    cardLayout->addWidget(icon, 0, Qt::AlignHCenter);

    PDFLabel* title = PDFAppPageWidgets::createLabel(tr("Add PDF files or a folder, or drop them here"), QFont::DemiBold, 16, PDFThemeColors::TextPrimary, dropCard);
    title->setObjectName(QStringLiteral("ocrBatchEmptyTitle"));
    title->setAlignment(Qt::AlignCenter);
    title->setWordWrap(true);
    cardLayout->addWidget(title);
    PDFLabel* text = PDFAppPageWidgets::createLabel(tr("Every file gets a copy with the searchable text layer and the chosen exports."), QFont::Normal, 12, PDFThemeColors::TextSecondary, dropCard);
    text->setObjectName(QStringLiteral("ocrBatchEmptyText"));
    text->setAlignment(Qt::AlignCenter);
    text->setWordWrap(true);
    cardLayout->addWidget(text);

    QHBoxLayout* buttons = new QHBoxLayout();
    buttons->setSpacing(8);
    buttons->addStretch(1);
    m_addFilesButton = PDFAppPageWidgets::createButton(tr("Add Files…"), QStringLiteral("file-plus"), true, dropCard);
    m_addFilesButton->setObjectName(QStringLiteral("ocrBatchEmptyAddFiles"));
    connect(m_addFilesButton.data(), &QPushButton::clicked, this, &PDFAppOcrBatchFilesView::onAddFilesClicked);
    buttons->addWidget(m_addFilesButton);
    m_addFolderButton = PDFAppPageWidgets::createButton(tr("Add Folder…"), QStringLiteral("folder-open"), false, dropCard);
    m_addFolderButton->setObjectName(QStringLiteral("ocrBatchEmptyAddFolder"));
    connect(m_addFolderButton.data(), &QPushButton::clicked, this, &PDFAppOcrBatchFilesView::onAddFolderClicked);
    buttons->addWidget(m_addFolderButton);
    buttons->addStretch(1);
    cardLayout->addLayout(buttons);
    layout->addWidget(m_dropZone, 1);

    // The GUI is outside of this subtree
    if (gui)
    {
        PDFDeferredDeletion::connect(gui, &PDFAppToolGUIOcrBatch::batchStateChanged, this, &PDFAppOcrBatchFilesView::onStateChanged);
    }
    onStateChanged();
}

PDFAppOcrBatchFilesView::~PDFAppOcrBatchFilesView()
{

}

int PDFAppOcrBatchFilesView::getCurrentRow() const
{
    const QModelIndex index = m_table ? m_table->currentIndex() : QModelIndex();
    return index.isValid() ? index.row() : -1;
}

void PDFAppOcrBatchFilesView::setCurrentRow(int row)
{
    QAbstractItemModel* model = m_table ? m_table->model() : nullptr;
    if (!model || row < 0 || row >= model->rowCount())
    {
        return;
    }
    m_table->selectionModel()->setCurrentIndex(model->index(row, 0), QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
}

void PDFAppOcrBatchFilesView::focusRow(int row)
{
    const QAbstractItemModel* model = m_table ? m_table->model() : nullptr;
    const int count = model ? model->rowCount() : 0;
    if (count > 0)
    {
        setCurrentRow(qBound(0, row, count - 1));
        m_table->setFocus(Qt::OtherFocusReason);
    }
    else if (m_addFilesButton)
    {
        m_addFilesButton->setFocus(Qt::OtherFocusReason);
    }
}

void PDFAppOcrBatchFilesView::getDroppedItems(const QMimeData* mimeData, QStringList* files, QStringList* folders)
{
    if (!mimeData || !mimeData->hasUrls())
    {
        return;
    }

    int count = 0;
    for (const QUrl& url : mimeData->urls())
    {
        if (++count > PDFAppFileDrop::MAXIMUM_ITEMS)
        {
            break;
        }
        if (!url.isLocalFile())
        {
            continue;
        }
        const QString path = QDir::cleanPath(url.toLocalFile());
        if (path.isEmpty())
        {
            continue;
        }

        // A path of another computer is never asked (it could block the interface): a name for the job
        if (PDFAppFileDrop::isNetworkPath(path))
        {
            files->append(path);
            continue;
        }
        const QFileInfo fileInfo(path);
        if (fileInfo.isDir())
        {
            folders->append(fileInfo.absoluteFilePath());
        }
        else
        {
            files->append(fileInfo.absoluteFilePath());
        }
    }
}

bool PDFAppOcrBatchFilesView::isDropAccepted(const QMimeData* mimeData) const
{
    return m_gui && m_gui->getAddRefusal().isEmpty() && PDFAppFileDrop::hasLocalFiles(mimeData);
}

void PDFAppOcrBatchFilesView::dragEnterEvent(QDragEnterEvent* event)
{
    if (isDropAccepted(event->mimeData()))
    {
        event->acceptProposedAction();
        return;
    }
    BaseClass::dragEnterEvent(event);
}

void PDFAppOcrBatchFilesView::dragMoveEvent(QDragMoveEvent* event)
{
    if (isDropAccepted(event->mimeData()))
    {
        event->acceptProposedAction();
        return;
    }
    BaseClass::dragMoveEvent(event);
}

void PDFAppOcrBatchFilesView::dropEvent(QDropEvent* event)
{
    if (!isDropAccepted(event->mimeData()))
    {
        BaseClass::dropEvent(event);
        return;
    }

    // The data of the drop are read now; the GUI adds them as the last call
    QStringList files;
    QStringList folders;
    getDroppedItems(event->mimeData(), &files, &folders);
    event->acceptProposedAction();
    if (m_gui)
    {
        m_gui->addDropped(files, folders);
    }
}

void PDFAppOcrBatchFilesView::onStateChanged()
{
    const PDFOCRBatchJob* job = m_gui ? m_gui->getJob() : nullptr;
    const bool isEmpty = !job || job->getFileCount() <= 0;
    if (m_tableArea)
    {
        m_tableArea->setVisible(!isEmpty);
    }
    if (m_dropZone)
    {
        m_dropZone->setVisible(isEmpty);
    }

    // The buttons of the drop zone say why they are disabled (no engine, the batch runs)
    const QString refusal = m_gui ? m_gui->getAddRefusal() : QString();
    for (QPushButton* button : { m_addFilesButton.data(), m_addFolderButton.data() })
    {
        if (button)
        {
            button->setEnabled(refusal.isEmpty());
            button->setToolTip(refusal);
            button->setAccessibleDescription(refusal);
        }
    }
}

void PDFAppOcrBatchFilesView::onAddFilesClicked()
{
    if (m_gui)
    {
        m_gui->requestAddFiles();
    }
}

void PDFAppOcrBatchFilesView::onAddFolderClicked()
{
    if (m_gui)
    {
        m_gui->requestAddFolder();
    }
}

void PDFAppOcrBatchFilesView::onRowActivated(const QModelIndex& index)
{
    if (m_gui && index.isValid())
    {
        m_gui->openFileResult(index.row());
    }
}

void PDFAppOcrBatchFilesView::onCurrentChanged()
{
    if (m_gui)
    {
        m_gui->notifySelectionChanged();
    }
}

}   // namespace pdf

#include "moc_pdfappocrbatchfiles.cpp"
