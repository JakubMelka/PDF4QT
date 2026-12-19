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

#ifndef PDFAPPOCRREVIEWCOMMANDS_H
#define PDFAPPOCRREVIEWCOMMANDS_H

#include "pdfappdocumentdialogs.h"
#include "pdfappglobal.h"
#include "pdfappocrcontributions.h"
#include "pdfglobal.h"
#include "pdfocrparts.h"
#include "pdfocrreviewcursor.h"

#include <QCoreApplication>
#include <QDialog>
#include <QLineEdit>
#include <QObject>
#include <QPointer>

#include <vector>

class QAction;
class QMenu;

namespace pdf
{

class PDFAppOcrWorkspace;
class PDFOCRDocumentState;
struct PDFOCRPageResult;

/// THE ITEMS OF "MORE" OF THE REVIEW PANEL AND THEIR WORK (frames convert-ocr-review-more 69, -review-context
/// 74, -review-move-line 75, -review-confirm-all 81) for one open tool: a child of the workspace (created by the
/// first menu that needs it, found again by its object name), so an item has a receiver that outlives its menu -
/// "More" is opened by the tree, by the button More of the panel and by the popup at the word on the canvas.
///
/// Every command asks getGuard first (the item is disabled with the reason as its tooltip; a refusal of a run is
/// told: the host's transient message and refused()), then makes ONE call of PDFOCRSession after
/// PDFOCRReviewEdits::getPageEditGuard (one undo step) - or of the cursor (Restore original of the current word)
/// or of PDFOCRReviewEdits (Add to user words). Text leaves the tool (Copy, Add to user words) only when
/// PDFOCRReviewEdits::getCopyTextGuard is Done. The slot of an action only takes the target and queues the work
/// (Qt reads the menu after QAction::triggered); the work re-reads the state.
///
/// Move line to block… and Confirm all on page… ask first: the dialog (PDFAppOcrMoveLineDialog, the question of
/// PDFAppOcrReviewDialogs) is parented to the window of the menu, owned by the commands (setOwner) and shown
/// without a nested event loop; its answer comes into a member slot, which checks the guard again. One dialog at a
/// time.
///
/// Emits refused() last. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrReviewCommands : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// The items of TREE in "More" (the other items are registered by the canvas and the rerun)
    enum class Command
    {
        MergeWithNext,          ///< WORD 30
        SplitAtCursor,          ///< WORD 40
        RestoreOriginal,        ///< WORD 60
        DeleteWord,             ///< WORD 70
        MergeWithNextLine,      ///< LINE 20
        SplitLineAfterWord,     ///< LINE 30
        MoveLineToBlock,        ///< LINE 40
        MoveUp,                 ///< LINE 50
        MoveDown,               ///< LINE 60
        CopyItem,               ///< COPY 10
        CopyPage,               ///< COPY 20
        AddToUserWords,         ///< PAGE 10
        ConfirmAllOnPage        ///< PAGE 20
    };

    explicit PDFAppOcrReviewCommands(PDFAppOcrWorkspace* workspace);
    virtual ~PDFAppOcrReviewCommands() override;

    /// The commands of the workspace (created as its child at the first call); nullptr without a workspace or
    /// after its end
    static PDFAppOcrReviewCommands* get(PDFAppOcrWorkspace* workspace);

    /// Adds the items to "More" (PDFAppOcrReviewPart::registerPart)
    static void registerContributions();

    /// The property of an action with its command and target (QVariantList)
    static constexpr const char* TARGET_PROPERTY = "pdf4qtOcrReviewTarget";

    /// The item applies to the target (a word item needs a word, a line item a line, ...)
    static bool isApplicable(Command command, const PDFAppOcrMenuTarget& target);

    /// Done when the command can run on the target now, else Refused with the reason
    PDFOCRPartOutcome getGuard(Command command, const PDFAppOcrMenuTarget& target) const;

    /// Runs the command now (the queued slot and the tests): Done (a dialog that asks first is open), or the
    /// refusal, which is told (see the class). \p dialogParent gives the window of a dialog.
    PDFOCRPartOutcome run(Command command, const PDFAppOcrMenuTarget& target, QWidget* dialogParent);

