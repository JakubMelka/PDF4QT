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

#ifndef PDFAPPEDITCONTENTFIND_H
#define PDFAPPEDITCONTENTFIND_H

#include "pdfappglobal.h"
#include "pdfcontentcommands.h"
#include "pdfcontentsearch.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocument.h"

#include <QFrame>
#include <QFutureWatcher>
#include <QObject>
#include <QPointer>
#include <QString>

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

class QAbstractButton;
class QEvent;
class QKeyEvent;
class QLineEdit;
class QPushButton;

namespace pdf
{

class PDFAppCancelFlag;
class PDFAppEditContentCanvas;
class PDFAppEditContentContext;
class PDFAppEditContentRegistry;
class PDFDocumentTextIndex;
class PDFLabel;
class PDFSegmentedControl;
struct PDFContentChange;

// Edit Content, stage E2, package P23 (Find and Replace, clipboard). Plan: zadani_gui.md 4.14
// (the controller of the search lives as long as the tool), the frame -text-find-replace;
// zadani_jadro.md 4.7 (the search is the core file pdfcontentsearch.*); pe2_packages.md, the note
// P23 and "Frames against the plan" 19, 23, 24. What the registry gets: the action FIND of
// PDFAppEditContentActionIds (answers search.find; a toggle of the toolbar:
// PDFAppEditContentMenuIds::TOOLBAR, GROUP_TOOLBAR_MODES, order 200), the panel as a canvas widget
// entry of the place FloatingPanel (a part: it keeps no state), the highlights of the matches as a
// scene overlay (the layer Markers), and the controller with the matches and the search over all
// pages as the object of a service entry (PDFAppEditContentServiceIds::FIND), a child of the
// context.

/// The result of the count of the matches in the original document (a worker, PDFDocumentTextSearch over
/// PDFDocumentTextIndex): a plain value
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentFindCount
{
public:
    std::shared_ptr<const PDFDocumentTextIndex> index;  ///< The text index (built by the job, when it was not given one)
    std::map<PDFInteger, qint64> pageCounts;            ///< The matches per page (pages without one are not there)
    bool isTruncated = false;                           ///< More matches than PDFAppEditContentFindController::MAXIMUM_DOCUMENT_MATCHES
    bool isCanceled = false;
};

using PDFAppEditContentFindCountPointer = std::shared_ptr<const PDFAppEditContentFindCount>;

/// The controller of Find and Replace (the service FIND): the query, the replacement, the options, the matches
/// of the shown page and the current one, the count in the document, the moves to the pages with matches and
/// the replacements (zadani_jadro.md 4.7: one match, Replace All as one macro over every page with a match).
///
/// - The options are values of PDFAppEditContentOptions (OPTION_*: Match case, Whole words, All pages and
///   whether the panel is shown; zadani_gui.md 4.26), the texts are kept here: a rebuild of the parts keeps
///   all of them.
/// - The matches of the shown page are searched by PDFContentTextSearch over the container of the edited
///   root (the text objects not hidden in the editor), again after every change of the query, of an option,
///   of the page, of its container (modelChanged) and of the hidden flags (editorStateChanged - a reference
///   without a node is a change of any node of its container); the searches are coalesced into one from the
///   event loop.
/// - The count in the document (owner 2026-11-28, "Frames against the plan" 19): one job of a worker
///   (QtConcurrent::run; the text index of the original document is built once and kept, then
///   PDFDocumentTextSearch counts the matches per page), started by a new query or option - a new query drops
///   the old count. The pages the session has changed, the shown page and the pages Replace All has loaded are
///   counted from their edited text instead. R12-6: the index is built from the document with the objects the
///   session replaces set (PDFContentEditSession::getDocumentWithReplacedObjects: a Unicode value given to a glyph
///   of a font counts on the pages never loaded too), so the two numbers count the same text; a change of that
///   table (its revision, also by undo / redo) builds the index again and counts again.
/// - All pages: Next behind the last match of the page moves to the next page with a match (the count of the
///   job tells which; without it the search stays on the page); Replace All loads every page with a match
///   (PDFContentEditSession::requestContainer, its progress is the counter line), then replaces all matches
///   in one macro.
/// - Locks (R7-4): a match in a text, which the user may not change (PDFAppEditContentContext::
///   isNodeChangeable), is found and shown, but never replaced.
///
/// Threads and ownership: a child of the context (GUI thread). The job gets plain values and shared pointers
/// only (the document, the index, the cancel flag) and returns by its QFutureWatcher (a child); the
/// destructor and retire() cancel it without waiting. Every signal is emitted last.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentFindController : public QObject, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// The names of the options (PDFAppEditContentOptions; bool, default false)
    static constexpr const char* OPTION_PANEL_SHOWN = "findPanelShown";
    static constexpr const char* OPTION_MATCH_CASE = "findMatchCase";
    static constexpr const char* OPTION_WHOLE_WORDS = "findWholeWords";
    static constexpr const char* OPTION_ALL_PAGES = "findAllPages";

