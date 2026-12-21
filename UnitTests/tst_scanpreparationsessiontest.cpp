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

// Prepare Scanned Pages in the core, joint stage O5 + O6 + O8 (GUI_overhaul/ocr_tool/o5_o6_o8_plan.md). The skeleton
// of K12: the stored defaults of the tool with their load rule, the check of a plan of a run (bounded, finite), the
// permissions a run needs (ISO 32000-2, Table 22: bit 4 Modify for the boxes and the content of the pages, bit 11
// Assemble for the page a split inserts), the catalog row, the answers of the tool without a plan and with a plan of
// another document. The package PREPCORE: the session (the revision and its pages, the checks and the bounds of the
// settings, the edited flags, the copy, the reset, the undo, the kept counts, the detection with Stop, the rule of the
// same size, the preview, the plan) and the write of the tool (ISO 32000-2: CropBox 14.11.2, the page objects of a
// split 7.7.3.3, the content streams of a deskew 7.8.2 / 8.4.4; Rotate and UserUnit of Table 31 never changed), a
// hostile page, the outdated results of Recognize Text, the order of the deletions. Every expected value is the
// contract of pdfscanpreparationsession.h / pdfdocumenttool_preparescans.h, the frames of Prepare Scanned Pages or
// hand-written geometry of the test pages; no row reads or writes a file.

#include "pdfcatalog.h"
#include "pdfconstants.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool_preparescans.h"
#include "pdfdocumenttoolcatalog.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrenvironment.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrsession.h"
#include "pdfocrtextlayerwriter.h"
#include "pdfpage.h"
#include "pdfscanpreparationsession.h"

#include <QtTest>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QPointer>
#include <QThreadPool>

#include <cmath>
#include <functional>
#include <limits>
#include <numeric>
#include <optional>

using namespace pdf;

/// A page of the documents of the rows
struct SessionTestPage
{
    QSizeF size = QSizeF(420, 320);
    std::optional<QRectF> mediaBox;     ///< The media box as written (a hostile box), else (0, 0, size)
    QByteArray content;
    bool withImage = false;
    bool structParents = false;
    bool withLink = false;
    PageRotation rotation = PageRotation::None;
    double userUnit = 1.0;
    bool contentsArray = false;     ///< FX13d: /Contents is an array of the one content stream (ISO 32000-2, Table 31)
    bool withHelvetica = false;     ///< FX13d: the font /F1 (Helvetica, a standard font) in the resources
};

class ScanPreparationSessionTest : public QObject
{
    Q_OBJECT

private slots:
    void storedDefaultsRoundTrip();
    void storedDefaultsLoadRule();
    void planShape();
    void planNumbers();
    void splitNeedsAssemble();
    void catalogRowOfTheTool();
    void toolWithoutPlan();
    void toolPlanOfAnotherDocument();
    void noRevisionRefusals();
    void revisionKeepsOrDropsPages();
    void settingsChecksAndBounds();
    void notFiniteNumbersRefusedByEveryEntry();
    void taggedPageStaysWhole();
    void editFlagsAndSignals();
    void splitModeTakesTheProposal();
    void copyToCheckedPages();
    void resetAndUndo();
    void undoStepsAreBounded();
    void defaultsApplyToPagesNotEdited();
    void countsFollowTheFacts();
    void detectionProposals();
    void detectionRefusals();
    void detectionStopAndNewRevision();
    void sameSizeIsTheMedian();
    void automaticCropAndUserUnit();
    void hostilePages();
    void previewRendersThePreparedPage();
    void previewNewestWinsAndRevisionDrops();
    void planAndWrite();
    void writeStraightensWithoutReencoding();
    void layerSkippedOrRemoved();
    void writeOutdatesRecognizedText();
    void sessionDestroyedWhileWorking();
    void planOutlivesTheSession();
    void cancelTwice();

    // Fix wave FX13a
    void revisionKeepsOnlyTheSamePage();
    void detectionSaysWhyItKnowsLess();
    void writeCountsWhatItDid();

    // FX13d (review R13d)
    void layerKeptWhenTheWriteLeavesThePage();
    void skipPlanSplitsNothing();
    void textOutsideCropOnlyWithText();
    void revisionRewritesAContentStream();

private:
    static PDFDocumentPointer createDocument(int pageCount);
    static PDFDocumentPointer createDocument(const std::vector<SessionTestPage>& pages);
    static PDFDocumentToolContext createContext(const PDFDocumentPointer& document);
    static PDFOCRRevisionEnvironmentPointer createEnvironment(const PDFDocumentPointer& document);

    /// A plan of the document: one output page per source page, nothing changed
    static PDFScanPreparationToolPlan createPlan(const PDFDocumentPointer& document, int pageCount);

    /// A page with one black rectangle (PDF user space, y up)
    static SessionTestPage createBoxPage(QSizeF size, const QRectF& box);

    /// The rectangle of a box page in the visible coordinates of the session (y down)
    static QRectF toVisible(QSizeF size, const QRectF& box);

    /// A scan: a gray image over the page and horizontal bars turned clockwise by \p angle
    static SessionTestPage createScanPage(double angle);

    /// The document with a text layer from PDF4QT on the page
    static PDFDocumentPointer writeLayer(const PDFDocumentPointer& document, PDFInteger pageIndex);

    /// Waits (processing events) until the detection of the session has ended
    static bool waitForDetection(PDFScanPreparationSession* session, QSignalSpy& finished);

    /// The global pool has no work left (the works of the task runners)
    static bool waitForWorks();

    static int timeout(int milliseconds = 60000);
    static bool isNear(const QRectF& actual, const QRectF& expected, double tolerance);
    static QString describe(const QRectF& rect);
};

int ScanPreparationSessionTest::timeout(int milliseconds)
{
    return milliseconds * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
}

bool ScanPreparationSessionTest::isNear(const QRectF& actual, const QRectF& expected, double tolerance)
{
    return std::abs(actual.left() - expected.left()) <= tolerance && std::abs(actual.top() - expected.top()) <= tolerance &&
           std::abs(actual.right() - expected.right()) <= tolerance && std::abs(actual.bottom() - expected.bottom()) <= tolerance;
}

QString ScanPreparationSessionTest::describe(const QRectF& rect)
{
    return QStringLiteral("(%1, %2, %3 x %4)").arg(rect.x()).arg(rect.y()).arg(rect.width()).arg(rect.height());
}

PDFDocumentPointer ScanPreparationSessionTest::createDocument(int pageCount)
{
    PDFDocumentBuilder builder;
    for (int i = 0; i < pageCount; ++i)
    {
        builder.appendPage(QRectF(0, 0, 200, 100));
    }
    return PDFDocumentPointer(new PDFDocument(builder.build()));
}

PDFDocumentPointer ScanPreparationSessionTest::createDocument(const std::vector<SessionTestPage>& pages)
{
    PDFDocumentBuilder builder;

    // A gray image shared by the pages that draw it
    QByteArray imageData(64 * 64, '\x80');
    PDFDictionaryBuilder imageDictionary;
    imageDictionary.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
    imageDictionary.addEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Image"));
    imageDictionary.addEntry(PDFInplaceOrMemoryString("Width"), PDFObject::createInteger(64));
    imageDictionary.addEntry(PDFInplaceOrMemoryString("Height"), PDFObject::createInteger(64));
    imageDictionary.addEntry(PDFInplaceOrMemoryString("ColorSpace"), PDFObject::createName("DeviceGray"));
    imageDictionary.addEntry(PDFInplaceOrMemoryString("BitsPerComponent"), PDFObject::createInteger(8));
    imageDictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(imageData.size()));
    const PDFObjectReference imageReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(imageDictionary), std::move(imageData))));

    for (const SessionTestPage& spec : pages)
    {
        const PDFObjectReference pageReference = builder.appendPage(spec.mediaBox.value_or(QRectF(QPointF(0, 0), spec.size)));

        PDFDictionaryBuilder contentDictionary;
        contentDictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(spec.content.size()));
        const PDFObjectReference contentReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(contentDictionary), QByteArray(spec.content))));

        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Contents");
        if (spec.contentsArray)
        {
            factory << std::vector<PDFObjectReference>({ contentReference });
        }
        else
        {
            factory << contentReference;
        }
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Resources");
        factory.beginDictionary();
        if (spec.withHelvetica)
        {
            // ISO 32000-2, 9.6.2.2: Helvetica is a standard Type 1 font, used without its program
            PDFObjectFactory font;
            font.beginDictionary();
            font.beginDictionaryItem("Type");
            font << WrapName("Font");
            font.endDictionaryItem();
            font.beginDictionaryItem("Subtype");
            font << WrapName("Type1");
            font.endDictionaryItem();
            font.beginDictionaryItem("BaseFont");
            font << WrapName("Helvetica");
            font.endDictionaryItem();
            font.beginDictionaryItem("Encoding");
            font << WrapName("WinAnsiEncoding");
            font.endDictionaryItem();
            font.endDictionary();
            const PDFObjectReference fontReference = builder.addObject(font.takeObject());
            factory.beginDictionaryItem("Font");
            factory.beginDictionary();
            factory.beginDictionaryItem("F1");
            factory << fontReference;
            factory.endDictionaryItem();
            factory.endDictionary();
            factory.endDictionaryItem();
        }
        if (spec.withImage)
        {
            factory.beginDictionaryItem("XObject");
            factory.beginDictionary();
            factory.beginDictionaryItem("Im1");
            factory << imageReference;
            factory.endDictionaryItem();
            factory.endDictionary();
            factory.endDictionaryItem();
        }
        factory.endDictionary();
        factory.endDictionaryItem();
        if (spec.structParents)
        {
            factory.beginDictionaryItem("StructParents");
            factory << PDFInteger(0);
            factory.endDictionaryItem();
        }
        factory.endDictionary();
        builder.mergeTo(pageReference, factory.takeObject());

        if (spec.withLink)
        {
            PDFObjectFactory annotation;
            annotation.beginDictionary();
            annotation.beginDictionaryItem("Type");
            annotation << WrapName("Annot");
            annotation.endDictionaryItem();
            annotation.beginDictionaryItem("Subtype");
            annotation << WrapName("Link");
            annotation.endDictionaryItem();
            annotation.beginDictionaryItem("Rect");
            annotation << QRectF(20, 20, 50, 20);
            annotation.endDictionaryItem();
            annotation.endDictionary();
            const PDFObjectReference annotationReference = builder.addObject(annotation.takeObject());

            PDFObjectFactory annotations;
            annotations.beginDictionary();
            annotations.beginDictionaryItem("Annots");
            annotations << std::vector<PDFObjectReference>({ annotationReference });
            annotations.endDictionaryItem();
            annotations.endDictionary();
            builder.mergeTo(pageReference, annotations.takeObject());
        }

        if (spec.rotation != PageRotation::None)
        {
            builder.setPageRotation(pageReference, spec.rotation);
        }
        if (spec.userUnit != 1.0)
        {
            builder.setPageUserUnit(pageReference, spec.userUnit);
        }
    }

    return PDFDocumentPointer(new PDFDocument(builder.build()));
}

PDFDocumentToolContext ScanPreparationSessionTest::createContext(const PDFDocumentPointer& document)
{
    PDFDocumentToolInputDocument input;
    input.document = document;
    PDFDocumentToolContext context;
    context.documents.push_back(input);
    return context;
}

PDFOCRRevisionEnvironmentPointer ScanPreparationSessionTest::createEnvironment(const PDFDocumentPointer& document)
{
    PDFOCRRevisionSettings settings;
    settings.document = document;
    return PDFOCRRevisionEnvironment::create(settings);
}

PDFScanPreparationToolPlan ScanPreparationSessionTest::createPlan(const PDFDocumentPointer& document, int pageCount)
{
    PDFScanPreparationToolPlan plan;
    plan.ticket.revision = 1;
    plan.ticket.document = document;
    for (int i = 0; i < pageCount; ++i)
    {
        PDFScanPreparation::OutputPage page;
        page.sourcePageIndex = i;
        plan.plan.pages.push_back(page);
    }
    return plan;
}

SessionTestPage ScanPreparationSessionTest::createBoxPage(QSizeF size, const QRectF& box)
{
    SessionTestPage page;
    page.size = size;
    page.content = QStringLiteral("0 g %1 %2 %3 %4 re f\n").arg(box.x()).arg(box.y()).arg(box.width()).arg(box.height()).toLatin1();
    return page;
}

QRectF ScanPreparationSessionTest::toVisible(QSizeF size, const QRectF& box)
{
    // ISO 32000-2, 8.3.2.3: the default user space has its y axis up; the visible coordinates of the session
    // have their origin in the top left corner of the page
    return QRectF(box.x(), size.height() - box.y() - box.height(), box.width(), box.height());
}

SessionTestPage ScanPreparationSessionTest::createScanPage(double angle)
{
    SessionTestPage page;
    page.withImage = true;
    const QPointF center(210, 160);
    const QTransform matrix = QTransform::fromTranslate(-center.x(), -center.y()) * QTransform().rotate(-angle) * QTransform::fromTranslate(center.x(), center.y());
    page.content = "q 420 0 0 320 0 0 cm /Im1 Do Q\n";
    page.content += QStringLiteral("q %1 %2 %3 %4 %5 %6 cm 0 g\n").arg(matrix.m11()).arg(matrix.m12()).arg(matrix.m21()).arg(matrix.m22()).arg(matrix.dx()).arg(matrix.dy()).toLatin1();
    for (int i = 0; i < 9; ++i)
    {
        page.content += QStringLiteral("%1 %2 260 6 re\n").arg(center.x() - 130).arg(center.y() - 90 + i * 22).toLatin1();
    }
    page.content += "f Q\n";
    return page;
}

PDFDocumentPointer ScanPreparationSessionTest::writeLayer(const PDFDocumentPointer& document, PDFInteger pageIndex)
{
    PDFOCRPageResult result;
    result.pageIndex = pageIndex;
    result.state = PDFOCRPageState::Done;
    result.provenance.engineId = QStringLiteral("test");
    PDFOCRBlock block;
    block.id = result.allocateId();
    PDFOCRLine line;
    line.id = result.allocateId();
    PDFOCRWord word;
    word.id = result.allocateId();
    word.text = QStringLiteral("Layer");
    word.originalText = word.text;
    word.quad = PDFOCRQuad::fromRect(QRectF(40, 40, 60, 20));
    line.words.push_back(word);
    line.updateGeometryFromWords();
    block.lines.push_back(line);
    block.updateGeometryFromLines();
    result.blocks.push_back(block);

    PDFDocumentModifier modifier(document.data());
    PDFOCRTextLayerWriter::PageRequest request;
    request.pageIndex = pageIndex;
    request.result = result;
    PDFOCRTextLayerWriter::apply(modifier.getBuilder(), document.data(), { request }, PDFOCRTextLayerWriter::Options());
    modifier.finalize();
    return modifier.getDocument();
}

bool ScanPreparationSessionTest::waitForDetection(PDFScanPreparationSession* session, QSignalSpy& finished)
{
    QElapsedTimer timer;
    timer.start();
    while (finished.isEmpty() && timer.elapsed() < timeout())
    {
        finished.wait(50);
    }
    return !finished.isEmpty() && !session->isDetecting();
}

bool ScanPreparationSessionTest::waitForWorks()
{
    return QThreadPool::globalInstance()->waitForDone(timeout());
}

void ScanPreparationSessionTest::storedDefaultsRoundTrip()
{
    PDFScanPreparationDefaults defaults;
    defaults.deskewMinimum = 0.25;
    defaults.cropMode = PDFScanPreparationPageSettings::CropMode::SameSize;
    defaults.cropMargin = 28.0;
    defaults.isCropOddEven = true;
    defaults.gutterWidth = 17.0;
    defaults.isSecondFirst = true;
    defaults.isGridShown = true;
    defaults.gridSpacing = 14.0;
    QVERIFY(!(defaults == PDFScanPreparationDefaults()));
    QVERIFY(PDFScanPreparationDefaults::fromJson(defaults.toJson()) == defaults);

    defaults.cropMode = PDFScanPreparationPageSettings::CropMode::Automatic;
    QVERIFY(PDFScanPreparationDefaults::fromJson(defaults.toJson()) == defaults);
    QVERIFY(PDFScanPreparationDefaults::fromJson(PDFScanPreparationDefaults().toJson()) == PDFScanPreparationDefaults());
}

