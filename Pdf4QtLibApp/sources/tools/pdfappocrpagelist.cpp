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

#include "pdfappocrpagelist.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfapplocale.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrpagemenu.h"
#include "pdfappocrpagesettings.h"
#include "pdfappocrworkspace.h"
#include "pdfcomponentdelegates.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrpagepass.h"
#include "pdfocrregionedits.h"
#include "pdfocrreviewcursor.h"

#include <QItemSelectionModel>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>
#include <limits>

namespace pdf
{

/// Helpers of the page list
class PDFAppOcrPageListHelper
{
public:
    PDFAppOcrPageListHelper() = delete;

    static int toRowCount(PDFInteger count)
    {
        return int(qBound(PDFInteger(0), count, PDFInteger(std::numeric_limits<int>::max())));
    }

    static bool isRunning(PDFOCRActivity activity)
    {
        return activity == PDFOCRActivity::Preparing || activity == PDFOCRActivity::Recognizing || activity == PDFOCRActivity::Stopping;
    }

    /// A result, which needs the attention of the user (frames 50 - 57: without text, failed, outdated)
    static bool needsAttention(const PDFOCRPageFacts& facts)
    {
        switch (facts.state)
        {
            case PDFOCRPageState::NoText:
            case PDFOCRPageState::Error:
            case PDFOCRPageState::Canceled:
            case PDFOCRPageState::Stale:
            case PDFOCRPageState::Skipped:
                return true;

            default:
                break;
        }
        return facts.match == PDFOCRDocumentState::ResultMatch::Changed;
    }
};

// -------------------------------------------------------------------------
// PDFAppOcrPageListModel
// -------------------------------------------------------------------------

PDFAppOcrPageListModel::PDFAppOcrPageListModel(PDFAppOcrWorkspace* workspace, QObject* parent) :
    BaseClass(parent),
    m_workspace(workspace)
{
    if (PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr)
    {
        // The state, the page pass and the workspace are outside of the subtree of the model
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFAppOcrPageListModel::onRevisionChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pageChanged, this, &PDFAppOcrPageListModel::onStatePageChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pagesChanged, this, &PDFAppOcrPageListModel::onStatePagesChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::checkedPagesChanged, this, &PDFAppOcrPageListModel::onPagesChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pagesInWorkChanged, this, &PDFAppOcrPageListModel::onPagesChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::phaseChanged, this, &PDFAppOcrPageListModel::onPagesChanged);
        if (PDFOCRPagePass* pagePass = workspace->getPagePass())
        {
            PDFDeferredDeletion::connect(pagePass, &PDFOCRPagePass::pageReady, this, &PDFAppOcrPageListModel::onPageChanged);
            PDFDeferredDeletion::connect(pagePass, &PDFOCRPagePass::thumbnailReady, this, &PDFAppOcrPageListModel::onPageChanged);
        }
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::changed, this, &PDFAppOcrPageListModel::onWorkspaceChanged);
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::currentPageChanged, this, &PDFAppOcrPageListModel::onCurrentPageChanged);

        // Stage O3: the percent of the pages in work (frame 50) and the words to review of the rows (the counts of the
        // cursor: a change of the criteria of the review counts every page again, queued once per turn)
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::runProgressChanged, this, &PDFAppOcrPageListModel::onRunProgressChanged);
        if (PDFOCRReviewCursor* cursor = workspace->getReviewCursor())
        {
            PDFDeferredDeletion::connect(cursor, &PDFOCRReviewCursor::reviewChanged, this, &PDFAppOcrPageListModel::onPagesChanged);
        }

        m_pageCount = state->getPageCount();
        m_currentPage = workspace->getCurrentPage();
        if (PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::PageSelection))
        {
            m_listFilter = state->getSessionData<PDFAppOcrPageSelectionData>().listFilter;
        }
        updateFacts();
        m_rows = computeRows();
        m_isFiltered = m_listFilter != PDFAppOcrPageSelectionData::ListFilter::All;
        m_rowCount = m_isFiltered ? PDFAppOcrPageListHelper::toRowCount(PDFInteger(m_rows.size())) : PDFAppOcrPageListHelper::toRowCount(m_pageCount);
    }
}

PDFAppOcrPageListModel::~PDFAppOcrPageListModel()
{

}

int PDFAppOcrPageListModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : m_rowCount;
}

QVariant PDFAppOcrPageListModel::data(const QModelIndex& index, int role) const
{
    const PDFInteger pageIndex = getPageIndex(index);
    if (pageIndex < 0 || index.column() != 0)
    {
        return QVariant();
    }

    const bool hasDetails = PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::PageDetails);
    switch (role)
    {
        case Qt::DisplayRole:
            return getPageText(pageIndex);

        case Qt::AccessibleTextRole:
            return hasDetails ? getRow(pageIndex).accessibleText : getPageText(pageIndex);

        case PageIndexRole:
            return qlonglong(pageIndex);

        case RowRole:
            return hasDetails ? QVariant::fromValue(getRow(pageIndex)) : QVariant();

        case Qt::CheckStateRole:
        {
            if (!hasDetails || !m_workspace)
            {
                return QVariant();
            }
            const bool isChecked = m_workspace->getState()->getCheckedPages().count(pageIndex) > 0;
            return int(isChecked ? Qt::Checked : Qt::Unchecked);
        }

        case Qt::ToolTipRole:
            return hasDetails ? getRow(pageIndex).toolTip : QVariant();

        case PDFComponentRoles::PixmapRole:
        {
            // The thumbnail the page pass has (only the visible pages are asked for); none = the placeholder
            const PDFOCRPagePass* pagePass = hasDetails && m_workspace ? m_workspace->getPagePass() : nullptr;
            const QImage thumbnail = pagePass ? pagePass->getThumbnail(pageIndex) : QImage();
            return thumbnail.isNull() ? QVariant() : QVariant(thumbnail);
        }

        default:
            break;
    }
    return QVariant();
}

