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

#include "pdfapppreparetable.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfapplocale.h"
#include "pdfappocrannouncer.h"
#include "pdfappocrtablesort.h"
#include "pdfappplaintext.h"
#include "pdfdeferreddeletion.h"
#include "pdfthemecolors.h"
#include "pdfthemefonts.h"

#include <QCoreApplication>
#include <QHeaderView>
#include <QKeyEvent>
#include <QStringList>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace pdf
{

/// The editor of the applied skew: a spin box of the library in degrees with the step of the session
class PDFAppPrepareTableDelegate : public PDFItemDelegate
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppPrepareTableDelegate)

private:
    using BaseClass = PDFItemDelegate;

public:
    explicit PDFAppPrepareTableDelegate(QObject* parent) :
        BaseClass(parent)
    {

    }

    virtual QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        if (index.column() != PDFAppPrepareTableModel::AppliedSkewColumn)
        {
            return BaseClass::createEditor(parent, option, index);
        }

        PDFDoubleSpinBox* editor = new PDFDoubleSpinBox(parent);
        editor->setObjectName(QStringLiteral("prepareTableSkewEditor"));
        editor->setLocale(PDFAppLocale::getUiLocale());
        editor->setDecimals(2);
        editor->setRange(-PDFAppPrepareTableView::EDITOR_RANGE, PDFAppPrepareTableView::EDITOR_RANGE);
        editor->setSingleStep(PDFScanPreparationSession::ANGLE_STEP);
        editor->setSuffix(tr("°"));
        editor->setFrame(false);
        const qlonglong pageIndex = index.data(PDFAppPrepareTableModel::PageIndexRole).toLongLong();
        editor->setAccessibleName(tr("Applied skew of page %1").arg(PDFAppLocale::formatNumber(pageIndex + 1)));
        return editor;
    }
};

/// The keys of the sort of a row: the group of the value ("–" first), the value, a second value; the page is the
/// last key of every column
class PDFAppPrepareTableSortKey
{
public:
    int group = 0;
    double value = 0.0;
    double second = 0.0;
    PDFInteger page = 0;

    static PDFAppPrepareTableSortKey create(PDFAppPrepareTableModel::Column column, PDFInteger pageIndex, const PDFScanPreparationPageFacts& facts, const PDFScanPreparationPageSettings& settings)
    {
        PDFAppPrepareTableSortKey key;
        key.page = pageIndex;
        switch (column)
        {
            case PDFAppPrepareTableModel::PageColumn:
                key.value = double(pageIndex);
                break;

            case PDFAppPrepareTableModel::ClassColumn:
                // The order of the texts: "–", "other", "scan", "text"
                key.group = !facts.isDetected ? 0 : (facts.isScan ? 2 : (isTextClass(facts) ? 3 : 1));
                break;

            case PDFAppPrepareTableModel::DetectedSkewColumn:
                key.group = isDetectedSkewShown(facts) ? 1 : 0;
                key.value = key.group ? facts.detectedSkew : 0.0;
                break;

            case PDFAppPrepareTableModel::AppliedSkewColumn:
                key.group = (settings.isDeskewOn && std::isfinite(settings.deskewAngle)) ? 1 : 0;
                key.value = key.group ? settings.deskewAngle : 0.0;
                break;

            case PDFAppPrepareTableModel::SplitColumn:
                key.group = int(settings.splitMode);
                break;

            case PDFAppPrepareTableModel::CropColumn:
                key.group = int(settings.cropMode);
                break;

            case PDFAppPrepareTableModel::WarningsColumn:
            {
                int count = 0;
                for (quint32 bits = facts.warnings; bits; bits &= bits - 1)
                {
                    ++count;
                }
                key.group = count;
                key.value = double(facts.warnings);
                break;
            }

            case PDFAppPrepareTableModel::ColumnCount:
                break;
        }
        return key;
    }

