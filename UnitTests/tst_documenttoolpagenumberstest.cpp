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

// Add Page Numbers (edit.page-numbers) of the core: PDFDocumentToolPageNumbers (pdfdocumenttool_pagenumbers.h; the plan
// GUI_overhaul/page_numbers/plan.md, the owner's decisions of its chapter 3).
//
// The documents are built by the rows (ContentTestDocuments::createAppenderDocument with the boxes, /Rotate and
// /UserUnit of each page). The numbers are written in the test family "PDF4QT Test Sans" (contenttestfonts.h: the
// Liberation Sans of the resources of the library, embeddable); the widths of a line and the cap height are read by the
// rows from its font file ("hmtx", "OS/2"), never from the tool. The expected places are worked out by hand: the
// visible page is the crop box turned by /Rotate (ISO 32000-2, 7.7.3.3, Table 31: clockwise when displayed), a
// millimeter is 72 / 25.4 points of the paper, a unit of the page UserUnit points; the text matrix of a line turned
// counterclockwise is [cos sin -sin cos] (8.3.3); the middle of a line is half of the cap height above its base line
// (contract 7 of pdfcontentappender.h). The styles of the numbers are those of ISO 32000-2, 12.4.2, Table 161.

#include "contenttestdocuments.h"
#include "contenttestfonts.h"

#include "pdfcatalog.h"
#include "pdfcms.h"
#include "pdfcontentcommands_text.h"
#include "pdfcontenteditsession.h"
#include "pdfcontenttext.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool_pagenumbers.h"
#include "pdffont.h"
#include "pdfoperationcontrol.h"
#include "pdfoptionalcontent.h"
#include "pdfprogress.h"
#include "pdfrenderer.h"

#include <QFont>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QLocale>
#include <QPainter>
#include <QtTest>

#include <atomic>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <vector>

using namespace pdf;
using Documents = pdftest::ContentTestDocuments;
using Fonts = pdftest::ContentTestFonts;
using Tool = PDFDocumentToolPageNumbers;

/// A control, which the row cancels by a flag
class DocumentToolPageNumbersTestControl : public PDFOperationControl
{
public:
    virtual bool isOperationCanceled() const override { return isCanceled.load(); }

    std::atomic_bool isCanceled = false;
};

/// A progress, which cancels its control after a number of steps (one step per page of the run)
class DocumentToolPageNumbersTestStopper : public PDFProgressSink
{
public:
    explicit DocumentToolPageNumbersTestStopper(DocumentToolPageNumbersTestControl* control, int stopAfter) : m_control(control), m_stopAfter(stopAfter) { }

    virtual void start(size_t, ProgressStartupInfo) override { }
    virtual void step() override
    {
        if (++steps == m_stopAfter)
        {
            m_control->isCanceled = true;
        }
    }
    virtual void finish() override { }

    std::atomic_int steps = 0;

private:
    DocumentToolPageNumbersTestControl* m_control;
    int m_stopAfter;
};

/// A control, which answers "canceled" exactly once - at its call number cancelAt (from 1), or at its first call after
/// it was armed - and false before and after: a stop, which only the appender sees (a canceled page load or write)
class DocumentToolPageNumbersOneShotControl : public PDFOperationControl
{
public:
    virtual bool isOperationCanceled() const override
    {
        const int call = ++calls;
        if (isArmed.exchange(false) || call == cancelAt)
        {
            isFired = true;
            return true;
        }
        return false;
    }

    int cancelAt = 0;
    mutable std::atomic_int calls = 0;
    mutable std::atomic_bool isArmed = false;
    mutable std::atomic_bool isFired = false;
};

/// A progress, which arms its one-shot control at a step (one step per page of the run); its finish (the tool calls it
/// right after PDFContentAppender::finish) notes, whether the control has fired by then
class DocumentToolPageNumbersArmingProgress : public PDFProgressSink
{
public:
    DocumentToolPageNumbersArmingProgress(DocumentToolPageNumbersOneShotControl* control, int armAt) : m_control(control), m_armAt(armAt) { }

    virtual void start(size_t, ProgressStartupInfo) override { }
    virtual void step() override
    {
        if (++m_steps == m_armAt)
        {
            m_control->isArmed = true;
        }
    }
    virtual void finish() override
    {
        isFinished = true;
        isFiredAtFinish = m_control->isFired.load();
    }

    bool isFinished = false;
    bool isFiredAtFinish = false;

private:
    DocumentToolPageNumbersOneShotControl* m_control;
    int m_armAt;
    int m_steps = 0;
};

/// The default locale of the process for a row; the one before is set back at the end
class DocumentToolPageNumbersLocaleGuard
{
public:
    explicit DocumentToolPageNumbersLocaleGuard(const QLocale& locale) { QLocale::setDefault(locale); }
    ~DocumentToolPageNumbersLocaleGuard() { QLocale::setDefault(m_previous); }

    DocumentToolPageNumbersLocaleGuard(const DocumentToolPageNumbersLocaleGuard&) = delete;
    DocumentToolPageNumbersLocaleGuard& operator=(const DocumentToolPageNumbersLocaleGuard&) = delete;

private:
    QLocale m_previous;
};

/// Helpers of the rows
class DocumentToolPageNumbersTestHelper
{
public:
    DocumentToolPageNumbersTestHelper() = delete;

    /// Points of the paper in one millimeter
    static constexpr PDFReal POINTS_PER_MM = 72.0 / 25.4;

    /// The defaults of the tool in points: the distance 12 mm, the box 200 x 24 pt (the frame edit-page-numbers)
    static constexpr PDFReal DISTANCE = 12.0 * POINTS_PER_MM;
    static constexpr PDFReal BOX_WIDTH = 200.0;
    static constexpr PDFReal BOX_HEIGHT = 24.0;

    /// One page of a document of a row
    struct Page
    {
        QRectF mediaBox = QRectF(0, 0, 360, 504);
        std::optional<QRectF> cropBox;
        int rotate = 0;
        PDFReal userUnit = 1.0;
        bool isContentBroken = false;   ///< A /FlateDecode stream over bytes, which are no Flate data: the page cannot be changed
    };

    static PDFObject createBox(const QRectF& box)
    {
        return Documents::createNumberArrayObject({ box.left(), box.top(), box.right(), box.bottom() });
    }

    /// The pages with the content "0 0 1 rg 0 0 10 10 re f" each (P(n) of the appender) and their boxes
    static PDFDocumentPointer createDocument(const std::vector<Page>& pages, const Documents::AppenderDocumentFinisher& finishDocument = Documents::AppenderDocumentFinisher())
    {
        return PDFDocumentPointer(new PDFDocument(Documents::createAppenderDocument(int(pages.size()), Documents::appenderPageContent(), [&pages](PDFDocumentBuilder* builder, PDFObjectReference reference, int index)
        {
            const Page& page = pages[size_t(index)];
            Documents::DictionaryEntries entries = { { "MediaBox", createBox(page.mediaBox) } };
            if (page.cropBox)
            {
                entries.push_back({ "CropBox", createBox(*page.cropBox) });
            }
            if (page.rotate != 0)
            {
                entries.push_back({ "Rotate", PDFObject::createInteger(page.rotate) });
            }
            if (page.userUnit != 1.0)
            {
                entries.push_back({ "UserUnit", PDFObject::createReal(page.userUnit) });
            }
            if (page.isContentBroken)
            {
                entries.push_back({ "Contents", Documents::addStreamObject(builder, { { "Filter", PDFObject::createName("FlateDecode") } }, Documents::brokenContentsUndecodableData()) });
            }
            builder->mergeTo(reference, Documents::createDictionaryObject(std::move(entries)));
        }, finishDocument)));
    }

    static PDFDocumentPointer createDocument(int pageCount)
    {
        return createDocument(std::vector<Page>(size_t(pageCount), Page()));
    }

    /// The parameters of a run in the test family at 12 pt, all pages (the other values: the defaults of the tool; the
    /// pages are given, because validate and getPlacement take normalized parameters, which always have them)
    static QVariantMap parameters(QVariantMap values = QVariantMap())
    {
        if (!values.contains(QStringLiteral("fontFamily")))
        {
            values.insert(QStringLiteral("fontFamily"), Fonts::getEmbeddableFamily());
        }
        if (!values.contains(QStringLiteral("pages")))
        {
            values.insert(QStringLiteral("pages"), PDFDocumentToolPageSelection().toVariant());
        }
        return values;
    }

    static PDFDocumentToolContext createContext(const PDFDocumentPointer& document)
    {
        return PDFDocumentToolContext::create(PDFDocumentToolInputDocument::create(document, QByteArray(), QString(), false));
    }

    /// A checked run of the tool (normalization, validation, execute)
    static PDFDocumentToolResult run(const PDFDocumentPointer& document, const QVariantMap& values, const PDFOperationControl* control = nullptr, PDFProgressSink* progress = nullptr)
    {
        const Tool tool;
        return tool.run(createContext(document), values, control, progress);
    }

    static PDFDocumentPointer output(const PDFDocumentToolResult& result)
    {
        return result.documents.empty() ? PDFDocumentPointer() : result.documents.front().document;
    }

    // ---- the test font, read here ----

    static pdftest::TrueTypeTestFonts::Tables getFontTables()
    {
        pdftest::TrueTypeTestFonts::Tables tables;
        pdftest::TrueTypeTestFonts::readFontFile(Fonts::getRepositoryFontFile(), &tables);
        return tables;
    }

    /// The width of \p text in the test family at \p fontSize: the advances of "hmtx" of its glyphs (OpenType 1.9.1;
    /// numberOfHMetrics at the offset 34 of "hhea"), unitsPerEm at the offset 18 of "head"
    static PDFReal getWidth(const QString& text, PDFReal fontSize)
    {
        pdftest::TrueTypeTestFonts::Tables tables = getFontTables();
        const int unitsPerEm = pdftest::TrueTypeTestFonts::readU16(tables["head"], 18);
        const int metricCount = pdftest::TrueTypeTestFonts::readU16(tables["hhea"], 34);
        const QRawFont rawFont = Fonts::getRawFont(Fonts::getEmbeddableFamily(), false, false);
        PDFReal units = 0.0;
        for (const quint32 glyph : rawFont.glyphIndexesForString(text))
        {
            units += pdftest::TrueTypeTestFonts::readU16(tables["hmtx"], 4 * qsizetype(std::min(int(glyph), metricCount - 1)));
        }
        return unitsPerEm > 0 ? units / unitsPerEm * fontSize : 0.0;
    }

    /// Half of the cap height at \p fontSize: sCapHeight of "OS/2" (the offset 88) / unitsPerEm (the middle of a line)
    static PDFReal getMiddle(PDFReal fontSize)
    {
        pdftest::TrueTypeTestFonts::Tables tables = getFontTables();
        const int unitsPerEm = pdftest::TrueTypeTestFonts::readU16(tables["head"], 18);
        return unitsPerEm > 0 ? 0.5 * pdftest::TrueTypeTestFonts::readI16(tables["OS/2"], 88) / unitsPerEm * fontSize : 0.0;
    }

    // ---- the written document ----

    /// The text object of a page as a session reads it again
    struct WrittenLine
    {
        bool isValid = false;
        int textCount = 0;
        QString text;
        QTransform matrix;      ///< The text space of the first item -> the page space (ISO 32000-2, 9.4.2)
        PDFReal fontSize = 0.0;
    };

