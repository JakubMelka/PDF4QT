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

#ifndef PDFAPPOCRREVIEWDIALOGS_H
#define PDFAPPOCRREVIEWDIALOGS_H

#include "pdfappdocumentdialogs.h"
#include "pdfappglobal.h"
#include "pdfapphomedialogs.h"
#include "pdfglobal.h"

#include <QCoreApplication>
#include <QPointer>
#include <QPushButton>
#include <QString>

#include <vector>

class QStandardItemModel;

namespace pdf
{

class PDFListView;
struct PDFOCRPageResult;

/// One block a line can be moved to (frame convert-ocr-review-move-line): its id, "Block 2" and the
/// beginning of its text
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrReviewBlockChoice
{
    int blockId = 0;
    int number = 0;     ///< The number of the block on its page, from 1
    QString text;       ///< The text of the block on one line, elided by the row
};

/// MOVE LINE TO BLOCK (frame convert-ocr-review-move-line 75; w 480, blue): the title "Move line 1 of
/// block 3 to another block", the text, the list of the other blocks of the page (rows text-block +
/// "Block N" + the start of its text; the chosen one with its check mark, the first one chosen) and
/// "Cancel" | "Move Line" (Primary, move-to). Accepted by Move Line with a chosen block, rejected by
/// Cancel and Esc. Shown without a nested event loop by its requester (PDFAppDialogAnswer::show); the
/// choice follows the current row of the list from the event loop (PDFAppItemViewSignalRelay).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrMoveLineDialog : public PDFAppCardDialog
{
    Q_OBJECT

private:
    using BaseClass = PDFAppCardDialog;

public:
    static constexpr int WIDTH = 480;

    explicit PDFAppOcrMoveLineDialog(int lineNumber, int blockNumber, const std::vector<PDFAppOcrReviewBlockChoice>& blocks, QWidget* parent);
    virtual ~PDFAppOcrMoveLineDialog() override;

    /// The block chosen (0 = none)
    int getTargetBlockId() const;

    /// Chooses the block of the row (tests, the keyboard of the list)
    void setTargetRow(int row);

    PDFListView* getList() const { return m_list.data(); }
    QPushButton* getMoveButton() const { return m_moveButton.data(); }
    QPushButton* getCancelButton() const { return m_cancelButton.data(); }

private:
    void onCurrentChanged();
    void updateChecks();

    std::vector<PDFAppOcrReviewBlockChoice> m_blocks;
    QPointer<PDFListView> m_list;
    QStandardItemModel* m_model = nullptr;          ///< A child
    QPointer<QPushButton> m_moveButton;
    QPointer<QPushButton> m_cancelButton;
};

/// The texts and the dialogs of the line and the page of the review
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrReviewDialogs
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrReviewDialogs)

public:
    PDFAppOcrReviewDialogs() = delete;

    /// The most characters of the excerpt of a line in a question
    static constexpr int EXCERPT_LENGTH = 40;

    /// The start of a text cut at a space before EXCERPT_LENGTH with "…" ("This chapter summarizes how the market…")
    static QString getExcerpt(const QString& text);

    /// The number of the line in its block and of the block on its page (from 1); false without the line
    static bool getLineNumbers(const PDFOCRPageResult* result, int lineId, int* lineNumber, int* blockNumber);

    /// The blocks of the page a line can be moved to: all but its own one, in their order (bounded by the blocks)
    static std::vector<PDFAppOcrReviewBlockChoice> getTargetBlocks(const PDFOCRPageResult* result, int lineId);

    // ------------------------------------------------------------------ frame 75

    static QString getMoveLineTitle(int lineNumber, int blockNumber);
    static QString getMoveLineText();

    // ------------------------------------------------------------------ frame 76

    static QString getDeleteLineTitle(int lineNumber, int blockNumber);
    static QString getDeleteLineText(const QString& lineText, PDFInteger pageIndex);

    /// The text of frame 76 without the line (no permission CopyContent: the line is in a row of its own)
    static QString getDeleteLineStaticText(PDFInteger pageIndex);

    /// The question of frame 76 (w 520, amber): "Delete Line" (Secondary, trash, the choice Discard),
    /// "Cancel" (Primary); parented to \p parent's window. Without \p canCopy (the permission CopyContent) the
    /// selectable text of the message says no word of the line: the line is a row that cannot be selected (R11b-5)
    static PDFAppDocumentChoiceDialog* createDeleteLineDialog(int lineNumber, int blockNumber, const QString& lineText, PDFInteger pageIndex, bool canCopy, QWidget* parent);

    // ------------------------------------------------------------------ frame 81

    static QString getConfirmAllTitle(qint64 count, PDFInteger pageIndex);
    static QString getConfirmAllText(qint64 toReview);

    /// The question of frame 81 (w 500, blue): "Cancel" | "Confirm All" (Primary, check-double, the choice Save)
    static PDFAppDocumentChoiceDialog* createConfirmAllDialog(qint64 count, qint64 toReview, PDFInteger pageIndex, QWidget* parent);
};

}   // namespace pdf

#endif // PDFAPPOCRREVIEWDIALOGS_H