void ScanPreparationSessionTest::storedDefaultsLoadRule()
{
    // A stored value is untrusted: a missing value, a value of another type, a number that is not finite or lies
    // outside of its range gives the default of that field alone
    const PDFScanPreparationDefaults defaults;
    QVERIFY(PDFScanPreparationDefaults::fromJson(QJsonObject()) == defaults);

    QJsonObject object = defaults.toJson();
    object[QStringLiteral("deskewMinimum")] = PDFScanPreparationDefaults::MAXIMUM_DESKEW_MINIMUM + 0.5;    // above the range
    object[QStringLiteral("cropMargin")] = QStringLiteral("17");                                            // not a number
    object[QStringLiteral("gutterWidth")] = -1.0;                                                           // below the range
    object[QStringLiteral("gridSpacing")] = 1.0e9;                                                          // above the range
    object[QStringLiteral("cropOddEven")] = 1;                                                              // not a boolean
    object[QStringLiteral("secondFirst")] = true;                                                           // valid beside the invalid ones
    PDFScanPreparationDefaults loaded = PDFScanPreparationDefaults::fromJson(object);
    QCOMPARE(loaded.deskewMinimum, defaults.deskewMinimum);
    QCOMPARE(loaded.cropMargin, defaults.cropMargin);
    QCOMPARE(loaded.gutterWidth, defaults.gutterWidth);
    QCOMPARE(loaded.gridSpacing, defaults.gridSpacing);
    QCOMPARE(loaded.isCropOddEven, defaults.isCropOddEven);
    QVERIFY(loaded.isSecondFirst);

    // The ends of the ranges are values of the ranges
    object = defaults.toJson();
    object[QStringLiteral("deskewMinimum")] = PDFScanPreparationDefaults::MAXIMUM_DESKEW_MINIMUM;
    object[QStringLiteral("cropMargin")] = 0.0;
    object[QStringLiteral("gutterWidth")] = PDFScanPreparationSession::MAXIMUM_GUTTER;
    loaded = PDFScanPreparationDefaults::fromJson(object);
    QCOMPARE(loaded.deskewMinimum, PDFScanPreparationDefaults::MAXIMUM_DESKEW_MINIMUM);
    QCOMPARE(loaded.cropMargin, 0.0);
    QCOMPARE(loaded.gutterWidth, PDFScanPreparationSession::MAXIMUM_GUTTER);

    // The manual crop is a rectangle of ONE page: it is no default. Stored (by a hand, never by toJson), it is read as
    // "nothing stored"; an unknown mode too.
    PDFScanPreparationDefaults manual;
    manual.cropMode = PDFScanPreparationPageSettings::CropMode::Manual;
    QCOMPARE(PDFScanPreparationDefaults::fromJson(manual.toJson()).cropMode, PDFScanPreparationPageSettings::CropMode::None);
    for (const QString& mode : { QStringLiteral("manual"), QStringLiteral("everything"), QString() })
    {
        object[QStringLiteral("cropMode")] = mode;
        QCOMPARE(PDFScanPreparationDefaults::fromJson(object).cropMode, defaults.cropMode);
    }
    object[QStringLiteral("cropMode")] = QStringLiteral("same-size");
    QCOMPARE(PDFScanPreparationDefaults::fromJson(object).cropMode, PDFScanPreparationPageSettings::CropMode::SameSize);
}

void ScanPreparationSessionTest::planShape()
{
    const PDFDocumentPointer document = createDocument(3);

    // No ticket, no pages: no plan
    QVERIFY(!PDFScanPreparationToolPlan().isValid());
    PDFScanPreparationToolPlan plan = createPlan(document, 3);
    QVERIFY(plan.isValid());
    QVERIFY(!plan.hasSplitPage());
    PDFScanPreparationToolPlan noTicket = plan;
    noTicket.ticket = PDFOCRPlanTicket();
    QVERIFY(!noTicket.isValid());
    PDFScanPreparationToolPlan noPages = plan;
    noPages.plan.pages.clear();
    QVERIFY(!noPages.isValid());

    // A split page has two output pages, one after the other
    PDFScanPreparationToolPlan split = plan;
    split.plan.pages.insert(split.plan.pages.begin() + 1, split.plan.pages[0]);
    QVERIFY(split.isValid());
    QVERIFY(split.hasSplitPage());

    // THE BOUND of the output: at most two pages per source page (a plan of a hostile caller cannot multiply the pages)
    PDFScanPreparationToolPlan tripled = split;
    tripled.plan.pages.insert(tripled.plan.pages.begin(), tripled.plan.pages[0]);
    QVERIFY(!tripled.isValid());

    // The source pages stay in their order and exist
    PDFScanPreparationToolPlan swapped = plan;
    std::swap(swapped.plan.pages[0], swapped.plan.pages[2]);
    QVERIFY(!swapped.isValid());
    PDFScanPreparationToolPlan negative = plan;
    negative.plan.pages[0].sourcePageIndex = -1;
    QVERIFY(!negative.isValid());
}

void ScanPreparationSessionTest::planNumbers()
{
    const PDFDocumentPointer document = createDocument(2);
    const PDFScanPreparationToolPlan plan = createPlan(document, 2);
    const double infinity = std::numeric_limits<double>::infinity();
    const double notANumber = std::numeric_limits<double>::quiet_NaN();

    // The angle is finite and within the largest angle of a deskew; its ends are angles
    for (const double angle : { PDFScanPreparation::MaximumDeskewAngle, -PDFScanPreparation::MaximumDeskewAngle, 0.0, 1.84 })
    {
        PDFScanPreparationToolPlan valid = plan;
        valid.plan.pages[1].deskewAngle = angle;
        QVERIFY2(valid.isValid(), qPrintable(QString::number(angle)));
    }
    for (const double angle : { PDFScanPreparation::MaximumDeskewAngle + 0.01, -PDFScanPreparation::MaximumDeskewAngle - 0.01, infinity, -infinity, notANumber })
    {
        PDFScanPreparationToolPlan invalid = plan;
        invalid.plan.pages[1].deskewAngle = angle;
        QVERIFY2(!invalid.isValid(), qPrintable(QString::number(angle)));
    }

    // Every coordinate of the two rectangles is a number (a matrix written into the content of a page is made of them)
    for (const double value : { infinity, notANumber })
    {
        for (int rect = 0; rect < 2; ++rect)
        {
            for (int coordinate = 0; coordinate < 4; ++coordinate)
            {
                double values[4] = { 10.0, 20.0, 100.0, 50.0 };
                values[coordinate] = value;
                PDFScanPreparationToolPlan invalid = plan;
                (rect == 0 ? invalid.plan.pages[0].visibleRect : invalid.plan.pages[0].regionRect) = QRectF(values[0], values[1], values[2], values[3]);
                QVERIFY2(!invalid.isValid(), qPrintable(QStringLiteral("%1 %2").arg(rect).arg(coordinate)));
            }
        }
    }
    PDFScanPreparationToolPlan rects = plan;
    rects.plan.pages[0].visibleRect = QRectF(10.0, 20.0, 100.0, 50.0);
    rects.plan.pages[0].regionRect = QRectF(10.0, 20.0, 50.0, 50.0);
    QVERIFY(rects.isValid());
}

void ScanPreparationSessionTest::splitNeedsAssemble()
{
    using Permission = PDFSecurityHandler::Permission;
    const PDFDocumentPointer document = createDocument(2);

    // Table 22: the boxes and the content of the pages are bit 4; the page a split inserts is bit 11 too
    const PDFDocumentToolPrepareScans plain(createPlan(document, 2));
    QCOMPARE(plain.getRequiredPermissions(QVariantMap()), std::vector<Permission>({ Permission::Modify }));

    PDFScanPreparationToolPlan splitPlan = createPlan(document, 2);
    splitPlan.plan.pages.push_back(splitPlan.plan.pages.back());
    const PDFDocumentToolPrepareScans split(splitPlan);
    QCOMPARE(split.getRequiredPermissions(QVariantMap()), std::vector<Permission>({ Permission::Modify, Permission::Assemble }));

    // The tool of the registry (no plan) asks for what every run needs
    QCOMPARE(PDFDocumentToolPrepareScans().getRequiredPermissions(QVariantMap()), std::vector<Permission>({ Permission::Modify }));
    QVERIFY(plain.isPageChange(QVariantMap()));
}

void ScanPreparationSessionTest::catalogRowOfTheTool()
{
    // The plan of the stage: a tool of Organize Pages in the document tab, which changes the document and its pages
    // (as Crop Pages: a certification that forbids page changes is removed, a signature is invalidated), needs the
    // permission Modify and offers Recognize Text and Compress afterwards (frame convert-prepare-scans-done)
    const PDFDocumentToolCatalogEntry* tool = PDFDocumentToolCatalog::findTool(u"pages.prepare-scans");
    QVERIFY(tool);
    QCOMPARE(QString::fromLatin1(PDFDocumentToolPrepareScans::TOOL_ID), QStringLiteral("pages.prepare-scans"));
    QCOMPARE(tool->getCategory(), PDFDocumentToolCategory::Pages);
    QCOMPARE(tool->getSourceTitle(), QStringLiteral("Prepare Scanned Pages"));
    QVERIFY(!tool->hasOwnTab());
    QCOMPARE(tool->getInputKind(), PDFDocumentToolInputKind::One);
    QCOMPARE(tool->getResultKind(), PDFDocumentToolResultKind::ChangeDocument);
    QCOMPARE(tool->getExternalDependency(), PDFDocumentToolExternalDependency::None);
    QVERIFY(tool->isPageChange());
    QCOMPARE(tool->getRequiredPermissions(), std::vector<PDFSecurityHandler::Permission>({ PDFSecurityHandler::Permission::Modify }));
    QCOMPARE(tool->getDefaultSuccessors(), QStringList({ QStringLiteral("convert.ocr"), QStringLiteral("optimize.compress") }));
    QCOMPARE(tool->getLockedAccess(), PDFDocumentToolLockedAccess::Unavailable);
    QCOMPARE(PDFDocumentToolCatalog::getToolIndex(u"pages.prepare-scans"), PDFDocumentToolCatalog::getToolIndex(u"pages.boxes") + 1);
}

void ScanPreparationSessionTest::toolWithoutPlan()
{
    const PDFDocumentPointer document = createDocument(1);

    // The tool of the registry: a run of it writes nothing and says why
    const PDFDocumentToolPrepareScans tool;
    QCOMPARE(tool.getId(), QStringLiteral("pages.prepare-scans"));
    QVERIFY(tool.getParameters().empty());
    QVERIFY(!tool.getPlan().isValid());
    const PDFDocumentToolResult result = tool.execute(createContext(document), QVariantMap(), nullptr, nullptr);
    QCOMPARE(result.status, PDFDocumentToolResultStatus::NothingToDo);
    QCOMPARE(result.message, PDFDocumentToolPrepareScans::getNoPlanText());
    QVERIFY(!result.message.isEmpty());
    QVERIFY(result.documents.empty());

    // A plan that fails its check is no plan either (here: three output pages of one page)
    PDFScanPreparationToolPlan tripled = createPlan(document, 1);
    tripled.plan.pages.push_back(tripled.plan.pages[0]);
    tripled.plan.pages.push_back(tripled.plan.pages[0]);
    const PDFDocumentToolResult refused = PDFDocumentToolPrepareScans(tripled).execute(createContext(document), QVariantMap(), nullptr, nullptr);
    QCOMPARE(refused.status, PDFDocumentToolResultStatus::NothingToDo);
    QVERIFY(refused.documents.empty());
}

void ScanPreparationSessionTest::toolPlanOfAnotherDocument()
{
    // A plan belongs to one revision: a run on another document object writes nothing and says that the document
    // changed (the same pages in another object are another revision)
    const PDFDocumentPointer planned = createDocument(2);
    const PDFDocumentPointer current = createDocument(2);
    const PDFDocumentToolPrepareScans tool(createPlan(planned, 2));

    const PDFDocumentToolResult stale = tool.execute(createContext(current), QVariantMap(), nullptr, nullptr);
    QCOMPARE(stale.status, PDFDocumentToolResultStatus::Failed);
    QCOMPARE(stale.message, PDFDocumentToolPrepareScans::getStalePlanText());
    QVERIFY(stale.documents.empty());

    // On its own document the plan is taken: a plan that changes no page writes nothing and says so
    const PDFDocumentToolResult own = tool.execute(createContext(planned), QVariantMap(), nullptr, nullptr);
    QCOMPARE(own.status, PDFDocumentToolResultStatus::NothingToDo);
    QCOMPARE(own.message, PDFDocumentToolPrepareScans::getNoPlanText());
    QVERIFY(own.documents.empty());
}

void ScanPreparationSessionTest::noRevisionRefusals()
{
    // Without a revision every request is refused with its reason - nothing is done, nothing is kept, nothing emitted
    PDFScanPreparationSession session(nullptr);
    QSignalSpy pagesSpy(&session, &PDFScanPreparationSession::pagesChanged);
    QSignalSpy pageSpy(&session, &PDFScanPreparationSession::pageChanged);
    std::vector<PDFOCRPartOutcome> outcomes;
    outcomes.push_back(session.setRevision(PDFOCRRevisionEnvironmentPointer(), PDFOCRDocumentFacts()));
    outcomes.push_back(session.setPreparedRevision(PDFOCRRevisionEnvironmentPointer(), PDFOCRDocumentFacts()));
    outcomes.push_back(session.setCheckedPages({ 0 }));
    outcomes.push_back(session.setPageSettings(0, PDFScanPreparationPageSettings()));
    outcomes.push_back(session.checkPageSettings(0, PDFScanPreparationPageSettings()));
    int changedPages = -1;
    int refusedPages = -1;
    outcomes.push_back(session.copyToCheckedPages(0, PDFScanPreparationCopy::All, &changedPages, &refusedPages));
    outcomes.push_back(session.resetPages({ 0 }));
    outcomes.push_back(session.undo());
    outcomes.push_back(session.redo());
    outcomes.push_back(session.startDetection({ 0 }));
    outcomes.push_back(session.requestPreview(0, QSize(100, 100)));
    outcomes.push_back(session.getForecast().outcome);

    QCOMPARE(outcomes.size(), size_t(12));
    for (const PDFOCRPartOutcome& outcome : outcomes)
    {
        QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
        QVERIFY(!outcome.reason.isEmpty());
    }

    QCOMPARE(changedPages, 0);
    QCOMPARE(refusedPages, 0);
    QCOMPARE(session.getRevision(), quint64(0));
    QCOMPARE(session.getPageCount(), PDFInteger(0));
    QVERIFY(!session.hasChanges());
    QVERIFY(!session.canUndo() && !session.canRedo());
    QVERIFY(!session.isDetecting() && !session.isRunning());
    QVERIFY(!session.getForecast().canPrepare());
    QVERIFY(!session.createPlan(PDFScanPreparation::LayerAction::Skip).isValid());
    QVERIFY(session.getChangedPagesWithTextLayer().empty());
    QCOMPARE(session.getPageFacts(0).pageIndex, PDFInteger(-1));
    QCOMPARE(pagesSpy.count() + pageSpy.count(), 0);

    // The defaults do not need a revision (they are the start of the next one)
    PDFScanPreparationDefaults defaults;
    defaults.cropMargin = 20.0;
    QVERIFY(session.setDefaults(defaults).isDone());
    QCOMPARE(session.getDefaults(), defaults);
}

void ScanPreparationSessionTest::revisionKeepsOrDropsPages()
{
    PDFScanPreparationSession session(nullptr);
    QSignalSpy revisionSpy(&session, &PDFScanPreparationSession::revisionChanged);
    QSignalSpy undoSpy(&session, &PDFScanPreparationSession::undoChanged);

    const PDFDocumentPointer first = createDocument({ SessionTestPage(), SessionTestPage(), SessionTestPage() });
    QVERIFY(session.setRevision(createEnvironment(first), PDFOCRDocumentFacts()).isDone());
    QCOMPARE(revisionSpy.count(), 1);
    QCOMPARE(session.getRevision(), quint64(1));
    QCOMPARE(session.getPageCount(), PDFInteger(3));
    QCOMPARE(session.getEnvironment()->getDocument(), first.data());

    // A fresh start: every page checked (the frame: "48 pages · 48 checked"), nothing changed, no plan
    QCOMPARE(session.getCheckedPages(), std::set<PDFInteger>({ 0, 1, 2 }));
    PDFScanPreparationForecast forecast = session.getForecast();
    QVERIFY(forecast.outcome.isDone());
    QCOMPARE(forecast.revision, quint64(1));
    QCOMPARE(forecast.sourcePages, 3);
    QCOMPARE(forecast.outputPages, 3);
    QCOMPARE(forecast.changedPages, 0);
    QCOMPARE(forecast.checkedPages, 3);
    QVERIFY(!forecast.canPrepare());
    QVERIFY(!session.hasChanges());
    QVERIFY(!session.createPlan(PDFScanPreparation::LayerAction::Skip).isValid());

    PDFScanPreparationPageSettings settings = session.getPageSettings(1);
    settings.isDeskewOn = true;
    settings.deskewAngle = 2.0;
    QVERIFY(session.setPageSettings(1, settings).isDone());
    QVERIFY(session.canUndo());
    QCOMPARE(undoSpy.count(), 1);

    // The same page count, not the own write: the settings are kept by the index; the undo is of the old revision
    const PDFDocumentPointer second = createDocument({ SessionTestPage(), SessionTestPage(), SessionTestPage() });
    QVERIFY(session.setRevision(createEnvironment(second), PDFOCRDocumentFacts()).isDone());
    QCOMPARE(revisionSpy.count(), 2);
    QCOMPARE(session.getRevision(), quint64(2));
    QCOMPARE(session.getPageSettings(1).deskewAngle, 2.0);
    QVERIFY(session.getPageFacts(1).isStraightened);
    QCOMPARE(session.getForecast().straightenedPages, 1);
    QVERIFY(!session.canUndo());
    QCOMPARE(undoSpy.count(), 2);

    // Another page count: everything is dropped
    const PDFDocumentPointer shorter = createDocument({ SessionTestPage(), SessionTestPage() });
    QVERIFY(session.setRevision(createEnvironment(shorter), PDFOCRDocumentFacts()).isDone());
    QCOMPARE(session.getPageCount(), PDFInteger(2));
    QVERIFY(!session.getPageSettings(1).isDeskewOn);
    QVERIFY(!session.hasChanges());

    // The own write: the prepared pages are the new originals, also with the same page count
    QVERIFY(session.setPageSettings(1, settings).isDone());
    QVERIFY(session.hasChanges());
    const PDFDocumentPointer prepared = createDocument({ SessionTestPage(), SessionTestPage() });
    QVERIFY(session.setPreparedRevision(createEnvironment(prepared), PDFOCRDocumentFacts()).isDone());
    QCOMPARE(session.getRevision(), quint64(4));
    QVERIFY(!session.getPageSettings(1).isDeskewOn);
    QVERIFY(!session.hasChanges());
    QCOMPARE(session.getForecast().straightenedPages, 0);
}

