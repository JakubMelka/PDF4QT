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

#ifndef PDFAPPOCRFIND_H
#define PDFAPPOCRFIND_H

#include "pdfappdocumentdialogs.h"
#include "pdfappglobal.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfglobal.h"
#include "pdfocrreplacejob.h"
#include "pdfocrreviewcursor.h"
#include "pdfocrreviewedits.h"
#include "pdfocrsession.h"

#include <QCheckBox>
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QPushButton>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QWidget>

#include <map>
#include <set>
#include <vector>

namespace pdf
{

class PDFAppOcrWorkspace;
class PDFOCRDocumentState;

/// The list "Scope" of the tab Find (frame convert-ocr-find-menus), in the order of the list
enum class PDFAppOcrFindScope
{
    CurrentPage = 0,    ///< The page the canvas shows (PDFAppOcrWorkspace::getCurrentPage)
    CheckedPages = 1,   ///< The checked pages of the state
    AllResults = 2      ///< Every page of the review
};

/// What the info line under the buttons says (frames convert-ocr-find, -find-replace-all)
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrFindInfo
{
    enum class Kind
    {
        None,               ///< Nothing (the line is hidden)
        Searching,          ///< The search runs (pages counted of the pages of the scope)
        Found,              ///< Find Next showed a hit
        NotFound,           ///< The scope has no occurrence
        Replaced,           ///< Replace All replaced occurrences
        NothingReplaced,    ///< Replace All found no occurrence it may replace
        Refused,            ///< Replace All refused the replacement before the dialog (reason; R11a-9)
        Replacing,          ///< Replace All runs (pages: the page in work of totalPages; the button Stop beside it)
        ReplaceStopped      ///< Replace All was stopped (the button, a new revision, the panel built again)
    };

    Kind kind = Kind::None;
    PDFAppOcrFindScope scope = PDFAppOcrFindScope::CurrentPage;
    QString text;                       ///< The text of Find of the action
    PDFInteger pageIndex = -1;          ///< Found: the page of the hit
    int wordNumber = 0;                 ///< Found: the first word of the hit, its number in its line from 1
    QString lineStart;                  ///< Found: the start of the line (getLineStart)
    qint64 occurrences = 0;             ///< Found: of the page (CurrentPage) or of the scope; Replaced: replaced
    qint64 pages = 0;                   ///< Found: the pages of the scope with an occurrence; Replaced: pages changed; Searching: counted
    qint64 totalPages = 0;              ///< Searching: the pages of the scope
    QStringList leftOutReasons;         ///< Replaced, NothingReplaced: the reasons of the pages left out (at most MAXIMUM_LEFT_OUT)
    qint64 leftOutPageCount = 0;        ///< Replaced, NothingReplaced: all pages with an occurrence left out
    QString reason;                     ///< Refused: why
    bool isRecounted = false;           ///< Replaced: another number of occurrences than the dialog said (the pages changed meanwhile)
};

/// THE STATE OF THE SEARCH, session data of the state (PDFOCRDocumentState::getSessionData): the
/// fields, the options, the scope, the last hit and the info line. A panel built again (a change of
/// the language) restores it; a new revision keeps it.
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrFindSessionData
{
    QString findText;
    QString replaceText;
    bool isCaseSensitive = false;
    bool isWholeWords = false;
    PDFAppOcrFindScope scope = PDFAppOcrFindScope::CurrentPage;
    PDFOCRReviewWord lastHit;           ///< The word Find Next showed last (its first word)
    PDFAppOcrFindInfo info;
    bool isReplacing = false;           ///< A Replace All of the part runs (a part built again says that it ended)
};

/// One stop of Find Next: the hits of the session, whose first word is the same word, are one stop
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrFindStop
{
    PDFInteger pageIndex = -1;
    int wordId = 0;             ///< The first word of the hit
    int wordIndex = -1;         ///< Its place in the reading order of the page (PDFOCRPageResult::getWords)
    int lineId = 0;
};

/// THE OCCURRENCES OF ONE TEXT PER PAGE (a child of the part, no widget). The search of the
/// session (PDFOCRSession::find with FindOptions - the one matcher, nothing of it is repeated
/// here) gives the hits of a page; this class keeps only their NUMBER per page for one key (the text
/// and the options) while the page is not changed: a change of a page (PDFOCRDocumentState::pageChanged)
/// forgets that page, a bulk change (pagesChanged) or a new revision forgets all.
///
/// THE PASS (start): the pages of a request without a number are counted page by page FROM THE
/// EVENT LOOP - in one turn as many pages as hold WORDS_PER_TURN words together (at least one
/// page), then a queued continuation (no timer, no nested loop) - so a search over 2 000 pages of
/// hundreds of thousands of words never holds the GUI thread for long (measured: one call of
/// PDFOCRSession::find over 500 000 words in 2 000 pages takes 40 - 180 ms, one page 0.05 - 0.15 ms).
/// The request has a generation: a new request (start, cancel), a new key, a new revision and the
/// retire of the part end it - its continuation does nothing then. finished() is emitted last, from
/// the event loop, when the pages of the request are counted.
///
/// Bounds: the numbers kept - one per page of the document; a turn - WORDS_PER_TURN words or one
/// page (a page holds at most PDFOCRValidator::MaximumWordsPerPage words). GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrFindCounter : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    static constexpr qint64 WORDS_PER_TURN = 20000;