    static WrittenLine readLine(const PDFDocumentPointer& document, PDFInteger pageIndex)
    {
        WrittenLine line;
        PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
        const PDFContentContainerKey key = session.getPageKey(pageIndex);
        QString errorText;
        if (!session.loadContainer(key, nullptr, &errorText))
        {
            return line;
        }
        const std::vector<PDFContentNodeReference> texts = Documents::findNodeReferences(session.getContainer(key), PDFContentNodeKind::TextObject);
        line.textCount = int(texts.size());
        if (texts.empty())
        {
            return line;
        }
        const PDFContentTextModel model = PDFContentTextCommands::getModel(&session, texts.front());
        if (model.getItems().empty() || model.getRuns().empty())
        {
            return line;
        }
        line.isValid = true;
        line.text = model.getText();
        line.matrix = model.getItems().front().textMatrix * model.getMatrix();
        line.fontSize = model.getRuns().front().textState.fontSize;
        return line;
    }

    /// The decoded content of a page as its tokens (a stream or an array of streams)
    static QByteArray content(const PDFDocument& document, PDFInteger pageIndex)
    {
        const PDFObject& contents = document.getObject(document.getCatalog()->getPage(size_t(pageIndex))->getContents());
        QByteArray data;
        if (contents.isStream())
        {
            data = document.getDecodedStream(contents.getStream());
        }
        else if (contents.isArray())
        {
            for (size_t i = 0; i < contents.getArray()->getCount(); ++i)
            {
                const PDFObject& stream = document.getObject(contents.getArray()->getItem(i));
                if (stream.isStream())
                {
                    data += document.getDecodedStream(stream.getStream()) + "\n";
                }
            }
        }
        return Documents::tokens(data);
    }

    static const PDFDictionary* dictionary(const PDFDocument& document, const PDFObject& object)
    {
        const PDFObject& dereferenced = document.getObject(object);
        if (dereferenced.isDictionary())
        {
            return dereferenced.getDictionary();
        }
        return dereferenced.isStream() ? dereferenced.getStream()->getDictionary() : nullptr;
    }

    static const PDFDictionary* catalog(const PDFDocument& document)
    {
        return dictionary(document, document.getTrailerDictionary()->get("Root"));
    }

    /// The font objects named by /Resources /Font of a page
    static std::set<PDFObjectReference> getPageFonts(const PDFDocument& document, PDFInteger pageIndex)
    {
        std::set<PDFObjectReference> fonts;
        const PDFDictionary* resources = dictionary(document, document.getCatalog()->getPage(size_t(pageIndex))->getResources());
        const PDFDictionary* fontDictionary = resources ? dictionary(document, resources->get("Font")) : nullptr;
        for (size_t i = 0; fontDictionary && i < fontDictionary->getCount(); ++i)
        {
            if (fontDictionary->getValue(i).isReference())
            {
                fonts.insert(fontDictionary->getValue(i).getReference());
            }
        }
        return fonts;
    }

    /// The font programs of a document: the objects, which a font descriptor names by /FontFile2
    static std::set<PDFObjectReference> getFontPrograms(const PDFDocument& document)
    {
        std::set<PDFObjectReference> programs;
        const PDFObjectStorage::PDFObjects& objects = document.getStorage().getObjects();
        for (size_t i = 0; i < objects.size(); ++i)
        {
            const PDFObject& object = objects[i].object;
            if (object.isDictionary() && object.getDictionary()->get("Type") == PDFObject::createName("FontDescriptor") && object.getDictionary()->get("FontFile2").isReference())
            {
                programs.insert(object.getDictionary()->get("FontFile2").getReference());
            }
        }
        return programs;
    }

    /// The number of the occurrences of a token sequence in tokens (whole tokens)
    static int count(const QByteArray& tokens, const QByteArray& sequence)
    {
        const QByteArray padded = " " + tokens + " ";
        const QByteArray needle = " " + sequence + " ";
        int result = 0;
        for (qsizetype position = padded.indexOf(needle); position >= 0; position = padded.indexOf(needle, position + 1))
        {
            ++result;
        }
        return result;
    }

    /// A page of a document rendered as it is shown (PDFRenderer: the media box turned by /Rotate) at \p scale pixels
    /// per point on white
    static QImage render(const PDFDocument& document, PDFInteger pageIndex, PDFReal scale)
    {
        PDFCMSGeneric cms;
        PDFFontCache fontCache(32, 32);
        PDFICCProfileCache iccProfileCache;
        PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
        fontCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &activity));
        iccProfileCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &activity));
        PDFRenderer renderer(&document, &fontCache, &iccProfileCache, &cms, &activity, PDFRenderer::Features(), PDFMeshQualitySettings());

        const PDFPage* page = document.getCatalog()->getPage(size_t(pageIndex));
        const QSizeF size = page->getRotatedMediaBox().size() * scale;
        QImage image(QSize(qRound(size.width()), qRound(size.height())), QImage::Format_RGB888);
        image.fill(Qt::white);
        QPainter painter(&image);
        renderer.render(&painter, QRectF(QPointF(0, 0), QSizeF(image.size())), size_t(pageIndex));
        painter.end();
        return image;
    }

    /// The box of the dark pixels (each channel below 128) of an image, in pixels; an empty box without any
    static QRect findInk(const QImage& image)
    {
        int left = image.width();
        int top = image.height();
        int right = -1;
        int bottom = -1;
        for (int y = 0; y < image.height(); ++y)
        {
            for (int x = 0; x < image.width(); ++x)
            {
                const QRgb color = image.pixel(x, y);
                if (qRed(color) < 128 && qGreen(color) < 128 && qBlue(color) < 128)
                {
                    left = std::min(left, x);
                    right = std::max(right, x);
                    top = std::min(top, y);
                    bottom = std::max(bottom, y);
                }
            }
        }
        return right < 0 ? QRect() : QRect(QPoint(left, top), QPoint(right, bottom));
    }

    static bool isNear(const QPointF& point, const QPointF& expected, PDFReal tolerance)
    {
        return std::abs(point.x() - expected.x()) <= tolerance && std::abs(point.y() - expected.y()) <= tolerance;
    }

    static QString describe(const QPointF& point)
    {
        return QStringLiteral("(%1, %2)").arg(point.x(), 0, 'f', 4).arg(point.y(), 0, 'f', 4);
    }

    /// The origin of a line, whose anchor (h x the width along the base line, \p m above it) is at \p anchor, turned
    /// counterclockwise by \p rotation about the anchor (8.3.3): anchor + R(-h W, -m)
    static QPointF expectedOrigin(const QPointF& anchor, PDFReal h, PDFReal width, PDFReal m, int rotation)
    {
        const PDFReal x = -h * width;
        const PDFReal y = -m;
        switch (rotation)
        {
            case 90:
                return anchor + QPointF(-y, x);
            case 180:
                return anchor + QPointF(-x, -y);
            case 270:
                return anchor + QPointF(y, -x);
            default:
                return anchor + QPointF(x, y);
        }
    }

    /// The written line has the origin and the direction of the base line (cos, sin) of the rotation
    static bool isLine(const WrittenLine& line, const QPointF& origin, int rotation, QString* message)
    {
        const PDFReal cosine = rotation == 0 ? 1.0 : (rotation == 180 ? -1.0 : 0.0);
        const PDFReal sine = rotation == 90 ? 1.0 : (rotation == 270 ? -1.0 : 0.0);
        const QPointF written = line.matrix.map(QPointF(0, 0));
        *message = QStringLiteral("[%1 %2 %3 %4] at %5, expected rotation %6 at %7").arg(line.matrix.m11()).arg(line.matrix.m12()).arg(line.matrix.m21()).arg(line.matrix.m22())
                       .arg(describe(written)).arg(rotation).arg(describe(origin));
        return line.isValid && std::abs(line.matrix.m11() - cosine) < 1e-6 && std::abs(line.matrix.m12() - sine) < 1e-6 &&
               std::abs(line.matrix.m21() + sine) < 1e-6 && std::abs(line.matrix.m22() - cosine) < 1e-6 && isNear(written, origin, 0.02);
    }
};

using Helper = DocumentToolPageNumbersTestHelper;

class DocumentToolPageNumbersTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void formatStyles();
    void formatTokens();
    void formatChecks();
    void numberBounds();
    void presetPositions();
    void alignments();
    void rotations();
    void cropBoxOffset();
    void userUnit();
    void userUnitOutsideRange();
    void renderRotations();
    void customBoxNearestCorner();
    void boxLargerThanPage();
    void mirrorEvenPages();
    void mirrorFollowsDocumentPage();
    void capHeightSameOnEveryPage();
    void artifactUntagged();
    void artifactTagged();
    void unreadableStructureTree();
    void batchesOf600Pages();
    void stopBetweenPages();
    void stopInsideAppender();
    void skippedPageKeepsItsNumber();
    void noPageNumbered();
    void validationFormat();
    void validationFirstNumber();
    void validationCustomBox();
    void validationCharacterWithoutFont();
    void unknownFamily();
    void pageLabelsUnchanged();
    void givenParameters();
    void factsInDefaultLocale();
    void certifiedDocument();
    void catalogData();
};

void DocumentToolPageNumbersTest::initTestCase()
{
    QVERIFY(Fonts::registerEmbeddableFamily());
}

void DocumentToolPageNumbersTest::formatStyles()
{
    // ISO 32000-2, 12.4.2, Table 161: D decimal arabic, R / r Roman numerals, A / a letters ("A to Z for the first 26
    // pages, AA to ZZ for the next 26, and so on"); "#" always in arabic digits
    using Style = PDFPageLabel::NumberingStyle;
    QCOMPARE(Tool::formatNumber(QStringLiteral("Page @ of #"), Style::DecimalArabic, 1, 1592), QStringLiteral("Page 1 of 1592"));
    QCOMPARE(Tool::formatNumber(QStringLiteral("@"), Style::UppercaseRoman, 1994, 1), QStringLiteral("MCMXCIV"));
    QCOMPARE(Tool::formatNumber(QStringLiteral("@"), Style::UppercaseRoman, 3999, 1), QStringLiteral("MMMCMXCIX"));
    QCOMPARE(Tool::formatNumber(QStringLiteral("@"), Style::LowercaseRoman, 4, 1), QStringLiteral("iv"));
    QCOMPARE(Tool::formatNumber(QStringLiteral("@"), Style::UppercaseLetters, 1, 1), QStringLiteral("A"));
    QCOMPARE(Tool::formatNumber(QStringLiteral("@"), Style::UppercaseLetters, 26, 1), QStringLiteral("Z"));
    QCOMPARE(Tool::formatNumber(QStringLiteral("@"), Style::UppercaseLetters, 27, 1), QStringLiteral("AA"));
    QCOMPARE(Tool::formatNumber(QStringLiteral("@"), Style::UppercaseLetters, 53, 1), QStringLiteral("AAA"));
    QCOMPARE(Tool::formatNumber(QStringLiteral("@"), Style::LowercaseLetters, 28, 1), QStringLiteral("bb"));
    QCOMPARE(Tool::formatNumber(QStringLiteral("@ of #"), Style::UppercaseRoman, 3, 12), QStringLiteral("III of 12"));

    // The ids of the parameter style and back
    QCOMPARE(Tool::getStyle(QStringLiteral("roman-lower")), Style::LowercaseRoman);
    QCOMPARE(Tool::getStyle(QStringLiteral("letters-upper")), Style::UppercaseLetters);
    QCOMPARE(Tool::getStyle(QStringLiteral("unknown")), Style::DecimalArabic);
    QCOMPARE(Tool::getStyleId(Style::LowercaseLetters), QStringLiteral("letters-lower"));

    // A run: the second and the third page in lowercase Roman numerals from 4: "iv - 3", "v - 3"
    const PDFDocumentPointer input = Helper::createDocument(3);
    const PDFDocumentToolResult result = Helper::run(input, Helper::parameters({ { QStringLiteral("pages"), QStringLiteral("2-3") }, { QStringLiteral("style"), QStringLiteral("roman-lower") },
                                                                                  { QStringLiteral("format"), QStringLiteral("@ - #") }, { QStringLiteral("firstNumber"), 4 } }));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(Helper::readLine(Helper::output(result), 0).textCount, 0);
    QCOMPARE(Helper::readLine(Helper::output(result), 1).text, QStringLiteral("iv - 3"));
    QCOMPARE(Helper::readLine(Helper::output(result), 2).text, QStringLiteral("v - 3"));
    QCOMPARE(result.data.value(QStringLiteral("firstText")).toString(), QStringLiteral("iv - 3"));
    QCOMPARE(result.data.value(QStringLiteral("lastText")).toString(), QStringLiteral("v - 3"));
    QCOMPARE(result.data.value(QStringLiteral("numberedPages")).toArray(), QJsonArray({ 2, 3 }));
}

