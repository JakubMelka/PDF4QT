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

// Edit Content, stage E6, package P62a: PDFContentAppender, the narrow way of a tool without a canvas to add content
// to the pages of a document (the contract 7 of pdfcontentappender.h; the rows of the package are named there and in
// GUI_overhaul/phase2_briefs/pe6_p62a.md), and the index of a page by its reference in the catalog.
//
// The documents are built by the rows from hand-written objects (ContentTestDocuments::createAppender...): P(n) has n
// pages [0 0 200 200], each with the content "0 0 1 rg 0 0 10 10 re f". The expected operators are worked out from the
// write rules of the commands the appender calls (AddPath: "q <colors> <w J j M d> <path> <paint> Q", contract 6 of
// pdfcontentcommands_shapes.h; AssignLayer: "/OC /MCn BDC ... EMC", ISO 32000-2, 8.11.3.2; MarkArtifact: "/Artifact
// << /Type .. /Subtype .. >> BDC ... EMC", 14.8.2.2.2, Table 363; TagContent: "/<S> << /MCID n >> BDC ... EMC" and the
// parent tree, 14.7.5), never from a run. Contents are compared by their tokens (ContentTestDocuments::tokens).

#include "contenttestdocuments.h"
#include "contenttestfonts.h"

#include "pdfcatalog.h"
#include "pdfcms.h"
#include "pdfcontentappender.h"
#include "pdfcontentcommands_text.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentimages.h"
#include "pdfcontenttext.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfexception.h"
#include "pdffont.h"
#include "pdfoperationcontrol.h"
#include "pdfoptionalcontent.h"
#include "pdfrenderer.h"

#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QRegularExpression>
#include <QSharedPointer>
#include <QWeakPointer>
#include <QtTest>

#include <atomic>
#include <cmath>
#include <set>
#include <thread>
#include <vector>

using namespace pdf;
using Documents = pdftest::ContentTestDocuments;

/// A control, which the row cancels by a flag
class ContentAppenderTestControl : public PDFOperationControl
{
public:
    virtual bool isOperationCanceled() const override { return isCanceled.load(); }

    std::atomic_bool isCanceled = false;
};

/// Helpers of the rows
class ContentAppenderTestHelper
{
public:
    ContentAppenderTestHelper() = delete;

    static PDFDocumentPointer pointer(PDFDocument document)
    {
        return PDFDocumentPointer(new PDFDocument(std::move(document)));
    }

    /// The rectangle [x y w h] as the path of addPath (written as "x y w h re")
    static PDFContentPath rectangle(PDFReal x, PDFReal y, PDFReal width, PDFReal height)
    {
        PDFContentPath path;
        path.addRectangle(QRectF(x, y, width, height));
        return path;
    }

    static PDFContentColorValue rgb(PDFReal red, PDFReal green, PDFReal blue)
    {
        PDFContentColorValue color;
        color.deviceSpace = "DeviceRGB";
        color.components = { red, green, blue };
        return color;
    }

    /// Filled red, no stroke
    static PDFContentShapeAppearance red()
    {
        PDFContentShapeAppearance appearance;
        appearance.fillColor = rgb(1.0, 0.0, 0.0);
        return appearance;
    }

    /// The decoded content of a page as its tokens (the page has one content stream: P(n), or a page the writer wrote)
    static QByteArray content(const PDFDocument& document, PDFInteger pageIndex)
    {
        return Documents::tokens(rawContent(document, pageIndex));
    }

    static QByteArray rawContent(const PDFDocument& document, PDFInteger pageIndex)
    {
        if (pageIndex < 0 || size_t(pageIndex) >= document.getCatalog()->getPageCount())
        {
            return QByteArray("<no page>");
        }
        const PDFObject& contents = document.getObject(document.getCatalog()->getPage(size_t(pageIndex))->getContents());
        if (!contents.isStream())
        {
            return QByteArray("<not a stream>");
        }
        return document.getDecodedStream(contents.getStream());
    }

    static const PDFDictionary* dictionary(const PDFDocument& document, const PDFObject& object)
    {
        const PDFObject& dereferenced = document.getObject(object);
        if (dereferenced.isDictionary())
        {
            return dereferenced.getDictionary();
        }
        if (dereferenced.isStream())
        {
            return dereferenced.getStream()->getDictionary();
        }
        return nullptr;
    }

    static const PDFDictionary* catalog(const PDFDocument& document)
    {
        return dictionary(document, document.getTrailerDictionary()->get("Root"));
    }

    /// A category of the resources of a page (nullptr: none)
    static const PDFDictionary* resources(const PDFDocument& document, PDFInteger pageIndex, const char* category)
    {
        const PDFDictionary* resourcesDictionary = dictionary(document, document.getCatalog()->getPage(size_t(pageIndex))->getResources());
        return resourcesDictionary ? dictionary(document, resourcesDictionary->get(category)) : nullptr;
    }

    /// The value of a key of a number tree (ISO 32000-2, 7.9.7): /Nums of a leaf, /Kids walked to a depth of 16
    static PDFObject numberTreeValue(const PDFDocument& document, const PDFObject& node, PDFInteger key, int depth = 0)
    {
        const PDFDictionary* nodeDictionary = depth <= 16 ? dictionary(document, node) : nullptr;
        if (!nodeDictionary)
        {
            return PDFObject();
        }

        const PDFObject& numbers = document.getObject(nodeDictionary->get("Nums"));
        if (numbers.isArray())
        {
            for (size_t i = 0; i + 1 < numbers.getArray()->getCount(); i += 2)
            {
                const PDFObject& number = document.getObject(numbers.getArray()->getItem(i));
                if (number.isInt() && number.getInteger() == key)
                {
                    return numbers.getArray()->getItem(i + 1);
                }
            }
        }

        const PDFObject& kids = document.getObject(nodeDictionary->get("Kids"));
        if (kids.isArray())
        {
            for (size_t i = 0; i < kids.getArray()->getCount(); ++i)
            {
                const PDFObject value = numberTreeValue(document, kids.getArray()->getItem(i), key, depth + 1);
                if (!value.isNull())
                {
                    return value;
                }
            }
        }
        return PDFObject();
    }

    /// The items of an array (a direct or an indirect array; nothing for another object)
    static std::vector<PDFObject> items(const PDFDocument& document, const PDFObject& object)
    {
        std::vector<PDFObject> result;
        const PDFObject& array = document.getObject(object);
        if (array.isArray())
        {
            for (size_t i = 0; i < array.getArray()->getCount(); ++i)
            {
                result.push_back(array.getArray()->getItem(i));
            }
        }
        return result;
    }

    /// The groups of /OCProperties /OCGs of a document
    static std::vector<PDFObjectReference> layerGroups(const PDFDocument& document)
    {
        std::vector<PDFObjectReference> result;
        const PDFDictionary* properties = dictionary(document, catalog(document)->get("OCProperties"));
        if (properties)
        {
            for (const PDFObject& item : items(document, properties->get("OCGs")))
            {
                if (item.isReference())
                {
                    result.push_back(item.getReference());
                }
            }
        }
        return result;
    }

    /// The marked content of a layer wrapper in tokens: the name of /Properties of the first "/OC /<name> BDC" and
    /// the tokens between it and its EMC (no nested marked content in these rows); empty without one
    static bool findLayerWrapper(const QByteArray& tokens, QByteArray* name, QByteArray* inside)
    {
        const QRegularExpression expression(QStringLiteral("/OC /(\\S+) BDC (.*?) EMC"));
        const QRegularExpressionMatch match = expression.match(QString::fromLatin1(tokens));
        if (!match.hasMatch())
        {
            return false;
        }
        *name = match.captured(1).toLatin1();
        *inside = match.captured(2).toLatin1();
        return true;
    }