void ScanPreparationSessionTest::settingsChecksAndBounds()
{
    // Page 0: 420 x 320 points
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(createDocument({ SessionTestPage() })), PDFOCRDocumentFacts()).isDone());
    QSignalSpy pageSpy(&session, &PDFScanPreparationSession::pageChanged);
    const PDFScanPreparationPageSettings original = session.getPageSettings(0);
    const quint64 generation = session.getSettingsGeneration();

    using SplitMode = PDFScanPreparationPageSettings::SplitMode;
    using CropMode = PDFScanPreparationPageSettings::CropMode;
    struct Case
    {
        const char* name;
        std::function<void(PDFScanPreparationPageSettings&)> change;
        bool isValid;
    };
    const std::vector<Case> cases =
    {
        { "angle at the end of its range", [](PDFScanPreparationPageSettings& s) { s.isDeskewOn = true; s.deskewAngle = -PDFScanPreparation::MaximumDeskewAngle; }, true },
        { "angle beyond its range", [](PDFScanPreparationPageSettings& s) { s.isDeskewOn = true; s.deskewAngle = PDFScanPreparation::MaximumDeskewAngle + 0.01; }, false },
        { "split line at the edge distance", [](PDFScanPreparationPageSettings& s) { s.splitMode = SplitMode::SideBySide; s.splitPosition = PDFScanPreparationSession::MINIMUM_EDGE; }, true },
        { "split line too near the left edge", [](PDFScanPreparationPageSettings& s) { s.splitMode = SplitMode::SideBySide; s.splitPosition = 0.5; }, false },
        { "split line too near the right edge", [](PDFScanPreparationPageSettings& s) { s.splitMode = SplitMode::SideBySide; s.splitPosition = 419.5; }, false },
        { "split line of one above another inside of the height", [](PDFScanPreparationPageSettings& s) { s.splitMode = SplitMode::OneAboveAnother; s.splitPosition = 318.0; }, true },
        { "split line of one above another beyond the height", [](PDFScanPreparationPageSettings& s) { s.splitMode = SplitMode::OneAboveAnother; s.splitPosition = 400.0; }, false },
        { "gutter negative", [](PDFScanPreparationPageSettings& s) { s.gutterWidth = -1.0; }, false },
        { "gutter above 200 mm", [](PDFScanPreparationPageSettings& s) { s.gutterWidth = PDFScanPreparationSession::MAXIMUM_GUTTER + 1.0; }, false },
        { "gutter as wide as the split page", [](PDFScanPreparationPageSettings& s) { s.splitMode = SplitMode::OneAboveAnother; s.splitPosition = 160.0; s.gutterWidth = 320.0; }, false },
        { "margin at 100 mm", [](PDFScanPreparationPageSettings& s) { s.cropMode = CropMode::Automatic; s.cropMargin = PDFScanPreparationSession::MAXIMUM_MARGIN; }, true },
        { "margin above 100 mm", [](PDFScanPreparationPageSettings& s) { s.cropMode = CropMode::Automatic; s.cropMargin = PDFScanPreparationSession::MAXIMUM_MARGIN + 1.0; }, false },
        { "manual crop inside of the page", [](PDFScanPreparationPageSettings& s) { s.cropMode = CropMode::Manual; s.manualCrop = QRectF(0, 0, 420, 320); }, true },
        { "manual crop outside of the page", [](PDFScanPreparationPageSettings& s) { s.cropMode = CropMode::Manual; s.manualCrop = QRectF(300, 100, 200, 100); }, false },
        { "manual crop smaller than the smallest crop", [](PDFScanPreparationPageSettings& s) { s.cropMode = CropMode::Manual; s.manualCrop = QRectF(10, 10, PDFScanPreparationSession::MINIMUM_CROP - 0.5, 50); }, false },
        { "manual crop of a split page (frame -menus)", [](PDFScanPreparationPageSettings& s) { s.splitMode = SplitMode::SideBySide; s.splitPosition = 210.0; s.cropMode = CropMode::Manual; s.manualCrop = QRectF(10, 10, 100, 100); }, false },
    };

    for (const Case& testCase : cases)
    {
        PDFScanPreparationPageSettings settings = original;
        testCase.change(settings);
        const PDFOCRPartOutcome check = session.checkPageSettings(0, settings);
        QVERIFY2(check.isDone() == testCase.isValid, testCase.name);
        if (!testCase.isValid)
        {
            // Refused with the reason; the session is as it was and said nothing
            QCOMPARE(check.status, PDFOCRPartStatus::Refused);
            QVERIFY2(!check.reason.isEmpty(), testCase.name);
            const PDFOCRPartOutcome set = session.setPageSettings(0, settings);
            QCOMPARE(set.status, PDFOCRPartStatus::Refused);
            QCOMPARE(set.reason, check.reason);
            QVERIFY2(session.getPageSettings(0) == original, testCase.name);
            QCOMPARE(session.getSettingsGeneration(), generation);
            QCOMPARE(pageSpy.count(), 0);
        }
    }

    // A page that is not a page of the document
    QCOMPARE(session.checkPageSettings(-1, original).status, PDFOCRPartStatus::Refused);
    QCOMPARE(session.setPageSettings(1, original).status, PDFOCRPartStatus::Refused);
    QVERIFY(!session.canUndo());

    // "Manual" without a rectangle starts as the crop shown now (here the whole page)
    PDFScanPreparationPageSettings manual = original;
    manual.cropMode = CropMode::Manual;
    manual.manualCrop = QRectF();
    QVERIFY(session.setPageSettings(0, manual).isDone());
    QCOMPARE(session.getPageSettings(0).manualCrop, QRectF(0, 0, 420, 320));
    QVERIFY(!session.getPageFacts(0).isCropped);
}

void ScanPreparationSessionTest::taggedPageStaysWhole()
{
    // A page of the structure tree (/StructParents, ISO 32000-2 14.7.5.4) is not split - PDFScanPreparation::apply
    // would leave it whole: the session shows it whole with the warning, and its plan has one output page
    SessionTestPage tagged;
    tagged.size = QSizeF(600, 400);
    tagged.structParents = true;
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(createDocument({ tagged, SessionTestPage() })), PDFOCRDocumentFacts()).isDone());
    PDFScanPreparationPageSettings settings = session.getPageSettings(0);
    settings.splitMode = PDFScanPreparationPageSettings::SplitMode::SideBySide;
    settings.isDeskewOn = true;
    settings.deskewAngle = 1.0;
    QVERIFY(session.setPageSettings(0, settings).isDone());

    const PDFScanPreparationPageFacts facts = session.getPageFacts(0);
    QVERIFY(!facts.isSplit);
    QCOMPARE(facts.outputPageCount, 1);
    QVERIFY(facts.warnings & quint32(PDFScanPreparationWarning::TaggedPageNotSplit));
    QCOMPARE(session.getForecast().outputPages, 2);
    QCOMPARE(session.getForecast().splitPages, 0);
    const PDFScanPreparationToolPlan plan = session.createPlan(PDFScanPreparation::LayerAction::Skip);
    QVERIFY(plan.isValid());
    QVERIFY(!plan.hasSplitPage());
    QCOMPARE(plan.plan.pages.size(), size_t(2));
}

void ScanPreparationSessionTest::notFiniteNumbersRefusedByEveryEntry()
{
    // A NaN passes the range check of the old core (PDFScanPreparation::apply compares std::abs(angle) > 10): every
    // entry of the session and the tool refuses a number that is not finite itself
    const double notANumber = std::numeric_limits<double>::quiet_NaN();
    const double infinity = std::numeric_limits<double>::infinity();
    const PDFDocumentPointer document = createDocument({ SessionTestPage() });
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(document), PDFOCRDocumentFacts()).isDone());
    const PDFScanPreparationPageSettings original = session.getPageSettings(0);

    for (const double value : { notANumber, infinity, -infinity })
    {
        const QString name = QString::number(value);
        std::vector<PDFScanPreparationPageSettings> variants(5, original);
        variants[0].deskewAngle = value;
        variants[1].splitMode = PDFScanPreparationPageSettings::SplitMode::SideBySide;
        variants[1].splitPosition = value;
        variants[2].gutterWidth = value;
        variants[3].cropMargin = value;
        variants[4].cropMode = PDFScanPreparationPageSettings::CropMode::Manual;
        variants[4].manualCrop = QRectF(10, 10, value, 50);
        for (size_t i = 0; i < variants.size(); ++i)
        {
            QVERIFY2(session.checkPageSettings(0, variants[i]).status == PDFOCRPartStatus::Refused, qPrintable(name + QString::number(i)));
            QVERIFY2(session.setPageSettings(0, variants[i]).status == PDFOCRPartStatus::Refused, qPrintable(name + QString::number(i)));
            QVERIFY(session.getPageSettings(0) == original);
        }

        // The defaults
        std::vector<PDFScanPreparationDefaults> defaults(4);
        defaults[0].deskewMinimum = value;
        defaults[1].cropMargin = value;
        defaults[2].gutterWidth = value;
        defaults[3].gridSpacing = value;
        for (const PDFScanPreparationDefaults& item : defaults)
        {
            QCOMPARE(session.setDefaults(item).status, PDFOCRPartStatus::Refused);
        }
        QVERIFY(session.getDefaults() == PDFScanPreparationDefaults());

        // A plan of a hostile caller with the number: the run refuses it and writes nothing
        PDFScanPreparationToolPlan plan = createPlan(document, 1);
        plan.plan.pages[0].deskewAngle = value;
        const PDFDocumentToolResult result = PDFDocumentToolPrepareScans(plan).execute(createContext(document), QVariantMap(), nullptr, nullptr);
        QCOMPARE(result.status, PDFDocumentToolResultStatus::NothingToDo);
        QVERIFY(result.documents.empty());
    }

    // The defaults outside of their ranges and a manual crop as a default
    PDFScanPreparationDefaults manual;
    manual.cropMode = PDFScanPreparationPageSettings::CropMode::Manual;
    QCOMPARE(session.setDefaults(manual).status, PDFOCRPartStatus::Refused);
    PDFScanPreparationDefaults steep;
    steep.deskewMinimum = PDFScanPreparationDefaults::MAXIMUM_DESKEW_MINIMUM + 0.1;
    QCOMPARE(session.setDefaults(steep).status, PDFOCRPartStatus::Refused);
}

void ScanPreparationSessionTest::editFlagsAndSignals()
{
    PDFScanPreparationSession session(nullptr);
    SessionTestPage spread;
    spread.size = QSizeF(600, 400);
    QVERIFY(session.setRevision(createEnvironment(createDocument({ SessionTestPage(), spread, SessionTestPage() })), PDFOCRDocumentFacts()).isDone());
    QSignalSpy pageSpy(&session, &PDFScanPreparationSession::pageChanged);
    QSignalSpy pagesSpy(&session, &PDFScanPreparationSession::pagesChanged);
    QSignalSpy undoSpy(&session, &PDFScanPreparationSession::undoChanged);

    // The flag of the group that changed is the session's: the flags of the caller are not taken
    const quint64 generation = session.getSettingsGeneration();
    PDFScanPreparationPageSettings settings = session.getPageSettings(0);
    settings.isDeskewOn = true;
    settings.deskewAngle = 1.5;
    settings.isCropEdited = true;
    QVERIFY(session.setPageSettings(0, settings).isDone());
    QCOMPARE(pageSpy.count(), 1);
    QCOMPARE(pageSpy.front().front().toLongLong(), qint64(0));
    QCOMPARE(pagesSpy.count(), 0);
    QCOMPARE(undoSpy.count(), 1);
    QVERIFY(session.getSettingsGeneration() > generation);
    const PDFScanPreparationPageSettings stored = session.getPageSettings(0);
    QVERIFY(stored.isDeskewEdited);
    QVERIFY(!stored.isCropEdited);
    QVERIFY(!stored.isSplitEdited);

    PDFScanPreparationPageFacts facts = session.getPageFacts(0);
    QVERIFY(facts.isChanged && facts.isStraightened && !facts.isSplit && !facts.isCropped);
    QCOMPARE(facts.outputPageCount, 1);
    QCOMPARE(facts.firstOutputPage, PDFInteger(0));
    QCOMPARE(session.getForecast().straightenedPages, 1);
    QCOMPARE(session.getForecast().changedPages, 1);
    QVERIFY(session.getForecast().canPrepare());

    // The same settings once more: nothing changes, nothing is said, no undo step
    const quint64 afterFirst = session.getSettingsGeneration();
    QVERIFY(session.setPageSettings(0, session.getPageSettings(0)).isDone());
    QCOMPARE(pageSpy.count(), 1);
    QCOMPARE(undoSpy.count(), 1);
    QCOMPARE(session.getSettingsGeneration(), afterFirst);
    QVERIFY(session.undo().isDone());
    QVERIFY(!session.canUndo());
    QVERIFY(session.redo().isDone());

    // The spread split side by side: two output pages, the pages behind it move by one (the prefix of the output pages,
    // read before the split too)
    QCOMPARE(session.getPageFacts(2).firstOutputPage, PDFInteger(2));
    settings = session.getPageSettings(1);
    settings.splitMode = PDFScanPreparationPageSettings::SplitMode::SideBySide;
    settings.splitPosition = 300.0;
    QVERIFY(session.setPageSettings(1, settings).isDone());
    facts = session.getPageFacts(1);
    QVERIFY(facts.isSplit && facts.isChanged);
    QCOMPARE(facts.outputPageCount, 2);
    QCOMPARE(facts.firstOutputPage, PDFInteger(1));
    QCOMPARE(facts.outputRects[0], QRectF(0, 0, 300, 400));
    QCOMPARE(facts.outputRects[1], QRectF(300, 0, 300, 400));
    QCOMPARE(session.getPageFacts(2).firstOutputPage, PDFInteger(3));
    QCOMPARE(session.getForecast().outputPages, 4);
    QCOMPARE(session.getForecast().splitPages, 1);

    // "Right page first": the order of the halves
    settings.isSecondFirst = true;
    QVERIFY(session.setPageSettings(1, settings).isDone());
    QCOMPARE(session.getPageFacts(1).outputRects[0], QRectF(300, 0, 300, 400));

    // The plan has the output pages of every page in their order
    const PDFScanPreparationToolPlan plan = session.createPlan(PDFScanPreparation::LayerAction::Skip);
    QVERIFY(plan.isValid());
    QVERIFY(plan.hasSplitPage());
    QCOMPARE(plan.ticket.revision, session.getRevision());
    QCOMPARE(plan.ticket.document.data(), session.getEnvironment()->getDocument());
    QCOMPARE(plan.plan.pages.size(), size_t(4));
    QCOMPARE(plan.plan.pages[0].deskewAngle, 1.5);
    QCOMPARE(plan.plan.pages[1].visibleRect, QRectF(300, 0, 300, 400));
    QCOMPARE(plan.plan.pages[1].regionRect, QRectF(300, 0, 300, 400));
    QCOMPARE(plan.plan.pages[3].sourcePageIndex, PDFInteger(2));
    QVERIFY(plan.plan.pages[3].visibleRect.isEmpty());
}

void ScanPreparationSessionTest::splitModeTakesTheProposal()
{
    // Inventory SP06: a new split mode takes the detected spine of that mode - without a detection the middle; a
    // line moved by the user is the user's
    SessionTestPage spread;
    spread.size = QSizeF(600, 400);
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(createDocument({ spread })), PDFOCRDocumentFacts()).isDone());

    PDFScanPreparationPageSettings settings = session.getPageSettings(0);
    QCOMPARE(settings.splitPosition, 0.0);
    settings.splitMode = PDFScanPreparationPageSettings::SplitMode::SideBySide;
    QVERIFY(session.setPageSettings(0, settings).isDone());
    QCOMPARE(session.getPageSettings(0).splitPosition, 300.0);
    QVERIFY(session.getPageSettings(0).isSplitEdited);

    settings = session.getPageSettings(0);
    settings.splitMode = PDFScanPreparationPageSettings::SplitMode::OneAboveAnother;
    QVERIFY(session.setPageSettings(0, settings).isDone());
    QCOMPARE(session.getPageSettings(0).splitPosition, 200.0);

    settings = session.getPageSettings(0);
    settings.splitPosition = 150.0;
    QVERIFY(session.setPageSettings(0, settings).isDone());
    settings = session.getPageSettings(0);
    settings.gutterWidth = 10.0;
    QVERIFY(session.setPageSettings(0, settings).isDone());
    QCOMPARE(session.getPageSettings(0).splitPosition, 150.0);
    QCOMPARE(session.getPageFacts(0).outputRects[0], QRectF(0, 0, 600, 145));
    QCOMPARE(session.getPageFacts(0).outputRects[1], QRectF(0, 155, 600, 245));

    // A new mode after a moved line: the line of the other axis means nothing, the proposal places it again
    settings = session.getPageSettings(0);
    settings.splitMode = PDFScanPreparationPageSettings::SplitMode::SideBySide;
    QVERIFY(session.setPageSettings(0, settings).isDone());
    QCOMPARE(session.getPageSettings(0).splitPosition, 300.0);
}

