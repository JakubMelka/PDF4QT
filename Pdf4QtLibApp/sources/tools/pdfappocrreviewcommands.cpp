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

#include "pdfappocrreviewcommands.h"
#include "pdfappocrpagemenu.h"
#include "pdfappocrreviewdialogs.h"
#include "pdfappocrreviewfield.h"
#include "pdfappocrwords.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolhost.h"
#include "pdfdeferreddeletion.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrreviewedits.h"
#include "pdfocrsession.h"
#include "pdfthemeiconengine.h"
#include "pdfwidgetstyleproperties.h"

#include <QAction>
#include <QClipboard>
#include <QGuiApplication>
#include <QMenu>
#include <QVariantList>

#include <memory>

namespace pdf
{

/// Helpers of the commands of the review
class PDFAppOcrReviewCommandsHelper
{
public:
    PDFAppOcrReviewCommandsHelper() = delete;

    /// The place of a word or a line in a result (indices; -1 = none)
    struct Place
    {
        int block = -1;
        int line = -1;
        int word = -1;

        bool isValid() const { return block >= 0 && line >= 0; }
    };

    /// Bounded by the words of the page
    static Place findWord(const PDFOCRPageResult* result, int wordId)
    {
        Place place;
        if (!result || wordId <= 0)
        {
            return place;
        }

        for (size_t b = 0; b < result->blocks.size(); ++b)
        {
            const PDFOCRBlock& block = result->blocks[b];
            for (size_t l = 0; l < block.lines.size(); ++l)
            {
                const PDFOCRLine& line = block.lines[l];
                for (size_t w = 0; w < line.words.size(); ++w)
                {
                    if (line.words[w].id == wordId)
                    {
                        return Place{ int(b), int(l), int(w) };
                    }
                }
            }
        }
        return place;
    }

    /// Bounded by the lines of the page
    static Place findLine(const PDFOCRPageResult* result, int lineId)
    {
        Place place;
        if (!result || lineId <= 0)
        {
            return place;
        }

        for (size_t b = 0; b < result->blocks.size(); ++b)
        {
            const PDFOCRBlock& block = result->blocks[b];
            for (size_t l = 0; l < block.lines.size(); ++l)
            {
                if (block.lines[l].id == lineId)
                {
                    return Place{ int(b), int(l), -1 };
                }
            }
        }
        return place;
    }

    /// The line of the target: its line, or the line of its word
    static Place findTargetLine(const PDFOCRPageResult* result, const PDFAppOcrMenuTarget& target)
    {
        if (target.lineId > 0)
        {
            return findLine(result, target.lineId);
        }
        const Place word = findWord(result, target.wordId);
        return Place{ word.block, word.line, -1 };
    }

    static const PDFOCRLine& getLine(const PDFOCRPageResult* result, const Place& place)
    {
        return result->blocks[size_t(place.block)].lines[size_t(place.line)];
    }