void DocumentToolPageNumbersTest::formatTokens()
{
    // "@@" and "##" write the characters themselves (the file name templates have no literal token, so the doubled
    // character is it); "@@@" is a literal "@" and the number; no thousands separator at 1000 and above (decision 2)
    using Style = PDFPageLabel::NumberingStyle;
    QCOMPARE(Tool::formatNumber(QStringLiteral("@@@"), Style::DecimalArabic, 7, 9), QStringLiteral("@7"));
    QCOMPARE(Tool::formatNumber(QStringLiteral("## @ ##"), Style::DecimalArabic, 7, 9), QStringLiteral("# 7 #"));
    QCOMPARE(Tool::formatNumber(QStringLiteral("@ / #"), Style::DecimalArabic, 1000, 1234567), QStringLiteral("1000 / 1234567"));
    QCOMPARE(Tool::formatNumber(QStringLiteral("Page"), Style::DecimalArabic, 3, 4), QStringLiteral("Page"));
    QCOMPARE(Tool::formatNumber(QString(), Style::DecimalArabic, 3, 4), QString());
}

void DocumentToolPageNumbersTest::formatChecks()
{
    // Not empty (nor spaces only), one line, at most 256 characters, no refused character of a typed text
    QVERIFY(Tool::checkFormat(QStringLiteral("Page @ of #")).isEmpty());
    QCOMPARE(Tool::checkFormat(QString()), QStringLiteral("Type the format of the numbers."));
    QCOMPARE(Tool::checkFormat(QStringLiteral("   ")), QStringLiteral("Type the format of the numbers."));
    QCOMPARE(Tool::checkFormat(QStringLiteral("Page\n@")), QStringLiteral("The format must be one line."));
    QCOMPARE(Tool::checkFormat(QStringLiteral("Page\r@")), QStringLiteral("The format must be one line."));
    QCOMPARE(Tool::checkFormat(QStringLiteral("Page") + QChar(0x2028) + QStringLiteral("@")), QStringLiteral("The format must be one line."));
    QVERIFY(Tool::checkFormat(QString(256, QLatin1Char('x'))).isEmpty());
    QCOMPARE(Tool::checkFormat(QString(257, QLatin1Char('x'))), QStringLiteral("The format is longer than 256 characters."));
    QCOMPARE(Tool::checkFormat(QStringLiteral("Page ") + QChar(0x202E) + QStringLiteral("@")), QStringLiteral("The format has a character, which cannot be written: U+202E."));
    QCOMPARE(Tool::checkFormat(QStringLiteral("Page ") + QChar(0x0007)), QStringLiteral("The format has a character, which cannot be written: U+0007."));
    QCOMPARE(Tool::checkFormat(QStringLiteral("Page ") + QChar(0xD800) + QStringLiteral("@")), QStringLiteral("The format has a character, which cannot be written: U+D800."));
}

void DocumentToolPageNumbersTest::numberBounds()
{
    // 3999 = MMMCMXCIX is the largest Roman numeral (no letter above M); letters up to 2600 = 100 times "Z" (the bounds of
    // the page labels of the catalog); arabic numbers only bound the first number
    using Style = PDFPageLabel::NumberingStyle;
    QVERIFY(Tool::checkNumbers(Style::UppercaseRoman, 3999, 1).isEmpty());
    QVERIFY(Tool::checkNumbers(Style::UppercaseRoman, 3998, 2).isEmpty());
    QVERIFY(Tool::checkNumbers(Style::UppercaseRoman, 3999, 2).startsWith(QStringLiteral("Roman numerals go up to 3999 (MMMCMXCIX); the last page would get the number 4000.")));
    QVERIFY(Tool::checkNumbers(Style::LowercaseLetters, 1, 2600).isEmpty());
    QVERIFY(Tool::checkNumbers(Style::LowercaseLetters, 1, 2601).startsWith(QStringLiteral("Letters go up to the number 2600; the last page would get the number 2601.")));
    QCOMPARE(Tool::formatNumber(QStringLiteral("@"), Style::UppercaseLetters, 2600, 1), QString(100, QLatin1Char('Z')));
    QVERIFY(Tool::checkNumbers(Style::DecimalArabic, 3999, 100000).isEmpty());
    QCOMPARE(Tool::checkNumbers(Style::DecimalArabic, 0, 1), QStringLiteral("The first number can be 1 to 3999."));
    QCOMPARE(Tool::checkNumbers(Style::DecimalArabic, 4000, 1), QStringLiteral("The first number can be 1 to 3999."));
}

void DocumentToolPageNumbersTest::presetPositions()
{
    // A page of 360 x 504 pt (127 x 177.8 mm), the box 200 x 24 pt 12 mm from the edges it touches, the number centered
    // in it, 12 pt: the anchor is the center of the box - in the shown page (left, top) = (12 mm | the middle | the right
    // side minus 12 mm and the box, 12 mm | the bottom minus 12 mm and the box) - mapped to the page space y up; the
    // first glyph W / 2 left of it, the base line half of the cap height below it. The upper half: /Header, else /Footer.
    const PDFReal width = Helper::getWidth(QStringLiteral("Page 1 of 1"), 12.0);
    const PDFReal middle = Helper::getMiddle(12.0);
    const PDFReal d = Helper::DISTANCE;
    const struct
    {
        const char* position;
        PDFReal left;
        PDFReal top;
        const char* subtype;
    } presets[] = {
        { "top-left", d, d, "Header" },
        { "top-center", 80.0, d, "Header" },
        { "top-right", 360.0 - d - 200.0, d, "Header" },
        { "bottom-left", d, 504.0 - d - 24.0, "Footer" },
        { "bottom-center", 80.0, 504.0 - d - 24.0, "Footer" },
        { "bottom-right", 360.0 - d - 200.0, 504.0 - d - 24.0, "Footer" },
    };

    for (const auto& preset : presets)
    {
        const PDFDocumentPointer input = Helper::createDocument(1);
        const PDFDocumentToolResult result = Helper::run(input, Helper::parameters({ { QStringLiteral("position"), QString::fromLatin1(preset.position) } }));
        QVERIFY2(result.isSuccess(), qPrintable(result.message));

        const Helper::WrittenLine line = Helper::readLine(Helper::output(result), 0);
        QCOMPARE(line.text, QStringLiteral("Page 1 of 1"));
        const QPointF anchor(preset.left + 100.0, 504.0 - (preset.top + 12.0));
        QString message;
        QVERIFY2(Helper::isLine(line, Helper::expectedOrigin(anchor, 0.5, width, middle, 0), 0, &message), qPrintable(QString::fromLatin1(preset.position) + QStringLiteral(": ") + message));

        const QByteArray tokens = Helper::content(*Helper::output(result), 0);
        QCOMPARE(Helper::count(tokens, QByteArray("/Artifact << /Type /Pagination /Subtype /") + preset.subtype + QByteArray(" >> BDC")), 1);
    }
}

void DocumentToolPageNumbersTest::alignments()
{
    // Bottom center on 360 x 504 pt: the box spans 80 ... 280 pt; left - the line starts at 80, right - it ends at 280
    const PDFReal width = Helper::getWidth(QStringLiteral("Page 1 of 1"), 12.0);
    const PDFReal middle = Helper::getMiddle(12.0);
    const PDFReal baseLine = 504.0 - (504.0 - Helper::DISTANCE - 12.0) - middle;
    const std::pair<const char*, PDFReal> alignments[] = { { "left", 80.0 }, { "center", 180.0 - 0.5 * width }, { "right", 280.0 - width } };
    for (const auto& [alignment, x] : alignments)
    {
        const PDFDocumentToolResult result = Helper::run(Helper::createDocument(1), Helper::parameters({ { QStringLiteral("alignment"), QString::fromLatin1(alignment) } }));
        QVERIFY2(result.isSuccess(), qPrintable(result.message));
        QString message;
        QVERIFY2(Helper::isLine(Helper::readLine(Helper::output(result), 0), QPointF(x, baseLine), 0, &message), qPrintable(QString::fromLatin1(alignment) + QStringLiteral(": ") + message));
    }
}

void DocumentToolPageNumbersTest::rotations()
{
    // The media box 300 x 200 pt with /Rotate 0, 90, 180, 270: the visible page is 300 x 200 or 200 x 300 (Ws x Hs). The
    // center of the bottom-center box in the shown page is (Ws / 2, Hs - 12 mm - 12 pt), mapped to the page space by
    // hand for a page turned clockwise when displayed (Table 31): 0 (x, 200 - y), 90 (y, x), 180 (300 - x, y), 270
    // (300 - y, 200 - x). The line turns counterclockwise by the angle of /Rotate - upright for the reader. getPlacement
    // gives the same anchor, rotation and subtype the run writes.
    const PDFReal width = Helper::getWidth(QStringLiteral("Page 1 of 1"), 12.0);
    const PDFReal middle = Helper::getMiddle(12.0);
    for (const int rotation : { 0, 90, 180, 270 })
    {
        Helper::Page page;
        page.mediaBox = QRectF(0, 0, 300, 200);
        page.rotate = rotation;
        const PDFDocumentPointer input = Helper::createDocument({ page });
        const bool isTurned = rotation == 90 || rotation == 270;
        const QSizeF shown = isTurned ? QSizeF(200, 300) : QSizeF(300, 200);
        const QPointF center(shown.width() / 2.0, shown.height() - Helper::DISTANCE - 12.0);
        QPointF anchor;
        switch (rotation)
        {
            case 90:
                anchor = QPointF(center.y(), center.x());
                break;
            case 180:
                anchor = QPointF(300.0 - center.x(), center.y());
                break;
            case 270:
                anchor = QPointF(300.0 - center.y(), 200.0 - center.x());
                break;
            default:
                anchor = QPointF(center.x(), 200.0 - center.y());
                break;
        }

        const PDFDocumentToolPageNumberPlacement placement = Tool::getPlacement(input.data(), Helper::parameters(), 0);
        QVERIFY(placement.isValid);
        QVERIFY2(Helper::isNear(placement.anchor, anchor, 1e-6), qPrintable(Helper::describe(placement.anchor)));
        QCOMPARE(placement.line.rotation, rotation);
        QCOMPARE(placement.artifactSubtype, QByteArray("Footer"));
        QVERIFY(Helper::isNear(placement.anchorMM, center / Helper::POINTS_PER_MM, 1e-6));

        const PDFDocumentToolResult result = Helper::run(input, Helper::parameters());
        QVERIFY2(result.isSuccess(), qPrintable(result.message));
        QString message;
        QVERIFY2(Helper::isLine(Helper::readLine(Helper::output(result), 0), Helper::expectedOrigin(anchor, 0.5, width, middle, rotation), rotation, &message), qPrintable(message));
    }
}