    /// The most matches of the shown page and of the count in the document
    static constexpr size_t MAXIMUM_PAGE_MATCHES = PDFContentTextSearch::MAXIMUM_MATCHES;
    static constexpr size_t MAXIMUM_DOCUMENT_MATCHES = 100000;

    explicit PDFAppEditContentFindController(PDFAppEditContentContext* context, QObject* parent);
    virtual ~PDFAppEditContentFindController() override;

    // ---- the panel ----

    bool isPanelVisible() const;
    void setPanelVisible(bool isVisible);

    /// Shows the panel and asks it for the keyboard focus of the field Find (Ctrl+F)
    void showAndFocus();

    // ---- the query and the options ----

    const QString& getQuery() const { return m_query; }
    void setQuery(const QString& query);
    const QString& getReplacement() const { return m_replacement; }
    void setReplacement(const QString& replacement);

    PDFContentTextSearchOptions getSearchOptions() const;
    bool isAllPages() const;
    void setMatchCase(bool isMatchCase);
    void setWholeWords(bool isWholeWords);
    void setAllPages(bool isAllPages);

    // ---- the matches ----

    /// The matches of the shown page (the container of the edited root, getMatchesContainer) and the current one
    /// (-1 = none)
    const std::vector<PDFContentTextSearchMatch>& getMatches() const { return m_matches; }
    const PDFContentContainerKey& getMatchesContainer() const { return m_matchesKey; }
    int getCurrentIndex() const { return m_currentIndex; }

    /// The count of the matches in the document: no value while it is counted or without a query
    std::optional<qint64> getDocumentCount() const { return m_documentCount; }
    bool isDocumentCountTruncated() const { return m_isDocumentCountTruncated; }
    bool isCounting() const { return m_watcher != nullptr || (m_indexWatcher != nullptr && !m_query.trimmed().isEmpty()); }

    /// Replace All over more pages is in progress (the pages with matches are being loaded)
    bool isReplacing() const { return !m_replacePages.empty(); }

    /// The line of the panel under the options (the counter, the progress, the result, the note)
    QString getCounterText() const;

    /// Next / Previous (also over the pages for All pages), the current match is brought into the view and its
    /// text object selected
    void findNext();
    void findPrevious();

    /// The replacements are possible now (the editing is allowed, a query, a match, not replacing)
    bool canReplace() const;

    /// Replaces the current match (its parts in more objects in one undo step)
    void replaceCurrent();

    /// Replaces every match of the page (This page) or of the document (All pages) as one undo step
    void replaceAll();

    /// Searches the shown page now (the coalesced search runs from the event loop otherwise; tests)
    void searchNow();

    // ---- FX9 (review R11) ----

    /// The number of the matches of the shown page inside of the forms it uses (R11-4: found, shown and counted, never
    /// replaced in this stage)
    int getFormMatchCount() const;

    /// The text of the status bar while the panel is shown (frame -text-find-replace: "Find and Replace · match 2 of
    /// 5 on this page · Enter goes to the next match"); empty, when the panel is hidden
    QString getStatusText() const;

    // ---- FX12 (review R13) ----

    /// The match part of the line of the counter ("Match 2 of 5 on this page"), which the panel announces when the
    /// current match changes; empty without a current match
    QString getMatchText() const;

