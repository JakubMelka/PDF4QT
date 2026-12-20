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

#ifndef PDFAPPOCRREVIEWMODEL_H
#define PDFAPPOCRREVIEWMODEL_H

#include "pdfappglobal.h"
#include "pdfappocrcontributions.h"
#include "pdfglobal.h"
#include "pdfocrmodel.h"
#include "pdfocrreviewcursor.h"

#include <QAbstractItemModel>
#include <QPointer>
#include <QString>

#include <map>
#include <memory>
#include <set>
#include <vector>

namespace pdf
{

class PDFAppOcrWorkspace;

/// THE TREE OF THE TAB REVIEW (frames convert-ocr-review 59, -review-filter 61, -review-context 74,
/// -review-complete 82) over the shared cursor of the review (PDFOCRReviewCursor): the pages of the
/// filter "Show" as groups, under a page its words - under "All words" the lines of the page with their
/// words (frame 61; the regions of stage O4 group the lines by the caption of their blocks, "Block 3
/// (Text block)" names the region of the block - frame 62 - no level is added), under every other filter the words of the
/// filter in the reading order (frame 59). Three columns: Text, Confidence, State.
///
/// THE CAPTIONS OF THE BLOCKS (frame 61 "Block 3 (Text block)", stage O3 B5): under "All words" the rows of a
/// page are, block by block, a caption row of the block (RowKind::Block: no children, enabled, not selectable,
/// no word and no line - the current row and the menu on it do nothing to a word) followed by the rows of its
/// lines. A caption is a sibling of the lines, not a level above them: the model keeps its two levels below a
/// page (a line and its words), the indexes of a line and of a word stay what they are, and a caption costs one
/// row per block of a loaded page.
///
/// THE ROWS OF A FILTER (R11b-4): a loaded page under a filter other than "All words" gets the rows of the words
/// that start to match the filter (a threshold, a Replace All, Confirm all) at their places in the reading order
/// at every update of the page - linear in the words of the page; rows of words that left the filter stay (the
/// owner's decision: a row of a decision stays until the page is loaded again), so the count of the group and
/// the rows of the filter agree.
///
/// LAZY: the top level is the list of the pages of the filter (PDFOCRReviewCursor::getPages; its size
/// is getPageCount of the cursor) - nothing exists per word of a collapsed page. A page gets its rows
/// when the view expands it (fetchMore) and loses them when it collapses (releasePage): an expanded
/// page costs the words of that page. The rows of a loaded page are the identifiers of its words and
/// their places in the result; the texts are read from the result when the view asks.
///
/// THE UPDATE (update(), called only from the slot of PDFOCRReviewCursor::reviewChanged, which comes
/// at most once per turn of the event loop): the pages of the filter are compared with the shown ones
/// (a page that has no word of the filter any more leaves, a new one comes - rows removed and inserted,
/// a reset only after a change of the filter or of more than RESET_RUNS runs of rows); a loaded page,
/// whose result changed (PDFOCRDocumentState::pageChanged / pagesChanged mark it), is compared with its
/// rows: the same lines and words - a dataChanged of its rows (a decision on a word updates its row and
/// the numbers of its page, not the tree; the row of a word confirmed under "Words to review" stays
/// until the page is loaded again), other lines or words - its rows are loaded again.
///
/// THE CURRENT WORD OUTSIDE OF THE FILTER (owner 2026-12-18, stage O3 WIRE): the page of the current word
/// of the cursor is a group also when the filter leaves its words out, and the current word has its
/// row there (an extra row, getExtraRow) - the filter is not switched by a hit of Find or a click on
/// the canvas. The extra row leaves when another word is current (a row of a word of the filter
/// stays, as every row of a decision does); its group leaves with it unless the filter has a word
/// there. A change of the current word reaches the tree from the event loop (one queued update(),
/// never inside a slot of the item view). The one exception is frame 82: under "Words to review" a
/// complete review keeps the empty tree with its text (isCompleteReview).
///
/// The cursor and the state are outside of the subtree (children of the workspace): connected by
/// PDFDeferredDeletion::connect. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrReviewModel : public QAbstractItemModel
{
    Q_OBJECT

private:
    using BaseClass = QAbstractItemModel;

public:
    enum Column
    {
        TextColumn = 0,
        ConfidenceColumn = 1,
        StateColumn = 2,
        ColumnCount = 3
    };

    enum class RowKind
    {
        None,
        Page,
        Line,
        Word,
        Block           ///< The caption of a block under "All words" (frame 61, stage O3 B5): no children, not selectable
    };

    enum Role
    {
        RowKindRole = Qt::UserRole + 1,     ///< int of RowKind
        PageIndexRole,                      ///< qlonglong, the page of the row (from 0)
        LineIdRole,                         ///< int, the line of a line row or of the word of a word row
        WordIdRole,                         ///< int, the word of a word row
        IsToReviewRole,                     ///< bool, a word to review (its text Semi Bold, frames 59, 61)
        IsOutsideDictionaryRole,            ///< bool, the dotted underline of the dictionary mark (frame 59)
        StateColorRole                      ///< int of PDFThemeColors::Color, the color of the text of the column State
    };

    /// The most runs of inserted or removed pages of one update before the tree is reset instead
    static constexpr int RESET_RUNS = 32;

    explicit PDFAppOcrReviewModel(PDFAppOcrWorkspace* workspace, QObject* parent);
    virtual ~PDFAppOcrReviewModel() override;

    virtual QModelIndex index(int row, int column, const QModelIndex& parent = QModelIndex()) const override;
    virtual QModelIndex parent(const QModelIndex& child) const override;
    virtual int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    virtual int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    virtual bool hasChildren(const QModelIndex& parent = QModelIndex()) const override;
    virtual bool canFetchMore(const QModelIndex& parent) const override;
    virtual void fetchMore(const QModelIndex& parent) override;
    virtual QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    virtual QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
    virtual Qt::ItemFlags flags(const QModelIndex& index) const override;

    /// The filter whose rows the model shows (the filter of the cursor at the last update)
    PDFOCRReviewFilter getFilter() const { return m_filter; }

    /// The pages of the top level, ascending
    const std::vector<PDFInteger>& getPages() const { return m_pages; }

    /// The row of the page (column 0); invalid when the page is no group
    QModelIndex getPageRow(PDFInteger pageIndex) const;

    /// The row of a word (column 0) of a loaded page; invalid when the page is not loaded or the word
    /// has no row (the filter leaves it out)
    QModelIndex getWordRow(const PDFOCRReviewWord& word) const;

    /// The row of a line (column 0) of a loaded page under "All words"; invalid without one
    QModelIndex getLineRow(PDFInteger pageIndex, int lineId) const;

    /// The page has its rows
    bool isPageLoaded(PDFInteger pageIndex) const { return m_loaded.count(pageIndex) > 0; }

    /// Loads the rows of the page (as fetchMore of its row); nothing for a page that is no group
    void loadPage(PDFInteger pageIndex);

    /// Removes the rows of the page (its group collapsed)
    void releasePage(PDFInteger pageIndex);

    RowKind getRowKind(const QModelIndex& index) const;
    PDFInteger getPageIndex(const QModelIndex& index) const;

    /// The word of a word row (invalid for another row)
    PDFOCRReviewWord getWord(const QModelIndex& index) const;

    /// What the menu "More" of the row is opened on (the line of a word row too)
    PDFAppOcrMenuTarget getMenuTarget(const QModelIndex& index) const;

    /// The pages loaded now and the rows of words and lines built since the creation (the bound of a
    /// document of 2 000 pages: a collapsed page builds nothing; tests)
    int getLoadedPageCount() const { return int(m_loaded.size()); }
    qint64 getBuiltRowCount() const { return m_builtRowCount; }

    /// The tree after a change of the review (see the class): only the slot of reviewChanged calls it
    /// (and the queued slot of a change of the current word)
    void update();

    /// The word whose row is in the tree only because it is the current word (invalid = none)
    const PDFOCRReviewWord& getExtraRow() const { return m_extraRow; }

    /// The groups of the filter with the page of the current word (see the class), ascending
    static std::vector<PDFInteger> getGroupPages(const PDFOCRReviewCursor* cursor, PDFOCRReviewFilter filter, const PDFOCRReviewWord& currentWord);

    /// "Words to review" of a complete review: frame 82 shows the empty tree - no group nor row of the current word
    static bool isCompleteReview(const PDFOCRReviewCursor* cursor, PDFOCRReviewFilter filter);

    // ------------------------------------------------------------------ the texts

    /// "Page 3 · 11 to review" (frame 59) and the count of the other filters
    static QString getPageText(PDFInteger pageIndex, qint64 count, PDFOCRReviewFilter filter);

    /// "78", "n/a" (frame 59): the score of the engine rounded, n/a without a score
    static QString getConfidenceText(const PDFOCRConfidence& confidence);

    /// "To review", "Corrected", "Confirmed", "Not text", empty for a word that is not reviewed and
    /// needs no review (frame 61)
    static QString getStateText(const PDFOCRWord& word, bool isToReview);

    /// The headers of the columns (frame 59)
    static QString getColumnText(int column);

    /// The text of an empty tree (frame 82 for "Words to review")
    static QString getEmptyText(PDFOCRReviewFilter filter);

    /// The accessible text of a word row: its text, its confidence, its state, the dictionary mark
    static QString getWordAccessibleText(const PDFOCRWord& word, bool isToReview, bool isOutsideDictionary);

    /// The caption of a block (frame 61): "Block 3 (Text block)"
    static QString getBlockText(int blockNumber, PDFOCRBlockType type);

    /// The caption of a block of a region (stage O4, frame 62): "Block 3 (Text block)" with the name of the region;
    /// an empty name gives the caption of the type
    static QString getBlockText(int blockNumber, PDFOCRBlockType type, const QString& regionName);

Q_SIGNALS:
    /// The rows changed by update() or by a load / release of a page (the part selects the current word again)
    void rowsUpdated();

private:
    /// The common head of a node of the internal pointer of an index
    struct Node
    {
        RowKind childKind = RowKind::None;  ///< The kind of the rows under the node
        bool isPage = false;                ///< A LoadedPage, else a LoadedLine
    };

    struct LoadedPage;

    /// The place of a word in its result (block, line, word): read in O(1) while the result is the same
    struct WordPlace
    {
        int wordId = 0;
        int block = -1;
        int line = -1;
        int word = -1;
    };

    struct LoadedLine : Node
    {
        int lineId = 0;
        int block = -1;
        int line = -1;                      ///< -1 for the caption of a block
        bool isCaption = false;             ///< The caption of the block (no words)
        std::vector<WordPlace> words;
        LoadedPage* page = nullptr;         ///< The page that holds the line
    };

    struct LoadedPage : Node
    {
        PDFInteger pageIndex = -1;
        bool hasLines = false;              ///< Rows are lines with words ("All words")
        std::vector<LoadedLine> lines;      ///< "All words"; its size is fixed while it is loaded
        std::vector<WordPlace> words;       ///< Every other filter
        std::vector<int> signature;         ///< The lines (negative ids) and words of the result at the load
    };

    void onStatePageChanged(qint64 pageIndex);
    void onStatePagesChanged();
    void onCurrentWordChanged();
    void onUpdateQueued();

    /// The extra row follows the current word (see the class; linear in the words of its page)
    void updateCurrentWordRow();

    /// The result of a page of the review; nullptr for another page
    const PDFOCRPageResult* getResult(PDFInteger pageIndex) const;

    /// The word of a place (by its place, else by its id); nullptr when it is gone
    const PDFOCRWord* findWord(const PDFOCRPageResult* result, const WordPlace& place) const;
    const PDFOCRLine* findLine(const PDFOCRPageResult* result, const LoadedLine& line) const;

    /// The lines and words of the result in the reading order (the signature of a loaded page)
    static std::vector<int> createSignature(const PDFOCRPageResult* result);

    /// Fills the rows of a loaded page from its result (no signal); \p hasExtraRow says the current
    /// word got its row outside of the filter
    void fillPage(LoadedPage* page, bool* hasExtraRow) const;

    /// The row of the page in the top level, -1 when it is no group
    int findPageRow(PDFInteger pageIndex) const;

    /// The top level follows the pages of the filter (see the class); \returns false = reset instead
    bool updatePages(const std::vector<PDFInteger>& pages);

    /// The loaded page again: dataChanged of its rows, or its rows loaded again
    void updateLoadedPage(LoadedPage* page);

    /// The rows of the words of the filter that have none yet, at their places in the reading order (R11b-4; linear in
    /// the words of the page). \returns the rows inserted
    int insertMatchingRows(LoadedPage* page);

    QVariant getPageData(int row, int column, int role) const;
    QVariant getLineData(const LoadedPage* page, int row, int column, int role) const;
    QVariant getCaptionData(const LoadedPage* page, int row, int column, int role) const;
    QVariant getWordData(const LoadedPage* page, const WordPlace& place, int column, int role) const;

    PDFOCRReviewCursor* getCursor() const;

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<PDFOCRReviewCursor> m_cursor;
    PDFOCRReviewFilter m_filter = PDFOCRReviewFilter::ToReview;
    std::vector<PDFInteger> m_pages;                                    ///< The groups, ascending (bounded by the pages of the review)
    std::map<PDFInteger, std::unique_ptr<LoadedPage>> m_loaded;         ///< The expanded pages (bounded by the groups)
    std::set<PDFInteger> m_changedPages;                                ///< Loaded pages changed since the last update
    bool m_areAllPagesChanged = false;
    qint64 m_builtRowCount = 0;
    PDFOCRReviewWord m_currentWord;                                     ///< The current word of the cursor at the last update
    PDFOCRReviewWord m_extraRow;                                        ///< The word with a row only as the current word
    bool m_isUpdateQueued = false;                                      ///< onUpdateQueued is posted
};

}   // namespace pdf

#endif // PDFAPPOCRREVIEWMODEL_H
