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

#include "pdfappreportpreview.h"
#include "pdfapptoolvalueformatter.h"

#include "pdfdeferreddeletion.h"
#include "pdfpainterutils.h"
#include "pdfstylepainter.h"
#include "pdfthemefonts.h"
#include "pdfthememanager.h"
#include "pdftooltip.h"

#include <QAccessible>
#include <QAccessibleWidget>
#include <QCoreApplication>
#include <QFontMetrics>
#include <QHelpEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QStyle>

#include <algorithm>
#include <limits>

namespace pdf
{

/// The fonts and the measures of the preview of Document Report
class PDFAppReportPreviewHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppReportPreview)

public:
    PDFAppReportPreviewHelper() = delete;

    static constexpr int CELL_PADDING = 12;
    static constexpr int GAP = 12;
    static constexpr int CODE_PADDING = 12;
    static constexpr int INDENT = 16;
    static constexpr int CIRCLE_SIZE = 12;      ///< The circle of a color
    static constexpr int CIRCLE_GAP = 6;        ///< Between the circle and its text
    static constexpr int COLOR_GAP = 12;        ///< Between two colors of a cell
    static constexpr int TABLE_TITLE_GAP = 6;   ///< Between the title of a table and the table
    static constexpr int MINIMUM_COLUMN = 40;
    static constexpr int MEASURED_ROWS = 50;    ///< The rows measured for the widths of the columns

    static QFont titleFont() { return PDFThemeFonts::getFont(PDFThemeFonts::Role::DialogTitle); }
    static QFont headingFont() { return PDFThemeFonts::getFont(PDFThemeFonts::Role::BodySemiBold); }
    static QFont tableTitleFont() { return PDFThemeFonts::getFont(PDFThemeFonts::Role::SmallSemiBold); }
    static QFont paragraphFont() { return PDFThemeFonts::getFont(PDFThemeFonts::Role::CaptionRegular); }
    static QFont cellFont() { return PDFThemeFonts::getFont(PDFThemeFonts::Role::Small); }
    static QFont headFont() { return PDFThemeFonts::getFont(PDFThemeFonts::Role::Caption); }
    static QFont codeFont() { return PDFThemeFonts::getFont(PDFThemeFonts::Role::Small); }

    /// A numeric column is right-aligned
    static bool isNumeric(PDFDocumentToolTableValueType type)
    {
        return type == PDFDocumentToolTableValueType::Integer || type == PDFDocumentToolTableValueType::Real;
    }

    /// Makes the columns as wide as \p available together: a column, which wants no more than its equal share of the room,
    /// keeps its width (a type, a number, a page), the wide ones divide the rest among them
    static void shrinkWidths(std::vector<int>* widths, int available)
    {
        std::vector<bool> isKept(widths->size(), false);
        int room = available;
        int count = int(widths->size());
        bool isChanged = true;
        while (isChanged && count > 0)
        {
            isChanged = false;
            const int share = room / count;
            for (size_t i = 0; i < widths->size(); ++i)
            {
                if (!isKept[i] && (*widths)[i] <= share)
                {
                    isKept[i] = true;
                    isChanged = true;
                    room -= (*widths)[i];
                    --count;
                }
            }
        }

        for (size_t i = 0; i < widths->size() && count > 0; ++i)
        {
            if (!isKept[i])
            {
                // The rest of the division goes to the last ones: no pixel of the card is lost
                (*widths)[i] = qMax(MINIMUM_COLUMN / 2, room / count);
                room -= (*widths)[i];
                --count;
            }
        }
    }

    /// Longest text of a cell, which is laid out on its line (a longer one is cut anyway)
    static constexpr int MAXIMUM_LINE_TEXT = 4096;

    /// The room, in which a text is not elided: the measured widths are rounded, a text of exactly its width would be
    static int textWidth(const QString& text, const QFontMetrics& metrics)
    {
        constexpr int ROUNDING = 2;
        return metrics.horizontalAdvance(text.left(MAXIMUM_LINE_TEXT)) + ROUNDING;
    }

    /// The width of one color of a cell: the circle with its text
    static int colorWidth(const PDFOutputColorItem& item, const QFontMetrics& metrics)
    {
        return (item.color.isValid() ? CIRCLE_SIZE + CIRCLE_GAP : 0) + textWidth(item.getText(), metrics);
    }

    /// The text as it is drawn in the room of its cell
    static QString shownText(const QString& text, const QFontMetrics& metrics, int room)
    {
        return metrics.elidedText(text.left(MAXIMUM_LINE_TEXT), Qt::ElideRight, room);
    }

    /// The width of the colors of a cell: the circles with their texts
    static int colorsWidth(const PDFOutputColorItems& items, const QFontMetrics& metrics)
    {
        int width = 0;
        for (const PDFOutputColorItem& item : items)
        {
            width += (width > 0 ? COLOR_GAP : 0) + colorWidth(item, metrics);
        }
        return width;
    }

    /// The number of the colors of a cell, which are not drawn: "+2"
    static QString moreText(qsizetype count)
    {
        return tr("+%1", "Number of the colors of a cell of the preview, which have no room").arg(PDFAppToolValueFormatter().formatInteger(count));
    }

    /// The number of the colors drawn in the room of a cell: all of them, or as many whole ones as fit with the number of
    /// the others behind them, at least one (its text is elided then)
    static qsizetype shownColors(const PDFOutputColorItems& items, const QFontMetrics& metrics, int room)
    {
        if (colorsWidth(items, metrics) <= room)
        {
            return items.size();
        }

        qsizetype count = 0;
        int width = 0;
        while (count + 1 < items.size())
        {
            width += (count > 0 ? COLOR_GAP : 0) + colorWidth(items[count], metrics);
            if (width + COLOR_GAP + metrics.horizontalAdvance(moreText(items.size() - count - 1)) > room)
            {
                break;
            }
            ++count;
        }
        return qMax<qsizetype>(count, 1);
    }

    /// The colors of a cell: a filled circle with a thin line around it, so white and yellow are seen on a light card
    /// and black on a dark one, then the text with the value of the color; colors without a room are a number ("+2"), a
    /// circle never stands without its text
    static void paintColors(QPainter* painter, const QRect& cell, Qt::LayoutDirection direction, const PDFOutputColorItems& items, const QFont& font, const QColor& textColor)
    {
        if (items.empty())
        {
            return;
        }

        const QFontMetrics metrics(font);
        const int alignment = QStyle::visualAlignment(direction, Qt::AlignLeft | Qt::AlignVCenter) | Qt::TextSingleLine;
        const qsizetype shownCount = shownColors(items, metrics, cell.width());
        const QString more = shownCount < items.size() ? moreText(items.size() - shownCount) : QString();
        const int moreWidth = more.isEmpty() ? 0 : COLOR_GAP + metrics.horizontalAdvance(more);
        int x = cell.left();
        for (qsizetype i = 0; i < shownCount; ++i)
        {
            const PDFOutputColorItem& item = items[i];
            if (item.color.isValid())
            {
                const QRect circle = QStyle::visualRect(direction, cell, QRect(x, cell.top() + (cell.height() - CIRCLE_SIZE) / 2, CIRCLE_SIZE, CIRCLE_SIZE));
                PDFPainterStateGuard guard(painter);
                painter->setPen(QPen(PDFStylePainter::color(PDFThemeColors::IconMuted), 1.0));
                painter->setBrush(item.color);
                painter->drawEllipse(QRectF(circle).adjusted(0.5, 0.5, -0.5, -0.5));
                x += CIRCLE_SIZE + CIRCLE_GAP;
            }

            const int room = qMax(0, cell.right() + 1 - moreWidth - x);
            const QString text = shownText(item.getText(), metrics, room);
            PDFStylePainter::text(painter, QRectF(QStyle::visualRect(direction, cell, QRect(x, cell.top(), room, cell.height()))), alignment, text, font, textColor);
            x += metrics.horizontalAdvance(text) + COLOR_GAP;
        }
        if (!more.isEmpty())
        {
            const QRect moreRect(x, cell.top(), qMax(0, cell.right() + 1 - x), cell.height());
            PDFStylePainter::text(painter, QRectF(QStyle::visualRect(direction, cell, moreRect)), alignment, more, font, PDFStylePainter::color(PDFThemeColors::TextTertiary));
        }
    }

    /// The height of a wrapped text
    static int textHeight(const QString& text, const QFont& font, int width)
    {
        return QFontMetrics(font).boundingRect(QRect(0, 0, qMax(1, width), 1 << 24), Qt::TextWordWrap, text).height();
    }
};

