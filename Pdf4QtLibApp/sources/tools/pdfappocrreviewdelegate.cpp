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

#include "pdfappocrreviewdelegate.h"
#include "pdfappocrreviewmodel.h"
#include "pdfcomponentpainter.h"
#include "pdfpainterutils.h"
#include "pdfthememanager.h"

#include <QApplication>
#include <QFontMetricsF>
#include <QPainter>
#include <QPen>
#include <QStyle>

namespace pdf
{

PDFAppOcrReviewDelegate::PDFAppOcrReviewDelegate(QObject* parent) :
    BaseClass(parent)
{

}

PDFAppOcrReviewDelegate::~PDFAppOcrReviewDelegate()
{

}

PDFThemeFonts::Role PDFAppOcrReviewDelegate::getFontRole(const QModelIndex& index)
{
    using Kind = PDFAppOcrReviewModel::RowKind;
    const Kind kind = Kind(index.data(PDFAppOcrReviewModel::RowKindRole).toInt());
    if (index.column() != PDFAppOcrReviewModel::TextColumn)
    {
        return PDFThemeFonts::Role::Small;
    }

    switch (kind)
    {
        case Kind::Page:
        case Kind::Block:
            // Frame 61: the caption of a block "Block 3 (Text block)" (11 Semi Bold, muted) as the group of a page
            return PDFThemeFonts::Role::SmallSemiBold;
        case Kind::Word:
            return index.data(PDFAppOcrReviewModel::IsToReviewRole).toBool() ? PDFThemeFonts::Role::BodySemiBold : PDFThemeFonts::Role::Body;
        default:
            break;
    }
    return PDFThemeFonts::Role::Body;
}

QFont PDFAppOcrReviewDelegate::getFont(const QModelIndex& index)
{
    return PDFThemeFonts::getFont(getFontRole(index));
}

PDFThemeColors::Color PDFAppOcrReviewDelegate::getTextColor(const QModelIndex& index)
{
    switch (index.column())
    {
        case PDFAppOcrReviewModel::ConfidenceColumn:
            return PDFThemeColors::TextSecondary;

        case PDFAppOcrReviewModel::StateColumn:
        {
            const QVariant color = index.data(PDFAppOcrReviewModel::StateColorRole);
            return color.isValid() ? PDFThemeColors::Color(color.toInt()) : PDFThemeColors::TextMuted;
        }

        default:
            break;
    }

    // The group of a page and the caption of a block are captions (frames 59, 61, muted)
    const auto kind = PDFAppOcrReviewModel::RowKind(index.data(PDFAppOcrReviewModel::RowKindRole).toInt());
    return kind == PDFAppOcrReviewModel::RowKind::Page || kind == PDFAppOcrReviewModel::RowKind::Block ? PDFThemeColors::TextSecondary : PDFThemeColors::TextPrimary;
}

bool PDFAppOcrReviewDelegate::hasDictionaryMark(const QModelIndex& index)
{
    return index.column() == PDFAppOcrReviewModel::TextColumn && index.data(PDFAppOcrReviewModel::IsOutsideDictionaryRole).toBool();
}

void PDFAppOcrReviewDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    if (!painter || !index.isValid())
    {
        return;
    }

    // The row and the cell by the style of the view, without the text
    QStyleOptionViewItem cell = option;
    initStyleOption(&cell, index);
    const QString text = cell.text;
    cell.text.clear();
    cell.icon = QIcon();
    const QWidget* widget = option.widget;
    QStyle* style = widget ? widget->style() : QApplication::style();
    style->drawControl(QStyle::CE_ItemViewItem, &cell, painter, widget);

    if (text.isEmpty())
    {
        return;
    }

    const PDFPainterStateGuard guard(painter);
    const QRectF textRect = style->subElementRect(QStyle::SE_ItemViewItemText, &cell, widget);
    const PDFComponentPainter::State state(option.state, option.direction);
    const QFont font = getFont(index);
    const PDFAppOcrReviewModel::RowKind kind = PDFAppOcrReviewModel::RowKind(index.data(PDFAppOcrReviewModel::RowKindRole).toInt());
    const bool isWordText = index.column() == PDFAppOcrReviewModel::TextColumn && kind != PDFAppOcrReviewModel::RowKind::Page && kind != PDFAppOcrReviewModel::RowKind::Block;
    const PDFThemeColors::Color color = state.isEnabled() ? getTextColor(index) : PDFThemeColors::TextDisabled;
    PDFComponentPainter::drawElidedText(painter, state, textRect, text, font, color,
                                        isWordText ? PDFComponentPainter::TextKind::Data : PDFComponentPainter::TextKind::Interface);

    // The dictionary mark (frame 59): a dotted red line under the drawn text
    if (hasDictionaryMark(index))
    {
        const QFontMetricsF metrics(font);
        const qreal width = qMin<qreal>(metrics.horizontalAdvance(text), textRect.width());
        const qreal y = textRect.center().y() + metrics.ascent() / 2.0 + 2.0;
        const qreal left = state.isRightToLeft() ? textRect.right() - width : textRect.left();
        QPen pen(PDFThemeManager::getInstance()->getColor(PDFThemeColors::AccentRedIcon));
        pen.setStyle(Qt::DotLine);
        pen.setWidthF(1.0);
        painter->setPen(pen);
        painter->drawLine(QPointF(left, y), QPointF(left + width, y));
    }
}

}   // namespace pdf

#include "moc_pdfappocrreviewdelegate.cpp"