    /// The first page of a document rendered at 72 dpi into 200 x 200 pixels on white (PDFRenderer as the row of the
    /// groups renders a page); the pixel (x, y) of the image shows the point (x, 200 - y) of the page
    static QImage render(const PDFDocument& document)
    {
        PDFCMSGeneric cms;
        PDFFontCache fontCache(32, 32);
        PDFICCProfileCache iccProfileCache;
        PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
        fontCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &activity));
        iccProfileCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &activity));

        PDFRenderer renderer(&document, &fontCache, &iccProfileCache, &cms, &activity, PDFRenderer::Features(), PDFMeshQualitySettings());

        QImage image(QSize(Documents::PAGE_SIZE, Documents::PAGE_SIZE), QImage::Format_RGB888);
        image.fill(Qt::white);

        QPainter painter(&image);
        renderer.render(&painter, QRectF(QPointF(0, 0), QSizeF(image.size())), 0);
        painter.end();
        return image;
    }

    static bool isRed(QRgb color)
    {
        return qRed(color) > 200 && qGreen(color) < 60 && qBlue(color) < 60;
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

    /// The position of a token sequence in tokens at or behind \p from (whole tokens), -1 when it is not there
    static qsizetype find(const QByteArray& tokens, const QByteArray& sequence, qsizetype from = 0)
    {
        const QByteArray padded = " " + tokens + " ";
        const qsizetype position = padded.indexOf(" " + sequence + " ", from);
        return position;
    }

    /// The result of the batch run of appenderWithoutEventLoop / appenderInWorkerThread (plain values)
    struct BatchRun
    {
        bool isAllAdded = false;
        bool isFinished = false;
        size_t maximumLoadedPageCount = 0;
        PDFInteger flushCount = 0;
        size_t pagesChanged = 0;
        int pagesWithPath = 0;
        bool isEveryOldDocumentReleased = false;
    };

    /// One path on every page of \p document in ascending order with a batch of \p batch pages; every document the
    /// appender made before the last one must be released when the appender is gone (nothing - no session left for
    /// a later event loop - holds it)
    static BatchRun runBatch(const PDFDocumentPointer& document, int batch)
    {
        BatchRun run;
        std::vector<QWeakPointer<PDFDocument>> documents;
        PDFDocumentPointer result;
        {
            PDFContentAppender appender(document, PDFCMSPointer());
            appender.setBatchPageCount(batch);
            run.isAllAdded = true;
            const PDFInteger pageCount = PDFInteger(document->getCatalog()->getPageCount());
            for (PDFInteger i = 0; i < pageCount; ++i)
            {
                QString errorText;
                run.isAllAdded = appender.addPath(i, rectangle(20, 30, 40, 50), red(), PDFContentAppenderPlacement(), &errorText) && run.isAllAdded;
                const PDFDocumentPointer current = appender.getDocument();
                if (current != document && (documents.empty() || documents.back().toStrongRef() != current))
                {
                    documents.push_back(current.toWeakRef());
                }
            }

            QString errorText;
            result = appender.finish(&errorText);
            run.isFinished = !result.isNull();
            run.maximumLoadedPageCount = appender.getMaximumLoadedPageCount();
            run.flushCount = appender.getFlushCount();
            run.pagesChanged = appender.getPagesChanged().size();
        }

        if (result)
        {
            for (PDFInteger i = 0; i < PDFInteger(result->getCatalog()->getPageCount()); ++i)
            {
                if (count(content(*result, i), QByteArray("20 30 40 50 re f")) == 1)
                {
                    ++run.pagesWithPath;
                }
            }
        }

        run.isEveryOldDocumentReleased = !documents.empty();
        for (const QWeakPointer<PDFDocument>& old : documents)
        {
            const PDFDocumentPointer strong = old.toStrongRef();
            if (strong && strong != result)
            {
                run.isEveryOldDocumentReleased = false;
            }
        }
        return run;
    }

    // ---- a line of text by its anchor (the rows appenderLine...) ----

    /// The tables of the font file of the test family (the font of the repository, contenttestfonts.h)
    static pdftest::TrueTypeTestFonts::Tables getTestFontTables()
    {
        pdftest::TrueTypeTestFonts::Tables tables;
        pdftest::TrueTypeTestFonts::readFontFile(pdftest::ContentTestFonts::getRepositoryFontFile(), &tables);
        return tables;
    }

    /// The width of \p text in the test family at \p fontSize, read here from the font file: the glyphs by the "cmap" of
    /// the face (QRawFont), their advances from "hmtx" (OpenType 1.9.1: numberOfHMetrics at the offset 34 of "hhea", a
    /// glyph above it has the last advance), unitsPerEm at the offset 18 of "head"
    static PDFReal getTestFontWidth(const QString& text, PDFReal fontSize)
    {
        pdftest::TrueTypeTestFonts::Tables tables = getTestFontTables();
        const int unitsPerEm = pdftest::TrueTypeTestFonts::readU16(tables["head"], 18);
        const int metricCount = pdftest::TrueTypeTestFonts::readU16(tables["hhea"], 34);
        const QRawFont rawFont = pdftest::ContentTestFonts::getRawFont(pdftest::ContentTestFonts::getEmbeddableFamily(), false, false);
        PDFReal units = 0.0;
        for (const quint32 glyph : rawFont.glyphIndexesForString(text))
        {
            units += pdftest::TrueTypeTestFonts::readU16(tables["hmtx"], 4 * qsizetype(std::min(int(glyph), metricCount - 1)));
        }
        return unitsPerEm > 0 ? units / unitsPerEm * fontSize : 0.0;
    }

    /// The cap height of the test family as a part of the font size: sCapHeight of "OS/2" (the offset 88) / unitsPerEm
    static PDFReal getTestFontCapHeight()
    {
        pdftest::TrueTypeTestFonts::Tables tables = getTestFontTables();
        const int unitsPerEm = pdftest::TrueTypeTestFonts::readU16(tables["head"], 18);
        return unitsPerEm > 0 ? PDFReal(pdftest::TrueTypeTestFonts::readI16(tables["OS/2"], 88)) / unitsPerEm : 0.0;
    }

    /// The options of a new text in the test family
    static PDFContentNewTextOptions testFontOptions(PDFReal fontSize)
    {
        PDFContentNewTextOptions options;
        options.font.family = pdftest::ContentTestFonts::getEmbeddableFamily();
        options.fontSize = fontSize;
        return options;
    }

    /// The first text object of a page of a written document as a session reads it again
    struct WrittenLine
    {
        bool isValid = false;
        QString text;
        QTransform matrix;      ///< The text space of the first item (without the font size) -> the page space: its text matrix, ISO 32000-2, 9.4.2, by the matrix of the object
        QPointF end;            ///< The end of the line in the page space (the last item moved by its advance)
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
        if (texts.empty())
        {
            return line;
        }
        const PDFContentTextModel model = PDFContentTextCommands::getModel(&session, texts.front());
        if (model.getItems().empty() || model.getRuns().empty())
        {
            return line;
        }
        const PDFContentTextModelItem& first = model.getItems().front();
        const PDFContentTextModelItem& last = model.getItems().back();
        line.isValid = true;
        line.text = model.getText();
        line.matrix = first.textMatrix * model.getMatrix();
        line.end = model.getMatrix().map(last.textMatrix.map(QPointF(last.advance, 0.0)));
        line.fontSize = model.getRuns().front().textState.fontSize;
        return line;
    }

    /// The point is within \p tolerance of the expected one (both coordinates)
    static bool isNear(const QPointF& point, const QPointF& expected, PDFReal tolerance)
    {
        return std::abs(point.x() - expected.x()) <= tolerance && std::abs(point.y() - expected.y()) <= tolerance;
    }

    static QString describe(const QPointF& point)
    {
        return QStringLiteral("(%1, %2)").arg(point.x(), 0, 'f', 4).arg(point.y(), 0, 'f', 4);
    }

    /// The expected origin of a line placed by its anchor, worked out by hand from the contract: the anchor of the line
    /// (h x the width along the base line, m above it) goes to \p anchor, then the line turns counterclockwise by
    /// \p rotation about \p anchor (ISO 32000-2, 8.3.3): origin = anchor + R(-h W, -m)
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

    /// The direction of the base line turned counterclockwise by \p rotation: (cos, sin)
    static QPointF expectedDirection(int rotation)
    {
        switch (rotation)
        {
            case 90:
                return QPointF(0.0, 1.0);
            case 180:
                return QPointF(-1.0, 0.0);
            case 270:
                return QPointF(0.0, -1.0);
            default:
                return QPointF(1.0, 0.0);
        }
    }
};

using Helper = ContentAppenderTestHelper;

class ContentAppenderTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // The order of the two rows without an event loop first: no row before them turns the event loop
    void appenderWithoutEventLoop();
    void appenderInWorkerThread();
    void batchPageCountBounds();
    void appenderPathOnPage();
    void appenderBelowContent();
    void appenderImageOnPage();
    void appenderTextOnPage();
    void appenderPageSpaceIgnoresRotation();
    void appenderResidualMatrix();
    void appenderIsolatesOldState();
    void appenderUnbalancedOldContent();
    void appenderLayer();
    void appenderNewLayer();
    void appenderLayerAcrossBatches();
    void appenderArtifact();
    void appenderArtifactTypeRefused();
    void appenderElement();
    void appenderElementCreatesStructure();
    void appenderLayerInsideTag();
    void appenderBatchCounts();
    void appenderBatchReturnsToPage();
    void appenderInputUnchanged();
    void appenderPageMissing();
    void appenderReadOnlyPage();
    void appenderFailedWriteFailsAll();
    void appenderCanceled();
    void appenderFinishedRefuses();
    void catalogPageIndexLookup();
    void appenderLineAnchors();
    void appenderLineMiddle();
    void appenderLineMiddleFallbacks();
    void appenderLineRotations();
    void appenderLineBreakRefused();
    void appenderLineRotationRefused();
    void appenderLineRefusedTaggingTakesBack();
    void appenderLineArtifactAndLayer();
};

void ContentAppenderTest::batchPageCountBounds()
{
    // Contract 7, "the batch": 1 ... MAXIMUM_BATCH_PAGE_COUNT pages, DEFAULT_BATCH_PAGE_COUNT without a call
    const pdf::PDFDocumentPointer noDocument;
    pdf::PDFContentAppender appender(noDocument, pdf::PDFCMSPointer{});
    QCOMPARE(appender.getBatchPageCount(), 32);

    appender.setBatchPageCount(0);
    QCOMPARE(appender.getBatchPageCount(), 1);
    appender.setBatchPageCount(-5);
    QCOMPARE(appender.getBatchPageCount(), 1);
    appender.setBatchPageCount(7);
    QCOMPARE(appender.getBatchPageCount(), 7);
    appender.setBatchPageCount(256);
    QCOMPARE(appender.getBatchPageCount(), 256);
    appender.setBatchPageCount(257);
    QCOMPARE(appender.getBatchPageCount(), 256);

    // Nothing was loaded and nothing was written
    QCOMPARE(appender.getLoadedPageCount(), size_t(0));
    QCOMPARE(appender.getMaximumLoadedPageCount(), size_t(0));
    QCOMPARE(appender.getFlushCount(), pdf::PDFInteger(0));
    QVERIFY(appender.getPagesChanged().empty());
}

void ContentAppenderTest::appenderPathOnPage()
{
    // P(1), a red rectangle 20 30 40 50: drawn OVER the content - the blue square first, wrapped into q ... Q (R33-7,
    // contract 7: ISO 32000-2, 8.4.2 - the state the old content leaves ends at its Q), then the wrap of the new path
    // "q 1 0 0 rg ... 20 30 40 50 re f Q" (AddPath, contract 6). The input document stays as it was.
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(1));
    const QByteArray inputBytes = Helper::rawContent(*input, 0);

    PDFContentAppender appender(input, PDFCMSPointer());
    QString errorText;
    QVERIFY2(appender.addPath(0, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
    QVERIFY(errorText.isEmpty());
    QCOMPARE(appender.getObjectsAdded(), PDFInteger(1));

    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));
    QCOMPARE(result->getCatalog()->getPageCount(), size_t(1));

    const QByteArray tokens = Helper::content(*result, 0);
    QCOMPARE(Helper::find(tokens, QByteArray("q 0 0 1 rg 0 0 10 10 re f Q")), qsizetype(0));
    const qsizetype wrap = Helper::find(tokens, QByteArray("q"), 1);
    const qsizetype color = Helper::find(tokens, QByteArray("1 0 0 rg"), wrap);
    const qsizetype path = Helper::find(tokens, QByteArray("20 30 40 50 re f"), color);
    const qsizetype end = Helper::find(tokens, QByteArray("Q"), path);
    QVERIFY2(wrap > 0 && color > wrap && path > color && end > path, tokens.constData());
    QCOMPARE(Helper::count(tokens, QByteArray("re f")), 2);
    QCOMPARE(Helper::count(tokens, QByteArray("q")), 2);
    QCOMPARE(Helper::count(tokens, QByteArray("Q")), 2);

    QCOMPARE(Helper::rawContent(*input, 0), inputBytes);
    QCOMPARE(QByteArray(inputBytes), Documents::appenderPageContent());
}