bool PDFAppOcrPageListModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
    const PDFInteger pageIndex = getPageIndex(index);
    if (role != Qt::CheckStateRole || pageIndex < 0 || !isPageCheckable(pageIndex))
    {
        return false;
    }

    // A check state or a bool (the toggle of a row)
    const bool isChecked = value.typeId() == QMetaType::Bool ? value.toBool() : value.toInt() == int(Qt::Checked);
    setPagesChecked({ pageIndex }, isChecked);
    return true;
}

Qt::ItemFlags PDFAppOcrPageListModel::flags(const QModelIndex& index) const
{
    const PDFInteger pageIndex = getPageIndex(index);
    if (pageIndex < 0)
    {
        return Qt::NoItemFlags;
    }

    Qt::ItemFlags result = Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemNeverHasChildren;
    if (PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::PageDetails) && isPageCheckable(pageIndex))
    {
        result |= Qt::ItemIsUserCheckable;
    }
    return result;
}

QModelIndex PDFAppOcrPageListModel::getIndex(PDFInteger pageIndex) const
{
    if (!m_isFiltered)
    {
        return pageIndex >= 0 && pageIndex < m_rowCount ? index(int(pageIndex), 0) : QModelIndex();
    }

    // The rows of a filter are ascending: a binary search
    const auto it = std::lower_bound(m_rows.cbegin(), m_rows.cend(), pageIndex);
    if (it == m_rows.cend() || *it != pageIndex)
    {
        return QModelIndex();
    }
    const PDFInteger row = PDFInteger(std::distance(m_rows.cbegin(), it));
    return row < m_rowCount ? index(int(row), 0) : QModelIndex();
}

PDFInteger PDFAppOcrPageListModel::getPageIndex(const QModelIndex& index) const
{
    if (!index.isValid() || index.model() != this || index.row() < 0 || index.row() >= m_rowCount)
    {
        return -1;
    }
    return m_isFiltered ? m_rows[size_t(index.row())] : PDFInteger(index.row());
}

QString PDFAppOcrPageListModel::getPageText(PDFInteger pageIndex)
{
    // "Page 12" (frame convert-ocr, the title of a page row)
    return tr("Page %1").arg(PDFAppLocale::formatNumber(pageIndex + 1));
}

PDFAppOcrPageRow PDFAppOcrPageListModel::getRow(PDFInteger pageIndex) const
{
    ++m_rowReadCount;

    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr;
    const PDFOCRPagePass* pagePass = workspace ? workspace->getPagePass() : nullptr;
    if (!state || !pagePass || pageIndex < 0 || pageIndex >= m_pageCount)
    {
        PDFAppOcrPageRow row;
        row.pageIndex = pageIndex;
        row.title = getPageText(pageIndex);
        return row;
    }

    // One page: its facts, its result and its forecast (constant in the page count). Its words to review are the
    // count of the cursor of the review (not reviewed yet AND requiring a review - a corrected word is decided; the
    // counts are cached per page), never the facts of the pass
    PDFAppOcrPageRowInput input;
    input.facts = pagePass->getPageFacts(pageIndex, false);
    input.facts.pageIndex = pageIndex;
    if (const PDFOCRReviewCursor* cursor = workspace->getReviewCursor(); cursor && !workspace->isShutDown())
    {
        input.facts.reviewWordCount = int(qBound(qint64(0), cursor->getPageCounts(pageIndex).toReview, qint64(std::numeric_limits<int>::max())));
    }
    input.recognitionPercent = workspace->getPageRecognitionPercent(pageIndex);
    input.result = state->getSession()->getPage(pageIndex);
    if (const PDFOCRRunPagePlan* forecast = getForecast(pageIndex))
    {
        input.forecast = *forecast;
    }
    input.activity = state->getActivity();
    input.hasResults = state->hasResults();
    input.isInWork = state->isPageInWork(pageIndex);
    input.isChecked = state->getCheckedPages().count(pageIndex) > 0;
    input.isCurrent = workspace->getCurrentPage() == pageIndex;

    // Stage O4 (this one row): the regions of the record, the conflict the plan names, the own settings and the
    // perspective of the page (bounded by the regions of one page and the languages of the catalog)
    if (input.result)
    {
        for (const PDFOCRRegion& region : input.result->regions)
        {
            ++(region.type == PDFOCRRegionType::Exclude ? input.excludedRegions : input.recognizedRegions);
        }
    }
    input.hasRegionConflict = m_conflictPages.count(pageIndex) > 0;
    const PDFOCRRegionEdits edits(state);
    if (edits.isPageExceptionOn(pageIndex))
    {
        const PDFOCRPageSettings settings = edits.getPageSettings(pageIndex);
        const QStringList names = settings.languages ? PDFAppOcrPageSettingsTexts::getLanguageNames(workspace, *settings.languages) : QStringList();
        input.exceptionTag = PDFAppOcrPageSettingsTexts::getTagText(names, settings);
    }
    input.isPerspectiveCorrected = edits.getPerspective(pageIndex).has_value();
    return PDFAppOcrPageTexts::createRow(input);
}