#if QT_CONFIG(accessibility)

/// The accessible interface of the preview: a document, whose value is the whole text of the report - the cells of its
/// tables are painted, a cut one has its whole text there. It keeps no pointer beside the widget of Qt's interface
class PDFAppReportPreviewAccessible : public QAccessibleWidgetV2
{
public:
    explicit PDFAppReportPreviewAccessible(PDFAppReportPreview* preview) :
        QAccessibleWidgetV2(preview, QAccessible::Document)
    {

    }

    virtual QString text(QAccessible::Text type) const override
    {
        const PDFAppReportPreview* preview = qobject_cast<const PDFAppReportPreview*>(object());
        return type == QAccessible::Value && preview ? preview->getPlainText() : QAccessibleWidgetV2::text(type);
    }

    /// The factory of the interface (QAccessible::installFactory)
    static QAccessibleInterface* create(const QString& className, QObject* object)
    {
        if (className != QLatin1String(PDFAppReportPreview::staticMetaObject.className()))
        {
            return nullptr;
        }

        PDFAppReportPreview* preview = qobject_cast<PDFAppReportPreview*>(object);
        return preview ? new PDFAppReportPreviewAccessible(preview) : nullptr;
    }
};

/// The registration of the factory: installed once, removed when the library is unloaded while the application runs
class PDFAppReportPreviewAccessibleRegistration
{
public:
    PDFAppReportPreviewAccessibleRegistration()
    {
        QAccessible::installFactory(&PDFAppReportPreviewAccessible::create);
    }