    /// The values (not the page) compared: -1, 0, 1
    static int compareValues(const PDFAppPrepareTableSortKey& left, const PDFAppPrepareTableSortKey& right)
    {
        if (left.group != right.group)
        {
            return left.group < right.group ? -1 : 1;
        }
        if (left.value != right.value)
        {
            return left.value < right.value ? -1 : 1;
        }
        if (left.second != right.second)
        {
            return left.second < right.second ? -1 : 1;
        }
        return 0;
    }

    /// The order of the rows: the values in the asked direction, then the page ascending
    class Less
    {
    public:
        bool isDescending = false;

        bool operator()(const PDFAppPrepareTableSortKey& left, const PDFAppPrepareTableSortKey& right) const
        {
            const int comparison = compareValues(left, right);
            if (comparison != 0)
            {
                return isDescending ? comparison > 0 : comparison < 0;
            }
            return left.page < right.page;
        }
    };

    static bool isTextClass(const PDFScanPreparationPageFacts& facts)
    {
        return facts.contentClass == PDFOCRPageContentClass::VisibleText || facts.contentClass == PDFOCRPageContentClass::InvisibleText;
    }

    /// The detected skew is shown for a detected page of the class scan or text (frame r1.2: "other" has "–")
    static bool isDetectedSkewShown(const PDFScanPreparationPageFacts& facts)
    {
        return facts.isDetected && (facts.isScan || isTextClass(facts)) && std::isfinite(facts.detectedSkew);
    }
};

// -------------------------------------------------------- PDFAppPrepareTableModel

PDFAppPrepareTableModel::PDFAppPrepareTableModel(PDFScanPreparationSession* session, QObject* parent) :
    BaseClass(parent),
    m_session(session)
{
    if (session && !PDFDeferredDeletion::isRetired(session))
    {
        // The session is outside of the subtree of the model
        PDFDeferredDeletion::connect(session, &PDFScanPreparationSession::revisionChanged, this, &PDFAppPrepareTableModel::onRevisionChanged);
        PDFDeferredDeletion::connect(session, &PDFScanPreparationSession::pageChanged, this, &PDFAppPrepareTableModel::onPageChanged);
        PDFDeferredDeletion::connect(session, &PDFScanPreparationSession::pagesChanged, this, &PDFAppPrepareTableModel::onPagesChanged);
    }
    resetRows();
}

PDFAppPrepareTableModel::~PDFAppPrepareTableModel() = default;

int PDFAppPrepareTableModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : int(m_order.size());
}

int PDFAppPrepareTableModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant PDFAppPrepareTableModel::data(const QModelIndex& index, int role) const
{
    const PDFInteger pageIndex = index.isValid() ? getPage(index.row()) : -1;
    if (pageIndex < 0 || index.column() < 0 || index.column() >= ColumnCount)
    {
        return QVariant();
    }

    const Column column = Column(index.column());
    switch (role)
    {
        case PageIndexRole:
            return qlonglong(pageIndex);

        case Qt::TextAlignmentRole:
            if (column == DetectedSkewColumn || column == AppliedSkewColumn)
            {
                return QVariant::fromValue(Qt::Alignment(Qt::AlignTrailing | Qt::AlignVCenter));
            }
            return QVariant::fromValue(Qt::Alignment(Qt::AlignLeading | Qt::AlignVCenter));

        case Qt::DisplayRole:
        case Qt::ToolTipRole:
        case Qt::EditRole:
        case Qt::AccessibleTextRole:
            break;

        default:
            return QVariant();
    }

    // Only the asked page is read (the session keeps its facts and its settings)
    const PDFScanPreparationSession* session = m_session.data();
    if (!session)
    {
        return QVariant();
    }

    const PDFScanPreparationPageSettings settings = session->getPageSettings(pageIndex);
    if (role == Qt::EditRole && column == AppliedSkewColumn)
    {
        return std::isfinite(settings.deskewAngle) ? settings.deskewAngle : 0.0;
    }

    const PDFScanPreparationPageFacts facts = session->getPageFacts(pageIndex);
    if (role == Qt::ToolTipRole)
    {
        // A tooltip is plain text (R13b-1: the one helper of the application)
        const QString warnings = column == WarningsColumn ? getPageWarningsText(facts) : QString();
        return warnings.isEmpty() ? QVariant() : QVariant(PDFAppPlainText::toToolTip(warnings));
    }
    if (role == Qt::AccessibleTextRole)
    {
        return getCellAccessibleText(column, pageIndex, facts, settings);
    }
    return getCellText(column, pageIndex, facts, settings);
}

