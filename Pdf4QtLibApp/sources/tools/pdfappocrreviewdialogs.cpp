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

#include "pdfappocrreviewdialogs.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfapplocale.h"
#include "pdfcomponentdelegates.h"
#include "pdffluentwidgets.h"
#include "pdfocrmodel.h"
#include "pdfthemeiconengine.h"

#include <QStandardItemModel>
#include <QStringList>

#include <limits>

namespace pdf
{

// -------------------------------------------------------------------------
// PDFAppOcrMoveLineDialog
// -------------------------------------------------------------------------

PDFAppOcrMoveLineDialog::PDFAppOcrMoveLineDialog(int lineNumber, int blockNumber, const std::vector<PDFAppOcrReviewBlockChoice>& blocks, QWidget* parent) :
    BaseClass(PDFThemeIcons::Badge::Information, true, PDFAppOcrReviewDialogs::getMoveLineTitle(lineNumber, blockNumber), PDFAppOcrReviewDialogs::getMoveLineText(), WIDTH, parent),
    m_blocks(blocks)
{
    setObjectName(QStringLiteral("ocrMoveLineDialog"));

    // The rows of the frame: text-block, "Block N" and the start of its text; the chosen one with its check mark
    m_model = new QStandardItemModel(this);
    for (const PDFAppOcrReviewBlockChoice& block : m_blocks)
    {
        QStandardItem* item = new QStandardItem(PDFAppOcrReviewDialogs::tr("Block %1").arg(PDFAppLocale::formatNumber(block.number)));
        item->setData(block.text, PDFComponentRoles::SubtitleRole);
        item->setData(QStringLiteral("text-block"), PDFComponentRoles::IconNameRole);
        item->setData(PDFAppOcrReviewDialogs::tr("Block %1: %2").arg(PDFAppLocale::formatNumber(block.number), block.text), Qt::AccessibleTextRole);
        item->setData(block.blockId, Qt::UserRole);
        item->setEditable(false);
        m_model->appendRow(item);
    }

    PDFListView* list = new PDFListView(this);
    list->setObjectName(QStringLiteral("ocrMoveLineBlocks"));
    list->setAccessibleName(PDFAppOcrReviewDialogs::tr("Target block"));
    PDFTileRowDelegate* delegate = new PDFTileRowDelegate(list);
    delegate->setKind(PDFTileRowDelegate::Kind::MenuItem);
    delegate->setDescriptionKind(PDFTileRowDelegate::TextKind::Data);
    list->setItemDelegate(delegate);
    list->setModel(m_model);
    list->setSelectionMode(QAbstractItemView::SingleSelection);
    list->setMinimumHeight(qMin<int>(4, qMax<int>(1, int(m_blocks.size()))) * 50);
    m_list = list;
    addContent(list);

    m_cancelButton = addActionButton(PDFAppOcrReviewDialogs::tr("Cancel"), false, false);
    m_cancelButton->setObjectName(QStringLiteral("ocrMoveLineCancel"));
    m_moveButton = addActionButton(PDFAppOcrReviewDialogs::tr("Move Line"), true, false);
    m_moveButton->setObjectName(QStringLiteral("ocrMoveLineConfirm"));
    m_moveButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("move-to")));

    // The buttons and the list are children: plain connections; the current row of the list is read from the event loop
    connect(m_cancelButton.data(), &QPushButton::clicked, this, &PDFAppOcrMoveLineDialog::reject);
    connect(m_moveButton.data(), &QPushButton::clicked, this, &PDFAppOcrMoveLineDialog::accept);
    PDFAppItemViewSignalRelay* relay = new PDFAppItemViewSignalRelay(list, this);
    connect(relay, &PDFAppItemViewSignalRelay::currentChanged, this, &PDFAppOcrMoveLineDialog::onCurrentChanged);

    // The first block is chosen (frame 75 shows a chosen one)
    setTargetRow(m_blocks.empty() ? -1 : 0);
    list->setFocus();
}

PDFAppOcrMoveLineDialog::~PDFAppOcrMoveLineDialog()
{

}

int PDFAppOcrMoveLineDialog::getTargetBlockId() const
{
    const QModelIndex current = m_list ? m_list->currentIndex() : QModelIndex();
    return current.isValid() ? current.data(Qt::UserRole).toInt() : 0;
}

void PDFAppOcrMoveLineDialog::setTargetRow(int row)
{
    if (m_list && row >= 0 && row < m_model->rowCount())
    {
        m_list->setCurrentIndex(m_model->index(row, 0));
    }
    updateChecks();
}