    explicit PDFAppOcrFindCounter(PDFAppOcrWorkspace* workspace, QObject* parent);
    virtual ~PDFAppOcrFindCounter() override;

    /// The text and the options of the numbers; another key forgets every number and ends the request
    void setKey(const QString& text, const PDFOCRSession::FindOptions& options);

    /// The number of the occurrences of the page; -1 = not counted (or the page changed since)
    int getCount(PDFInteger pageIndex) const;

    /// Counts the page now when its number is not known (one call of the search of one page)
    int countPage(PDFInteger pageIndex);

    /// The pages of \p pages without a number
    std::vector<PDFInteger> getMissingPages(const std::vector<PDFInteger>& pages) const;

    /// Starts the pass over the pages without a number (see the class); the generation of the
    /// request is returned. Without a missing page finished() comes from the event loop all the same.
    quint64 start(const std::vector<PDFInteger>& pages);

    /// Ends the request (its continuation and its finished() do nothing)
    void cancel();

    bool isRunning() const { return m_isRunning; }
    quint64 getGeneration() const { return m_generation; }

    /// The pages of the request and the pages of it counted so far (the info line "Searching…")
    qint64 getRequestPageCount() const { return qint64(m_requestPages.size()); }
    qint64 getRequestDoneCount() const { return m_requestDone; }

    /// The pages counted by the search since the creation (tests: the budget of the numbers)
    qint64 getCountedPageCount() const { return m_countedPageCount; }

    /// The turns of the event loop the passes took since the creation (tests)
    qint64 getTurnCount() const { return m_turnCount; }

Q_SIGNALS:
    /// The pages of the request \p generation are counted (emitted last, from the event loop)
    void finished(quint64 generation);

    /// A turn of the pass counted pages (emitted last)
    void progressed(quint64 generation);

private:
    void onStatePageChanged(qint64 pageIndex);
    void onStatePagesChanged();
    void onContinue(quint64 generation);

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QString m_text;
    PDFOCRSession::FindOptions m_options;
    std::map<PDFInteger, int> m_counts;         ///< Bounded by the pages of the document
    std::vector<PDFInteger> m_requestPages;     ///< The pages of the request, ascending
    size_t m_requestNext = 0;                   ///< The next page of the request to count
    qint64 m_requestDone = 0;
    quint64 m_generation = 0;
    bool m_isRunning = false;
    qint64 m_countedPageCount = 0;
    qint64 m_turnCount = 0;
};

/// The list Scope: a list of the Settings tab (PDFAppOcrChoiceBox) whose second lines are the
/// numbers of now - computed when the list opens (frame convert-ocr-find-menus: "Page 3 · 196
/// words", "48 pages, 43 with a result", "43 pages with a result"), never per change of a page.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrFindScopeBox : public PDFAppOcrChoiceBox
{
    Q_OBJECT

private:
    using BaseClass = PDFAppOcrChoiceBox;

public:
    static constexpr int LIST_WIDTH = 300;

    explicit PDFAppOcrFindScopeBox(PDFAppOcrWorkspace* workspace, QWidget* parent);
    virtual ~PDFAppOcrFindScopeBox() override;

    /// The items with the numbers of now (the value stays)
    void updateChoices();

    virtual void showPopup() override;

private:
    QPointer<PDFAppOcrWorkspace> m_workspace;
};