    ~PDFAppReportPreviewAccessibleRegistration()
    {
        if (QCoreApplication::instance())
        {
            QAccessible::removeFactory(&PDFAppReportPreviewAccessible::create);
        }
    }

    PDFAppReportPreviewAccessibleRegistration(const PDFAppReportPreviewAccessibleRegistration&) = delete;
    PDFAppReportPreviewAccessibleRegistration& operator=(const PDFAppReportPreviewAccessibleRegistration&) = delete;
};

#endif  // QT_CONFIG(accessibility)

PDFAppReportPreview::PDFAppReportPreview(QWidget* parent) :
    BaseClass(parent)
{
#if QT_CONFIG(accessibility)
    static PDFAppReportPreviewAccessibleRegistration registration;
    Q_UNUSED(registration);
#endif

    setObjectName(QStringLiteral("reportPreview"));
    setAccessibleName(tr("Preview of the report"));
    PDFDeferredDeletion::connect(PDFThemeManager::getInstance(), &PDFThemeManager::themeChanged, this, &PDFAppReportPreview::onThemeChanged);
}

PDFAppReportPreview::~PDFAppReportPreview() = default;

void PDFAppReportPreview::setReport(const PDFDocumentToolTableSection& report, PDFDocumentToolDateFormat dateFormat)
{
    // The blocks point into the model: they are laid out again from the copy
    m_blocks.clear();
    m_report = report;
    m_dateFormat = dateFormat;
    m_layoutWidth = -1;
    layoutBlocks(width());
    updateGeometry();
    update();
}

void PDFAppReportPreview::setDimmed(bool isDimmed)
{
    if (m_isDimmed != isDimmed)
    {
        m_isDimmed = isDimmed;
        update();
    }
}

int PDFAppReportPreview::getSectionTop(const QString& sectionName) const
{
    for (const Block& block : m_blocks)
    {
        if (block.kind == Block::Kind::Heading && block.sectionName == sectionName)
        {
            return block.top;
        }
    }
    return -1;
}