    /// The searches of a container (the shown page, a page of the session counted, a page of Replace All) so far - the
    /// tests of the cost of Next over the pages
    int getContainerSearchCount() const { return m_containerSearchCount; }

Q_SIGNALS:
    /// Anything of the state changed (the matches, the current one, the count, the texts, the options)
    void changed();

    /// showAndFocus: the panel gives its field Find the keyboard focus
    void focusRequested();

protected:
    /// The hook of PDFDeferredDeletion::retire: the job is canceled, the queued search dropped; emits nothing
    virtual void retire() override;

private:
    /// The values of a Replace All, taken at the press (R11-1): the load of the pages and the wait for the count use
    /// them, a change of any of them cancels the Replace All
    struct ReplaceRequest
    {
        QString query;
        QString replacement;
        PDFContentTextSearchOptions options;
    };

    /// The number of the uncounted pages of the session counted in one turn of the event loop (R11-14)
    static constexpr size_t SESSION_COUNT_SLICE = 8;

    void connectSession();
    void scheduleSearch();
    void onSearchQueued();
    void onSelectQueued();
    void onCountSliceQueued();
    void onIndexFinished();

    /// Cancels a pending Replace All and a wait for its count (a change of the query, the replacement, an option, the
    /// scope or the close of the panel); \returns true, when one was pending (the result text says so)
    bool cancelReplace();

    /// The replacement may be written: a refused character stops the action (a result text), a character, which goes
    /// to a fallback font or has no font, shows the notice of the typing (R11-6); \returns false, when refused
    bool checkReplacement(const ReplaceRequest& request, const std::vector<PDFContentTextSearchMatch>& matches);

    /// Starts the load of the pages of Replace All for the request (the count is there)
    void startReplaceLoad();

    /// The index of the original document in a job of its own (a new query does not cancel it, R11-14)
    void startIndex();
    void stopIndex();

    /// The matches of a container with the forms it uses for a query and options (R11-4)
    std::vector<PDFContentTextSearchMatch> findInContainer(const PDFContentContainerPointer& container, const QString& query, const PDFContentTextSearchOptions& options);

    /// The text of a pending move to another page is consumed: the selection of the match follows from the event loop
    void finishPendingMove(bool isPageSearched);

    /// The text, which says what happened to the matches in forms (R11-4); empty for none
    static QString getFormMatchesKeptText(int count);
    void onOptionChanged(const QString& name);
    void onPageChanged();
    void onContainerChanged();
    void onSessionReplaced();
    void onModelChanged(const pdf::PDFContentChange& change);
    void onEditorStateChanged(const pdf::PDFContentNodeReference& node);
    void onContainerLoaded(const pdf::PDFContentContainerKey& key);
    void onContainerFailed(const pdf::PDFContentContainerKey& key, const QString& errorText);
    void onCountFinished();

    /// The search of the shown page (no signal)
    void search();

    /// The count job for the query and the options of now (the old one canceled)
    void startCount();
    void stopCount();

    /// The count in the document from the count of the job and the edited pages
    void updateDocumentCount();

    /// The matches of a page in the session for the query and the options of now (its container loaded; the hidden
    /// text objects left out; with the forms it uses)
    std::vector<PDFContentTextSearchMatch> findInContainer(const PDFContentContainerPointer& container);

    /// The matches of the pages, which the session has edited, loaded or shows (their count, cached by version)
    qint64 getSessionCount(PDFInteger pageIndex);

    /// The pages with a match (the count of the job and of the session), ascending. Nothing is searched here (R13-8): a
    /// page of the session, whose count is not cached for its version, is left out and \p isComplete set to false - the
    /// caller waits for the slices of updateDocumentCount
    std::vector<PDFInteger> getPagesWithMatches(bool* isComplete);

    /// R11-6: the notice of the first character of the replacement, which goes to a fallback font or has no font
    void showEncodingNotice(const std::optional<char32_t>& fallback, const QString& fallbackFont, const std::optional<char32_t>& withoutFont, const QString& missingFont);

    /// Moves to the next / previous page with a match (All pages); false, when there is none
    bool moveToPage(int direction);

    void selectCurrent();
    void finishReplaceAll();
    void setResultText(const QString& text);