QString PDFAppPrepareTableModel::getCellAccessibleText(Column column, PDFInteger pageIndex, const PDFScanPreparationPageFacts& facts, const PDFScanPreparationPageSettings& settings)
{
    // A cell with a dash or without a text says its state in words
    switch (column)
    {
        case ClassColumn:
            if (!facts.isDetected)
            {
                // The detection of the page failed or refused it (too large): the class does not come (R14b-3)
                const bool isFailed = facts.warnings & quint32(PDFScanPreparationWarning::DetectionFailed);
                return isFailed ? tr("not detected") : tr("not detected yet");
            }
            break;

        case DetectedSkewColumn:
            if (!PDFAppPrepareTableSortKey::isDetectedSkewShown(facts))
            {
                return tr("no detected skew");
            }
            break;

        case AppliedSkewColumn:
            if (!settings.isDeskewOn)
            {
                return tr("not straightened");
            }
            break;

        case WarningsColumn:
            if (getPageWarningsText(facts).isEmpty())
            {
                return tr("no warnings");
            }
            break;

        default:
            break;
    }
    return getCellText(column, pageIndex, facts, settings);
}

QVariant PDFAppPrepareTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || section < 0 || section >= ColumnCount)
    {
        return QVariant();
    }

    switch (role)
    {
        case Qt::DisplayRole:
            return getColumnTitle(Column(section));

        case Qt::TextAlignmentRole:
            if (section == DetectedSkewColumn || section == AppliedSkewColumn)
            {
                return QVariant::fromValue(Qt::Alignment(Qt::AlignTrailing | Qt::AlignVCenter));
            }
            return QVariant::fromValue(Qt::Alignment(Qt::AlignLeading | Qt::AlignVCenter));

        default:
            break;
    }
    return QVariant();
}

Qt::ItemFlags PDFAppPrepareTableModel::flags(const QModelIndex& index) const
{
    // R13c-10: not editable while the detection of the tool runs (the lock of the GUI)
    Qt::ItemFlags result = BaseClass::flags(index);
    if (index.isValid() && index.column() == AppliedSkewColumn && m_session && !m_isEditLocked)
    {
        result |= Qt::ItemIsEditable;
    }
    return result;
}

void PDFAppPrepareTableModel::setEditLocked(bool isLocked, const QString& reason)
{
    // The flags are read by the view when it opens an editor: nothing to repaint
    m_isEditLocked = isLocked;
    m_lockReason = reason;
}

bool PDFAppPrepareTableModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
    PDFScanPreparationSession* session = m_session.data();
    const PDFInteger pageIndex = index.isValid() ? getPage(index.row()) : -1;
    if (role != Qt::EditRole || index.column() != AppliedSkewColumn || !session || pageIndex < 0)
    {
        return false;
    }

    // An editor of an old revision writes nothing (the rows are of m_revision)
    if (session->getRevision() != m_revision)
    {
        return false;
    }

    // An editor opened before the detection started writes nothing while it runs (the reason under the table)
    if (m_isEditLocked)
    {
        Q_EMIT editResult(m_lockReason);
        return false;
    }

    bool isNumber = false;
    const double angle = value.toDouble(&isNumber);
    PDFScanPreparationPageSettings settings = session->getPageSettings(pageIndex);
    settings.deskewAngle = angle;
    settings.isDeskewOn = true;

    // The one rule of the values is the session's: its check first, then the write
    PDFOCRPartOutcome outcome = isNumber ? session->checkPageSettings(pageIndex, settings) : PDFOCRPartOutcome::refused(tr("The angle is not a number."));
    if (outcome.isDone())
    {
        QPointer<PDFAppPrepareTableModel> guard(this);
        outcome = session->setPageSettings(pageIndex, settings);
        if (!guard)
        {
            return false;
        }
    }

    const bool isWritten = outcome.isDone();
    Q_EMIT editResult(isWritten ? QString() : outcome.reason);
    return isWritten;
}

