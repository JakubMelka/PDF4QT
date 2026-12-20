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

#include "pdfappocrreviewmodel.h"
#include "pdfapplocale.h"
#include "pdfappocrworkspace.h"
#include "pdfdeferreddeletion.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrregionedits.h"
#include "pdfocrsession.h"
#include "pdfthemecolors.h"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>

namespace pdf
{

/// Helpers of the tree of the review
class PDFAppOcrReviewModelHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrReviewModel)

public:
    PDFAppOcrReviewModelHelper() = delete;

    /// The place (block, line, word) of the first word is before the place of the second one in the reading order
    static bool isPlaceBefore(int block, int line, int word, int otherBlock, int otherLine, int otherWord)
    {
        if (block != otherBlock)
        {
            return block < otherBlock;
        }
        return line != otherLine ? line < otherLine : word < otherWord;
    }

    /// The runs of consecutive rows of \p rows (ascending)
    static int countRuns(const std::vector<int>& rows)
    {
        int runs = 0;
        for (size_t i = 0; i < rows.size(); ++i)
        {
            if (i == 0 || rows[i] != rows[i - 1] + 1)
            {
                ++runs;
            }
        }
        return runs;
    }
};

PDFAppOcrReviewModel::PDFAppOcrReviewModel(PDFAppOcrWorkspace* workspace, QObject* parent) :
    BaseClass(parent),
    m_workspace(workspace),
    m_cursor(workspace ? workspace->getReviewCursor() : nullptr)
{
    if (PDFOCRReviewCursor* cursor = getCursor())
    {
        m_filter = cursor->getFilter();
        m_currentWord = cursor->getCurrentWord();
        m_pages = getGroupPages(cursor, m_filter, m_currentWord);

        // The current word outside of the filter has its group and its row (owner 2026-12-18): the tree follows the
        // word from the event loop (the slot may be reached inside a slot of an item view)
        PDFDeferredDeletion::connect(cursor, &PDFOCRReviewCursor::currentWordChanged, this, &PDFAppOcrReviewModel::onCurrentWordChanged);
    }

    // The state and its session are outside of the subtree: the changes of a loaded page are only marked here,
    // the tree follows them in update() (the slot of reviewChanged)
    PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr;
    if (state)
    {
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pageChanged, this, &PDFAppOcrReviewModel::onStatePageChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pagesChanged, this, &PDFAppOcrReviewModel::onStatePagesChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFAppOcrReviewModel::onStatePagesChanged);
        if (PDFOCRSession* session = state->getSession())
        {
            PDFDeferredDeletion::connect(session, &PDFOCRSession::configurationChanged, this, &PDFAppOcrReviewModel::onStatePagesChanged);
        }
    }
}

PDFAppOcrReviewModel::~PDFAppOcrReviewModel()
{

}

PDFOCRReviewCursor* PDFAppOcrReviewModel::getCursor() const
{
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    return workspace && !workspace->isShutDown() ? m_cursor.data() : nullptr;
}

const PDFOCRPageResult* PDFAppOcrReviewModel::getResult(PDFInteger pageIndex) const
{
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRReviewCursor* cursor = getCursor();
    if (!cursor || !cursor->isReviewPage(pageIndex))
    {
        return nullptr;
    }

    const PDFOCRSession* session = workspace->getState() ? workspace->getState()->getSession() : nullptr;
    return session ? session->getPage(pageIndex) : nullptr;
}

const PDFOCRWord* PDFAppOcrReviewModel::findWord(const PDFOCRPageResult* result, const WordPlace& place) const
{
    if (!result)
    {
        return nullptr;
    }

    // The place first (constant), the identifier when the result moved the word (linear in the words of the page)
    if (place.block >= 0 && place.block < int(result->blocks.size()))
    {
        const PDFOCRBlock& block = result->blocks[size_t(place.block)];
        if (place.line >= 0 && place.line < int(block.lines.size()))
        {
            const PDFOCRLine& line = block.lines[size_t(place.line)];
            if (place.word >= 0 && place.word < int(line.words.size()) && line.words[size_t(place.word)].id == place.wordId)
            {
                return &line.words[size_t(place.word)];
            }
        }
    }
    return result->findWord(place.wordId);
}

const PDFOCRLine* PDFAppOcrReviewModel::findLine(const PDFOCRPageResult* result, const LoadedLine& line) const
{
    if (!result)
    {
        return nullptr;
    }

    if (line.block >= 0 && line.block < int(result->blocks.size()))
    {
        const PDFOCRBlock& block = result->blocks[size_t(line.block)];
        if (line.line >= 0 && line.line < int(block.lines.size()) && block.lines[size_t(line.line)].id == line.lineId)
        {
            return &block.lines[size_t(line.line)];
        }
    }
    return result->findLine(line.lineId);
}

std::vector<int> PDFAppOcrReviewModel::createSignature(const PDFOCRPageResult* result)
{
    // Bounded by the lines and words of the page
    std::vector<int> signature;
    if (!result)
    {
        return signature;
    }

    for (const PDFOCRBlock& block : result->blocks)
    {
        for (const PDFOCRLine& line : block.lines)
        {
            signature.push_back(-line.id);
            for (const PDFOCRWord& word : line.words)
            {
                signature.push_back(word.id);
            }
        }
    }
    return signature;
}

int PDFAppOcrReviewModel::findPageRow(PDFInteger pageIndex) const
{
    const auto it = std::lower_bound(m_pages.cbegin(), m_pages.cend(), pageIndex);
    return it != m_pages.cend() && *it == pageIndex ? int(std::distance(m_pages.cbegin(), it)) : -1;
}