    /// Replaces the matches in their container by \p replacement (one command per text object, R11-9); \returns the
    /// number of replaced matches (\p skipped: in a text, which may not be changed; \p formSkipped: in a form, R11-4);
    /// false in \p isAlive, when the tool was closed by a command
    int replaceMatches(const PDFContentContainerKey& key, const std::vector<PDFContentTextSearchMatch>& matches, const QString& replacement, int* skipped, int* formSkipped, bool* isAlive);

    using Watcher = QFutureWatcher<PDFAppEditContentFindCountPointer>;

    QPointer<PDFAppEditContentContext> m_context;
    QString m_query;
    QString m_replacement;
    std::vector<PDFContentTextSearchMatch> m_matches;
    PDFContentContainerKey m_matchesKey;
    int m_currentIndex = -1;
    int m_pendingMove = 0;                              ///< +1 / -1: the page was switched by Next / Previous, the first / last match becomes current
    QString m_resultText;                               ///< The result of the last Replace All (until the next query)
    std::shared_ptr<const PDFDocumentTextIndex> m_index;  ///< The text index of the original document (built by the first count)
    std::map<PDFInteger, qint64> m_indexCounts;         ///< The count of the job per page
    bool m_hasIndexCounts = false;
    bool m_isIndexCountTruncated = false;
    std::optional<qint64> m_documentCount;
    bool m_isDocumentCountTruncated = false;
    std::map<PDFInteger, std::pair<quint64, qint64>> m_sessionCounts;  ///< Page -> (version of its container, count)
    std::set<PDFInteger> m_loadedPages;                 ///< Pages loaded by Replace All
    std::set<PDFContentContainerKey> m_replacePages;    ///< Replace All waits for these containers
    std::vector<PDFContentContainerKey> m_replaceOrder; ///< Replace All: every page with a match, ascending
    size_t m_replaceTotal = 0;
    bool m_isReplaceWaitingForCount = false;            ///< Replace All waits for the count of the job
    QPointer<Watcher> m_watcher;
    std::shared_ptr<PDFAppCancelFlag> m_cancelFlag;
    bool m_isSearchQueued = false;
    bool m_isRetired = false;

    // FX9 (review R11)
    using IndexWatcher = QFutureWatcher<std::shared_ptr<const PDFDocumentTextIndex>>;

    static std::shared_ptr<const PDFDocumentTextIndex> buildIndex(PDFDocumentPointer document, std::shared_ptr<PDFAppCancelFlag> cancelFlag);

    std::optional<ReplaceRequest> m_replaceRequest;     ///< R11-1: the values of a pending Replace All
    quint64 m_matchesVersion = 0;                       ///< The version of the container the matches were searched in
    QPointer<IndexWatcher> m_indexWatcher;              ///< R11-14: the job of the index
    std::shared_ptr<PDFAppCancelFlag> m_indexCancelFlag;
    bool m_isIndexFailed = false;                       ///< The index of the document could not be built (R11-19)
    std::set<PDFContentContainerKey> m_requestedForms;  ///< R11-4: forms of the shown page requested from the session
    bool m_isSelectQueued = false;                      ///< R11-5: the selection of the current match follows from the event loop
    bool m_isCountSliceQueued = false;                  ///< R11-14: the session pages are counted in slices
    int m_moveHops = 0;                                 ///< R11-4: the pages passed by one Next / Previous without a match of the page search

    // FX12 (review R13)
    int m_containerSearchCount = 0;
    int m_waitingMove = 0;                              ///< R13-8: +1 / -1: Next / Previous over the pages waits for the counts of the session pages
    quint64 m_indexRevision = 0;                        ///< R12-6: the revision of the replaced objects of the session, for which m_index was built
    quint64 m_indexBuildRevision = 0;                   ///< R12-6: the revision, for which the running job of the index builds it
    PDFDocumentPointer m_indexDocument;                 ///< R12-6: the document with the replaced objects of that revision (the index and the count read it)
    bool m_isReplaceWaitingForSlices = false;           ///< R13-8: Replace All over the pages waits for the counts of the session pages
};