void PDFAppPrepareTableModel::sort(int column, Qt::SortOrder order)
{
    if (column < 0 || column >= ColumnCount)
    {
        return;
    }

    // The persistent indexes (the current row of the view, an open editor) follow their pages
    Q_EMIT layoutAboutToBeChanged(QList<QPersistentModelIndex>(), QAbstractItemModel::VerticalSortHint);
    const QModelIndexList oldIndexes = persistentIndexList();
    std::vector<PDFInteger> pages;
    pages.reserve(size_t(oldIndexes.size()));
    for (const QModelIndex& oldIndex : oldIndexes)
    {
        pages.push_back(getPage(oldIndex.row()));
    }

    m_sortColumn = column;
    m_sortOrder = order;
    sortRows();

    QModelIndexList newIndexes;
    newIndexes.reserve(oldIndexes.size());
    for (qsizetype i = 0; i < oldIndexes.size(); ++i)
    {
        const int row = getRow(pages[size_t(i)]);
        newIndexes << (row >= 0 ? index(row, oldIndexes[i].column()) : QModelIndex());
    }
    changePersistentIndexList(oldIndexes, newIndexes);
    Q_EMIT layoutChanged(QList<QPersistentModelIndex>(), QAbstractItemModel::VerticalSortHint);
    Q_EMIT sorted();
}

PDFInteger PDFAppPrepareTableModel::getPage(int row) const
{
    return (row >= 0 && size_t(row) < m_order.size()) ? m_order[size_t(row)] : -1;
}

int PDFAppPrepareTableModel::getRow(PDFInteger pageIndex) const
{
    return (pageIndex >= 0 && size_t(pageIndex) < m_rows.size()) ? m_rows[size_t(pageIndex)] : -1;
}

QString PDFAppPrepareTableModel::getCellText(Column column, PDFInteger pageIndex, const PDFScanPreparationPageFacts& facts, const PDFScanPreparationPageSettings& settings)
{
    switch (column)
    {
        case PageColumn:
            return tr("Page %1").arg(PDFAppLocale::formatNumber(pageIndex + 1));

        case ClassColumn:
            return getClassText(facts);

        case DetectedSkewColumn:
            return PDFAppPrepareTableSortKey::isDetectedSkewShown(facts) ? formatAngle(facts.detectedSkew) : tr("–");

        case AppliedSkewColumn:
            return settings.isDeskewOn ? formatAngle(settings.deskewAngle) : tr("–");

        case SplitColumn:
            switch (settings.splitMode)
            {
                case PDFScanPreparationPageSettings::SplitMode::None:
                    return tr("no");
                case PDFScanPreparationPageSettings::SplitMode::SideBySide:
                    return tr("side by side");
                case PDFScanPreparationPageSettings::SplitMode::OneAboveAnother:
                    return tr("one above another");
            }
            break;

        case CropColumn:
            switch (settings.cropMode)
            {
                case PDFScanPreparationPageSettings::CropMode::None:
                    return tr("none");
                case PDFScanPreparationPageSettings::CropMode::Automatic:
                    return tr("auto");
                case PDFScanPreparationPageSettings::CropMode::Manual:
                    return tr("manual");
                case PDFScanPreparationPageSettings::CropMode::SameSize:
                    return tr("same size");
            }
            break;

        case WarningsColumn:
            return getPageWarningsText(facts);

        case ColumnCount:
            break;
    }
    return QString();
}

QString PDFAppPrepareTableModel::getPageWarningsText(const PDFScanPreparationPageFacts& facts)
{
    // R13a-14 (b), (c): the sentence of the detection after the warnings (a sentence of the core, plain text)
    const QString warnings = getWarningsText(facts.warnings);
    if (facts.detectionNote.isEmpty())
    {
        return warnings;
    }
    return warnings.isEmpty() ? facts.detectionNote : warnings + tr("; ") + facts.detectionNote;
}