void PDFAppOcrMoveLineDialog::onCurrentChanged()
{
    updateChecks();
}

void PDFAppOcrMoveLineDialog::updateChecks()
{
    // Bounded by the blocks of the page
    const int targetBlockId = getTargetBlockId();
    for (int row = 0; row < m_model->rowCount(); ++row)
    {
        QStandardItem* item = m_model->item(row);
        const Qt::CheckState checkState = item->data(Qt::UserRole).toInt() == targetBlockId ? Qt::Checked : Qt::Unchecked;
        if (item->data(Qt::CheckStateRole) != QVariant(int(checkState)))
        {
            item->setData(int(checkState), Qt::CheckStateRole);
        }
    }
    if (m_moveButton)
    {
        m_moveButton->setEnabled(targetBlockId != 0);
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrReviewDialogs
// -------------------------------------------------------------------------

QString PDFAppOcrReviewDialogs::getExcerpt(const QString& text)
{
    const QString simplified = text.simplified();
    if (simplified.size() <= EXCERPT_LENGTH)
    {
        return simplified;
    }

    // At the last space before the limit (frame 76: "This chapter summarizes how the market…")
    const qsizetype space = simplified.lastIndexOf(QChar(' '), EXCERPT_LENGTH);
    const qsizetype length = space > 0 ? space : EXCERPT_LENGTH;
    return simplified.left(length) + QChar(0x2026);
}

bool PDFAppOcrReviewDialogs::getLineNumbers(const PDFOCRPageResult* result, int lineId, int* lineNumber, int* blockNumber)
{
    if (!result)
    {
        return false;
    }

    // Bounded by the lines of the page
    for (size_t blockIndex = 0; blockIndex < result->blocks.size(); ++blockIndex)
    {
        const PDFOCRBlock& block = result->blocks[blockIndex];
        for (size_t lineIndex = 0; lineIndex < block.lines.size(); ++lineIndex)
        {
            if (block.lines[lineIndex].id == lineId)
            {
                *lineNumber = int(lineIndex) + 1;
                *blockNumber = int(blockIndex) + 1;
                return true;
            }
        }
    }
    return false;
}

std::vector<PDFAppOcrReviewBlockChoice> PDFAppOcrReviewDialogs::getTargetBlocks(const PDFOCRPageResult* result, int lineId)
{
    std::vector<PDFAppOcrReviewBlockChoice> blocks;
    if (!result)
    {
        return blocks;
    }

    // Bounded by the blocks of the page; the text of a block is its first lines (an excerpt)
    for (size_t blockIndex = 0; blockIndex < result->blocks.size(); ++blockIndex)
    {
        const PDFOCRBlock& block = result->blocks[blockIndex];
        bool isOwnBlock = false;
        QStringList texts;
        for (const PDFOCRLine& line : block.lines)
        {
            isOwnBlock = isOwnBlock || line.id == lineId;
            if (texts.size() < 3)
            {
                texts << line.getText();
            }
        }
        if (isOwnBlock)
        {
            continue;
        }

        PDFAppOcrReviewBlockChoice choice;
        choice.blockId = block.id;
        choice.number = int(blockIndex) + 1;
        choice.text = getExcerpt(texts.join(QChar(' ')));
        blocks.push_back(std::move(choice));
    }
    return blocks;
}

QString PDFAppOcrReviewDialogs::getMoveLineTitle(int lineNumber, int blockNumber)
{
    // Frame 75: "Move line 1 of block 3 to another block"
    return tr("Move line %1 of block %2 to another block").arg(PDFAppLocale::formatNumber(lineNumber), PDFAppLocale::formatNumber(blockNumber));
}

QString PDFAppOcrReviewDialogs::getMoveLineText()
{
    return tr("The line keeps its words and corrections; the reading order of the target block changes.");
}

QString PDFAppOcrReviewDialogs::getDeleteLineTitle(int lineNumber, int blockNumber)
{
    // Frame 76: "Delete the whole line 1 of block 3?"
    return tr("Delete the whole line %1 of block %2?").arg(PDFAppLocale::formatNumber(lineNumber), PDFAppLocale::formatNumber(blockNumber));
}

QString PDFAppOcrReviewDialogs::getDeleteLineText(const QString& lineText, PDFInteger pageIndex)
{
    return tr("The field Line is empty. Delete Line removes the line “%1” with all its words from page %2; Cancel restores the text of the line.")
            .arg(getExcerpt(lineText), PDFAppLocale::formatNumber(pageIndex + 1));
}

QString PDFAppOcrReviewDialogs::getDeleteLineStaticText(PDFInteger pageIndex)
{
    return tr("The field Line is empty. Delete Line removes the line below with all its words from page %1; Cancel restores the text of the line.")
            .arg(PDFAppLocale::formatNumber(pageIndex + 1));
}

PDFAppDocumentChoiceDialog* PDFAppOcrReviewDialogs::createDeleteLineDialog(int lineNumber, int blockNumber, const QString& lineText, PDFInteger pageIndex, bool canCopy, QWidget* parent)
{
    // Frame 76: amber, right "Delete Line" (Secondary, trash), "Cancel" (Primary). The text label of the message box can be
    // selected: without the permission CopyContent the line goes into a row of its own that cannot be (R11b-5)
    const QString text = canCopy ? getDeleteLineText(lineText, pageIndex) : getDeleteLineStaticText(pageIndex);
    PDFAppDocumentChoiceDialog* dialog = new PDFAppDocumentChoiceDialog(PDFThemeIcons::Badge::Warning, getDeleteLineTitle(lineNumber, blockNumber),
                                                                        text, 520, parent ? parent->window() : nullptr);
    dialog->setObjectName(QStringLiteral("ocrDeleteLineQuestion"));
    if (!canCopy)
    {
        PDFLabel* lineLabel = new PDFLabel(tr("“%1”").arg(getExcerpt(lineText)), PDFThemeFonts::Role::Small, PDFThemeColors::TextPrimary, dialog);
        lineLabel->setObjectName(QStringLiteral("ocrDeleteLineText"));
        lineLabel->setTextFormat(Qt::PlainText);
        lineLabel->setTextInteractionFlags(Qt::NoTextInteraction);
        lineLabel->setWordWrap(true);
        dialog->addContent(lineLabel);
    }
    QPushButton* deleteButton = dialog->addChoice(tr("Delete Line"), PDFAppDocumentChoice::Discard, false, false, QStringLiteral("ocrDeleteLineConfirm"));
    deleteButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("trash")));
    dialog->addChoice(tr("Cancel"), PDFAppDocumentChoice::Cancel, true, false, QStringLiteral("ocrDeleteLineCancel"));
    return dialog;
}