void PDFAppOcrPageListModel::setPagesChecked(const std::vector<PDFInteger>& pages, bool isChecked)
{
    PDFOCRDocumentState* state = m_workspace ? m_workspace->getState() : nullptr;
    if (!state || m_workspace->isShutDown())
    {
        return;
    }

    // Bounded by the given pages
    std::set<PDFInteger> checkedPages = state->getCheckedPages();
    PDFInteger firstPage = -1;
    int count = 0;
    for (const PDFInteger pageIndex : pages)
    {
        if (!isPageCheckable(pageIndex))
        {
            continue;
        }
        if (isChecked)
        {
            checkedPages.insert(pageIndex);
        }
        else
        {
            checkedPages.erase(pageIndex);
        }
        firstPage = firstPage < 0 ? pageIndex : qMin(firstPage, pageIndex);
        ++count;
    }
    if (count == 0)
    {
        return;
    }

    // The state emits; its slots may run anything of the page, the hand change is told afterwards
    QPointer<PDFAppOcrPageListModel> self(this);
    state->setCheckedPages(std::move(checkedPages));
    if (self)
    {
        Q_EMIT checkedByHand(firstPage, count, isChecked);
    }
}

bool PDFAppOcrPageListModel::isPageCheckable(PDFInteger pageIndex) const
{
    const PDFOCRDocumentState* state = m_workspace && !m_workspace->isShutDown() ? m_workspace->getState() : nullptr;
    return state && pageIndex >= 0 && pageIndex < state->getPageCount() && !state->isPageInWork(pageIndex) && state->getActivity() != PDFOCRActivity::Applying;
}

const PDFOCRRunPagePlan* PDFAppOcrPageListModel::getForecast(PDFInteger pageIndex) const
{
    const auto it = m_forecast.find(pageIndex);
    return it != m_forecast.cend() ? &it->second : nullptr;
}

const std::vector<PDFInteger>& PDFAppOcrPageListModel::getChipPages(PDFAppOcrPageSelectionData::ListFilter filter) const
{
    const int index = qBound(0, int(filter), 3);
    return m_chipPages[index];
}

void PDFAppOcrPageListModel::setListFilter(PDFAppOcrPageSelectionData::ListFilter filter)
{
    if (m_listFilter == filter)
    {
        return;
    }
    m_listFilter = filter;
    updateRows();
}

void PDFAppOcrPageListModel::setVisibleRows(int firstRow, int lastRow, QSize thumbnailSize)
{
    // The pages of the visible rows (bounded by the rows the caller gives: the viewport)
    std::vector<PDFInteger> pages;
    if (firstRow >= 0 && lastRow >= firstRow)
    {
        const int last = qMin(lastRow, m_rowCount - 1);
        for (int row = qMax(0, firstRow); row <= last; ++row)
        {
            pages.push_back(m_isFiltered ? m_rows[size_t(row)] : PDFInteger(row));
        }
    }

    if (pages == m_visiblePages && thumbnailSize == m_thumbnailSize)
    {
        return;
    }
    m_visiblePages = std::move(pages);
    m_thumbnailSize = thumbnailSize;

    if (PDFOCRPagePass* pagePass = m_workspace && !m_workspace->isShutDown() ? m_workspace->getPagePass() : nullptr)
    {
        pagePass->setVisiblePages(m_visiblePages, m_thumbnailSize);
    }
}