QString PDFAppPrepareTableModel::formatAngle(double angle)
{
    if (!std::isfinite(angle))
    {
        return tr("–");
    }

    // No "-0.00°" for an angle that rounds to zero
    const double shown = std::abs(angle) < 0.005 ? 0.0 : angle;
    return tr("%1°").arg(PDFAppLocale::getUiLocale().toString(shown, 'f', 2));
}

QString PDFAppPrepareTableModel::getClassText(const PDFScanPreparationPageFacts& facts)
{
    if (!facts.isDetected)
    {
        return tr("–");
    }
    if (facts.isScan)
    {
        return tr("scan");
    }
    return PDFAppPrepareTableSortKey::isTextClass(facts) ? tr("text") : tr("other");
}

QString PDFAppPrepareTableModel::getWarningsText(quint32 warnings)
{
    // Bound: the six warnings of PDFScanPreparationWarning
    QStringList texts;
    if (warnings & quint32(PDFScanPreparationWarning::OwnTextLayer))
    {
        texts << tr("Text layer from PDF4QT");
    }
    if (warnings & quint32(PDFScanPreparationWarning::TaggedPageNotSplit))
    {
        texts << tr("Tagged page is not split");
    }
    if (warnings & quint32(PDFScanPreparationWarning::UnbalancedContent))
    {
        texts << tr("Content cannot be straightened");
    }
    if (warnings & quint32(PDFScanPreparationWarning::TextOutsideCrop))
    {
        texts << tr("Text outside the crop stays in the file");
    }
    if (warnings & quint32(PDFScanPreparationWarning::AnnotationsNotRotated))
    {
        texts << tr("Annotations are not rotated");
    }
    if (warnings & quint32(PDFScanPreparationWarning::DetectionFailed))
    {
        texts << tr("Detection failed");
    }
    return texts.join(tr("; "));
}

QString PDFAppPrepareTableModel::getColumnTitle(Column column)
{
    switch (column)
    {
        case PageColumn:
            return tr("Page");
        case ClassColumn:
            return tr("Class");
        case DetectedSkewColumn:
            return tr("Detected skew");
        case AppliedSkewColumn:
            return tr("Applied skew");
        case SplitColumn:
            return tr("Split");
        case CropColumn:
            return tr("Crop");
        case WarningsColumn:
            return tr("Warnings");
        case ColumnCount:
            break;
    }
    return QString();
}

QString PDFAppPrepareTableModel::getColumnStatusName(Column column)
{
    switch (column)
    {
        case PageColumn:
            return tr("page", "Table view · sorted by page");
        case ClassColumn:
            return tr("class", "Table view · sorted by class");
        case DetectedSkewColumn:
            return tr("detected skew", "Table view · sorted by detected skew");
        case AppliedSkewColumn:
            return tr("applied skew", "Table view · sorted by applied skew");
        case SplitColumn:
            return tr("split", "Table view · sorted by split");
        case CropColumn:
            return tr("crop", "Table view · sorted by crop");
        case WarningsColumn:
            return tr("warnings", "Table view · sorted by warnings");
        case ColumnCount:
            break;
    }
    return QString();
}

void PDFAppPrepareTableModel::onRevisionChanged()
{
    // A reset closes an open editor without its commit: nothing of the old revision is written
    beginResetModel();
    resetRows();
    const bool isSorted = !(m_sortColumn == PageColumn && m_sortOrder == Qt::AscendingOrder);
    if (isSorted)
    {
        sortRows();
    }
    endResetModel();
    if (isSorted)
    {
        Q_EMIT sorted();
    }
}

void PDFAppPrepareTableModel::onPageChanged(qint64 pageIndex)
{
    // The row stays where it is (no sort per change); one row repainted
    const int row = getRow(PDFInteger(pageIndex));
    if (row >= 0)
    {
        Q_EMIT dataChanged(index(row, 0), index(row, ColumnCount - 1));
    }
}

