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

#include "pdfdocumenttooltablepdfwriter.h"
#include "pdfaction.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfoperationcontrol.h"
#include "pdfoutline.h"
#include "pdfpainterutils.h"
#include "pdfprogress.h"

#include <QBuffer>
#include <QFont>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QPainter>
#include <QPdfWriter>
#include <QTextLayout>

#include <algorithm>
#include <memory>
#include <numeric>

#include "pdfdbgheap.h"

namespace pdf
{

/// The layout of a report on pages. The same flow runs twice or more: without a painter it counts the lines and the
/// pages ("Page 2 of 7" needs their number), with the painter it draws; the counted lines are kept, so both flows
/// break the pages at the same places. The coordinates are units of the resolution of the writer.
class PDFDocumentToolTablePdfLayout
{
public:
    explicit PDFDocumentToolTablePdfLayout(QPdfWriter* writer, const PDFDocumentToolTableSection& document, const PDFDocumentToolTableWriter::Options& options, const QDateTime& creationTime, int maximumPages);

    /// A heading with its place (the outline)
    struct Heading
    {
        QString title;
        int level = 0;
        int page = 0;       ///< Index of the page
        qreal top = 0.0;    ///< From the top of the page, in points
    };

    /// Counts the pages; false = canceled
    bool measure();

    /// Draws the pages (after measure); false = canceled
    bool draw(QPainter* painter);

    int getPageCount() const { return m_pageCount; }
    const std::vector<Heading>& getHeadings() const { return m_headings; }

private:
    /// A font with the height of its lines. All lines of a text have the same height, whatever font a character takes,
    /// so the height of a text is the number of its lines.
    struct Style
    {
        Style(const QStringList& families, QFont::StyleHint hint, qreal pointSize, QFont::Weight weight, const QColor& textColor, QPaintDevice* device);

        QFont font;
        QColor color;
        qreal ascent = 0.0;
        qreal lineHeight = 0.0;
        std::shared_ptr<QFontMetricsF> metrics;
    };

    /// A laid out text of more parts (a cell with colors has a part for each color)
    class Text
    {
    public:
        struct Part
        {
            std::unique_ptr<QTextLayout> layout;
            int firstLine = 0;
            QColor circle;
        };

        std::vector<Part> parts;
        int lineCount = 0;
    };

    static constexpr qreal MARGIN = 42.0;               ///< Points
    static constexpr qreal FOOTER_HEIGHT = 24.0;
    static constexpr qreal CELL_PADDING = 5.0;
    static constexpr qreal ROW_PADDING = 3.0;
    static constexpr qreal CIRCLE_SIZE = 7.0;
    static constexpr qreal CIRCLE_SPACE = 11.0;
    static constexpr qreal BLOCK_GAP = 9.0;
    static constexpr int MEASURED_ROWS = 200;           ///< Rows of a table measured for the widths of its columns
    static constexpr int MAXIMUM_HEADINGS = 20000;      ///< Most bookmarks

    qreal unit(qreal points) const { return points * m_unit; }

    /// The space beside the text of a cell; a table of many narrow columns has less of it, so a letter always fits
    qreal getCellPadding(size_t columnCount) const { return qMin(unit(CELL_PADDING), 0.15 * m_width / qreal(qMax<size_t>(columnCount, 1))); }
    bool isStopped() const { return m_isCut || m_isCanceled; }

    /// Checks the cancellation now and then
    bool checkCanceled();

    void run();
    void newPage();

    /// Begins a new page, when \p height is not left on this one
    void ensure(qreal height);

    void drawFooter();
    void drawTitle(const PDFDocumentToolTableSection& document);
    void addSection(const PDFDocumentToolTableSection& section, int depth);
    void addHeading(const QString& title, int level);
    void addParagraph(const QString& text, const Style& style, qreal gap);
    void addCode(const QString& code);
    void addTable(const PDFDocumentToolTable& table, const QString& sectionTitle);

    /// The widths of the columns by their content
    std::vector<qreal> getColumnWidths(const PDFDocumentToolTable& table) const;

    Text createText(const QString& text, const Style& style, qreal width, Qt::Alignment alignment) const;
    void addPart(Text* text, const QString& string, const QColor& circle, const Style& style, qreal width, Qt::Alignment alignment) const;
    Text createCell(const QVariant& value, const PDFDocumentToolTableColumn& column, qreal width) const;

    /// Draws the lines from \p firstLine, \p count of them
    void drawText(const Text& text, const Style& style, const QPointF& position, int firstLine, int count);

    /// The number of lines counted by the first flow, or counted now by \p count
    template<typename Function>
    int getLineCount(Function count);

    static QString toLayoutText(const QString& text);