    static PDFAppOcrMenuTarget readTarget(const QVariantList& list, PDFAppOcrReviewCommands::Command* command)
    {
        PDFAppOcrMenuTarget target;
        if (list.size() == 4)
        {
            *command = PDFAppOcrReviewCommands::Command(list[0].toInt());
            target.pageIndex = PDFInteger(list[1].toLongLong());
            target.wordId = list[2].toInt();
            target.lineId = list[3].toInt();
        }
        return target;
    }
};

PDFAppOcrReviewCommands::PDFAppOcrReviewCommands(PDFAppOcrWorkspace* workspace) :
    BaseClass(workspace),
    m_workspace(workspace)
{
    setObjectName(QStringLiteral("ocrReviewCommands"));
}

PDFAppOcrReviewCommands::~PDFAppOcrReviewCommands()
{

}

PDFAppOcrReviewCommands* PDFAppOcrReviewCommands::get(PDFAppOcrWorkspace* workspace)
{
    if (!workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(workspace))
    {
        return nullptr;
    }

    PDFAppOcrReviewCommands* commands = workspace->findChild<PDFAppOcrReviewCommands*>(QStringLiteral("ocrReviewCommands"), Qt::FindDirectChildrenOnly);
    return commands ? commands : new PDFAppOcrReviewCommands(workspace);
}

void PDFAppOcrReviewCommands::registerContributions()
{
    using Group = PDFAppOcrMoreGroup;

    // The places of the frame convert-ocr-review-more (pdfappocrcontributions.h)
    PDFAppOcrContributions::addMoreItem(Group::Word, std::make_shared<PDFAppOcrReviewMoreItem>(Command::MergeWithNext, 30));
    PDFAppOcrContributions::addMoreItem(Group::Word, std::make_shared<PDFAppOcrReviewMoreItem>(Command::SplitAtCursor, 40));
    PDFAppOcrContributions::addMoreItem(Group::Word, std::make_shared<PDFAppOcrReviewMoreItem>(Command::RestoreOriginal, 60));
    PDFAppOcrContributions::addMoreItem(Group::Word, std::make_shared<PDFAppOcrReviewMoreItem>(Command::DeleteWord, 70));
    PDFAppOcrContributions::addMoreItem(Group::Line, std::make_shared<PDFAppOcrReviewMoreItem>(Command::MergeWithNextLine, 20));
    PDFAppOcrContributions::addMoreItem(Group::Line, std::make_shared<PDFAppOcrReviewMoreItem>(Command::SplitLineAfterWord, 30));
    PDFAppOcrContributions::addMoreItem(Group::Line, std::make_shared<PDFAppOcrReviewMoreItem>(Command::MoveLineToBlock, 40));
    PDFAppOcrContributions::addMoreItem(Group::Line, std::make_shared<PDFAppOcrReviewMoreItem>(Command::MoveUp, 50));
    PDFAppOcrContributions::addMoreItem(Group::Line, std::make_shared<PDFAppOcrReviewMoreItem>(Command::MoveDown, 60));
    PDFAppOcrContributions::addMoreItem(Group::Copy, std::make_shared<PDFAppOcrReviewMoreItem>(Command::CopyItem, 10));
    PDFAppOcrContributions::addMoreItem(Group::Copy, std::make_shared<PDFAppOcrReviewMoreItem>(Command::CopyPage, 20));
    PDFAppOcrContributions::addMoreItem(Group::Page, std::make_shared<PDFAppOcrReviewMoreItem>(Command::AddToUserWords, 10));
    PDFAppOcrContributions::addMoreItem(Group::Page, std::make_shared<PDFAppOcrReviewMoreItem>(Command::ConfirmAllOnPage, 20));
}

PDFOCRDocumentState* PDFAppOcrReviewCommands::getState() const
{
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    return workspace && !workspace->isShutDown() && !PDFDeferredDeletion::isRetired(this) ? workspace->getState() : nullptr;
}

const PDFOCRPageResult* PDFAppOcrReviewCommands::getResult(PDFInteger pageIndex) const
{
    const PDFOCRDocumentState* state = getState();
    const PDFOCRReviewCursor* cursor = state ? m_workspace->getReviewCursor() : nullptr;
    if (!cursor || !cursor->isReviewPage(pageIndex))
    {
        return nullptr;
    }
    return state->getSession()->getPage(pageIndex);
}

bool PDFAppOcrReviewCommands::isApplicable(Command command, const PDFAppOcrMenuTarget& target)
{
    if (target.pageIndex < 0)
    {
        return false;
    }

    switch (command)
    {
        case Command::MergeWithNext:
        case Command::SplitAtCursor:
        case Command::RestoreOriginal:
        case Command::DeleteWord:
        case Command::AddToUserWords:
            return target.wordId > 0;

        case Command::MergeWithNextLine:
        case Command::SplitLineAfterWord:
        case Command::MoveLineToBlock:
        case Command::MoveUp:
        case Command::MoveDown:
            return target.lineId > 0 || target.wordId > 0;

        case Command::CopyItem:
            return target.lineId > 0 || target.wordId > 0;

        case Command::CopyPage:
        case Command::ConfirmAllOnPage:
            return true;
    }
    return false;
}

PDFOCRPartOutcome PDFAppOcrReviewCommands::getGuard(Command command, const PDFAppOcrMenuTarget& target) const
{
    using Helper = PDFAppOcrReviewCommandsHelper;

    PDFOCRDocumentState* state = getState();
    const PDFOCRPageResult* result = getResult(target.pageIndex);
    PDFOCRReviewCursor* cursor = state ? m_workspace->getReviewCursor() : nullptr;
    if (!state || !cursor || !isApplicable(command, target))
    {
        return PDFOCRPartOutcome::refused(PDFOCRReviewCursor::getNoWordSelectedText());
    }

    // The text leaves the tool only with the permission of the document (decision D)
    PDFOCRReviewEdits edits(state);
    if (command == Command::CopyItem || command == Command::CopyPage || command == Command::AddToUserWords)
    {
        const PDFOCRPartOutcome copyGuard = edits.getCopyTextGuard();
        if (!copyGuard.isDone())
        {
            return copyGuard;
        }
    }
    else
    {
        // Every other item is an edit of the page
        const PDFOCRPartOutcome pageGuard = edits.getPageEditGuard(target.pageIndex);
        if (!pageGuard.isDone())
        {
            return pageGuard;
        }
    }

    if (!result)
    {
        return PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::NoResult, target.pageIndex));
    }

    const Helper::Place word = Helper::findWord(result, target.wordId);
    const Helper::Place line = Helper::findTargetLine(result, target);
    switch (command)
    {
        case Command::MergeWithNext:
        case Command::DeleteWord:
        case Command::AddToUserWords:
            if (!word.isValid())
            {
                return PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getNoWordText());
            }
            if (command == Command::MergeWithNext && word.word + 1 >= int(Helper::getLine(result, word).words.size()))
            {
                return PDFOCRPartOutcome::refused(getLastWordText());
            }
            break;

        case Command::SplitAtCursor:
            if (!word.isValid())
            {
                return PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getNoWordText());
            }
            if (getSplitPosition(PDFOCRReviewWord{ target.pageIndex, target.wordId }) < 0)
            {
                return PDFOCRPartOutcome::refused(isPopupSplitSource(PDFOCRReviewWord{ target.pageIndex, target.wordId }) ? getNoSplitPlaceInPopupText() : getNoSplitPlaceText());
            }
            break;

        case Command::RestoreOriginal:
            // A command of the cursor: of its current word only
            if (cursor->getCurrentWord() != PDFOCRReviewWord{ target.pageIndex, target.wordId })
            {
                return PDFOCRPartOutcome::refused(PDFOCRReviewCursor::getNoWordSelectedText());
            }
            return cursor->getCommandGuard(PDFOCRReviewCommand::RestoreOriginal);

        case Command::MergeWithNextLine:
        case Command::MoveLineToBlock:
        case Command::MoveUp:
        case Command::MoveDown:
        case Command::SplitLineAfterWord:
        {
            if (!line.isValid())
            {
                return PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getInvalidLineText());
            }

            const PDFOCRBlock& block = result->blocks[size_t(line.block)];
            if (command == Command::MergeWithNextLine && line.line + 1 >= int(block.lines.size()))
            {
                return PDFOCRPartOutcome::refused(getLastLineText());
            }
            if (command == Command::MoveLineToBlock && PDFAppOcrReviewDialogs::getTargetBlocks(result, Helper::getLine(result, line).id).empty())
            {
                return PDFOCRPartOutcome::refused(getNoOtherBlockText());
            }

            // A line moves inside of its block; the only line of a block moves its block
            const bool isOnlyLine = block.lines.size() == 1;
            if (command == Command::MoveUp && (isOnlyLine ? line.block == 0 : line.line == 0))
            {
                return PDFOCRPartOutcome::refused(getFirstLineText());
            }
            if (command == Command::MoveDown && (isOnlyLine ? line.block + 1 >= int(result->blocks.size()) : line.line + 1 >= int(block.lines.size())))
            {
                return PDFOCRPartOutcome::refused(getLastLineText());
            }

            if (command == Command::SplitLineAfterWord)
            {
                if (!word.isValid() || word.block != line.block || word.line != line.line)
                {
                    return PDFOCRPartOutcome::refused(getNoWordOfLineText());
                }
                if (word.word + 1 >= int(Helper::getLine(result, word).words.size()))
                {
                    return PDFOCRPartOutcome::refused(getLastWordText());
                }
            }
            break;
        }

        case Command::CopyItem:
        {
            const QString text = word.isValid() ? Helper::getLine(result, word).words[size_t(word.word)].text
                                                : (line.isValid() ? Helper::getLine(result, line).getText() : QString());
            if (text.isEmpty())
            {
                return PDFOCRPartOutcome::refused(getNoTextText());
            }
            break;
        }

        case Command::CopyPage:
            if (result->getText().isEmpty())
            {
                return PDFOCRPartOutcome::refused(getNoTextText());
            }
            break;

        case Command::ConfirmAllOnPage:
            if (cursor->getPageCounts(target.pageIndex).getConfirmableCount() <= 0)
            {
                return PDFOCRPartOutcome::refused(getAllReviewedText());
            }
            break;
    }
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFAppOcrReviewCommands::run(Command command, const PDFAppOcrMenuTarget& target, QWidget* dialogParent)
{
    const PDFOCRPartOutcome guard = getGuard(command, target);
    if (!guard.isDone())
    {
        report(guard);
        return guard;
    }

    if (command == Command::MoveLineToBlock || command == Command::ConfirmAllOnPage)
    {
        return ask(command, target, dialogParent);
    }

    // The edit runs the slots of the state and of the cursor: the commands are checked after it
    QPointer<PDFAppOcrReviewCommands> self(this);
    const PDFOCRPartOutcome outcome = perform(command, target, 0);
    if (self)
    {
        report(outcome);
    }
    return outcome;
}