QStringList PDFAppReportPreview::getBlockTexts() const
{
    QStringList texts;
    for (const Block& block : m_blocks)
    {
        if (block.kind == Block::Kind::Table && block.table)
        {
            QStringList cells;
            for (const PDFDocumentToolTableColumn& column : block.table->columns)
            {
                cells << column.title;
            }
            for (int row = 0; row < block.shownRows; ++row)
            {
                const std::vector<QVariant>& values = block.table->rows[row];
                for (size_t i = 0; i < block.table->columns.size(); ++i)
                {
                    cells << (i < values.size() ? getCellText(values[i], block.table->columns[i]) : QString());
                }
            }
            texts << cells.join(QLatin1Char('|'));
        }
        else
        {
            texts << block.text;
        }
    }
    return texts;
}

QString PDFAppReportPreview::getCellText(const QVariant& value, const PDFDocumentToolTableColumn& column) const
{
    static const PDFAppToolValueFormatter formatter;
    return PDFDocumentToolTableWriter::getCellText(value, column, &formatter, m_dateFormat);
}

QString PDFAppReportPreview::getPlainText() const
{
    QStringList lines;
    for (const Block& block : m_blocks)
    {
        if (block.kind != Block::Kind::Table || !block.table)
        {
            lines << block.text;
            continue;
        }

        // A cell without its column is no information for a listener; an empty one says nothing
        for (int row = 0; row < block.shownRows; ++row)
        {
            const std::vector<QVariant>& values = block.table->rows[row];
            QStringList cells;
            for (size_t i = 0; i < block.table->columns.size() && i < values.size(); ++i)
            {
                const QString text = getCellText(values[i], block.table->columns[i]);
                if (!text.isEmpty())
                {
                    cells << tr("%1: %2", "A cell of a table: the title of its column and its value").arg(block.table->columns[i].title, text);
                }
            }
            lines << cells.join(QStringLiteral("; "));
        }
    }
    return lines.join(QLatin1Char('\n'));
}

QRect PDFAppReportPreview::getCellRect(const Block& block, int row, size_t column) const
{
    int x = PADDING + block.indent + 1;
    for (size_t i = 0; i < column; ++i)
    {
        x += block.columnWidths[i];
    }
    const int top = block.top + 1 + (row + 1) * ROW_HEIGHT;
    const int cellWidth = qMax(1, block.columnWidths[column] - 2 * PDFAppReportPreviewHelper::CELL_PADDING);
    return QStyle::visualRect(layoutDirection(), rect(), QRect(x + PDFAppReportPreviewHelper::CELL_PADDING, top, cellWidth, ROW_HEIGHT));
}

PDFAppReportPreview::CutCell PDFAppReportPreview::getCutCellAt(const QPoint& position) const
{
    using Helper = PDFAppReportPreviewHelper;

    CutCell result;
    for (const Block& block : m_blocks)
    {
        if (block.kind != Block::Kind::Table || !block.table || position.y() < block.top || position.y() >= block.top + block.height)
        {
            continue;
        }

        const int row = qMin((position.y() - block.top - 1) / ROW_HEIGHT - 1, block.shownRows - 1);
        for (size_t column = 0; column < block.columnWidths.size() && column < block.table->columns.size(); ++column)
        {
            const PDFDocumentToolTableColumn& definition = block.table->columns[column];
            const QRect cell = getCellRect(block, row, column);
            if (!cell.contains(position))
            {
                continue;
            }

            // The same decisions as those of paintTable
            bool isCut = false;
            QString text;
            if (row < 0)
            {
                isCut = Helper::shownText(definition.title, QFontMetrics(Helper::headFont()), cell.width()) != definition.title;
            }
            else if (const std::vector<QVariant>& values = block.table->rows[row]; column < values.size())
            {
                const QFontMetrics metrics(Helper::cellFont());
                text = getCellText(values[column], definition);
                isCut = definition.type == PDFDocumentToolTableValueType::Color ? Helper::colorsWidth(PDFDocumentToolTable::getColors(values[column]), metrics) > cell.width()
                                                                                : Helper::shownText(text, metrics, cell.width()) != text;
            }
            if (isCut)
            {
                result.title = definition.title;
                result.text = text;
            }
            return result;
        }
    }
    return result;
}

