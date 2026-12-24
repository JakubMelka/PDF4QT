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

// The PDF of a report (PDFDocumentToolTablePdfWriter, owner 2026-12-24): every document is opened again by the
// parser of the library - its pages, its text with the places of the characters, its fonts, its outline, the drawn
// circles - and the tool Document Report with the format pdf. The expected values come from the model of the test
// and from the brief (the head of a table on each page, whole rows, nothing cut off), never from a run.

#include "pdfaction.h"
#include "pdfcms.h"
#include "pdfconstants.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentreport.h"
#include "pdfdocumenttool_report.h"
#include "pdfdocumenttooltablepdfwriter.h"
#include "pdfdocumenttooltablewriter.h"
#include "pdffont.h"
#include "pdfoperationcontrol.h"
#include "pdfoptionalcontent.h"
#include "pdfoutline.h"
#include "pdfprogress.h"
#include "pdfrenderer.h"
#include "pdftextlayoutgenerator.h"

#include <QFontDatabase>
#include <QPainter>
#include <QRawFont>
#include <QTimeZone>
#include <QtTest>

#include <atomic>

using namespace pdf;

/// The characters of a page with their places in points of the page
class TablePdfWriterTestRecorder : public PDFTextLayoutGenerator
{
public:
    using PDFTextLayoutGenerator::PDFTextLayoutGenerator;

    struct Glyph
    {
        QChar character;
        QPointF position;
    };

    std::vector<Glyph> glyphs;

protected:
    virtual void performOutputCharacter(const PDFTextCharacterInfo& info) override { glyphs.push_back({ info.character, info.matrix.map(QPointF(0, 0)) }); }
};

class TablePdfWriterTestHelper
{
public:
    TablePdfWriterTestHelper() = delete;

    static PDFDocument read(const QByteArray& data)
    {
        PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, false, false);
        PDFDocument document = reader.readFromBuffer(data);
        return reader.getReadingResult() == PDFDocumentReader::Result::OK ? document : PDFDocument();
    }

    static PDFDocumentToolTableWriter::Options createOptions()
    {
        PDFDocumentToolTableWriter::Options options;
        options.subject = QStringLiteral("Project_Report.pdf");
        options.creationTime = QDateTime(QDate(2026, 12, 24), QTime(17, 30), QTimeZone::UTC);
        return options;
    }

    /// The glyphs of a page in the order of its content; the renderer errors in \p errors
    static std::vector<TablePdfWriterTestRecorder::Glyph> getGlyphs(const PDFDocument& document, size_t pageIndex, int* errors = nullptr)
    {
        PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
        PDFICCProfileCache iccProfileCache;
        PDFCMSGeneric cms;
        PDFOptionalContentActivity activity(&document, OCUsage::Export, nullptr);
        const PDFModifiedDocument modifiedDocument(const_cast<PDFDocument*>(&document), &activity);
        fontCache.setDocument(modifiedDocument);
        iccProfileCache.setDocument(modifiedDocument);
        TablePdfWriterTestRecorder recorder(PDFRenderer::IgnoreOptionalContent, document.getCatalog()->getPage(pageIndex), &document, &fontCache, &iccProfileCache, &cms, &activity, QTransform(), PDFMeshQualitySettings());
        const QList<PDFRenderError> renderErrors = recorder.processContents();
        if (errors)
        {
            *errors = int(renderErrors.size());
        }
        return recorder.glyphs;
    }

    /// The text of a page without white spaces, in the order of its content
    static QString getText(const PDFDocument& document, size_t pageIndex, int* errors = nullptr)
    {
        QString text;
        for (const TablePdfWriterTestRecorder::Glyph& glyph : getGlyphs(document, pageIndex, errors))
        {
            if (!glyph.character.isSpace() && !glyph.character.isNull())
            {
                text += glyph.character;
            }
        }
        return text;
    }

    static QStringList getTexts(const PDFDocument& document)
    {
        QStringList texts;
        for (size_t i = 0; i < document.getCatalog()->getPageCount(); ++i)
        {
            texts << getText(document, i);
        }
        return texts;
    }

    static QImage render(const PDFDocument& document, size_t pageIndex, PDFReal scale)
    {
        PDFCMSGeneric cms;
        PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
        PDFICCProfileCache iccProfileCache;
        PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
        const PDFModifiedDocument modifiedDocument(const_cast<PDFDocument*>(&document), &activity);
        fontCache.setDocument(modifiedDocument);
        iccProfileCache.setDocument(modifiedDocument);
        PDFRenderer renderer(&document, &fontCache, &iccProfileCache, &cms, &activity, PDFRenderer::getDefaultFeatures(), PDFMeshQualitySettings());
        const QSizeF size = document.getCatalog()->getPage(pageIndex)->getRotatedMediaBox().size() * scale;
        QImage image(QSize(qRound(size.width()), qRound(size.height())), QImage::Format_RGB32);
        image.fill(Qt::white);
        QPainter painter(&image);
        renderer.render(&painter, QRectF(QPointF(0, 0), QSizeF(image.size())), pageIndex);
        painter.end();

        // The pictures for a look by an eye
        const QString folder = qEnvironmentVariable("PDF4QT_APP_SCREENSHOTS");
        if (!folder.isEmpty())
        {
            image.save(QStringLiteral("%1/report-pdf-%2-%3.png").arg(folder, QString::fromLatin1(QTest::currentTestFunction())).arg(pageIndex + 1));
        }
        return image;
    }

    /// Pixels of the image near the color
    static int count(const QImage& image, const QColor& color)
    {
        int result = 0;
        for (int y = 0; y < image.height(); ++y)
        {
            for (int x = 0; x < image.width(); ++x)
            {
                const QColor pixel = image.pixelColor(x, y);
                result += qAbs(pixel.red() - color.red()) < 6 && qAbs(pixel.green() - color.green()) < 6 && qAbs(pixel.blue() - color.blue()) < 6 ? 1 : 0;
            }
        }
        return result;
    }

    static int countInText(const QString& text, const QString& part) { return int(text.count(part)); }

    /// Has some font all characters of the text?
    static bool hasFont(const QString& text)
    {
        for (const QString& family : QFontDatabase::families())
        {
            const QRawFont font = QRawFont::fromFont(QFont(family));
            if (font.isValid() && std::all_of(text.cbegin(), text.cend(), [&font](QChar character) { return font.supportsCharacter(character); }))
            {
                return true;
            }
        }
        return false;
    }

    /// The text for a message of the test: a log of the test is no Unicode everywhere
    static QByteArray escape(const QString& text)
    {
        QByteArray result;
        for (const QChar character : text)
        {
            result += character.unicode() > 31 && character.unicode() < 127 ? QByteArray(1, char(character.unicode())) : "\\u" + QByteArray::number(character.unicode(), 16);
        }
        return result;
    }
};