PDFOCRPartOutcome PDFAppOcrReviewCommands::perform(Command command, const PDFAppOcrMenuTarget& target, int blockId)
{
    using Helper = PDFAppOcrReviewCommandsHelper;

    PDFOCRDocumentState* state = getState();
    const PDFOCRPageResult* result = getResult(target.pageIndex);
    if (!state || !result)
    {
        return PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::NoResult, target.pageIndex));
    }

    // Each edit is ONE call of the session (one undo step); the cursor follows by the signals of the state
    PDFOCRSession* session = state->getSession();
    const Helper::Place word = Helper::findWord(result, target.wordId);
    const Helper::Place line = Helper::findTargetLine(result, target);
    const int lineId = line.isValid() ? Helper::getLine(result, line).id : 0;
    int newId = 0;
    bool isDone = false;
    switch (command)
    {
        case Command::MergeWithNext:
        {
            const int nextWordId = Helper::getLine(result, word).words[size_t(word.word) + 1].id;
            isDone = session->mergeWords(target.pageIndex, target.wordId, nextWordId, &newId);
            break;
        }

        case Command::SplitAtCursor:
            isDone = session->splitWord(target.pageIndex, target.wordId, getSplitPosition(PDFOCRReviewWord{ target.pageIndex, target.wordId }), &newId);
            break;

        case Command::RestoreOriginal:
            return m_workspace->getReviewCursor()->execute(PDFOCRReviewCommand::RestoreOriginal).outcome;

        case Command::DeleteWord:
            isDone = session->removeWord(target.pageIndex, target.wordId);
            break;

        case Command::MergeWithNextLine:
        {
            const int nextLineId = result->blocks[size_t(line.block)].lines[size_t(line.line) + 1].id;
            isDone = session->mergeLines(target.pageIndex, lineId, nextLineId, &newId);
            break;
        }

        case Command::SplitLineAfterWord:
            isDone = session->splitLine(target.pageIndex, lineId, target.wordId, &newId);
            break;

        case Command::MoveLineToBlock:
        {
            // At the end of the target block (the dialog names the block, not a place in it)
            const PDFOCRBlock* block = result->findBlock(blockId);
            isDone = block && session->moveLineToBlock(target.pageIndex, lineId, blockId, int(block->lines.size()));
            break;
        }

        case Command::MoveUp:
        case Command::MoveDown:
        {
            const int step = command == Command::MoveUp ? -1 : 1;
            const PDFOCRBlock& block = result->blocks[size_t(line.block)];
            isDone = block.lines.size() == 1 ? session->moveBlock(target.pageIndex, block.id, line.block + step)
                                             : session->moveLine(target.pageIndex, lineId, line.line + step);
            break;
        }

        case Command::CopyItem:
        case Command::CopyPage:
        {
            QString text;
            if (command == Command::CopyPage)
            {
                text = result->getText();
            }
            else
            {
                text = word.isValid() ? Helper::getLine(result, word).words[size_t(word.word)].text : Helper::getLine(result, line).getText();
            }
            if (QClipboard* clipboard = QGuiApplication::clipboard())
            {
                clipboard->setText(text);
                isDone = true;
            }
            break;
        }

        case Command::AddToUserWords:
            return PDFOCRReviewEdits(state).addUserWord(target.pageIndex, target.wordId);

        case Command::ConfirmAllOnPage:
        {
            int count = 0;
            isDone = session->confirmAllWords(target.pageIndex, &count);
            break;
        }
    }

    return isDone ? PDFOCRPartOutcome::done() : PDFOCRPartOutcome::refused(getNotPossibleText());
}