void PDFAppOcrPageListModel::updateFacts()
{
    using Filter = PDFAppOcrPageSelectionData::ListFilter;

    PDFAppOcrWorkspace* workspace = m_workspace.data();
    PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr;
    const PDFOCRPagePass* pagePass = workspace ? workspace->getPagePass() : nullptr;
    if (!state || !pagePass || workspace->isShutDown())
    {
        return;
    }

    // The forecast: the kept plan of the checked pages of the workspace - the one planning of the
    // tool (W03), the plan the confirm button starts; nothing is planned here (bounded by its pages)
    std::map<PDFInteger, PDFOCRRunPagePlan> forecast;
    std::vector<PDFInteger> skipped;
    std::set<PDFInteger> conflictPages;
    if (m_pageCount > 0)
    {
        const PDFOCRRunPlan& plan = workspace->getRunPlan();
        for (const PDFOCRRunPagePlan& pagePlan : plan.pages)
        {
            if (pagePlan.pageIndex < 0 || pagePlan.pageIndex >= m_pageCount)
            {
                continue;
            }
            if (pagePlan.outcome == PDFOCRRunPagePlan::Outcome::Skip || pagePlan.isResolutionReduced || pagePlan.isRegionOverText)
            {
                forecast[pagePlan.pageIndex] = pagePlan;
            }
            if (pagePlan.outcome == PDFOCRRunPagePlan::Outcome::Skip)
            {
                skipped.push_back(pagePlan.pageIndex);
            }
        }
        std::sort(skipped.begin(), skipped.end());
        skipped.erase(std::unique(skipped.begin(), skipped.end()), skipped.end());

        // Stage O4: the pages with overlapping regions (frame 45; bounded by the conflicts of the plan, one per page)
        for (const std::pair<PDFInteger, QString>& conflict : plan.regionConflicts)
        {
            if (conflict.first >= 0 && conflict.first < m_pageCount)
            {
                conflictPages.insert(conflict.first);
            }
        }
    }

    // The results: done and attention, kept between the updates - only the result pages the state
    // changed since the last update are read (R11a-4: a review command changes one page), and of a
    // page only its state and its match, never its words; the failed pages and the pages to review
    // by the rules of the helper selections of the page pass (PG08)
    std::vector<PDFInteger> readPages;
    if (m_areAllResultsOld)
    {
        m_donePages.clear();
        m_resultAttentionPages.clear();
        readPages.assign(state->getResultPages().cbegin(), state->getResultPages().cend());
    }
    else
    {
        readPages.assign(m_oldResultPages.cbegin(), m_oldResultPages.cend());
    }
    m_areAllResultsOld = false;
    m_oldResultPages.clear();
    for (const PDFInteger pageIndex : readPages)
    {
        ++m_factsPageReadCount;
        m_donePages.erase(pageIndex);
        m_resultAttentionPages.erase(pageIndex);
        const PDFOCRPageResult* result = state->getSession()->getPage(pageIndex);
        if (!result || state->getResultPages().count(pageIndex) == 0)
        {
            continue;
        }

        PDFOCRPageFacts facts;
        facts.pageIndex = pageIndex;
        facts.state = result->state;
        facts.match = state->getResultMatch(pageIndex);
        if (facts.state == PDFOCRPageState::Done || facts.state == PDFOCRPageState::NoText)
        {
            m_donePages.insert(pageIndex);
        }
        if (PDFAppOcrPageListHelper::needsAttention(facts))
        {
            m_resultAttentionPages.insert(pageIndex);
        }
    }
    std::set<PDFInteger> attention(skipped.cbegin(), skipped.cend());
    attention.insert(m_resultAttentionPages.cbegin(), m_resultAttentionPages.cend());
    attention.insert(conflictPages.cbegin(), conflictPages.cend());
    const int done = int(m_donePages.size());
    for (const PDFInteger pageIndex : pagePass->select(PDFOCRPagePass::Selection::WithErrors))
    {
        if (pageIndex >= 0 && pageIndex < m_pageCount)
        {
            attention.insert(pageIndex);
        }
    }
    // The pages with a word to review by the rule of the cursor of the review (its ordered set of pages, cached)
    std::vector<PDFInteger> toReview;
    const PDFOCRReviewCursor* cursor = workspace->getReviewCursor();
    for (const PDFInteger pageIndex : cursor ? cursor->getPages(PDFOCRReviewFilter::ToReview) : std::vector<PDFInteger>())
    {
        if (pageIndex >= 0 && pageIndex < m_pageCount)
        {
            toReview.push_back(pageIndex);
        }
    }

    Counts counts;
    counts.skipped = int(skipped.size());
    counts.attention = int(attention.size());
    counts.toReview = int(toReview.size());
    counts.done = done;

    std::vector<PDFInteger> attentionPages(attention.cbegin(), attention.cend());
    const bool isChanged = counts != m_counts || skipped != m_chipPages[int(Filter::Skipped)] || attentionPages != m_chipPages[int(Filter::Attention)] ||
                           toReview != m_chipPages[int(Filter::ToReview)];
    const bool isForecastChanged = forecast.size() != m_forecast.size() ||
                                   !std::equal(forecast.cbegin(), forecast.cend(), m_forecast.cbegin(),
                                               PDFAppOcrPageListModel::isSameForecast) ||
                                   conflictPages != m_conflictPages;

    m_forecast = std::move(forecast);
    m_conflictPages = std::move(conflictPages);
    m_counts = counts;
    m_chipPages[int(Filter::Skipped)] = std::move(skipped);
    m_chipPages[int(Filter::Attention)] = std::move(attentionPages);
    m_chipPages[int(Filter::ToReview)] = std::move(toReview);

    QPointer<PDFAppOcrPageListModel> self(this);
    updateRows();
    if (!self)
    {
        return;
    }
    if (isForecastChanged)
    {
        emitAllChanged();
    }
    if (isChanged && self)
    {
        Q_EMIT countsChanged();
    }
}