void ContentAppenderTest::appenderBelowContent()
{
    // The same with isBelowContent: the new path at the index 0 of the root - its operators BEFORE the blue square
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(1));
    PDFContentAppender appender(input, PDFCMSPointer());
    PDFContentAppenderPlacement placement;
    placement.isBelowContent = true;

    QString errorText;
    QVERIFY2(appender.addPath(0, Helper::rectangle(20, 30, 40, 50), Helper::red(), placement, &errorText), qPrintable(errorText));
    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));

    const QByteArray tokens = Helper::content(*result, 0);
    const qsizetype red = Helper::find(tokens, QByteArray("1 0 0 rg"));
    const qsizetype redPath = Helper::find(tokens, QByteArray("20 30 40 50 re f"));
    const qsizetype blue = Helper::find(tokens, QByteArray("0 0 1 rg"));
    const qsizetype bluePath = Helper::find(tokens, QByteArray("0 0 10 10 re f"));
    QVERIFY2(red >= 0 && redPath > red && blue > redPath && bluePath > blue, tokens.constData());
    QCOMPARE(Helper::count(tokens, QByteArray("re f")), 2);
}

void ContentAppenderTest::appenderImageOnPage()
{
    // A 2 x 2 RGB image, its unit square mapped by [40 0 0 40 50 60] (scale 40, then moved to (50, 60)): one new
    // image XObject /Width 2 /Height 2 in the resources of the page, "q ... 40 0 0 40 50 60 cm ... Do ... Q" behind
    // the blue square (ISO 32000-2, 8.9.4: an image is painted into the unit square of the user space)
    QImage picture(2, 2, QImage::Format_RGB32);
    picture.setPixel(0, 0, qRgb(255, 0, 0));
    picture.setPixel(1, 0, qRgb(0, 255, 0));
    picture.setPixel(0, 1, qRgb(0, 0, 255));
    picture.setPixel(1, 1, qRgb(255, 255, 0));
    QString errorText;
    const PDFContentImageSourcePointer image = PDFContentImageFactory::create(picture, &errorText);
    QVERIFY2(image, qPrintable(errorText));

    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(1));
    PDFContentAppender appender(input, PDFCMSPointer());
    const QTransform matrix(40, 0, 0, 40, 50, 60);
    QVERIFY2(appender.addImage(0, image, matrix, false, PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));

    const PDFDictionary* xobjects = Helper::resources(*result, 0, "XObject");
    QVERIFY(xobjects);
    QCOMPARE(xobjects->getCount(), size_t(1));
    const PDFDictionary* imageDictionary = Helper::dictionary(*result, xobjects->getValue(0));
    QVERIFY(imageDictionary);
    QCOMPARE(result->getObject(imageDictionary->get("Subtype")), PDFObject::createName("Image"));
    QCOMPARE(result->getObject(imageDictionary->get("Width")), PDFObject::createInteger(2));
    QCOMPARE(result->getObject(imageDictionary->get("Height")), PDFObject::createInteger(2));

    const QByteArray tokens = Helper::content(*result, 0);
    QCOMPARE(Helper::find(tokens, QByteArray("q 0 0 1 rg 0 0 10 10 re f Q")), qsizetype(0));      // The old content wrapped (R33-7)
    const qsizetype wrap = Helper::find(tokens, QByteArray("q"), 1);
    const qsizetype cm = Helper::find(tokens, QByteArray("40 0 0 40 50 60 cm"), wrap);
    const qsizetype draw = Helper::find(tokens, QByteArray("/") + xobjects->getKey(0).getString() + QByteArray(" Do"), cm);
    const qsizetype end = Helper::find(tokens, QByteArray("Q"), draw);
    QVERIFY2(wrap > 0 && cm > wrap && draw > cm && end > draw, tokens.constData());
}

void ContentAppenderTest::appenderTextOnPage()
{
    // "Page 1" at (100, 20), size 10: exactly one new text object behind the blue square; read again by a session of
    // the written document, the origin of its first glyph (the text matrix before it, mapped by the matrix of the
    // object, ISO 32000-2, 9.4.2) is (100, 20) of the page; the page gained a font. The row is about the system font
    // of a new text (a fallback font of the session: an embedded TrueType subset, or a Type 3 font where its face
    // cannot be embedded - the row asserts neither kind).
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(1));
    PDFContentAppender appender(input, PDFCMSPointer());
    PDFContentNewTextOptions options;
    options.fontSize = 10.0;

    QString errorText;
    QVERIFY2(appender.addText(0, QPointF(100, 20), QStringLiteral("Page 1"), options, PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));

    const QByteArray tokens = Helper::content(*result, 0);
    QCOMPARE(Helper::count(tokens, QByteArray("BT")), 1);
    QCOMPARE(Helper::count(tokens, QByteArray("ET")), 1);
    QVERIFY2(Helper::find(tokens, QByteArray("BT")) > Helper::find(tokens, QByteArray("0 0 10 10 re f")), tokens.constData());

    const PDFDictionary* fonts = Helper::resources(*result, 0, "Font");
    QVERIFY(fonts);
    QVERIFY(fonts->getCount() >= 1);

    PDFContentEditSession session(result, PDFCMSPointer(), nullptr);
    const PDFContentContainerKey key = session.getPageKey(0);
    QVERIFY2(session.loadContainer(key, nullptr, &errorText), qPrintable(errorText));
    const std::vector<PDFContentNodeReference> texts = Documents::findNodeReferences(session.getContainer(key), PDFContentNodeKind::TextObject);
    QCOMPARE(texts.size(), size_t(1));

    const PDFContentTextModel model = PDFContentTextCommands::getModel(&session, texts.front());
    QVERIFY(!model.getItems().empty());
    const QPointF origin = model.getMatrix().map(model.getItems().front().textMatrix.map(QPointF(0, 0)));
    QVERIFY2(std::abs(origin.x() - 100.0) < 0.01 && std::abs(origin.y() - 20.0) < 0.01, qPrintable(QStringLiteral("%1 %2").arg(origin.x()).arg(origin.y())));
}

void ContentAppenderTest::appenderPageSpaceIgnoresRotation()
{
    // The coordinates are of the unrotated default user space (ISO 32000-2, 8.3.2.3): /Rotate 90 and /UserUnit 2
    // change nothing of what is written
    const PDFDocumentPointer plain = Helper::pointer(Documents::createAppenderDocument(1));
    const PDFDocumentPointer rotated = Helper::pointer(Documents::createAppenderDocument(1, Documents::appenderPageContent(), [](PDFDocumentBuilder* builder, PDFObjectReference page, int)
    {
        builder->mergeTo(page, Documents::createDictionaryObject({ { "Rotate", PDFObject::createInteger(90) }, { "UserUnit", PDFObject::createReal(2.0) } }));
    }, Documents::AppenderDocumentFinisher()));
    QCOMPARE(rotated->getCatalog()->getPage(0)->getPageRotation(), PageRotation::Rotate90);

    QByteArray written[2];
    const PDFDocumentPointer inputs[2] = { plain, rotated };
    for (int i = 0; i < 2; ++i)
    {
        PDFContentAppender appender(inputs[i], PDFCMSPointer());
        QString errorText;
        QVERIFY2(appender.addPath(0, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
        const PDFDocumentPointer result = appender.finish(&errorText);
        QVERIFY2(result, qPrintable(errorText));
        written[i] = Helper::content(*result, 0);
    }

    QVERIFY(Helper::count(written[0], QByteArray("20 30 40 50 re f")) == 1);
    QCOMPARE(written[1], written[0]);
}

void ContentAppenderTest::appenderResidualMatrix()
{
    // The page leaves the matrix [2 0 0 2 0 0] behind its content (no q): the rectangle 20 30 40 50 of the page space
    // covers (20, 30) - (60, 80) all the same (the Q of the wrap of the old content ends the matrix, R33-7). Rendered
    // at 72 dpi: the point (40, 55) is red, the point (90, 150) - inside of the rectangle scaled by the residual
    // matrix, (40, 60) - (120, 160) - is not.
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(1, QByteArray("2 0 0 2 0 0 cm 0 0 10 10 re f"), Documents::AppenderPageFinisher(), Documents::AppenderDocumentFinisher()));
    PDFContentAppender appender(input, PDFCMSPointer());
    QString errorText;
    QVERIFY2(appender.addPath(0, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));

    const QImage image = Helper::render(*result);
    QVERIFY(Helper::isRed(image.pixel(40, 200 - 55)));
    QVERIFY(!Helper::isRed(image.pixel(90, 200 - 150)));
}

void ContentAppenderTest::appenderIsolatesOldState()
{
    // R33-7: the content of the page ends outside of every q ... Q with a clipping path of 1 x 1 point and the
    // ExtGState /GS0 with /ca 0 and /CA 0 - both stay in effect to the end of the content (ISO 32000-2, 8.4.1 Table
    // 51, 8.4.2, 8.5.4). The added red rectangle 20 30 40 50 starts from the initial state of the page: at 72 dpi the
    // point (40, 55) is red. (Without the wrap it would be clipped away and transparent.)
    const PDFObject state = Documents::createDictionaryObject({ { "ca", PDFObject::createReal(0.0) }, { "CA", PDFObject::createReal(0.0) } });
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(1, QByteArray("0 0 1 1 re W n /GS0 gs"), [state](PDFDocumentBuilder* builder, PDFObjectReference page, int)
    {
        builder->mergeTo(page, Documents::createDictionaryObject({ { "Resources", Documents::createDictionaryObject({ { "ExtGState", Documents::createDictionaryObject({ { "GS0", state } }) } }) } }));
    }, Documents::AppenderDocumentFinisher()));

    PDFContentAppender appender(input, PDFCMSPointer());
    QString errorText;
    QVERIFY2(appender.addPath(0, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));

    const QByteArray tokens = Helper::content(*result, 0);
    const QImage image = Helper::render(*result);
    QVERIFY2(Helper::isRed(image.pixel(40, 200 - 55)), tokens.constData());
    QCOMPARE(Helper::find(tokens, QByteArray("q 0 0 1 1 re W n /GS0 gs Q")), qsizetype(0));
}