PDFOCRPartOutcome PDFAppOcrReviewCommands::ask(Command command, const PDFAppOcrMenuTarget& target, QWidget* dialogParent)
{
    using Helper = PDFAppOcrReviewCommandsHelper;

    // One question at a time: a second request leaves the open one as it is
    if (m_dialog)
    {
        return PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };
    }

    const PDFOCRPageResult* result = getResult(target.pageIndex);
    PDFOCRReviewCursor* cursor = m_workspace->getReviewCursor();
    QWidget* window = dialogParent ? dialogParent->window() : nullptr;
    QDialog* dialog = nullptr;
    if (command == Command::MoveLineToBlock)
    {
        const Helper::Place line = Helper::findTargetLine(result, target);
        const int lineId = Helper::getLine(result, line).id;
        PDFAppOcrMoveLineDialog* moveDialog = new PDFAppOcrMoveLineDialog(line.line + 1, line.block + 1, PDFAppOcrReviewDialogs::getTargetBlocks(result, lineId), window);
        m_dialogTarget = target;
        m_dialogTarget.lineId = lineId;
        dialog = moveDialog;
        PDFDeferredDeletion::setOwner(dialog, this);
        m_dialog = dialog;
        m_dialogCommand = command;
        PDFAppDialogAnswer* answer = PDFAppDialogAnswer::show(dialog, this, &PDFAppOcrReviewCommands::onMoveLineAnswered);
        if (answer)
        {
            answer->setDeleteDialog(true);
        }
    }
    else
    {
        const PDFOCRReviewCounts counts = cursor->getPageCounts(target.pageIndex);
        PDFAppDocumentChoiceDialog* choiceDialog = PDFAppOcrReviewDialogs::createConfirmAllDialog(counts.getConfirmableCount(), counts.toReview, target.pageIndex, window);
        m_dialogTarget = target;
        dialog = choiceDialog;
        PDFDeferredDeletion::setOwner(dialog, this);
        m_dialog = dialog;
        m_dialogCommand = command;
        PDFAppDocumentChoiceDialog::ask(choiceDialog, this, &PDFAppOcrReviewCommands::onConfirmAllAnswered);
    }

    m_lastOutcome = PDFOCRPartOutcome::done();
    return m_lastOutcome;
}