QModelIndex PDFAppOcrReviewModel::index(int row, int column, const QModelIndex& parent) const
{
    if (row < 0 || column < 0 || column >= ColumnCount)
    {
        return QModelIndex();
    }

    if (!parent.isValid())
    {
        return row < int(m_pages.size()) ? createIndex(row, column) : QModelIndex();
    }

    if (parent.column() != 0)
    {
        return QModelIndex();
    }

    Node* node = static_cast<Node*>(parent.internalPointer());
    if (!node)
    {
        // The rows of a page
        if (parent.row() >= int(m_pages.size()))
        {
            return QModelIndex();
        }
        const auto it = m_loaded.find(m_pages[size_t(parent.row())]);
        if (it == m_loaded.cend())
        {
            return QModelIndex();
        }
        LoadedPage* page = it->second.get();
        const int count = page->hasLines ? int(page->lines.size()) : int(page->words.size());
        return row < count ? createIndex(row, column, static_cast<Node*>(page)) : QModelIndex();
    }

    if (node->isPage && node->childKind == RowKind::Line)
    {
        // The words of a line
        LoadedPage* page = static_cast<LoadedPage*>(node);
        if (parent.row() >= int(page->lines.size()))
        {
            return QModelIndex();
        }
        LoadedLine* line = &page->lines[size_t(parent.row())];
        return row < int(line->words.size()) ? createIndex(row, column, static_cast<Node*>(line)) : QModelIndex();
    }

    return QModelIndex();
}

QModelIndex PDFAppOcrReviewModel::parent(const QModelIndex& child) const
{
    const Node* node = child.isValid() ? static_cast<const Node*>(child.constInternalPointer()) : nullptr;
    if (!node)
    {
        return QModelIndex();
    }

    if (node->isPage)
    {
        const LoadedPage* page = static_cast<const LoadedPage*>(node);
        const int row = findPageRow(page->pageIndex);
        return row >= 0 ? createIndex(row, 0) : QModelIndex();
    }

    const LoadedLine* line = static_cast<const LoadedLine*>(node);
    const LoadedPage* page = line->page;
    if (!page || page->lines.empty())
    {
        return QModelIndex();
    }
    const int row = int(line - page->lines.data());
    return createIndex(row, 0, static_cast<const Node*>(page));
}

int PDFAppOcrReviewModel::rowCount(const QModelIndex& parent) const
{
    if (!parent.isValid())
    {
        return int(m_pages.size());
    }
    if (parent.column() != 0)
    {
        return 0;
    }

    const Node* node = static_cast<const Node*>(parent.constInternalPointer());
    if (!node)
    {
        if (parent.row() >= int(m_pages.size()))
        {
            return 0;
        }
        const auto it = m_loaded.find(m_pages[size_t(parent.row())]);
        if (it == m_loaded.cend())
        {
            return 0;
        }
        const LoadedPage* page = it->second.get();
        return page->hasLines ? int(page->lines.size()) : int(page->words.size());
    }

    if (node->isPage && node->childKind == RowKind::Line)
    {
        const LoadedPage* page = static_cast<const LoadedPage*>(node);
        return parent.row() < int(page->lines.size()) ? int(page->lines[size_t(parent.row())].words.size()) : 0;
    }
    return 0;
}

int PDFAppOcrReviewModel::columnCount(const QModelIndex& parent) const
{
    Q_UNUSED(parent);
    return ColumnCount;
}

bool PDFAppOcrReviewModel::hasChildren(const QModelIndex& parent) const
{
    switch (getRowKind(parent))
    {
        case RowKind::None:
            return !parent.isValid() && !m_pages.empty();

        case RowKind::Page:
            // A group has a word of the filter by its definition (its rows come by fetchMore)
            return parent.column() == 0;

        case RowKind::Line:
            return rowCount(parent) > 0;

        case RowKind::Word:
        case RowKind::Block:
            return false;
    }
    return false;
}

bool PDFAppOcrReviewModel::canFetchMore(const QModelIndex& parent) const
{
    return getRowKind(parent) == RowKind::Page && parent.column() == 0 && !isPageLoaded(getPageIndex(parent));
}

void PDFAppOcrReviewModel::fetchMore(const QModelIndex& parent)
{
    if (canFetchMore(parent))
    {
        loadPage(getPageIndex(parent));
    }
}

PDFAppOcrReviewModel::RowKind PDFAppOcrReviewModel::getRowKind(const QModelIndex& index) const
{
    if (!index.isValid() || index.model() != this)
    {
        return RowKind::None;
    }

    const Node* node = static_cast<const Node*>(index.constInternalPointer());
    if (!node)
    {
        return RowKind::Page;
    }

    // A row of a page under "All words" is a line or the caption of a block (B5)
    if (node->isPage && node->childKind == RowKind::Line)
    {
        const LoadedPage* page = static_cast<const LoadedPage*>(node);
        if (index.row() < int(page->lines.size()) && page->lines[size_t(index.row())].isCaption)
        {
            return RowKind::Block;
        }
    }
    return node->childKind;
}

PDFInteger PDFAppOcrReviewModel::getPageIndex(const QModelIndex& index) const
{
    if (!index.isValid() || index.model() != this)
    {
        return -1;
    }

    const Node* node = static_cast<const Node*>(index.constInternalPointer());
    if (!node)
    {
        return index.row() < int(m_pages.size()) ? m_pages[size_t(index.row())] : -1;
    }
    if (node->isPage)
    {
        return static_cast<const LoadedPage*>(node)->pageIndex;
    }
    const LoadedPage* page = static_cast<const LoadedLine*>(node)->page;
    return page ? page->pageIndex : -1;
}

PDFOCRReviewWord PDFAppOcrReviewModel::getWord(const QModelIndex& index) const
{
    if (getRowKind(index) != RowKind::Word)
    {
        return PDFOCRReviewWord();
    }

    const Node* node = static_cast<const Node*>(index.constInternalPointer());
    const WordPlace* place = nullptr;
    PDFInteger pageIndex = -1;
    if (node->isPage)
    {
        const LoadedPage* page = static_cast<const LoadedPage*>(node);
        place = index.row() < int(page->words.size()) ? &page->words[size_t(index.row())] : nullptr;
        pageIndex = page->pageIndex;
    }
    else
    {
        const LoadedLine* line = static_cast<const LoadedLine*>(node);
        place = index.row() < int(line->words.size()) ? &line->words[size_t(index.row())] : nullptr;
        pageIndex = line->page ? line->page->pageIndex : -1;
    }
    return place ? PDFOCRReviewWord{ pageIndex, place->wordId } : PDFOCRReviewWord();
}