bool PDFAppOcrPageListModel::isSameForecast(const std::pair<const PDFInteger, PDFOCRRunPagePlan>& left, const std::pair<const PDFInteger, PDFOCRRunPagePlan>& right)
{
    return left.first == right.first && left.second.outcome == right.second.outcome && left.second.skipReason == right.second.skipReason &&
           left.second.isResolutionReduced == right.second.isResolutionReduced && left.second.usedDpi == right.second.usedDpi &&
           left.second.requestedDpi == right.second.requestedDpi && left.second.isRegionOverText == right.second.isRegionOverText;
}

std::vector<PDFInteger> PDFAppOcrPageListModel::computeRows() const
{
    if (m_listFilter == PDFAppOcrPageSelectionData::ListFilter::All)
    {
        return std::vector<PDFInteger>();
    }
    return getChipPages(m_listFilter);
}

void PDFAppOcrPageListModel::updateRows()
{
    const bool isFiltered = m_listFilter != PDFAppOcrPageSelectionData::ListFilter::All;
    std::vector<PDFInteger> rows = computeRows();
    const int rowCount = isFiltered ? PDFAppOcrPageListHelper::toRowCount(PDFInteger(rows.size())) : PDFAppOcrPageListHelper::toRowCount(m_pageCount);
    if (isFiltered == m_isFiltered && rowCount == m_rowCount && rows == m_rows)
    {
        return;
    }

    // Other rows: everything a view has read is old
    beginResetModel();
    m_isFiltered = isFiltered;
    m_rows = std::move(rows);
    m_rowCount = rowCount;
    endResetModel();
}

void PDFAppOcrPageListModel::emitAllChanged()
{
    if (m_rowCount > 0)
    {
        Q_EMIT dataChanged(index(0, 0), index(m_rowCount - 1, 0));
    }
}

void PDFAppOcrPageListModel::onRevisionChanged()
{
    const PDFOCRDocumentState* state = m_workspace ? m_workspace->getState() : nullptr;

    // The rows are the pages of the new revision: everything a view has read is old; the facts of the
    // old revision are dropped (the chips are computed again)
    beginResetModel();
    m_pageCount = state ? state->getPageCount() : 0;
    m_currentPage = m_workspace ? m_workspace->getCurrentPage() : -1;
    m_forecast.clear();
    m_conflictPages.clear();
    for (std::vector<PDFInteger>& pages : m_chipPages)
    {
        pages.clear();
    }
    m_counts = Counts();
    m_visiblePages.clear();
    m_areAllResultsOld = true;
    m_oldResultPages.clear();
    m_isFiltered = m_listFilter != PDFAppOcrPageSelectionData::ListFilter::All;
    m_rows.clear();
    m_rowCount = m_isFiltered ? 0 : PDFAppOcrPageListHelper::toRowCount(m_pageCount);
    endResetModel();

    updateFacts();
}

void PDFAppOcrPageListModel::onPageChanged(qint64 pageIndex)
{
    const QModelIndex changedIndex = getIndex(pageIndex);
    if (changedIndex.isValid())
    {
        Q_EMIT dataChanged(changedIndex, changedIndex);
    }
}

void PDFAppOcrPageListModel::onPagesChanged()
{
    emitAllChanged();
}

void PDFAppOcrPageListModel::onStatePageChanged(qint64 pageIndex)
{
    // The facts of the page are read again at the next update
    if (!m_areAllResultsOld && pageIndex >= 0)
    {
        m_oldResultPages.insert(PDFInteger(pageIndex));
    }
    onPageChanged(pageIndex);
}

void PDFAppOcrPageListModel::onStatePagesChanged()
{
    // The results moved between the pages: every result page is read again at the next update
    m_areAllResultsOld = true;
    m_oldResultPages.clear();
    onPagesChanged();
}

void PDFAppOcrPageListModel::onCurrentPageChanged()
{
    // The title of the current page has the accent color: its old and its new row
    const PDFInteger oldPage = m_currentPage;
    m_currentPage = m_workspace ? m_workspace->getCurrentPage() : -1;

    QPointer<PDFAppOcrPageListModel> self(this);
    onPageChanged(oldPage);
    if (self)
    {
        onPageChanged(m_currentPage);
    }
}

void PDFAppOcrPageListModel::onWorkspaceChanged()
{
    // At most once per turn of the event loop (the workspace queues its changed())
    updateFacts();
}