void ScanPreparationSessionTest::copyToCheckedPages()
{
    // Pages 0 - 2: 420 x 320, page 3: 200 x 150
    SessionTestPage small;
    small.size = QSizeF(200, 150);
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(createDocument({ SessionTestPage(), SessionTestPage(), SessionTestPage(), small })), PDFOCRDocumentFacts()).isDone());

    PDFScanPreparationPageSettings settings = session.getPageSettings(0);
    settings.isDeskewOn = true;
    settings.deskewAngle = 2.0;
    settings.cropMode = PDFScanPreparationPageSettings::CropMode::Manual;
    settings.manualCrop = QRectF(250, 100, 150, 150);
    QVERIFY(session.setPageSettings(0, settings).isDone());
    QCOMPARE(session.getForecast().changedPages, 1);

    QSignalSpy pagesSpy(&session, &PDFScanPreparationSession::pagesChanged);
    QSignalSpy undoSpy(&session, &PDFScanPreparationSession::undoChanged);

    // An edited angle is copied to every checked page (frame -menus "Angle and the switch of this page")
    int changed = -1;
    int refused = -1;
    QVERIFY(session.copyToCheckedPages(0, PDFScanPreparationCopy::Straightening, &changed, &refused).isDone());
    QCOMPARE(changed, 3);
    QCOMPARE(refused, 0);
    QCOMPARE(pagesSpy.count(), 1);
    for (PDFInteger page = 1; page < 4; ++page)
    {
        QCOMPARE(session.getPageSettings(page).deskewAngle, 2.0);
        QVERIFY(session.getPageSettings(page).isDeskewEdited);
        QCOMPARE(session.getPageSettings(page).cropMode, PDFScanPreparationPageSettings::CropMode::None);
    }
    QCOMPARE(session.getForecast().straightenedPages, 4);

    // The manual crop does not fit page 3: it keeps its own crop and is counted
    QVERIFY(session.copyToCheckedPages(0, PDFScanPreparationCopy::Crop, &changed, &refused).isDone());
    QCOMPARE(changed, 2);
    QCOMPARE(refused, 1);
    QCOMPARE(session.getPageSettings(1).manualCrop, QRectF(250, 100, 150, 150));
    QCOMPARE(session.getPageSettings(3).cropMode, PDFScanPreparationPageSettings::CropMode::None);
    QCOMPARE(session.getForecast().croppedPages, 3);

    // Only the checked pages take the values
    QVERIFY(session.setCheckedPages({ 0, 2 }).isDone());
    settings = session.getPageSettings(0);
    settings.deskewAngle = -3.0;
    QVERIFY(session.setPageSettings(0, settings).isDone());
    QVERIFY(session.copyToCheckedPages(0, PDFScanPreparationCopy::All, &changed, &refused).isDone());
    QCOMPARE(changed, 1);
    QCOMPARE(session.getPageSettings(2).deskewAngle, -3.0);
    QCOMPARE(session.getPageSettings(1).deskewAngle, 2.0);

    // Each copy is ONE undo step of every page it changed
    QVERIFY(session.undo().isDone());
    QCOMPARE(session.getPageSettings(2).deskewAngle, 2.0);
    QVERIFY(session.undo().isDone());
    QVERIFY(session.undo().isDone());
    QCOMPARE(session.getPageSettings(1).cropMode, PDFScanPreparationPageSettings::CropMode::None);
    QCOMPARE(session.getPageSettings(2).cropMode, PDFScanPreparationPageSettings::CropMode::None);
    QCOMPARE(session.getPageSettings(1).deskewAngle, 2.0);
    QVERIFY(session.undo().isDone());
    QCOMPARE(session.getPageSettings(1).deskewAngle, 0.0);
    QCOMPARE(session.getPageSettings(3).deskewAngle, 0.0);
    QCOMPARE(session.getForecast().straightenedPages, 1);

    // Nothing to copy to: refused with the reason
    QVERIFY(session.setCheckedPages({ 0 }).isDone());
    const PDFOCRPartOutcome alone = session.copyToCheckedPages(0, PDFScanPreparationCopy::All, &changed, &refused);
    QCOMPARE(alone.status, PDFOCRPartStatus::Refused);
    QVERIFY(!alone.reason.isEmpty());
    QCOMPARE(changed, 0);
    QCOMPARE(refused, 0);
    QCOMPARE(session.setCheckedPages({ 0, 4 }).status, PDFOCRPartStatus::Refused);
    QCOMPARE(session.getCheckedPages(), std::set<PDFInteger>({ 0 }));
}

void ScanPreparationSessionTest::resetAndUndo()
{
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(createDocument({ SessionTestPage(), SessionTestPage() })), PDFOCRDocumentFacts()).isDone());
    PDFScanPreparationDefaults defaults;
    defaults.cropMode = PDFScanPreparationPageSettings::CropMode::Automatic;
    defaults.cropMargin = 20.0;
    QVERIFY(session.setDefaults(defaults).isDone());

    PDFScanPreparationPageSettings settings = session.getPageSettings(0);
    QCOMPARE(settings.cropMode, PDFScanPreparationPageSettings::CropMode::Automatic);
    settings.isDeskewOn = true;
    settings.deskewAngle = 3.0;
    settings.cropMode = PDFScanPreparationPageSettings::CropMode::Manual;
    settings.manualCrop = QRectF(10, 10, 200, 200);
    QVERIFY(session.setPageSettings(0, settings).isDone());
    QVERIFY(session.setPageSettings(1, settings).isDone());

    // Back to the defaults: one undo step for both pages
    QSignalSpy pagesSpy(&session, &PDFScanPreparationSession::pagesChanged);
    QVERIFY(session.resetPages({ 0, 1 }).isDone());
    QCOMPARE(pagesSpy.count(), 1);
    for (PDFInteger page = 0; page < 2; ++page)
    {
        const PDFScanPreparationPageSettings reset = session.getPageSettings(page);
        QVERIFY(!reset.isDeskewOn && !reset.isDeskewEdited && !reset.isCropEdited && !reset.isSplitEdited);
        QCOMPARE(reset.cropMode, PDFScanPreparationPageSettings::CropMode::Automatic);
        QCOMPARE(reset.cropMargin, 20.0);
    }
    QVERIFY(!session.hasChanges());

    QVERIFY(session.undo().isDone());
    QCOMPARE(session.getPageSettings(0).deskewAngle, 3.0);
    QCOMPARE(session.getPageSettings(1).cropMode, PDFScanPreparationPageSettings::CropMode::Manual);
    QVERIFY(session.canRedo());
    QVERIFY(session.redo().isDone());
    QVERIFY(!session.hasChanges());
    QCOMPARE(session.redo().status, PDFOCRPartStatus::Refused);

    // A reset of a page already at its defaults is no step; a page outside of the document is refused
    QVERIFY(session.resetPages({ 0 }).isDone());
    QVERIFY(session.undo().isDone());
    QVERIFY(session.hasChanges());
    QCOMPARE(session.resetPages({ 2 }).status, PDFOCRPartStatus::Refused);
    QVERIFY(session.hasChanges());

    // A new edit after an undo drops the redo
    QVERIFY(session.canRedo());
    settings = session.getPageSettings(0);
    settings.deskewAngle = 1.0;
    QVERIFY(session.setPageSettings(0, settings).isDone());
    QVERIFY(!session.canRedo());
}

void ScanPreparationSessionTest::undoStepsAreBounded()
{
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(createDocument({ SessionTestPage() })), PDFOCRDocumentFacts()).isDone());
    PDFScanPreparationPageSettings settings = session.getPageSettings(0);
    settings.isDeskewOn = true;
    for (int i = 1; i <= PDFScanPreparationSession::MAXIMUM_UNDO_STEPS + 1; ++i)
    {
        settings.deskewAngle = 0.05 * i;
        QVERIFY(session.setPageSettings(0, settings).isDone());
    }

    // MAXIMUM_UNDO_STEPS steps are kept, the first one is gone: the first edit cannot be undone
    for (int i = 0; i < PDFScanPreparationSession::MAXIMUM_UNDO_STEPS; ++i)
    {
        QVERIFY(session.undo().isDone());
    }
    QVERIFY(!session.canUndo());
    QCOMPARE(session.undo().status, PDFOCRPartStatus::Refused);
    QCOMPARE(session.getPageSettings(0).deskewAngle, 0.05);
}

void ScanPreparationSessionTest::defaultsApplyToPagesNotEdited()
{
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(createDocument({ SessionTestPage(), SessionTestPage() })), PDFOCRDocumentFacts()).isDone());
    PDFScanPreparationPageSettings settings = session.getPageSettings(1);
    settings.cropMode = PDFScanPreparationPageSettings::CropMode::Manual;
    settings.manualCrop = QRectF(10, 10, 100, 100);
    QVERIFY(session.setPageSettings(1, settings).isDone());

    QSignalSpy pagesSpy(&session, &PDFScanPreparationSession::pagesChanged);
    PDFScanPreparationDefaults defaults;
    defaults.cropMode = PDFScanPreparationPageSettings::CropMode::SameSize;
    defaults.cropMargin = 10.0;
    defaults.gutterWidth = 12.0;
    QVERIFY(session.setDefaults(defaults).isDone());
    QCOMPARE(pagesSpy.count(), 1);
    QCOMPARE(session.getDefaults(), defaults);

    // A page not edited yet takes them, an edited crop stays; a change of the defaults is no undo step
    QCOMPARE(session.getPageSettings(0).cropMode, PDFScanPreparationPageSettings::CropMode::SameSize);
    QCOMPARE(session.getPageSettings(0).cropMargin, 10.0);
    QCOMPARE(session.getPageSettings(0).gutterWidth, 12.0);
    QCOMPARE(session.getPageSettings(1).cropMode, PDFScanPreparationPageSettings::CropMode::Manual);
    QCOMPARE(session.getPageSettings(1).gutterWidth, 12.0);
    QVERIFY(session.undo().isDone());
    QVERIFY(!session.canUndo());
    QCOMPARE(session.getPageSettings(0).cropMode, PDFScanPreparationPageSettings::CropMode::SameSize);

    // The same defaults again: nothing is said
    QVERIFY(session.setDefaults(defaults).isDone());
    QCOMPARE(pagesSpy.count(), 1);
}

void ScanPreparationSessionTest::countsFollowTheFacts()
{
    // The counts of the forecast and the facts of the pages are KEPT and changed by each page. R13a-8 (FX13a): after
    // every kind of change they are compared with a FRESH session made of the same document, the same defaults, the
    // same checked pages, the same detected pages and the same settings - a session with no kept state, so a stale
    // fact or count of the kept session differs. The steps: edits, copy, reset, undo / redo, defaults, a detection,
    // the same size with and without odd / even, a change of the checks, a page with a text layer from PDF4QT, a new
    // revision that keeps the pages and one that replaces a page.
    SessionTestPage spread = createBoxPage(QSizeF(600, 400), QRectF(60, 80, 420, 240));
    SessionTestPage linked = createBoxPage(QSizeF(420, 320), QRectF(90, 70, 220, 130));
    linked.withLink = true;
    std::vector<SessionTestPage> pages = { createScanPage(1.5), createBoxPage(QSizeF(420, 320), QRectF(50, 60, 180, 90)), spread, createScanPage(2.0),
                                           createBoxPage(QSizeF(420, 320), QRectF(100, 100, 120, 160)), linked, createBoxPage(QSizeF(420, 320), QRectF(30, 40, 260, 200)),
                                           createBoxPage(QSizeF(420, 320), QRectF(70, 50, 200, 110)) };
    auto makeDocument = [this, &pages]() { return writeLayer(createDocument(pages), 7); };
    PDFDocumentPointer current = makeDocument();
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(current), PDFOCRDocumentFacts()).isDone());

    auto verifyCounts = [&session, &current](const char* step)
    {
        // The fresh session of the same state
        PDFScanPreparationSession fresh(nullptr);
        QVERIFY2(fresh.setRevision(createEnvironment(current), PDFOCRDocumentFacts()).isDone(), step);
        QVERIFY2(fresh.setDefaults(session.getDefaults()).isDone(), step);
        std::vector<PDFInteger> detected;
        for (PDFInteger page = 0; page < session.getPageCount(); ++page)
        {
            if (session.getPageFacts(page).isDetected)
            {
                detected.push_back(page);
            }
        }
        if (!detected.empty())
        {
            QSignalSpy finishedSpy(&fresh, &PDFScanPreparationSession::detectionFinished);
            QVERIFY2(fresh.startDetection(detected).isDone(), step);
            QVERIFY2(waitForDetection(&fresh, finishedSpy), step);
        }
        QVERIFY2(fresh.setCheckedPages(session.getCheckedPages()).isDone(), step);
        for (PDFInteger page = 0; page < session.getPageCount(); ++page)
        {
            QVERIFY2(fresh.setPageSettings(page, session.getPageSettings(page)).isDone(), step);
        }

        for (PDFInteger page = 0; page < session.getPageCount(); ++page)
        {
            const PDFScanPreparationPageFacts kept = session.getPageFacts(page);
            const PDFScanPreparationPageFacts expected = fresh.getPageFacts(page);
            const QByteArray where = QByteArray(step) + " - page " + QByteArray::number(page);
            QVERIFY2(kept.isDetected == expected.isDetected, where.constData());
            QVERIFY2(kept.isChanged == expected.isChanged, where.constData());
            QVERIFY2(kept.isStraightened == expected.isStraightened, where.constData());
            QVERIFY2(kept.isSplit == expected.isSplit, where.constData());
            QVERIFY2(kept.isCropped == expected.isCropped, where.constData());
            QVERIFY2(kept.outputPageCount == expected.outputPageCount, where.constData());
            QVERIFY2(kept.firstOutputPage == expected.firstOutputPage, where.constData());
            QVERIFY2(kept.warnings == expected.warnings, where.constData());
            QVERIFY2(kept.outputRects[0] == expected.outputRects[0] && kept.outputRects[1] == expected.outputRects[1], where.constData());
        }

        const PDFScanPreparationForecast forecast = session.getForecast();
        const PDFScanPreparationForecast expected = fresh.getForecast();
        QVERIFY2(forecast.changedPages == expected.changedPages, step);
        QVERIFY2(forecast.straightenedPages == expected.straightenedPages, step);
        QVERIFY2(forecast.splitPages == expected.splitPages, step);
        QVERIFY2(forecast.croppedPages == expected.croppedPages, step);
        QVERIFY2(forecast.outputPages == expected.outputPages, step);
        QVERIFY2(forecast.pagesWithWarnings == expected.pagesWithWarnings, step);
        QVERIFY2(forecast.checkedPages == expected.checkedPages, step);
        QVERIFY2(forecast.changedPagesWithTextLayer == expected.changedPagesWithTextLayer, step);
        QVERIFY2(session.getChangedPagesWithTextLayer() == fresh.getChangedPagesWithTextLayer(), step);
        QVERIFY2(session.hasChanges() == (expected.changedPages > 0), step);
    };

    PDFScanPreparationPageSettings settings = session.getPageSettings(5);
    settings.isDeskewOn = true;
    settings.deskewAngle = 2.5;
    QVERIFY(session.setPageSettings(5, settings).isDone());
    verifyCounts("deskew of the page with a link");
    QVERIFY(session.getPageFacts(5).warnings & quint32(PDFScanPreparationWarning::AnnotationsNotRotated));
    QCOMPARE(session.getForecast().pagesWithWarnings, 1);

    settings = session.getPageSettings(2);
    settings.splitMode = PDFScanPreparationPageSettings::SplitMode::SideBySide;
    QVERIFY(session.setPageSettings(2, settings).isDone());
    verifyCounts("split");

    settings = session.getPageSettings(6);
    settings.cropMode = PDFScanPreparationPageSettings::CropMode::Manual;
    settings.manualCrop = QRectF(20, 20, 300, 200);
    QVERIFY(session.setPageSettings(6, settings).isDone());
    verifyCounts("manual crop");

    int changed = 0;
    int refused = 0;
    QVERIFY(session.copyToCheckedPages(5, PDFScanPreparationCopy::All, &changed, &refused).isDone());
    verifyCounts("copy of all settings");
    QVERIFY(session.undo().isDone());
    verifyCounts("undo of the copy");
    QVERIFY(session.resetPages({ 2, 5 }).isDone());
    verifyCounts("reset");
    QVERIFY(session.undo().isDone());
    verifyCounts("undo of the reset");
    QVERIFY(session.redo().isDone());
    verifyCounts("redo of the reset");

    PDFScanPreparationDefaults defaults;
    defaults.cropMode = PDFScanPreparationPageSettings::CropMode::Automatic;
    QVERIFY(session.setDefaults(defaults).isDone());
    verifyCounts("defaults");

    // FX13a (R13a-8): the steps the row did not make
    QSignalSpy finishedSpy(&session, &PDFScanPreparationSession::detectionFinished);
    QVERIFY(session.startDetection({ 0, 1, 2, 3, 4, 5, 6, 7 }).isDone());
    QVERIFY(waitForDetection(&session, finishedSpy));
    verifyCounts("detection");

    defaults.cropMode = PDFScanPreparationPageSettings::CropMode::SameSize;
    defaults.isCropOddEven = true;
    QVERIFY(session.setDefaults(defaults).isDone());
    verifyCounts("same size, odd and even");

    QVERIFY(session.setCheckedPages({ 0, 1, 3, 4, 6, 7 }).isDone());
    verifyCounts("checks changed");

    defaults.isCropOddEven = false;
    QVERIFY(session.setDefaults(defaults).isDone());
    verifyCounts("same size without odd and even");

    settings = session.getPageSettings(7);
    settings.isDeskewOn = true;
    settings.deskewAngle = 1.0;
    QVERIFY(session.setPageSettings(7, settings).isDone());
    verifyCounts("the page with a text layer changed");
    QCOMPARE(session.getForecast().changedPagesWithTextLayer, 1);

    settings = session.getPageSettings(2);
    settings.splitMode = PDFScanPreparationPageSettings::SplitMode::SideBySide;
    QVERIFY(session.setPageSettings(2, settings).isDone());
    verifyCounts("split after the same size (the parity of the pages after it moves)");

    // A new revision of the same pages keeps them; one with page 4 replaced by another page starts that page again
    current = makeDocument();
    QVERIFY(session.setRevision(createEnvironment(current), PDFOCRDocumentFacts()).isDone());
    verifyCounts("new revision, the same pages");
    QVERIFY(session.getPageFacts(0).isDetected);

    pages[4] = createBoxPage(QSizeF(500, 300), QRectF(40, 40, 300, 150));
    current = makeDocument();
    QVERIFY(session.setRevision(createEnvironment(current), PDFOCRDocumentFacts()).isDone());
    verifyCounts("new revision, page 4 replaced");
    QVERIFY(!session.getPageFacts(4).isDetected);
}