PDFAppOcrMenuTarget PDFAppOcrReviewModel::getMenuTarget(const QModelIndex& index) const
{
    PDFAppOcrMenuTarget target;
    const RowKind kind = getRowKind(index);
    if (kind == RowKind::None)
    {
        return target;
    }

    target.pageIndex = getPageIndex(index);
    const PDFOCRPageResult* result = getResult(target.pageIndex);
    if (kind == RowKind::Block)
    {
        // The caption of a block: the items of its page only (no word, no line)
        return target;
    }
    if (kind == RowKind::Line)
    {
        const LoadedPage* page = static_cast<const LoadedPage*>(static_cast<const Node*>(index.constInternalPointer()));
        target.lineId = index.row() < int(page->lines.size()) ? page->lines[size_t(index.row())].lineId : 0;
    }
    else if (kind == RowKind::Word)
    {
        target.wordId = getWord(index).wordId;
        const PDFOCRLine* line = result ? result->findLineOfWord(target.wordId) : nullptr;
        target.lineId = line ? line->id : 0;
    }
    return target;
}

QModelIndex PDFAppOcrReviewModel::getPageRow(PDFInteger pageIndex) const
{
    const int row = findPageRow(pageIndex);
    return row >= 0 ? createIndex(row, 0) : QModelIndex();
}

QModelIndex PDFAppOcrReviewModel::getWordRow(const PDFOCRReviewWord& word) const
{
    const auto it = word.isValid() ? m_loaded.find(word.pageIndex) : m_loaded.cend();
    if (it == m_loaded.cend())
    {
        return QModelIndex();
    }

    // Linear in the rows of the loaded page
    LoadedPage* page = it->second.get();
    if (!page->hasLines)
    {
        for (size_t i = 0; i < page->words.size(); ++i)
        {
            if (page->words[i].wordId == word.wordId)
            {
                return createIndex(int(i), 0, static_cast<Node*>(page));
            }
        }
        return QModelIndex();
    }

    for (LoadedLine& line : page->lines)
    {
        for (size_t i = 0; i < line.words.size(); ++i)
        {
            if (line.words[i].wordId == word.wordId)
            {
                return createIndex(int(i), 0, static_cast<Node*>(&line));
            }
        }
    }
    return QModelIndex();
}

QModelIndex PDFAppOcrReviewModel::getLineRow(PDFInteger pageIndex, int lineId) const
{
    const auto it = m_loaded.find(pageIndex);
    if (it == m_loaded.cend() || !it->second->hasLines)
    {
        return QModelIndex();
    }

    LoadedPage* page = it->second.get();
    for (size_t i = 0; i < page->lines.size(); ++i)
    {
        if (page->lines[i].lineId == lineId)
        {
            return createIndex(int(i), 0, static_cast<Node*>(page));
        }
    }
    return QModelIndex();
}

void PDFAppOcrReviewModel::fillPage(LoadedPage* page, bool* hasExtraRow) const
{
    page->lines.clear();
    page->words.clear();
    *hasExtraRow = false;

    const PDFOCRPageResult* result = getResult(page->pageIndex);
    const PDFOCRReviewCursor* cursor = getCursor();
    page->signature = createSignature(result);
    if (!result || !cursor)
    {
        return;
    }

    // Bounded by the words of the page (at most MaximumWordsPerPage rows of words) and its blocks (a caption each)
    const PDFOCRReviewCriteria& criteria = cursor->getCriteria();
    int rows = 0;
    for (int blockIndex = 0; blockIndex < int(result->blocks.size()); ++blockIndex)
    {
        const PDFOCRBlock& block = result->blocks[size_t(blockIndex)];
        if (page->hasLines)
        {
            // Frame 61: the caption of the block before its lines (B5)
            LoadedLine caption;
            caption.childKind = RowKind::Word;
            caption.isPage = false;
            caption.isCaption = true;
            caption.block = blockIndex;
            caption.line = -1;
            caption.page = page;
            page->lines.push_back(std::move(caption));
        }
        for (int lineIndex = 0; lineIndex < int(block.lines.size()); ++lineIndex)
        {
            const PDFOCRLine& line = block.lines[size_t(lineIndex)];
            LoadedLine loadedLine;
            loadedLine.childKind = RowKind::Word;
            loadedLine.isPage = false;
            loadedLine.lineId = line.id;
            loadedLine.block = blockIndex;
            loadedLine.line = lineIndex;
            loadedLine.page = page;

            for (int wordIndex = 0; wordIndex < int(line.words.size()) && rows < PDFOCRValidator::MaximumWordsPerPage; ++wordIndex)
            {
                const PDFOCRWord& word = line.words[size_t(wordIndex)];
                if (!page->hasLines && !PDFOCRReviewCursor::matchesFilter(word, m_filter, criteria))
                {
                    // The current word has its row also outside of the filter (owner 2026-12-18)
                    if (m_currentWord.pageIndex != page->pageIndex || m_currentWord.wordId != word.id)
                    {
                        continue;
                    }
                    *hasExtraRow = true;
                }

                const WordPlace place{ word.id, blockIndex, lineIndex, wordIndex };
                if (page->hasLines)
                {
                    loadedLine.words.push_back(place);
                }
                else
                {
                    page->words.push_back(place);
                }
                ++rows;
            }

            if (page->hasLines)
            {
                page->lines.push_back(std::move(loadedLine));
            }
        }
    }
}

void PDFAppOcrReviewModel::loadPage(PDFInteger pageIndex)
{
    const int row = findPageRow(pageIndex);
    if (row < 0 || isPageLoaded(pageIndex))
    {
        return;
    }

    // The rows are made in a page of their own first, then inserted at once
    std::unique_ptr<LoadedPage> filled = std::make_unique<LoadedPage>();
    filled->isPage = true;
    filled->pageIndex = pageIndex;
    filled->hasLines = m_filter == PDFOCRReviewFilter::AllWords;
    filled->childKind = filled->hasLines ? RowKind::Line : RowKind::Word;
    bool hasExtraRow = false;
    fillPage(filled.get(), &hasExtraRow);
    if (hasExtraRow)
    {
        m_extraRow = m_currentWord;
    }

    std::unique_ptr<LoadedPage> page = std::make_unique<LoadedPage>();
    page->isPage = true;
    page->pageIndex = pageIndex;
    page->hasLines = filled->hasLines;
    page->childKind = filled->childKind;
    page->signature = std::move(filled->signature);
    LoadedPage* loaded = page.get();
    m_loaded[pageIndex] = std::move(page);

    const int count = filled->hasLines ? int(filled->lines.size()) : int(filled->words.size());
    if (count > 0)
    {
        beginInsertRows(createIndex(row, 0), 0, count - 1);
        loaded->lines = std::move(filled->lines);
        loaded->words = std::move(filled->words);
        qint64 built = 0;
        for (LoadedLine& line : loaded->lines)
        {
            line.page = loaded;
            built += 1 + qint64(line.words.size());
        }
        built += qint64(loaded->words.size());
        m_builtRowCount += built;
        endInsertRows();
    }

    Q_EMIT rowsUpdated();
}

