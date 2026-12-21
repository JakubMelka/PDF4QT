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

#include "pdfapppreparelist.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfapplocale.h"
#include "pdfappocrpagedelegate.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfappplaintext.h"
#include "pdfapptoolgui_preparescans.h"
#include "pdfapptoolpanelbuilder.h"
#include "pdfapptoolpanelparts.h"
#include "pdfcomponentpainter.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfpainterutils.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"
#include "pdfthemefonts.h"

#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QPainter>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace pdf
{

// -------------------------------------------------------------------------
// PDFAppPrepareListTexts
// -------------------------------------------------------------------------

QString PDFAppPrepareListTexts::getHeaderText(int pages, int checkedPages, int changedPages, bool isDetecting)
{
    // Frame r1.0 (English has its singular in the source: no translation file is loaded for it)
    const QString pagesText = pages == 1 ? tr("%Ln page", nullptr, pages) : tr("%Ln pages", nullptr, pages);
    const QString checkedText = tr("%Ln checked", nullptr, checkedPages);
    const QString lastText = isDetecting ? tr("detecting") : tr("%Ln changed", nullptr, changedPages);
    return QStringLiteral("%1 · %2 · %3").arg(pagesText, checkedText, lastText);
}

QString PDFAppPrepareListTexts::getLegendText()
{
    const QLocale locale = PDFAppLocale::getUiLocale();
    const QString step = locale.toString(PDFScanPreparationSession::ANGLE_STEP, 'f', 2);
    const QString shiftStep = locale.toString(PDFScanPreparationSession::ANGLE_STEP * 10.0, 'f', 1);
    return tr("⟲ straightened · ▯▯ split · ✂ cropped · ⚠ warning · keys [ and ] rotate by %1°, with Shift by %2°").arg(step, shiftStep);
}

QString PDFAppPrepareListTexts::getPageTitle(PDFInteger pageIndex)
{
    return tr("Page %1").arg(PDFAppLocale::formatNumber(qint64(pageIndex) + 1));
}

QString PDFAppPrepareListTexts::getWarningText(PDFScanPreparationWarning warning)
{
    // The warnings of the table view (frame -table "Annotations are not rotated", "Text layer from PDF4QT"); the other
    // sentences have no frame
    switch (warning)
    {
        case PDFScanPreparationWarning::OwnTextLayer:
            return tr("Text layer from PDF4QT");
        case PDFScanPreparationWarning::TaggedPageNotSplit:
            return tr("A page of the structure tree cannot be split");
        case PDFScanPreparationWarning::UnbalancedContent:
            return tr("The content cannot be wrapped: the page is not straightened");
        case PDFScanPreparationWarning::TextOutsideCrop:
            return tr("Text outside of the cropped area stays in the file");
        case PDFScanPreparationWarning::AnnotationsNotRotated:
            return tr("Annotations are not rotated");
        case PDFScanPreparationWarning::DetectionFailed:
            return tr("The page could not be rendered for the detection");
    }
    return QString();
}

QStringList PDFAppPrepareListTexts::getWarningTexts(quint32 warnings)
{
    QStringList texts;
    const PDFScanPreparationWarning all[] = { PDFScanPreparationWarning::OwnTextLayer, PDFScanPreparationWarning::TaggedPageNotSplit,
                                              PDFScanPreparationWarning::UnbalancedContent, PDFScanPreparationWarning::TextOutsideCrop,
                                              PDFScanPreparationWarning::AnnotationsNotRotated, PDFScanPreparationWarning::DetectionFailed };
    for (const PDFScanPreparationWarning warning : all)
    {
        if (warnings & quint32(warning))
        {
            texts << getWarningText(warning);
        }
    }
    return texts;
}

QStringList PDFAppPrepareListTexts::getPageWarningTexts(const PDFScanPreparationPageFacts& facts)
{
    // R13a-14 (b), (c): the sentence of the detection (a page too large to analyze, a /UserUnit above 1) is told with
    // the warnings of the page - one sentence of the core, plain text
    QStringList texts = getWarningTexts(facts.warnings);
    if (!facts.detectionNote.isEmpty())
    {
        texts << facts.detectionNote;
    }
    return texts;
}

QString PDFAppPrepareListTexts::getAngleText(double angle, int decimals)
{
    return QStringLiteral("%1°").arg(PDFAppLocale::getUiLocale().toString(std::isfinite(angle) ? angle : 0.0, 'f', decimals));
}

QString PDFAppPrepareListTexts::getSkewFilterText(double threshold)
{
    // The two decimals of the field, the trailing zeros of the fraction left out (the frame: "0.5")
    const double value = std::isfinite(threshold) ? std::round(threshold * 100.0) / 100.0 : 0.0;
    return tr("Skew above %1°").arg(PDFAppLocale::getUiLocale().toString(value, 'g', QLocale::FloatingPointShortest));
}

// -------------------------------------------------------------------------
// PDFAppPreparePageListModel
// -------------------------------------------------------------------------

PDFAppPreparePageListModel::PDFAppPreparePageListModel(PDFAppToolGUIPrepareScans* gui, QObject* parent) :
    BaseClass(parent),
    m_gui(gui),
    m_session(gui ? gui->getSession() : nullptr)
{
    // The GUI and the session are outside of the subtree of the model
    if (PDFScanPreparationSession* session = m_session.data())
    {
        PDFDeferredDeletion::connect(session, &PDFScanPreparationSession::revisionChanged, this, &PDFAppPreparePageListModel::onRevisionChanged);
        PDFDeferredDeletion::connect(session, &PDFScanPreparationSession::pageChanged, this, &PDFAppPreparePageListModel::onPageChanged);
        PDFDeferredDeletion::connect(session, &PDFScanPreparationSession::pagesChanged, this, &PDFAppPreparePageListModel::onPagesChanged);
        m_pageCount = qMax<PDFInteger>(0, session->getPageCount());
    }
    if (gui)
    {
        PDFDeferredDeletion::connect(gui, &PDFAppToolGUIPrepareScans::currentPageChanged, this, &PDFAppPreparePageListModel::onCurrentPageChanged);
        m_currentPage = gui->getCurrentPage();
    }
}

PDFAppPreparePageListModel::~PDFAppPreparePageListModel()
{

}

PDFScanPreparationSession* PDFAppPreparePageListModel::getSession() const
{
    return PDFDeferredDeletion::isRetired(this) ? nullptr : m_session.data();
}

int PDFAppPreparePageListModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
    {
        return 0;
    }
    return m_filter == Filter::All ? int(qMin<PDFInteger>(m_pageCount, std::numeric_limits<int>::max())) : int(m_rows.size());
}