bool PDFAppReportPreview::event(QEvent* event)
{
    if (event->type() == QEvent::ToolTip)
    {
        // A cut cell shows its whole text below the title of its column
        constexpr int MAXIMUM_TOOLTIP = 1000;
        const QHelpEvent* helpEvent = static_cast<const QHelpEvent*>(event);
        const CutCell cell = getCutCellAt(helpEvent->pos());
        if (cell.title.isEmpty() && cell.text.isEmpty())
        {
            PDFToolTip::hideText();
            event->ignore();
        }
        else
        {
            const QString text = cell.text.size() > MAXIMUM_TOOLTIP ? cell.text.left(MAXIMUM_TOOLTIP) + QStringLiteral("…") : cell.text;
            PDFToolTip::showText(helpEvent->globalPos(), cell.title, QString(), text, this);
        }
        return true;
    }
    return BaseClass::event(event);
}

QSize PDFAppReportPreview::sizeHint() const
{
    return QSize(774, qMax(200, m_contentHeight));
}

QSize PDFAppReportPreview::minimumSizeHint() const
{
    return QSize(240, 100);
}

int PDFAppReportPreview::heightForWidth(int width) const
{
    if (width == m_layoutWidth)
    {
        return m_contentHeight;
    }
    PDFAppReportPreview* self = const_cast<PDFAppReportPreview*>(this);
    self->layoutBlocks(width);
    return m_contentHeight;
}

void PDFAppReportPreview::resizeEvent(QResizeEvent* event)
{
    BaseClass::resizeEvent(event);
    if (width() != m_layoutWidth)
    {
        layoutBlocks(width());
        updateGeometry();
    }
}

void PDFAppReportPreview::onThemeChanged()
{
    update();
}

void PDFAppReportPreview::layoutBlocks(int width)
{
    using Helper = PDFAppReportPreviewHelper;

    m_blocks.clear();
    m_layoutWidth = width;
    const int contentWidth = qMax(100, width - 2 * PADDING);
    int y = PADDING;

    // The title of the report (484:15472 "Report on Project_Report.pdf")
    if (!m_report.title.isEmpty())
    {
        Block block;
        block.kind = Block::Kind::Title;
        block.top = y;
        block.text = m_report.title;
        block.height = Helper::textHeight(block.text, Helper::titleFont(), contentWidth);
        y += block.height + Helper::GAP;
        m_blocks.push_back(std::move(block));
    }

    addSectionBlocks(m_report, 0, contentWidth, &y);
    m_contentHeight = y + PADDING - Helper::GAP;
}