void PDFAppOcrReviewModel::releasePage(PDFInteger pageIndex)
{
    const auto it = m_loaded.find(pageIndex);
    const int row = findPageRow(pageIndex);
    if (it == m_loaded.end() || row < 0)
    {
        return;
    }

    // The node stays alive until the view has removed its rows (it is the parent of their indexes)
    LoadedPage* page = it->second.get();
    const int count = page->hasLines ? int(page->lines.size()) : int(page->words.size());
    if (count > 0)
    {
        beginRemoveRows(createIndex(row, 0), 0, count - 1);
        std::unique_ptr<LoadedPage> holder = std::move(it->second);
        m_loaded.erase(it);
        endRemoveRows();
    }
    else
    {
        m_loaded.erase(it);
    }
    m_changedPages.erase(pageIndex);
    if (m_extraRow.pageIndex == pageIndex)
    {
        m_extraRow = PDFOCRReviewWord();
    }

    Q_EMIT rowsUpdated();
}

void PDFAppOcrReviewModel::onStatePageChanged(qint64 pageIndex)
{
    if (isPageLoaded(PDFInteger(pageIndex)))
    {
        m_changedPages.insert(PDFInteger(pageIndex));
    }
}

void PDFAppOcrReviewModel::onStatePagesChanged()
{
    m_areAllPagesChanged = true;
}

bool PDFAppOcrReviewModel::updatePages(const std::vector<PDFInteger>& pages)
{
    // The rows of the removed pages (in the old list) and the places of the new ones (in the new list): linear
    std::vector<int> removedRows;
    std::vector<int> insertedRows;
    {
        size_t i = 0;
        size_t j = 0;
        while (i < m_pages.size() || j < pages.size())
        {
            if (j >= pages.size() || (i < m_pages.size() && m_pages[i] < pages[j]))
            {
                removedRows.push_back(int(i++));
            }
            else if (i >= m_pages.size() || pages[j] < m_pages[i])
            {
                insertedRows.push_back(int(j++));
            }
            else
            {
                ++i;
                ++j;
            }
        }
    }

    if (removedRows.empty() && insertedRows.empty())
    {
        return true;
    }
    if (PDFAppOcrReviewModelHelper::countRuns(removedRows) + PDFAppOcrReviewModelHelper::countRuns(insertedRows) > RESET_RUNS)
    {
        return false;
    }

    // The removed runs from the end, so the rows before them keep their numbers
    for (size_t end = removedRows.size(); end > 0;)
    {
        size_t start = end - 1;
        while (start > 0 && removedRows[start - 1] + 1 == removedRows[start])
        {
            --start;
        }

        const int first = removedRows[start];
        const int last = removedRows[end - 1];
        std::vector<std::unique_ptr<LoadedPage>> holders;
        beginRemoveRows(QModelIndex(), first, last);
        for (int row = first; row <= last; ++row)
        {
            const auto it = m_loaded.find(m_pages[size_t(row)]);
            if (it != m_loaded.end())
            {
                holders.push_back(std::move(it->second));
                m_loaded.erase(it);
            }
        }
        m_pages.erase(m_pages.begin() + first, m_pages.begin() + last + 1);
        endRemoveRows();
        end = start;
    }

    // The inserted runs in their order: a run of pages missing next to each other in the new list has one place
    for (size_t start = 0; start < insertedRows.size();)
    {
        size_t end = start + 1;
        while (end < insertedRows.size() && insertedRows[end - 1] + 1 == insertedRows[end])
        {
            ++end;
        }

        const PDFInteger firstPage = pages[size_t(insertedRows[start])];
        const int row = int(std::distance(m_pages.begin(), std::lower_bound(m_pages.begin(), m_pages.end(), firstPage)));
        beginInsertRows(QModelIndex(), row, row + int(end - start) - 1);
        std::vector<PDFInteger> inserted;
        for (size_t k = start; k < end; ++k)
        {
            inserted.push_back(pages[size_t(insertedRows[k])]);
        }
        m_pages.insert(m_pages.begin() + row, inserted.cbegin(), inserted.cend());
        endInsertRows();
        start = end;
    }
    return true;
}

void PDFAppOcrReviewModel::updateLoadedPage(LoadedPage* page)
{
    const QModelIndex pageRow = getPageRow(page->pageIndex);
    if (!pageRow.isValid())
    {
        return;
    }

    // The same lines and words: the rows show the new states, the words that start to match the filter get their rows
    // (R11b-4; linear in the words of the page)
    const std::vector<int> signature = createSignature(getResult(page->pageIndex));
    if (signature == page->signature)
    {
        insertMatchingRows(page);
        const int count = page->hasLines ? int(page->lines.size()) : int(page->words.size());
        if (count > 0)
        {
            Q_EMIT dataChanged(index(0, 0, pageRow), index(count - 1, ColumnCount - 1, pageRow));
            for (int row = 0; page->hasLines && row < count; ++row)
            {
                const int words = int(page->lines[size_t(row)].words.size());
                if (words > 0)
                {
                    const QModelIndex lineRow = index(row, 0, pageRow);
                    Q_EMIT dataChanged(index(0, 0, lineRow), index(words - 1, ColumnCount - 1, lineRow));
                }
            }
        }
        return;
    }

    // Other lines or words: the rows of the page again
    const int count = page->hasLines ? int(page->lines.size()) : int(page->words.size());
    if (count > 0)
    {
        beginRemoveRows(pageRow, 0, count - 1);
        std::vector<LoadedLine> oldLines = std::move(page->lines);
        page->lines.clear();
        page->words.clear();
        endRemoveRows();
    }

    LoadedPage filled;
    filled.isPage = true;
    filled.pageIndex = page->pageIndex;
    filled.hasLines = page->hasLines;
    filled.childKind = page->childKind;
    bool hasExtraRow = false;
    fillPage(&filled, &hasExtraRow);
    page->signature = std::move(filled.signature);
    if (hasExtraRow)
    {
        m_extraRow = m_currentWord;
    }
    else if (m_extraRow.pageIndex == page->pageIndex)
    {
        m_extraRow = PDFOCRReviewWord();
    }

    const int newCount = filled.hasLines ? int(filled.lines.size()) : int(filled.words.size());
    if (newCount > 0)
    {
        beginInsertRows(pageRow, 0, newCount - 1);
        page->lines = std::move(filled.lines);
        page->words = std::move(filled.words);
        qint64 built = qint64(page->words.size());
        for (LoadedLine& line : page->lines)
        {
            line.page = page;
            built += 1 + qint64(line.words.size());
        }
        m_builtRowCount += built;
        endInsertRows();
    }
}