PDFInteger PDFAppPreparePageListModel::getPageIndex(const QModelIndex& index) const
{
    if (!index.isValid() || index.model() != this || index.row() < 0 || index.row() >= rowCount())
    {
        return -1;
    }
    return m_filter == Filter::All ? PDFInteger(index.row()) : m_rows[size_t(index.row())];
}

QModelIndex PDFAppPreparePageListModel::getIndex(PDFInteger pageIndex) const
{
    if (pageIndex < 0 || pageIndex >= m_pageCount)
    {
        return QModelIndex();
    }
    if (m_filter == Filter::All)
    {
        return index(int(pageIndex));
    }

    // The rows of a filter are ascending: a binary search
    auto it = std::lower_bound(m_rows.cbegin(), m_rows.cend(), pageIndex);
    return it != m_rows.cend() && *it == pageIndex ? index(int(std::distance(m_rows.cbegin(), it))) : QModelIndex();
}

PDFAppPreparePageRow PDFAppPreparePageListModel::getRow(PDFInteger pageIndex) const
{
    PDFAppPreparePageRow row;
    const PDFScanPreparationSession* session = getSession();
    row.pageIndex = pageIndex;
    row.title = PDFAppPrepareListTexts::getPageTitle(pageIndex);
    row.isCurrent = pageIndex == m_currentPage;
    if (!session || pageIndex < 0 || pageIndex >= m_pageCount)
    {
        return row;
    }

    // The one page of the row (constant in the page count)
    ++m_rowReadCount;
    const PDFScanPreparationPageFacts facts = session->getPageFacts(pageIndex);
    const PDFScanPreparationPageSettings settings = session->getPageSettings(pageIndex);
    row.isChecked = session->isPageChecked(pageIndex);
    row.isStraightened = facts.isStraightened;
    row.angleText = PDFAppPrepareListTexts::getAngleText(settings.deskewAngle, 1);
    row.isSplit = facts.isSplit;
    row.isCropped = facts.isCropped;
    row.hasWarning = facts.warnings != 0;
    row.toolTip = PDFAppPrepareListTexts::getPageWarningTexts(facts).join(QLatin1Char('\n'));

    QStringList parts;
    parts << row.title;
    if (row.isStraightened)
    {
        parts << tr("straightened by %1").arg(row.angleText);
    }
    if (row.isSplit)
    {
        parts << tr("split");
    }
    if (row.isCropped)
    {
        parts << tr("cropped");
    }
    if (!row.toolTip.isEmpty())
    {
        parts << row.toolTip.split(QLatin1Char('\n'));
    }
    parts << (row.isChecked ? tr("checked") : tr("not checked"));
    row.accessibleText = parts.join(QStringLiteral(", "));
    return row;
}