/// Counts the steps of the progress
class TablePdfWriterTestProgress : public PDFProgressSink
{
public:
    virtual void start(size_t stepCount, ProgressStartupInfo startupInfo) override
    {
        Q_UNUSED(startupInfo);
        started = stepCount;
    }
    virtual void step() override { ++steps; }
    virtual void finish() override { ++finished; }

    size_t started = 0;
    size_t steps = 0;
    int finished = 0;
};

/// Stops after a number of questions
class TablePdfWriterTestControl : public PDFOperationControl
{
public:
    explicit TablePdfWriterTestControl(int allowedChecks) : m_allowedChecks(allowedChecks) { }

    virtual bool isOperationCanceled() const override { return ++m_checks > m_allowedChecks; }

private:
    int m_allowedChecks;
    mutable std::atomic<int> m_checks = 0;
};

class TablePdfWriterTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void documentAndOutline();
    void pageSize();
    void tableOverPages();
    void longWordsAreWrapped();
    void rowHigherThanPage();
    void manyColumnsAndNoRows();
    void codeKeepsItsLines();
    void colorCircles();
    void scripts();
    void tooLongReport();
    void cancellationAndProgress();
    void reportTool();
};

void TablePdfWriterTest::initTestCase()
{
    // The offscreen platform may have no fonts: the bundled ones of Pdf4QtLibFluent. From the memory, as the
    // application has them (its fonts are resources)
    const QDir fonts(QStringLiteral(PDF4QT_TEST_FONT_DIRECTORY));
    for (const QString& fileName : fonts.entryList({ QStringLiteral("*.ttf") }, QDir::Files))
    {
        QFile file(fonts.absoluteFilePath(fileName));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(QFontDatabase::addApplicationFontFromData(file.readAll()) >= 0);
    }
    QGuiApplication::setFont(QFont(QStringLiteral("Inter")));
}

