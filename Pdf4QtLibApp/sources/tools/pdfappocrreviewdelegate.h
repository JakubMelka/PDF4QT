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

#ifndef PDFAPPOCRREVIEWDELEGATE_H
#define PDFAPPOCRREVIEWDELEGATE_H

#include "pdfappglobal.h"
#include "pdfthemecolors.h"
#include "pdfthemefonts.h"

#include <QStyledItemDelegate>

namespace pdf
{

/// THE CELLS OF THE TREE OF THE REVIEW (PDFAppOcrReviewModel; frames convert-ocr-review 59, -review-filter
/// 61, -review-corrected 64): the row itself (hover, selection, focus) is drawn by the style of the view,
/// the texts by the delegate with the tokens of the theme - the group of a page Semi Bold 12, a word to
/// review Semi Bold 13 and the others Regular 13, the confidence Regular 12 secondary, the state Regular
/// 12 in the color of the model (StateColorRole: amber to review, blue corrected, muted otherwise) and the
/// dotted red underline of a word outside of the dictionary (IsOutsideDictionaryRole). A word is data:
/// its own direction. No state of its own.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrReviewDelegate : public QStyledItemDelegate
{
    Q_OBJECT

private:
    using BaseClass = QStyledItemDelegate;

public:
    explicit PDFAppOcrReviewDelegate(QObject* parent);
    virtual ~PDFAppOcrReviewDelegate() override;

    virtual void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;

    /// The font of the text of a cell (the rules of the class)
    static QFont getFont(const QModelIndex& index);
    static PDFThemeFonts::Role getFontRole(const QModelIndex& index);

    /// The color of the text of a cell (the rules of the class)
    static PDFThemeColors::Color getTextColor(const QModelIndex& index);

    /// The dotted underline of the dictionary mark is drawn under the text of the cell
    static bool hasDictionaryMark(const QModelIndex& index);
};

}   // namespace pdf

#endif // PDFAPPOCRREVIEWDELEGATE_H