void ScanPreparationSessionTest::revisionKeepsOnlyTheSamePage()
{
    // R13a-7: a new revision with the same page count keeps the settings and the detection of a page only when it is the
    // same page (its page object, boxes, rotation and content). Pages 0 and 1 of different size are swapped: neither
    // carries the manual crop or the detection of the other - each has what a fresh session gives it. A page rotated
    // by 90 degrees starts again too; the unchanged page keeps its settings.
    const SessionTestPage wide = createBoxPage(QSizeF(420, 320), QRectF(50, 50, 200, 100));
    const SessionTestPage tall = createBoxPage(QSizeF(300, 500), QRectF(40, 60, 100, 200));
    const SessionTestPage other = createBoxPage(QSizeF(420, 320), QRectF(60, 70, 150, 90));
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(createDocument({ wide, tall, other })), PDFOCRDocumentFacts()).isDone());
    QSignalSpy finishedSpy(&session, &PDFScanPreparationSession::detectionFinished);
    QVERIFY(session.startDetection({ 0, 1, 2 }).isDone());
    QVERIFY(waitForDetection(&session, finishedSpy));

    PDFScanPreparationPageSettings first = session.getPageSettings(0);
    first.cropMode = PDFScanPreparationPageSettings::CropMode::Manual;
    first.manualCrop = QRectF(10, 10, 380, 280);
    QVERIFY(session.setPageSettings(0, first).isDone());
    PDFScanPreparationPageSettings second = session.getPageSettings(1);
    second.isDeskewOn = true;
    second.deskewAngle = 1.5;
    QVERIFY(session.setPageSettings(1, second).isDone());
    PDFScanPreparationPageSettings third = session.getPageSettings(2);
    third.isDeskewOn = true;
    third.deskewAngle = -2.0;
    QVERIFY(session.setPageSettings(2, third).isDone());

    // Swapped pages 0 and 1, page 2 the same
    const PDFDocumentPointer swapped = createDocument({ tall, wide, other });
    QVERIFY(session.setRevision(createEnvironment(swapped), PDFOCRDocumentFacts()).isDone());
    PDFScanPreparationSession fresh(nullptr);
    QVERIFY(fresh.setRevision(createEnvironment(swapped), PDFOCRDocumentFacts()).isDone());
    QCOMPARE(session.getPageSettings(0), fresh.getPageSettings(0));
    QCOMPARE(session.getPageSettings(1), fresh.getPageSettings(1));
    QVERIFY(!session.getPageFacts(0).isDetected);
    QVERIFY(!session.getPageFacts(1).isDetected);
    QVERIFY(!session.getPageFacts(0).isChanged);
    QVERIFY(!session.getPageFacts(1).isChanged);
    QVERIFY(session.getPageSettings(2).isDeskewOn);
    QCOMPARE(session.getPageSettings(2).deskewAngle, -2.0);
    QVERIFY(session.getPageFacts(2).isDetected);
    QCOMPARE(session.getForecast().changedPages, 1);

    // The page 2 rotated by 90 degrees: another page now (its visible size swaps)
    SessionTestPage rotated = other;
    rotated.rotation = PageRotation::Rotate90;
    const PDFDocumentPointer turned = createDocument({ tall, wide, rotated });
    QVERIFY(session.setRevision(createEnvironment(turned), PDFOCRDocumentFacts()).isDone());
    QVERIFY(!session.getPageSettings(2).isDeskewOn);
    QVERIFY(!session.getPageFacts(2).isDetected);
    QVERIFY(!session.hasChanges());
}

void ScanPreparationSessionTest::detectionSaysWhyItKnowsLess()
{
    // R13a-14 (b), (c): a page larger than the bound of its mask (here 3 000 x 3 000 inches) is not analyzed at all -
    // DetectionFailed, and its facts say why; a page with a /UserUnit of 2 is detected but its content is not known -
    // the facts say why Automatic and Same size crop nothing. A plain page says nothing.
    SessionTestPage huge;
    huge.size = QSizeF(216000, 216000);
    SessionTestPage scaled = createBoxPage(QSizeF(420, 320), QRectF(100, 120, 160, 60));
    scaled.userUnit = 2.0;
    const PDFDocumentPointer document = createDocument({ huge, scaled, createBoxPage(QSizeF(420, 320), QRectF(100, 120, 160, 60)) });
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(document), PDFOCRDocumentFacts()).isDone());
    PDFScanPreparationDefaults defaults;
    defaults.cropMode = PDFScanPreparationPageSettings::CropMode::Automatic;
    QVERIFY(session.setDefaults(defaults).isDone());

    QSignalSpy finishedSpy(&session, &PDFScanPreparationSession::detectionFinished);
    QVERIFY(session.startDetection({ 0, 1, 2 }).isDone());
    QVERIFY(waitForDetection(&session, finishedSpy));

    const PDFScanPreparationPageFacts tooLarge = session.getPageFacts(0);
    QVERIFY(!tooLarge.isDetected);
    QVERIFY(tooLarge.warnings & quint32(PDFScanPreparationWarning::DetectionFailed));
    QCOMPARE(tooLarge.detectionNote, PDFScanPreparationSession::getTooLargeDetectionText());

    const PDFScanPreparationPageFacts userUnit = session.getPageFacts(1);
    QVERIFY(userUnit.isDetected);
    QVERIFY(userUnit.contentRect.isEmpty());
    QVERIFY(!userUnit.isCropped);
    QCOMPARE(userUnit.detectionNote, PDFScanPreparationSession::getUserUnitDetectionText());

    const PDFScanPreparationPageFacts plain = session.getPageFacts(2);
    QVERIFY(plain.isDetected && plain.isCropped);
    QVERIFY(plain.detectionNote.isEmpty());
}

void ScanPreparationSessionTest::writeCountsWhatItDid()
{
    // R13a-12, R13c-5 and the notes of the run (the owner, 2026-12-20 20:44): the data of the write count SOURCE pages
    // from what PDFScanPreparation::apply did. Page 0 has a stray "ET" (ISO 32000-2, 9.4.1: ET without its BT; a stray
    // "Q" the wrapper absorbs) and is only straightened - the write refuses it, so it is "not changed", not "prepared";
    // page 1 is a spread straightened AND
    // split - one straightened page, one split page; page 2 is cropped; the document has page labels (12.4.2) and the
    // link of page 1 leads to its first half after the split.
    SessionTestPage stray = createBoxPage(QSizeF(420, 320), QRectF(100, 100, 120, 60));
    stray.content += "ET\n";
    SessionTestPage spread = createBoxPage(QSizeF(600, 400), QRectF(60, 80, 420, 240));
    spread.withLink = true;
    const PDFDocumentPointer source = createDocument({ stray, spread, createBoxPage(QSizeF(420, 320), QRectF(50, 50, 200, 100)) });
    PDFDocumentBuilder labelBuilder(source.data());
    PDFObjectFactory labels;
    labels.beginDictionary();
    labels.beginDictionaryItem("Nums");
    labels.beginArray();
    labels << PDFInteger(0);
    labels.beginDictionary();
    labels.beginDictionaryItem("S");
    labels << WrapName("D");
    labels.endDictionaryItem();
    labels.endDictionary();
    labels.endArray();
    labels.endDictionaryItem();
    labels.endDictionary();
    PDFObjectFactory catalogUpdate;
    catalogUpdate.beginDictionary();
    catalogUpdate.beginDictionaryItem("PageLabels");
    catalogUpdate << labels.takeObject();
    catalogUpdate.endDictionaryItem();
    catalogUpdate.endDictionary();
    labelBuilder.mergeTo(labelBuilder.getCatalogReference(), catalogUpdate.takeObject());
    const PDFDocumentPointer document(new PDFDocument(labelBuilder.build()));

    PDFScanPreparationToolPlan plan;
    plan.ticket.revision = 1;
    plan.ticket.document = document;
    PDFScanPreparation::OutputPage first;
    first.sourcePageIndex = 0;
    first.deskewAngle = 0.05;
    plan.plan.pages.push_back(first);
    for (const QRectF& half : PDFScanPreparation::computeSplit(QSizeF(600, 400), PDFScanPreparation::SplitOrientation::SideBySide, 300, 0))
    {
        PDFScanPreparation::OutputPage output;
        output.sourcePageIndex = 1;
        output.deskewAngle = 1.0;
        output.regionRect = half;
        output.visibleRect = half;
        plan.plan.pages.push_back(output);
    }
    PDFScanPreparation::OutputPage cropped;
    cropped.sourcePageIndex = 2;
    cropped.visibleRect = QRectF(20, 20, 300, 200);
    plan.plan.pages.push_back(cropped);
    plan.textPages = { 2 };     // FX13d (R13d-5): the plan names the cropped page as a page with text (the note needs it)
    QVERIFY(plan.isValid());

    const PDFDocumentToolPrepareScans tool(plan);
    const PDFDocumentToolResult result = tool.execute(createContext(document), QVariantMap(), nullptr, nullptr);
    QCOMPARE(result.status, PDFDocumentToolResultStatus::Success);

    using Tool = PDFDocumentToolPrepareScans;
    QCOMPARE(result.data.value(QLatin1String(Tool::DATA_PREPARED_PAGES)).toInt(), 2);
    QCOMPARE(result.data.value(QLatin1String(Tool::DATA_STRAIGHTENED_PAGES)).toInt(), 1);
    QCOMPARE(result.data.value(QLatin1String(Tool::DATA_SPLIT_PAGES)).toInt(), 1);
    QCOMPARE(result.data.value(QLatin1String(Tool::DATA_CROPPED_PAGES)).toInt(), 1);
    QCOMPARE(result.data.value(QLatin1String(Tool::DATA_NOT_CHANGED_PAGES)).toInt(), 1);
    QCOMPARE(result.data.value(QLatin1String(Tool::DATA_PAGE_COUNT)).toInt(), 4);
    QCOMPARE(result.data.value(QLatin1String(Tool::DATA_PAGE_COUNT_BEFORE)).toInt(), 3);
    QVERIFY(result.data.value(QLatin1String(Tool::DATA_LABELS_RENUMBERED)).toBool());

    const Tool::Notes notes = Tool::getNotes(result.data);
    QCOMPARE(notes, Tool::Notes(Tool::Note::DeskewRefused) | Tool::Note::AnnotationsNotRotated | Tool::Note::TextOutsideCrop | Tool::Note::LabelsRenumbered |
                    Tool::Note::DestinationsToFirstHalf);
    QCOMPARE(result.message, QStringLiteral("2 page(s) prepared – the document has 4 page(s)"));

    // The names of the notes are read back, an unknown name is ignored
    QJsonObject data;
    data.insert(QLatin1String(Tool::DATA_NOTES), QJsonArray({ Tool::getNoteName(Tool::Note::CertificationRemoved), QStringLiteral("noSuchNote"), 7 }));
    QCOMPARE(Tool::getNotes(data), Tool::Notes(Tool::Note::CertificationRemoved));
    QCOMPARE(Tool::getNotes(QJsonObject()), Tool::Notes());

    // A plan whose only change is a refused deskew writes nothing: "Nothing was prepared" (no page prepared)
    PDFScanPreparationToolPlan onlyStray;
    onlyStray.ticket = plan.ticket;
    onlyStray.plan.pages = { first, PDFScanPreparation::OutputPage{ 1, QRectF(), 0.0, QRectF() }, PDFScanPreparation::OutputPage{ 2, QRectF(), 0.0, QRectF() } };
    const PDFDocumentToolResult nothing = PDFDocumentToolPrepareScans(onlyStray).execute(createContext(document), QVariantMap(), nullptr, nullptr);
    QCOMPARE(nothing.status, PDFDocumentToolResultStatus::NothingToDo);
}

void ScanPreparationSessionTest::layerKeptWhenTheWriteLeavesThePage()
{
    // R13d-1: apply decides what it cannot do (a deskew of an unbalanced content refused; a page of the structure tree
    // left whole) BEFORE the text layer. Page 0 has a text layer from PDF4QT and a stray "ET" (ISO 32000-2, 9.4.1) and
    // is only straightened; page 1 has a layer, is tagged (14.7.5.4) and only split; both answered RemoveLayer. Neither
    // is changed by the write, so both keep their layers, nothing is "removed", both are "not changed"; page 2 is cropped.
    SessionTestPage stray = createBoxPage(QSizeF(420, 320), QRectF(100, 100, 120, 60));
    stray.content += "ET\n";
    SessionTestPage tagged = createBoxPage(QSizeF(600, 400), QRectF(60, 80, 420, 240));
    tagged.structParents = true;
    const PDFDocumentPointer document = writeLayer(writeLayer(createDocument({ stray, tagged, createBoxPage(QSizeF(420, 320), QRectF(50, 50, 200, 100)) }), 0), 1);
    QVERIFY(PDFOCRTextLayerWriter::getOwnLayerContentReference(document.data(), 0).isValid());
    QVERIFY(PDFOCRTextLayerWriter::getOwnLayerContentReference(document.data(), 1).isValid());

    PDFScanPreparationToolPlan plan;
    plan.ticket.revision = 1;
    plan.ticket.document = document;
    PDFScanPreparation::OutputPage straightened;
    straightened.sourcePageIndex = 0;
    straightened.deskewAngle = 1.0;
    plan.plan.pages.push_back(straightened);
    for (const QRectF& half : PDFScanPreparation::computeSplit(QSizeF(600, 400), PDFScanPreparation::SplitOrientation::SideBySide, 300, 0))
    {
        PDFScanPreparation::OutputPage output;
        output.sourcePageIndex = 1;
        output.regionRect = half;
        output.visibleRect = half;
        plan.plan.pages.push_back(output);
    }
    PDFScanPreparation::OutputPage cropped;
    cropped.sourcePageIndex = 2;
    cropped.visibleRect = QRectF(20, 20, 300, 200);
    plan.plan.pages.push_back(cropped);
    plan.plan.layerActions = { { 0, PDFScanPreparation::LayerAction::RemoveLayer }, { 1, PDFScanPreparation::LayerAction::RemoveLayer } };
    QVERIFY(plan.isValid());

    const PDFDocumentToolResult result = PDFDocumentToolPrepareScans(plan).execute(createContext(document), QVariantMap(), nullptr, nullptr);
    QCOMPARE(result.status, PDFDocumentToolResultStatus::Success);
    const PDFDocument* written = result.documents.front().document.data();
    QCOMPARE(written->getCatalog()->getPageCount(), size_t(3));
    QVERIFY(PDFOCRTextLayerWriter::getOwnLayerContentReference(written, 0).isValid());
    QVERIFY(PDFOCRTextLayerWriter::getOwnLayerContentReference(written, 1).isValid());

    using Tool = PDFDocumentToolPrepareScans;
    QCOMPARE(result.data.value(QLatin1String(Tool::DATA_LAYER_REMOVED_PAGES)).toArray(), QJsonArray());
    QCOMPARE(result.data.value(QLatin1String(Tool::DATA_SKIPPED_PAGES)).toArray(), QJsonArray());
    QCOMPARE(result.data.value(QLatin1String(Tool::DATA_NOT_CHANGED_PAGES)).toInt(), 2);
    QCOMPARE(result.data.value(QLatin1String(Tool::DATA_PREPARED_PAGES)).toInt(), 1);
    const Tool::Notes notes = Tool::getNotes(result.data);
    QVERIFY(notes.testFlag(Tool::Note::DeskewRefused));
    QVERIFY(notes.testFlag(Tool::Note::TaggedPageNotSplit));
    QVERIFY(!notes.testFlag(Tool::Note::TextLayersRemoved));
    for (const PDFDocumentToolFact& fact : result.facts)
    {
        QVERIFY2(fact.id != QStringLiteral("layerRemoved"), qPrintable(fact.value));
    }
}