void TablePdfWriterTest::documentAndOutline()
{
    using H = TablePdfWriterTestHelper;

    // Two sections, one with a nested section; the second one begins on another page
    PDFDocumentToolTableSection document;
    document.title = QStringLiteral("Document Report");
    PDFDocumentToolTableSection* first = document.addSection(QStringLiteral("first"), QStringLiteral("Basic information"));
    first->addParagraph(QStringLiteral("One paragraph"));
    first->addSection(QStringLiteral("nested"), QStringLiteral("Nested part"))->addParagraph(QStringLiteral("Second paragraph"));
    constexpr int lineCount = 40;
    for (int i = 0; i < lineCount; ++i)
    {
        first->addParagraph(QStringLiteral("Line %1.").arg(i));
    }
    document.addSection(QStringLiteral("second"), QStringLiteral("Page boxes"))->addParagraph(QStringLiteral("Last paragraph"));

    PDFDocumentToolTableWriter::Options options = H::createOptions();
    options.dateFormat = PDFDocumentToolDateFormat::Iso;
    const PDFDocumentToolTableWriter::Result result = PDFDocumentToolTableWriter::write(document, PDFDocumentToolTableFormat::Pdf, options);
    QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));
    QVERIFY(result.data.startsWith("%PDF-"));

    const PDFDocument pdf = H::read(result.data);
    QCOMPARE(pdf.getCatalog()->getPageCount(), size_t(2));

    // The header of the first page: the title, the name of the document, the date
    int errors = 0;
    const QString firstPage = H::getText(pdf, 0, &errors);
    QCOMPARE(errors, 0);
    QVERIFY2(firstPage.startsWith(QStringLiteral("DocumentReportProject_Report.pdfCreated2026-12-24T17:30:00")), H::escape(firstPage.left(100)).constData());
    const QString secondPage = H::getText(pdf, 1, &errors);
    QCOMPARE(errors, 0);
    QVERIFY(firstPage.contains(QStringLiteral("Page1of2")));
    QVERIFY(secondPage.contains(QStringLiteral("Page2of2")));
    QVERIFY(secondPage.contains(QStringLiteral("Project_Report.pdf")));

    // Every paragraph is there once
    const QString all = firstPage + secondPage;
    for (int i = 0; i < lineCount; ++i)
    {
        QCOMPARE(H::countInText(all, QStringLiteral("Line%1.").arg(i)), 1);
    }

    // Info (14.3.3): the title says what the document is; the outline (12.3.3) has the sections and the nested one
    QCOMPARE(pdf.getInfo()->title, QStringLiteral("Document Report – Project_Report.pdf"));
    QCOMPARE(pdf.getInfo()->creationDate.toUTC(), options.creationTime);
    const QSharedPointer<PDFOutlineItem> outline = pdf.getCatalog()->getOutlineRootPtr();
    QVERIFY(outline);
    QCOMPARE(outline->getChildCount(), size_t(2));
    QCOMPARE(outline->getChild(0)->getTitle(), QStringLiteral("Basic information"));
    QCOMPARE(outline->getChild(0)->getChildCount(), size_t(1));
    QCOMPARE(outline->getChild(0)->getChild(0)->getTitle(), QStringLiteral("Nested part"));
    QCOMPARE(outline->getChild(1)->getTitle(), QStringLiteral("Page boxes"));

    // The bookmark of the second section leads to its page, a little above its heading
    const PDFActionGoTo* action = dynamic_cast<const PDFActionGoTo*>(outline->getChild(1)->getAction());
    QVERIFY(action);
    QCOMPARE(action->getDestination().getPageReference(), pdf.getCatalog()->getPage(1)->getPageReference());
    PDFReal headingBase = 0.0;
    const std::vector<TablePdfWriterTestRecorder::Glyph> glyphs = H::getGlyphs(pdf, 1);
    for (size_t i = 0; i + 4 < glyphs.size(); ++i)
    {
        if (glyphs[i].character == QLatin1Char('P') && glyphs[i + 1].character == QLatin1Char('a') && glyphs[i + 2].character == QLatin1Char('g') && glyphs[i + 4].character != QLatin1Char('2'))
        {
            headingBase = glyphs[i].position.y();
            break;
        }
    }
    const PDFReal top = action->getDestination().getTop();
    QVERIFY2(top > headingBase && top < headingBase + 40.0, qPrintable(QStringLiteral("%1 %2").arg(top).arg(headingBase)));

    // Every font is embedded (9.9)
    const std::vector<PDFDocumentReportFont> fonts = PDFDocumentReport::getFonts(&pdf, { 0, 1 }, false, nullptr);
    QVERIFY(!fonts.empty());
    for (const PDFDocumentReportFont& font : fonts)
    {
        QVERIFY2(font.isEmbedded && font.hasToUnicode, qPrintable(font.name));
    }
}

void TablePdfWriterTest::pageSize()
{
    // A4 210 x 297 mm, Letter 8.5 x 11 in
    using H = TablePdfWriterTestHelper;
    PDFDocumentToolTableSection document;
    document.title = QStringLiteral("Report");
    for (const auto& [size, points] : { std::pair(QPageSize::A4, QSizeF(595.0, 842.0)), std::pair(QPageSize::Letter, QSizeF(612.0, 792.0)) })
    {
        PDFDocumentToolTableWriter::Options options = H::createOptions();
        options.pageSize = size;
        const PDFDocument pdf = H::read(PDFDocumentToolTableWriter::write(document, PDFDocumentToolTableFormat::Pdf, options).data);
        QCOMPARE(pdf.getCatalog()->getPageCount(), size_t(1));
        const QSizeF box = pdf.getCatalog()->getPage(0)->getMediaBox().size();
        QVERIFY2(qAbs(box.width() - points.width()) < 1.0 && qAbs(box.height() - points.height()) < 1.0, qPrintable(QStringLiteral("%1 x %2").arg(box.width()).arg(box.height())));
    }
}