void PDFAppOcrReviewModel::update()
{
    PDFOCRReviewCursor* cursor = getCursor();
    const PDFOCRReviewFilter filter = cursor ? cursor->getFilter() : m_filter;
    m_currentWord = cursor ? cursor->getCurrentWord() : PDFOCRReviewWord();
    std::vector<PDFInteger> pages = getGroupPages(cursor, filter, m_currentWord);

    if (filter != m_filter || !updatePages(pages))
    {
        // Another filter (another kind of rows) or too many runs: the tree again
        beginResetModel();
        m_filter = filter;
        m_pages = std::move(pages);
        m_loaded.clear();
        m_extraRow = PDFOCRReviewWord();
        endResetModel();
    }
    else
    {
        // The loaded pages whose result changed (bounded by the loaded pages, each linear in its words)
        std::vector<PDFInteger> loadedPages;
        for (const auto& item : m_loaded)
        {
            loadedPages.push_back(item.first);
        }
        for (const PDFInteger pageIndex : loadedPages)
        {
            const auto it = m_loaded.find(pageIndex);
            if (it != m_loaded.end() && (m_areAllPagesChanged || m_changedPages.count(pageIndex) > 0))
            {
                updateLoadedPage(it->second.get());
            }
        }

        // The row of the current word outside of the filter (owner 2026-12-18)
        updateCurrentWordRow();

        // The numbers of the groups
        if (!m_pages.empty())
        {
            Q_EMIT dataChanged(index(0, 0), index(int(m_pages.size()) - 1, ColumnCount - 1));
        }
    }

    m_changedPages.clear();
    m_areAllPagesChanged = false;
    Q_EMIT rowsUpdated();
}

std::vector<PDFInteger> PDFAppOcrReviewModel::getGroupPages(const PDFOCRReviewCursor* cursor, PDFOCRReviewFilter filter, const PDFOCRReviewWord& currentWord)
{
    // The pages of the filter and the page of the current word (owner 2026-12-18: a word shown by Find, the canvas or
    // the tree outside of the filter keeps its group); ascending, bounded by the pages of the review
    std::vector<PDFInteger> pages = cursor ? cursor->getPages(filter) : std::vector<PDFInteger>();
    if (cursor && currentWord.isValid() && cursor->isReviewPage(currentWord.pageIndex) && !isCompleteReview(cursor, filter))
    {
        const auto it = std::lower_bound(pages.begin(), pages.end(), currentWord.pageIndex);
        if (it == pages.end() || *it != currentWord.pageIndex)
        {
            pages.insert(it, currentWord.pageIndex);
        }
    }
    return pages;
}

bool PDFAppOcrReviewModel::isCompleteReview(const PDFOCRReviewCursor* cursor, PDFOCRReviewFilter filter)
{
    // Frame 82: under "Words to review" a complete review shows the empty tree with its text, the last word stays the
    // word of the fields only
    return cursor && filter == PDFOCRReviewFilter::ToReview && cursor->isReviewComplete();
}

void PDFAppOcrReviewModel::updateCurrentWordRow()
{
    const PDFOCRReviewCursor* cursor = getCursor();
    if (!cursor)
    {
        return;
    }
    const PDFOCRReviewCriteria& criteria = cursor->getCriteria();

    // The row of a word, which was there only as the current word, leaves when another word is current - unless the
    // word is a word of the filter now (a row of the filter stays until its page is loaded again)
    if (m_extraRow.isValid() && m_extraRow != m_currentWord)
    {
        const PDFOCRReviewWord oldWord = m_extraRow;
        m_extraRow = PDFOCRReviewWord();
        const auto it = m_loaded.find(oldWord.pageIndex);
        if (it != m_loaded.end() && !it->second->hasLines)
        {
            LoadedPage* page = it->second.get();
            int row = -1;
            for (size_t i = 0; i < page->words.size() && row < 0; ++i)
            {
                row = page->words[i].wordId == oldWord.wordId ? int(i) : -1;
            }
            const PDFOCRWord* word = row >= 0 ? findWord(getResult(page->pageIndex), page->words[size_t(row)]) : nullptr;
            const QModelIndex pageRow = getPageRow(page->pageIndex);
            if (row >= 0 && pageRow.isValid() && !(word && PDFOCRReviewCursor::matchesFilter(*word, m_filter, criteria)))
            {
                beginRemoveRows(pageRow, row, row);
                page->words.erase(page->words.begin() + row);
                endRemoveRows();
            }
        }
    }

    // The current word without a row gets one in its page: a collapsed page is loaded (its rows include the word), a
    // loaded page gets the row at its place in the reading order (linear in the words of the page)
    if (!m_currentWord.isValid() || m_extraRow == m_currentWord || m_filter == PDFOCRReviewFilter::AllWords || !getPageRow(m_currentWord.pageIndex).isValid() ||
        isCompleteReview(cursor, m_filter))
    {
        return;
    }

    const auto it = m_loaded.find(m_currentWord.pageIndex);
    if (it == m_loaded.end())
    {
        loadPage(m_currentWord.pageIndex);
        return;
    }

    LoadedPage* page = it->second.get();
    if (page->hasLines || getWordRow(m_currentWord).isValid())
    {
        return;
    }

    const PDFOCRPageResult* result = getResult(page->pageIndex);
    WordPlace place;
    for (int blockIndex = 0; result && blockIndex < int(result->blocks.size()) && place.wordId == 0; ++blockIndex)
    {
        const PDFOCRBlock& block = result->blocks[size_t(blockIndex)];
        for (int lineIndex = 0; lineIndex < int(block.lines.size()) && place.wordId == 0; ++lineIndex)
        {
            const PDFOCRLine& line = block.lines[size_t(lineIndex)];
            for (int wordIndex = 0; wordIndex < int(line.words.size()); ++wordIndex)
            {
                if (line.words[size_t(wordIndex)].id == m_currentWord.wordId)
                {
                    place = WordPlace{ m_currentWord.wordId, blockIndex, lineIndex, wordIndex };
                    break;
                }
            }
        }
    }
    if (place.wordId == 0)
    {
        return;
    }

    // The rows of a page are in the reading order: the first row after the place of the word
    int row = int(page->words.size());
    for (size_t i = 0; i < page->words.size(); ++i)
    {
        if (PDFAppOcrReviewModelHelper::isPlaceBefore(place.block, place.line, place.word, page->words[i].block, page->words[i].line, page->words[i].word))
        {
            row = int(i);
            break;
        }
    }
    beginInsertRows(getPageRow(page->pageIndex), row, row);
    page->words.insert(page->words.begin() + row, place);
    ++m_builtRowCount;
    m_extraRow = m_currentWord;
    endInsertRows();
}