void PDFAppReportPreview::addSectionBlocks(const PDFDocumentToolTableSection& section, int depth, int width, int* y)
{
    using Helper = PDFAppReportPreviewHelper;

    if (depth > MAXIMUM_DEPTH)
    {
        return;
    }

    // The nested sections are indented from the third level (the structure tree, 484:17763)
    const int indent = qMax(0, depth - 1) * Helper::INDENT;
    const int blockWidth = qMax(60, width - indent);

    // The tables of a section with more of them are told apart by their titles ("Page 1", "Pages 2-3"); the title of the
    // only table repeats the title of its section
    int tableCount = 0;
    for (const PDFDocumentToolTableItem& item : section.items)
    {
        tableCount += item.kind == PDFDocumentToolTableItem::Kind::Table ? 1 : 0;
    }

    for (const PDFDocumentToolTableItem& item : section.items)
    {
        if (tableCount > 1 && item.kind == PDFDocumentToolTableItem::Kind::Table && !item.table.title.isEmpty())
        {
            Block title;
            title.kind = Block::Kind::TableTitle;
            title.top = *y;
            title.indent = indent;
            title.text = item.table.title;
            title.height = Helper::textHeight(title.text, Helper::tableTitleFont(), blockWidth);
            *y += title.height + Helper::TABLE_TITLE_GAP;
            m_blocks.push_back(std::move(title));
        }

        Block block;
        block.top = *y;
        block.indent = indent;
        switch (item.kind)
        {
            case PDFDocumentToolTableItem::Kind::Paragraph:
                block.kind = Block::Kind::Paragraph;
                block.text = item.text;
                block.height = Helper::textHeight(block.text, Helper::paragraphFont(), blockWidth);
                break;

            case PDFDocumentToolTableItem::Kind::Code:
            {
                // At most MAXIMUM_CODE_LINES lines, each on one line (a script keeps its lines, never run)
                block.kind = Block::Kind::Code;
                QStringList lines = item.text.split(QLatin1Char('\n'));
                if (lines.size() > MAXIMUM_CODE_LINES)
                {
                    const qsizetype more = lines.size() - MAXIMUM_CODE_LINES;
                    lines = lines.mid(0, MAXIMUM_CODE_LINES);
                    lines << tr("… %Ln more lines follow in the saved report.", nullptr, int(qMin<qsizetype>(more, std::numeric_limits<int>::max())));
                }
                block.text = lines.join(QLatin1Char('\n'));
                block.height = int(lines.size()) * QFontMetrics(Helper::codeFont()).lineSpacing() + 2 * Helper::CODE_PADDING;
                break;
            }

            case PDFDocumentToolTableItem::Kind::Table:
            {
                block.kind = Block::Kind::Table;
                block.table = &item.table;
                block.shownRows = int(qMin<size_t>(item.table.rows.size(), size_t(MAXIMUM_TABLE_ROWS)));
                block.height = (1 + block.shownRows) * ROW_HEIGHT + 2;

                // The widths of the columns by their content (the first rows), shrunk to the width of the card
                const int columnCount = int(item.table.columns.size());
                std::vector<int> widths(columnCount, Helper::MINIMUM_COLUMN);
                const QFontMetrics cellMetrics(Helper::cellFont());
                const QFontMetrics headMetrics(Helper::headFont());
                for (int column = 0; column < columnCount; ++column)
                {
                    widths[column] = qMax(widths[column], Helper::textWidth(item.table.columns[column].title, headMetrics) + 2 * Helper::CELL_PADDING);
                    for (int row = 0; row < qMin(block.shownRows, int(Helper::MEASURED_ROWS)); ++row)
                    {
                        const std::vector<QVariant>& cells = item.table.rows[row];
                        if (column < int(cells.size()))
                        {
                            const PDFDocumentToolTableColumn& definition = item.table.columns[column];
                            const int cellWidth = definition.type == PDFDocumentToolTableValueType::Color ? Helper::colorsWidth(PDFDocumentToolTable::getColors(cells[column]), cellMetrics)
                                                                                                           : Helper::textWidth(getCellText(cells[column], definition), cellMetrics);
                            widths[column] = qMax(widths[column], cellWidth + 2 * Helper::CELL_PADDING);
                        }
                    }
                }
                int total = 0;
                for (const int value : widths)
                {
                    total += value;
                }
                const int available = blockWidth - 2;
                if (total > 0 && total != available)
                {
                    // The last text column takes the rest (484:15472 Value, 484:17261 Name), so the numbers stay
                    // beside their heads; a table of numbers only gives it to its last column. Or the wide
                    // columns shrink.
                    if (total < available)
                    {
                        int restColumn = columnCount - 1;
                        for (int column = columnCount - 1; column >= 0; --column)
                        {
                            if (!Helper::isNumeric(item.table.columns[column].type))
                            {
                                restColumn = column;
                                break;
                            }
                        }
                        widths[restColumn] += available - total;
                    }
                    else
                    {
                        Helper::shrinkWidths(&widths, available);
                    }
                }
                block.columnWidths = std::move(widths);

                if (int(item.table.rows.size()) > block.shownRows)
                {
                    m_blocks.push_back(block);
                    *y += block.height + Helper::GAP;

                    Block note;
                    note.kind = Block::Kind::Paragraph;
                    note.top = *y;
                    note.indent = indent;
                    note.text = tr("%Ln more rows follow in the saved report.", nullptr, int(qMin<size_t>(item.table.rows.size() - size_t(block.shownRows), size_t(std::numeric_limits<int>::max()))));
                    note.height = Helper::textHeight(note.text, Helper::paragraphFont(), blockWidth);
                    *y += note.height + Helper::GAP;
                    m_blocks.push_back(std::move(note));
                    continue;
                }
                break;
            }

            case PDFDocumentToolTableItem::Kind::Section:
            {
                if (item.sectionIndex < 0 || item.sectionIndex >= int(section.sections.size()))
                {
                    continue;
                }

                const PDFDocumentToolTableSection& nested = section.sections[item.sectionIndex];
                if (!nested.title.isEmpty())
                {
                    Block heading;
                    heading.kind = Block::Kind::Heading;
                    heading.top = *y;
                    heading.indent = indent;
                    heading.text = nested.title;
                    heading.sectionName = nested.name;
                    heading.height = Helper::textHeight(heading.text, Helper::headingFont(), blockWidth);
                    *y += heading.height + Helper::GAP;
                    m_blocks.push_back(std::move(heading));
                }
                addSectionBlocks(nested, depth + 1, width, y);
                continue;
            }
        }

        *y += block.height + Helper::GAP;
        m_blocks.push_back(std::move(block));
    }
}