void DocumentToolPageNumbersTest::cropBoxOffset()
{
    // The media box [0 0 400 400], the crop box [50 60 350 300]: the visible page is 300 x 240 pt with its top left
    // corner at (50, 300) of the page space. Bottom left, aligned left: the line starts 12 mm right of the left edge
    // of the crop box (x = 50 + 12 mm), the middle of the box is 12 mm + 12 pt above its bottom edge (y = 60 + ...).
    // A crop box larger than the media box is cut by it (14.11.2): [-100 -100 500 500] shows [0 0 400 400].
    const PDFReal middle = Helper::getMiddle(12.0);
    const QPointF bottomLeft[2] = { QPointF(50.0 + Helper::DISTANCE, 60.0 + Helper::DISTANCE + 12.0 - middle), QPointF(Helper::DISTANCE, Helper::DISTANCE + 12.0 - middle) };
    const QRectF cropBoxes[2] = { QRectF(QPointF(50, 60), QPointF(350, 300)), QRectF(QPointF(-100, -100), QPointF(500, 500)) };
    for (int i = 0; i < 2; ++i)
    {
        Helper::Page page;
        page.mediaBox = QRectF(0, 0, 400, 400);
        page.cropBox = cropBoxes[i];
        const PDFDocumentToolResult result = Helper::run(Helper::createDocument({ page }), Helper::parameters({ { QStringLiteral("position"), QStringLiteral("bottom-left") },
                                                                                                             { QStringLiteral("alignment"), QStringLiteral("left") } }));
        QVERIFY2(result.isSuccess(), qPrintable(result.message));
        QString message;
        QVERIFY2(Helper::isLine(Helper::readLine(Helper::output(result), 0), bottomLeft[i], 0, &message), qPrintable(message));
    }
}

void DocumentToolPageNumbersTest::userUnit()
{
    // /UserUnit 2 (14.11.2.1 ... Table 31: a unit is 2 / 72 inch): the media box [0 0 300 400] units is 600 x 800 pt of
    // paper. Bottom center: the anchor 300 pt / 2 = 150 units, 12 mm + 12 pt above the bottom = (12 mm + 12 pt) / 2
    // units; the 12 pt of the font are 6 units - the written size 6, the line 6-unit wide glyphs
    Helper::Page page;
    page.mediaBox = QRectF(0, 0, 300, 400);
    page.userUnit = 2.0;
    const PDFDocumentToolResult result = Helper::run(Helper::createDocument({ page }), Helper::parameters());
    QVERIFY2(result.isSuccess(), qPrintable(result.message));

    const Helper::WrittenLine line = Helper::readLine(Helper::output(result), 0);
    QCOMPARE(line.fontSize, 6.0);
    const PDFReal width = Helper::getWidth(QStringLiteral("Page 1 of 1"), 6.0);
    const QPointF anchor(150.0, 0.5 * (Helper::DISTANCE + 12.0));
    QString message;
    QVERIFY2(Helper::isLine(line, Helper::expectedOrigin(anchor, 0.5, width, Helper::getMiddle(6.0), 0), 0, &message), qPrintable(message));
}

void DocumentToolPageNumbersTest::userUnitOutsideRange()
{
    // A /UserUnit, which PDF4QT does not take (PDFPage::getEffectiveUserUnit: 0.1 ... 75000, else 1 - the page is shown
    // in points), gives the number of a page in points too: the media box [0 0 300 400] is 300 x 400 pt, the anchor of
    // bottom center (150, 12 mm + 12 pt), the written size 12 - the size and the place by the same unit; no page is
    // skipped for its user unit
    const PDFReal width = Helper::getWidth(QStringLiteral("Page 1 of 1"), 12.0);
    const QPointF anchor(150.0, Helper::DISTANCE + 12.0);
    for (const PDFReal userUnit : { 0.05, 0.0, -1.0, 1e300 })
    {
        Helper::Page page;
        page.mediaBox = QRectF(0, 0, 300, 400);
        page.userUnit = userUnit;
        const PDFDocumentToolResult result = Helper::run(Helper::createDocument({ page }), Helper::parameters());
        const QString context = QStringLiteral("/UserUnit %1").arg(userUnit);
        QVERIFY2(result.isSuccess(), qPrintable(context + QStringLiteral(": ") + result.message));
        QCOMPARE(result.data.value(QStringLiteral("numberedCount")).toInt(), 1);
        QVERIFY(result.renderingIssues.empty());

        const Helper::WrittenLine line = Helper::readLine(Helper::output(result), 0);
        QVERIFY2(std::abs(line.fontSize - 12.0) < 1e-9, qPrintable(context + QStringLiteral(": the size %1").arg(line.fontSize)));
        QString message;
        QVERIFY2(Helper::isLine(line, Helper::expectedOrigin(anchor, 0.5, width, Helper::getMiddle(12.0), 0), 0, &message), qPrintable(context + QStringLiteral(": ") + message));
    }
}

void DocumentToolPageNumbersTest::renderRotations()
{
    // The rendered page as it is shown (PDFRenderer: the media box turned clockwise by /Rotate) at 2 px per point: the
    // ink of "Page 1 of 1" (bottom left, aligned left, a box of 100 x 24 pt, which fits the 200 pt side) is inside the
    // box of the visible page - 12 mm from its left and bottom edges - begins at its left edge and is wider than high:
    // the number is upright for the reader (an upside-down line would start left of the box, a sideways one would be
    // higher than wide)
    constexpr PDFReal SCALE = 2.0;
    for (const int rotation : { 0, 90, 180, 270 })
    {
        Helper::Page page;
        page.mediaBox = QRectF(0, 0, 300, 200);
        page.rotate = rotation;
        const PDFDocumentToolResult result = Helper::run(Helper::createDocument({ page }), Helper::parameters({ { QStringLiteral("position"), QStringLiteral("bottom-left") },
                                                                                                             { QStringLiteral("alignment"), QStringLiteral("left") },
                                                                                                             { QStringLiteral("width"), 100.0 / Helper::POINTS_PER_MM } }));
        QVERIFY2(result.isSuccess(), qPrintable(result.message));
        QCOMPARE(result.data.value(QStringLiteral("movedCount")).toInt(), 0);

        const QImage image = Helper::render(*Helper::output(result), 0, SCALE);
        const QSizeF shown = (rotation == 90 || rotation == 270) ? QSizeF(200, 300) : QSizeF(300, 200);
        QCOMPARE(image.size(), (shown * SCALE).toSize());
        const QRectF box(Helper::DISTANCE * SCALE, (shown.height() - Helper::DISTANCE - 24.0) * SCALE, 100.0 * SCALE, 24.0 * SCALE);

        // The blue square of the page content is in a corner of the page space, far from the box: only the number is ink
        const QRect region = box.adjusted(-20, -20, 20, 20).toAlignedRect().intersected(image.rect());
        const QRect ink = Helper::findInk(image.copy(region));
        const QRectF inkOnPage = QRectF(ink).translated(region.topLeft());
        const QString message = QStringLiteral("rotation %1: ink %2 %3 %4 x %5, box %6 %7 %8 x %9").arg(rotation).arg(inkOnPage.left()).arg(inkOnPage.top()).arg(inkOnPage.width()).arg(inkOnPage.height())
                                    .arg(box.left()).arg(box.top()).arg(box.width()).arg(box.height());
        QVERIFY2(!ink.isEmpty(), qPrintable(message));
        QVERIFY2(box.adjusted(-1, -1, 1, 1).contains(inkOnPage), qPrintable(message));
        QVERIFY2(inkOnPage.left() >= box.left() - 1 && inkOnPage.left() <= box.left() + 4 * SCALE, qPrintable(message));
        QVERIFY2(inkOnPage.width() > 3 * inkOnPage.height(), qPrintable(message));
    }
}

void DocumentToolPageNumbersTest::customBoxNearestCorner()
{
    // The reference page 360 x 504 pt (127 x 177.8 mm), the custom box left 90 mm, top 160 mm, 30 x 8 mm: its center
    // (105, 164) is in the bottom right quadrant - 7 mm from the right edge, 9.8 mm from the bottom. Page 2, 504 x 720 pt
    // (177.8 x 254 mm): the same distances, the box at (140.8, 236.2). Page 3, 100 x 100 pt (35.28 mm): left would be
    // 35.28 - 37 < 0, the box is moved inside (left 0); the top 35.28 - 17.8 = 17.48 fits. Centered: the anchor is
    // the center of the box.
    Helper::Page reference;
    Helper::Page large;
    large.mediaBox = QRectF(0, 0, 504, 720);
    Helper::Page small;
    small.mediaBox = QRectF(0, 0, 100, 100);
    const PDFDocumentPointer input = Helper::createDocument({ reference, large, small });
    const QVariantMap parameters = Helper::parameters({ { QStringLiteral("position"), QStringLiteral("custom") }, { QStringLiteral("left"), 90.0 }, { QStringLiteral("top"), 160.0 },
                                                        { QStringLiteral("width"), 30.0 }, { QStringLiteral("height"), 8.0 } });

    const PDFReal smallSide = 100.0 / Helper::POINTS_PER_MM;
    const QRectF expectedBoxes[3] = { QRectF(90, 160, 30, 8), QRectF(140.8, 236.2, 30, 8), QRectF(0, smallSide - 9.8 - 8.0, 30, 8) };
    const PDFReal pageHeights[3] = { 504, 720, 100 };
    const PDFReal middle = Helper::getMiddle(12.0);
    const PDFDocumentToolResult result = Helper::run(input, parameters);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.data.value(QStringLiteral("movedCount")).toInt(), 1);
    for (int i = 0; i < 3; ++i)
    {
        const PDFDocumentToolPageNumberPlacement placement = Tool::getPlacement(input.data(), parameters, i);
        QVERIFY(placement.isValid);
        const QRectF& expected = expectedBoxes[i];
        QVERIFY2(Helper::isNear(placement.boxMM.topLeft(), expected.topLeft(), 1e-6), qPrintable(QStringLiteral("page %1: %2").arg(i + 1).arg(Helper::describe(placement.boxMM.topLeft()))));
        QCOMPARE(placement.isMovedInside, i == 2);

        const Helper::WrittenLine line = Helper::readLine(Helper::output(result), i);
        QCOMPARE(line.text, QStringLiteral("Page %1 of 3").arg(i + 1));
        const PDFReal width = Helper::getWidth(line.text, 12.0);
        const QPointF anchor(expected.center().x() * Helper::POINTS_PER_MM, pageHeights[i] - expected.center().y() * Helper::POINTS_PER_MM);
        QString message;
        QVERIFY2(Helper::isLine(line, Helper::expectedOrigin(anchor, 0.5, width, middle, 0), 0, &message), qPrintable(message));
    }

    // The other quadrants by the pure function: a top left box keeps its left and top, a center on the middle line
    // keeps the left / top side
    QCOMPARE(Tool::getCustomBox(QSizeF(200, 300), QSizeF(100, 100), QRectF(10, 10, 30, 8)), QRectF(10, 10, 30, 8));
    QCOMPARE(Tool::getCustomBox(QSizeF(200, 300), QSizeF(100, 100), QRectF(35, 46, 30, 8)), QRectF(35, 46, 30, 8));
    QCOMPARE(Tool::getCustomBox(QSizeF(200, 300), QSizeF(100, 100), QRectF(80, 10, 15, 8)), QRectF(180, 10, 15, 8));
    QCOMPARE(Tool::getCustomBox(QSizeF(200, 300), QSizeF(100, 100), QRectF(10, 80, 15, 8)), QRectF(10, 280, 15, 8));
}