/// The panel Find and Replace over the canvas (frame edit-content-v2-text-find-replace, panel-find: 404 px wide,
/// padding 12, gap 10). A part (a child of the canvas, it dies with it): it keeps no state - everything is in
/// the controller, which it holds by QPointer and follows by its signal changed (PDFDeferredDeletion::connect);
/// it shows and hides itself as the option of the controller says. Enter in a field goes to the next match,
/// Shift+Enter to the previous one, Esc closes the panel.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentFindPanel : public QFrame
{
    Q_OBJECT

private:
    using BaseClass = QFrame;

public:
    /// Sizes of the frame
    static constexpr int PANEL_WIDTH = 404;
    static constexpr int PADDING = 12;
    static constexpr int GAP = 10;

    explicit PDFAppEditContentFindPanel(PDFAppEditContentContext* context, QWidget* parent);
    virtual ~PDFAppEditContentFindPanel() override;

    // ---- the widgets (tests) ----
    QLineEdit* getFindField() const { return m_findField.data(); }
    QLineEdit* getReplaceField() const { return m_replaceField.data(); }
    QPushButton* getMatchCaseChip() const { return m_matchCaseChip.data(); }
    QPushButton* getWholeWordsChip() const { return m_wholeWordsChip.data(); }
    PDFSegmentedControl* getScopeControl() const { return m_scopeControl.data(); }
    PDFLabel* getCounterLabel() const { return m_counterLabel.data(); }
    QPushButton* getPreviousButton() const { return m_previousButton.data(); }
    QPushButton* getNextButton() const { return m_nextButton.data(); }
    QPushButton* getReplaceButton() const { return m_replaceButton.data(); }
    QPushButton* getReplaceAllButton() const { return m_replaceAllButton.data(); }
    QAbstractButton* getCloseButton() const { return m_closeButton.data(); }

protected:
    virtual void keyPressEvent(QKeyEvent* event) override;
    virtual void changeEvent(QEvent* event) override;

private:
    void retranslateTexts();
    void updateState();

    void onControllerChanged();
    void onFocusRequested();
    void onFindEdited(const QString& text);
    void onReplaceEdited(const QString& text);
    void onMatchCaseToggled(bool isChecked);
    void onWholeWordsToggled(bool isChecked);
    void onScopeChanged(int index);
    void onPreviousClicked();
    void onNextClicked();
    void onReplaceClicked();
    void onReplaceAllClicked();
    void onCloseClicked();

    QPointer<PDFAppEditContentContext> m_context;
    QPointer<PDFAppEditContentFindController> m_controller;
    QPointer<PDFLabel> m_titleLabel;
    QPointer<QAbstractButton> m_closeButton;
    QPointer<PDFLabel> m_findLabel;
    QPointer<QLineEdit> m_findField;
    QPointer<PDFLabel> m_replaceLabel;
    QPointer<QLineEdit> m_replaceField;
    QPointer<QPushButton> m_matchCaseChip;
    QPointer<QPushButton> m_wholeWordsChip;
    QPointer<PDFSegmentedControl> m_scopeControl;
    QPointer<PDFLabel> m_counterLabel;
    QPointer<QPushButton> m_previousButton;
    QPointer<QPushButton> m_nextButton;
    QPointer<QPushButton> m_replaceButton;
    QPointer<QPushButton> m_replaceAllButton;

    // FX9, R11-18: the current match is announced to assistive technology when it changes
    int m_announcedIndex = -1;
    PDFContentContainerKey m_announcedContainer;
};

/// The entries of this file for the registry
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentFind
{
public:
    PDFAppEditContentFind() = delete;

    /// Adds the entries of this file (PDFAppEditContentBuiltins::registerAll calls it): the service FIND, the
    /// action FIND, the panel (FloatingPanel) and the overlay of the highlights
    static void registerParts(PDFAppEditContentRegistry* registry);

    /// The controller of the context (the service FIND), nullptr = not registered or gone
    static PDFAppEditContentFindController* getController(const PDFAppEditContentContext* context);

    /// The job of the count (a worker): the index (built when \p index is nullptr), then the matches per page
    static PDFAppEditContentFindCountPointer count(PDFDocumentPointer document,
                                                   std::shared_ptr<const PDFDocumentTextIndex> index,
                                                   QString query,
                                                   PDFContentTextSearchOptions options,
                                                   std::shared_ptr<PDFAppCancelFlag> cancelFlag);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTFIND_H