QVariant PDFAppPreparePageListModel::data(const QModelIndex& index, int role) const
{
    const PDFInteger pageIndex = getPageIndex(index);
    if (pageIndex < 0)
    {
        return QVariant();
    }

    switch (role)
    {
        case PageIndexRole:
            return qlonglong(pageIndex);
        case Qt::DisplayRole:
            return PDFAppPrepareListTexts::getPageTitle(pageIndex);
        case RowRole:
            return QVariant::fromValue(getRow(pageIndex));
        case Qt::CheckStateRole:
        {
            const PDFScanPreparationSession* session = getSession();
            return int(session && session->isPageChecked(pageIndex) ? Qt::Checked : Qt::Unchecked);
        }
        case Qt::ToolTipRole:
        {
            // A tooltip is plain text (R13b-1: the one helper of the application)
            const QString toolTip = getRow(pageIndex).toolTip;
            return toolTip.isEmpty() ? QVariant() : QVariant(PDFAppPlainText::toToolTip(toolTip));
        }
        case Qt::AccessibleTextRole:
            return getRow(pageIndex).accessibleText;
        default:
            break;
    }
    return QVariant();
}

bool PDFAppPreparePageListModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
    const PDFInteger pageIndex = getPageIndex(index);
    if (pageIndex < 0 || role != Qt::CheckStateRole)
    {
        return false;
    }

    // The last call: the session tells the change
    return setPagesChecked({ pageIndex }, Qt::CheckState(value.toInt()) == Qt::Checked).isDone();
}

Qt::ItemFlags PDFAppPreparePageListModel::flags(const QModelIndex& index) const
{
    if (getPageIndex(index) < 0)
    {
        return Qt::NoItemFlags;
    }
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable;
}

PDFOCRPartOutcome PDFAppPreparePageListModel::setPagesChecked(const std::vector<PDFInteger>& pages, bool isChecked)
{
    PDFScanPreparationSession* session = getSession();
    if (!session)
    {
        return PDFOCRPartOutcome::refused(tr("No document is open in the tool."));
    }

    // One change of the checked pages (bounded by the pages)
    std::set<PDFInteger> checked = session->getCheckedPages();
    for (const PDFInteger pageIndex : pages)
    {
        if (pageIndex < 0 || pageIndex >= m_pageCount)
        {
            continue;
        }
        if (isChecked)
        {
            checked.insert(pageIndex);
        }
        else
        {
            checked.erase(pageIndex);
        }
    }

    // The last call: the session emits
    return session->setCheckedPages(checked);
}

bool PDFAppPreparePageListModel::isPageInFilter(PDFInteger pageIndex) const
{
    const PDFScanPreparationSession* session = getSession();
    if (!session || pageIndex < 0 || pageIndex >= session->getPageCount())
    {
        return false;
    }

    switch (m_filter)
    {
        case Filter::All:
            return true;
        case Filter::Changed:
            return session->getPageFacts(pageIndex).isChanged;
        case Filter::Skew:
        {
            const PDFScanPreparationPageFacts facts = session->getPageFacts(pageIndex);
            return facts.isDetected && std::isfinite(facts.detectedSkew) && std::abs(facts.detectedSkew) > m_skewThreshold;
        }
        case Filter::Warnings:
            return session->getPageFacts(pageIndex).warnings != 0;
    }
    return false;
}

void PDFAppPreparePageListModel::setFilter(Filter filter, double skewThreshold)
{
    const double threshold = std::isfinite(skewThreshold) ? qBound(0.0, skewThreshold, PDFScanPreparation::MaximumDeskewAngle) : m_skewThreshold;
    if (filter == m_filter && threshold == m_skewThreshold)
    {
        return;
    }

    m_filter = filter;
    m_skewThreshold = threshold;
    updateRows();
}

void PDFAppPreparePageListModel::updateRows()
{
    m_isRowsQueued = false;
    const PDFScanPreparationSession* session = getSession();

    // Linear in the pages, at most once per turn of the event loop after a change
    std::vector<PDFInteger> rows;
    const PDFInteger pageCount = session ? qMax<PDFInteger>(0, session->getPageCount()) : 0;
    if (m_filter != Filter::All)
    {
        for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
        {
            if (isPageInFilter(pageIndex))
            {
                rows.push_back(pageIndex);
            }
        }
    }

    beginResetModel();
    m_pageCount = pageCount;
    m_rows = std::move(rows);
    endResetModel();
}