    QPdfWriter* m_writer;
    const PDFDocumentToolTableSection& m_document;
    const PDFDocumentToolTableWriter::Options& m_options;
    const PDFDocumentToolValueFormatter* m_formatter;
    QDateTime m_creationTime;
    int m_maximumPages;
    qreal m_unit;
    QPainter* m_painter = nullptr;

    Style m_titleStyle;
    Style m_headingStyle;
    Style m_subheadingStyle;
    Style m_textStyle;
    Style m_noteStyle;
    Style m_cellStyle;
    Style m_headStyle;
    Style m_codeStyle;

    qreal m_left = 0.0;
    qreal m_width = 0.0;
    qreal m_top = 0.0;
    qreal m_bottom = 0.0;

    // The state of a flow
    qreal m_y = 0.0;
    int m_page = 0;
    bool m_isCut = false;
    bool m_isCanceled = false;
    bool m_isCutSaid = false;               ///< The report is longer than its pages: the first page says so
    qint64 m_steps = 0;
    int m_pageCount = 0;
    std::vector<int> m_lineCounts;          ///< The lines of the texts in the order of the flow
    size_t m_lineCursor = 0;
    std::vector<std::vector<qreal>> m_columnWidths;     ///< The widths of the tables in the order of the flow
    size_t m_tableCursor = 0;
    std::vector<Heading> m_headings;
};

PDFDocumentToolTablePdfLayout::Style::Style(const QStringList& families, QFont::StyleHint hint, qreal pointSize, QFont::Weight weight, const QColor& textColor, QPaintDevice* device) :
    color(textColor)
{
    font.setFamilies(families);
    font.setStyleHint(hint);
    font.setPointSizeF(pointSize);
    font.setWeight(weight);

    // The glyphs keep their places at any zoom
    font.setHintingPreference(QFont::PreferNoHinting);

    // No contextual forms and no ligatures of the Latin letters ("=>" as an arrow, a raised colon between digits,
    // "fi" as one glyph): these glyphs have no character of their own, and Qt writes the characters of a PDF by the
    // glyphs, so the text could not be found and copied
    for (const char* feature : { "calt", "liga", "clig", "dlig", "case" })
    {
        if (const std::optional<QFont::Tag> tag = QFont::Tag::fromString(QLatin1StringView(feature)))
        {
            font.setFeature(*tag, 0);
        }
    }
    font = QFont(font, device);
    metrics = std::make_shared<QFontMetricsF>(font, device);
    ascent = metrics->ascent();

    // A little more than the font wants: another font of a missing character may be higher
    constexpr qreal LINE_FACTOR = 1.12;
    lineHeight = (metrics->ascent() + metrics->descent()) * LINE_FACTOR;
}

PDFDocumentToolTablePdfLayout::PDFDocumentToolTablePdfLayout(QPdfWriter* writer, const PDFDocumentToolTableSection& document, const PDFDocumentToolTableWriter::Options& options,
                                                             const QDateTime& creationTime, int maximumPages) :
    m_writer(writer),
    m_document(document),
    m_options(options),
    m_formatter(options.formatter ? options.formatter : PDFDocumentToolValueFormatter::getCLocale()),
    m_creationTime(creationTime),
    m_maximumPages(maximumPages),
    m_unit(writer->resolution() / 72.0),
    // The font of the application first (Inter and JetBrains Mono are registered by it), then a font of the system
    m_titleStyle({ QStringLiteral("Inter"), QStringLiteral("Segoe UI"), QStringLiteral("Helvetica Neue"), QStringLiteral("Noto Sans"), QStringLiteral("Liberation Sans"), QStringLiteral("DejaVu Sans"), QStringLiteral("Arial") },
                 QFont::SansSerif, 18.0, QFont::DemiBold, QColor(0x1B, 0x1F, 0x24), writer),
    m_headingStyle(m_titleStyle.font.families(), QFont::SansSerif, 13.0, QFont::DemiBold, m_titleStyle.color, writer),
    m_subheadingStyle(m_titleStyle.font.families(), QFont::SansSerif, 10.0, QFont::DemiBold, m_titleStyle.color, writer),
    m_textStyle(m_titleStyle.font.families(), QFont::SansSerif, 9.0, QFont::Normal, m_titleStyle.color, writer),
    m_noteStyle(m_titleStyle.font.families(), QFont::SansSerif, 8.0, QFont::Normal, QColor(0x5B, 0x64, 0x70), writer),
    m_cellStyle(m_titleStyle.font.families(), QFont::SansSerif, 7.5, QFont::Normal, m_titleStyle.color, writer),
    m_headStyle(m_titleStyle.font.families(), QFont::SansSerif, 7.5, QFont::DemiBold, QColor(0x3D, 0x45, 0x50), writer),
    m_codeStyle({ QStringLiteral("JetBrains Mono"), QStringLiteral("Consolas"), QStringLiteral("Menlo"), QStringLiteral("DejaVu Sans Mono"), QStringLiteral("Liberation Mono"), QStringLiteral("Courier New") },
                QFont::Monospace, 7.0, QFont::Normal, m_titleStyle.color, writer)
{
    const QSizeF size = writer->pageLayout().fullRect(QPageLayout::Point).size();
    m_left = unit(MARGIN);
    m_width = unit(size.width() - 2.0 * MARGIN);
    m_top = unit(MARGIN);
    m_bottom = unit(size.height() - MARGIN - FOOTER_HEIGHT);
}

QString PDFDocumentToolTablePdfLayout::toLayoutText(const QString& text)
{
    // A line break inside of a text of QTextLayout; the characters, which are no text, are visible as in the
    // other formats
    QString result = PDFDocumentToolTableWriter::toXmlText(text);
    result.replace(QStringLiteral("\r\n"), QString(QChar::LineSeparator));
    result.replace(QLatin1Char('\n'), QChar(QChar::LineSeparator));
    result.replace(QLatin1Char('\r'), QChar(QChar::LineSeparator));
    return result;
}

bool PDFDocumentToolTablePdfLayout::checkCanceled()
{
    if ((++m_steps % 64) == 0 && PDFOperationControl::isOperationCanceled(m_options.control))
    {
        m_isCanceled = true;
    }
    return m_isCanceled;
}

template<typename Function>
int PDFDocumentToolTablePdfLayout::getLineCount(Function count)
{
    if (m_lineCursor == m_lineCounts.size())
    {
        m_lineCounts.push_back(count());
    }
    return m_lineCounts[m_lineCursor++];
}

void PDFDocumentToolTablePdfLayout::addPart(Text* text, const QString& string, const QColor& circle, const Style& style, qreal width, Qt::Alignment alignment) const
{
    Text::Part part;
    part.firstLine = text->lineCount;
    part.circle = circle;
    part.layout = std::make_unique<QTextLayout>(toLayoutText(string), style.font, m_writer);

    // A text without a space (a hash, a path, a script) is divided anywhere
    QTextOption option(alignment | Qt::AlignAbsolute);
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    option.setTabStopDistance(4.0 * style.metrics->horizontalAdvance(QLatin1Char(' ')));
    part.layout->setTextOption(option);
    part.layout->beginLayout();
    while (true)
    {
        QTextLine line = part.layout->createLine();
        if (!line.isValid())
        {
            break;
        }
        line.setLineWidth(width);
        line.setPosition(QPointF(0.0, 0.0));
        ++text->lineCount;
    }
    part.layout->endLayout();
    text->parts.push_back(std::move(part));
}

PDFDocumentToolTablePdfLayout::Text PDFDocumentToolTablePdfLayout::createText(const QString& text, const Style& style, qreal width, Qt::Alignment alignment) const
{
    Text result;
    addPart(&result, text, QColor(), style, width, alignment);
    return result;
}

PDFDocumentToolTablePdfLayout::Text PDFDocumentToolTablePdfLayout::createCell(const QVariant& value, const PDFDocumentToolTableColumn& column, qreal width) const
{
    if (column.type == PDFDocumentToolTableValueType::Color)
    {
        Text result;
        for (const PDFOutputColorItem& item : PDFDocumentToolTable::getColors(value))
        {
            addPart(&result, item.getText(), item.color, m_cellStyle, item.color.isValid() ? qMax(width - unit(CIRCLE_SPACE), qreal(1.0)) : width, Qt::AlignLeft);
        }
        return result;
    }
    return createText(PDFDocumentToolTableWriter::getCellText(value, column, m_formatter, m_options.dateFormat), m_cellStyle, width, PDFDocumentToolTableWriter::isNumeric(column) ? Qt::AlignRight : Qt::AlignLeft);
}

void PDFDocumentToolTablePdfLayout::drawText(const Text& text, const Style& style, const QPointF& position, int firstLine, int count)
{
    if (!m_painter)
    {
        return;
    }

    for (const Text::Part& part : text.parts)
    {
        qreal x = position.x();
        if (part.circle.isValid() && part.firstLine >= firstLine && part.firstLine < firstLine + count)
        {
            // The circle beside the first line of its text; the gray line keeps white and yellow visible
            const qreal top = position.y() + (part.firstLine - firstLine) * style.lineHeight + (style.lineHeight - unit(CIRCLE_SIZE)) / 2.0;
            PDFPainterStateGuard guard(m_painter);
            m_painter->setPen(QPen(QColor(0x80, 0x80, 0x80), unit(0.5)));
            m_painter->setBrush(part.circle);
            m_painter->drawEllipse(QRectF(x + unit(0.25), top + unit(0.25), unit(CIRCLE_SIZE - 0.5), unit(CIRCLE_SIZE - 0.5)));
        }
        if (part.circle.isValid())
        {
            x += unit(CIRCLE_SPACE);
        }

        m_painter->setPen(style.color);
        for (int i = 0; i < part.layout->lineCount(); ++i)
        {
            const int line = part.firstLine + i - firstLine;
            if (line >= 0 && line < count)
            {
                const QTextLine textLine = part.layout->lineAt(i);
                textLine.draw(m_painter, QPointF(x, position.y() + line * style.lineHeight + style.ascent - textLine.ascent()));
            }
        }
    }
}

void PDFDocumentToolTablePdfLayout::newPage()
{
    if (m_page + 1 >= m_maximumPages)
    {
        // The rest is left out; the last page says so (run)
        m_isCut = true;
        return;
    }

    if (m_painter)
    {
        drawFooter();
        m_writer->newPage();
        if (m_options.progress)
        {
            m_options.progress->step();
        }
    }
    ++m_page;
    m_y = m_top;
    m_isCanceled = m_isCanceled || PDFOperationControl::isOperationCanceled(m_options.control);
}

void PDFDocumentToolTablePdfLayout::ensure(qreal height)
{
    if (m_y + height > m_bottom && m_y > m_top)
    {
        newPage();
    }
}

void PDFDocumentToolTablePdfLayout::drawFooter()
{
    const qreal y = m_bottom + unit(FOOTER_HEIGHT) - m_noteStyle.lineHeight;
    const Text number = createText(PDFDocumentToolTablePdfWriter::tr("Page %1 of %2").arg(m_formatter->formatInteger(m_page + 1), m_formatter->formatInteger(m_pageCount)), m_noteStyle, m_width, Qt::AlignRight);
    drawText(number, m_noteStyle, QPointF(m_left, y), 0, 1);

    const QString subject = m_options.subject.isEmpty() ? m_document.title : m_options.subject;
    const qreal width = m_width * 0.75;
    const Text name = createText(m_noteStyle.metrics->elidedText(PDFDocumentToolTableWriter::toXmlText(subject), Qt::ElideMiddle, width), m_noteStyle, m_width, Qt::AlignLeft);
    drawText(name, m_noteStyle, QPointF(m_left, y), 0, 1);
}

void PDFDocumentToolTablePdfLayout::drawTitle(const PDFDocumentToolTableSection& document)
{
    addParagraph(document.title, m_titleStyle, 3.0);
    if (!m_options.subject.isEmpty())
    {
        addParagraph(m_options.subject, m_textStyle, 2.0);
    }
    addParagraph(PDFDocumentToolTablePdfWriter::tr("Created %1").arg(m_formatter->formatDateTime(m_creationTime, m_options.dateFormat)), m_noteStyle, 6.0);
    if (m_isCutSaid)
    {
        addParagraph(PDFDocumentToolTablePdfWriter::tr("The report is too long for a PDF: it ends after %1 pages. Save it as Text, HTML or XML to have all of it.").arg(m_formatter->formatInteger(m_maximumPages)), m_textStyle, 6.0);
    }

    if (m_painter)
    {
        m_painter->fillRect(QRectF(m_left, m_y, m_width, unit(0.75)), QColor(0xC9, 0xCE, 0xD6));
    }
    m_y += unit(BLOCK_GAP);
}

void PDFDocumentToolTablePdfLayout::addParagraph(const QString& text, const Style& style, qreal gap)
{
    if (isStopped() || text.isEmpty())
    {
        return;
    }

    // A long paragraph goes on to the next page
    const Text layout = createText(text, style, m_width, Qt::AlignLeft);
    int line = 0;
    while (line < layout.lineCount && !isStopped())
    {
        ensure(style.lineHeight);
        if (isStopped())
        {
            return;
        }
        const int count = qBound(1, int((m_bottom - m_y) / style.lineHeight), layout.lineCount - line);
        drawText(layout, style, QPointF(m_left, m_y), line, count);
        m_y += count * style.lineHeight;
        line += count;
    }
    m_y += unit(gap);
}

void PDFDocumentToolTablePdfLayout::addHeading(const QString& title, int level)
{
    // A heading is never the last thing of a page: the beginning of its content is with it
    const Style& style = level == 0 ? m_headingStyle : m_subheadingStyle;
    m_y += unit(level == 0 ? 6.0 : 2.0);
    ensure(style.lineHeight + unit(54.0));
    if (isStopped())
    {
        return;
    }

    if (int(m_headings.size()) < MAXIMUM_HEADINGS)
    {
        Heading heading;
        heading.title = title;
        heading.level = level;
        heading.page = m_page;
        heading.top = m_y / m_unit;
        m_headings.push_back(std::move(heading));
    }
    addParagraph(title, style, 5.0);
}

void PDFDocumentToolTablePdfLayout::addCode(const QString& code)
{
    const Style& style = m_codeStyle;
    const qreal padding = unit(6.0);
    const qreal textWidth = m_width - 2.0 * padding;
    const qreal characterWidth = qMax(style.metrics->horizontalAdvance(QLatin1Char('0')), 1.0);
    const int columns = qMax(16, int(textWidth / characterWidth));

    // The gray area behind the lines; each part covers a little of the next one, which is drawn over it, so no seam
    // is seen between them
    auto drawBackground = [this](qreal height)
    {
        if (m_painter)
        {
            m_painter->fillRect(QRectF(m_left, m_y, m_width, height + unit(0.6)), QColor(0xF4, 0xF6, 0xF8));
        }
    };

    ensure(3.0 * style.lineHeight + padding);
    if (isStopped())
    {
        return;
    }
    drawBackground(padding);
    m_y += padding;

    const QString text = PDFDocumentToolTableWriter::toXmlText(code);
    qsizetype start = 0;
    while (start <= text.size() && !isStopped())
    {
        qsizetype end = text.indexOf(QLatin1Char('\n'), start);
        if (end < 0)
        {
            end = text.size();
        }
        qsizetype length = end - start;
        if (length > 0 && text.at(start + length - 1) == QLatin1Char('\r'))
        {
            --length;
        }

        // A line of megabytes (a minified script) is laid out by parts of whole lines of the page
        const qsizetype partLength = qsizetype(columns) * 64;
        qsizetype offset = 0;
        do
        {
            if (checkCanceled())
            {
                return;
            }

            qsizetype partSize = qMin(partLength, length - offset);
            if (offset + partSize < length && text.at(start + offset + partSize - 1).isHighSurrogate())
            {
                --partSize;
            }
            const QString part = text.mid(start + offset, partSize);
            offset += partSize;

            // The layout is needed for its lines and for the drawing only
            std::optional<Text> layout;
            const int lineCount = getLineCount([&]()
            {
                layout = createText(part, style, textWidth, Qt::AlignLeft);
                return qMax(1, layout->lineCount);
            });
            if (m_painter && !layout)
            {
                layout = createText(part, style, textWidth, Qt::AlignLeft);
            }

            int line = 0;
            while (line < lineCount)
            {
                ensure(style.lineHeight);
                if (isStopped())
                {
                    return;
                }
                const int count = qBound(1, int((m_bottom - m_y) / style.lineHeight), lineCount - line);
                drawBackground(count * style.lineHeight);
                if (layout)
                {
                    drawText(*layout, style, QPointF(m_left + padding, m_y), line, count);
                }
                m_y += count * style.lineHeight;
                line += count;
            }
        }
        while (offset < length);
        start = end + 1;
    }

    drawBackground(padding);
    m_y += padding + unit(BLOCK_GAP);
}

std::vector<qreal> PDFDocumentToolTablePdfLayout::getColumnWidths(const PDFDocumentToolTable& table) const
{
    const size_t count = table.columns.size();

    // A little more than the text is wide: the lines are laid out by rounded widths, and a value of exactly the width
    // of its column would be divided
    const qreal padding = 2.0 * getCellPadding(count) + unit(0.5);
    std::vector<qreal> natural(count, 0.0);
    std::vector<qreal> minimal(count, 0.0);

    // The longest word is the smallest width of a column, but a long one is divided
    auto getWordWidth = [](const QString& text, const Style& style, qreal limit)
    {
        qreal width = 0.0;
        for (const QString& word : text.left(400).split(QLatin1Char(' '), Qt::SkipEmptyParts))
        {
            width = qMax(width, style.metrics->horizontalAdvance(word.left(60)));
        }
        return qMin(width, limit);
    };

    // The rows measured are spread over the table
    const size_t rowStep = qMax<size_t>(1, table.rows.size() / size_t(MEASURED_ROWS));
    for (size_t column = 0; column < count; ++column)
    {
        const PDFDocumentToolTableColumn& definition = table.columns[column];
        const QString title = toLayoutText(definition.title);
        natural[column] = m_headStyle.metrics->horizontalAdvance(title) + padding;
        minimal[column] = getWordWidth(title, m_headStyle, unit(90.0)) + padding;
        for (size_t row = 0; row < table.rows.size(); row += rowStep)
        {
            if (column >= table.rows[row].size())
            {
                continue;
            }

            const QVariant& value = table.rows[row][column];
            QStringList texts;
            qreal circle = 0.0;
            if (definition.type == PDFDocumentToolTableValueType::Color)
            {
                circle = unit(CIRCLE_SPACE);
                for (const PDFOutputColorItem& item : PDFDocumentToolTable::getColors(value))
                {
                    texts << item.getText();
                }
            }
            else
            {
                texts << PDFDocumentToolTableWriter::getCellText(value, definition, m_formatter, m_options.dateFormat);
            }
            for (const QString& text : texts)
            {
                natural[column] = qMax(natural[column], m_cellStyle.metrics->horizontalAdvance(text.left(400)) + circle + padding);

                // A number is never divided
                const bool isNumber = PDFDocumentToolTableWriter::isNumeric(definition);
                minimal[column] = qMax(minimal[column], getWordWidth(text, m_cellStyle, unit(isNumber ? 120.0 : 58.0)) + circle + padding);
            }
        }
    }

    const qreal naturalWidth = std::accumulate(natural.cbegin(), natural.cend(), qreal(0.0));
    const qreal minimalWidth = std::accumulate(minimal.cbegin(), minimal.cend(), qreal(0.0));
    std::vector<qreal> widths = natural;
    if (naturalWidth <= m_width)
    {
        // The rest belongs to the last column of a text, so the numbers stay beside each other
        size_t rest = count > 0 ? count - 1 : 0;
        for (size_t column = count; column > 0; --column)
        {
            if (!PDFDocumentToolTableWriter::isNumeric(table.columns[column - 1]))
            {
                rest = column - 1;
                break;
            }
        }
        if (rest < count)
        {
            widths[rest] += m_width - naturalWidth;
        }
    }
    else if (minimalWidth >= m_width)
    {
        for (size_t column = 0; column < count; ++column)
        {
            widths[column] = minimal[column] * m_width / minimalWidth;
        }
    }
    else
    {
        // Each column has its smallest width, the rest is divided by what the columns still want
        const qreal share = (m_width - minimalWidth) / qMax(naturalWidth - minimalWidth, 1.0);
        for (size_t column = 0; column < count; ++column)
        {
            widths[column] = minimal[column] + (natural[column] - minimal[column]) * share;
        }
    }
    return widths;
}

void PDFDocumentToolTablePdfLayout::addTable(const PDFDocumentToolTable& table, const QString& sectionTitle)
{
    if (table.columns.empty() || isStopped())
    {
        return;
    }

    if (m_tableCursor == m_columnWidths.size())
    {
        m_columnWidths.push_back(getColumnWidths(table));
    }
    const std::vector<qreal> widths = m_columnWidths[m_tableCursor++];
    const size_t columnCount = table.columns.size();
    const qreal padding = getCellPadding(columnCount);
    const qreal rowPadding = unit(ROW_PADDING);
    const qreal cellLine = m_cellStyle.lineHeight;
    auto getTextWidth = [&widths, padding](size_t column) { return qMax(widths[column] - 2.0 * padding, qreal(1.0)); };

    // The head
    std::vector<Text> head;
    int headLines = 1;
    for (size_t column = 0; column < columnCount; ++column)
    {
        head.push_back(createText(table.columns[column].title, m_headStyle, getTextWidth(column), PDFDocumentToolTableWriter::isNumeric(table.columns[column]) ? Qt::AlignRight : Qt::AlignLeft));
        headLines = qMax(headLines, head.back().lineCount);
    }
    const qreal headHeight = headLines * m_headStyle.lineHeight + 2.0 * rowPadding;

    // The title of the table, when it says more than the heading of the section
    const bool isTitled = !table.title.isEmpty() && table.title != sectionTitle;
    ensure((isTitled ? m_subheadingStyle.lineHeight + unit(3.0) : 0.0) + headHeight + 2.0 * cellLine + 2.0 * rowPadding);
    if (isTitled)
    {
        addParagraph(table.title, m_subheadingStyle, 3.0);
    }

    qreal partTop = m_y;
    auto closePart = [&]()
    {
        if (m_painter)
        {
            PDFPainterStateGuard guard(m_painter);
            m_painter->setPen(QPen(QColor(0xC9, 0xCE, 0xD6), unit(0.5)));
            m_painter->setBrush(Qt::NoBrush);
            m_painter->drawRect(QRectF(m_left, partTop, m_width, m_y - partTop));
        }
    };
    auto drawHead = [&]()
    {
        partTop = m_y;
        if (m_painter)
        {
            m_painter->fillRect(QRectF(m_left, m_y, m_width, headHeight), QColor(0xEE, 0xF1, 0xF4));
        }
        qreal x = m_left;
        for (size_t column = 0; column < columnCount; ++column)
        {
            drawText(head[column], m_headStyle, QPointF(x + padding, m_y + rowPadding), 0, head[column].lineCount);
            x += widths[column];
        }
        m_y += headHeight;
    };
    auto beginNextPart = [&]()
    {
        closePart();
        newPage();
        if (!isStopped())
        {
            drawHead();
        }
    };

    if (isStopped())
    {
        return;
    }
    drawHead();
    for (const std::vector<QVariant>& row : table.rows)
    {
        if (checkCanceled())
        {
            return;
        }

        std::vector<Text> cells;
        auto createCells = [&]()
        {
            for (size_t column = 0; column < columnCount; ++column)
            {
                cells.push_back(createCell(column < row.size() ? row[column] : QVariant(), table.columns[column], getTextWidth(column)));
            }
        };
        const int lineCount = getLineCount([&]()
        {
            createCells();
            int lines = 1;
            for (const Text& cell : cells)
            {
                lines = qMax(lines, cell.lineCount);
            }
            return lines;
        });
        if (m_painter && cells.empty())
        {
            createCells();
        }

        // A row stays whole; only a row higher than a page (a value of thousands of characters) goes on to the next one
        const qreal height = lineCount * cellLine + 2.0 * rowPadding;
        const qreal pageRoom = m_bottom - m_top - headHeight;
        if (m_y + height > m_bottom && (height <= pageRoom || m_y + 4.0 * cellLine + 2.0 * rowPadding > m_bottom))
        {
            beginNextPart();
            if (isStopped())
            {
                return;
            }
        }

        int line = 0;
        while (line < lineCount)
        {
            const int count = qBound(1, int((m_bottom - m_y - 2.0 * rowPadding) / cellLine + 1e-6), lineCount - line);
            const qreal partHeight = count * cellLine + 2.0 * rowPadding;
            if (m_painter)
            {
                m_painter->fillRect(QRectF(m_left, m_y, m_width, unit(0.4)), QColor(0xDD, 0xE1, 0xE6));
            }
            qreal x = m_left;
            for (size_t column = 0; column < cells.size(); ++column)
            {
                drawText(cells[column], m_cellStyle, QPointF(x + padding, m_y + rowPadding), line, count);
                x += widths[column];
            }
            m_y += partHeight;
            line += count;
            if (line < lineCount)
            {
                beginNextPart();
                if (isStopped())
                {
                    return;
                }
            }
        }
    }
    closePart();
    m_y += unit(BLOCK_GAP);
}

void PDFDocumentToolTablePdfLayout::addSection(const PDFDocumentToolTableSection& section, int depth)
{
    for (const PDFDocumentToolTableItem& item : section.items)
    {
        if (isStopped())
        {
            return;
        }

        switch (item.kind)
        {
            case PDFDocumentToolTableItem::Kind::Paragraph:
                addParagraph(item.text, m_textStyle, BLOCK_GAP);
                break;

            case PDFDocumentToolTableItem::Kind::Code:
                addCode(item.text);
                break;

            case PDFDocumentToolTableItem::Kind::Table:
                addTable(item.table, section.title);
                break;

            case PDFDocumentToolTableItem::Kind::Section:
                if (item.sectionIndex >= 0 && size_t(item.sectionIndex) < section.sections.size() && depth < PDFDocumentToolTableWriter::MAXIMUM_SECTION_DEPTH)
                {
                    const PDFDocumentToolTableSection& nested = section.sections[size_t(item.sectionIndex)];
                    addHeading(nested.title, depth);
                    addSection(nested, depth + 1);
                }
                break;
        }
    }
}

void PDFDocumentToolTablePdfLayout::run()
{
    m_y = m_top;
    m_page = 0;
    m_isCut = false;
    m_lineCursor = 0;
    m_tableCursor = 0;
    m_headings.clear();

    drawTitle(m_document);
    addSection(m_document, 0);

    if (m_isCut && !m_isCanceled)
    {
        // One more page: what is missing is said where the report ends, too
        if (m_painter)
        {
            drawFooter();
            m_writer->newPage();
        }
        ++m_page;
        m_y = m_top;
        m_isCut = false;
        addParagraph(PDFDocumentToolTablePdfWriter::tr("The report is longer, but this PDF ends here. Save the report as Text, HTML or XML to have all of it."), m_textStyle, 0.0);
        m_isCut = true;
    }
    if (m_painter)
    {
        drawFooter();
    }
}

bool PDFDocumentToolTablePdfLayout::measure()
{
    m_painter = nullptr;
    run();
    if (m_isCut && !m_isCanceled)
    {
        // The first page says that the report is cut: its pages are broken again (the counted lines are kept)
        m_isCutSaid = true;
        run();
    }
    m_pageCount = m_page + 1;
    return !m_isCanceled;
}

bool PDFDocumentToolTablePdfLayout::draw(QPainter* painter)
{
    m_painter = painter;
    run();
    m_painter = nullptr;
    return !m_isCanceled;
}

/// The parts of the writer
class PDFDocumentToolTablePdfWriterHelper
{
public:
    PDFDocumentToolTablePdfWriterHelper() = delete;