void PDFAppReportPreview::paintEvent(QPaintEvent* event)
{
    // A layout may have measured another width (heightForWidth): the blocks of this width
    if (m_layoutWidth != width())
    {
        layoutBlocks(width());
    }

    QPainter painter(this);
    PDFPainterStateGuard guard(&painter);
    painter.setRenderHint(QPainter::Antialiasing);

    // The white card of the canvas (484:15472: bg/surface, radius 12)
    PDFStylePainter::fill(&painter, QRectF(rect()), PDFStylePainter::Radii(12), PDFThemeColors::BgSurface);
    if (m_isDimmed)
    {
        painter.setOpacity(0.5);
    }

    // Only the blocks in the rectangle of the event (a report of many rows)
    const QRect area = event->rect();
    for (const Block& block : m_blocks)
    {
        if (block.top > area.bottom() || block.top + block.height < area.top())
        {
            continue;
        }
        paintBlock(&painter, block);
    }
}

void PDFAppReportPreview::paintBlock(QPainter* painter, const Block& block) const
{
    using Helper = PDFAppReportPreviewHelper;

    const Qt::LayoutDirection direction = layoutDirection();
    const QRect logical(PADDING + block.indent, block.top, qMax(1, width() - 2 * PADDING - block.indent), block.height);
    const QRect rect = QStyle::visualRect(direction, this->rect(), logical);
    const int alignment = QStyle::visualAlignment(direction, Qt::AlignLeft | Qt::AlignTop) | Qt::TextWordWrap;
    switch (block.kind)
    {
        case Block::Kind::Title:
            painter->setFont(Helper::titleFont());
            painter->setPen(PDFStylePainter::color(PDFThemeColors::TextPrimary));
            painter->drawText(rect, alignment, block.text);
            break;

        case Block::Kind::Heading:
            painter->setFont(Helper::headingFont());
            painter->setPen(PDFStylePainter::color(PDFThemeColors::TextPrimary));
            painter->drawText(rect, alignment, block.text);
            break;

        case Block::Kind::TableTitle:
            painter->setFont(Helper::tableTitleFont());
            painter->setPen(PDFStylePainter::color(PDFThemeColors::TextSecondary));
            painter->drawText(rect, alignment, block.text);
            break;

        case Block::Kind::Paragraph:
            painter->setFont(Helper::paragraphFont());
            painter->setPen(PDFStylePainter::color(PDFThemeColors::TextTertiary));
            painter->drawText(rect, alignment, block.text);
            break;

        case Block::Kind::Code:
        {
            // 484:16862: bg/subtle, radius 8, padding 12, the lines as they are
            PDFStylePainter::fill(painter, QRectF(rect), PDFStylePainter::Radii(8), PDFThemeColors::BgSubtle);
            PDFPainterStateGuard guard(painter);
            painter->setClipRect(rect.adjusted(Helper::CODE_PADDING, Helper::CODE_PADDING, -Helper::CODE_PADDING, -Helper::CODE_PADDING));
            painter->setFont(Helper::codeFont());
            painter->setPen(PDFStylePainter::color(PDFThemeColors::TextPrimary));
            const int lineHeight = QFontMetrics(Helper::codeFont()).lineSpacing();
            const QStringList lines = block.text.split(QLatin1Char('\n'));
            const QRect clip = painter->clipBoundingRect().toAlignedRect();
            for (int i = 0; i < lines.size(); ++i)
            {
                const QRect line(rect.left() + Helper::CODE_PADDING, rect.top() + Helper::CODE_PADDING + i * lineHeight, rect.width() - 2 * Helper::CODE_PADDING, lineHeight);
                if (line.bottom() < clip.top() || line.top() > clip.bottom())
                {
                    continue;
                }
                painter->drawText(line, QStyle::visualAlignment(direction, Qt::AlignLeft | Qt::AlignVCenter) | Qt::TextSingleLine, lines[i].left(4096));
            }
            break;
        }

        case Block::Kind::Table:
            paintTable(painter, block);
            break;
    }
}