void PDFAppPrepareTableModel::onPagesChanged()
{
    if (!m_order.empty())
    {
        Q_EMIT dataChanged(index(0, 0), index(int(m_order.size()) - 1, ColumnCount - 1));
    }
}

void PDFAppPrepareTableModel::resetRows()
{
    // Bound: the pages of the revision of the session (at most the rows a model has)
    const PDFScanPreparationSession* session = m_session.data();
    const PDFInteger pageCount = session ? std::clamp(session->getPageCount(), PDFInteger(0), PDFInteger(std::numeric_limits<int>::max())) : 0;
    m_revision = session ? session->getRevision() : 0;
    m_order.resize(size_t(pageCount));
    std::iota(m_order.begin(), m_order.end(), PDFInteger(0));
    m_rows.resize(size_t(pageCount));
    std::iota(m_rows.begin(), m_rows.end(), 0);
}

void PDFAppPrepareTableModel::sortRows()
{
    ++m_sortCount;
    const PDFScanPreparationSession* session = m_session.data();
    const Column column = Column(m_sortColumn);
    const bool isDescending = m_sortOrder == Qt::DescendingOrder;

    // ONE pass over the pages for the keys, then the sort of the keys
    std::vector<PDFAppPrepareTableSortKey> keys;
    keys.reserve(m_order.size());
    for (size_t pageIndex = 0; pageIndex < m_order.size(); ++pageIndex)
    {
        const PDFInteger page = PDFInteger(pageIndex);
        if (session && column != PageColumn)
        {
            keys.push_back(PDFAppPrepareTableSortKey::create(column, page, session->getPageFacts(page), session->getPageSettings(page)));
        }
        else
        {
            keys.push_back(PDFAppPrepareTableSortKey::create(column, page, PDFScanPreparationPageFacts(), PDFScanPreparationPageSettings()));
        }
    }

    // The page is the last key in both orders: the same values keep the order of the pages
    std::stable_sort(keys.begin(), keys.end(), PDFAppPrepareTableSortKey::Less{ isDescending });

    for (size_t row = 0; row < keys.size(); ++row)
    {
        m_order[row] = keys[row].page;
        m_rows[size_t(keys[row].page)] = int(row);
    }
}

// -------------------------------------------------------- PDFAppPrepareTableTree

PDFAppPrepareTableTree::PDFAppPrepareTableTree(QWidget* parent) :
    BaseClass(parent)
{

}

PDFAppPrepareTableTree::~PDFAppPrepareTableTree() = default;

void PDFAppPrepareTableTree::commitOpenEditor()
{
    if (state() != QAbstractItemView::EditingState || !viewport())
    {
        return;
    }

    // The editor of the delegate is a direct child of the viewport (one editor at a time); a closed one is hidden until
    // its deferred deletion
    PDFDoubleSpinBox* editor = nullptr;
    for (PDFDoubleSpinBox* candidate : viewport()->findChildren<PDFDoubleSpinBox*>(QStringLiteral("prepareTableSkewEditor"), Qt::FindDirectChildrenOnly))
    {
        if (!candidate->isHidden())
        {
            editor = candidate;
            break;
        }
    }
    if (!editor)
    {
        return;
    }

    // The typed text becomes the value of the editor, then the commit of the view (the delegate writes the model: a
    // write of the session, whose slots run), then the close; each step re-reads the editor and the view
    QPointer<PDFAppPrepareTableTree> self(this);
    QPointer<PDFDoubleSpinBox> editorGuard(editor);
    editor->interpretText();
    if (self && editorGuard)
    {
        commitData(editorGuard.data());
    }
    if (self && editorGuard && state() == QAbstractItemView::EditingState)
    {
        closeEditor(editorGuard.data(), QAbstractItemDelegate::NoHint);
    }
}