void PDFAppPreparePageListModel::queueRows()
{
    if (!m_isRowsQueued)
    {
        m_isRowsQueued = true;
        QTimer::singleShot(0, this, &PDFAppPreparePageListModel::onRowsQueued);
    }
}

void PDFAppPreparePageListModel::onRowsQueued()
{
    if (m_isRowsQueued && !PDFDeferredDeletion::isRetired(this))
    {
        updateRows();
    }
}

void PDFAppPreparePageListModel::emitRowChanged(PDFInteger pageIndex)
{
    const QModelIndex rowIndex = getIndex(pageIndex);
    if (rowIndex.isValid())
    {
        Q_EMIT dataChanged(rowIndex, rowIndex);
    }
}

void PDFAppPreparePageListModel::onRevisionChanged()
{
    // A new revision: the rows again at once (no index of the old revision is used)
    if (!PDFDeferredDeletion::isRetired(this))
    {
        updateRows();
    }
}

void PDFAppPreparePageListModel::onPageChanged(qint64 pageIndex)
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Under a filter a page that enters or leaves it changes the rows (once per turn of the event loop)
    if (m_filter != Filter::All && getIndex(pageIndex).isValid() != isPageInFilter(pageIndex))
    {
        queueRows();
        return;
    }
    emitRowChanged(pageIndex);
}

void PDFAppPreparePageListModel::onPagesChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    if (m_filter != Filter::All)
    {
        queueRows();
        return;
    }

    // One signal for all rows: the view repaints the visible ones
    const int rows = rowCount();
    if (rows > 0)
    {
        Q_EMIT dataChanged(index(0), index(rows - 1));
    }
}