    /// The outcome of the last run or answer
    const PDFOCRPartOutcome& getLastOutcome() const { return m_lastOutcome; }

    /// The open dialog of Move line to block… or Confirm all on page… (nullptr = none)
    QDialog* getDialog() const { return m_dialog.data(); }

    /// SPLIT AT CURSOR: the field Text of the review shows \p word; the place of its text cursor splits it. A
    /// field whose text the user has changed gives no place. While the popup at the word (PDFAppOcrWordPopup) shows
    /// the word, its field is the source instead; the field of the panel is a source only while it is visible
    /// (R11b-13: no split at a cursor the user does not see).
    void setSplitSource(QLineEdit* field, const PDFOCRReviewWord& word);

    /// The place of the split of the word (inside of the word: 1 .. length - 1), -1 = none
    int getSplitPosition(const PDFOCRReviewWord& word) const;

    /// The field whose text cursor splits the word now (nullptr = none; see setSplitSource)
    const QLineEdit* getSplitField(const PDFOCRReviewWord& word) const;

    /// Connects the action of a menu (its target in TARGET_PROPERTY) to the commands, the context of the connection
    void connectAction(QAction* action, Command command, const PDFAppOcrMenuTarget& target);

    static QString getText(Command command);
    static QString getIconName(Command command);

    /// The texts of the refusals without a frame
    static QString getLastWordText();
    static QString getLastLineText();
    static QString getFirstLineText();
    static QString getNoOtherBlockText();
    static QString getNoSplitPlaceText();
    static QString getNoSplitPlaceInPopupText();
    static QString getNoWordOfLineText();
    static QString getAllReviewedText();
    static QString getNotPossibleText();
    static QString getNoTextText();

Q_SIGNALS:
    /// A run or an answer was refused: the reason (the panel shows it)
    void refused(const QString& reason);

private:
    struct Pending
    {
        Command command = Command::MergeWithNext;
        PDFAppOcrMenuTarget target;
        QPointer<QWidget> dialogParent;
    };

    /// What the commands work on (nullptr after the end of the workspace)
    PDFOCRDocumentState* getState() const;
    const PDFOCRPageResult* getResult(PDFInteger pageIndex) const;

    void onActionTriggered();
    void onQueued();
    void onMoveLineAnswered(int code);
    void onConfirmAllAnswered(PDFAppDocumentChoice choice);

    /// The work of a command after the guard (one call of the session); \returns its outcome
    PDFOCRPartOutcome perform(Command command, const PDFAppOcrMenuTarget& target, int blockId);

    /// Opens the dialog of the command (Move line to block…, Confirm all on page…)
    PDFOCRPartOutcome ask(Command command, const PDFAppOcrMenuTarget& target, QWidget* dialogParent);

    /// Keeps the outcome; a refusal is told (the host's transient message, then refused() - the last call)
    void report(const PDFOCRPartOutcome& outcome);

    /// The popup at the word shows the word (its field is the split source)
    bool isPopupSplitSource(const PDFOCRReviewWord& word) const;

    QPointer<PDFAppOcrWorkspace> m_workspace;
    std::vector<Pending> m_pending;             ///< Bounded: one per triggered action, emptied by the next turn of the event loop
    bool m_isQueued = false;
    PDFOCRPartOutcome m_lastOutcome;
    QPointer<QDialog> m_dialog;                 ///< Parented to the window, owned by the commands (setOwner)
    Command m_dialogCommand = Command::MoveLineToBlock;
    PDFAppOcrMenuTarget m_dialogTarget;
    QPointer<QLineEdit> m_splitField;
    PDFOCRReviewWord m_splitWord;
};

/// ONE ITEM OF "MORE" (PDFAppOcrContributions::addMoreItem): its command, its place in its group
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrReviewMoreItem : public PDFAppOcrMenuContribution
{
public:
    explicit PDFAppOcrReviewMoreItem(PDFAppOcrReviewCommands::Command command, int order);

    virtual int getOrder() const override { return m_order; }
    virtual int populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const override;

private:
    PDFAppOcrReviewCommands::Command m_command;
    int m_order = 0;
};

}   // namespace pdf

#endif // PDFAPPOCRREVIEWCOMMANDS_H