void ScanPreparationSessionTest::skipPlanSplitsNothing()
{
    // R13d-2: the plan says what is written. Page 0 (a spread) has a text layer from PDF4QT and is split; page 1 is
    // cropped. The plan of Skip gives page 0 its single output page as it is (no split page: Modify alone, Table 22
    // bit 4), the plan of RemoveLayer splits it (bit 11, Assemble too). The run of Skip counts page 0 once as skipped and
    // once as not changed, and leaves the document with its 2 pages.
    const PDFDocumentPointer document = writeLayer(createDocument({ createBoxPage(QSizeF(600, 400), QRectF(60, 80, 420, 240)), createBoxPage(QSizeF(420, 320), QRectF(50, 50, 200, 100)) }), 0);
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(document), PDFOCRDocumentFacts()).isDone());
    PDFScanPreparationPageSettings split = session.getPageSettings(0);
    split.splitMode = PDFScanPreparationPageSettings::SplitMode::SideBySide;
    split.splitPosition = 300.0;
    QVERIFY(session.setPageSettings(0, split).isDone());
    PDFScanPreparationPageSettings crop = session.getPageSettings(1);
    crop.cropMode = PDFScanPreparationPageSettings::CropMode::Manual;
    crop.manualCrop = QRectF(20, 20, 300, 200);
    QVERIFY(session.setPageSettings(1, crop).isDone());
    QCOMPARE(session.getChangedPagesWithTextLayer(), std::vector<PDFInteger>({ 0 }));

    using Permission = PDFSecurityHandler::Permission;
    const PDFScanPreparationToolPlan skip = session.createPlan(PDFScanPreparation::LayerAction::Skip);
    QVERIFY(skip.isValid());
    QVERIFY(!skip.hasSplitPage());
    QCOMPARE(skip.skippedPages, std::vector<PDFInteger>({ 0 }));
    QCOMPARE(skip.plan.pages.size(), size_t(2));
    QCOMPARE(skip.plan.pages.front(), (PDFScanPreparation::OutputPage{ 0, QRectF(), 0.0, QRectF() }));
    QCOMPARE(PDFDocumentToolPrepareScans(skip).getRequiredPermissions(QVariantMap()), std::vector<Permission>({ Permission::Modify }));

    const PDFScanPreparationToolPlan remove = session.createPlan(PDFScanPreparation::LayerAction::RemoveLayer);
    QVERIFY(remove.hasSplitPage());
    QVERIFY(remove.skippedPages.empty());
    QCOMPARE(PDFDocumentToolPrepareScans(remove).getRequiredPermissions(QVariantMap()), std::vector<Permission>({ Permission::Modify, Permission::Assemble }));

    using Tool = PDFDocumentToolPrepareScans;
    const PDFDocumentToolResult result = PDFDocumentToolPrepareScans(skip).execute(createContext(document), QVariantMap(), nullptr, nullptr);
    QCOMPARE(result.status, PDFDocumentToolResultStatus::Success);
    QCOMPARE(result.data.value(QLatin1String(Tool::DATA_PAGE_COUNT)).toInt(), 2);
    QCOMPARE(result.data.value(QLatin1String(Tool::DATA_SKIPPED_PAGES)).toArray(), QJsonArray({ 1 }));
    QCOMPARE(result.data.value(QLatin1String(Tool::DATA_NOT_CHANGED_PAGES)).toInt(), 1);
    QCOMPARE(result.data.value(QLatin1String(Tool::DATA_PREPARED_PAGES)).toInt(), 1);
    QCOMPARE(result.data.value(QLatin1String(Tool::DATA_SPLIT_PAGES)).toInt(), 0);
    QVERIFY(Tool::getNotes(result.data).testFlag(Tool::Note::TextLayerPagesSkipped));
    const PDFDocument* written = result.documents.front().document.data();
    QCOMPARE(written->getCatalog()->getPageCount(), size_t(2));
    QVERIFY(PDFOCRTextLayerWriter::getOwnLayerContentReference(written, 0).isValid());
    QCOMPARE(written->getCatalog()->getPage(0)->getCropBox(), document->getCatalog()->getPage(0)->getCropBox());

    // A plan whose list of skipped pages is not ascending or names a page past the plan is not valid
    PDFScanPreparationToolPlan broken = skip;
    broken.skippedPages = { 1, 0 };
    QVERIFY(!broken.isValid());
    broken.skippedPages = { 2 };
    QVERIFY(!broken.isValid());
}

void ScanPreparationSessionTest::textOutsideCropOnlyWithText()
{
    // R13d-5: "text outside of the cropped area stays in the file" only for a page that has text as far as the tool
    // knows. Page 0 is a scan (an image and filled bars, no text), page 1 a page of Helvetica text; both detected and
    // cropped by hand: the forecast warns on page 1 only, the plan names page 1, the run notes TextOutsideCrop. Without
    // the crop of page 1 nothing is noted although page 0 is cropped.
    SessionTestPage text = createBoxPage(QSizeF(420, 320), QRectF(40, 40, 60, 20));
    text.withHelvetica = true;
    text.content += "BT /F1 12 Tf 40 200 Td (A page with digital text, which the analysis counts.) Tj ET\n";
    const PDFDocumentPointer document = createDocument({ createScanPage(0.0), text });
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(document), PDFOCRDocumentFacts()).isDone());
    QSignalSpy finishedSpy(&session, &PDFScanPreparationSession::detectionFinished);
    QVERIFY(session.startDetection({ 0, 1 }).isDone());
    QVERIFY(waitForDetection(&session, finishedSpy));
    QVERIFY(session.getPageFacts(0).isDetected && session.getPageFacts(1).isDetected);

    PDFScanPreparationPageSettings crop = session.getPageSettings(0);
    crop.cropMode = PDFScanPreparationPageSettings::CropMode::Manual;
    crop.manualCrop = QRectF(30, 30, 300, 200);
    QVERIFY(session.setPageSettings(0, crop).isDone());
    QVERIFY(session.setPageSettings(1, crop).isDone());
    QVERIFY(!(session.getPageFacts(0).warnings & quint32(PDFScanPreparationWarning::TextOutsideCrop)));
    QVERIFY(session.getPageFacts(1).warnings & quint32(PDFScanPreparationWarning::TextOutsideCrop));

    using Tool = PDFDocumentToolPrepareScans;
    const PDFScanPreparationToolPlan plan = session.createPlan(PDFScanPreparation::LayerAction::Skip);
    QCOMPARE(plan.textPages, std::vector<PDFInteger>({ 1 }));
    const PDFDocumentToolResult both = Tool(plan).execute(createContext(document), QVariantMap(), nullptr, nullptr);
    QCOMPARE(both.status, PDFDocumentToolResultStatus::Success);
    QVERIFY(Tool::getNotes(both.data).testFlag(Tool::Note::TextOutsideCrop));

    QVERIFY(session.resetPages({ 1 }).isDone());
    const PDFScanPreparationToolPlan imageOnly = session.createPlan(PDFScanPreparation::LayerAction::Skip);
    QVERIFY(imageOnly.textPages.empty());
    const PDFDocumentToolResult scan = Tool(imageOnly).execute(createContext(document), QVariantMap(), nullptr, nullptr);
    QCOMPARE(scan.status, PDFDocumentToolResultStatus::Success);
    QCOMPARE(scan.data.value(QLatin1String(Tool::DATA_CROPPED_PAGES)).toInt(), 1);
    QVERIFY(!Tool::getNotes(scan.data).testFlag(Tool::Note::TextOutsideCrop));
    for (const PDFDocumentToolStep& step : scan.steps)
    {
        QVERIFY2(step.iconName != QStringLiteral("info"), qPrintable(step.text));
    }
}

void ScanPreparationSessionTest::revisionRewritesAContentStream()
{
    // R13d-6: a revision that rewrites the content stream of page 1 under its object number with another length (as
    // Remove Hidden Data rewrites a page content in place) is another content: page 1 starts again without its
    // detection and its settings; page 2 is the same page and keeps both. /Contents of both is an array of one stream
    // (ISO 32000-2, Table 31), compared by its references.
    SessionTestPage first = createBoxPage(QSizeF(420, 320), QRectF(50, 50, 200, 100));
    first.contentsArray = true;
    SessionTestPage second = createBoxPage(QSizeF(420, 320), QRectF(60, 70, 150, 90));
    second.contentsArray = true;
    const PDFDocumentPointer document = createDocument({ first, second });
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(document), PDFOCRDocumentFacts()).isDone());
    QSignalSpy finishedSpy(&session, &PDFScanPreparationSession::detectionFinished);
    QVERIFY(session.startDetection({ 0, 1 }).isDone());
    QVERIFY(waitForDetection(&session, finishedSpy));
    for (const PDFInteger page : { PDFInteger(0), PDFInteger(1) })
    {
        PDFScanPreparationPageSettings settings = session.getPageSettings(page);
        settings.isDeskewOn = true;
        settings.deskewAngle = 1.5;
        QVERIFY(session.setPageSettings(page, settings).isDone());
    }

    // The same revision again keeps both pages
    QVERIFY(session.setRevision(createEnvironment(PDFDocumentPointer(new PDFDocument(*document))), PDFOCRDocumentFacts()).isDone());
    QVERIFY(session.getPageFacts(0).isDetected && session.getPageSettings(0).isDeskewOn);

    // The stream of page 1 rewritten under its number: another box, another length
    const std::vector<PDFObjectReference> references = PDFOCRTextLayerWriter::getPageContentReferences(document.data(), 0);
    QCOMPARE(references.size(), size_t(1));
    PDFDocumentBuilder builder(document.data());
    const QByteArray content = "0 g 10 10 380 280 re f 0 g 20 20 30 30 re f\n";
    PDFDictionaryBuilder dictionary;
    dictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(content.size()));
    builder.setObject(references.front(), PDFObject::createStream(PDFStream(std::move(dictionary), QByteArray(content))));
    const PDFDocumentPointer rewritten(new PDFDocument(builder.build()));
    QCOMPARE(rewritten->getCatalog()->getPage(0)->getContents(), document->getCatalog()->getPage(0)->getContents());

    QVERIFY(session.setRevision(createEnvironment(rewritten), PDFOCRDocumentFacts()).isDone());
    QVERIFY(!session.getPageFacts(0).isDetected);
    QVERIFY(!session.getPageSettings(0).isDeskewOn);
    QVERIFY(session.getPageFacts(1).isDetected);
    QVERIFY(session.getPageSettings(1).isDeskewOn);
    QCOMPARE(session.getPageSettings(1).deskewAngle, 1.5);
}

void ScanPreparationSessionTest::detectionProposals()
{
    // Page 0: a scan skewed by 2 degrees; page 1: vector content (no scan); page 2: a scan, whose angle the user set;
    // page 3: a scan skewed by 1 degree
    SessionTestPage vector = createBoxPage(QSizeF(420, 320), QRectF(100, 100, 150, 80));
    const PDFDocumentPointer document = createDocument({ createScanPage(2.0), vector, createScanPage(2.0), createScanPage(1.0) });
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(document), PDFOCRDocumentFacts()).isDone());
    PDFScanPreparationPageSettings edited = session.getPageSettings(2);
    edited.isDeskewOn = true;
    edited.deskewAngle = 1.0;
    QVERIFY(session.setPageSettings(2, edited).isDone());
    QVERIFY(!session.getPageFacts(0).isDetected);

    QSignalSpy pageSpy(&session, &PDFScanPreparationSession::pageChanged);
    QSignalSpy finishedSpy(&session, &PDFScanPreparationSession::detectionFinished);
    const quint64 generation = session.getSettingsGeneration();
    QVERIFY(session.startDetection({ 2, 0, 1, 3 }).isDone());
    QVERIFY(session.isDetecting());
    QVERIFY(session.isRunning());
    QCOMPARE(session.getDetectionProgress().totalPages, 4);
    QVERIFY(session.getDetectionProgress().isRunning);
    QVERIFY(waitForDetection(&session, finishedSpy));
    QCOMPARE(finishedSpy.count(), 1);
    QCOMPARE(pageSpy.count(), 4);
    QVERIFY(!session.getDetectionProgress().isRunning);
    QVERIFY(!session.isRunning());
    QVERIFY(session.getSettingsGeneration() > generation);

    // The scan: detected near its drawn skew, the proposal (a scan, confidence of at least 30, an angle above the
    // minimum of the defaults) straightens it by the angle rounded to the step 0.05
    const PDFScanPreparationPageFacts scan = session.getPageFacts(0);
    QVERIFY(scan.isDetected && scan.isScan);
    QVERIFY2(std::abs(scan.detectedSkew - 2.0) < 0.3, qPrintable(QString::number(scan.detectedSkew)));
    QVERIFY2(scan.skewConfidence >= PDFScanPreparationSession::PROPOSAL_CONFIDENCE, qPrintable(QString::number(scan.skewConfidence)));
    const PDFScanPreparationPageSettings proposed = session.getPageSettings(0);
    QVERIFY(proposed.isDeskewOn);
    QVERIFY(!proposed.isDeskewEdited);
    QCOMPARE(proposed.deskewAngle, std::round(scan.detectedSkew / PDFScanPreparationSession::ANGLE_STEP) * PDFScanPreparationSession::ANGLE_STEP);
    QVERIFY(scan.isStraightened);
    QVERIFY(!scan.contentRect.isEmpty());

    // Vector content is no scan: no proposal
    const PDFScanPreparationPageFacts vectorFacts = session.getPageFacts(1);
    QVERIFY(vectorFacts.isDetected && !vectorFacts.isScan);
    QVERIFY(!session.getPageSettings(1).isDeskewOn);
    QVERIFY(isNear(vectorFacts.contentRect, toVisible(QSizeF(420, 320), QRectF(100, 100, 150, 80)), 4.0));

    // The value the user edited is never touched by a detection
    QCOMPARE(session.getPageSettings(2).deskewAngle, 1.0);
    QVERIFY(session.getPageSettings(2).isDeskewEdited);

    // "Ignore angles below" 1.5 degrees: the page skewed by 1 degree is not straightened any more, the one by 2 degrees
    // stays (neither was edited)
    QVERIFY(session.getPageSettings(3).isDeskewOn);
    PDFScanPreparationDefaults defaults;
    defaults.deskewMinimum = 1.5;
    QVERIFY(session.setDefaults(defaults).isDone());
    QVERIFY(!session.getPageSettings(3).isDeskewOn);
    QVERIFY(!session.getPageFacts(3).isStraightened);
    QVERIFY(session.getPageSettings(0).isDeskewOn);
}

void ScanPreparationSessionTest::detectionRefusals()
{
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(createDocument({ SessionTestPage(), SessionTestPage() })), PDFOCRDocumentFacts()).isDone());

    // Nothing, a page outside, and more pages than one call takes are refused with the reason - never truncated
    QCOMPARE(session.startDetection({ }).status, PDFOCRPartStatus::Refused);
    QCOMPARE(session.startDetection({ 0, 2 }).status, PDFOCRPartStatus::Refused);
    const std::vector<PDFInteger> tooMany(size_t(PDFScanPreparationSession::MAXIMUM_DETECTION_PAGES) + 1, 0);
    const PDFOCRPartOutcome many = session.startDetection(tooMany);
    QCOMPARE(many.status, PDFOCRPartStatus::Refused);
    QVERIFY(many.reason.contains(QString::number(PDFScanPreparationSession::MAXIMUM_DETECTION_PAGES)));
    QVERIFY(!session.isDetecting());

    // At most the bound is taken (a page given twice is detected once); a second start while it runs is refused
    const std::vector<PDFInteger> bound(size_t(PDFScanPreparationSession::MAXIMUM_DETECTION_PAGES), 1);
    QSignalSpy finishedSpy(&session, &PDFScanPreparationSession::detectionFinished);
    QVERIFY(session.startDetection(bound).isDone());
    QCOMPARE(session.getDetectionProgress().totalPages, 1);
    QCOMPARE(session.startDetection({ 0 }).status, PDFOCRPartStatus::Refused);
    QVERIFY(waitForDetection(&session, finishedSpy));
    QVERIFY(session.getPageFacts(1).isDetected);
    QVERIFY(!session.getPageFacts(0).isDetected);
}

void ScanPreparationSessionTest::detectionStopAndNewRevision()
{
    std::vector<SessionTestPage> pages(12, createScanPage(1.5));
    const PDFDocumentPointer document = createDocument(pages);
    std::vector<PDFInteger> all(pages.size());
    std::iota(all.begin(), all.end(), PDFInteger(0));

    // Stop returns at once and keeps what was detected; the detection ends once
    {
        PDFScanPreparationSession session(nullptr);
        QVERIFY(session.setRevision(createEnvironment(document), PDFOCRDocumentFacts()).isDone());
        QSignalSpy pageSpy(&session, &PDFScanPreparationSession::pageChanged);
        QSignalSpy finishedSpy(&session, &PDFScanPreparationSession::detectionFinished);
        QVERIFY(session.startDetection(all).isDone());
        session.stopDetection();
        QVERIFY(session.getDetectionProgress().isStopping);
        QVERIFY(session.isDetecting());
        QVERIFY(waitForDetection(&session, finishedSpy));
        QCOMPARE(finishedSpy.count(), 1);

        int detected = 0;
        for (const PDFInteger page : all)
        {
            detected += session.getPageFacts(page).isDetected ? 1 : 0;
        }
        QCOMPARE(pageSpy.count(), detected);
        QVERIFY(detected < int(all.size()));

        // A stop without a detection does nothing
        session.stopDetection();
        QVERIFY(!session.isDetecting());
        QVERIFY(waitForWorks());
        QCoreApplication::processEvents();
        QCOMPARE(finishedSpy.count(), 1);
    }

    // A new revision cancels the work and drops its late result: no page of the old revision is folded
    {
        PDFScanPreparationSession session(nullptr);
        QVERIFY(session.setRevision(createEnvironment(document), PDFOCRDocumentFacts()).isDone());
        QSignalSpy pageSpy(&session, &PDFScanPreparationSession::pageChanged);
        QSignalSpy finishedSpy(&session, &PDFScanPreparationSession::detectionFinished);
        QVERIFY(session.startDetection(all).isDone());
        QVERIFY(session.setRevision(createEnvironment(createDocument(pages)), PDFOCRDocumentFacts()).isDone());
        QVERIFY(!session.isDetecting());
        QVERIFY(!session.getDetectionProgress().isRunning);
        QVERIFY(waitForWorks());
        for (int i = 0; i < 10; ++i)
        {
            QCoreApplication::processEvents();
        }
        QCOMPARE(pageSpy.count(), 0);
        QCOMPARE(finishedSpy.count(), 0);
        QVERIFY(!session.getPageFacts(0).isDetected);

        // The new revision detects again
        QVERIFY(session.startDetection({ 0 }).isDone());
        QVERIFY(waitForDetection(&session, finishedSpy));
        QVERIFY(session.getPageFacts(0).isDetected);
    }
}