void PDFAppPreparePageListModel::onCurrentPageChanged()
{
    if (!m_gui || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const PDFInteger oldPage = m_currentPage;
    m_currentPage = m_gui->getCurrentPage();
    emitRowChanged(oldPage);
    emitRowChanged(m_currentPage);
}

// -------------------------------------------------------------------------
// PDFAppPreparePageDelegate
// -------------------------------------------------------------------------

/// The geometry of a row of the page list
class PDFAppPreparePageDelegateHelper
{
public:
    PDFAppPreparePageDelegateHelper() = delete;

    static constexpr qreal PADDING = 8.0;
    static constexpr qreal CHECK_BOX = 18.0;
    static constexpr qreal GAP = 8.0;
    static constexpr qreal TAG_GAP = 4.0;
    static constexpr qreal RADIUS = 6.0;
};

PDFAppPreparePageDelegate::PDFAppPreparePageDelegate(QObject* parent) :
    BaseClass(parent)
{
    setContextMenuEnabled(false);
}

PDFAppPreparePageDelegate::~PDFAppPreparePageDelegate()
{

}

PDFAppPreparePageRow PDFAppPreparePageDelegate::getRow(const QModelIndex& index)
{
    const QVariant value = index.isValid() ? index.data(PDFAppPreparePageListModel::RowRole) : QVariant();
    return value.canConvert<PDFAppPreparePageRow>() ? value.value<PDFAppPreparePageRow>() : PDFAppPreparePageRow();
}

QRectF PDFAppPreparePageDelegate::getCheckBoxRect(const QRectF& rowRect, Qt::LayoutDirection direction)
{
    using Helper = PDFAppPreparePageDelegateHelper;
    const QRectF logical(rowRect.left() + Helper::PADDING, rowRect.top() + (rowRect.height() - Helper::CHECK_BOX) / 2.0, Helper::CHECK_BOX, Helper::CHECK_BOX);
    return direction == Qt::RightToLeft ? QRectF(rowRect.left() + rowRect.right() - logical.right(), logical.top(), logical.width(), logical.height()) : logical;
}

QList<PDFRowDelegate::Action> PDFAppPreparePageDelegate::getActions(const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QList<PDFRowDelegate::Action> actions;
    if (!index.isValid())
    {
        return actions;
    }

    const PDFAppPreparePageRow row = getRow(index);
    PDFRowDelegate::Action check;
    check.id = CheckAction;
    check.rect = getCheckBoxRect(option.rect, option.direction);
    check.text = row.isChecked ? tr("Uncheck") : tr("Check");
    actions.push_back(check);
    return actions;
}

bool PDFAppPreparePageDelegate::editorEvent(QEvent* event, QAbstractItemModel* model, const QStyleOptionViewItem& option, const QModelIndex& index)
{
    // The check box is the action of the row; Space belongs to the view
    Q_UNUSED(event);
    Q_UNUSED(model);
    Q_UNUSED(option);
    Q_UNUSED(index);
    return false;
}

void PDFAppPreparePageDelegate::performAction(QAbstractItemView* view, const QModelIndex& index, int action)
{
    if (action == CheckAction)
    {
        const PDFAppPreparePageRow row = getRow(index);
        performWriteAction(view, index, action, QVariant(int(row.isChecked ? Qt::Unchecked : Qt::Checked)), Qt::CheckStateRole);
        return;
    }

    BaseClass::performAction(view, index, action);
}

void PDFAppPreparePageDelegate::paintItem(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index, const PDFComponentPainter::State& state) const
{
    using Helper = PDFAppPreparePageDelegateHelper;
    using Color = PDFThemeColors::Color;

    const PDFAppPreparePageRow row = getRow(index);
    const QRectF rect = option.rect;
    if (!painter || rect.isEmpty())
    {
        return;
    }

    const PDFPainterStateGuard guard(painter);
    const PDFComponentPainter::DirectionGuard directionGuard(painter, state);
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setClipRect(rect, Qt::IntersectClip);

    // The fill: the current page (frame convert-prepare-scans: page 3), the hover
    if (row.isCurrent || state.isSelected())
    {
        PDFStylePainter::fill(painter, rect, PDFStylePainter::Radii(Helper::RADIUS), state.isHovered() ? Color::BgAccentSubtleHover : Color::BgAccentSubtle);
    }
    else if (state.isHovered())
    {
        PDFStylePainter::fill(painter, rect, PDFStylePainter::Radii(Helper::RADIUS), Color::BgHover);
    }

    // The check box (an action of the row)
    {
        const QStyle::State checkFlags = getActionFlags(option, index, CheckAction);
        PDFStylePainter::IndicatorState indicator;
        indicator.enabled = state.isEnabled();
        indicator.hover = indicator.enabled && checkFlags.testFlag(QStyle::State_MouseOver);
        indicator.pressed = indicator.enabled && checkFlags.testFlag(QStyle::State_Sunken);
        indicator.on = row.isChecked;
        PDFStylePainter::indicator(painter, getCheckBoxRect(rect, state.direction), PDFStylePainter::IndicatorKind::CheckBox, indicator);
    }

    // The tags from the trailing end (each at most a quarter of the row): warning, cropped, split, straightened
    struct Tag
    {
        bool isShown;
        QString text;
        QString iconName;
        PDFAccentHue hue;
    };
    const Tag tags[] = { { row.hasWarning, QString(), QStringLiteral("alert-triangle"), PDFAccentHue::Neutral },
                         { row.isCropped, QString(), QStringLiteral("crop"), PDFAccentHue::Red },
                         { row.isSplit, QString(), QStringLiteral("split-spread"), PDFAccentHue::Neutral },
                         { row.isStraightened, row.angleText, QStringLiteral("deskew"), PDFAccentHue::Neutral } };

    const qreal textLeft = rect.left() + Helper::PADDING + Helper::CHECK_BOX + Helper::GAP;
    qreal tagRight = rect.right() - Helper::PADDING;
    for (const Tag& tag : tags)
    {
        if (!tag.isShown)
        {
            continue;
        }

        PDFComponentPainter::StatusBadge badge;
        badge.text = tag.text;
        badge.iconName = tag.iconName;
        badge.hue = tag.hue;
        const QSize size = PDFComponentPainter::getStatusBadgeSize(badge);
        const qreal width = qMin<qreal>(size.width(), rect.width() / 4.0);
        if (tagRight - width < textLeft)
        {
            break;
        }
        const QRectF tagRect(tagRight - width, rect.top() + (rect.height() - size.height()) / 2.0, width, size.height());
        PDFComponentPainter::paintStatusBadge(painter, state.visualRect(rect, tagRect), badge, state);
        tagRight = tagRect.left() - Helper::TAG_GAP;
    }

    // The title in the place left
    const QRectF titleRect(textLeft, rect.top(), qMax<qreal>(0.0, tagRight - textLeft), rect.height());
    const Color titleColor = row.isCurrent ? Color::TextAccent : Color::TextPrimary;
    PDFComponentPainter::drawElidedText(painter, state, state.visualRect(rect, titleRect), row.title, PDFThemeFonts::getFont(PDFThemeFonts::Role::Body),
                                        state.isEnabled() ? titleColor : Color::TextDisabled);

    if (state.hasFocusRing())
    {
        PDFComponentPainter::paintFocusRingInside(painter, rect, PDFStylePainter::Radii(Helper::RADIUS));
    }
}

QSize PDFAppPreparePageDelegate::getItemSize(const QStyleOptionViewItem& option, const QModelIndex& index, int width) const
{
    Q_UNUSED(option);
    Q_UNUSED(index);
    return QSize(width > 0 ? width : 260, ROW_HEIGHT);
}

// -------------------------------------------------------------------------
// PDFAppPreparePagesPanel
// -------------------------------------------------------------------------

PDFAppPreparePagesPanel::PDFAppPreparePagesPanel(PDFAppToolGUIPrepareScans* gui, QWidget* parent) :
    BaseClass(parent),
    m_gui(gui)
{
    setObjectName(QLatin1String(PDFAppToolGUIPrepareScans::ZONE_PAGES));

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    // The header "Pages" with the counts
    m_header = new PDFAppToolPanelHeader(tr("Pages"), QString(), this);
    m_header->setObjectName(QStringLiteral("preparePagesHeader"));
    layout->addWidget(m_header);

    // All / None / Invert (Secondary)
    QWidget* buttonRow = new QWidget(this);
    QHBoxLayout* buttonLayout = new QHBoxLayout(buttonRow);
    buttonLayout->setContentsMargins(0, 0, 0, 0);
    buttonLayout->setSpacing(6);
    m_allButton = new QPushButton(tr("All"), buttonRow);
    m_allButton->setObjectName(QStringLiteral("preparePagesAll"));
    m_allButton->setAccessibleName(tr("Check all pages"));
    m_noneButton = new QPushButton(tr("None"), buttonRow);
    m_noneButton->setObjectName(QStringLiteral("preparePagesNone"));
    m_noneButton->setAccessibleName(tr("Uncheck all pages"));
    m_invertButton = new QPushButton(tr("Invert"), buttonRow);
    m_invertButton->setObjectName(QStringLiteral("preparePagesInvert"));
    m_invertButton->setAccessibleName(tr("Invert the checked pages"));
    for (QPushButton* button : { m_allButton.data(), m_noneButton.data(), m_invertButton.data() })
    {
        button->setToolTip(button->accessibleName());
        buttonLayout->addWidget(button);
    }
    buttonLayout->addStretch(1);
    layout->addWidget(buttonRow);

    // The filter list and the threshold of its skew (frame -menus, page filter)
    QWidget* filterRow = new QWidget(this);
    QHBoxLayout* filterLayout = new QHBoxLayout(filterRow);
    filterLayout->setContentsMargins(0, 0, 0, 0);
    filterLayout->setSpacing(6);
    m_filter = new PDFAppOcrChoiceBox(QStringLiteral("preparePagesFilter"), 280, filterRow);
    m_filter->setChoices({ PDFAppOcrChoice{ int(PDFAppPreparePageListModel::Filter::All), tr("All pages"), QString(), QStringLiteral("pages"), QString() },
                           PDFAppOcrChoice{ int(PDFAppPreparePageListModel::Filter::Changed), tr("Pages with changes"), QString(), QStringLiteral("edit"), QString() },
                           PDFAppOcrChoice{ int(PDFAppPreparePageListModel::Filter::Skew), PDFAppPrepareListTexts::getSkewFilterText(0.5),
                                            tr("Threshold in the field next to the list"), QStringLiteral("deskew"), QString() },
                           PDFAppOcrChoice{ int(PDFAppPreparePageListModel::Filter::Warnings), tr("Pages with warnings"), QString(), QStringLiteral("alert-triangle"), QString() } });
    m_filter->setValue(int(PDFAppPreparePageListModel::Filter::All));
    m_filter->setAccessibleName(tr("Page filter"));
    filterLayout->addWidget(m_filter, 1);

    m_threshold = new PDFDoubleSpinBox(filterRow);
    m_threshold->setObjectName(QStringLiteral("preparePagesThreshold"));
    m_threshold->setRange(0.0, PDFScanPreparation::MaximumDeskewAngle);
    m_threshold->setDecimals(2);
    m_threshold->setSingleStep(0.1);
    m_threshold->setKeyboardTracking(false);
    m_threshold->setTrailingZerosHidden(true);
    m_threshold->setDisplaySuffix(QStringLiteral("°"));
    m_threshold->setLocale(PDFAppLocale::getUiLocale());
    m_threshold->setValue(0.5);
    m_threshold->setAccessibleName(tr("Skew threshold"));
    m_threshold->setFixedWidth(88);
    filterLayout->addWidget(m_threshold);
    layout->addWidget(filterRow);

    // The list of the pages: the view of Recognize Text (Space checks the selected rows)
    m_model = new PDFAppPreparePageListModel(gui, this);
    PDFAppOcrPageListView* view = new PDFAppOcrPageListView(this);
    view->setObjectName(QStringLiteral("preparePagesList"));
    view->setAccessibleName(tr("Pages"));
    view->setModel(m_model);
    view->setSelectionMode(QAbstractItemView::SingleSelection);
    view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    view->setUniformItemSizes(true);
    view->setItemDelegate(new PDFAppPreparePageDelegate(view));
    layout->addWidget(view, 1);
    m_view = view;

    // The legend of the tags and the keys
    m_legend = new PDFLabel(PDFAppPrepareListTexts::getLegendText(), PDFThemeFonts::Role::CaptionRegular, PDFThemeColors::TextSecondary, this);
    m_legend->setObjectName(QStringLiteral("preparePagesLegend"));
    m_legend->setTextFormat(Qt::PlainText);
    m_legend->setWordWrap(true);
    layout->addWidget(m_legend);

    // The controls are children: plain connections
    connect(m_allButton.data(), &QPushButton::clicked, this, &PDFAppPreparePagesPanel::onAllClicked);
    connect(m_noneButton.data(), &QPushButton::clicked, this, &PDFAppPreparePagesPanel::onNoneClicked);
    connect(m_invertButton.data(), &QPushButton::clicked, this, &PDFAppPreparePagesPanel::onInvertClicked);
    connect(m_filter.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppPreparePagesPanel::onFilterChosen);
    connect(m_threshold.data(), &PDFDoubleSpinBox::valueEntered, this, &PDFAppPreparePagesPanel::onThresholdEntered);
    connect(view, &PDFAppOcrPageListView::checkToggleRequested, this, &PDFAppPreparePagesPanel::onCheckToggleRequested);

    // The choice of a row shows another page: from the event loop (the relay is a child)
    PDFAppItemViewSignalRelay* relay = new PDFAppItemViewSignalRelay(view, this);
    connect(relay, &PDFAppItemViewSignalRelay::currentChanged, this, &PDFAppPreparePagesPanel::onCurrentRowChanged);
    connect(m_model, &QAbstractItemModel::modelReset, this, &PDFAppPreparePagesPanel::onCurrentPageChanged);

    // The GUI and the session are outside of the subtree
    if (gui)
    {
        PDFDeferredDeletion::connect(gui, &PDFAppToolGUIPrepareScans::currentPageChanged, this, &PDFAppPreparePagesPanel::onCurrentPageChanged);
        PDFDeferredDeletion::connect(gui, &PDFAppToolGUIPrepareScans::detectionStateChanged, this, &PDFAppPreparePagesPanel::onStateChanged);
        if (PDFScanPreparationSession* session = gui->getSession())
        {
            PDFDeferredDeletion::connect(session, &PDFScanPreparationSession::revisionChanged, this, &PDFAppPreparePagesPanel::onStateChanged);
            PDFDeferredDeletion::connect(session, &PDFScanPreparationSession::pageChanged, this, &PDFAppPreparePagesPanel::onStateChanged);
            PDFDeferredDeletion::connect(session, &PDFScanPreparationSession::pagesChanged, this, &PDFAppPreparePagesPanel::onStateChanged);
        }
    }

    updateHeader();
    selectCurrentPage();
}

PDFAppPreparePagesPanel::~PDFAppPreparePagesPanel()
{

}

std::vector<PDFAppPreparePageListModel::Filter> PDFAppPreparePagesPanel::getFilters()
{
    using Filter = PDFAppPreparePageListModel::Filter;
    return { Filter::All, Filter::Changed, Filter::Skew, Filter::Warnings };
}

void PDFAppPreparePagesPanel::updateHeader()
{
    const PDFScanPreparationSession* session = m_gui && !PDFDeferredDeletion::isRetired(this) ? m_gui->getSession() : nullptr;
    if (!session || !m_header)
    {
        return;
    }

    // The kept counts of the session (never a walk over the pages); the page count of the session before its forecast
    const PDFScanPreparationForecast forecast = session->getForecast();
    const int pages = forecast.outcome.isDone() ? forecast.sourcePages : int(qBound(PDFInteger(0), session->getPageCount(), PDFInteger(std::numeric_limits<int>::max())));
    const int checked = forecast.outcome.isDone() ? forecast.checkedPages : 0;
    const int changed = forecast.outcome.isDone() ? forecast.changedPages : 0;
    m_header->setTexts(tr("Pages"), PDFAppPrepareListTexts::getHeaderText(pages, checked, changed, m_gui ? m_gui->isOwnRunActive() : session->isDetecting()));
}

void PDFAppPreparePagesPanel::selectCurrentPage()
{
    PDFAppOcrPageListView* view = m_view.data();
    if (!view || !m_gui)
    {
        return;
    }

    const QModelIndex currentIndex = m_model->getIndex(m_gui->getCurrentPage());
    if (currentIndex.isValid() && view->currentIndex() != currentIndex)
    {
        // The current row follows the page (the relay reports it from the event loop: the same page, nothing changes)
        view->setCurrentIndex(currentIndex);
        view->scrollTo(currentIndex);
    }
}

void PDFAppPreparePagesPanel::showOutcome(const PDFOCRPartOutcome& outcome)
{
    if (m_gui && !outcome.isDone())
    {
        // The last call
        m_gui->showMessage(outcome.reason);
    }
}

void PDFAppPreparePagesPanel::onAllClicked()
{
    PDFScanPreparationSession* session = m_gui ? m_gui->getSession() : nullptr;
    if (!session)
    {
        return;
    }

    // Bounded by the pages
    std::set<PDFInteger> pages;
    for (PDFInteger pageIndex = 0; pageIndex < session->getPageCount(); ++pageIndex)
    {
        pages.insert(pages.end(), pageIndex);
    }

    QPointer<PDFAppPreparePagesPanel> self(this);
    const PDFOCRPartOutcome outcome = session->setCheckedPages(pages);
    if (self)
    {
        showOutcome(outcome);
    }
}

void PDFAppPreparePagesPanel::onNoneClicked()
{
    PDFScanPreparationSession* session = m_gui ? m_gui->getSession() : nullptr;
    if (!session)
    {
        return;
    }

    QPointer<PDFAppPreparePagesPanel> self(this);
    const PDFOCRPartOutcome outcome = session->setCheckedPages({ });
    if (self)
    {
        showOutcome(outcome);
    }
}

void PDFAppPreparePagesPanel::onInvertClicked()
{
    PDFScanPreparationSession* session = m_gui ? m_gui->getSession() : nullptr;
    if (!session)
    {
        return;
    }

    // Bounded by the pages
    const std::set<PDFInteger> checked = session->getCheckedPages();
    std::set<PDFInteger> pages;
    for (PDFInteger pageIndex = 0; pageIndex < session->getPageCount(); ++pageIndex)
    {
        if (!checked.count(pageIndex))
        {
            pages.insert(pages.end(), pageIndex);
        }
    }

    QPointer<PDFAppPreparePagesPanel> self(this);
    const PDFOCRPartOutcome outcome = session->setCheckedPages(pages);
    if (self)
    {
        showOutcome(outcome);
    }
}

void PDFAppPreparePagesPanel::onFilterChosen(int value)
{
    // The slot of the list (its activated signal): the rows change after Qt has finished with the list
    const double threshold = m_threshold ? m_threshold->value() : 0.5;
    m_model->setFilter(PDFAppPreparePageListModel::Filter(value), threshold);
}

void PDFAppPreparePagesPanel::onThresholdEntered(double value)
{
    // R13c-9: the item of the filter says the threshold it filters by (no signal of the list)
    if (PDFAppOcrChoiceBox* filter = m_filter.data())
    {
        const int index = filter->findValue(int(PDFAppPreparePageListModel::Filter::Skew));
        if (index >= 0)
        {
            filter->setItemText(index, PDFAppPrepareListTexts::getSkewFilterText(value));
        }
    }
    m_model->setFilter(m_model->getFilter(), value);
}

void PDFAppPreparePagesPanel::onCurrentRowChanged()
{
    PDFAppOcrPageListView* view = m_view.data();
    if (!view || !m_gui || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const PDFInteger pageIndex = m_model->getPageIndex(view->currentIndex());
    if (pageIndex >= 0)
    {
        // The last call: the other parts follow the page
        m_gui->setCurrentPage(pageIndex);
    }
}

void PDFAppPreparePagesPanel::onCheckToggleRequested()
{
    PDFAppOcrPageListView* view = m_view.data();
    if (!view || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Space: the current row toggles its check
    const PDFInteger pageIndex = m_model->getPageIndex(view->currentIndex());
    const PDFScanPreparationSession* session = m_gui ? m_gui->getSession() : nullptr;
    if (pageIndex < 0 || !session)
    {
        return;
    }

    QPointer<PDFAppPreparePagesPanel> self(this);
    const PDFOCRPartOutcome outcome = m_model->setPagesChecked({ pageIndex }, !session->isPageChecked(pageIndex));
    if (self)
    {
        showOutcome(outcome);
    }
}

void PDFAppPreparePagesPanel::onStateChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        updateHeader();
    }
}

void PDFAppPreparePagesPanel::onCurrentPageChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        selectCurrentPage();
    }
}

}   // namespace pdf

#include "moc_pdfapppreparelist.cpp"