void PDFAppOcrPageListModel::onRunProgressChanged()
{
    // The rows of the pages in work show their percent (bounded by the pages in work: one per worker)
    const PDFOCRDocumentState* state = m_workspace && !m_workspace->isShutDown() ? m_workspace->getState() : nullptr;
    if (!state)
    {
        return;
    }

    QPointer<PDFAppOcrPageListModel> self(this);
    for (const PDFInteger pageIndex : state->getPagesInWork())
    {
        if (!self)
        {
            return;
        }
        onPageChanged(pageIndex);
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrPageListPart
// -------------------------------------------------------------------------

PDFAppOcrPageListPart::PDFAppOcrPageListPart(PDFAppOcrWorkspace* workspace, QWidget* parent) :
    BaseClass(parent),
    m_workspace(workspace)
{
    setObjectName(QStringLiteral("ocrLeftPanel"));

    // The list fills the side panel (PDFAppToolSidePanel::setContent reads the vertical stretch)
    QSizePolicy policy = sizePolicy();
    policy.setVerticalPolicy(QSizePolicy::Expanding);
    policy.setVerticalStretch(1);
    setSizePolicy(policy);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // The place of the page selection (stage O2)
    QWidget* selectionSlot = new QWidget(this);
    selectionSlot->setObjectName(QStringLiteral("ocrPageSelection"));
    QVBoxLayout* selectionLayout = new QVBoxLayout(selectionSlot);
    selectionLayout->setContentsMargins(0, 0, 0, 0);
    selectionLayout->setSpacing(0);
    layout->addWidget(selectionSlot);
    m_selectionSlot = selectionSlot;
    PDFAppOcrFeatures::apply(selectionSlot, PDFAppOcrFeature::PageSelection);

    m_model = new PDFAppOcrPageListModel(workspace, this);

    // O2: the rows of PDFAppOcrPageDelegate, several rows selected as in an item view
    const bool hasDetails = PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::PageDetails);
    PDFAppOcrPageListView* view = new PDFAppOcrPageListView(this);
    view->setObjectName(QStringLiteral("ocrPageList"));
    view->setAccessibleName(tr("Pages"));
    view->setModel(m_model);
    view->setSelectionMode(hasDetails ? QAbstractItemView::ExtendedSelection : QAbstractItemView::SingleSelection);
    view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    view->setUniformItemSizes(true);
    view->setContextMenuPolicy(Qt::CustomContextMenu);
    if (hasDetails)
    {
        PDFAppOcrPageDelegate* delegate = new PDFAppOcrPageDelegate(view);
        view->setItemDelegate(delegate);
        m_delegate = delegate;
        connect(delegate, &PDFRowDelegate::actionTriggered, this, &PDFAppOcrPageListPart::onDelegateAction);
        connect(view, &PDFAppOcrPageListView::checkToggleRequested, this, &PDFAppOcrPageListPart::onCheckToggleRequested);
    }
    layout->addWidget(view, 1);
    m_view = view;
    PDFAppOcrFeatures::apply(view, PDFAppOcrFeature::PageList);

    // The place of the footer of the list (stage O2)
    QWidget* footerSlot = new QWidget(this);
    footerSlot->setObjectName(QStringLiteral("ocrPageListFooter"));
    QVBoxLayout* footerLayout = new QVBoxLayout(footerSlot);
    footerLayout->setContentsMargins(0, 0, 0, 0);
    footerLayout->setSpacing(0);
    layout->addWidget(footerSlot);
    m_footerSlot = footerSlot;
    PDFAppOcrFeatures::apply(footerSlot, PDFAppOcrFeature::PageSelection);

    if (PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::PageSelection))
    {
        // The footer (11): "3 of 48 pages will be skipped" under a chip (frame 9)
        PDFLabel* footer = new PDFLabel(QString(), PDFThemeFonts::Role::CaptionRegular, PDFThemeColors::TextSecondary, footerSlot);
        footer->setObjectName(QStringLiteral("ocrPageListFooterText"));
        footer->setTextFormat(Qt::PlainText);
        footer->setContentsMargins(10, 6, 10, 6);
        footer->setWordWrap(true);
        footerLayout->addWidget(footer);
        m_footer = footer;

        PDFAppOcrPageSelection* selection = new PDFAppOcrPageSelection(workspace, m_model, footer, selectionSlot);
        selectionLayout->addWidget(selection);
        m_selection = selection;
        connect(m_model, &PDFAppOcrPageListModel::checkedByHand, this, &PDFAppOcrPageListPart::onCheckedByHand);
    }

    // The choice of a row runs code of the application (the canvas shows another page): from the
    // event loop (the relay is a child of this part)
    PDFAppItemViewSignalRelay* relay = new PDFAppItemViewSignalRelay(view, this);
    connect(relay, &PDFAppItemViewSignalRelay::currentChanged, this, &PDFAppOcrPageListPart::onCurrentRowChanged);
    connect(relay, &PDFAppItemViewSignalRelay::selectionChanged, this, &PDFAppOcrPageListPart::onSelectionChanged);
    connect(view, &QWidget::customContextMenuRequested, this, &PDFAppOcrPageListPart::onContextMenuRequested);

    // A reset of the model: the view (connected first) has forgotten its current row and its selection
    connect(m_model, &QAbstractItemModel::modelReset, this, &PDFAppOcrPageListPart::onModelReset);
    m_shownRevision = workspace ? workspace->getState()->getRevision() : 0;

    // The visible rows ask for their thumbnails (once per turn of the event loop)
    connect(m_model, &QAbstractItemModel::modelReset, this, &PDFAppOcrPageListPart::onViewportChanged);
    connect(view->verticalScrollBar(), &QScrollBar::valueChanged, this, &PDFAppOcrPageListPart::onViewportChanged);

    if (workspace)
    {
        // The workspace is outside of the subtree of the part
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::currentPageChanged, this, &PDFAppOcrPageListPart::onCurrentPageChanged);
    }
    onCurrentPageChanged();
}

PDFAppOcrPageListPart::~PDFAppOcrPageListPart()
{

}