/// THE TAB FIND OF THE RIGHT PANEL (feature FindTab, stage O3; frames convert-ocr-find 83,
/// -find-menus 84, -find-replace-all 85): a part in the page of the tab (PDFAppOcrToolParts::findPage),
/// made by its tool contribution (PDFAppOcrFindContribution) again with every panel.
///
/// Top to bottom: the card with the fields "Find" and "Replace", the list "Scope"
/// (PDFAppOcrFindScopeBox), the check boxes "Case sensitive" and "Whole words", the buttons
/// "Find Next" and "Replace All…", the info line; the note under the card. Enter in Find is Find
/// Next. An empty Find disables both buttons with the reason (tooltip and accessible description).
///
/// THE PAGES OF THE SCOPE (getScopePages): the pages of the review (PDFOCRReviewCursor::isReviewPage -
/// an outdated or parked result is no page of it, a Pending one is) of the scope, ascending.
///
/// FIND NEXT (findNext): the occurrences are those of the search of the session (the counter above:
/// page by page from the event loop while a page has no number). THE ORDER: the pages ascending, in a
/// page the reading order of its result (blocks, lines, words) by the first word of a hit; the hits
/// with the same first word are ONE stop (a word with two occurrences is shown once). Find Next goes
/// from the current word of the cursor (or, without one, from before the first word of the current
/// page) to the first stop AFTER it, over the end of the scope to its start again (the only stop is
/// its own successor). The stop is shown by PDFOCRReviewCursor::setCurrentWord on the first word of
/// the hit (coordinator's decision 2) - the canvas and the tree follow the cursor by themselves.
/// "Found on page 3, word 7 of the line “This chapter summarizes…”. 2 occurrences on this page." (the
/// scope Current page) or "… 7 occurrences on 5 pages." (a scope of more pages); nothing found:
/// "“…” was not found …". A hit on a Pending page is shown (it is a page of the review) but never
/// replaced.
///
/// REPLACE ALL (replaceAll): the occurrences of the scope are counted, the pages that may be edited
/// now are PDFOCRReviewEdits::getEditablePages of the pages with an occurrence; the dialog of frame
/// 85 (PDFAppDocumentChoiceDialog, opened without a nested event loop, owned by the part) says the
/// count and the pages, lists at most MAXIMUM_ROWS occurrences (page + context; above it one row "…
/// and N more occurrences") and the reasons of the pages left out (at most MAXIMUM_LEFT_OUT, then "…
/// and N more pages"). "Replace All" runs at the answer with the key of its dialog (the text, the
/// replacement, the options) and on the pages it listed that may be edited at the answer - a field
/// changed meanwhile does not cancel it, a page delivered meanwhile is not replaced (R11a-15,
/// R11b-6) - by one PDFOCRReplaceJob (stage O7: computed off the GUI thread, taken over at once as ONE undo
/// step; its contract P1 - P8). While it runs both buttons are disabled with the reason; after
/// REPLACE_PROGRESS_DELAY the info line shows the page in work with the button Stop. Stop, a new revision, a project
/// loaded over the results and the end of the part replace nothing; a change of a field meanwhile changes nothing of
/// it. The review goes on: a page corrected meanwhile is computed again. At the end the info line says what was
/// replaced, what was left out, and that the occurrences were counted again when their number
/// differs from the dialog's. announcementRequested gives the texts for a screen reader. Without an occurrence on an editable page no dialog opens: the info
/// line says why. A replacement the session would make a wrong word of is refused before the dialog
/// with the reason (getReplacementRefusal: longer than PDFOCRValidator::MaximumTextLength or not a
/// valid text; a space while the search text has none - a hit inside one word would become ONE word
/// with a space, the session splits only the lines of a phrase; more words than
/// PDFOCRReviewEdits::MaximumAlignedLineWords), and a page whose phrase hit lies on a line above
/// that bound - as it is, or as the replacement would make it (counted from the hits of the session)
/// - is left out with getLineTooLongText, at the dialog and again at the answer. An empty replacement removes: the dialog says
/// "Remove …" and that words which become empty are marked as not text. One Replace of a single hit
/// has no control in the frames and is not built.
///
/// THE PERMISSION CopyContent (decision D): the info line and the rows of the dialog show the text of
/// the document (they are the review), but no label of the part or of the dialog lets text be
/// selected, copied or dragged (Qt::NoTextInteraction). The fields Find and Replace hold what the
/// user typed, not text of the document.
///
/// The state of the search is session data (PDFAppOcrFindSessionData). A part: a child of the page
/// of the tab, closed with the panel; the workspace, its state and its cursor are held by QPointer
/// and connected by PDFDeferredDeletion::connect. The hook retire() ends a running Replace All. Signals:
/// announcementRequested, statusChanged (emitted last). GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrFindPart : public QWidget, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    static constexpr int MAXIMUM_ROWS = 15;         ///< Occurrences listed by the dialog (the old dialog's preview)
    static constexpr int MAXIMUM_LEFT_OUT = 3;      ///< Reasons of the pages left out listed
    static constexpr int LINE_START_LENGTH = 24;    ///< Characters of the start of a line in the info line
    static constexpr int CONTEXT_BEFORE = 20;       ///< Characters before a hit in a row of the dialog
    static constexpr int CONTEXT_AFTER = 28;        ///< Characters after a hit in a row of the dialog
    static constexpr int MAXIMUM_CONTEXT = 256;     ///< Characters of a row of the dialog at most
    static constexpr int DIALOG_WIDTH = 560;
    static constexpr int REPLACE_POLL_INTERVAL = 100;       ///< Milliseconds between two reads of the progress of Replace All
    static constexpr int REPLACE_PROGRESS_DELAY = 300;      ///< A shorter Replace All shows no progress
    static constexpr const char* OBJECT_NAME = "ocrFindPart";

    explicit PDFAppOcrFindPart(PDFAppOcrWorkspace* workspace, QWidget* parent);
    virtual ~PDFAppOcrFindPart() override;

    /// Registers the tool contribution of the tab Find (WIRE adds the call to
    /// PDFAppToolGUIOcrRegistration::registerParts; it sets the feature FindTab built)
    static void registerPart();

    /// THE ENTRY OF Ctrl+F: the field Find gets the focus with its text selected (WIRE switches to
    /// the tab first)
    void focusFindField();

    // ------------------------------------------------------------------ the controls (tests)

    PDFLineEdit* getFindField() const { return m_findField.data(); }
    PDFLineEdit* getReplaceField() const { return m_replaceField.data(); }
    PDFAppOcrFindScopeBox* getScopeBox() const { return m_scopeBox.data(); }
    QCheckBox* getCaseSensitiveBox() const { return m_caseSensitiveBox.data(); }
    QCheckBox* getWholeWordsBox() const { return m_wholeWordsBox.data(); }
    QPushButton* getFindNextButton() const { return m_findNextButton.data(); }
    QPushButton* getReplaceAllButton() const { return m_replaceAllButton.data(); }
    PDFLabel* getInfoLabel() const { return m_infoLabel.data(); }
    PDFLabel* getNoteLabel() const { return m_noteLabel.data(); }
    PDFAppOcrFindCounter* getCounter() const { return m_counter.data(); }
    PDFAppDocumentChoiceDialog* getReplaceDialog() const { return m_replaceDialog.data(); }
    QPushButton* getStopButton() const { return m_stopButton.data(); }
    PDFOCRReplaceJob* getReplaceJob() const { return m_replaceJob.data(); }

    // ------------------------------------------------------------------ the actions

    /// Find Next (see the class): at once when every page of the scope has its number, else after
    /// the pass. \returns false when nothing is searched (empty text, no state)
    bool findNext();

    /// Replace All… (see the class): opens the dialog when the numbers are known, else after the
    /// pass. \returns false when nothing is searched
    bool replaceAll();

    /// A Find Next or a Replace All waits for the pass
    bool isSearching() const;

    /// A confirmed Replace All runs and its end is not shown yet
    bool isReplacing() const;

    /// The pages of the scope now (see the class), ascending
    std::vector<PDFInteger> getScopePages(PDFAppOcrFindScope scope) const;

    /// The stops of the page (see the class), in their order; bounded by the hits of the page
    std::vector<PDFAppOcrFindStop> getStops(PDFInteger pageIndex) const;

    /// The text of the status bar of the last action ("Found “deve1oped” on page 3"; empty for
    /// none) - WIRE shows it
    QString getStatusText() const;

    // ------------------------------------------------------------------ the texts

    static QString getScopeText(PDFAppOcrFindScope scope);
    static QString getScopeIconName(PDFAppOcrFindScope scope);
    static QString getScopeNoteText();
    static QString getNoteText();
    static QString getEmptyTextReason();

    /// Why the buttons are disabled while Replace All runs; its announcements (announcementRequested)
    static QString getReplacingReason();
    static QString getReplaceStartedText(qint64 pages);
    static QString getReplaceProgressText(int percent);
    static QString getInfoText(const PDFAppOcrFindInfo& info);
    static QString getStatusText(const PDFAppOcrFindInfo& info);
    static QString getDialogTitle(qint64 occurrences, const QString& text, const QString& replacement, qint64 pages);
    static QString getDialogText();

    /// The text of the dialog for \p replacement (an empty one adds getEmptyReplacementText)
    static QString getDialogText(const QString& replacement);
    static QString getEmptyReplacementText();
    static QString getRecountedText();
    static QString getSpaceInReplacementText();

    /// Why Replace All refuses to replace \p text by \p replacement before its dialog (empty = it
    /// does not; see the class)
    static QString getReplacementRefusal(const QString& text, const QString& replacement);
    static QString getMoreRowsText(qint64 count);
    static QString getMoreLeftOutText(qint64 count);

    /// The start of the text of a line: at most LINE_START_LENGTH characters cut after a whole word
    /// (a longer first word is cut), "…" when something is cut
    static QString getLineStart(const QString& lineText);

    /// The context of a hit at [position, position + length) of the text of its line: at most
    /// CONTEXT_BEFORE characters before it and CONTEXT_AFTER after it, cut at whole words, "…" where
    /// something is cut; at most MAXIMUM_CONTEXT characters
    static QString getContext(const QString& lineText, int position, int length);

    /// The text of the line as the search of the session sees it (the words that are not Not text,
    /// joined by one space) and the offsets of its words in it; bounded by the words of the line
    static QString getLineText(const PDFOCRLine& line, std::map<int, int>* wordOffsets);