bool PDFAppPrepareTableTree::edit(const QModelIndex& index, EditTrigger trigger, QEvent* event)
{
    // The rows are selected whole: the edit key edits the one editable cell of the row
    if (trigger == QAbstractItemView::EditKeyPressed && index.isValid() && index.column() != PDFAppPrepareTableModel::AppliedSkewColumn)
    {
        return BaseClass::edit(index.siblingAtColumn(PDFAppPrepareTableModel::AppliedSkewColumn), trigger, event);
    }
    return BaseClass::edit(index, trigger, event);
}

void PDFAppPrepareTableTree::keyPressEvent(QKeyEvent* event)
{
    // The header is not reached by the keyboard: Ctrl and the arrows sort
    if (event->modifiers() == Qt::ControlModifier && state() != QAbstractItemView::EditingState && PDFAppOcrTableSort::sortByKey(this, event))
    {
        event->accept();
        return;
    }
    BaseClass::keyPressEvent(event);
}

// -------------------------------------------------------- PDFAppPrepareTableView

PDFAppPrepareTableView::PDFAppPrepareTableView(PDFScanPreparationSession* session, QWidget* parent) :
    BaseClass(parent)
{
    setObjectName(QStringLiteral("prepareTableView"));

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 20, 20, 20);
    layout->setSpacing(8);

    m_model = new PDFAppPrepareTableModel(session, this);
    m_tree = new PDFAppPrepareTableTree(this);
    m_tree->setObjectName(QStringLiteral("prepareTable"));
    m_tree->setRootIsDecorated(false);
    m_tree->setItemsExpandable(false);
    m_tree->setUniformRowHeights(true);
    m_tree->setAllColumnsShowFocus(true);
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tree->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tree->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    m_tree->setTextElideMode(Qt::ElideRight);
    m_tree->setItemDelegate(new PDFAppPrepareTableDelegate(m_tree));
    m_tree->setModel(m_model);
    m_tree->setAccessibleName(tr("Pages and their settings"));
    m_tree->setAccessibleDescription(tr("F2 edits the applied skew of the page; Ctrl with the arrow keys sorts by another column or changes the order."));

    QHeaderView* header = m_tree->header();
    header->setSectionsMovable(false);
    header->setSectionsClickable(true);
    header->setStretchLastSection(true);
    header->resizeSection(PDFAppPrepareTableModel::PageColumn, PAGE_COLUMN_WIDTH);
    for (int column = PDFAppPrepareTableModel::ClassColumn; column < PDFAppPrepareTableModel::WarningsColumn; ++column)
    {
        header->resizeSection(column, VALUE_COLUMN_WIDTH);
    }
    header->setSortIndicator(PDFAppPrepareTableModel::PageColumn, Qt::AscendingOrder);
    header->setSortIndicatorShown(true);
    m_tree->setSortingEnabled(true);
    new PDFAppOcrTableSort(m_tree, Qt::NoModifier);     // Announces the sort, a child of the table
    layout->addWidget(m_tree, 1);

    // The note of the frame r1.2 (the toolbar button is "Copy to checked")
    m_noteLabel = new PDFLabel(getNoteText(), PDFThemeFonts::Role::Small, PDFThemeColors::TextMuted, this);
    m_noteLabel->setObjectName(QStringLiteral("prepareTableNote"));
    m_noteLabel->setTextFormat(Qt::PlainText);
    m_noteLabel->setWordWrap(true);
    layout->addWidget(m_noteLabel);

    // The reason of a refused edit
    m_refusalLabel = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextDanger, this);
    m_refusalLabel->setObjectName(QStringLiteral("prepareTableRefusal"));
    m_refusalLabel->setTextFormat(Qt::PlainText);
    m_refusalLabel->setWordWrap(true);
    m_refusalLabel->hide();
    layout->addWidget(m_refusalLabel);

    // The signals of the view from the event loop; the model is a child
    m_relay = new PDFAppItemViewSignalRelay(m_tree, this);
    connect(m_relay.data(), &PDFAppItemViewSignalRelay::currentChanged, this, &PDFAppPrepareTableView::onCurrentChanged);
    connect(m_model.data(), &QAbstractItemModel::modelReset, this, &PDFAppPrepareTableView::onModelReset);
    connect(m_model.data(), &PDFAppPrepareTableModel::sorted, this, &PDFAppPrepareTableView::onSorted);
    connect(m_model.data(), &PDFAppPrepareTableModel::editResult, this, &PDFAppPrepareTableView::onEditResult);
}