void PDFAppOcrReviewModel::onCurrentWordChanged()
{
    // From the event loop, once: the slot of the cursor may run inside a slot of the item view
    const PDFOCRReviewCursor* cursor = getCursor();
    if (!cursor || m_isUpdateQueued || cursor->getCurrentWord() == m_currentWord)
    {
        return;
    }
    m_isUpdateQueued = true;
    QMetaObject::invokeMethod(this, &PDFAppOcrReviewModel::onUpdateQueued, Qt::QueuedConnection);
}

void PDFAppOcrReviewModel::onUpdateQueued()
{
    m_isUpdateQueued = false;
    if (getCursor())
    {
        update();
    }
}

QVariant PDFAppOcrReviewModel::data(const QModelIndex& index, int role) const
{
    switch (getRowKind(index))
    {
        case RowKind::None:
            return QVariant();

        case RowKind::Page:
            return getPageData(index.row(), index.column(), role);

        case RowKind::Line:
            return getLineData(static_cast<const LoadedPage*>(static_cast<const Node*>(index.constInternalPointer())), index.row(), index.column(), role);

        case RowKind::Block:
            return getCaptionData(static_cast<const LoadedPage*>(static_cast<const Node*>(index.constInternalPointer())), index.row(), index.column(), role);

        case RowKind::Word:
        {
            const Node* node = static_cast<const Node*>(index.constInternalPointer());
            if (node->isPage)
            {
                const LoadedPage* page = static_cast<const LoadedPage*>(node);
                return index.row() < int(page->words.size()) ? getWordData(page, page->words[size_t(index.row())], index.column(), role) : QVariant();
            }

            const LoadedLine* line = static_cast<const LoadedLine*>(node);
            return index.row() < int(line->words.size()) ? getWordData(line->page, line->words[size_t(index.row())], index.column(), role) : QVariant();
        }
    }
    return QVariant();
}

QVariant PDFAppOcrReviewModel::getPageData(int row, int column, int role) const
{
    if (row < 0 || row >= int(m_pages.size()))
    {
        return QVariant();
    }

    const PDFInteger pageIndex = m_pages[size_t(row)];
    switch (role)
    {
        case Qt::DisplayRole:
        case Qt::AccessibleTextRole:
        {
            if (column != TextColumn)
            {
                return QString();
            }
            const PDFOCRReviewCursor* cursor = getCursor();
            const qint64 count = cursor ? cursor->getPageCounts(pageIndex).getCount(m_filter) : 0;
            return getPageText(pageIndex, count, m_filter);
        }

        case RowKindRole:
            return int(RowKind::Page);

        case PageIndexRole:
            return qlonglong(pageIndex);

        default:
            break;
    }
    return QVariant();
}

QVariant PDFAppOcrReviewModel::getLineData(const LoadedPage* page, int row, int column, int role) const
{
    if (!page || row < 0 || row >= int(page->lines.size()))
    {
        return QVariant();
    }

    const LoadedLine& loadedLine = page->lines[size_t(row)];
    switch (role)
    {
        case RowKindRole:
            return int(RowKind::Line);

        case PageIndexRole:
            return qlonglong(page->pageIndex);

        case LineIdRole:
            return loadedLine.lineId;

        case Qt::DisplayRole:
        case Qt::AccessibleTextRole:
        {
            const PDFOCRLine* line = findLine(getResult(page->pageIndex), loadedLine);
            if (!line)
            {
                return QString();
            }

            if (role == Qt::AccessibleTextRole)
            {
                // The line with its place and its score (no frame)
                return column == TextColumn ? PDFAppOcrReviewModelHelper::tr("Line %1 of block %2: %3 · %4")
                                                  .arg(PDFAppLocale::formatNumber(loadedLine.line + 1), PDFAppLocale::formatNumber(loadedLine.block + 1),
                                                       line->getText(), getConfidenceText(line->confidence))
                                            : QString();
            }

            switch (column)
            {
                case TextColumn:
                    return line->getText();
                case ConfidenceColumn:
                    return getConfidenceText(line->confidence);
                default:
                    return QString();
            }
        }

        default:
            break;
    }
    return QVariant();
}