Q_SIGNALS:
    /// The status text has changed (WIRE: the status bar of the tool)
    void statusChanged();

    /// A text for a polite announcement of the accessibility (plain text, never empty): the end of Find Next and
    /// Replace All (the info line); of a Replace All that shows its progress also the start and at most every tenth of
    /// its pages. The receiver sends it as it is.
    void announcementRequested(const QString& text);

protected:
    virtual void retire() override;

private:
    enum class Action
    {
        None,
        FindNext,
        ReplaceAll,         ///< The dialog (after the numbers of the scope)
        ReplaceConfirmed    ///< The replacement the dialog confirmed (after the numbers counted again)
    };

    void onFindTextEdited(const QString& text);
    void onReplaceTextEdited(const QString& text);
    void onCaseSensitiveClicked(bool isChecked);
    void onWholeWordsClicked(bool isChecked);
    void onScopeChosen(int value);
    void onFindNextClicked();
    void onReplaceAllClicked();
    void onFindReturnPressed();
    void onCounterFinished(quint64 generation);
    void onCounterProgressed(quint64 generation);
    void onRevisionChanged();
    void onReplaceAnswered(PDFAppDocumentChoice choice);
    void onReplaceTimer();
    void onReplaceFinished(const pdf::PDFOCRReplaceReport& report);
    void onStopClicked();

    PDFOCRDocumentState* getState() const;
    PDFOCRReviewCursor* getCursor() const;

    /// The session data of the search; nullptr without a state
    PDFAppOcrFindSessionData* getSessionData() const;

    PDFOCRSession::FindOptions getOptions() const;

    /// Starts an action: at once when the numbers are known, else the pass
    bool requestAction(Action action);
    void runAction(Action action);
    void runFindNext();
    void runReplaceAll();
    void runReplaceConfirmed();

    /// The end of a confirmed Replace All: the controls and the info line of now; emits
    void finishReplace(const PDFAppOcrFindInfo& info);

    /// Emits (last) the text of the info line as an announcement and statusChanged
    void announceInfo();

    /// The pages of \p pages Replace All of \p text by \p replacement may change now (see the class);
    /// \p hasLongLine: a page was left out for a line above the bound of the alignment, as it is or
    /// as the replacement would make it
    std::vector<PDFInteger> getReplaceablePages(const PDFOCRReviewEdits& edits, const std::vector<PDFInteger>& pages, const QString& text,
                                                const QString& replacement, const PDFOCRSession::FindOptions& options, bool* hasLongLine) const;

    /// The search state changed (a field, an option, the scope): the numbers of another key, the
    /// waiting action ended, the info line cleared
    void onSearchChanged();

    void setInfo(const PDFAppOcrFindInfo& info);
    void updateInfo();
    void updateButtons();

    /// The dialog of frame 85 for the editable pages; \returns it
    PDFAppDocumentChoiceDialog* openReplaceDialog(const std::vector<PDFInteger>& editablePages, qint64 occurrences, const QStringList& leftOutReasons, qint64 leftOutPageCount);

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<PDFLineEdit> m_findField;
    QPointer<PDFLineEdit> m_replaceField;
    QPointer<PDFAppOcrFindScopeBox> m_scopeBox;
    QPointer<QCheckBox> m_caseSensitiveBox;
    QPointer<QCheckBox> m_wholeWordsBox;
    QPointer<QPushButton> m_findNextButton;
    QPointer<QPushButton> m_replaceAllButton;
    QPointer<PDFLabel> m_infoLabel;
    QPointer<PDFLabel> m_noteLabel;
    QPointer<PDFAppOcrFindCounter> m_counter;           ///< A child
    QPointer<PDFAppDocumentChoiceDialog> m_replaceDialog;   ///< Parented to the window, owned by the part (setOwner)
    Action m_pendingAction = Action::None;
    quint64 m_pendingGeneration = 0;

    // What the open dialog replaces (the fields cannot change while it is open: it is modal)
    QString m_replaceText;
    QString m_replaceReplacement;
    PDFOCRSession::FindOptions m_replaceOptions;
    PDFAppOcrFindScope m_replaceScope = PDFAppOcrFindScope::CurrentPage;
    std::vector<PDFInteger> m_replacePages;     ///< The editable pages the dialog listed, ascending
    qint64 m_replaceOccurrences = 0;            ///< The occurrences the dialog said

    // The running Replace All
    QPointer<QWidget> m_infoRow;                ///< The info line with the button Stop
    QPointer<QPushButton> m_stopButton;
    QPointer<PDFOCRReplaceJob> m_replaceJob;    ///< A child
    QPointer<QTimer> m_replaceTimer;            ///< A child; runs only while the job runs (another thread computes)
    QElapsedTimer m_replaceTime;
    PDFAppOcrFindInfo m_replaceInfo;            ///< What the answer of the dialog knew (its left out pages)
    QPointer<QWidget> m_replaceFocus;           ///< Where the disabled button Replace All left the focus (nullptr = it had none)
    int m_announcedTenths = 0;
    bool m_isReplacing = false;
    bool m_isReplaceShown = false;
};

/// The tool contribution of the tab Find: the part in the page of the tab, at attach and again at
/// every attachPanel (the panel built again)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrFindContribution : public PDFAppOcrToolContribution
{
public:
    virtual void attach(const PDFAppOcrToolParts& parts) const override;
    virtual void attachPanel(const PDFAppOcrToolParts& parts) const override;

    /// The part in the page of the tab Find of \p parts (nullptr without a page); a part already
    /// there is kept
    static PDFAppOcrFindPart* createPart(const PDFAppOcrToolParts& parts);

    /// The part of the page of the tab (nullptr = none)
    static PDFAppOcrFindPart* getPart(QWidget* findPage);
};

}   // namespace pdf

#endif // PDFAPPOCRFIND_H