void DocumentToolPageNumbersTest::boxLargerThanPage()
{
    // A box wider than the visible page is cut to the page, so the anchor of every alignment is on the page. A receipt
    // page 58 mm wide (58 x 72 / 25.4 pt), 504 pt high, the default box 200 x 24 pt (70.56 mm) at the bottom right: the
    // box is [0, 58 mm] wide, 12 mm + 24 pt above the bottom; right - the line ends at the right edge of the page, center
    // - its middle is the middle of the page, left - it starts at the left edge. Every such page is counted as moved.
    const PDFReal pageWidth = 58.0 * Helper::POINTS_PER_MM;
    const PDFReal width = Helper::getWidth(QStringLiteral("Page 1 of 1"), 12.0);
    const PDFReal baseLine = Helper::DISTANCE + 12.0 - Helper::getMiddle(12.0);
    const std::pair<const char*, PDFReal> alignments[] = { { "right", pageWidth - width }, { "center", 0.5 * (pageWidth - width) }, { "left", 0.0 } };
    for (const auto& [alignment, x] : alignments)
    {
        Helper::Page page;
        page.mediaBox = QRectF(0, 0, pageWidth, 504);
        const PDFDocumentPointer input = Helper::createDocument({ page });
        const QVariantMap parameters = Helper::parameters({ { QStringLiteral("position"), QStringLiteral("bottom-right") }, { QStringLiteral("alignment"), QString::fromLatin1(alignment) } });
        const PDFDocumentToolResult result = Helper::run(input, parameters);
        QVERIFY2(result.isSuccess(), qPrintable(result.message));
        QCOMPARE(result.data.value(QStringLiteral("movedCount")).toInt(), 1);

        const PDFDocumentToolPageNumberPlacement placement = Tool::getPlacement(input.data(), parameters, 0);
        QVERIFY(placement.isValid);
        QVERIFY(placement.isMovedInside);
        QVERIFY2(std::abs(placement.boxMM.left()) < 1e-9 && std::abs(placement.boxMM.width() - 58.0) < 1e-9, qPrintable(Helper::describe(placement.boxMM.topLeft())));
        QVERIFY(placement.anchorMM.x() >= 0.0 && placement.anchorMM.x() <= 58.0 + 1e-9);

        QString message;
        QVERIFY2(Helper::isLine(Helper::readLine(Helper::output(result), 0), QPointF(x, baseLine), 0, &message), qPrintable(QString::fromLatin1(alignment) + QStringLiteral(": ") + message));
    }

    // A custom box, which starts at 0 and is as wide as its reference page (100 mm), on a page 60 mm wide: its center is
    // on the middle line, so it keeps the left side; it is cut to 60 mm - moved, counted; aligned right, the line ends
    // at the right edge of that page (60 mm), its middle 24 mm below the top
    Helper::Page reference;
    reference.mediaBox = QRectF(0, 0, 100.0 * Helper::POINTS_PER_MM, 504);
    Helper::Page narrow;
    narrow.mediaBox = QRectF(0, 0, 60.0 * Helper::POINTS_PER_MM, 504);
    const PDFDocumentPointer input = Helper::createDocument({ reference, narrow });
    const QVariantMap parameters = Helper::parameters({ { QStringLiteral("position"), QStringLiteral("custom") }, { QStringLiteral("left"), 0.0 }, { QStringLiteral("top"), 20.0 },
                                                        { QStringLiteral("width"), 100.0 }, { QStringLiteral("height"), 8.0 }, { QStringLiteral("alignment"), QStringLiteral("right") } });
    const PDFDocumentToolResult result = Helper::run(input, parameters);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.data.value(QStringLiteral("movedCount")).toInt(), 1);
    QVERIFY(!Tool::getPlacement(input.data(), parameters, 0).isMovedInside);
    const PDFDocumentToolPageNumberPlacement placement = Tool::getPlacement(input.data(), parameters, 1);
    QVERIFY(placement.isMovedInside);
    QVERIFY2(Helper::isNear(placement.boxMM.topLeft(), QPointF(0, 20), 1e-9) && std::abs(placement.boxMM.width() - 60.0) < 1e-9, qPrintable(Helper::describe(placement.boxMM.bottomRight())));
    const Helper::WrittenLine line = Helper::readLine(Helper::output(result), 1);
    const QPointF anchor(60.0 * Helper::POINTS_PER_MM, 504.0 - 24.0 * Helper::POINTS_PER_MM);
    QString message;
    QVERIFY2(Helper::isLine(line, Helper::expectedOrigin(anchor, 1.0, Helper::getWidth(line.text, 12.0), Helper::getMiddle(12.0), 0), 0, &message), qPrintable(message));

    // The pure function: cut and moved, only moved, neither
    bool isMoved = false;
    QCOMPARE(Tool::getBoxInside(QSizeF(58, 177.8), QRectF(-12.5, 150, 70.5, 8.5), &isMoved), QRectF(0, 150, 58, 8.5));
    QVERIFY(isMoved);
    QCOMPARE(Tool::getBoxInside(QSizeF(60, 100), QRectF(0, 20, 100, 8), &isMoved), QRectF(0, 20, 60, 8));
    QVERIFY(isMoved);
    QCOMPARE(Tool::getBoxInside(QSizeF(60, 100), QRectF(40, 20, 30, 8), &isMoved), QRectF(30, 20, 30, 8));
    QVERIFY(isMoved);
    QCOMPARE(Tool::getBoxInside(QSizeF(60, 100), QRectF(10, 20, 30, 8), &isMoved), QRectF(10, 20, 30, 8));
    QVERIFY(!isMoved);
}

void DocumentToolPageNumbersTest::mirrorEvenPages()
{
    // Four pages 360 x 504 pt, bottom left, aligned left, mirrored: the odd pages (1, 3) start the line 12 mm from the
    // left edge; the even pages (2, 4) have the box mirrored about the middle (it ends 12 mm from the right edge) and
    // the alignment right - the line ends at 360 - 12 mm
    const PDFDocumentToolResult result = Helper::run(Helper::createDocument(4), Helper::parameters({ { QStringLiteral("position"), QStringLiteral("bottom-left") },
                                                                                                    { QStringLiteral("alignment"), QStringLiteral("left") },
                                                                                                    { QStringLiteral("mirror"), true } }));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    const PDFReal baseLine = Helper::DISTANCE + 12.0 - Helper::getMiddle(12.0);
    for (int i = 0; i < 4; ++i)
    {
        const Helper::WrittenLine line = Helper::readLine(Helper::output(result), i);
        const PDFReal width = Helper::getWidth(line.text, 12.0);
        const PDFReal x = (i % 2 == 0) ? Helper::DISTANCE : 360.0 - Helper::DISTANCE - width;
        QString message;
        QVERIFY2(Helper::isLine(line, QPointF(x, baseLine), 0, &message), qPrintable(QStringLiteral("page %1: ").arg(i + 1) + message));
    }

    // The pure function: the mirror of [12, 220] on a 127 mm wide page is [95, 115] wide 20
    QCOMPARE(Tool::getMirroredBox(QSizeF(127, 177.8), QRectF(12, 160, 20, 8)), QRectF(95, 160, 20, 8));
}

void DocumentToolPageNumbersTest::mirrorFollowsDocumentPage()
{
    // The mirror follows the page number of the DOCUMENT (the side of the sheet), not the position in the selection
    // nor the written number: five pages, the pages 2 - 5 numbered from 1, bottom left, aligned left, mirrored. The
    // pages 2 and 4 (even in the document; the 1st and the 3rd selected, "Page 1", "Page 3") are mirrored - the line ends
    // 12 mm from the right edge; the pages 3 and 5 start 12 mm from the left edge
    const PDFDocumentToolResult result = Helper::run(Helper::createDocument(5), Helper::parameters({ { QStringLiteral("pages"), QStringLiteral("2-5") },
                                                                                                    { QStringLiteral("position"), QStringLiteral("bottom-left") },
                                                                                                    { QStringLiteral("alignment"), QStringLiteral("left") },
                                                                                                    { QStringLiteral("mirror"), true } }));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    const PDFReal baseLine = Helper::DISTANCE + 12.0 - Helper::getMiddle(12.0);
    for (int i = 1; i < 5; ++i)
    {
        const Helper::WrittenLine line = Helper::readLine(Helper::output(result), i);
        QCOMPARE(line.text, QStringLiteral("Page %1 of 5").arg(i));
        const bool isEvenPage = (i + 1) % 2 == 0;
        const PDFReal x = isEvenPage ? 360.0 - Helper::DISTANCE - Helper::getWidth(line.text, 12.0) : Helper::DISTANCE;
        QString message;
        QVERIFY2(Helper::isLine(line, QPointF(x, baseLine), 0, &message), qPrintable(QStringLiteral("page %1: ").arg(i + 1) + message));
    }
    QCOMPARE(Helper::readLine(Helper::output(result), 0).textCount, 0);
}

void DocumentToolPageNumbersTest::capHeightSameOnEveryPage()
{
    // The middle of the number is half of ONE cap height above its base line on every page of a run: the cap
    // height of the face of the family (sCapHeight / unitsPerEm of "OS/2" of the test font file, read here), also when
    // the written font is a Type 3 font, whose /Ascent grows with its glyphs. "PDF4QT Test Variable" (the test font
    // with an "fvar" table) is written as a Type 3 font; the letters "a" and "b" of two pages (the style letters-lower,
    // the format "@") have different tops - both base lines are the same, 6 x the cap height below the anchor.
    QVERIFY(Fonts::registerVariableFamily());
    const QVariantMap parameters = Helper::parameters({ { QStringLiteral("fontFamily"), Fonts::getVariableFamily() }, { QStringLiteral("style"), QStringLiteral("letters-lower") },
                                                        { QStringLiteral("format"), QStringLiteral("@") }, { QStringLiteral("alignment"), QStringLiteral("left") },
                                                        { QStringLiteral("position"), QStringLiteral("bottom-left") } });
    const PDFDocumentToolResult result = Helper::run(Helper::createDocument(2), parameters);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));

    const PDFDocumentPointer output = Helper::output(result);
    const PDFReal baseLine = Helper::DISTANCE + 12.0 - Helper::getMiddle(12.0);
    for (int i = 0; i < 2; ++i)
    {
        const Helper::WrittenLine line = Helper::readLine(output, i);
        QCOMPARE(line.text, i == 0 ? QStringLiteral("a") : QStringLiteral("b"));
        QString message;
        QVERIFY2(Helper::isLine(line, QPointF(Helper::DISTANCE, baseLine), 0, &message), qPrintable(QStringLiteral("page %1: ").arg(i + 1) + message));

        // The written font is a Type 3 font (the case of the finding: /Ascent, not /CapHeight)
        const std::set<PDFObjectReference> fonts = Helper::getPageFonts(*output, i);
        QCOMPARE(fonts.size(), size_t(1));
        const PDFDictionary* font = Helper::dictionary(*output, PDFObject::createReference(*fonts.begin()));
        QVERIFY(font);
        QCOMPARE(font->get("Subtype"), PDFObject::createName("Type3"));
    }

    // The value of the run and of the preview (getPlacement): the cap height of the face
    const PDFReal capHeight = 2.0 * Helper::getMiddle(1.0);
    QVERIFY(std::abs(Tool::getCapHeight(Fonts::getVariableFamily()) - capHeight) < 1e-3);
    QVERIFY(std::abs(Tool::getCapHeight(Fonts::getEmbeddableFamily()) - capHeight) < 1e-3);
    const PDFDocumentToolPageNumberPlacement placement = Tool::getPlacement(Helper::createDocument(1).data(), Helper::parameters(), 0);
    QVERIFY(std::abs(placement.line.capHeight - capHeight) < 1e-3);
}