QString PDFAppOcrReviewDialogs::getConfirmAllTitle(qint64 count, PDFInteger pageIndex)
{
    // Frame 81: "Confirm 196 words of page 3 as reviewed?"
    return tr("Confirm %Ln words of page %1 as reviewed?", nullptr, int(qMin<qint64>(count, std::numeric_limits<int>::max())))
            .arg(PDFAppLocale::formatNumber(pageIndex + 1));
}

QString PDFAppOcrReviewDialogs::getConfirmAllText(qint64 toReview)
{
    const QString rest = tr("The confidence scores are not changed. Confirming does not find text the recognition missed – look the page over for missing lines.");
    if (toReview <= 0)
    {
        return rest;
    }
    return tr("Including %Ln words to review.", nullptr, int(qMin<qint64>(toReview, std::numeric_limits<int>::max()))) + QChar(' ') + rest;
}

PDFAppDocumentChoiceDialog* PDFAppOcrReviewDialogs::createConfirmAllDialog(qint64 count, qint64 toReview, PDFInteger pageIndex, QWidget* parent)
{
    // Frame 81: blue, "Cancel" | "Confirm All" (Primary, check-double)
    PDFAppDocumentChoiceDialog* dialog = new PDFAppDocumentChoiceDialog(PDFThemeIcons::Badge::Information, getConfirmAllTitle(count, pageIndex),
                                                                        getConfirmAllText(toReview), 500, parent ? parent->window() : nullptr);
    dialog->setObjectName(QStringLiteral("ocrConfirmAllQuestion"));
    dialog->addChoice(tr("Cancel"), PDFAppDocumentChoice::Cancel, false, false, QStringLiteral("ocrConfirmAllCancel"));
    QPushButton* confirmButton = dialog->addChoice(tr("Confirm All"), PDFAppDocumentChoice::Save, true, false, QStringLiteral("ocrConfirmAllConfirm"));
    confirmButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("check-double")));
    return dialog;
}

}   // namespace pdf

#include "moc_pdfappocrreviewdialogs.cpp"