    using Layout = PDFDocumentToolTablePdfLayout;

    /// The outline of the headings: a heading belongs to the last one of a lower level
    static QSharedPointer<PDFOutlineItem> createOutline(const std::vector<Layout::Heading>& headings, const PDFDocument& document, qreal pageHeight)
    {
        QSharedPointer<PDFOutlineItem> root(new PDFOutlineItem());
        std::vector<QSharedPointer<PDFOutlineItem>> path = { root };
        const PDFCatalog* catalog = document.getCatalog();
        for (const Layout::Heading& heading : headings)
        {
            if (heading.page < 0 || size_t(heading.page) >= catalog->getPageCount())
            {
                continue;
            }

            QSharedPointer<PDFOutlineItem> item(new PDFOutlineItem());
            item->setTitle(heading.title);

            // The place a little above the heading; the zoom of the reader stays (Table 149: null, 0)
            const PDFDestination destination = PDFDestination::createXYZ(catalog->getPage(size_t(heading.page))->getPageReference(), 0.0, pageHeight - heading.top + 6.0, 0.0);
            item->setAction(PDFActionPtr(new PDFActionGoTo(destination, PDFDestination())));
            path.resize(size_t(qBound(1, heading.level + 1, int(path.size()))));
            path.back()->addChild(item);
            path.push_back(item);
        }
        return root;
    }
};

PDFDocumentToolTableWriter::Result PDFDocumentToolTablePdfWriter::write(const PDFDocumentToolTableSection& document, const PDFDocumentToolTableWriter::Options& options, int maximumPages)
{
    using Helper = PDFDocumentToolTablePdfWriterHelper;

    PDFDocumentToolTableWriter::Result result;
    if (!qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
    {
        // The fonts belong to the application with a user interface
        result.errorMessage = tr("A PDF cannot be written here: the fonts are not available.");
        return result;
    }

    const QDateTime creationTime = options.creationTime.isValid() ? options.creationTime : QDateTime::currentDateTime();
    const QString canceledMessage = tr("The PDF was canceled.");
    const QSizeF pageSize = QPageSize(options.pageSize).size(QPageSize::Point);

    // 1. The pages with their texts and fonts
    QByteArray pages;
    std::vector<PDFDocumentToolTablePdfLayout::Heading> headings;
    {
        QBuffer buffer(&pages);
        buffer.open(QBuffer::WriteOnly);
        QPdfWriter writer(&buffer);
        writer.setPdfVersion(QPdfWriter::PdfVersion_1_6);
        writer.setResolution(1200);
        writer.setPageSize(QPageSize(options.pageSize));
        writer.setPageMargins(QMarginsF());

        PDFDocumentToolTablePdfLayout layout(&writer, document, options, creationTime, qMax(1, maximumPages));
        if (!layout.measure())
        {
            result.errorMessage = canceledMessage;
            return result;
        }

        if (options.progress)
        {
            options.progress->start(size_t(layout.getPageCount()), ProgressStartupInfo());
        }
        QPainter painter;
        if (!painter.begin(&writer))
        {
            result.errorMessage = tr("The PDF cannot be written.");
            return result;
        }
        painter.setRenderHint(QPainter::Antialiasing);
        const bool isDrawn = layout.draw(&painter);
        painter.end();
        if (options.progress)
        {
            options.progress->finish();
        }
        if (!isDrawn)
        {
            result.errorMessage = canceledMessage;
            return result;
        }
        headings = layout.getHeadings();
    }

    // 2. The outline, the title and the dates
    PDFDocumentReader reader(nullptr, nullptr, false, false);
    const PDFDocument drawnDocument = reader.readFromBuffer(pages);
    if (reader.getReadingResult() != PDFDocumentReader::Result::OK)
    {
        result.errorMessage = tr("The PDF cannot be written.");
        return result;
    }
    pages.clear();

    PDFDocumentBuilder builder(&drawnDocument);
    const QString title = options.subject.isEmpty() ? document.title : tr("%1 – %2").arg(document.title, options.subject);
    builder.setDocumentTitle(PDFDocumentToolTableWriter::toXmlText(title));
    builder.setDocumentCreationDate(creationTime);
    if (!headings.empty())
    {
        const QSharedPointer<PDFOutlineItem> outline = Helper::createOutline(headings, drawnDocument, pageSize.height());
        builder.setOutline(outline.data());

        // The bookmarks are open with the document (Table 29)
        PDFObjectFactory catalog;
        catalog.beginDictionary();
        catalog.beginDictionaryItem("PageMode");
        catalog << WrapName("UseOutlines");
        catalog.endDictionaryItem();
        catalog.endDictionary();
        builder.mergeTo(builder.getCatalogReference(), catalog.takeObject());
    }
    const PDFDocument finalDocument = builder.build();
    if (PDFOperationControl::isOperationCanceled(options.control))
    {
        result.errorMessage = canceledMessage;
        return result;
    }

    QBuffer buffer(&result.data);
    buffer.open(QBuffer::WriteOnly);
    PDFDocumentWriter writer(nullptr);
    const PDFOperationResult writeResult = writer.write(&buffer, &finalDocument);
    buffer.close();
    if (!writeResult)
    {
        result.data.clear();
        result.errorMessage = writeResult.getErrorMessage();
    }
    return result;
}

}   // namespace pdf