void ScanPreparationSessionTest::sameSizeIsTheMedian()
{
    // Inventory SP07: the crop of a page in the mode "Same size on all pages" has the median size of the content of the
    // checked pages in that mode - here apart for the odd and the even output pages. Boxes 50 points high; widths of
    // the even output pages 100, 300, 200 (median 200), of the odd ones 60, 160, 260 (median 160).
    const QSizeF size(420, 320);
    const std::vector<double> widths = { 100, 60, 300, 160, 200, 260 };
    std::vector<SessionTestPage> pages;
    for (const double width : widths)
    {
        pages.push_back(createBoxPage(size, QRectF(50, 100, width, 50)));
    }
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(createDocument(pages)), PDFOCRDocumentFacts()).isDone());

    PDFScanPreparationDefaults defaults;
    defaults.cropMode = PDFScanPreparationPageSettings::CropMode::SameSize;
    defaults.cropMargin = 0.0;
    defaults.isCropOddEven = true;
    QVERIFY(session.setDefaults(defaults).isDone());

    // Before the detection the mode needs it: nothing is cropped
    QCOMPARE(session.getForecast().croppedPages, 0);

    QSignalSpy finishedSpy(&session, &PDFScanPreparationSession::detectionFinished);
    QVERIFY(session.startDetection({ 0, 1, 2, 3, 4, 5 }).isDone());
    QVERIFY(waitForDetection(&session, finishedSpy));

    // The mask cells are 72 / 25 points: the sizes within two cells
    constexpr double tolerance = 6.0;
    for (size_t page = 0; page < widths.size(); ++page)
    {
        const PDFScanPreparationPageFacts facts = session.getPageFacts(PDFInteger(page));
        const double expectedWidth = page % 2 == 0 ? 200.0 : 160.0;
        QVERIFY2(std::abs(facts.outputRects[0].width() - expectedWidth) < tolerance, qPrintable(QStringLiteral("page %1: %2").arg(page).arg(describe(facts.outputRects[0]))));
        QVERIFY2(std::abs(facts.outputRects[0].height() - 50.0) < tolerance, qPrintable(QStringLiteral("page %1: %2").arg(page).arg(describe(facts.outputRects[0]))));

        // Centered on the content of the page
        const QRectF content = toVisible(size, QRectF(50, 100, widths[page], 50));
        QVERIFY2(std::abs(facts.outputRects[0].center().y() - content.center().y()) < tolerance, qPrintable(describe(facts.outputRects[0])));
        QVERIFY(facts.isCropped);
    }

    // Without odd and even: one median of all six (the widths 60 100 160 200 260 300: the upper middle, 200)
    defaults.isCropOddEven = false;
    QSignalSpy pagesSpy(&session, &PDFScanPreparationSession::pagesChanged);
    QVERIFY(session.setDefaults(defaults).isDone());
    QCOMPARE(pagesSpy.count(), 1);
    for (size_t page = 0; page < widths.size(); ++page)
    {
        QVERIFY2(std::abs(session.getPageFacts(PDFInteger(page)).outputRects[0].width() - 200.0) < tolerance, qPrintable(describe(session.getPageFacts(PDFInteger(page)).outputRects[0])));
    }

    // The median is taken over the CHECKED pages: without the pages 2 and 4 the widths are 60 100 160 260 (200 -> 160)
    QVERIFY(session.setCheckedPages({ 0, 1, 3, 5 }).isDone());
    QCOMPARE(pagesSpy.count(), 2);
    QVERIFY2(std::abs(session.getPageFacts(4).outputRects[0].width() - 160.0) < tolerance, qPrintable(describe(session.getPageFacts(4).outputRects[0])));
}

void ScanPreparationSessionTest::automaticCropAndUserUnit()
{
    // "Automatic to content": the ink with the margin. Page 1 has /UserUnit 0.5 (ISO 32000-2, Table 31): its raster has
    // the physical size, the session works in the visible points - its content rectangle is the same box, without
    // the mask (another scale) it crops by that rectangle
    const QSizeF size(420, 320);
    const QRectF box(100, 120, 160, 60);
    SessionTestPage scaled = createBoxPage(size, box);
    scaled.userUnit = 0.5;
    const PDFDocumentPointer document = createDocument({ createBoxPage(size, box), scaled });
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(document), PDFOCRDocumentFacts()).isDone());

    PDFScanPreparationDefaults defaults;
    defaults.cropMode = PDFScanPreparationPageSettings::CropMode::Automatic;
    defaults.cropMargin = 10.0;
    QVERIFY(session.setDefaults(defaults).isDone());

    QSignalSpy finishedSpy(&session, &PDFScanPreparationSession::detectionFinished);
    QVERIFY(session.startDetection({ 0, 1 }).isDone());
    QVERIFY(waitForDetection(&session, finishedSpy));

    const QRectF expected = toVisible(size, box).adjusted(-10, -10, 10, 10);
    const PDFScanPreparationPageFacts plain = session.getPageFacts(0);
    QVERIFY2(isNear(plain.outputRects[0], expected, 4.0), qPrintable(describe(plain.outputRects[0])));
    QVERIFY(plain.isCropped && plain.isChanged);

    // The cells of the physical raster are twice as large in the visible points of the page
    const PDFScanPreparationPageFacts physical = session.getPageFacts(1);
    QVERIFY(physical.isDetected);
    QVERIFY2(isNear(physical.contentRect, toVisible(size, box), 7.0), qPrintable(describe(physical.contentRect)));
    QVERIFY2(isNear(physical.outputRects[0], expected, 7.0), qPrintable(describe(physical.outputRects[0])));
    QVERIFY(QRectF(QPointF(0, 0), size).contains(physical.outputRects[0]));

    // The crop of the plan: the rectangle of the page as it is cropped
    const PDFScanPreparationToolPlan plan = session.createPlan(PDFScanPreparation::LayerAction::Skip);
    QVERIFY(plan.isValid());
    QCOMPARE(plan.plan.pages[0].visibleRect, plain.outputRects[0]);
}

void ScanPreparationSessionTest::hostilePages()
{
    // Hostile boxes: an empty media box, an inverted one (ISO 32000-2, 7.9.5: the same rectangle), a huge page within
    // the visible bound (its mask would be beyond MAXIMUM_MASK_BYTES: not analyzed), a page beyond any medium, the ends
    // of the range of /UserUnit (Table 31: 0.1 and 75 000) and a raw /UserUnit far outside of it
    std::vector<SessionTestPage> pages(7, SessionTestPage());
    pages[0].mediaBox = QRectF(0, 0, 0, 0);
    pages[1].mediaBox = QRectF(QPointF(300, 200), QPointF(100, 50));
    pages[2].size = QSizeF(1.0e6, 1.0e6);
    pages[3].size = QSizeF(1.0e8, 1.0e8);
    pages[4] = createBoxPage(QSizeF(420, 320), QRectF(100, 100, 100, 50));
    pages[4].userUnit = PDFPage::MINIMUM_USER_UNIT;
    pages[5].size = QSizeF(100, 100);
    pages[5].userUnit = PDFPage::MAXIMUM_USER_UNIT;
    pages[6].size = QSizeF(100, 100);
    pages[6].userUnit = 1.0e9;
    const PDFDocumentPointer document = createDocument(pages);

    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(document), PDFOCRDocumentFacts()).isDone());

    // The inverted box is the box
    QCOMPARE(session.getPageFacts(1).visibleSize, QSizeF(200, 150));

    // A page beyond any medium refuses every change with the reason; an empty box too (when the loader keeps it empty)
    PDFScanPreparationPageSettings deskew;
    deskew.isDeskewOn = true;
    deskew.deskewAngle = 1.0;
    QCOMPARE(session.setPageSettings(3, deskew).status, PDFOCRPartStatus::Refused);
    const QSizeF emptySize = session.getPageFacts(0).visibleSize;
    if (!emptySize.isValid() || emptySize.width() < PDFScanPreparationSession::MINIMUM_CROP || emptySize.height() < PDFScanPreparationSession::MINIMUM_CROP)
    {
        QCOMPARE(session.setPageSettings(0, deskew).status, PDFOCRPartStatus::Refused);
    }

    // The detection of all of them ends; what cannot be analyzed within the bounds failed with its warning
    QSignalSpy finishedSpy(&session, &PDFScanPreparationSession::detectionFinished);
    QVERIFY(session.startDetection({ 0, 1, 2, 3, 4, 5, 6 }).isDone());
    QVERIFY(waitForDetection(&session, finishedSpy));
    for (const PDFInteger page : { 2, 3, 5, 6 })
    {
        const PDFScanPreparationPageFacts facts = session.getPageFacts(page);
        QVERIFY2(!facts.isDetected, qPrintable(QString::number(page)));
        QVERIFY2(facts.warnings & quint32(PDFScanPreparationWarning::DetectionFailed), qPrintable(QString::number(page)));
    }
    int failedPages = 0;
    for (PDFInteger page = 0; page < session.getPageCount(); ++page)
    {
        failedPages += (session.getPageFacts(page).warnings & quint32(PDFScanPreparationWarning::DetectionFailed)) ? 1 : 0;
    }
    QVERIFY(failedPages >= 4);
    const QString warnings = session.getForecast().warnings.join(QChar('\n'));
    QVERIFY2(warnings.contains(QStringLiteral("%1 page(s) could not be rendered").arg(failedPages)), qPrintable(warnings));

    // The end of the range: analyzed, its values inside of its visible page
    const PDFScanPreparationPageFacts small = session.getPageFacts(4);
    QVERIFY(small.isDetected);
    QVERIFY(small.contentRect.isEmpty() || QRectF(QPointF(0, 0), QSizeF(420, 320)).adjusted(-0.01, -0.01, 0.01, 0.01).contains(small.contentRect));

    // Every number of the plan of the valid pages is finite (a crop of each)
    PDFScanPreparationPageSettings crop;
    crop.cropMode = PDFScanPreparationPageSettings::CropMode::Manual;
    for (const PDFInteger page : { 1, 2, 4, 5, 6 })
    {
        crop.manualCrop = QRectF(QPointF(0, 0), session.getPageFacts(page).visibleSize * 0.5);
        QVERIFY2(session.setPageSettings(page, crop).isDone(), qPrintable(QString::number(page)));
    }
    const PDFScanPreparationToolPlan plan = session.createPlan(PDFScanPreparation::LayerAction::Skip);
    QVERIFY(plan.isValid());

    // The preview of the huge page is refused by the bound of the raster, never rendered above it
    std::vector<PDFScanPreparationPreview> previews;
    QObject context;
    connect(&session, &PDFScanPreparationSession::previewFinished, &context, [&previews](const PDFScanPreparationPreview& preview) { previews.push_back(preview); });
    QVERIFY(session.requestPreview(2, QSize(200, 200)).isDone());
    QElapsedTimer timer;
    timer.start();
    while (previews.empty() && timer.elapsed() < timeout())
    {
        QTest::qWait(20);
    }
    QCOMPARE(previews.size(), size_t(1));
    QCOMPARE(previews.front().outcome.status, PDFOCRPartStatus::Failed);
    QVERIFY(!previews.front().outcome.reason.isEmpty());
    QVERIFY(previews.front().images.empty());
}

void ScanPreparationSessionTest::previewRendersThePreparedPage()
{
    // Frame -result: the output pages of ONE page rendered from the really prepared document
    SessionTestPage spread = createBoxPage(QSizeF(600, 400), QRectF(100, 100, 50, 50));
    spread.content += "0 g 450 100 50 50 re f\n";
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(createDocument({ SessionTestPage(), spread })), PDFOCRDocumentFacts()).isDone());
    PDFScanPreparationPageSettings settings = session.getPageSettings(1);
    settings.splitMode = PDFScanPreparationPageSettings::SplitMode::SideBySide;
    QVERIFY(session.setPageSettings(1, settings).isDone());

    std::vector<PDFScanPreparationPreview> previews;
    QObject context;
    connect(&session, &PDFScanPreparationSession::previewFinished, &context, [&previews](const PDFScanPreparationPreview& preview) { previews.push_back(preview); });
    auto waitPreview = [&previews](size_t count)
    {
        QElapsedTimer timer;
        timer.start();
        while (previews.size() < count && timer.elapsed() < timeout())
        {
            QTest::qWait(20);
        }
        return previews.size() >= count;
    };

    QCOMPARE(session.requestPreview(1, QSize(0, 100)).status, PDFOCRPartStatus::Refused);
    QCOMPARE(session.requestPreview(5, QSize(100, 100)).status, PDFOCRPartStatus::Refused);

    QVERIFY(session.requestPreview(1, QSize(300, 400)).isDone());
    QVERIFY(session.isRunning());
    QVERIFY(waitPreview(1));
    const PDFScanPreparationPreview& split = previews.back();
    QVERIFY2(split.outcome.isDone(), qPrintable(split.outcome.reason));
    QCOMPARE(split.revision, session.getRevision());
    QCOMPARE(split.generation, session.getSettingsGeneration());
    QCOMPARE(split.pageIndex, PDFInteger(1));
    QCOMPARE(split.firstOutputPage, PDFInteger(1));
    QCOMPARE(split.images.size(), size_t(2));
    for (const QImage& image : split.images)
    {
        // A half of 300 x 400 points fits the size at 72 DPI: 300 x 400 pixels at most
        QVERIFY2(image.width() <= 300 && image.height() <= 400 && image.width() >= 290 && image.height() >= 390, qPrintable(QStringLiteral("%1 x %2").arg(image.width()).arg(image.height())));
    }

    // An unchanged page: its one picture
    QVERIFY(session.requestPreview(0, QSize(210, 160)).isDone());
    QVERIFY(waitPreview(2));
    QVERIFY(previews.back().outcome.isDone());
    QCOMPARE(previews.back().images.size(), size_t(1));
    QVERIFY(previews.back().images.front().width() <= 210 && previews.back().images.front().height() <= 160);

    // A size above MAXIMUM_PREVIEW_PIXELS is bounded
    QVERIFY(session.requestPreview(0, QSize(100000, 100000)).isDone());
    QVERIFY(waitPreview(3));
    QVERIFY(previews.back().outcome.isDone());
    const QImage& large = previews.back().images.front();
    QVERIFY(qint64(large.width()) * qint64(large.height()) <= PDFScanPreparationSession::MAXIMUM_PREVIEW_PIXELS);
}

void ScanPreparationSessionTest::previewNewestWinsAndRevisionDrops()
{
    const PDFDocumentPointer document = createDocument({ SessionTestPage(), SessionTestPage() });
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(document), PDFOCRDocumentFacts()).isDone());
    std::vector<PDFScanPreparationPreview> previews;
    QObject context;
    connect(&session, &PDFScanPreparationSession::previewFinished, &context, [&previews](const PDFScanPreparationPreview& preview) { previews.push_back(preview); });

    // Two requests without the event loop between them: only the newest one is delivered
    QVERIFY(session.requestPreview(0, QSize(100, 100)).isDone());
    QVERIFY(session.requestPreview(1, QSize(100, 100)).isDone());
    QVERIFY(waitForWorks());
    for (int i = 0; i < 10; ++i)
    {
        QCoreApplication::processEvents();
    }
    QCOMPARE(previews.size(), size_t(1));
    QCOMPARE(previews.front().pageIndex, PDFInteger(1));

    // A new revision drops the preview of the old one; a cancel drops it too
    QVERIFY(session.requestPreview(0, QSize(100, 100)).isDone());
    QVERIFY(session.setRevision(createEnvironment(document), PDFOCRDocumentFacts()).isDone());
    QVERIFY(session.requestPreview(1, QSize(100, 100)).isDone());
    session.cancelPreview();
    QVERIFY(!session.isRunning());
    QVERIFY(waitForWorks());
    for (int i = 0; i < 10; ++i)
    {
        QCoreApplication::processEvents();
    }
    QCOMPARE(previews.size(), size_t(1));
}