void TablePdfWriterTest::tableOverPages()
{
    using H = TablePdfWriterTestHelper;

    // 300 rows; each third row has a text of several lines (4 to 11, so the pages end at different places). The head is
    // on each page with rows, a row is whole on one page: its beginning, its end and its number
    PDFDocumentToolTable table;
    table.title = QStringLiteral("Elements");
    table.addColumn(QStringLiteral("number"), QStringLiteral("Headnumber"), PDFDocumentToolTableValueType::Integer);
    table.addColumn(QStringLiteral("text"), QStringLiteral("Headtext"), PDFDocumentToolTableValueType::DocumentText);
    constexpr int rowCount = 300;
    for (int i = 0; i < rowCount; ++i)
    {
        const QString filler = i % 3 == 0 ? QStringLiteral(" some words of a longer text").repeated(20 + i % 41) : QString();
        table.addRow({ qint64(100000 + i), QStringLiteral("begin%1%2 end%1.").arg(i, 3, 10, QLatin1Char('0')).arg(filler) });
    }
    PDFDocumentToolTableSection document;
    document.title = QStringLiteral("Report");
    document.addSection(QStringLiteral("tree"), QStringLiteral("Structure tree"))->addTable(std::move(table));

    const PDFDocumentToolTableWriter::Result result = PDFDocumentToolTableWriter::write(document, PDFDocumentToolTableFormat::Pdf, H::createOptions());
    QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));
    const PDFDocument pdf = H::read(result.data);
    const QStringList texts = H::getTexts(pdf);
    QVERIFY2(texts.size() > 5, qPrintable(QString::number(texts.size())));

    int found = 0;
    for (int page = 0; page < texts.size(); ++page)
    {
        const QString& text = texts[page];
        QCOMPARE(H::countInText(text, QStringLiteral("Headnumber")), 1);
        QCOMPARE(H::countInText(text, QStringLiteral("Headtext")), 1);
        QVERIFY(text.contains(QStringLiteral("Page%1of%2").arg(page + 1).arg(texts.size())));
        for (int i = 0; i < rowCount; ++i)
        {
            const QString key = QStringLiteral("%1").arg(i, 3, 10, QLatin1Char('0'));
            const bool hasBegin = text.contains(QStringLiteral("begin") + key);
            QCOMPARE(text.contains(QStringLiteral("end") + key), hasBegin);
            QCOMPARE(text.contains(QString::number(100000 + i)), hasBegin);
            found += hasBegin ? 1 : 0;
        }
    }
    QCOMPARE(found, rowCount);
    if (!qEnvironmentVariable("PDF4QT_APP_SCREENSHOTS").isEmpty())
    {
        H::render(pdf, 0, 1.5);
        H::render(pdf, 1, 1.5);
    }
}

void TablePdfWriterTest::longWordsAreWrapped()
{
    using H = TablePdfWriterTestHelper;

    // A hash of 128 digits, a path and a paragraph of 5000 characters without a space: every character is on the
    // page and inside of its margins (nothing cut off, nothing elided)
    QString hash;
    for (int i = 0; i < 128; ++i)
    {
        hash += QString::number(i % 16, 16).toUpper();
    }
    const QString path = QStringLiteral("C:\\") + QStringLiteral("A_very_long_folder_name\\").repeated(20) + QStringLiteral("file.pdf");
    const QString word = QStringLiteral("abcdefghij").repeated(500);

    PDFDocumentToolTable table;
    table.addColumn(QStringLiteral("algorithm"), QStringLiteral("Algorithm"), PDFDocumentToolTableValueType::Text);
    table.addColumn(QStringLiteral("hash"), QStringLiteral("Hash"), PDFDocumentToolTableValueType::Text);
    table.addColumn(QStringLiteral("path"), QStringLiteral("Path"), PDFDocumentToolTableValueType::DocumentText);
    table.addRow({ QStringLiteral("SHA512"), hash, path });
    PDFDocumentToolTableSection document;
    document.title = QStringLiteral("Report");
    document.addTable(std::move(table));
    document.addParagraph(word);

    const PDFDocument pdf = H::read(PDFDocumentToolTableWriter::write(document, PDFDocumentToolTableFormat::Pdf, H::createOptions()).data);
    const QString text = H::getTexts(pdf).join(QString());
    QVERIFY(text.contains(hash));
    QVERIFY(text.contains(path));
    QVERIFY(text.contains(word));
    for (size_t page = 0; page < pdf.getCatalog()->getPageCount(); ++page)
    {
        const QRectF box = pdf.getCatalog()->getPage(page)->getMediaBox();
        for (const TablePdfWriterTestRecorder::Glyph& glyph : H::getGlyphs(pdf, page))
        {
            // The origin of a glyph is its left end: the last one needs the room of its own width
            QVERIFY2(glyph.position.x() > 40.0 && glyph.position.x() < box.width() - 44.0, qPrintable(QStringLiteral("%1 at %2").arg(glyph.character).arg(glyph.position.x())));
            QVERIFY(glyph.position.y() > 30.0 && glyph.position.y() < box.height() - 30.0);
        }
    }
}

void TablePdfWriterTest::rowHigherThanPage()
{
    using H = TablePdfWriterTestHelper;

    // Nine columns, one value of 4096 characters (the longest one of a report): the row goes on to the next page
    // with the head, no character is lost, the row behind it is there
    QString value;
    for (int i = 0; i < 1024; ++i)
    {
        value += QStringLiteral("%1").arg(i, 4, 10, QLatin1Char('0'));
    }
    PDFDocumentToolTable table;
    std::vector<QVariant> row;
    for (int column = 0; column < 9; ++column)
    {
        table.addColumn(QStringLiteral("c%1").arg(column), QStringLiteral("Column%1").arg(QLatin1Char(char('A' + column))), PDFDocumentToolTableValueType::DocumentText);
        row.push_back(column == 4 ? value : QStringLiteral("some words of the column"));
    }
    table.addRow(row);
    table.addRow({ QStringLiteral("behind") });
    PDFDocumentToolTableSection document;
    document.title = QStringLiteral("Report");
    document.addTable(std::move(table));

    const PDFDocument pdf = H::read(PDFDocumentToolTableWriter::write(document, PDFDocumentToolTableFormat::Pdf, H::createOptions()).data);
    const QStringList texts = H::getTexts(pdf);
    QVERIFY(texts.size() >= 2);
    QString digits;
    for (const QString& text : texts)
    {
        QCOMPARE(H::countInText(text, QStringLiteral("ColumnE")), 1);

        // Without the header and the page number: the digits of the value only
        QString body = text.mid(text.indexOf(QStringLiteral("ColumnI")) + 7);
        body.truncate(body.lastIndexOf(QStringLiteral("Page")));
        for (const QChar character : body)
        {
            digits += character.isDigit() ? QString(character) : QString();
        }
    }
    QCOMPARE(digits, value);
    QVERIFY(texts.back().contains(QStringLiteral("behind")));
}