void PDFAppOcrReviewCommands::onMoveLineAnswered(int code)
{
    PDFAppOcrMoveLineDialog* dialog = qobject_cast<PDFAppOcrMoveLineDialog*>(m_dialog.data());
    const int blockId = dialog ? dialog->getTargetBlockId() : 0;
    m_dialog = nullptr;
    if (code != QDialog::Accepted || blockId == 0 || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The state may have changed while the question was open: the guard again
    const PDFOCRPartOutcome guard = getGuard(Command::MoveLineToBlock, m_dialogTarget);
    QPointer<PDFAppOcrReviewCommands> self(this);
    const PDFOCRPartOutcome outcome = guard.isDone() ? perform(Command::MoveLineToBlock, m_dialogTarget, blockId) : guard;
    if (self)
    {
        report(outcome);
    }
}

void PDFAppOcrReviewCommands::onConfirmAllAnswered(PDFAppDocumentChoice choice)
{
    m_dialog = nullptr;
    if (choice != PDFAppDocumentChoice::Save || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const PDFOCRPartOutcome guard = getGuard(Command::ConfirmAllOnPage, m_dialogTarget);
    QPointer<PDFAppOcrReviewCommands> self(this);
    const PDFOCRPartOutcome outcome = guard.isDone() ? perform(Command::ConfirmAllOnPage, m_dialogTarget, 0) : guard;
    if (self)
    {
        report(outcome);
    }
}

void PDFAppOcrReviewCommands::report(const PDFOCRPartOutcome& outcome)
{
    m_lastOutcome = outcome;
    if (outcome.isDone() || outcome.reason.isEmpty())
    {
        return;
    }

    // The host's transient message (foreign code), then the signal (the last call)
    QPointer<PDFAppOcrReviewCommands> self(this);
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (PDFAppToolHost* host = workspace && !workspace->isShutDown() ? PDFAppOcrPageCommands::getHost(workspace) : nullptr)
    {
        host->showTransientMessage(outcome.reason);
    }
    if (self)
    {
        Q_EMIT refused(outcome.reason);
    }
}

void PDFAppOcrReviewCommands::setSplitSource(QLineEdit* field, const PDFOCRReviewWord& word)
{
    m_splitField = field;
    m_splitWord = word;
}

const QLineEdit* PDFAppOcrReviewCommands::getSplitField(const PDFOCRReviewWord& word) const
{
    // While the popup at the word shows the word, its field is the source (R11b-13); otherwise the field Text of the
    // panel, while the user sees it - a hidden field gives no place (the item says why)
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFAppOcrCanvasWords* words = workspace && !workspace->isShutDown() ? PDFAppOcrCanvasWords::get(workspace) : nullptr;
    const PDFAppOcrWordPopup* popup = words && words->isPopupOpen() ? words->getPopup() : nullptr;
    if (popup && popup->getWord() == word)
    {
        return popup->getField();
    }

    const QLineEdit* field = m_splitField.data();
    return field && m_splitWord == word && field->isVisible() ? field : nullptr;
}

bool PDFAppOcrReviewCommands::isPopupSplitSource(const PDFOCRReviewWord& word) const
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFAppOcrCanvasWords* words = workspace && !workspace->isShutDown() ? PDFAppOcrCanvasWords::get(workspace) : nullptr;
    const PDFAppOcrWordPopup* popup = words && words->isPopupOpen() ? words->getPopup() : nullptr;
    return popup && popup->getWord() == word;
}

int PDFAppOcrReviewCommands::getSplitPosition(const PDFOCRReviewWord& word) const
{
    const QLineEdit* field = getSplitField(word);
    if (!field || field->isModified() || !word.isValid())
    {
        return -1;
    }

    const int position = field->cursorPosition();
    return position > 0 && position < int(field->text().size()) ? position : -1;
}

void PDFAppOcrReviewCommands::connectAction(QAction* action, Command command, const PDFAppOcrMenuTarget& target)
{
    action->setProperty(TARGET_PROPERTY, QVariantList({ int(command), qlonglong(target.pageIndex), target.wordId, target.lineId }));

    // The action belongs to the menu, which is outside of the subtree of the commands: a foreign sender
    PDFDeferredDeletion::connect(action, &QAction::triggered, this, &PDFAppOcrReviewCommands::onActionTriggered);
}

void PDFAppOcrReviewCommands::onActionTriggered()
{
    // QAction::triggered does not name its action: the sender
    const QAction* action = qobject_cast<const QAction*>(sender());
    if (!action || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Qt reads the menu after QAction::triggered: the work runs from the event loop
    Pending pending;
    pending.target = PDFAppOcrReviewCommandsHelper::readTarget(action->property(TARGET_PROPERTY).toList(), &pending.command);
    const QMenu* menu = qobject_cast<const QMenu*>(action->parent());
    pending.dialogParent = menu ? menu->parentWidget() : nullptr;
    m_pending.push_back(std::move(pending));
    if (!m_isQueued)
    {
        m_isQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrReviewCommands::onQueued, Qt::QueuedConnection);
    }
}

void PDFAppOcrReviewCommands::onQueued()
{
    m_isQueued = false;
    std::vector<Pending> pending = std::move(m_pending);
    m_pending.clear();

    // Each command emits signals of the state: the commands are re-read after each one
    QPointer<PDFAppOcrReviewCommands> self(this);
    for (const Pending& item : pending)
    {
        if (!self || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }
        run(item.command, item.target, item.dialogParent.data());
    }
}

QString PDFAppOcrReviewCommands::getText(Command command)
{
    // Frame convert-ocr-review-more
    switch (command)
    {
        case Command::MergeWithNext:
            return tr("Merge with next");
        case Command::SplitAtCursor:
            return tr("Split at cursor");
        case Command::RestoreOriginal:
            return tr("Restore original");
        case Command::DeleteWord:
            return tr("Delete word");
        case Command::MergeWithNextLine:
            return tr("Merge with next line");
        case Command::SplitLineAfterWord:
            return tr("Split line after word");
        case Command::MoveLineToBlock:
            return tr("Move line to block…");
        case Command::MoveUp:
            return tr("Move up");
        case Command::MoveDown:
            return tr("Move down");
        case Command::CopyItem:
            return tr("Copy text of the item");
        case Command::CopyPage:
            return tr("Copy text of the page");
        case Command::AddToUserWords:
            return tr("Add to user words");
        case Command::ConfirmAllOnPage:
            return tr("Confirm all on page…");
    }
    return QString();
}

QString PDFAppOcrReviewCommands::getIconName(Command command)
{
    switch (command)
    {
        case Command::MergeWithNext:
        case Command::MergeWithNextLine:
            return QStringLiteral("link");
        case Command::SplitAtCursor:
        case Command::SplitLineAfterWord:
            return QStringLiteral("scissors");
        case Command::RestoreOriginal:
            return QStringLiteral("restore-original");
        case Command::DeleteWord:
            return QStringLiteral("trash");
        case Command::MoveLineToBlock:
            return QStringLiteral("move-to");
        case Command::MoveUp:
            return QStringLiteral("arrow-up");
        case Command::MoveDown:
            return QStringLiteral("arrow-down");
        case Command::CopyItem:
            return QStringLiteral("clipboard");
        case Command::CopyPage:
            return QStringLiteral("copy");
        case Command::AddToUserWords:
            // The frame names "book"; the set of the icons has it as "dictionary"
            return QStringLiteral("dictionary");
        case Command::ConfirmAllOnPage:
            return QStringLiteral("check-double");
    }
    return QString();
}

QString PDFAppOcrReviewCommands::getLastWordText()
{
    return tr("The word is the last word of its line");
}

QString PDFAppOcrReviewCommands::getLastLineText()
{
    return tr("The line is the last line of its block");
}

QString PDFAppOcrReviewCommands::getFirstLineText()
{
    return tr("The line is the first line of its block");
}

QString PDFAppOcrReviewCommands::getNoOtherBlockText()
{
    return tr("The page has no other block");
}

QString PDFAppOcrReviewCommands::getNoSplitPlaceText()
{
    return tr("Place the text cursor inside of the word in the field Text");
}

QString PDFAppOcrReviewCommands::getNoSplitPlaceInPopupText()
{
    return tr("Place the text cursor inside of the word in the field at the word");
}

QString PDFAppOcrReviewCommands::getNoWordOfLineText()
{
    return tr("Choose a word of the line first");
}

QString PDFAppOcrReviewCommands::getAllReviewedText()
{
    return tr("Every word of the page is confirmed or marked as not text");
}

QString PDFAppOcrReviewCommands::getNotPossibleText()
{
    return tr("The change is not possible for this text");
}

QString PDFAppOcrReviewCommands::getNoTextText()
{
    return tr("There is no text to copy");
}

// -------------------------------------------------------------------------
// PDFAppOcrReviewMoreItem
// -------------------------------------------------------------------------

PDFAppOcrReviewMoreItem::PDFAppOcrReviewMoreItem(PDFAppOcrReviewCommands::Command command, int order) :
    m_command(command),
    m_order(order)
{

}

int PDFAppOcrReviewMoreItem::populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const
{
    PDFAppOcrReviewCommands* commands = PDFAppOcrReviewCommands::isApplicable(m_command, target) ? PDFAppOcrReviewCommands::get(workspace) : nullptr;
    if (!menu || !commands)
    {
        return 0;
    }

    // Disabled with the reason as its tooltip (the pattern of the drawn tooltips, frame convert-ocr-review-popup)
    const QString text = PDFAppOcrReviewCommands::getText(m_command);
    QAction* action = menu->addAction(PDFThemeIcons::getIcon(PDFAppOcrReviewCommands::getIconName(m_command)), text);
    action->setObjectName(QStringLiteral("ocrReviewMore%1").arg(int(m_command)));
    const PDFOCRPartOutcome guard = commands->getGuard(m_command, target);
    action->setEnabled(guard.isDone());
    if (!guard.isDone())
    {
        action->setToolTip(PDFAppOcrReviewField::getRefusedItemText(text, guard.reason));
        menu->setToolTipsVisible(true);
    }
    if (m_command == PDFAppOcrReviewCommands::Command::DeleteWord)
    {
        action->setProperty(PDFWidgetStyleProperties::DESTRUCTIVE, true);
    }
    commands->connectAction(action, m_command, target);
    return 1;
}

}   // namespace pdf

#include "moc_pdfappocrreviewcommands.cpp"