QVariant PDFAppOcrReviewModel::getWordData(const LoadedPage* page, const WordPlace& place, int column, int role) const
{
    if (!page)
    {
        return QVariant();
    }

    switch (role)
    {
        case RowKindRole:
            return int(RowKind::Word);

        case PageIndexRole:
            return qlonglong(page->pageIndex);

        case WordIdRole:
            return place.wordId;

        default:
            break;
    }

    const PDFOCRPageResult* result = getResult(page->pageIndex);
    const PDFOCRWord* word = findWord(result, place);
    const PDFOCRReviewCursor* cursor = getCursor();
    if (!word || !cursor)
    {
        return QVariant();
    }

    const PDFOCRReviewCriteria& criteria = cursor->getCriteria();
    const bool isToReview = PDFOCRReviewCursor::isToReview(*word, criteria);
    switch (role)
    {
        case Qt::DisplayRole:
            switch (column)
            {
                case TextColumn:
                    return word->text;
                case ConfidenceColumn:
                    return getConfidenceText(word->confidence);
                case StateColumn:
                    return getStateText(*word, isToReview);
                default:
                    return QString();
            }

        case Qt::AccessibleTextRole:
            return column == TextColumn ? getWordAccessibleText(*word, isToReview, PDFOCRReview::isOutsideDictionary(*word, criteria)) : QString();

        case LineIdRole:
        {
            const PDFOCRLine* line = result->findLineOfWord(word->id);
            return line ? line->id : 0;
        }

        case IsToReviewRole:
            return isToReview;

        case IsOutsideDictionaryRole:
            return PDFOCRReview::isOutsideDictionary(*word, criteria);

        case StateColorRole:
        {
            // Frames 59, 61, 64: to review amber, corrected blue, the others muted
            if (isToReview)
            {
                return int(PDFThemeColors::AccentAmberIcon);
            }
            return int(word->reviewState == PDFOCRReviewState::Modified ? PDFThemeColors::AccentBlueIcon : PDFThemeColors::TextMuted);
        }

        default:
            break;
    }
    return QVariant();
}

QVariant PDFAppOcrReviewModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation == Qt::Horizontal && (role == Qt::DisplayRole || role == Qt::AccessibleTextRole))
    {
        return getColumnText(section);
    }
    return QVariant();
}