void TablePdfWriterTest::manyColumnsAndNoRows()
{
    using H = TablePdfWriterTestHelper;

    // Fifty equal columns share the width of the page (A4 without two margins of 42 points): each of the wide letters is
    // whole inside of its own column, none is drawn over its neighbor
    constexpr int columnCount = 50;
    PDFDocumentToolTable table;
    std::vector<QVariant> row;
    for (int column = 0; column < columnCount; ++column)
    {
        table.addColumn(QStringLiteral("c%1").arg(column), QStringLiteral("c"), PDFDocumentToolTableValueType::DocumentText);
        row.push_back(QStringLiteral("WMW"));
    }
    table.addRow(row);
    PDFDocumentToolTableSection document;
    document.addTable(std::move(table));
    const PDFDocument pdf = H::read(PDFDocumentToolTableWriter::write(document, PDFDocumentToolTableFormat::Pdf, H::createOptions()).data);
    QCOMPARE(pdf.getCatalog()->getPageCount(), size_t(1));

    // The width of the letters of the cells (Inter of 7.5 points)
    QFont font(QStringLiteral("Inter"));
    font.setPixelSize(1000);
    const double letterWidth = QFontMetricsF(font).horizontalAdvance(QLatin1Char('W')) * 0.0075;
    const double columnWidth = (pdf.getCatalog()->getPage(0)->getMediaBox().width() - 84.0) / columnCount;
    QVERIFY(letterWidth > 5.0 && letterWidth < columnWidth);
    std::vector<int> letters(columnCount, 0);
    for (const TablePdfWriterTestRecorder::Glyph& glyph : H::getGlyphs(pdf, 0))
    {
        if (glyph.character == QLatin1Char('W') || glyph.character == QLatin1Char('M'))
        {
            const int column = int((glyph.position.x() - 42.0) / columnWidth);
            QVERIFY(column >= 0 && column < columnCount);
            ++letters[size_t(column)];
            const double end = 42.0 + (column + 1) * columnWidth;
            QVERIFY2(glyph.position.x() + letterWidth <= end + 0.1, qPrintable(QStringLiteral("%1: %2 of %3").arg(column).arg(glyph.position.x() + letterWidth).arg(end)));
        }
    }
    QCOMPARE(letters, std::vector<int>(columnCount, 3));

    // A table without a row has its head
    PDFDocumentToolTable empty;
    empty.addColumn(QStringLiteral("name"), QStringLiteral("Emptyhead"), PDFDocumentToolTableValueType::Text);
    PDFDocumentToolTableSection emptyDocument;
    emptyDocument.addTable(std::move(empty));
    emptyDocument.addParagraph(QStringLiteral("Behind"));
    const PDFDocument emptyPdf = H::read(PDFDocumentToolTableWriter::write(emptyDocument, PDFDocumentToolTableFormat::Pdf, H::createOptions()).data);
    QVERIFY(H::getText(emptyPdf, 0).contains(QStringLiteral("EmptyheadBehind")));
}

void TablePdfWriterTest::codeKeepsItsLines()
{
    using H = TablePdfWriterTestHelper;

    // A script of 400 lines over pages: its lines keep their indentation; a line of 20 000 characters (minified) is
    // wrapped and whole; "</script>" is a text
    QString code = QStringLiteral("function f() {\n        deep();\r\n}</script>\n");
    for (int i = 0; i < 400; ++i)
    {
        code += QStringLiteral("line%1;\n").arg(i);
    }
    QString minified;
    for (int i = 0; i < 4000; ++i)
    {
        minified += QStringLiteral("%1").arg(i, 4, 10, QLatin1Char('0')) + QLatin1Char(';');
    }
    code += minified;
    PDFDocumentToolTableSection document;
    document.title = QStringLiteral("Report");
    document.addSection(QStringLiteral("script"), QStringLiteral("JavaScript"))->addCode(code);

    const PDFDocument pdf = H::read(PDFDocumentToolTableWriter::write(document, PDFDocumentToolTableFormat::Pdf, H::createOptions()).data);
    const QStringList texts = H::getTexts(pdf);
    QVERIFY(texts.size() > 4);
    const QString first = texts.front();
    QVERIFY(first.contains(QStringLiteral("functionf(){deep();}</script>line0;line1;")));

    // Between the pages only the footer is in the text
    QString body;
    for (int page = 0; page < texts.size(); ++page)
    {
        QString text = texts[page];
        text.truncate(text.lastIndexOf(QStringLiteral("Page%1of").arg(page + 1)));
        body += text;
    }
    for (int i = 0; i < 400; ++i)
    {
        QVERIFY(body.contains(QStringLiteral("line%1;").arg(i)));
    }
    QVERIFY(body.contains(minified));

    // Eight spaces of a monospace font of 7 points are 8 x 4.2 points (JetBrains Mono: 600 of 1000 units)
    const std::vector<TablePdfWriterTestRecorder::Glyph> glyphs = H::getGlyphs(pdf, 0);
    const auto find = [&glyphs](const QString& text)
    {
        for (size_t i = 0; i + size_t(text.size()) <= glyphs.size(); ++i)
        {
            bool isFound = true;
            for (qsizetype j = 0; j < text.size(); ++j)
            {
                isFound = isFound && glyphs[i + size_t(j)].character == text[j];
            }
            if (isFound)
            {
                return glyphs[i].position;
            }
        }
        return QPointF(-1, -1);
    };
    const QPointF function = find(QStringLiteral("function"));
    const QPointF deep = find(QStringLiteral("deep"));
    QVERIFY(function.x() > 0 && deep.x() > 0);
    QVERIFY2(qAbs(deep.x() - function.x() - 8 * 4.2) < 0.5, qPrintable(QString::number(deep.x() - function.x())));
    QVERIFY(deep.y() < function.y());
}