void PDFAppOcrPageListPart::registerPart()
{
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::PageList, true);

    // Stage O2: the page selection, the details of the rows and the entries of the row menu
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::PageSelection, true);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::PageDetails, true);
    PDFAppOcrPageMenu::registerContributions();
}

std::vector<PDFInteger> PDFAppOcrPageListPart::getSelectedPages() const
{
    std::vector<PDFInteger> pages;
    const PDFListView* view = m_view.data();
    const QItemSelectionModel* selectionModel = view ? view->selectionModel() : nullptr;
    if (!selectionModel)
    {
        return pages;
    }

    // Bounded by the rows of the model
    for (const QModelIndex& index : selectionModel->selectedIndexes())
    {
        const PDFInteger pageIndex = m_model->getPageIndex(index);
        if (pageIndex >= 0)
        {
            pages.push_back(pageIndex);
        }
    }
    std::sort(pages.begin(), pages.end());
    pages.erase(std::unique(pages.begin(), pages.end()), pages.end());
    return pages;
}

void PDFAppOcrPageListPart::commitPendingValues()
{
    if (PDFAppOcrPageSelection* selection = m_selection.data(); selection && !PDFDeferredDeletion::isRetired(this))
    {
        // The last call: the state emits
        selection->commitPendingValues();
    }
}

void PDFAppOcrPageListPart::resizeEvent(QResizeEvent* event)
{
    BaseClass::resizeEvent(event);
    onViewportChanged();
}

void PDFAppOcrPageListPart::showEvent(QShowEvent* event)
{
    BaseClass::showEvent(event);
    onViewportChanged();
}