Qt::ItemFlags PDFAppOcrReviewModel::flags(const QModelIndex& index) const
{
    switch (getRowKind(index))
    {
        case RowKind::None:
            return Qt::NoItemFlags;

        case RowKind::Block:
            // A caption is no item of the review: it cannot be chosen
            return Qt::ItemIsEnabled;

        default:
            break;
    }
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

QVariant PDFAppOcrReviewModel::getCaptionData(const LoadedPage* page, int row, int column, int role) const
{
    if (!page || row < 0 || row >= int(page->lines.size()))
    {
        return QVariant();
    }

    const LoadedLine& caption = page->lines[size_t(row)];
    switch (role)
    {
        case RowKindRole:
            return int(RowKind::Block);

        case PageIndexRole:
            return qlonglong(page->pageIndex);

        case Qt::DisplayRole:
        case Qt::AccessibleTextRole:
        {
            const PDFOCRPageResult* result = getResult(page->pageIndex);
            if (column != TextColumn || !result || caption.block < 0 || caption.block >= int(result->blocks.size()))
            {
                return QString();
            }
            // Stage O4 (frame 62): the lines of a block of a region are grouped under the name of the region - the
            // region of the record (bounded by the regions of one page; nothing is kept per word)
            const PDFOCRBlock& block = result->blocks[size_t(caption.block)];
            const PDFOCRRegion* region = block.regionId >= 0 ? result->findRegion(block.regionId) : nullptr;
            return getBlockText(caption.block + 1, block.type, region ? region->name : QString());
        }

        default:
            break;
    }
    return QVariant();
}

QString PDFAppOcrReviewModel::getBlockText(int blockNumber, PDFOCRBlockType type, const QString& regionName)
{
    // Frame 62: "Block 3 (Text block)" names the region of the block; a block without a region (or of a region
    // without a name) names its type. The name is untrusted text of a project: bounded.
    const QString name = regionName.trimmed().left(PDFOCRRegionEdits::MaximumRegionNameLength);
    if (name.isEmpty())
    {
        return getBlockText(blockNumber, type);
    }
    return PDFAppOcrReviewModelHelper::tr("Block %1 (%2)").arg(PDFAppLocale::formatNumber(blockNumber), name);
}

QString PDFAppOcrReviewModel::getBlockText(int blockNumber, PDFOCRBlockType type)
{
    // Frame 61: "Block 3 (Text block)"; the other types have no frame
    QString typeText;
    switch (type)
    {
        case PDFOCRBlockType::Text:
            typeText = PDFAppOcrReviewModelHelper::tr("Text block");
            break;
        case PDFOCRBlockType::Table:
            typeText = PDFAppOcrReviewModelHelper::tr("Table");
            break;
        case PDFOCRBlockType::Image:
            typeText = PDFAppOcrReviewModelHelper::tr("Image");
            break;
        case PDFOCRBlockType::Separator:
            typeText = PDFAppOcrReviewModelHelper::tr("Separator");
            break;
        case PDFOCRBlockType::Other:
            typeText = PDFAppOcrReviewModelHelper::tr("Other block");
            break;
    }
    return PDFAppOcrReviewModelHelper::tr("Block %1 (%2)").arg(PDFAppLocale::formatNumber(blockNumber), typeText);
}

int PDFAppOcrReviewModel::insertMatchingRows(LoadedPage* page)
{
    const PDFOCRReviewCursor* cursor = getCursor();
    const PDFOCRPageResult* result = getResult(page->pageIndex);
    const QModelIndex pageRow = getPageRow(page->pageIndex);
    if (page->hasLines || !cursor || !result || !pageRow.isValid())
    {
        return 0;
    }

    // One walk of the words of the page in the reading order beside the rows (both are in the reading order and the ids
    // are at their places - the same signature): the rows that stay and the new rows at their places
    const PDFOCRReviewCriteria& criteria = cursor->getCriteria();
    const std::vector<WordPlace>& rows = page->words;
    std::vector<WordPlace> merged;
    merged.reserve(rows.size());
    std::vector<int> newRows;
    size_t i = 0;
    for (int blockIndex = 0; blockIndex < int(result->blocks.size()); ++blockIndex)
    {
        const PDFOCRBlock& block = result->blocks[size_t(blockIndex)];
        for (int lineIndex = 0; lineIndex < int(block.lines.size()); ++lineIndex)
        {
            const PDFOCRLine& line = block.lines[size_t(lineIndex)];
            for (int wordIndex = 0; wordIndex < int(line.words.size()); ++wordIndex)
            {
                while (i < rows.size() && PDFAppOcrReviewModelHelper::isPlaceBefore(rows[i].block, rows[i].line, rows[i].word, blockIndex, lineIndex, wordIndex))
                {
                    merged.push_back(rows[i++]);
                }

                const PDFOCRWord& word = line.words[size_t(wordIndex)];
                if (i < rows.size() && rows[i].wordId == word.id)
                {
                    merged.push_back(rows[i++]);
                }
                else if (PDFOCRReviewCursor::matchesFilter(word, m_filter, criteria) && int(merged.size()) < PDFOCRValidator::MaximumWordsPerPage)
                {
                    newRows.push_back(int(merged.size()));
                    merged.push_back(WordPlace{ word.id, blockIndex, lineIndex, wordIndex });
                }
            }
        }
    }
    while (i < rows.size())
    {
        merged.push_back(rows[i++]);
    }
    if (newRows.empty())
    {
        return 0;
    }

    // The runs of new rows inserted in their order (each at its final place); above RESET_RUNS runs the rows of the page
    // are given again at once (two signals instead of a quadratic number of moves)
    if (PDFAppOcrReviewModelHelper::countRuns(newRows) <= RESET_RUNS)
    {
        for (size_t start = 0; start < newRows.size();)
        {
            size_t end = start + 1;
            while (end < newRows.size() && newRows[end - 1] + 1 == newRows[end])
            {
                ++end;
            }

            const int first = newRows[start];
            const int last = newRows[end - 1];
            beginInsertRows(pageRow, first, last);
            page->words.insert(page->words.begin() + first, merged.begin() + first, merged.begin() + last + 1);
            endInsertRows();
            start = end;
        }
    }
    else
    {
        beginRemoveRows(pageRow, 0, int(page->words.size()) - 1);
        std::vector<WordPlace> oldRows = std::move(page->words);
        page->words.clear();
        endRemoveRows();
        beginInsertRows(pageRow, 0, int(merged.size()) - 1);
        page->words = std::move(merged);
        endInsertRows();
    }
    m_builtRowCount += qint64(newRows.size());
    return int(newRows.size());
}

QString PDFAppOcrReviewModel::getPageText(PDFInteger pageIndex, qint64 count, PDFOCRReviewFilter filter)
{
    const QString page = PDFAppOcrReviewModelHelper::tr("Page %1").arg(PDFAppLocale::formatNumber(pageIndex + 1));
    const QString number = PDFAppLocale::formatNumber(count);

    // Frame 59: "Page 3 · 11 to review"; the other filters have no frame of their group
    QString countText;
    switch (filter)
    {
        case PDFOCRReviewFilter::AllWords:
            countText = PDFAppOcrReviewModelHelper::tr("%1 words").arg(number);
            break;
        case PDFOCRReviewFilter::ToReview:
            countText = PDFAppOcrReviewModelHelper::tr("%1 to review").arg(number);
            break;
        case PDFOCRReviewFilter::BelowThreshold:
            countText = PDFAppOcrReviewModelHelper::tr("%1 below threshold").arg(number);
            break;
        case PDFOCRReviewFilter::OutsideDictionary:
            countText = PDFAppOcrReviewModelHelper::tr("%1 not in dictionary").arg(number);
            break;
        case PDFOCRReviewFilter::UnknownConfidence:
            countText = PDFAppOcrReviewModelHelper::tr("%1 unknown confidence").arg(number);
            break;
        case PDFOCRReviewFilter::Corrected:
            countText = PDFAppOcrReviewModelHelper::tr("%1 corrected").arg(number);
            break;
        case PDFOCRReviewFilter::Confirmed:
            countText = PDFAppOcrReviewModelHelper::tr("%1 confirmed").arg(number);
            break;
        case PDFOCRReviewFilter::NotText:
            countText = PDFAppOcrReviewModelHelper::tr("%1 not text").arg(number);
            break;
    }
    return PDFAppOcrReviewModelHelper::tr("%1 · %2").arg(page, countText);
}

QString PDFAppOcrReviewModel::getConfidenceText(const PDFOCRConfidence& confidence)
{
    if (!confidence.isAvailable())
    {
        return PDFAppOcrReviewModelHelper::tr("n/a");
    }
    return PDFAppLocale::formatNumber(qint64(std::lround(*confidence.normalized)));
}

QString PDFAppOcrReviewModel::getStateText(const PDFOCRWord& word, bool isToReview)
{
    switch (word.reviewState)
    {
        case PDFOCRReviewState::Unreviewed:
            return isToReview ? PDFAppOcrReviewModelHelper::tr("To review") : QString();
        case PDFOCRReviewState::Modified:
            return PDFAppOcrReviewModelHelper::tr("Corrected");
        case PDFOCRReviewState::Confirmed:
            return PDFAppOcrReviewModelHelper::tr("Confirmed");
        case PDFOCRReviewState::Discarded:
            return PDFAppOcrReviewModelHelper::tr("Not text");
    }
    return QString();
}

QString PDFAppOcrReviewModel::getColumnText(int column)
{
    switch (column)
    {
        case TextColumn:
            return PDFAppOcrReviewModelHelper::tr("Text");
        case ConfidenceColumn:
            return PDFAppOcrReviewModelHelper::tr("Confidence");
        case StateColumn:
            return PDFAppOcrReviewModelHelper::tr("State");
        default:
            break;
    }
    return QString();
}

QString PDFAppOcrReviewModel::getEmptyText(PDFOCRReviewFilter filter)
{
    // Frame 82; the other filters have no frame of an empty tree
    return filter == PDFOCRReviewFilter::ToReview ? PDFAppOcrReviewModelHelper::tr("No word to review is left in the document.")
                                                  : PDFAppOcrReviewModelHelper::tr("No word of the document is shown by this filter.");
}

QString PDFAppOcrReviewModel::getWordAccessibleText(const PDFOCRWord& word, bool isToReview, bool isOutsideDictionary)
{
    QStringList parts;
    parts << word.text << getConfidenceText(word.confidence);
    const QString state = getStateText(word, isToReview);
    if (!state.isEmpty())
    {
        parts << state;
    }
    if (isOutsideDictionary)
    {
        parts << PDFAppOcrReviewModelHelper::tr("not in dictionary");
    }
    return parts.join(PDFAppOcrReviewModelHelper::tr(" · "));
}

}   // namespace pdf

#include "moc_pdfappocrreviewmodel.cpp"