void ContentAppenderTest::appenderUnbalancedOldContent()
{
    // The old content has a q without its Q and a clipping path of 1 x 1 point inside (8.4.2 requires the balance; the
    // editor does not add a missing Q to a content it only reads - NOTES.txt). The wrap keeps the unclosed group inside
    // of its q ... Q; the added rectangle is drawn from the initial state all the same: the point (40, 55) is red, and
    // the old tokens stay in their order.
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(1, QByteArray("q 0 0 1 1 re W n 0 0 1 rg 0 0 10 10 re f"), Documents::AppenderPageFinisher(), Documents::AppenderDocumentFinisher()));
    PDFContentAppender appender(input, PDFCMSPointer());
    QString errorText;
    QVERIFY2(appender.addPath(0, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));

    const QByteArray tokens = Helper::content(*result, 0);
    QCOMPARE(Helper::find(tokens, QByteArray("q q 0 0 1 1 re W n 0 0 1 rg 0 0 10 10 re f")), qsizetype(0));
    QVERIFY2(Helper::find(tokens, QByteArray("20 30 40 50 re f")) > 0, tokens.constData());
    const QImage image = Helper::render(*result);
    QVERIFY2(Helper::isRed(image.pixel(40, 200 - 55)), tokens.constData());
}

void ContentAppenderTest::appenderLayer()
{
    // A document with the layer L: content added with layer = L is inside "/OC /MCn BDC ... EMC", and /Properties of
    // the page maps MCn to L (ISO 32000-2, 8.11.3.2). A reference, which is no layer: refused before anything is added.
    PDFObjectReference layer;
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderLayerDocument(1, &layer));
    QVERIFY(layer.isValid());

    // The refusal first: nothing added, the page as it was
    {
        PDFContentAppender appender(input, PDFCMSPointer());
        PDFContentAppenderPlacement placement;
        placement.layer = PDFObjectReference(9999, 0);
        QString errorText;
        QVERIFY(!appender.addPath(0, Helper::rectangle(20, 30, 40, 50), Helper::red(), placement, &errorText));
        QCOMPARE(errorText, QStringLiteral("The layer does not exist."));
        QCOMPARE(appender.getObjectsAdded(), PDFInteger(0));
        QVERIFY(!appender.isFailed());

        const PDFDocumentPointer result = appender.finish(&errorText);
        QVERIFY2(result, qPrintable(errorText));
        QCOMPARE(appender.getFlushCount(), PDFInteger(0));
        QCOMPARE(Helper::content(*result, 0), Documents::tokens(Documents::appenderPageContent()));
    }

    PDFContentAppender appender(input, PDFCMSPointer());
    PDFContentAppenderPlacement placement;
    placement.layer = layer;
    QString errorText;
    QVERIFY2(appender.addPath(0, Helper::rectangle(20, 30, 40, 50), Helper::red(), placement, &errorText), qPrintable(errorText));
    QCOMPARE(appender.getObjectsAdded(), PDFInteger(1));
    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));

    const QByteArray tokens = Helper::content(*result, 0);
    QByteArray name;
    QByteArray inside;
    QVERIFY2(Helper::findLayerWrapper(tokens, &name, &inside), tokens.constData());
    QCOMPARE(Helper::count(inside, QByteArray("20 30 40 50 re f")), 1);
    QCOMPARE(Helper::count(inside, QByteArray("0 0 10 10 re f")), 0);

    const PDFDictionary* properties = Helper::resources(*result, 0, "Properties");
    QVERIFY(properties);
    const PDFObject& value = properties->get(name);
    QVERIFY(value.isReference());
    QCOMPARE(value.getReference(), layer);
}

void ContentAppenderTest::appenderNewLayer()
{
    // addLayer("Numbers") gives a real reference R: the final document has R in /OCProperties /OCGs, R is a group
    // /Type /OCG /Name (Numbers) (8.11.2.1), and the content added with R is in its wrapper
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(1));
    PDFContentAppender appender(input, PDFCMSPointer());

    QString errorText;
    const PDFObjectReference reference = appender.addLayer(QStringLiteral("Numbers"), &errorText);
    QVERIFY2(reference.isValid(), qPrintable(errorText));

    // A name the model refuses: no reference, the appender goes on
    QVERIFY(!appender.addLayer(QStringLiteral("   "), &errorText).isValid());
    QVERIFY(!errorText.isEmpty());
    QVERIFY(!appender.isFailed());

    PDFContentAppenderPlacement placement;
    placement.layer = reference;
    QVERIFY2(appender.addPath(0, Helper::rectangle(20, 30, 40, 50), Helper::red(), placement, &errorText), qPrintable(errorText));
    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));

    const std::vector<PDFObjectReference> groups = Helper::layerGroups(*result);
    QCOMPARE(groups.size(), size_t(1));
    QCOMPARE(groups.front(), reference);
    const PDFDictionary* group = Helper::dictionary(*result, PDFObject::createReference(reference));
    QVERIFY(group);
    QCOMPARE(result->getObject(group->get("Type")), PDFObject::createName("OCG"));
    QCOMPARE(result->getObject(group->get("Name")), PDFObject::createString("Numbers"));

    QByteArray name;
    QByteArray inside;
    QVERIFY(Helper::findLayerWrapper(Helper::content(*result, 0), &name, &inside));
    QCOMPARE(Helper::count(inside, QByteArray("20 30 40 50 re f")), 1);
    const PDFDictionary* properties = Helper::resources(*result, 0, "Properties");
    QVERIFY(properties && properties->get(name).isReference());
    QCOMPARE(properties->get(name).getReference(), reference);
}

void ContentAppenderTest::appenderLayerAcrossBatches()
{
    // A batch of 1 page on P(3): the reference of addLayer stays valid over three flushes - the content of every page
    // is in the layer
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(3));
    PDFContentAppender appender(input, PDFCMSPointer());
    appender.setBatchPageCount(1);

    QString errorText;
    const PDFObjectReference reference = appender.addLayer(QStringLiteral("Numbers"), &errorText);
    QVERIFY2(reference.isValid(), qPrintable(errorText));

    PDFContentAppenderPlacement placement;
    placement.layer = reference;
    for (PDFInteger i = 0; i < 3; ++i)
    {
        QVERIFY2(appender.addPath(i, Helper::rectangle(20, 30, 40, 50), Helper::red(), placement, &errorText), qPrintable(errorText));
    }
    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));
    QCOMPARE(appender.getFlushCount(), PDFInteger(3));
    QCOMPARE(Helper::layerGroups(*result), std::vector<PDFObjectReference>({ reference }));

    for (PDFInteger i = 0; i < 3; ++i)
    {
        QByteArray name;
        QByteArray inside;
        QVERIFY(Helper::findLayerWrapper(Helper::content(*result, i), &name, &inside));
        QCOMPARE(Helper::count(inside, QByteArray("20 30 40 50 re f")), 1);
        const PDFDictionary* properties = Helper::resources(*result, i, "Properties");
        QVERIFY(properties && properties->get(name).isReference());
        QCOMPARE(properties->get(name).getReference(), reference);
    }
}

void ContentAppenderTest::appenderArtifact()
{
    // Tagging::Artifact, Pagination / Footer: "/Artifact << /Type /Pagination /Subtype /Footer >> BDC ... EMC"
    // (14.8.2.2.2, Table 363); a document without a structure tree gets none. Without a type: "/Artifact BMC".
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(1));
    QVERIFY(!Helper::catalog(*input)->hasKey("StructTreeRoot"));

    PDFContentAppender appender(input, PDFCMSPointer());
    PDFContentAppenderPlacement footer;
    footer.tagging = PDFContentAppenderPlacement::Tagging::Artifact;
    footer.artifactType = "Pagination";
    footer.artifactSubtype = "Footer";
    PDFContentAppenderPlacement plain;
    plain.tagging = PDFContentAppenderPlacement::Tagging::Artifact;

    QString errorText;
    QVERIFY2(appender.addPath(0, Helper::rectangle(20, 30, 40, 50), Helper::red(), footer, &errorText), qPrintable(errorText));
    QVERIFY2(appender.addPath(0, Helper::rectangle(100, 100, 20, 20), Helper::red(), plain, &errorText), qPrintable(errorText));
    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));

    const QByteArray tokens = Helper::content(*result, 0);
    const qsizetype typed = Helper::find(tokens, QByteArray("/Artifact << /Type /Pagination /Subtype /Footer >> BDC"));
    const qsizetype first = Helper::find(tokens, QByteArray("20 30 40 50 re f"), typed);
    const qsizetype firstEnd = Helper::find(tokens, QByteArray("EMC"), first);
    const qsizetype generic = Helper::find(tokens, QByteArray("/Artifact BMC"), firstEnd);
    const qsizetype second = Helper::find(tokens, QByteArray("100 100 20 20 re f"), generic);
    const qsizetype secondEnd = Helper::find(tokens, QByteArray("EMC"), second);
    QVERIFY2(typed > 0 && first > typed && firstEnd > first && generic > firstEnd && second > generic && secondEnd > second, tokens.constData());

    QVERIFY(!Helper::catalog(*result)->hasKey("StructTreeRoot"));
}

void ContentAppenderTest::appenderArtifactTypeRefused()
{
    // A type Table 363 does not have: refused with the text of MarkArtifact (contract 3 of
    // pdfcontentcommands_structure.h); the path, which the call added first, is taken back - nothing of the call stays
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(1));
    PDFContentAppender appender(input, PDFCMSPointer());
    PDFContentAppenderPlacement placement;
    placement.tagging = PDFContentAppenderPlacement::Tagging::Artifact;
    placement.artifactType = "Nonsense";

    QString errorText;
    QVERIFY(!appender.addPath(0, Helper::rectangle(20, 30, 40, 50), Helper::red(), placement, &errorText));
    QCOMPARE(errorText, QStringLiteral("The type of the artifact is not valid."));
    QCOMPARE(appender.getObjectsAdded(), PDFInteger(0));
    QVERIFY(!appender.isFailed());

    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));
    QCOMPARE(appender.getFlushCount(), PDFInteger(0));
    QCOMPARE(Helper::content(*result, 0), Documents::tokens(Documents::appenderPageContent()));
}