void TablePdfWriterTest::colorCircles()
{
    using H = TablePdfWriterTestHelper;

    // The circle of an ink is drawn in its color (7 points wide), its value is a text; a color, which is not known, has
    // no circle; yellow and white have a gray line around
    PDFDocumentToolTable table;
    table.addColumn(QStringLiteral("color"), QStringLiteral("Color"), PDFDocumentToolTableValueType::Color);
    table.addColumn(QStringLiteral("name"), QStringLiteral("Name"), PDFDocumentToolTableValueType::DocumentText);
    table.addRow({ PDFDocumentToolTable::createColorCell({ { QColor(0x00, 0x9F, 0xE3), QString() } }), QStringLiteral("Cyan") });
    table.addRow({ PDFDocumentToolTable::createColorCell({ { QColor(0xE6, 0x00, 0x7E), QStringLiteral("Magenta ink") }, { QColor(), QStringLiteral("All") } }), QStringLiteral("Two") });
    PDFDocumentToolTableSection document;
    document.title = QStringLiteral("Report");
    document.addTable(std::move(table));

    // A column as wide as its value: with enough room for the whole table no value is divided
    PDFDocumentToolTable narrow;
    narrow.addColumn(QStringLiteral("color"), QStringLiteral("C"), PDFDocumentToolTableValueType::Color);
    narrow.addColumn(QStringLiteral("name"), QStringLiteral("Name"), PDFDocumentToolTableValueType::DocumentText);
    const std::vector<QColor> values = { QColor(0, 0, 0), QColor(0x44, 0x44, 0x44), QColor(0x11, 0x11, 0x11), QColor(0xDD, 0xDD, 0xDD), QColor(0x7A, 0xB4, 0x2C) };
    for (const QColor& value : values)
    {
        PDFDocumentToolTable single = narrow;
        single.addRow({ PDFDocumentToolTable::createColorCell({ { value, QString() } }), QStringLiteral("one") });
        document.addTable(std::move(single));
    }

    const PDFDocument pdf = H::read(PDFDocumentToolTableWriter::write(document, PDFDocumentToolTableFormat::Pdf, H::createOptions()).data);
    const QString text = H::getText(pdf, 0);
    QVERIFY2(text.contains(QStringLiteral("#009FE3Cyan")), H::escape(text).constData());
    QVERIFY2(text.contains(QStringLiteral("Magentaink(#E6007E)AllTwo")), H::escape(text).constData());

    int values7 = 0;
    const std::vector<TablePdfWriterTestRecorder::Glyph> glyphs = H::getGlyphs(pdf, 0);
    for (size_t i = 0; i + 6 < glyphs.size(); ++i)
    {
        if (glyphs[i].character == QLatin1Char('#'))
        {
            ++values7;
            QVERIFY2(qAbs(glyphs[i].position.y() - glyphs[i + 6].position.y()) < 0.1, qPrintable(QString::number(values7)));
        }
    }
    QCOMPARE(values7, 2 + int(values.size()));

    // The area of a circle of 7 points at 4 pixels per point: pi 14 ^ 2 = 616 pixels, a little less inside its line
    const QImage image = H::render(pdf, 0, 4.0);
    const int cyan = H::count(image, QColor(0x00, 0x9F, 0xE3));
    const int magenta = H::count(image, QColor(0xE6, 0x00, 0x7E));
    QVERIFY2(cyan > 380 && cyan < 620, qPrintable(QString::number(cyan)));
    QVERIFY2(magenta > 380 && magenta < 620, qPrintable(QString::number(magenta)));
    QVERIFY(H::count(image, QColor(0x80, 0x80, 0x80)) > 60);
}