void PDFAppOcrPageListPart::onCurrentRowChanged()
{
    // The state of the view of now (the relay reports once for more changes)
    PDFListView* view = m_view.data();
    if (!view || !m_workspace || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const PDFInteger pageIndex = m_model->getPageIndex(view->currentIndex());
    if (pageIndex >= 0)
    {
        // The last call: the slots of the other parts run
        m_workspace->setCurrentPage(pageIndex);
    }
}

void PDFAppOcrPageListPart::onSelectionChanged()
{
    // From the event loop (the relay): the selected rows are the pages of the mode Selected
    PDFAppOcrPageSelectionData* selectionData = PDFAppOcrPageSelection::getData(m_workspace.data());
    if (!selectionData || !m_view || PDFDeferredDeletion::isRetired(this) || m_workspace->isShutDown())
    {
        return;
    }

    // The selected rows, and the pages of the selection without a row now (a chip, the filtered rows: R10c-3) - a
    // Ctrl+click adds to the selection of the user, also when the list shows a part of it. Bounded by the pages of
    // the selection and the rows.
    std::vector<PDFInteger> pages = getSelectedPages();
    for (const PDFInteger pageIndex : selectionData->listSelection)
    {
        if (!m_model->getIndex(pageIndex).isValid())
        {
            pages.push_back(pageIndex);
        }
    }
    std::sort(pages.begin(), pages.end());
    pages.erase(std::unique(pages.begin(), pages.end()), pages.end());
    selectionData->listSelection = std::move(pages);
    if (PDFAppOcrPageSelection* selection = m_selection.data())
    {
        // The last call: the selection may check other pages
        selection->updateListSelection();
    }
}

void PDFAppOcrPageListPart::onCurrentPageChanged()
{
    PDFListView* view = m_view.data();
    if (!view || !m_workspace)
    {
        return;
    }

    const QModelIndex currentIndex = m_model->getIndex(m_workspace->getCurrentPage());
    if (currentIndex.isValid() && view->currentIndex() != currentIndex)
    {
        // The current row follows the page; the selection follows it as a click does
        view->setCurrentIndex(currentIndex);
        view->scrollTo(currentIndex);
    }
}

void PDFAppOcrPageListPart::onModelReset()
{
    PDFListView* view = m_view.data();
    const PDFOCRDocumentState* state = m_workspace ? m_workspace->getState() : nullptr;
    if (!view || !state || !view->selectionModel())
    {
        return;
    }

    // Every reset - the rows of a new revision (the selection of the list is kept by index, as the
    // mode Range keeps its checks), of a filter (a chip, the filtered pages changed): never a change
    // of the selection of the user (R10c-3). The current row is set without selecting it, the rows of
    // the selection of the list are selected again with the relay blocked, so the checks of the mode
    // Selected stay (they change only by the user) and the view shows them.
    m_shownRevision = state->getRevision();
    const QModelIndex currentIndex = m_model->getIndex(m_workspace->getCurrentPage());
    if (currentIndex.isValid() && view->currentIndex() != currentIndex)
    {
        view->selectionModel()->setCurrentIndex(currentIndex, QItemSelectionModel::NoUpdate);
        view->scrollTo(currentIndex);
    }
    reselectListSelection();
}

void PDFAppOcrPageListPart::reselectListSelection()
{
    PDFListView* view = m_view.data();
    QItemSelectionModel* selectionModel = view ? view->selectionModel() : nullptr;
    const PDFAppOcrPageSelectionData* selectionData = PDFAppOcrPageSelection::getData(m_workspace.data());
    if (!selectionModel || !selectionData)
    {
        return;
    }

    // The rows of the pages (bounded by the pages of the selection; a page without a row is skipped)
    QItemSelection rows;
    for (const PDFInteger pageIndex : selectionData->listSelection)
    {
        const QModelIndex index = m_model->getIndex(pageIndex);
        if (index.isValid())
        {
            rows.select(index, index);
        }
    }

    // The selection model tells nobody (neither the relay nor the view): the view is repainted here
    {
        const QSignalBlocker blocker(selectionModel);
        selectionModel->select(rows, QItemSelectionModel::ClearAndSelect);
    }
    view->viewport()->update();
}

void PDFAppOcrPageListPart::onContextMenuRequested(const QPoint& position)
{
    PDFListView* view = m_view.data();
    if (!view || !m_workspace || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const PDFInteger pageIndex = m_model->getPageIndex(view->indexAt(position));
    if (pageIndex < 0)
    {
        return;
    }

    // No contribution, no menu (the workspace owns the menu; nothing waits for it)
    PDFAppOcrMenuTarget target;
    target.pageIndex = pageIndex;
    m_workspace->openMenu(PDFAppOcrMenuPoint::PageRow, target, view->viewport()->mapToGlobal(position), this);
}

void PDFAppOcrPageListPart::onDelegateAction(const QModelIndex& index, int action)
{
    PDFListView* view = m_view.data();
    PDFAppOcrPageDelegate* delegate = m_delegate.data();
    if (action != PDFAppOcrPageDelegate::MoreAction || !view || !delegate || !m_workspace || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const PDFInteger pageIndex = m_model->getPageIndex(index);
    if (pageIndex < 0)
    {
        return;
    }

    // The "…" button of the row: the menu of the row under the button (frame 11), at its leading edge
    const QRect buttonRect = delegate->getActionRect(view, index, PDFAppOcrPageDelegate::MoreAction);
    const QPoint position(view->layoutDirection() == Qt::RightToLeft ? buttonRect.right() : buttonRect.left(), buttonRect.bottom());
    PDFAppOcrMenuTarget target;
    target.pageIndex = pageIndex;
    m_workspace->openMenu(PDFAppOcrMenuPoint::PageRow, target, view->viewport()->mapToGlobal(position), this);
}

void PDFAppOcrPageListPart::onCheckToggleRequested()
{
    PDFListView* view = m_view.data();
    if (!view || !m_workspace || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The selected rows (the current row without a selection) get the opposite of the current row's check
    std::vector<PDFInteger> pages = getSelectedPages();
    const PDFInteger currentPage = m_model->getPageIndex(view->currentIndex());
    if (pages.empty() && currentPage >= 0)
    {
        pages.push_back(currentPage);
    }
    if (pages.empty())
    {
        return;
    }

    const PDFInteger referencePage = currentPage >= 0 ? currentPage : pages.front();
    const bool isChecked = m_workspace->getState()->getCheckedPages().count(referencePage) == 0;

    // The last call: the state emits
    m_model->setPagesChecked(pages, isChecked);
}

void PDFAppOcrPageListPart::onCheckedByHand(qint64 firstPage, int count, bool isChecked)
{
    if (PDFAppOcrPageSelection* selection = m_selection.data())
    {
        selection->noteHandChange(firstPage, count, isChecked);
    }
}

void PDFAppOcrPageListPart::onViewportChanged()
{
    if (m_isVisibleRowsQueued || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Once per turn of the event loop however many scroll steps came
    m_isVisibleRowsQueued = true;
    QMetaObject::invokeMethod(this, &PDFAppOcrPageListPart::onVisibleRowsQueued, Qt::QueuedConnection);
}

void PDFAppOcrPageListPart::onVisibleRowsQueued()
{
    m_isVisibleRowsQueued = false;
    PDFListView* view = m_view.data();
    if (!view || !m_workspace || PDFDeferredDeletion::isRetired(this) || !PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::PageDetails))
    {
        return;
    }

    // The first and the last row in the viewport (bounded by the height of the viewport in steps of half
    // a row)
    const QRect viewport = view->viewport()->rect();
    const int step = PDFAppOcrPageDelegate::ROW_HEIGHT / 2;
    const int x = viewport.center().x();
    int firstRow = -1;
    int lastRow = -1;
    if (view->isVisible())
    {
        for (int y = viewport.top(); y <= viewport.bottom() && firstRow < 0; y += step)
        {
            firstRow = view->indexAt(QPoint(x, y)).row();
        }
        for (int y = viewport.bottom(); y >= viewport.top() && lastRow < 0; y -= step)
        {
            lastRow = view->indexAt(QPoint(x, y)).row();
        }
    }

    const qreal ratio = view->devicePixelRatioF();
    const QSize thumbnailSize(qCeil(PDFAppOcrPageDelegate::THUMBNAIL_WIDTH * ratio), qCeil(PDFAppOcrPageDelegate::THUMBNAIL_HEIGHT * ratio));
    m_model->setVisibleRows(firstRow, lastRow, firstRow >= 0 ? thumbnailSize : QSize());
}

}   // namespace pdf

#include "moc_pdfappocrpagelist.cpp"