void ContentAppenderTest::appenderElement()
{
    // A tagged document (P with the MCID 0): Tagging::Element P adds a NEW element P2, whose kid is the MCID of the
    // new marked content - 1, the next free number of the page (contract 2: above every MCID of the content and the
    // length of the array of the page in /ParentTree) - and /ParentTree maps the key 0, item 1, back to P2 (14.7.5.4);
    // P2 follows P under Document (rule (1): after the element of the nearest sequence before the content)
    std::vector<PDFObjectReference> elements;
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderTaggedDocument(&elements));
    QCOMPARE(elements.size(), size_t(2));

    PDFContentAppender appender(input, PDFCMSPointer());
    PDFContentAppenderPlacement placement;
    placement.tagging = PDFContentAppenderPlacement::Tagging::Element;
    placement.elementType = "P";

    QString errorText;
    QVERIFY2(appender.addPath(0, Helper::rectangle(20, 30, 40, 50), Helper::red(), placement, &errorText), qPrintable(errorText));
    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));

    const QByteArray tokens = Helper::content(*result, 0);
    QCOMPARE(Helper::find(tokens, QByteArray("q ") + Documents::tokens(Documents::appenderTaggedPageContent()) + QByteArray(" Q")), qsizetype(0));   // The old content wrapped (R33-7)
    const qsizetype sequence = Helper::find(tokens, QByteArray("/P << /MCID 1 >> BDC"));
    const qsizetype path = Helper::find(tokens, QByteArray("20 30 40 50 re f"), sequence);
    const qsizetype end = Helper::find(tokens, QByteArray("EMC"), path);
    QVERIFY2(sequence > 0 && path > sequence && end > path, tokens.constData());

    const PDFDictionary* root = Helper::dictionary(*result, Helper::catalog(*result)->get("StructTreeRoot"));
    QVERIFY(root);
    const std::vector<PDFObject> pageArray = Helper::items(*result, Helper::numberTreeValue(*result, root->get("ParentTree"), 0));
    QCOMPARE(pageArray.size(), size_t(2));
    QVERIFY(pageArray[0].isReference() && pageArray[1].isReference());
    QCOMPARE(pageArray[0].getReference(), elements[1]);

    const PDFObjectReference newElement = pageArray[1].getReference();
    QVERIFY(newElement != elements[1]);
    const PDFDictionary* element = Helper::dictionary(*result, PDFObject::createReference(newElement));
    QVERIFY(element);
    QCOMPARE(result->getObject(element->get("S")), PDFObject::createName("P"));
    QVERIFY(element->get("Pg").isReference());
    QCOMPARE(element->get("Pg").getReference(), result->getCatalog()->getPage(0)->getPageReference());
    const PDFObject& kids = result->getObject(element->get("K"));
    const bool isMcid1 = (kids.isInt() && kids.getInteger() == 1) ||
                         (Helper::items(*result, kids).size() == 1 && result->getObject(Helper::items(*result, kids).front()) == PDFObject::createInteger(1));
    QVERIFY(isMcid1);

    const PDFDictionary* documentElement = Helper::dictionary(*result, PDFObject::createReference(elements[0]));
    QVERIFY(documentElement);
    const std::vector<PDFObject> documentKids = Helper::items(*result, documentElement->get("K"));
    QCOMPARE(documentKids.size(), size_t(2));
    QCOMPARE(documentKids[0].getReference(), elements[1]);
    QCOMPARE(documentKids[1].getReference(), newElement);
}

void ContentAppenderTest::appenderElementCreatesStructure()
{
    // An untagged document: the first Tagging::Element creates /StructTreeRoot with one Document element holding the
    // new P, and /MarkInfo << /Marked true >> (contract 2, 14.8.4.3, Table 353); the content "/P << /MCID 0 >> BDC"
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(1));
    PDFContentAppender appender(input, PDFCMSPointer());
    PDFContentAppenderPlacement placement;
    placement.tagging = PDFContentAppenderPlacement::Tagging::Element;
    placement.elementType = "P";

    QString errorText;
    QVERIFY2(appender.addPath(0, Helper::rectangle(20, 30, 40, 50), Helper::red(), placement, &errorText), qPrintable(errorText));
    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));

    const QByteArray tokens = Helper::content(*result, 0);
    const qsizetype sequence = Helper::find(tokens, QByteArray("/P << /MCID 0 >> BDC"));
    QVERIFY2(sequence > 0 && Helper::find(tokens, QByteArray("20 30 40 50 re f"), sequence) > sequence, tokens.constData());

    const PDFDictionary* catalog = Helper::catalog(*result);
    const PDFDictionary* markInfo = Helper::dictionary(*result, catalog->get("MarkInfo"));
    QVERIFY(markInfo);
    QCOMPARE(result->getObject(markInfo->get("Marked")), PDFObject::createBool(true));

    const PDFDictionary* root = Helper::dictionary(*result, catalog->get("StructTreeRoot"));
    QVERIFY(root);
    const PDFObject& rootKids = result->getObject(root->get("K"));
    const std::vector<PDFObject> rootKidList = rootKids.isArray() ? Helper::items(*result, rootKids) : std::vector<PDFObject>{ root->get("K") };
    QCOMPARE(rootKidList.size(), size_t(1));
    const PDFDictionary* documentElement = Helper::dictionary(*result, rootKidList.front());
    QVERIFY(documentElement);
    QCOMPARE(result->getObject(documentElement->get("S")), PDFObject::createName("Document"));

    const PDFObject& documentKids = result->getObject(documentElement->get("K"));
    const std::vector<PDFObject> documentKidList = documentKids.isArray() ? Helper::items(*result, documentKids) : std::vector<PDFObject>{ documentElement->get("K") };
    QCOMPARE(documentKidList.size(), size_t(1));
    const PDFDictionary* paragraph = Helper::dictionary(*result, documentKidList.front());
    QVERIFY(paragraph);
    QCOMPARE(result->getObject(paragraph->get("S")), PDFObject::createName("P"));
}

void ContentAppenderTest::appenderLayerInsideTag()
{
    // A layer and an element: the layer wrapper stays INSIDE of the tagged sequence (8.11.3.2: "the optional content
    // markers should be nested inside the other marked-content") - "/P << /MCID 0 >> BDC /OC /MCn BDC ... EMC EMC"
    PDFObjectReference layer;
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderLayerDocument(1, &layer));
    PDFContentAppender appender(input, PDFCMSPointer());
    PDFContentAppenderPlacement placement;
    placement.layer = layer;
    placement.tagging = PDFContentAppenderPlacement::Tagging::Element;
    placement.elementType = "P";

    QString errorText;
    QVERIFY2(appender.addPath(0, Helper::rectangle(20, 30, 40, 50), Helper::red(), placement, &errorText), qPrintable(errorText));
    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));

    const QByteArray tokens = Helper::content(*result, 0);
    const QRegularExpression expression(QStringLiteral("/P << /MCID 0 >> BDC /OC /\\S+ BDC .* 20 30 40 50 re f .* EMC EMC"));
    QVERIFY2(expression.match(QString::fromLatin1(tokens)).hasMatch(), tokens.constData());
}