void TablePdfWriterTest::scripts()
{
    using H = TablePdfWriterTestHelper;

    // Czech, Greek and Cyrillic are in Inter; Chinese, Japanese, Hebrew and Arabic take a font of the system (when it
    // has one: the offscreen platform has only the fonts of the application). The Latin letters and signs, which a font
    // draws together ("fi", "=>", "12:30"), stay what they are
    const QString european = QString::fromUtf8("Příliš žluťoučký kůň Ελλάδα Привет");
    const QString asian = QString::fromUtf8("漢字かな");
    const QString hebrew = QString::fromUtf8("שלום");
    const QString arabic = QString::fromUtf8("مرحبا");
    const QString joined = QStringLiteral("office affluent => 12:30 (A-B) x!=y");
    PDFDocumentToolTable table;
    table.addColumn(QStringLiteral("text"), QStringLiteral("Text"), PDFDocumentToolTableValueType::DocumentText);
    table.addRow({ european });
    table.addRow({ joined });
    table.addRow({ asian });
    table.addRow({ hebrew });
    table.addRow({ arabic });
    table.addRow({ QString::fromUtf8("smile \xF0\x9F\x98\x80 end") });
    PDFDocumentToolTableSection document;
    document.title = QString::fromUtf8("Přehled dokumentu");
    document.addTable(std::move(table));

    const PDFDocumentToolTableWriter::Result result = PDFDocumentToolTableWriter::write(document, PDFDocumentToolTableFormat::Pdf, H::createOptions());
    QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));
    const PDFDocument pdf = H::read(result.data);
    int errors = 0;
    const QString text = H::getText(pdf, 0, &errors);
    QCOMPARE(errors, 0);
    QVERIFY2(text.contains(QString(european).remove(QLatin1Char(' '))), H::escape(text).constData());
    QVERIFY2(text.contains(QString(joined).remove(QLatin1Char(' '))), H::escape(text).constData());
    QVERIFY(text.contains(QStringLiteral("smile")) && text.contains(QStringLiteral("end")));
    if (H::hasFont(asian))
    {
        QVERIFY2(text.contains(asian), H::escape(text).constData());
    }
    if (H::hasFont(hebrew))
    {
        // The content has the glyphs from the left: the last letter first
        QString reversed(hebrew);
        std::reverse(reversed.begin(), reversed.end());
        QVERIFY2(text.contains(hebrew) || text.contains(reversed), H::escape(text).constData());
    }
    if (H::hasFont(arabic))
    {
        // The letters are in their joined forms, which have characters of their own (Arabic Presentation Forms, Unicode
        // 9.2); the compatible form of the text has the letters again
        QString reversed(arabic);
        std::reverse(reversed.begin(), reversed.end());
        const QString letters = text.normalized(QString::NormalizationForm_KC);
        QVERIFY2(letters.contains(arabic) || letters.contains(reversed), H::escape(text).constData());
    }
    for (const PDFDocumentReportFont& font : PDFDocumentReport::getFonts(&pdf, { 0 }, false, nullptr))
    {
        QVERIFY2(font.isEmbedded, qPrintable(font.name));
    }
    H::render(pdf, 0, 2.0);
}

void TablePdfWriterTest::tooLongReport()
{
    using H = TablePdfWriterTestHelper;

    // A report over the bound ends there and says so on the first and on the last page; the pages are numbered as they
    // are, the outline has only the headings, which are in the document
    PDFDocumentToolTable table;
    table.addColumn(QStringLiteral("text"), QStringLiteral("Text"), PDFDocumentToolTableValueType::DocumentText);
    for (int i = 0; i < 1000; ++i)
    {
        table.addRow({ QStringLiteral("row%1").arg(i) });
    }
    PDFDocumentToolTableSection document;
    document.title = QStringLiteral("Report");
    document.addSection(QStringLiteral("a"), QStringLiteral("First"))->addTable(table);
    document.addSection(QStringLiteral("b"), QStringLiteral("Second"))->addParagraph(QStringLiteral("Never seen"));

    constexpr int maximumPages = 3;
    const PDFDocumentToolTableWriter::Result result = PDFDocumentToolTablePdfWriter::write(document, H::createOptions(), maximumPages);
    QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));
    const PDFDocument pdf = H::read(result.data);
    const QStringList texts = H::getTexts(pdf);
    QCOMPARE(texts.size(), maximumPages + 1);
    QVERIFY(texts.front().contains(QStringLiteral("itendsafter3pages")));
    QVERIFY(texts.back().contains(QStringLiteral("thisPDFendshere")));
    QVERIFY(texts.back().contains(QStringLiteral("Page4of4")));
    QVERIFY(!texts.join(QString()).contains(QStringLiteral("Neverseen")));
    QVERIFY(!texts.join(QString()).contains(QStringLiteral("row999")));
    QCOMPARE(pdf.getCatalog()->getOutlineRootPtr()->getChildCount(), size_t(1));

    // The whole report says nothing of it
    const PDFDocument whole = H::read(PDFDocumentToolTableWriter::write(document, PDFDocumentToolTableFormat::Pdf, H::createOptions()).data);
    const QString wholeText = H::getTexts(whole).join(QString());
    QVERIFY(!wholeText.contains(QStringLiteral("itendsafter")));
    QVERIFY(wholeText.contains(QStringLiteral("row999")) && wholeText.contains(QStringLiteral("Neverseen")));
}