void DocumentToolPageNumbersTest::artifactUntagged()
{
    // Decision 3 in a document without tags: the number is an artifact, the document gets no structure tree and no
    // /MarkInfo
    const PDFDocumentPointer input = Helper::createDocument(1);
    QVERIFY(!Helper::catalog(*input)->hasKey("StructTreeRoot"));
    const PDFDocumentToolResult result = Helper::run(input, Helper::parameters());
    QVERIFY2(result.isSuccess(), qPrintable(result.message));

    const PDFDocumentPointer output = Helper::output(result);
    const QByteArray tokens = Helper::content(*output, 0);
    const qsizetype artifact = tokens.indexOf("/Artifact << /Type /Pagination /Subtype /Footer >> BDC");
    const qsizetype text = tokens.indexOf("BT", artifact);
    const qsizetype end = tokens.indexOf("EMC", text);
    QVERIFY2(artifact > 0 && text > artifact && end > text, tokens.constData());
    QVERIFY(!Helper::catalog(*output)->hasKey("StructTreeRoot"));
    QVERIFY(!Helper::catalog(*output)->hasKey("MarkInfo"));
}

void DocumentToolPageNumbersTest::artifactTagged()
{
    // A tagged document (Document - P with the MCID 0): the number at the top is an artifact /Header; the structure tree
    // keeps its root, the kids of Document and the parent tree (an artifact is no content of an element, 14.8.2.2)
    std::vector<PDFObjectReference> elements;
    const PDFDocumentPointer input(new PDFDocument(Documents::createAppenderTaggedDocument(&elements)));
    const PDFObject rootBefore = Helper::catalog(*input)->get("StructTreeRoot");
    const PDFDocumentToolResult result = Helper::run(input, Helper::parameters({ { QStringLiteral("position"), QStringLiteral("top-right") } }));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));

    const PDFDocumentPointer output = Helper::output(result);
    const QByteArray tokens = Helper::content(*output, 0);
    QCOMPARE(Helper::count(tokens, QByteArray("/Artifact << /Type /Pagination /Subtype /Header >> BDC")), 1);
    QCOMPARE(Helper::count(tokens, QByteArray("/P << /MCID 0 >> BDC")), 1);
    QCOMPARE(Helper::catalog(*output)->get("StructTreeRoot"), rootBefore);
    const PDFDictionary* document = Helper::dictionary(*output, PDFObject::createReference(elements.front()));
    QVERIFY(document);
    const PDFObject& kids = output->getObject(document->get("K"));
    QVERIFY(kids.isArray());
    QCOMPARE(kids.getArray()->getCount(), size_t(1));
    QCOMPARE(kids.getArray()->getItem(0), PDFObject::createReference(elements.back()));
}

void DocumentToolPageNumbersTest::unreadableStructureTree()
{
    // /StructTreeRoot, which is no dictionary (ISO 32000-2, 7.7.2, Table 29: the structure tree root dictionary, 14.7.2;
    // here an integer): the tags cannot be read, so
    // no number can be marked as an artifact (MarkArtifact reads the tags). A number without the marking would be real
    // content outside of the structure of a tagged document (14.8.2.2.1) - the run fails ONCE with the reason
    // before any page, not with a skipped page for every page; nothing is written
    const PDFDocumentPointer input = Helper::createDocument(std::vector<Helper::Page>(3), [](PDFDocumentBuilder* builder, const std::vector<PDFObjectReference>&)
    {
        builder->mergeTo(builder->getCatalogReference(), Documents::createDictionaryObject({ { "StructTreeRoot", PDFObject::createInteger(5) } }));
    });
    QCOMPARE(Helper::catalog(*input)->get("StructTreeRoot"), PDFObject::createInteger(5));

    const PDFDocumentToolResult result = Helper::run(input, Helper::parameters());
    QCOMPARE(result.status, PDFDocumentToolResultStatus::Failed);
    QCOMPARE(result.message, QStringLiteral("The tags of the document cannot be read, so the numbers cannot be marked as page artifacts. No page was numbered."));
    QVERIFY(result.documents.empty());
    QVERIFY(result.renderingIssues.empty());

    // A readable tree is no reason (artifactTagged), nor a document without one (artifactUntagged)
    QVERIFY(Helper::run(Helper::createDocument(1), Helper::parameters()).isSuccess());

    // A root, which is an empty dictionary (no /K, no /ParentTree - every entry of Table 355, 14.7.2 is optional but
    // /Type): a readable tree without elements. Both pages get their number as an artifact /Footer (decision 3, the
    // default position is at the bottom), the root stays the same object
    PDFObjectReference emptyRoot;
    const PDFDocumentPointer emptyTree = Helper::createDocument(std::vector<Helper::Page>(2), [&emptyRoot](PDFDocumentBuilder* builder, const std::vector<PDFObjectReference>&)
    {
        emptyRoot = builder->addObject(Documents::createDictionaryObject({}));
        builder->mergeTo(builder->getCatalogReference(), Documents::createDictionaryObject({ { "StructTreeRoot", PDFObject::createReference(emptyRoot) } }));
    });
    const PDFDocumentToolResult emptyResult = Helper::run(emptyTree, Helper::parameters());
    QVERIFY2(emptyResult.isSuccess(), qPrintable(emptyResult.message));
    QCOMPARE(emptyResult.data.value(QStringLiteral("numberedCount")).toInt(), 2);
    const PDFDocumentPointer emptyOutput = Helper::output(emptyResult);
    for (PDFInteger pageIndex : { PDFInteger(0), PDFInteger(1) })
    {
        QCOMPARE(Helper::count(Helper::content(*emptyOutput, pageIndex), QByteArray("/Artifact << /Type /Pagination /Subtype /Footer >> BDC")), 1);
    }
    QCOMPARE(Helper::catalog(*emptyOutput)->get("StructTreeRoot"), PDFObject::createReference(emptyRoot));
}

void DocumentToolPageNumbersTest::batchesOf600Pages()
{
    // 600 pages in batches of 256 (the appender's largest batch): 3 batches - 256, 256, 88 pages. A batch writes its own
    // subset of the font (contract 7: every flush destroys the session with its fonts), so the result has 3 font programs
    // and the pages of one batch name one font: pages 1 - 256 the first, 257 - 512 the second, 513 - 600 the third.
    // Every page has its number; the input document is unchanged.
    const PDFDocumentPointer input = Helper::createDocument(600);
    const size_t objectCount = input->getStorage().getObjects().size();
    const QByteArray firstContent = Helper::content(*input, 0);

    const PDFDocumentToolResult result = Helper::run(input, Helper::parameters());
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.data.value(QStringLiteral("numberedCount")).toInt(), 600);
    QCOMPARE(result.data.value(QStringLiteral("firstText")).toString(), QStringLiteral("Page 1 of 600"));
    QCOMPARE(result.data.value(QStringLiteral("lastText")).toString(), QStringLiteral("Page 600 of 600"));

    const PDFDocumentPointer output = Helper::output(result);
    QCOMPARE(Helper::getFontPrograms(*output).size(), size_t(3));
    std::vector<std::set<PDFObjectReference>> batchFonts(3);
    for (PDFInteger i = 0; i < 600; ++i)
    {
        const std::set<PDFObjectReference> fonts = Helper::getPageFonts(*output, i);
        QCOMPARE(fonts.size(), size_t(1));
        batchFonts[size_t(i / 256)].insert(fonts.cbegin(), fonts.cend());
    }
    std::set<PDFObjectReference> allFonts;
    for (const std::set<PDFObjectReference>& fonts : batchFonts)
    {
        QCOMPARE(fonts.size(), size_t(1));
        allFonts.insert(fonts.cbegin(), fonts.cend());
    }
    QCOMPARE(allFonts.size(), size_t(3));
    QCOMPARE(Helper::readLine(output, 599).text, QStringLiteral("Page 600 of 600"));
    QCOMPARE(Helper::readLine(output, 256).text, QStringLiteral("Page 257 of 600"));

    QCOMPARE(input->getStorage().getObjects().size(), objectCount);
    QCOMPARE(Helper::content(*input, 0), firstContent);
    QVERIFY(Helper::getPageFonts(*input, 0).empty());
}

void DocumentToolPageNumbersTest::stopBetweenPages()
{
    // The control is canceled after the third page: the run stops (Stopped, no document); the input is unchanged
    const PDFDocumentPointer input = Helper::createDocument(10);
    const size_t objectCount = input->getStorage().getObjects().size();
    DocumentToolPageNumbersTestControl control;
    DocumentToolPageNumbersTestStopper stopper(&control, 3);
    const PDFDocumentToolResult result = Helper::run(input, Helper::parameters(), &control, &stopper);
    QCOMPARE(result.status, PDFDocumentToolResultStatus::Stopped);
    QVERIFY(result.documents.empty());
    QCOMPARE(stopper.steps.load(), 3);
    QCOMPARE(input->getStorage().getObjects().size(), objectCount);
}

void DocumentToolPageNumbersTest::stopInsideAppender()
{
    // A stop, which only the appender sees, is Stopped (never Failed, never a skipped page), no document. The control
    // answers "canceled" once: (1) at its 2nd call - the 1st is the question of the tool before the first page, the 2nd
    // the question of the appender before it loads the page (PDFContentAppender::ensurePage); (2) at the first call after
    // the last page - inside of the write of the batch (PDFContentAppender::finish, the document writer). A later
    // question gets false, so only the canceled appender (its empty text) can say Stopped.
    const Tool tool;
    const PDFDocumentPointer input = Helper::createDocument(3);
    const size_t objectCount = input->getStorage().getObjects().size();

    DocumentToolPageNumbersOneShotControl loadControl;
    loadControl.cancelAt = 2;
    const PDFDocumentToolResult loadResult = tool.execute(Helper::createContext(input), Helper::parameters(), &loadControl, nullptr);
    QVERIFY(loadControl.isFired);
    // Exactly two questions: the tool's before the first page and the appender's before the page load (canceled); the
    // empty text of the canceled add decides Stopped without a third question. Another question before the load
    // would move the cancel to it (the count fails loudly then)
    QCOMPARE(loadControl.calls.load(), 2);
    QCOMPARE(loadResult.status, PDFDocumentToolResultStatus::Stopped);
    QVERIFY(loadResult.documents.empty());
    QVERIFY(loadResult.renderingIssues.empty());

    DocumentToolPageNumbersOneShotControl writeControl;
    DocumentToolPageNumbersArmingProgress progress(&writeControl, 3);
    const PDFDocumentToolResult writeResult = tool.execute(Helper::createContext(input), Helper::parameters(), &writeControl, &progress);
    QVERIFY(writeControl.isFired);
    // The cancel came between the arming (after the last page) and the finish of the progress, which the tool calls
    // right after PDFContentAppender::finish: inside of the write, not by a question of the tool before it
    QVERIFY(progress.isFinished);
    QVERIFY(progress.isFiredAtFinish);
    QCOMPARE(writeResult.status, PDFDocumentToolResultStatus::Stopped);
    QVERIFY(writeResult.documents.empty());
    QCOMPARE(input->getStorage().getObjects().size(), objectCount);
}