void ContentAppenderTest::appenderBatchCounts()
{
    // P(100), batch 8, one path on every page in ascending order: at most 8 page containers at a time, 13 flushes (12
    // full batches while adding, the last one of 4 pages at finish), 100 pages written, every page has its path. The
    // default batch: at most 32, 4 flushes (32 + 32 + 32 + 4).
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(100));

    const int batches[2] = { 8, PDFContentAppender::DEFAULT_BATCH_PAGE_COUNT };
    const size_t maxima[2] = { 8, 32 };
    const PDFInteger flushes[2] = { 13, 4 };
    for (int run = 0; run < 2; ++run)
    {
        PDFContentAppender appender(input, PDFCMSPointer());
        appender.setBatchPageCount(batches[run]);
        QString errorText;
        for (PDFInteger i = 0; i < 100; ++i)
        {
            QVERIFY2(appender.addPath(i, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
            QVERIFY(appender.getLoadedPageCount() <= maxima[run]);
        }
        const PDFDocumentPointer result = appender.finish(&errorText);
        QVERIFY2(result, qPrintable(errorText));

        QCOMPARE(appender.getMaximumLoadedPageCount(), maxima[run]);
        QCOMPARE(appender.getFlushCount(), flushes[run]);
        QCOMPARE(appender.getPagesChanged().size(), size_t(100));
        QCOMPARE(appender.getObjectsAdded(), PDFInteger(100));
        QCOMPARE(appender.getLoadedPageCount(), size_t(0));
        for (PDFInteger i = 0; i < 100; ++i)
        {
            QCOMPARE(Helper::count(Helper::content(*result, i), QByteArray("20 30 40 50 re f")), 1);
        }
    }
}

void ContentAppenderTest::appenderBatchReturnsToPage()
{
    // P(3), batch 1: page 1, page 2, page 1 again - page 1 has BOTH objects in the order added (the second add loads
    // the page from the document the first flush made); three flushes
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(3));
    PDFContentAppender appender(input, PDFCMSPointer());
    appender.setBatchPageCount(1);

    QString errorText;
    QVERIFY2(appender.addPath(0, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
    QVERIFY2(appender.addPath(1, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
    QVERIFY2(appender.addPath(0, Helper::rectangle(100, 100, 20, 20), Helper::red(), PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));
    QCOMPARE(appender.getFlushCount(), PDFInteger(3));

    const QByteArray tokens = Helper::content(*result, 0);
    const qsizetype first = Helper::find(tokens, QByteArray("20 30 40 50 re f"));
    const qsizetype second = Helper::find(tokens, QByteArray("100 100 20 20 re f"));
    QVERIFY2(first > 0 && second > first, tokens.constData());
    QCOMPARE(Helper::count(Helper::content(*result, 1), QByteArray("20 30 40 50 re f")), 1);
    QCOMPARE(Helper::content(*result, 2), Documents::tokens(Documents::appenderPageContent()));
}

void ContentAppenderTest::appenderInputUnchanged()
{
    // After a run, which adds a layer, paths and an image over two batches, the input document has the same number
    // of objects and the same bytes of every page content
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(3));
    const size_t objectCount = input->getStorage().getObjects().size();
    std::vector<QByteArray> contents;
    for (PDFInteger i = 0; i < 3; ++i)
    {
        contents.push_back(Helper::rawContent(*input, i));
    }

    QImage picture(2, 2, QImage::Format_RGB32);
    picture.fill(qRgb(0, 128, 0));
    QString errorText;
    const PDFContentImageSourcePointer image = PDFContentImageFactory::create(picture, &errorText);
    QVERIFY2(image, qPrintable(errorText));

    PDFDocumentPointer result;
    {
        PDFContentAppender appender(input, PDFCMSPointer());
        appender.setBatchPageCount(2);
        const PDFObjectReference layer = appender.addLayer(QStringLiteral("Numbers"), &errorText);
        QVERIFY2(layer.isValid(), qPrintable(errorText));
        PDFContentAppenderPlacement placement;
        placement.layer = layer;
        for (PDFInteger i = 0; i < 3; ++i)
        {
            QVERIFY2(appender.addPath(i, Helper::rectangle(20, 30, 40, 50), Helper::red(), placement, &errorText), qPrintable(errorText));
            QVERIFY2(appender.addImage(i, image, QTransform(10, 0, 0, 10, 100, 100), false, PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
        }
        result = appender.finish(&errorText);
        QVERIFY2(result, qPrintable(errorText));
    }

    QVERIFY(result != input);
    QVERIFY(result->getStorage().getObjects().size() > objectCount);
    QCOMPARE(input->getStorage().getObjects().size(), objectCount);
    QVERIFY(!Helper::catalog(*input)->hasKey("OCProperties"));
    for (PDFInteger i = 0; i < 3; ++i)
    {
        QCOMPARE(Helper::rawContent(*input, i), contents[size_t(i)]);
    }
}

void ContentAppenderTest::appenderPageMissing()
{
    // P(3): the index 5 and the index 3 are no pages ("The page %1 does not exist.", the number from 1); a negative
    // index has no number ("The page does not exist."); nothing is loaded, the appender goes on
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(3));
    PDFContentAppender appender(input, PDFCMSPointer());

    QString errorText;
    QVERIFY(!appender.addPath(5, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText));
    QCOMPARE(errorText, QStringLiteral("The page 6 does not exist."));
    QVERIFY(!appender.addPath(3, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText));
    QCOMPARE(errorText, QStringLiteral("The page 4 does not exist."));
    QVERIFY(!appender.addPath(-1, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText));
    QCOMPARE(errorText, QStringLiteral("The page does not exist."));
    QCOMPARE(appender.getLoadedPageCount(), size_t(0));
    QCOMPARE(appender.getObjectsAdded(), PDFInteger(0));
    QVERIFY(!appender.isFailed());

    QVERIFY2(appender.addPath(2, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
    QVERIFY(appender.finish(&errorText));
}

void ContentAppenderTest::appenderReadOnlyPage()
{
    // P(3) whose page 2 has a content stream, which cannot be decoded (/FlateDecode over bytes, which are no Flate
    // data): the reader marks the page read-only, the add is refused with a text; the adds to the pages 1 and 3 work
    // and the page 2 keeps its stream
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(3, Documents::appenderPageContent(), [](PDFDocumentBuilder* builder, PDFObjectReference page, int index)
    {
        if (index == 1)
        {
            const PDFObject broken = Documents::addStreamObject(builder, { { "Filter", PDFObject::createName("FlateDecode") } }, Documents::brokenContentsUndecodableData());
            builder->mergeTo(page, Documents::createDictionaryObject({ { "Contents", broken } }));
        }
    }, Documents::AppenderDocumentFinisher()));
    const PDFObject brokenContents = input->getCatalog()->getPage(1)->getContents();

    PDFContentAppender appender(input, PDFCMSPointer());
    QString errorText;
    QVERIFY(!appender.addPath(1, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText));
    QCOMPARE(errorText, QStringLiteral("The content of the page 2 cannot be changed."));
    QVERIFY(!appender.isFailed());

    QVERIFY2(appender.addPath(0, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
    QVERIFY2(appender.addPath(2, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));

    QCOMPARE(appender.getPagesChanged(), std::set<PDFInteger>({ 0, 2 }));
    QCOMPARE(Helper::count(Helper::content(*result, 0), QByteArray("20 30 40 50 re f")), 1);
    QCOMPARE(Helper::count(Helper::content(*result, 2), QByteArray("20 30 40 50 re f")), 1);
    QCOMPARE(result->getCatalog()->getPage(1)->getContents(), brokenContents);
}

void ContentAppenderTest::appenderFailedWriteFailsAll()
{
    // A batch of 2 pages, the second with a character no font of the system has (U+10FFFD, a private use character of
    // the plane 16): the writer refuses that page (contract 7, "what a new text is"), so NOTHING of the batch is
    // written - flush fails, the errors are under the page 2, the document is still the input, the appender has
    // failed and refuses every later call, finish gives no document
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(3));
    PDFContentAppender appender(input, PDFCMSPointer());
    appender.setBatchPageCount(2);

    QString errorText;
    QVERIFY2(appender.addPath(0, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
    const QString text = QString::fromUcs4(U"A\U0010FFFD");
    QVERIFY2(appender.addText(1, QPointF(100, 20), text, PDFContentNewTextOptions(), PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));

    QVERIFY(!appender.flush(&errorText));
    QVERIFY(!errorText.isEmpty());
    QVERIFY(appender.isFailed());
    QCOMPARE(appender.getPageErrors().size(), size_t(1));
    QCOMPARE(appender.getPageErrors().cbegin()->first, PDFInteger(1));
    QVERIFY(!appender.getPageErrors().cbegin()->second.isEmpty());
    QVERIFY(appender.getDocument() == input);
    QCOMPARE(appender.getFlushCount(), PDFInteger(0));
    QVERIFY(appender.getPagesChanged().empty());
    QCOMPARE(appender.getLoadedPageCount(), size_t(0));

    QVERIFY(!appender.addPath(2, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText));
    QVERIFY(!errorText.isEmpty());
    QVERIFY(!appender.finish(&errorText));
    QVERIFY(!errorText.isEmpty());
}

void ContentAppenderTest::appenderCanceled()
{
    // A control canceled after the second page: the add to the third page (a new page load asks it) returns false
    // with an EMPTY text, the appender has failed, finish gives no document (and no text)
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(5));
    ContentAppenderTestControl control;
    PDFContentAppender appender(input, PDFCMSPointer());
    appender.setOperationControl(&control);

    QString errorText;
    QVERIFY2(appender.addPath(0, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
    QVERIFY2(appender.addPath(1, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
    control.isCanceled = true;

    errorText = QStringLiteral("not cleared");
    QVERIFY(!appender.addPath(2, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText));
    QVERIFY(errorText.isEmpty());
    QVERIFY(appender.isFailed());
    QCOMPARE(appender.getObjectsAdded(), PDFInteger(2));

    errorText = QStringLiteral("not cleared");
    QVERIFY(!appender.finish(&errorText));
    QVERIFY(errorText.isEmpty());
    QCOMPARE(appender.getFlushCount(), PDFInteger(0));
}

void ContentAppenderTest::appenderFinishedRefuses()
{
    // After finish every add and addLayer is refused with a text; the document finish gave stays as it is
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(2));
    PDFContentAppender appender(input, PDFCMSPointer());
    QString errorText;
    QVERIFY2(appender.addPath(0, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));
    QVERIFY(appender.isFinished());

    QVERIFY(!appender.addPath(1, Helper::rectangle(20, 30, 40, 50), Helper::red(), PDFContentAppenderPlacement(), &errorText));
    QVERIFY(!errorText.isEmpty());
    QVERIFY(!appender.addText(1, QPointF(10, 10), QStringLiteral("x"), PDFContentNewTextOptions(), PDFContentAppenderPlacement(), &errorText));
    QVERIFY(!errorText.isEmpty());
    QVERIFY(!appender.addLayer(QStringLiteral("Late"), &errorText).isValid());
    QVERIFY(!errorText.isEmpty());

    QCOMPARE(appender.getObjectsAdded(), PDFInteger(1));
    QCOMPARE(appender.getLoadedPageCount(), size_t(0));
    QVERIFY(appender.getDocument() == result);
    QCOMPARE(Helper::content(*result, 1), Documents::tokens(Documents::appenderPageContent()));
}

void ContentAppenderTest::appenderWithoutEventLoop()
{
    // The batch run of appenderBatchCounts, smaller (P(10), batch 3: at most 3 pages, 4 flushes - 3 while adding, 1 at
    // finish), before any turn of the event loop and with no processEvents: the same result, and every document of
    // an earlier batch is released when the appender is gone - so no session was left for an event loop to delete
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(10));
    const Helper::BatchRun run = Helper::runBatch(input, 3);
    QVERIFY(run.isAllAdded);
    QVERIFY(run.isFinished);
    QCOMPARE(run.maximumLoadedPageCount, size_t(3));
    QCOMPARE(run.flushCount, PDFInteger(4));
    QCOMPARE(run.pagesChanged, size_t(10));
    QCOMPARE(run.pagesWithPath, 10);
    QVERIFY(run.isEveryOldDocumentReleased);
}

void ContentAppenderTest::appenderInWorkerThread()
{
    // The same inside of a std::thread with an appender of its own; the input document is shared (immutable)
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(10));
    Helper::BatchRun run;
    std::thread worker([&run, &input]() { run = Helper::runBatch(input, 3); });
    worker.join();

    QVERIFY(run.isAllAdded);
    QVERIFY(run.isFinished);
    QCOMPARE(run.maximumLoadedPageCount, size_t(3));
    QCOMPARE(run.flushCount, PDFInteger(4));
    QCOMPARE(run.pagesChanged, size_t(10));
    QCOMPARE(run.pagesWithPath, 10);
    QVERIFY(run.isEveryOldDocumentReleased);
}

void ContentAppenderTest::catalogPageIndexLookup()
{
    // P(3000) (tiny pages): every page reference answers its index; the reference of the catalog and a reference,
    // which names no object, answer INVALID_PAGE_INDEX (the answer of the search before the map)
    const PDFDocumentPointer document = Helper::pointer(Documents::createAppenderDocument(3000));
    const PDFCatalog* catalog = document->getCatalog();
    QCOMPARE(catalog->getPageCount(), size_t(3000));
    for (size_t i = 0; i < catalog->getPageCount(); ++i)
    {
        const size_t index = catalog->getPageIndexFromPageReference(catalog->getPage(i)->getPageReference());
        if (index != i)
        {
            QFAIL(qPrintable(QStringLiteral("The page %1 answers %2.").arg(i).arg(index)));
        }
    }

    const PDFObjectReference catalogReference = document->getTrailerDictionary()->get("Root").getReference();
    QVERIFY(catalogReference.isValid());
    QCOMPARE(catalog->getPageIndexFromPageReference(catalogReference), PDFCatalog::INVALID_PAGE_INDEX);
    const PDFObjectReference freeReference(PDFInteger(document->getStorage().getObjects().size()) + 100, 0);
    QCOMPARE(catalog->getPageIndexFromPageReference(freeReference), PDFCatalog::INVALID_PAGE_INDEX);
    QCOMPARE(catalog->getPageIndexFromPageReference(PDFObjectReference()), PDFCatalog::INVALID_PAGE_INDEX);

    // A page tree, which names one page object twice, is refused by the reader of the page tree ("Detected cycles in
    // page tree.", PDFPage::parse): no catalog can have a page twice, so the map never has to choose between two
    // places (it would keep the first one - emplace)
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
    PDFObject kids = Documents::createArrayObject({ PDFObject::createReference(page), PDFObject::createReference(page) });
    const PDFObject& catalogObject = builder.getObjectByReference(builder.getCatalogReference());
    QVERIFY(catalogObject.isDictionary());
    const PDFObject treeRoot = catalogObject.getDictionary()->get("Pages");
    QVERIFY(treeRoot.isReference());
    builder.setObject(treeRoot.getReference(), Documents::createDictionaryObject({ { "Type", PDFObject::createName("Pages") }, { "Kids", std::move(kids) }, { "Count", PDFObject::createInteger(2) } }));
    QVERIFY_THROWS_EXCEPTION(PDFException, builder.build());
}

void ContentAppenderTest::appenderLineAnchors()
{
    // Contract 7, "a line of text by its anchor": "Page 1" in the test family at 10 pt, the anchor (100, 50), the base
    // line, no rotation. The width W of the line is read here from the font file (the sum of the advances of "hmtx",
    // ISO 32000-2, 9.4.4: the text matrix moves by w0 x Tfs). Left: the first glyph starts at the anchor and no transform
    // is written; Center: the line starts W / 2 left of it; Right: W left of it - the end of the line is at the anchor.
    QVERIFY(pdftest::ContentTestFonts::registerEmbeddableFamily());
    const PDFReal width = Helper::getTestFontWidth(QStringLiteral("Page 1"), 10.0);
    QVERIFY(width > 20.0);

    using Anchor = PDFContentAppenderLinePlacement::HorizontalAnchor;
    const std::pair<Anchor, PDFReal> anchors[] = { { Anchor::Left, 0.0 }, { Anchor::Center, 0.5 }, { Anchor::Right, 1.0 } };
    for (const auto& [anchor, h] : anchors)
    {
        const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(1));
        PDFContentAppender appender(input, PDFCMSPointer());
        PDFContentAppenderLinePlacement line;
        line.horizontalAnchor = anchor;

        QString errorText;
        QVERIFY2(appender.addText(0, QPointF(100, 50), QStringLiteral("Page 1"), Helper::testFontOptions(10.0), line, PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
        const PDFDocumentPointer result = appender.finish(&errorText);
        QVERIFY2(result, qPrintable(errorText));

        const Helper::WrittenLine written = Helper::readLine(result, 0);
        QVERIFY(written.isValid);
        QCOMPARE(written.text, QStringLiteral("Page 1"));
        const QPointF origin = written.matrix.map(QPointF(0, 0));
        QVERIFY2(Helper::isNear(origin, QPointF(100.0 - h * width, 50.0), 0.02), qPrintable(Helper::describe(origin)));
        QVERIFY2(Helper::isNear(written.end, QPointF(100.0 + (1.0 - h) * width, 50.0), 0.02), qPrintable(Helper::describe(written.end)));
        QVERIFY(std::abs(written.matrix.m11() - 1.0) < 1e-6 && std::abs(written.matrix.m12()) < 1e-6);
        QCOMPARE(Helper::count(Helper::content(*result, 0), QByteArray("cm")), anchor == Anchor::Left ? 0 : 1);
    }
}

void ContentAppenderTest::appenderLineMiddle()
{
    // VerticalAnchor::Middle: the base line is half of the cap height below the anchor. The cap height of the test
    // family is sCapHeight / unitsPerEm of its "OS/2" table, read here (1409 / 2048; the embedded subset writes it as
    // /CapHeight, ISO 32000-2, 9.8.1, Table 120). Left, 12 pt, the anchor (40, 100): the origin (40, 100 - 6 x cap).
    QVERIFY(pdftest::ContentTestFonts::registerEmbeddableFamily());
    const PDFReal capHeight = Helper::getTestFontCapHeight();
    QVERIFY(capHeight > 0.5 && capHeight < 0.8);

    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(1));
    PDFContentAppender appender(input, PDFCMSPointer());
    PDFContentAppenderLinePlacement line;
    line.verticalAnchor = PDFContentAppenderLinePlacement::VerticalAnchor::Middle;

    QString errorText;
    QVERIFY2(appender.addText(0, QPointF(40, 100), QStringLiteral("HELLO"), Helper::testFontOptions(12.0), line, PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));

    const Helper::WrittenLine written = Helper::readLine(result, 0);
    QVERIFY(written.isValid);
    const QPointF origin = written.matrix.map(QPointF(0, 0));
    QVERIFY2(Helper::isNear(origin, QPointF(40.0, 100.0 - 0.5 * capHeight * 12.0), 0.01), qPrintable(Helper::describe(origin)));
}

void ContentAppenderTest::appenderLineMiddleFallbacks()
{
    // The cap height of the middle (the contract, "a line of text by its anchor"; ISO 32000-2, 9.8.1, Table 120: the
    // values of a font descriptor in 1/1000 of the em):
    //  1. getCapHeight: /CapHeight, when in (0, 2] em; else /Ascent in the same range; else 0.7 - worked out by hand for
    //     descriptors of Type 3 fonts built here (no font of the machine), and nullptr;
    //  2. a Type 3 fallback font (the test family with an "fvar" table: PDF4QT Test Variable) has no /CapHeight: the base
    //     line is half of its written /Ascent x 12 below the anchor (/Ascent read from the written font descriptor);
    //  3. the cap height of the line placement wins, when it is in (0, 2]; 3.0 is not, the font's /CapHeight decides.
    using Appender = PDFContentAppender;
    QCOMPARE(Appender::getCapHeight(nullptr), 0.7);

    const PDFDocumentPointer fontDocument = Helper::pointer(Documents::createAppenderDocument(1));
    const auto createFont = [&fontDocument](const Documents::DictionaryEntries& descriptor)
    {
        const PDFObject font = Documents::createDictionaryObject({ { "Type", PDFObject::createName("Font") },
                                                                   { "Subtype", PDFObject::createName("Type3") },
                                                                   { "FontBBox", Documents::createIntegerArrayObject({ 0, 0, 1000, 1000 }) },
                                                                   { "FontMatrix", Documents::createNumberArrayObject({ 0.001, 0.0, 0.0, 0.001, 0.0, 0.0 }) },
                                                                   { "CharProcs", Documents::createDictionaryObject({}) },
                                                                   { "Encoding", Documents::createDictionaryObject({ { "Differences", Documents::createArrayObject({ PDFObject::createInteger(32) }) } }) },
                                                                   { "FirstChar", PDFObject::createInteger(32) },
                                                                   { "LastChar", PDFObject::createInteger(32) },
                                                                   { "Widths", Documents::createIntegerArrayObject({ 0 }) },
                                                                   { "FontDescriptor", Documents::createDictionaryObject(descriptor) } });
        return PDFFont::createFont(font, "F1", fontDocument.data());
    };
    const auto number = [](PDFInteger value) { return PDFObject::createInteger(value); };
    QVERIFY(std::abs(Appender::getCapHeight(createFont({ { "CapHeight", number(650) }, { "Ascent", number(800) } }).data()) - 0.65) < 1e-12);
    QVERIFY(std::abs(Appender::getCapHeight(createFont({ { "CapHeight", number(0) }, { "Ascent", number(800) } }).data()) - 0.8) < 1e-12);
    QVERIFY(std::abs(Appender::getCapHeight(createFont({ { "CapHeight", number(5000) }, { "Ascent", number(800) } }).data()) - 0.8) < 1e-12);
    QVERIFY(std::abs(Appender::getCapHeight(createFont({ { "CapHeight", number(5000) }, { "Ascent", number(3000) } }).data()) - 0.7) < 1e-12);
    QVERIFY(std::abs(Appender::getCapHeight(createFont({ { "Ascent", number(-200) } }).data()) - 0.7) < 1e-12);

    // 2. The Type 3 font: half of its /Ascent
    QVERIFY(pdftest::ContentTestFonts::registerVariableFamily());
    {
        const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(1));
        PDFContentAppender appender(input, PDFCMSPointer());
        PDFContentAppenderLinePlacement line;
        line.verticalAnchor = PDFContentAppenderLinePlacement::VerticalAnchor::Middle;
        PDFContentNewTextOptions options = Helper::testFontOptions(12.0);
        options.font.family = pdftest::ContentTestFonts::getVariableFamily();
        QString errorText;
        QVERIFY2(appender.addText(0, QPointF(40, 100), QStringLiteral("HELLO"), options, line, PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
        const PDFDocumentPointer result = appender.finish(&errorText);
        QVERIFY2(result, qPrintable(errorText));

        const PDFDictionary* resources = result->getDictionaryFromObject(result->getCatalog()->getPage(0)->getResources());
        const PDFDictionary* fonts = resources ? result->getDictionaryFromObject(resources->get("Font")) : nullptr;
        QVERIFY(fonts && fonts->getCount() == 1);
        const PDFDictionary* font = result->getDictionaryFromObject(fonts->getValue(0));
        QVERIFY(font);
        QCOMPARE(font->get("Subtype"), PDFObject::createName("Type3"));
        const PDFDictionary* descriptor = result->getDictionaryFromObject(font->get("FontDescriptor"));
        QVERIFY(descriptor && !descriptor->hasKey("CapHeight"));
        const PDFObject& ascentObject = result->getObject(descriptor->get("Ascent"));
        QVERIFY(ascentObject.isReal() || ascentObject.isInt());
        const PDFReal ascent = ascentObject.isReal() ? ascentObject.getReal() : PDFReal(ascentObject.getInteger());
        QVERIFY(ascent > 500.0 && ascent < 1000.0);

        const Helper::WrittenLine written = Helper::readLine(result, 0);
        QVERIFY(written.isValid);
        const QPointF origin = written.matrix.map(QPointF(0, 0));
        QVERIFY2(Helper::isNear(origin, QPointF(40.0, 100.0 - 0.5 * ascent * 0.001 * 12.0), 0.01), qPrintable(Helper::describe(origin)));
    }

    // 3. The cap height of the placement: 0.5 wins; 3.0 is outside of (0, 2] - the /CapHeight of the test family
    QVERIFY(pdftest::ContentTestFonts::registerEmbeddableFamily());
    const std::pair<PDFReal, PDFReal> placements[] = { { 0.5, 0.5 }, { 3.0, Helper::getTestFontCapHeight() } };
    for (const auto& [given, used] : placements)
    {
        const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(1));
        PDFContentAppender appender(input, PDFCMSPointer());
        PDFContentAppenderLinePlacement line;
        line.verticalAnchor = PDFContentAppenderLinePlacement::VerticalAnchor::Middle;
        line.capHeight = given;
        QString errorText;
        QVERIFY2(appender.addText(0, QPointF(40, 100), QStringLiteral("HELLO"), Helper::testFontOptions(12.0), line, PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
        const PDFDocumentPointer result = appender.finish(&errorText);
        QVERIFY2(result, qPrintable(errorText));
        const QPointF origin = Helper::readLine(result, 0).matrix.map(QPointF(0, 0));
        QVERIFY2(Helper::isNear(origin, QPointF(40.0, 100.0 - 0.5 * used * 12.0), 0.01), qPrintable(QStringLiteral("%1: ").arg(given) + Helper::describe(origin)));
    }
}

void ContentAppenderTest::appenderLineRotations()
{
    // Each rotation with the anchor Center / Middle at (100, 120), "Page 7" at 10 pt: the text matrix of the first glyph
    // in the page space (Tm by the matrix of the object, ISO 32000-2, 9.4.2) is [cos sin -sin cos] of the rotation
    // counterclockwise (8.3.3) and its origin anchor + R(-W / 2, -cap x 5), worked out by hand (Helper::expectedOrigin);
    // the end of the line is the origin + R(W, 0)
    QVERIFY(pdftest::ContentTestFonts::registerEmbeddableFamily());
    const PDFReal width = Helper::getTestFontWidth(QStringLiteral("Page 7"), 10.0);
    const PDFReal middle = 0.5 * Helper::getTestFontCapHeight() * 10.0;
    const QPointF anchor(100.0, 120.0);

    for (const int rotation : { 0, 90, 180, 270 })
    {
        const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(1));
        PDFContentAppender appender(input, PDFCMSPointer());
        PDFContentAppenderLinePlacement line;
        line.horizontalAnchor = PDFContentAppenderLinePlacement::HorizontalAnchor::Center;
        line.verticalAnchor = PDFContentAppenderLinePlacement::VerticalAnchor::Middle;
        line.rotation = rotation;

        QString errorText;
        QVERIFY2(appender.addText(0, anchor, QStringLiteral("Page 7"), Helper::testFontOptions(10.0), line, PDFContentAppenderPlacement(), &errorText), qPrintable(errorText));
        const PDFDocumentPointer result = appender.finish(&errorText);
        QVERIFY2(result, qPrintable(errorText));

        const Helper::WrittenLine written = Helper::readLine(result, 0);
        QVERIFY(written.isValid);
        const QPointF direction = Helper::expectedDirection(rotation);
        const QString message = QStringLiteral("rotation %1: [%2 %3 %4 %5 %6 %7]").arg(rotation).arg(written.matrix.m11()).arg(written.matrix.m12()).arg(written.matrix.m21())
                                    .arg(written.matrix.m22()).arg(written.matrix.dx()).arg(written.matrix.dy());
        QVERIFY2(std::abs(written.matrix.m11() - direction.x()) < 1e-6 && std::abs(written.matrix.m12() - direction.y()) < 1e-6 &&
                 std::abs(written.matrix.m21() + direction.y()) < 1e-6 && std::abs(written.matrix.m22() - direction.x()) < 1e-6, qPrintable(message));

        const QPointF origin = Helper::expectedOrigin(anchor, 0.5, width, middle, rotation);
        QVERIFY2(Helper::isNear(written.matrix.map(QPointF(0, 0)), origin, 0.02), qPrintable(message + QStringLiteral(" expected ") + Helper::describe(origin)));
        QVERIFY2(Helper::isNear(written.end, origin + direction * width, 0.02), qPrintable(message + QStringLiteral(" end ") + Helper::describe(written.end)));
    }
}

void ContentAppenderTest::appenderLineBreakRefused()
{
    // One line only: U+000A, U+000D and U+2028 (AddText takes each as a line break) are refused with a text before
    // anything is loaded; the appender goes on, and finish writes nothing
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(1));
    PDFContentAppender appender(input, PDFCMSPointer());
    for (const QString& text : { QStringLiteral("Page\n1"), QStringLiteral("Page\r1"), QString(QStringLiteral("Page")) + QChar(0x2028) + QStringLiteral("1") })
    {
        QString errorText;
        QVERIFY(!appender.addText(0, QPointF(100, 50), text, PDFContentNewTextOptions(), PDFContentAppenderLinePlacement(), PDFContentAppenderPlacement(), &errorText));
        QCOMPARE(errorText, QStringLiteral("A line of text cannot contain a line break."));
    }
    QCOMPARE(appender.getLoadedPageCount(), size_t(0));
    QCOMPARE(appender.getObjectsAdded(), PDFInteger(0));
    QVERIFY(!appender.isFailed());

    QString errorText;
    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));
    QCOMPARE(appender.getFlushCount(), PDFInteger(0));
    QCOMPARE(Helper::content(*result, 0), Documents::tokens(Documents::appenderPageContent()));
}

void ContentAppenderTest::appenderLineRotationRefused()
{
    // A rotation other than a right angle is refused with a text, nothing is loaded; 360 is no rotation of the contract
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(1));
    PDFContentAppender appender(input, PDFCMSPointer());
    for (const int rotation : { 45, -90, 360 })
    {
        PDFContentAppenderLinePlacement line;
        line.rotation = rotation;
        QString errorText;
        QVERIFY(!appender.addText(0, QPointF(100, 50), QStringLiteral("x"), PDFContentNewTextOptions(), line, PDFContentAppenderPlacement(), &errorText));
        QCOMPARE(errorText, QStringLiteral("A line of text can be turned by 0, 90, 180 or 270 degrees only."));
    }
    QCOMPARE(appender.getLoadedPageCount(), size_t(0));
    QVERIFY(!appender.isFailed());
}

void ContentAppenderTest::appenderLineRefusedTaggingTakesBack()
{
    // A line with a transform (Center, 90 degrees) and an artifact type Table 363 does not have: MarkArtifact refuses
    // with its text, and the text, its transform and the wrap of the old content are taken back - the page is written
    // as it was (no flush), the appender goes on
    QVERIFY(pdftest::ContentTestFonts::registerEmbeddableFamily());
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderDocument(1));
    PDFContentAppender appender(input, PDFCMSPointer());
    PDFContentAppenderLinePlacement line;
    line.horizontalAnchor = PDFContentAppenderLinePlacement::HorizontalAnchor::Center;
    line.rotation = 90;
    PDFContentAppenderPlacement placement;
    placement.tagging = PDFContentAppenderPlacement::Tagging::Artifact;
    placement.artifactType = "Nonsense";

    QString errorText;
    QVERIFY(!appender.addText(0, QPointF(100, 50), QStringLiteral("Page 1"), Helper::testFontOptions(10.0), line, placement, &errorText));
    QCOMPARE(errorText, QStringLiteral("The type of the artifact is not valid."));
    QCOMPARE(appender.getObjectsAdded(), PDFInteger(0));
    QVERIFY(!appender.isFailed());

    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));
    QCOMPARE(appender.getFlushCount(), PDFInteger(0));
    QCOMPARE(Helper::content(*result, 0), Documents::tokens(Documents::appenderPageContent()));
}

void ContentAppenderTest::appenderLineArtifactAndLayer()
{
    // A line with a layer and the artifact Pagination / Footer, turned by 90 degrees: the tagged sequence outside, the
    // layer wrapper inside of it (contract 7: the layer first, the tagging second; 8.11.3.2), the transform of the line
    // inside of the layer ("q ... cm BT ... ET Q"), and the text matrix of the turned line (8.3.3)
    QVERIFY(pdftest::ContentTestFonts::registerEmbeddableFamily());
    PDFObjectReference layer;
    const PDFDocumentPointer input = Helper::pointer(Documents::createAppenderLayerDocument(1, &layer));
    PDFContentAppender appender(input, PDFCMSPointer());
    PDFContentAppenderLinePlacement line;
    line.horizontalAnchor = PDFContentAppenderLinePlacement::HorizontalAnchor::Right;
    line.rotation = 90;
    PDFContentAppenderPlacement placement;
    placement.layer = layer;
    placement.tagging = PDFContentAppenderPlacement::Tagging::Artifact;
    placement.artifactType = "Pagination";
    placement.artifactSubtype = "Footer";

    QString errorText;
    QVERIFY2(appender.addText(0, QPointF(150, 30), QStringLiteral("12"), Helper::testFontOptions(10.0), line, placement, &errorText), qPrintable(errorText));
    const PDFDocumentPointer result = appender.finish(&errorText);
    QVERIFY2(result, qPrintable(errorText));

    const QByteArray tokens = Helper::content(*result, 0);
    const qsizetype artifact = Helper::find(tokens, QByteArray("/Artifact << /Type /Pagination /Subtype /Footer >> BDC"));
    const qsizetype layerStart = tokens.indexOf("/OC /", artifact);
    const qsizetype matrix = Helper::find(tokens, QByteArray("cm"), layerStart);
    const qsizetype begin = Helper::find(tokens, QByteArray("BT"), matrix);
    const qsizetype end = Helper::find(tokens, QByteArray("ET"), begin);
    const qsizetype layerEnd = Helper::find(tokens, QByteArray("EMC"), end);
    const qsizetype artifactEnd = Helper::find(tokens, QByteArray("EMC"), layerEnd + 1);
    QVERIFY2(artifact > 0 && layerStart > artifact && matrix > layerStart && begin > matrix && end > begin && layerEnd > end && artifactEnd > layerEnd, tokens.constData());

    // Right, base line, 90 degrees: the end of the line is the anchor, the line goes up the page
    const Helper::WrittenLine written = Helper::readLine(result, 0);
    QVERIFY(written.isValid);
    const PDFReal width = Helper::getTestFontWidth(QStringLiteral("12"), 10.0);
    QVERIFY2(Helper::isNear(written.end, QPointF(150, 30), 0.02), qPrintable(Helper::describe(written.end)));
    QVERIFY2(Helper::isNear(written.matrix.map(QPointF(0, 0)), QPointF(150, 30 - width), 0.02), qPrintable(Helper::describe(written.matrix.map(QPointF(0, 0)))));
}

int main(int argc, char** argv)
{
    // The offscreen platform of Qt finds no font of the system on Windows without a font folder (a new text is written
    // in fallback fonts made from the fonts of the system: appenderTextOnPage, appenderFailedWriteFailsAll)
#ifdef Q_OS_WIN
    if (qEnvironmentVariableIsEmpty("QT_QPA_FONTDIR"))
    {
        qputenv("QT_QPA_FONTDIR", qgetenv("WINDIR").isEmpty() ? QByteArray("C:/Windows/Fonts") : qgetenv("WINDIR") + "/Fonts");
    }
#endif

    QGuiApplication application(argc, argv);
    ContentAppenderTest test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "tst_contentappendertest.moc"