void TablePdfWriterTest::cancellationAndProgress()
{
    using H = TablePdfWriterTestHelper;
    PDFDocumentToolTable table;
    table.addColumn(QStringLiteral("text"), QStringLiteral("Text"), PDFDocumentToolTableValueType::DocumentText);
    for (int i = 0; i < 2000; ++i)
    {
        table.addRow({ QStringLiteral("row%1").arg(i) });
    }
    PDFDocumentToolTableSection document;
    document.title = QStringLiteral("Report");
    document.addTable(std::move(table));

    // Stopped at the first question, while it counts the pages and while it draws them: no file
    for (const int allowedChecks : { 0, 20, 90 })
    {
        const TablePdfWriterTestControl control(allowedChecks);
        PDFDocumentToolTableWriter::Options options = H::createOptions();
        options.control = &control;
        const PDFDocumentToolTableWriter::Result result = PDFDocumentToolTableWriter::write(document, PDFDocumentToolTableFormat::Pdf, options);
        QVERIFY(!result.isSuccess());
        QVERIFY(result.data.isEmpty());
    }

    // The progress has a step for each page after the first one
    PDFProgressCounter progress;
    PDFDocumentToolTableWriter::Options options = H::createOptions();
    options.progress = &progress;
    const PDFDocument pdf = H::read(PDFDocumentToolTableWriter::write(document, PDFDocumentToolTableFormat::Pdf, options).data);
    QVERIFY(pdf.getCatalog()->getPageCount() > 10);
    QCOMPARE(progress.snapshot().percentage, 100);

    TablePdfWriterTestProgress steps;
    options.progress = &steps;
    QVERIFY(PDFDocumentToolTableWriter::write(document, PDFDocumentToolTableFormat::Pdf, options).isSuccess());
    QCOMPARE(steps.started, pdf.getCatalog()->getPageCount());
    QCOMPARE(steps.steps, pdf.getCatalog()->getPageCount() - 1);
    QCOMPARE(steps.finished, 1);
}

void TablePdfWriterTest::reportTool()
{
    using H = TablePdfWriterTestHelper;

    // The report of the tool with the format pdf, in a worker thread as in the application: of a report of a report
    PDFDocumentToolTableSection source;
    source.title = QStringLiteral("Source");
    PDFDocumentToolTable inks;
    inks.addColumn(QStringLiteral("color"), QStringLiteral("Color"), PDFDocumentToolTableValueType::Color);
    inks.addRow({ PDFDocumentToolTable::createColorCell({ { QColor(Qt::red), QString() } }) });
    source.addTable(std::move(inks));
    const QByteArray data = PDFDocumentToolTableWriter::write(source, PDFDocumentToolTableFormat::Pdf, H::createOptions()).data;
    const PDFDocument document = H::read(data);

    const PDFDocumentToolReport tool;
    const PDFDocumentToolContext context = PDFDocumentToolContext::create(PDFDocumentToolInputDocument::create(PDFDocumentPointer(new PDFDocument(document)), data, QStringLiteral("C:/Folder/Source.pdf"), false));
    QVariantMap parameters;
    for (const PDFDocumentReportSection section : PDFDocumentReport::getSections())
    {
        parameters.insert(PDFDocumentReport::getSectionId(section), true);
    }
    parameters.insert(QStringLiteral("format"), QStringLiteral("pdf"));
    parameters.insert(QStringLiteral("pageSize"), QStringLiteral("letter"));
    parameters.insert(QStringLiteral("characterMaps"), true);

    PDFDocumentToolResult result;
    PDFProgressCounter progress;
    QThread* thread = QThread::create([&]() { result = tool.run(context, parameters, nullptr, &progress); });
    thread->start();
    QVERIFY(thread->wait(60000 * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"))));
    delete thread;
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(progress.snapshot().percentage, 100);
    QCOMPARE(result.outputs.size(), size_t(1));
    QCOMPARE(result.outputs[0].suggestedFileName, QStringLiteral("Source - report.pdf"));
    QCOMPARE(result.outputs[0].mimeType, QStringLiteral("application/pdf"));

    const PDFDocument report = H::read(result.outputs[0].data);
    QVERIFY(report.getCatalog()->getPageCount() >= 1);
    QVERIFY(qAbs(report.getCatalog()->getPage(0)->getMediaBox().width() - 612.0) < 1.0);
    const QString text = H::getTexts(report).join(QString());
    QVERIFY(text.startsWith(QStringLiteral("DocumentReportSource.pdf")));

    // The outline has every section of the report, with Color spaces before Inks
    const QSharedPointer<PDFOutlineItem> outline = report.getCatalog()->getOutlineRootPtr();
    QStringList titles;
    for (size_t i = 0; i < outline->getChildCount(); ++i)
    {
        titles << outline->getChild(i)->getTitle();
    }
    QCOMPARE(titles, QStringList({ "Basic information", "File hashes", "Metadata (XMP)", "JavaScript", "Named destinations", "Page boxes", "Structure tree", "Color spaces", "Inks", "Fonts" }));
    QVERIFY(text.contains(QStringLiteral("DeviceRGB3")));
    for (size_t page = 0; page < qMin<size_t>(report.getCatalog()->getPageCount(), 3); ++page)
    {
        H::render(report, page, 1.5);
    }

    // The stopped tool gives no file; a report of the structure has no PDF
    const TablePdfWriterTestControl canceled(0);
    QCOMPARE(tool.run(context, parameters, &canceled, nullptr).status, PDFDocumentToolResultStatus::Stopped);
    QVariantMap structure;
    structure.insert(QStringLiteral("kind"), QStringLiteral("structure-xml"));
    structure.insert(QStringLiteral("format"), QStringLiteral("pdf"));
    const PDFDocumentToolResult xml = tool.run(context, structure, nullptr, nullptr);
    QVERIFY(xml.isSuccess());
    QCOMPARE(xml.outputs[0].suggestedFileName, QStringLiteral("Source - structure.xml"));
}

QTEST_MAIN(TablePdfWriterTest)

#include "tst_tablepdfwritertest.moc"