void DocumentToolPageNumbersTest::skippedPageKeepsItsNumber()
{
    // Five pages, the 2nd and the 5th cannot be changed (their content streams cannot be decoded): the run succeeds with
    // the pages 1, 3 and 4; the pages 2 and 5 are reported beside the result with the reasons of the appender, the fact
    // names them once ("2 pages · 2, 5", the form of the facts of Remove Pages), and the number of the page 2 is not
    // given to the page 3 ("Page 3 of 5")
    Helper::Page broken;
    broken.isContentBroken = true;
    const PDFDocumentPointer input = Helper::createDocument({ Helper::Page(), broken, Helper::Page(), Helper::Page(), broken });
    const PDFDocumentToolResult result = Helper::run(input, Helper::parameters());
    QVERIFY2(result.isSuccess(), qPrintable(result.message));

    QCOMPARE(result.data.value(QStringLiteral("numberedCount")).toInt(), 3);
    QCOMPARE(result.data.value(QStringLiteral("numberedPages")).toArray(), QJsonArray({ 1, 3, 4 }));
    QCOMPARE(result.data.value(QStringLiteral("skippedPages")).toArray(), QJsonArray({ 2, 5 }));
    QCOMPARE(result.renderingIssues.size(), size_t(2));
    QCOMPARE(result.renderingIssues.front().pageIndex, PDFInteger(1));
    QCOMPARE(result.renderingIssues.front().message, QStringLiteral("The content of the page 2 cannot be changed."));
    QCOMPARE(result.renderingIssues.back().pageIndex, PDFInteger(4));
    QCOMPARE(result.renderingIssues.back().message, QStringLiteral("The content of the page 5 cannot be changed."));
    QCOMPARE(Helper::readLine(Helper::output(result), 2).text, QStringLiteral("Page 3 of 5"));
    QCOMPARE(result.data.value(QStringLiteral("lastText")).toString(), QStringLiteral("Page 4 of 5"));

    QStringList skippedFacts;
    for (const PDFDocumentToolFact& fact : result.facts)
    {
        if (fact.id == QLatin1String("skipped"))
        {
            skippedFacts << fact.value;
        }
    }
    QCOMPARE(skippedFacts, QStringList({ QStringLiteral("2 pages · 2, 5") }));

    // One skipped page: the page once (no reason repeating it)
    const PDFDocumentToolResult one = Helper::run(Helper::createDocument({ Helper::Page(), broken }), Helper::parameters());
    QVERIFY2(one.isSuccess(), qPrintable(one.message));
    bool hasFact = false;
    for (const PDFDocumentToolFact& fact : one.facts)
    {
        hasFact = hasFact || (fact.id == QLatin1String("skipped") && fact.value == QStringLiteral("1 pages · 2"));
    }
    QVERIFY(hasFact);
}

void DocumentToolPageNumbersTest::noPageNumbered()
{
    // No page can be changed: Failed with the reasons of the pages
    Helper::Page broken;
    broken.isContentBroken = true;
    const PDFDocumentToolResult result = Helper::run(Helper::createDocument({ broken }), Helper::parameters());
    QCOMPARE(result.status, PDFDocumentToolResultStatus::Failed);
    QCOMPARE(result.message, QStringLiteral("No page was numbered. Page 1: The content of the page 1 cannot be changed."));
    QVERIFY(result.documents.empty());
}

void DocumentToolPageNumbersTest::validationFormat()
{
    // The validation names the parameter format with the reason of checkFormat; a run with it fails before any page
    const Tool tool;
    const PDFDocumentToolContext context = Helper::createContext(Helper::createDocument(1));
    const std::pair<QString, QString> cases[] = {
        { QStringLiteral("  "), QStringLiteral("Type the format of the numbers.") },
        { QStringLiteral("Page\n@"), QStringLiteral("The format must be one line.") },
        { QString(257, QLatin1Char('@')), QStringLiteral("The format is longer than 256 characters.") },
        { QStringLiteral("Page ") + QChar(0x202E) + QStringLiteral("@"), QStringLiteral("The format has a character, which cannot be written: U+202E.") },
    };
    for (const auto& [format, reason] : cases)
    {
        const std::vector<PDFDocumentToolParameterError> errors = tool.validate(context, Helper::parameters({ { QStringLiteral("format"), format } }));
        QCOMPARE(errors.size(), size_t(1));
        QCOMPARE(errors.front().parameter, QStringLiteral("format"));
        QCOMPARE(errors.front().message, reason);
    }
    QVERIFY(tool.validate(context, Helper::parameters()).empty());

    const PDFDocumentToolResult result = Helper::run(Helper::createDocument(1), Helper::parameters({ { QStringLiteral("format"), QStringLiteral("Page\n@") } }));
    QCOMPARE(result.status, PDFDocumentToolResultStatus::Failed);
    QVERIFY2(result.message.contains(QStringLiteral("The format must be one line.")), qPrintable(result.message));
}

void DocumentToolPageNumbersTest::validationFirstNumber()
{
    // firstNumber 1 ... 3999 (the definition): 0 and 4000 fail by checkNumbers on the parameter firstNumber with the
    // bounds; 3999 in arabic numbers two pages 3999 and 4000; in Roman numerals the second page would be 4000 - refused
    // with the reason, 3998 gives MMMCMXCIX on the second page
    const Tool tool;
    const PDFDocumentToolContext context = Helper::createContext(Helper::createDocument(1));
    for (const int firstNumber : { 0, 4000 })
    {
        const std::vector<PDFDocumentToolParameterError> errors = tool.validate(context, Helper::parameters({ { QStringLiteral("firstNumber"), firstNumber } }));
        QCOMPARE(errors.size(), size_t(1));
        QCOMPARE(errors.front().parameter, QStringLiteral("firstNumber"));
        QCOMPARE(errors.front().message, QStringLiteral("The first number can be 1 to 3999."));
        const PDFDocumentToolResult result = Helper::run(Helper::createDocument(1), Helper::parameters({ { QStringLiteral("firstNumber"), firstNumber } }));
        // A checked run refuses the value already by the bounds of the definition (the normalization of the parameters)
        QCOMPARE(result.status, PDFDocumentToolResultStatus::Failed);
        QVERIFY2(result.message.contains(QStringLiteral("First number: the value must be between 1 and 3999.")), qPrintable(result.message));
    }

    const PDFDocumentToolResult arabic = Helper::run(Helper::createDocument(2), Helper::parameters({ { QStringLiteral("firstNumber"), 3999 }, { QStringLiteral("format"), QStringLiteral("@") } }));
    QVERIFY2(arabic.isSuccess(), qPrintable(arabic.message));
    QCOMPARE(arabic.data.value(QStringLiteral("lastText")).toString(), QStringLiteral("4000"));

    const PDFDocumentToolResult roman = Helper::run(Helper::createDocument(2), Helper::parameters({ { QStringLiteral("firstNumber"), 3999 }, { QStringLiteral("style"), QStringLiteral("roman-upper") } }));
    QCOMPARE(roman.status, PDFDocumentToolResultStatus::Failed);
    QVERIFY2(roman.message.contains(QStringLiteral("Roman numerals go up to 3999")), qPrintable(roman.message));

    const PDFDocumentToolResult romanLast = Helper::run(Helper::createDocument(2), Helper::parameters({ { QStringLiteral("firstNumber"), 3998 }, { QStringLiteral("style"), QStringLiteral("roman-upper") },
                                                                                                       { QStringLiteral("format"), QStringLiteral("@") } }));
    QVERIFY2(romanLast.isSuccess(), qPrintable(romanLast.message));
    QCOMPARE(romanLast.data.value(QStringLiteral("lastText")).toString(), QStringLiteral("MMMCMXCIX"));
}

void DocumentToolPageNumbersTest::validationCustomBox()
{
    // A custom box, which leaves the reference page 360 x 504 pt (127 mm wide): left 120 mm + width 30 mm ends 23 mm
    // outside; the error is the one of the width (as Crop Pages); a preset with the same width is moved inside instead
    const QVariantMap parameters = Helper::parameters({ { QStringLiteral("position"), QStringLiteral("custom") }, { QStringLiteral("left"), 120.0 }, { QStringLiteral("top"), 20.0 },
                                                        { QStringLiteral("width"), 30.0 }, { QStringLiteral("height"), 8.0 } });
    const Tool tool;
    const std::vector<PDFDocumentToolParameterError> errors = tool.validate(Helper::createContext(Helper::createDocument(1)), parameters);
    QCOMPARE(errors.size(), size_t(1));
    QCOMPARE(errors.front().parameter, QStringLiteral("width"));
    QCOMPARE(errors.front().message, QStringLiteral("Left 120 mm + width 30 mm ends 23 mm outside the 127 mm wide page. The width can be 7 mm at most."));

    const PDFDocumentToolResult preset = Helper::run(Helper::createDocument(1), Helper::parameters({ { QStringLiteral("width"), 200.0 } }));
    QVERIFY2(preset.isSuccess(), qPrintable(preset.message));
    QCOMPARE(preset.data.value(QStringLiteral("movedCount")).toInt(), 1);
}

void DocumentToolPageNumbersTest::validationCharacterWithoutFont()
{
    // U+50000 (a code point of the plane 5, which Unicode assigns to no character - so no font of any machine maps it;
    // a noncharacter would be refused by checkFormat before) has no font: refused by the validation (the earliest honest
    // place - the provider is asked without a session), the parameter format, the character named
    const Tool tool;
    const QString format = QStringLiteral("Page @ ") + QString::fromUcs4(U"\U00050000");
    QVERIFY(Tool::checkFormat(format).isEmpty());
    const std::vector<PDFDocumentToolParameterError> errors = tool.validate(Helper::createContext(Helper::createDocument(1)), Helper::parameters({ { QStringLiteral("format"), format } }));
    QCOMPARE(errors.size(), size_t(1));
    QCOMPARE(errors.front().parameter, QStringLiteral("format"));
    QVERIFY2(errors.front().message.startsWith(QStringLiteral("No font of the system can write the character")) && errors.front().message.contains(QStringLiteral("U+50000")),
             qPrintable(errors.front().message));
    // The default format in the test family: every character has its font
    const PDFDocumentPointer document = Helper::createDocument(1);
    QCOMPARE(Tool::findCharacterWithoutFont(document.data(), Tool::getSettings(Helper::parameters())), char32_t(0));
}