PDFAppPrepareTableView::~PDFAppPrepareTableView() = default;

void PDFAppPrepareTableView::setCurrentPage(PDFInteger pageIndex)
{
    m_currentPage = pageIndex;
    selectCurrentRow();
}

QString PDFAppPrepareTableView::getStatusText() const
{
    // r1.2: "Table view · sorted by detected skew"
    const int column = m_model ? m_model->getSortColumn() : PDFAppPrepareTableModel::PageColumn;
    return tr("Table view · sorted by %1").arg(PDFAppPrepareTableModel::getColumnStatusName(PDFAppPrepareTableModel::Column(column)));
}

QString PDFAppPrepareTableView::getNoteText()
{
    return tr("Sort by any column; the applied skew can be edited in the table. Checked pages share the settings via Copy to checked.");
}

QString PDFAppPrepareTableView::getRefusalText() const
{
    return m_refusalLabel ? m_refusalLabel->text() : QString();
}

void PDFAppPrepareTableView::commitOpenEditor()
{
    // The last call: the write of the model runs the slots of the session
    if (m_tree && !PDFDeferredDeletion::isRetired(this))
    {
        m_tree->commitOpenEditor();
    }
}

void PDFAppPrepareTableView::setEditLocked(bool isLocked, const QString& reason)
{
    if (m_model)
    {
        m_model->setEditLocked(isLocked, reason);
    }
}

void PDFAppPrepareTableView::onCurrentChanged()
{
    if (PDFDeferredDeletion::isRetired(this) || !m_tree || !m_model)
    {
        return;
    }

    // The current row of now (the relay emits from the event loop)
    const QModelIndex current = m_tree->currentIndex();
    const PDFInteger pageIndex = current.isValid() ? m_model->getPage(current.row()) : -1;
    if (pageIndex < 0 || pageIndex == m_currentPage)
    {
        return;
    }

    m_currentPage = pageIndex;
    Q_EMIT currentPageChanged(qint64(pageIndex));
}

void PDFAppPrepareTableView::onModelReset()
{
    // A new revision: the refusal was of the old one; the current page is kept when it still exists
    onEditResult(QString());
    selectCurrentRow();
}

void PDFAppPrepareTableView::onSorted()
{
    if (m_tree && m_tree->currentIndex().isValid())
    {
        m_tree->scrollTo(m_tree->currentIndex());
    }

    // The status is told from the event loop (the sort runs inside a signal of the header)
    if (!m_isStatusQueued)
    {
        m_isStatusQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppPrepareTableView::onStatusQueued, Qt::QueuedConnection);
    }
}

void PDFAppPrepareTableView::onStatusQueued()
{
    m_isStatusQueued = false;
    if (!PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT statusTextChanged();
    }
}

void PDFAppPrepareTableView::onEditResult(const QString& reason)
{
    if (m_refusalLabel)
    {
        m_refusalLabel->setText(reason);
        m_refusalLabel->setVisible(!reason.isEmpty());
    }
    if (PDFAppOcrAnnouncer* announcer = PDFAppOcrAnnouncer::get(m_tree))
    {
        announcer->announce(reason);
    }
}

void PDFAppPrepareTableView::selectCurrentRow()
{
    if (!m_tree || !m_model || !m_tree->selectionModel())
    {
        return;
    }

    const int row = m_model->getRow(m_currentPage);
    if (row < 0)
    {
        return;
    }

    const QModelIndex index = m_model->index(row, PDFAppPrepareTableModel::PageColumn);
    m_tree->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    m_tree->scrollTo(index);
}

}   // namespace pdf

#include "moc_pdfapppreparetable.cpp"