void ScanPreparationSessionTest::planAndWrite()
{
    // Page 0 cropped by hand, page 1 a spread split side by side, page 2 unchanged, page 3 turned by /Rotate 90 with
    // /UserUnit 2 and cropped
    SessionTestPage spread;
    spread.size = QSizeF(600, 400);
    spread.withImage = true;
    spread.content = "q 600 0 0 400 0 0 cm /Im1 Do Q\n";
    SessionTestPage turned;
    turned.size = QSizeF(400, 300);
    turned.rotation = PageRotation::Rotate90;
    turned.userUnit = 2.0;
    const PDFDocumentPointer document = createDocument({ SessionTestPage(), spread, SessionTestPage(), turned });
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(document), PDFOCRDocumentFacts()).isDone());

    PDFScanPreparationPageSettings settings = session.getPageSettings(0);
    settings.cropMode = PDFScanPreparationPageSettings::CropMode::Manual;
    settings.manualCrop = QRectF(20, 30, 300, 200);
    QVERIFY(session.setPageSettings(0, settings).isDone());
    settings = session.getPageSettings(1);
    settings.splitMode = PDFScanPreparationPageSettings::SplitMode::SideBySide;
    QVERIFY(session.setPageSettings(1, settings).isDone());
    QCOMPARE(session.getPageFacts(3).visibleSize, QSizeF(300, 400));
    settings = session.getPageSettings(3);
    settings.cropMode = PDFScanPreparationPageSettings::CropMode::Manual;
    settings.manualCrop = QRectF(0, 0, 150, 400);
    QVERIFY(session.setPageSettings(3, settings).isDone());

    const PDFScanPreparationForecast forecast = session.getForecast();
    QCOMPARE(forecast.changedPages, 3);
    QCOMPARE(forecast.outputPages, 5);
    QVERIFY(forecast.canPrepare());

    const PDFScanPreparationToolPlan plan = session.createPlan(PDFScanPreparation::LayerAction::Skip);
    QVERIFY(plan.isValid());
    const PDFDocumentToolPrepareScans tool(plan);
    QCOMPARE(tool.getRequiredPermissions(QVariantMap()), std::vector<PDFSecurityHandler::Permission>({ PDFSecurityHandler::Permission::Modify, PDFSecurityHandler::Permission::Assemble }));
    const PDFDocumentToolResult result = tool.execute(createContext(document), QVariantMap(), nullptr, nullptr);
    QCOMPARE(result.status, PDFDocumentToolResultStatus::Success);
    QCOMPARE(result.documents.size(), size_t(1));
    QCOMPARE(result.documents.front().kind, PDFDocumentToolOutputDocument::Kind::Changed);
    const PDFDocument* written = result.documents.front().document.data();
    QCOMPARE(written->getCatalog()->getPageCount(), size_t(5));

    // 14.11.2: the crop is the CropBox in the default user space (y up), the MediaBox is kept
    QCOMPARE(written->getCatalog()->getPage(0)->getCropBox(), QRectF(20, 90, 300, 200));
    QCOMPARE(written->getCatalog()->getPage(0)->getMediaBox(), QRectF(0, 0, 420, 320));

    // 7.7.3.3: the halves of the spread are two page objects sharing the content, each with its CropBox
    QCOMPARE(written->getCatalog()->getPage(1)->getCropBox(), QRectF(0, 0, 300, 400));
    QCOMPARE(written->getCatalog()->getPage(2)->getCropBox(), QRectF(300, 0, 300, 400));
    QVERIFY(written->getCatalog()->getPage(1)->getPageReference() != written->getCatalog()->getPage(2)->getPageReference());
    QCOMPARE(PDFOCRTextLayerWriter::getPageContentReferences(written, 1), PDFOCRTextLayerWriter::getPageContentReferences(written, 2));
    QCOMPARE(written->getCatalog()->getPage(3)->getCropBox(), QRectF(0, 0, 420, 320));

    // Table 31: Rotate and UserUnit are never changed; the crop is the visible left half of the turned page
    const PDFPage* page = written->getCatalog()->getPage(4);
    QCOMPARE(page->getPageRotation(), PageRotation::Rotate90);
    QCOMPARE(page->getUserUnit(), 2.0);
    QCOMPARE(page->getRotatedCropBox().size(), QSizeF(150, 400));
    QCOMPARE(page->getMediaBox(), QRectF(0, 0, 400, 300));

    // The facts of the frame -done: 3 pages prepared, 1 spread into 2 pages, 2 pages cropped
    QCOMPARE(result.data.value(QStringLiteral("preparedPages")).toInt(), 3);
    QCOMPARE(result.data.value(QStringLiteral("splitPages")).toInt(), 1);
    QCOMPARE(result.data.value(QStringLiteral("croppedPages")).toInt(), 2);
    QCOMPARE(result.data.value(QStringLiteral("straightenedPages")).toInt(), 0);
    QCOMPARE(result.data.value(QStringLiteral("pageCount")).toInt(), 5);
    QCOMPARE(result.data.value(QStringLiteral("pageCountBefore")).toInt(), 4);
    QVERIFY(!result.data.value(QStringLiteral("certified")).toBool());
    QStringList factIds;
    for (const PDFDocumentToolFact& fact : result.facts)
    {
        factIds << fact.id;
    }
    QCOMPARE(factIds, QStringList({ QStringLiteral("split"), QStringLiteral("cropped"), QStringLiteral("content") }));
    QVERIFY(!result.message.isEmpty());
    QVERIFY(result.documents.front().suggestedFileName.endsWith(QStringLiteral("_prepared.pdf")));

    // The plan of an old revision is refused by the run
    QVERIFY(session.setRevision(createEnvironment(createDocument({ SessionTestPage() })), PDFOCRDocumentFacts()).isDone());
    QVERIFY(plan.ticket.revision != session.getRevision());
    QCOMPARE(tool.execute(createContext(session.getEnvironment()->getDocumentPointer()), QVariantMap(), nullptr, nullptr).status, PDFDocumentToolResultStatus::Failed);
}

void ScanPreparationSessionTest::writeStraightensWithoutReencoding()
{
    // 7.8.2 / 8.4.4: the deskew puts the content of the page between "q <matrix> cm" and "Q"; the content stream itself
    // stays the same object (not re-encoded)
    const PDFDocumentPointer document = createDocument({ createScanPage(2.0) });
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(document), PDFOCRDocumentFacts()).isDone());
    PDFScanPreparationPageSettings settings = session.getPageSettings(0);
    settings.isDeskewOn = true;
    settings.deskewAngle = 2.0;
    QVERIFY(session.setPageSettings(0, settings).isDone());

    const PDFDocumentToolResult result = PDFDocumentToolPrepareScans(session.createPlan(PDFScanPreparation::LayerAction::Skip)).execute(createContext(document), QVariantMap(), nullptr, nullptr);
    QCOMPARE(result.status, PDFDocumentToolResultStatus::Success);
    const PDFDocument* written = result.documents.front().document.data();
    const std::vector<PDFObjectReference> contents = PDFOCRTextLayerWriter::getPageContentReferences(written, 0);
    QCOMPARE(contents.size(), size_t(3));
    QCOMPARE(contents[1], PDFOCRTextLayerWriter::getPageContentReferences(document.data(), 0).front());
    QString error;
    QVERIFY2(PDFOCRTextLayerWriter::validatePageContent(written, 0, &error), qPrintable(error));
    QCOMPARE(result.data.value(QStringLiteral("straightenedPages")).toInt(), 1);
    QCOMPARE(result.facts.front().id, QStringLiteral("straightened"));
}

void ScanPreparationSessionTest::layerSkippedOrRemoved()
{
    // Page 0 has a text layer from PDF4QT (frame -ocr-layer); both pages are cropped. Without a detection the layer is
    // known by its marker (/PieceInfo /PDF4QT_OCR).
    const PDFDocumentPointer document = writeLayer(createDocument({ SessionTestPage(), SessionTestPage() }), 0);
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(document), PDFOCRDocumentFacts()).isDone());
    QVERIFY(session.getChangedPagesWithTextLayer().empty());

    PDFScanPreparationPageSettings settings = session.getPageSettings(0);
    settings.cropMode = PDFScanPreparationPageSettings::CropMode::Manual;
    settings.manualCrop = QRectF(20, 20, 300, 200);
    QVERIFY(session.setPageSettings(0, settings).isDone());
    QVERIFY(session.setPageSettings(1, settings).isDone());
    QCOMPARE(session.getChangedPagesWithTextLayer(), std::vector<PDFInteger>({ 0 }));
    QCOMPARE(session.getForecast().changedPagesWithTextLayer, 1);
    QVERIFY(session.getPageFacts(0).warnings & quint32(PDFScanPreparationWarning::OwnTextLayer));
    QVERIFY(!(session.getPageFacts(1).warnings & quint32(PDFScanPreparationWarning::OwnTextLayer)));
    QVERIFY(!session.getForecast().warnings.isEmpty());

    // Skip: the page with the layer stays as it is
    const PDFDocumentToolResult skipped = PDFDocumentToolPrepareScans(session.createPlan(PDFScanPreparation::LayerAction::Skip)).execute(createContext(document), QVariantMap(), nullptr, nullptr);
    QCOMPARE(skipped.status, PDFDocumentToolResultStatus::Success);
    const PDFDocument* kept = skipped.documents.front().document.data();
    QCOMPARE(kept->getCatalog()->getPage(0)->getCropBox(), document->getCatalog()->getPage(0)->getCropBox());
    QVERIFY(PDFOCRTextLayerWriter::readLayerInfo(kept, 0).isPresent);
    QCOMPARE(kept->getCatalog()->getPage(1)->getCropBox(), QRectF(20, 100, 300, 200));
    QCOMPARE(skipped.data.value(QStringLiteral("skippedPages")).toArray(), QJsonArray({ 1 }));
    QCOMPARE(skipped.data.value(QStringLiteral("preparedPages")).toInt(), 1);

    // Remove: the layer goes by the remover of the text layer and the page is prepared
    const PDFDocumentToolResult removed = PDFDocumentToolPrepareScans(session.createPlan(PDFScanPreparation::LayerAction::RemoveLayer)).execute(createContext(document), QVariantMap(), nullptr, nullptr);
    QCOMPARE(removed.status, PDFDocumentToolResultStatus::Success);
    const PDFDocument* prepared = removed.documents.front().document.data();
    QVERIFY(!PDFOCRTextLayerWriter::readLayerInfo(prepared, 0).isPresent);
    QCOMPARE(prepared->getCatalog()->getPage(0)->getCropBox(), QRectF(20, 100, 300, 200));
    QCOMPARE(removed.data.value(QStringLiteral("layerRemovedPages")).toArray(), QJsonArray({ 1 }));
    QCOMPARE(removed.data.value(QStringLiteral("preparedPages")).toInt(), 2);

    // Only page 0 changed with the layer and Skip: nothing is written, said with the reason
    QVERIFY(session.resetPages({ 1 }).isDone());
    const PDFDocumentToolResult nothing = PDFDocumentToolPrepareScans(session.createPlan(PDFScanPreparation::LayerAction::Skip)).execute(createContext(document), QVariantMap(), nullptr, nullptr);
    QCOMPARE(nothing.status, PDFDocumentToolResultStatus::NothingToDo);
    QVERIFY(nothing.documents.empty());
    QVERIFY(nothing.message != PDFDocumentToolPrepareScans::getNoPlanText());
}

void ScanPreparationSessionTest::writeOutdatesRecognizedText()
{
    // After the write the results of Recognize Text of the changed pages are outdated by the fingerprints of O2
    // (PDFOCRDocumentState: Changed, "for review and export only"); a page left as it is keeps its result
    const PDFDocumentPointer document = createDocument({ createScanPage(1.0), createScanPage(1.0) });
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(document), PDFOCRDocumentFacts()).isDone());
    PDFScanPreparationPageSettings settings = session.getPageSettings(0);
    settings.cropMode = PDFScanPreparationPageSettings::CropMode::Manual;
    settings.manualCrop = QRectF(20, 20, 300, 200);
    QVERIFY(session.setPageSettings(0, settings).isDone());
    const PDFDocumentToolResult result = PDFDocumentToolPrepareScans(session.createPlan(PDFScanPreparation::LayerAction::Skip)).execute(createContext(document), QVariantMap(), nullptr, nullptr);
    QCOMPARE(result.status, PDFDocumentToolResultStatus::Success);
    const PDFDocumentPointer prepared = result.documents.front().document;

    PDFOCRDocumentState state(nullptr);
    state.setRevision(createEnvironment(document), PDFOCRDocumentFacts());
    QVERIFY(state.setDocumentFingerprint(state.getRevision(), PDFOCRPagePreparer::computeDocumentFingerprint(document.data())));
    for (PDFInteger page = 0; page < 2; ++page)
    {
        const QByteArray fingerprint = PDFOCRPagePreparer::computePageFingerprint(document.data(), page);
        QVERIFY(state.setPageAnalysis(state.getRevision(), page, PDFOCRPageAnalysis()));
        QVERIFY(state.setPageFingerprint(state.getRevision(), page, fingerprint));
        PDFOCRPageResult pageResult;
        pageResult.pageIndex = page;
        pageResult.state = PDFOCRPageState::Done;
        pageResult.pageFingerprint = fingerprint;
        QVERIFY(state.setPageResult(state.getRevision(), pageResult));
    }

    // The tab takes the prepared document; the page pass delivers the fingerprints of the new revision
    state.setRevision(createEnvironment(prepared), PDFOCRDocumentFacts());
    for (PDFInteger page = 0; page < 2; ++page)
    {
        QVERIFY(state.setPageFingerprint(state.getRevision(), page, PDFOCRPagePreparer::computePageFingerprint(prepared.data(), page)));
    }
    QCOMPARE(state.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Changed);
    QVERIFY(state.getSession()->getPage(0)->reviewOnly);
    QCOMPARE(state.getResultMatch(1), PDFOCRDocumentState::ResultMatch::Matching);
}

void ScanPreparationSessionTest::sessionDestroyedWhileWorking()
{
    // The works hold only their copies: the session may go while a detection runs or a preview renders, and a new
    // revision may come in each of those moments
    std::vector<SessionTestPage> pages(6, createScanPage(1.0));
    const PDFDocumentPointer document = createDocument(pages);
    for (int moment = 0; moment < 4; ++moment)
    {
        QPointer<PDFScanPreparationSession> session = new PDFScanPreparationSession(nullptr);
        QVERIFY(session->setRevision(createEnvironment(document), PDFOCRDocumentFacts()).isDone());
        if (moment % 2 == 0)
        {
            QVERIFY(session->startDetection({ 0, 1, 2, 3, 4, 5 }).isDone());
        }
        else
        {
            QVERIFY(session->requestPreview(0, QSize(400, 400)).isDone());
        }
        if (moment >= 2)
        {
            QVERIFY(session->setRevision(createEnvironment(document), PDFOCRDocumentFacts()).isDone());
            QVERIFY(!session->isRunning());
        }
        delete session.data();
        QVERIFY(!session);
        QVERIFY(waitForWorks());
        for (int i = 0; i < 10; ++i)
        {
            QCoreApplication::processEvents();
        }
    }
}

void ScanPreparationSessionTest::planOutlivesTheSession()
{
    // Between createPlan and the run of the tool the session may go: the plan holds its document
    const PDFDocumentPointer document = createDocument({ SessionTestPage() });
    PDFScanPreparationToolPlan plan;
    {
        PDFScanPreparationSession session(nullptr);
        QVERIFY(session.setRevision(createEnvironment(document), PDFOCRDocumentFacts()).isDone());
        PDFScanPreparationPageSettings settings = session.getPageSettings(0);
        settings.isDeskewOn = true;
        settings.deskewAngle = 1.0;
        QVERIFY(session.setPageSettings(0, settings).isDone());
        plan = session.createPlan(PDFScanPreparation::LayerAction::Skip);
    }
    QVERIFY(plan.isValid());
    const PDFDocumentToolResult result = PDFDocumentToolPrepareScans(plan).execute(createContext(document), QVariantMap(), nullptr, nullptr);
    QCOMPARE(result.status, PDFDocumentToolResultStatus::Success);
}

void ScanPreparationSessionTest::cancelTwice()
{
    // The retire hook of the page: cancel returns at once, emits nothing, may come twice
    const PDFDocumentPointer document = createDocument(std::vector<SessionTestPage>(4, createScanPage(1.0)));
    PDFScanPreparationSession session(nullptr);
    QVERIFY(session.setRevision(createEnvironment(document), PDFOCRDocumentFacts()).isDone());
    QSignalSpy finishedSpy(&session, &PDFScanPreparationSession::detectionFinished);
    QSignalSpy pageSpy(&session, &PDFScanPreparationSession::pageChanged);
    int previews = 0;
    QObject context;
    connect(&session, &PDFScanPreparationSession::previewFinished, &context, [&previews](const PDFScanPreparationPreview&) { ++previews; });

    QVERIFY(session.startDetection({ 0, 1, 2, 3 }).isDone());
    QVERIFY(session.requestPreview(0, QSize(200, 200)).isDone());
    QVERIFY(session.isRunning());
    session.cancel();
    session.cancel();
    QVERIFY(!session.isRunning());
    QVERIFY(!session.isDetecting());
    QVERIFY(waitForWorks());
    for (int i = 0; i < 10; ++i)
    {
        QCoreApplication::processEvents();
    }
    QCOMPARE(finishedSpy.count(), 0);
    QCOMPARE(pageSpy.count(), 0);
    QCOMPARE(previews, 0);

    // The session works on afterwards
    QVERIFY(session.startDetection({ 0 }).isDone());
    QVERIFY(waitForDetection(&session, finishedSpy));
    QVERIFY(session.getPageFacts(0).isDetected);
}

QTEST_MAIN(ScanPreparationSessionTest)

#include "tst_scanpreparationsessiontest.moc"