void DocumentToolPageNumbersTest::unknownFamily()
{
    // A family the system does not have is replaced by a similar font and said (as AddText of Edit Content): the run
    // succeeds, the data name the family, a step warns. The substitute is made the test family (QFont::insertSubstitution),
    // so the row does not depend on the fonts of the machine: the line has the widths of the test family, read from its
    // font file
    const QString family = QStringLiteral("PDF4QT Family Which Does Not Exist");
    QVERIFY(!QFontDatabase::hasFamily(family));
    QFont::insertSubstitution(family, Fonts::getEmbeddableFamily());
    const PDFDocumentToolResult result = Helper::run(Helper::createDocument(1), Helper::parameters({ { QStringLiteral("fontFamily"), family } }));
    QFont::removeSubstitutions(family);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.data.value(QStringLiteral("fontNotInstalled")).toString(), family);
    QCOMPARE(result.steps.size(), size_t(1));
    QCOMPARE(result.steps.front().state, PDFDocumentToolStep::State::Warning);
    const Helper::WrittenLine line = Helper::readLine(Helper::output(result), 0);
    QCOMPARE(line.text, QStringLiteral("Page 1 of 1"));
    const QPointF anchor(180.0, Helper::DISTANCE + 12.0);
    QString message;
    QVERIFY2(Helper::isLine(line, Helper::expectedOrigin(anchor, 0.5, Helper::getWidth(line.text, 12.0), Helper::getMiddle(12.0), 0), 0, &message), qPrintable(message));

    // The test family is installed: no warning
    const PDFDocumentToolResult installed = Helper::run(Helper::createDocument(1), Helper::parameters());
    QVERIFY(!installed.data.contains(QStringLiteral("fontNotInstalled")));
    QVERIFY(installed.steps.empty());
}

void DocumentToolPageNumbersTest::pageLabelsUnchanged()
{
    // Decision 6: /PageLabels (lowercase Roman from the page 1, 12.4.2) stay as they are, the numbers are the tool's own
    const PDFDocumentPointer input = Helper::createDocument(std::vector<Helper::Page>(2), [](PDFDocumentBuilder* builder, const std::vector<PDFObjectReference>&)
    {
        PDFObject labels = Documents::createDictionaryObject({ { "Nums", Documents::createArrayObject({ PDFObject::createInteger(0), Documents::createDictionaryObject({ { "S", PDFObject::createName("r") } }) }) } });
        builder->mergeTo(builder->getCatalogReference(), Documents::createDictionaryObject({ { "PageLabels", std::move(labels) } }));
    });
    const PDFObject labelsBefore = Helper::catalog(*input)->get("PageLabels");
    QVERIFY(!labelsBefore.isNull());

    const PDFDocumentToolResult result = Helper::run(input, Helper::parameters());
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    const PDFDocumentPointer output = Helper::output(result);
    QCOMPARE(Helper::catalog(*output)->get("PageLabels"), labelsBefore);
    QCOMPARE(Helper::readLine(output, 1).text, QStringLiteral("Page 2 of 2"));
}

void DocumentToolPageNumbersTest::givenParameters()
{
    // MCP: a value, which the given position would ignore, is an error naming what to set
    const Tool tool;
    const std::vector<PDFDocumentToolParameterError> presetErrors = tool.checkGivenParameters({ { QStringLiteral("left"), 10.0 }, { QStringLiteral("distance"), 5.0 } });
    QCOMPARE(presetErrors.size(), size_t(1));
    QCOMPARE(presetErrors.front().parameter, QStringLiteral("left"));
    const std::vector<PDFDocumentToolParameterError> customErrors = tool.checkGivenParameters({ { QStringLiteral("position"), QStringLiteral("custom") }, { QStringLiteral("distance"), 5.0 },
                                                                                              { QStringLiteral("left"), 10.0 }, { QStringLiteral("top"), 10.0 } });
    QCOMPARE(customErrors.size(), size_t(1));
    QCOMPARE(customErrors.front().parameter, QStringLiteral("distance"));
}

void DocumentToolPageNumbersTest::factsInDefaultLocale()
{
    // The numbers of the facts are shown in the panels, so they follow the default locale of the process - the language
    // of the interface, which the application makes the default (PDFAppLocale, owner O17; Crop Pages formats its facts
    // the same way); the written number never does (decision 2). German: the box of 1000 x 24 pt is "1.000 × 24 pt",
    // the size 12.5 pt "12,5 pt"; the text in the document is "Page 1 of 1" all the same
    const DocumentToolPageNumbersLocaleGuard guard(QLocale(QLocale::German, QLocale::Germany));
    Helper::Page page;
    page.mediaBox = QRectF(0, 0, 1200, 504);
    const PDFDocumentToolResult result = Helper::run(Helper::createDocument({ page }), Helper::parameters({ { QStringLiteral("width"), 1000.0 / Helper::POINTS_PER_MM },
                                                                                                          { QStringLiteral("fontSize"), 12.5 } }));
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    std::map<QString, QString> facts;
    for (const PDFDocumentToolFact& fact : result.facts)
    {
        facts[fact.id] = fact.value;
    }
    QCOMPARE(facts[QStringLiteral("position")], QStringLiteral("Bottom center · 1.000 × 24 pt"));
    QCOMPARE(facts[QStringLiteral("font")], QStringLiteral("%1 12,5 pt, black").arg(Fonts::getEmbeddableFamily()));
    QCOMPARE(facts[QStringLiteral("format")], QStringLiteral("Page 1 of 1"));
    QCOMPARE(Helper::readLine(Helper::output(result), 0).text, QStringLiteral("Page 1 of 1"));
}

void DocumentToolPageNumbersTest::certifiedDocument()
{
    // A certified document (ISO 32000-2, 12.8.2.2: /Perms /DocMDP refers to a signature with the transform method DocMDP;
    // /P 2 allows form filling and signing). No level allows a change of the content of a page (Table 257): the
    // certification is removed, the result can only be saved as a copy (decision 5, as Edit Content) - the data
    // "certified" and "certificationRemoved" true, "signatureImpact" "lost-copy-only", the output has the number and no
    // /DocMDP
    PDFDocumentBuilder documentBuilder;
    const PDFObjectReference pageReference = documentBuilder.appendPage(QRectF(0, 0, 360, 504));
    documentBuilder.mergeTo(pageReference, Documents::createDictionaryObject({ { "Contents", Documents::addStreamObject(&documentBuilder, Documents::DictionaryEntries(), Documents::appenderPageContent()) } }));
    const PDFObject transformParameters = Documents::createDictionaryObject({ { "Type", PDFObject::createName("TransformParams") }, { "P", PDFObject::createInteger(2) }, { "V", PDFObject::createName("1.2") } });
    const PDFObject signatureReference = Documents::createDictionaryObject({ { "Type", PDFObject::createName("SigRef") }, { "TransformMethod", PDFObject::createName("DocMDP") }, { "TransformParams", transformParameters } });
    const PDFObject signature = Documents::addObject(&documentBuilder, Documents::createDictionaryObject({ { "Type", PDFObject::createName("Sig") },
                                                                                                         { "Filter", PDFObject::createName("Adobe.PPKLite") },
                                                                                                         { "SubFilter", PDFObject::createName("adbe.pkcs7.detached") },
                                                                                                         { "ByteRange", Documents::createIntegerArrayObject({ 0, 0, 0, 0 }) },
                                                                                                         { "Contents", PDFObject::createString(QByteArray(1, '\0')) },
                                                                                                         { "Reference", Documents::createArrayObject({ signatureReference }) } }));
    const PDFObject field = Documents::addObject(&documentBuilder, Documents::createDictionaryObject({ { "Type", PDFObject::createName("Annot") },
                                                                                                     { "Subtype", PDFObject::createName("Widget") },
                                                                                                     { "FT", PDFObject::createName("Sig") },
                                                                                                     { "T", PDFObject::createString("cert") },
                                                                                                     { "Rect", Documents::createIntegerArrayObject({ 0, 0, 0, 0 }) },
                                                                                                     { "P", PDFObject::createReference(pageReference) },
                                                                                                     { "V", signature } }));
    documentBuilder.mergeTo(pageReference, Documents::createDictionaryObject({ { "Annots", Documents::createArrayObject({ field }) } }));
    documentBuilder.mergeTo(documentBuilder.getCatalogReference(), Documents::createDictionaryObject({ { "AcroForm", Documents::createDictionaryObject({ { "Fields", Documents::createArrayObject({ field }) }, { "SigFlags", PDFObject::createInteger(3) } }) },
                                                                                                         { "Perms", Documents::createDictionaryObject({ { "DocMDP", signature } }) } }));
    const PDFDocumentPointer input(new PDFDocument(documentBuilder.build()));

    const PDFDocumentToolResult result = Helper::run(input, Helper::parameters());
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.data.value(QStringLiteral("certified")), QJsonValue(true));
    QCOMPARE(result.data.value(QStringLiteral("certificationRemoved")), QJsonValue(true));
    QCOMPARE(result.data.value(QStringLiteral("signatureImpact")).toString(), QStringLiteral("lost-copy-only"));
    QCOMPARE(result.data.value(QStringLiteral("signatureCount")).toInt(-1), 1);

    const PDFDocumentPointer output = Helper::output(result);
    QVERIFY(output);
    QCOMPARE(Helper::readLine(output, 0).text, QStringLiteral("Page 1 of 1"));
    const PDFDictionary* permissions = Helper::dictionary(*output, Helper::catalog(*output)->get("Perms"));
    QVERIFY(!permissions || !permissions->hasKey("DocMDP"));

    // The input keeps its certification (documents are immutable)
    const PDFDictionary* inputPermissions = Helper::dictionary(*input, Helper::catalog(*input)->get("Perms"));
    QVERIFY(inputPermissions && inputPermissions->hasKey("DocMDP"));
}

void DocumentToolPageNumbersTest::catalogData()
{
    // Decision 5: as Edit Content - Keep in this tab, a signed document saved incrementally, the permission to modify
    // (Table 22, bit 4), a change of the pages (a certified document is only copied, Table 257)
    const Tool tool;
    QCOMPARE(tool.getId(), QStringLiteral("edit.page-numbers"));
    QVERIFY(tool.getInfo());
    QCOMPARE(tool.getPreselectedResult(QVariantMap()), PDFDocumentToolPreselectedResult::Keep);
    QCOMPARE(tool.getSignatureImpact(QVariantMap()), PDFDocumentToolSignatureImpact::IncrementalSave);
    QCOMPARE(tool.getRequiredPermissions(QVariantMap()), std::vector<PDFSecurityHandler::Permission>({ PDFSecurityHandler::Permission::Modify }));
    QVERIFY(tool.isPageChange(QVariantMap()));
    QVERIFY(PDFDocumentToolParameters::isValid(tool.getParameters()));

    // A plain document: certified false, the signatures counted
    const PDFDocumentToolResult result = Helper::run(Helper::createDocument(1), Helper::parameters());
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.data.value(QStringLiteral("certified")).toBool(), false);
    QCOMPARE(result.data.value(QStringLiteral("signatureImpact")).toString(), QStringLiteral("incremental-save"));
    QCOMPARE(result.documents.front().kind, PDFDocumentToolOutputDocument::Kind::Changed);
}

int main(int argc, char** argv)
{
    // The offscreen platform of Qt finds no font of the system on Windows without a font folder (the cascade of a font,
    // which does not exist: unknownFamily, validationCharacterWithoutFont); the numbers of the other rows are written in
    // the test family registered from the resources (contenttestfonts.h)
#ifdef Q_OS_WIN
    if (qEnvironmentVariableIsEmpty("QT_QPA_FONTDIR"))
    {
        qputenv("QT_QPA_FONTDIR", qgetenv("WINDIR").isEmpty() ? QByteArray("C:/Windows/Fonts") : qgetenv("WINDIR") + "/Fonts");
    }
#endif

    QGuiApplication application(argc, argv);
    DocumentToolPageNumbersTest test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "tst_documenttoolpagenumberstest.moc"