void PDFAppReportPreview::paintTable(QPainter* painter, const Block& block) const
{
    using Helper = PDFAppReportPreviewHelper;

    if (!block.table)
    {
        return;
    }

    // 484:15472: a card (border/default, radius 8), the head bg/subtle with Medium 11 text/tertiary, the rows
    // Regular 12 with dividers; a number to the right
    const Qt::LayoutDirection direction = layoutDirection();
    const QRect area = rect();
    const QRect logical(PADDING + block.indent, block.top, qMax(1, width() - 2 * PADDING - block.indent), block.height);
    const QRectF card(QStyle::visualRect(direction, area, logical));
    PDFPainterStateGuard guard(painter);
    painter->setClipPath(PDFStylePainter::roundedPath(card, PDFStylePainter::Radii(8)));
    PDFStylePainter::fillRect(painter, QRectF(card.left(), card.top(), card.width(), ROW_HEIGHT + 1), PDFThemeColors::BgSubtle);

    const QFont headFont = Helper::headFont();
    const QFont cellFont = Helper::cellFont();
    const QColor headColor = PDFStylePainter::color(PDFThemeColors::TextTertiary);
    const QColor cellColor = PDFStylePainter::color(PDFThemeColors::TextPrimary);
    const std::vector<PDFDocumentToolTableColumn>& columns = block.table->columns;
    for (int row = -1; row < block.shownRows; ++row)
    {
        const int top = block.top + 1 + (row + 1) * ROW_HEIGHT;
        if (row >= 0)
        {
            const QRect divider = QStyle::visualRect(direction, area, QRect(logical.left(), top, logical.width(), 1));
            PDFStylePainter::fillRect(painter, QRectF(divider), PDFThemeColors::BorderDivider);
        }

        for (size_t column = 0; column < columns.size() && column < block.columnWidths.size(); ++column)
        {
            const QRect cell = getCellRect(block, row, column);
            // 484:17261: the head of a numeric column is right-aligned above its values ("Left", "Top", …)
            const bool isNumber = Helper::isNumeric(columns[column].type);
            const int alignment = QStyle::visualAlignment(direction, (isNumber ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter) | Qt::TextSingleLine;
            if (row < 0)
            {
                const QString shown = Helper::shownText(columns[column].title, QFontMetrics(headFont), cell.width());
                PDFStylePainter::text(painter, QRectF(cell), alignment, shown, headFont, headColor);
            }
            else
            {
                const std::vector<QVariant>& values = block.table->rows[row];
                if (columns[column].type == PDFDocumentToolTableValueType::Color)
                {
                    Helper::paintColors(painter, cell, direction, column < values.size() ? PDFDocumentToolTable::getColors(values[column]) : PDFOutputColorItems(), cellFont, cellColor);
                    continue;
                }
                const QString text = column < values.size() ? getCellText(values[column], columns[column]) : QString();
                const QString shown = Helper::shownText(text, QFontMetrics(cellFont), cell.width());
                PDFStylePainter::text(painter, QRectF(cell), alignment, shown, cellFont, cellColor);
            }
        }
    }

    painter->setClipping(false);
    PDFStylePainter::strokeInside(painter, card, PDFStylePainter::Radii(8), PDFThemeColors::BorderDefault);
}

}   // namespace pdf

#include "moc_pdfappreportpreview.cpp"
