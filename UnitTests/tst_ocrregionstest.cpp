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

// The contracts of the core of stage O4 of the tool Recognize Text: the edits of the regions, of
// the page exceptions and of the perspective (PDFOCRRegionEdits), the one rule of the unsaved work
// and the work of a project file (PDFOCRDocumentState), the confirmation of a lossy compression
// (PDFOCRApplyPlanner) and the names of the project and export files. Hand-made results, no
// engine, no file outside of a temporary folder of a row: the program runs without PDF4QT_ENABLE_OCR too.

#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfocrapplyplan.h"
#include "pdfocrcompressionpreview.h"
#include "pdfocrconfiguration.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrengine.h"
#include "pdfocrenvironment.h"
#include "pdfocrexportjob.h"
#include "pdfocrexport.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrproject.h"
#include "pdfocrprojectjob.h"
#include "pdfocrregionedits.h"
#include "pdfocrreviewedits.h"
#include "pdfocrrunplanner.h"
#include "pdfocrsession.h"
#include "testocrengine.h"

#include <QtTest>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <cmath>
#include <numbers>
#include <limits>
#include <map>
#include <set>
#include <vector>

using namespace pdf;

class OCRRegionsTest : public QObject
{
    Q_OBJECT

private slots:
    // The regions
    void guardOfTheRegions();
    void regionAddedIsOneUndoStep();
    void regionClippedToThePage();
    void regionValuesBounded();
    void regionCountBounded();
    void regionChanged();
    void regionRemoved();
    void regionsFromBlocks();
    void regionEditsRefusedInWork();
    void conflictsAreThePlanners();
    void overlapsAgreeWithThePlanner();
    void overlapsBounded();

    // The page exception
    void pageSettingsGuard();
    void pageExceptionOnAndOff();
    void pageSettingsKeepTheRest();
    void pageSettingsValidated();

    // The perspective
    void perspectiveValidated();
    void perspectiveSetAndCleared();
    void perspectiveCopiedToCheckedPages();

    // The costs and the values of a file
    void twoThousandPages();
    void valuesOfAProjectFile();

    // The unsaved work
    void unsavedNewResult();
    void unsavedAfterSave();
    void unsavedAfterApply();
    void unsavedAfterOutsideChange();
    void unsavedAfterRemoval();
    void unsavedLoadedLayer();
    void unsavedParkedAndMoved();
    void pageExceptionFollowsItsRecord();
    void parkedExceptionComesBack();
    void perspectiveBoundedByThePixels();
    void appliedPagesAreSavedNoMore();
    void emptyCropBoxRefusal();
    void recordChangesCounted();
    void unsavedWrittenResultFollowsItsPage();
    void regionOfAResultIsWork();
    void leaveBlockReadsTheRule();

    // The work of a project file
    void projectResultsLoaded();
    void projectResultsWaitForFingerprints();
    void projectResultsRefused();
    void projectResultFindsItsPage();

    // The jobs
    void compressionConfirmation();
    void projectFileNames();
    void exportDefaultFileName();
    void declarationsOfTheJobsAnswer();

private:
    struct PageSpec
    {
        QSizeF size = QSizeF(200, 100);
        PageRotation rotation = PageRotation::None;
    };

    static PDFDocumentPointer createDocument(const std::vector<PageSpec>& pages);
    static PDFDocumentPointer createDocument(int pageCount);
    static PDFOCRRevisionEnvironmentPointer createEnvironment(const PDFDocumentPointer& document);
    static quint64 setDocument(PDFOCRDocumentState& state, const PDFDocumentPointer& document);

    /// A result with \p blockCount blocks of one line of two words each
    static PDFOCRPageResult createResult(PDFInteger pageIndex, const QByteArray& fingerprint, int blockCount = 1);
    static bool setResult(PDFOCRDocumentState& state, PDFInteger pageIndex, const QByteArray& fingerprint);
    static PDFOCRRegion createRegion(const QRectF& rect, const QString& name = QString());
    static bool saveWork(PDFOCRDocumentState& state);
    static std::set<PDFInteger> getUnsavedPages(const PDFOCRDocumentState& state);

    /// The document with the permission CopyContent (a project may be saved, coordinator's decision 5)
    static quint64 setCopyableDocument(PDFOCRDocumentState& state, const PDFDocumentPointer& document);

    /// A real save of the project through PDFOCRProjectJob (waits for its end); true = written
    static bool saveThroughTheJob(PDFOCRDocumentState& state, const QString& fileName);

    /// The parking index of the one parked result of the session (0 = none)
    static PDFInteger findParkedIndex(const PDFOCRDocumentState& state);
};

quint64 OCRRegionsTest::setCopyableDocument(PDFOCRDocumentState& state, const PDFDocumentPointer& document)
{
    PDFOCRDocumentFacts facts;
    facts.canModify = true;
    facts.canCopyContent = true;
    return state.setRevision(createEnvironment(document), facts).revision;
}

bool OCRRegionsTest::saveThroughTheJob(PDFOCRDocumentState& state, const QString& fileName)
{
    PDFOCRProjectJob job(&state, nullptr);
    QSignalSpy spy(&job, &PDFOCRProjectJob::saved);
    if (!job.save(fileName).isDone())
    {
        return false;
    }
    spy.wait(30000 * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR")));
    return !spy.isEmpty() && job.getSaveReport().outcome.isDone();
}

PDFInteger OCRRegionsTest::findParkedIndex(const PDFOCRDocumentState& state)
{
    for (const PDFInteger index : state.getSession()->getPages())
    {
        if (PDFOCRDocumentState::isParkingIndex(index))
        {
            return index;
        }
    }
    return 0;
}

PDFDocumentPointer OCRRegionsTest::createDocument(const std::vector<PageSpec>& pages)
{
    PDFDocumentBuilder builder;
    for (const PageSpec& page : pages)
    {
        const PDFObjectReference reference = builder.appendPage(QRectF(QPointF(0, 0), page.size));
        if (page.rotation != PageRotation::None)
        {
            builder.setPageRotation(reference, page.rotation);
        }
    }
    return PDFDocumentPointer(new PDFDocument(builder.build()));
}

PDFDocumentPointer OCRRegionsTest::createDocument(int pageCount)
{
    return createDocument(std::vector<PageSpec>(size_t(pageCount)));
}

PDFOCRRevisionEnvironmentPointer OCRRegionsTest::createEnvironment(const PDFDocumentPointer& document)
{
    PDFOCRRevisionSettings settings;
    settings.document = document;
    return PDFOCRRevisionEnvironment::create(settings);
}

quint64 OCRRegionsTest::setDocument(PDFOCRDocumentState& state, const PDFDocumentPointer& document)
{
    return state.setRevision(createEnvironment(document), PDFOCRDocumentFacts()).revision;
}

PDFOCRPageResult OCRRegionsTest::createResult(PDFInteger pageIndex, const QByteArray& fingerprint, int blockCount)
{
    PDFOCRPageResult result;
    result.pageIndex = pageIndex;
    result.state = PDFOCRPageState::Done;
    result.pageFingerprint = fingerprint;
    result.provenance.engineId = QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER);
    result.provenance.engineVersion = QStringLiteral("1.0");
    result.generation = 1;

    for (int i = 0; i < blockCount; ++i)
    {
        PDFOCRBlock block;
        block.id = result.allocateId();
        PDFOCRLine line;
        line.id = result.allocateId();
        for (int j = 0; j < 2; ++j)
        {
            PDFOCRWord word;
            word.id = result.allocateId();
            word.text = QStringLiteral("word%1").arg(i * 2 + j);
            word.originalText = word.text;
            word.quad = PDFOCRQuad::fromRect(QRectF(20 + 60 * j, 10 + 30 * i, 40, 12));
            word.confidence = PDFOCRConfidence::fromRaw(95.0, 0.0, 100.0, PDFOCRConfidenceLevel::Word);
            line.words.push_back(std::move(word));
        }
        line.updateGeometryFromWords();
        block.lines.push_back(std::move(line));
        block.updateGeometryFromLines();
        result.blocks.push_back(std::move(block));
    }
    return result;
}

bool OCRRegionsTest::setResult(PDFOCRDocumentState& state, PDFInteger pageIndex, const QByteArray& fingerprint)
{
    return state.setPageResult(state.getRevision(), createResult(pageIndex, fingerprint));
}

PDFOCRRegion OCRRegionsTest::createRegion(const QRectF& rect, const QString& name)
{
    PDFOCRRegion region;
    region.rect = rect;
    region.name = name;
    return region;
}

bool OCRRegionsTest::saveWork(PDFOCRDocumentState& state)
{
    return state.endWorkSave(state.beginWorkSave(), true);
}

std::set<PDFInteger> OCRRegionsTest::getUnsavedPages(const PDFOCRDocumentState& state)
{
    std::set<PDFInteger> pages;
    for (PDFInteger pageIndex = 0; pageIndex < state.getPageCount(); ++pageIndex)
    {
        if (state.isPageWorkUnsaved(pageIndex))
        {
            pages.insert(pageIndex);
        }
    }
    return pages;
}

// -------------------------------------------------------------------------
// The regions
// -------------------------------------------------------------------------

void OCRRegionsTest::guardOfTheRegions()
{
    // Without a document nothing can be edited, and it says why
    PDFOCRDocumentState empty(nullptr);
    QCOMPARE(PDFOCRRegionEdits(&empty).getRegionEditRefusal(0), PDFOCRPageEditRefusal::NoRevision);
    const PDFOCRPartOutcome noRevision = PDFOCRRegionEdits(&empty).getRegionEditGuard(0);
    QCOMPARE(noRevision.status, PDFOCRPartStatus::Refused);
    QVERIFY(!noRevision.reason.isEmpty());

    PDFOCRDocumentState state(nullptr);
    const PDFDocumentPointer document = createDocument(3);
    const quint64 revision = setDocument(state, document);
    PDFOCRRegionEdits edits(&state);

    // A page WITHOUT a result may get regions (they are drawn before the first recognition); the
    // review refuses the same page
    QCOMPARE(PDFOCRReviewEdits(&state).getPageEditRefusal(0), PDFOCRPageEditRefusal::NoResult);
    QCOMPARE(edits.getRegionEditRefusal(0), PDFOCRPageEditRefusal::None);
    QVERIFY(edits.getRegionEditGuard(0).isDone());

    // Not a page of the document
    QCOMPARE(edits.getRegionEditRefusal(3), PDFOCRPageEditRefusal::NoPage);
    QCOMPARE(edits.getRegionEditRefusal(-1), PDFOCRPageEditRefusal::NoPage);
    QCOMPARE(edits.getRegionEditGuard(3).status, PDFOCRPartStatus::Refused);

    // While the text layer is written: every page, with the reason
    QVERIFY(state.setActivity(PDFOCRActivity::Applying));
    QCOMPARE(edits.getRegionEditRefusal(0), PDFOCRPageEditRefusal::Applying);
    QCOMPARE(edits.getRegionEditGuard(0).reason, PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::Applying, 0));
    QVERIFY(state.setActivity(PDFOCRActivity::None));

    // A page of the running job; the other pages stay editable; a stopping recognition refuses all
    QVERIFY(state.setActivity(PDFOCRActivity::Recognizing));
    QVERIFY(state.setPagesInWork(revision, { 1 }));
    QCOMPARE(edits.getRegionEditRefusal(1), PDFOCRPageEditRefusal::InWork);
    QVERIFY(edits.getRegionEditGuard(1).reason.contains(QStringLiteral("Page 2")));
    QVERIFY(edits.getRegionEditGuard(0).isDone());
    QVERIFY(state.setActivity(PDFOCRActivity::Stopping));
    QCOMPARE(edits.getRegionEditRefusal(0), PDFOCRPageEditRefusal::Stopping);
    QVERIFY(state.setPagesInWork(revision, { }));
    QVERIFY(state.setActivity(PDFOCRActivity::None));

    // A result that waits for its page, and one of another content
    QVERIFY(setResult(state, 0, QByteArrayLiteral("a")));
    QVERIFY(setResult(state, 1, QByteArrayLiteral("b")));
    QVERIFY(edits.getRegionEditGuard(0).isDone());
    const quint64 nextRevision = setDocument(state, document);
    QCOMPARE(edits.getRegionEditRefusal(0), PDFOCRPageEditRefusal::Pending);
    QCOMPARE(edits.getRegionEditGuard(0).status, PDFOCRPartStatus::Refused);
    QVERIFY(state.setPageFingerprint(nextRevision, 0, QByteArrayLiteral("a")));
    QVERIFY(state.setPageFingerprint(nextRevision, 1, QByteArrayLiteral("other")));
    QCOMPARE(edits.getRegionEditRefusal(0), PDFOCRPageEditRefusal::None);
    QCOMPARE(edits.getRegionEditRefusal(1), PDFOCRPageEditRefusal::Changed);
    QVERIFY(edits.getRegionEditGuard(1).reason.contains(QStringLiteral("page 2")));

    // Every refusal has its sentence
    for (const PDFOCRPageEditRefusal refusal : { PDFOCRPageEditRefusal::NoRevision, PDFOCRPageEditRefusal::NoPage, PDFOCRPageEditRefusal::Applying,
                                                 PDFOCRPageEditRefusal::Stopping, PDFOCRPageEditRefusal::InWork, PDFOCRPageEditRefusal::Pending,
                                                 PDFOCRPageEditRefusal::Changed })
    {
        QVERIFY(!PDFOCRRegionEdits::getRefusalText(refusal, 0).isEmpty());
    }
    QVERIFY(PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::None, 0).isEmpty());
}

void OCRRegionsTest::regionAddedIsOneUndoStep()
{
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(2));
    QVERIFY(setResult(state, 0, QByteArrayLiteral("a")));
    QVERIFY(!state.getSession()->canUndo());
    PDFOCRRegionEdits edits(&state);

    int firstId = 0;
    int secondId = 0;
    QVERIFY(edits.addRegion(0, createRegion(QRectF(10, 10, 50, 40), QStringLiteral("first")), &firstId).isDone());
    QVERIFY(edits.addRegion(0, createRegion(QRectF(100, 10, 50, 40), QStringLiteral("second")), &secondId).isDone());
    QVERIFY(firstId > 0);
    QVERIFY(secondId > 0);
    QVERIFY(firstId != secondId);

    // In the order they were made; the reading order after the last one
    std::vector<PDFOCRRegion> regions = edits.getRegions(0);
    QCOMPARE(regions.size(), size_t(2));
    QCOMPARE(regions[0].id, firstId);
    QCOMPARE(regions[0].name, QStringLiteral("first"));
    QCOMPARE(regions[0].rect, QRectF(10, 10, 50, 40));
    QCOMPARE(regions[0].order, 1);
    QCOMPARE(regions[1].order, 2);
    QCOMPARE(regions[0].type, PDFOCRRegionType::Recognize);

    // Each addition is one step of the Undo of the tool
    QVERIFY(PDFOCRReviewEdits(&state).undo().isDone());
    QCOMPARE(edits.getRegions(0).size(), size_t(1));
    QVERIFY(PDFOCRReviewEdits(&state).undo().isDone());
    QVERIFY(edits.getRegions(0).empty());
    QVERIFY(!state.getSession()->canUndo());
    QVERIFY(PDFOCRReviewEdits(&state).redo().isDone());
    QCOMPARE(edits.getRegions(0).size(), size_t(1));
    QCOMPARE(edits.getRegions(0)[0].id, firstId);

    // A page without a result: the region makes its record
    QVERIFY(edits.getRegions(1).empty());
    int thirdId = 0;
    QVERIFY(edits.addRegion(1, createRegion(QRectF(0, 0, 200, 100)), &thirdId).isDone());
    QCOMPARE(edits.getRegions(1).size(), size_t(1));
    QVERIFY(!state.hasResults() || state.getResultPages() == std::set<PDFInteger>({ 0 }));
}

void OCRRegionsTest::regionClippedToThePage()
{
    // The page is 200 x 100 points
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    PDFOCRRegionEdits edits(&state);

    // What lies on the page is the region
    int id = 0;
    QVERIFY(edits.addRegion(0, createRegion(QRectF(150, 50, 100, 100)), &id).isDone());
    QCOMPARE(edits.getRegions(0)[0].rect, QRectF(150, 50, 50, 50));

    // A rectangle dragged from the right to the left is the same rectangle
    QVERIFY(edits.addRegion(0, createRegion(QRectF(QPointF(90, 60), QPointF(30, 20))), &id).isDone());
    QCOMPARE(edits.getRegions(0)[1].rect, QRectF(30, 20, 60, 40));

    QRectF clipped;
    QVERIFY(edits.checkRegion(0, createRegion(QRectF(-20, -20, 60, 60)), &clipped).isDone());
    QCOMPARE(clipped, QRectF(0, 0, 40, 40));

    // Outside of the page, thinner than 4 points on the page, not a number: refused with the reason
    const size_t count = edits.getRegions(0).size();
    PDFOCRPartOutcome outcome = edits.addRegion(0, createRegion(QRectF(300, 10, 50, 50)), &id);
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, PDFOCRRegionEdits::getRegionTooSmallText());
    QCOMPARE(id, 0);

    outcome = edits.addRegion(0, createRegion(QRectF(197, 10, 50, 50)), &id);
    QCOMPARE(outcome.reason, PDFOCRRegionEdits::getRegionTooSmallText());
    outcome = edits.addRegion(0, createRegion(QRectF(10, 10, 50, 3.5)), &id);
    QCOMPARE(outcome.reason, PDFOCRRegionEdits::getRegionTooSmallText());
    QVERIFY(edits.checkRegion(0, createRegion(QRectF(10, 10, 4, 4)), nullptr).isDone());

    outcome = edits.addRegion(0, createRegion(QRectF(10, 10, std::numeric_limits<double>::quiet_NaN(), 50)), &id);
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, PDFOCRRegionEdits::getInvalidRegionText());
    outcome = edits.addRegion(0, createRegion(QRectF(10, 10, std::numeric_limits<double>::infinity(), 50)), &id);
    QCOMPARE(outcome.reason, PDFOCRRegionEdits::getInvalidRegionText());

    // A refusal leaves no region and no step
    QCOMPARE(edits.getRegions(0).size(), count);
    QVERIFY(PDFOCRReviewEdits(&state).undo().isDone());
    QVERIFY(PDFOCRReviewEdits(&state).undo().isDone());
    QVERIFY(!state.getSession()->canUndo());
}

void OCRRegionsTest::regionValuesBounded()
{
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    PDFOCRRegionEdits edits(&state);
    const QRectF rect(10, 10, 50, 50);

    // The name: at most 128 characters
    PDFOCRRegion region = createRegion(rect, QString(PDFOCRRegionEdits::MaximumRegionNameLength, QChar('n')));
    QVERIFY(edits.checkRegion(0, region, nullptr).isDone());
    region.name += QChar('n');
    QCOMPARE(edits.checkRegion(0, region, nullptr).reason, PDFOCRRegionEdits::getInvalidRegionNameText());
    QCOMPARE(PDFOCRRegionEdits::MaximumRegionNameLength, 128);

    // The own settings: at most 32 languages, each an identifier that can never be a path
    region = createRegion(rect);
    for (int i = 0; i < PDFOCRConfiguration::MaximumLanguageCount; ++i)
    {
        region.configuration.languages << QStringLiteral("lang%1").arg(i);
    }
    QVERIFY(edits.checkRegion(0, region, nullptr).isDone());
    region.configuration.languages << QStringLiteral("eng");
    QCOMPARE(edits.checkRegion(0, region, nullptr).reason, PDFOCRRegionEdits::getInvalidRegionSettingsText());

    region = createRegion(rect);
    region.configuration.languages = { QStringLiteral("../eng") };
    QCOMPARE(edits.checkRegion(0, region, nullptr).reason, PDFOCRRegionEdits::getInvalidRegionSettingsText());

    // The layout: one of the layouts or -1; the rotation: a quarter turn or -1
    region = createRegion(rect);
    region.configuration.segmentation = int(PDFOCRLayout::SingleBlock);
    region.configuration.rotation = 270;
    QVERIFY(edits.checkRegion(0, region, nullptr).isDone());
    region.configuration.segmentation = 9999;
    QCOMPARE(edits.checkRegion(0, region, nullptr).reason, PDFOCRRegionEdits::getInvalidRegionSettingsText());
    region.configuration.segmentation = -1;
    region.configuration.rotation = 45;
    QCOMPARE(edits.checkRegion(0, region, nullptr).reason, PDFOCRRegionEdits::getInvalidRegionSettingsText());

    // The reading order and the type
    region = createRegion(rect);
    region.order = PDFOCRRegionEdits::MaximumRegionOrder;
    QVERIFY(edits.checkRegion(0, region, nullptr).isDone());
    region.order = PDFOCRRegionEdits::MaximumRegionOrder + 1;
    QCOMPARE(edits.checkRegion(0, region, nullptr).reason, PDFOCRRegionEdits::getInvalidRegionSettingsText());
    region.order = -1;
    QCOMPARE(edits.checkRegion(0, region, nullptr).reason, PDFOCRRegionEdits::getInvalidRegionSettingsText());
    region.order = 0;
    region.type = PDFOCRRegionType(7);
    QCOMPARE(edits.checkRegion(0, region, nullptr).reason, PDFOCRRegionEdits::getInvalidRegionSettingsText());

    // None of them was added
    int id = 0;
    QCOMPARE(edits.addRegion(0, region, &id).status, PDFOCRPartStatus::Refused);
    QVERIFY(edits.getRegions(0).empty());
    QVERIFY(!state.getSession()->canUndo());
}

void OCRRegionsTest::regionCountBounded()
{
    // A page that has the most regions of the model already (a result of a job brings them)
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    PDFOCRPageResult result = createResult(0, QByteArrayLiteral("a"));
    for (int i = 0; i < PDFOCRValidator::MaximumRegionsPerPage - 1; ++i)
    {
        PDFOCRRegion region = createRegion(QRectF(i % 100, (i / 100) % 80, 10, 10));
        region.id = result.allocateId();
        region.order = i + 1;
        result.regions.push_back(std::move(region));
    }
    QVERIFY(state.setPageResult(state.getRevision(), std::move(result)));
    PDFOCRRegionEdits edits(&state);

    // The last one fits, the next one is refused with the bound in the sentence
    int id = 0;
    QVERIFY(edits.addRegion(0, createRegion(QRectF(10, 10, 50, 50)), &id).isDone());
    QCOMPARE(edits.getRegions(0).size(), size_t(PDFOCRValidator::MaximumRegionsPerPage));

    const PDFOCRPartOutcome outcome = edits.addRegion(0, createRegion(QRectF(20, 20, 50, 50)), &id);
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, PDFOCRRegionEdits::getTooManyRegionsText());
    QVERIFY(outcome.reason.contains(QString::number(PDFOCRValidator::MaximumRegionsPerPage)));
    QCOMPARE(id, 0);
    QCOMPARE(edits.getRegions(0).size(), size_t(PDFOCRValidator::MaximumRegionsPerPage));
}

void OCRRegionsTest::regionChanged()
{
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    PDFOCRRegionEdits edits(&state);

    int id = 0;
    QVERIFY(edits.addRegion(0, createRegion(QRectF(10, 10, 50, 40), QStringLiteral("region")), &id).isDone());

    // A move and a new type: one step; the rectangle is clipped again; order 0 keeps the order
    PDFOCRRegion region = edits.getRegions(0)[0];
    region.rect = QRectF(170, 70, 50, 40);
    region.type = PDFOCRRegionType::Exclude;
    region.order = 0;
    QVERIFY(edits.changeRegion(0, region).isDone());
    QCOMPARE(edits.getRegions(0)[0].rect, QRectF(170, 70, 30, 30));
    QCOMPARE(edits.getRegions(0)[0].type, PDFOCRRegionType::Exclude);
    QCOMPARE(edits.getRegions(0)[0].order, 1);
    QCOMPARE(edits.getRegions(0)[0].id, id);

    // A change that changes nothing is done and makes no step: two steps exist, not three
    QVERIFY(edits.changeRegion(0, edits.getRegions(0)[0]).isDone());
    QVERIFY(PDFOCRReviewEdits(&state).undo().isDone());
    QCOMPARE(edits.getRegions(0)[0].rect, QRectF(10, 10, 50, 40));
    QCOMPARE(edits.getRegions(0)[0].type, PDFOCRRegionType::Recognize);
    QVERIFY(PDFOCRReviewEdits(&state).undo().isDone());
    QVERIFY(edits.getRegions(0).empty());
    QVERIFY(!state.getSession()->canUndo());
    QVERIFY(PDFOCRReviewEdits(&state).redo().isDone());

    // A region the page does not have; values that are not valid
    region = edits.getRegions(0)[0];
    region.id = id + 1000;
    QCOMPARE(edits.changeRegion(0, region).reason, PDFOCRRegionEdits::getNoRegionText());
    region.id = id;
    region.rect = QRectF(500, 500, 10, 10);
    QCOMPARE(edits.changeRegion(0, region).reason, PDFOCRRegionEdits::getRegionTooSmallText());
    QCOMPARE(edits.getRegions(0)[0].rect, QRectF(10, 10, 50, 40));
}

void OCRRegionsTest::regionRemoved()
{
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    PDFOCRRegionEdits edits(&state);

    int firstId = 0;
    int secondId = 0;
    QVERIFY(edits.addRegion(0, createRegion(QRectF(10, 10, 50, 40)), &firstId).isDone());
    QVERIFY(edits.addRegion(0, createRegion(QRectF(100, 10, 50, 40)), &secondId).isDone());

    QVERIFY(edits.removeRegion(0, firstId).isDone());
    QCOMPARE(edits.getRegions(0).size(), size_t(1));
    QCOMPARE(edits.getRegions(0)[0].id, secondId);

    // It is not on the page any more
    const PDFOCRPartOutcome outcome = edits.removeRegion(0, firstId);
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, PDFOCRRegionEdits::getNoRegionText());

    // One step: the Undo brings it back at its place
    QVERIFY(PDFOCRReviewEdits(&state).undo().isDone());
    QCOMPARE(edits.getRegions(0).size(), size_t(2));
    QCOMPARE(edits.getRegions(0)[0].id, firstId);
}

void OCRRegionsTest::regionsFromBlocks()
{
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(2));
    QVERIFY(state.setPageResult(state.getRevision(), createResult(0, QByteArrayLiteral("a"), 2)));
    PDFOCRRegionEdits edits(&state);

    // Without a result: "Available after the recognition"
    int count = -1;
    PDFOCRPartOutcome outcome = edits.createRegionsFromBlocks(1, &count);
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, PDFOCRRegionEdits::getRegionsAfterRecognitionText());
    QCOMPARE(outcome.reason, QStringLiteral("Available after the recognition"));
    QCOMPARE(count, 0);

    // A region for each of the two blocks, one step
    QVERIFY(edits.getRegionsFromBlocksGuard(0).isDone());
    QVERIFY(edits.createRegionsFromBlocks(0, &count).isDone());
    QCOMPARE(count, 2);
    QCOMPARE(edits.getRegions(0).size(), size_t(2));

    // Every block has its region now
    outcome = edits.createRegionsFromBlocks(0, &count);
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, PDFOCRRegionEdits::getNoBlockWithoutRegionText());
    QCOMPARE(count, 0);

    QVERIFY(PDFOCRReviewEdits(&state).undo().isDone());
    QVERIFY(edits.getRegions(0).empty());
    QVERIFY(!state.getSession()->canUndo());
}

void OCRRegionsTest::regionEditsRefusedInWork()
{
    // A run takes the regions of its pages when it starts (R10c-14): from the preparation on, the
    // regions of a page of the job cannot change under it
    PDFOCRDocumentState state(nullptr);
    const quint64 revision = setDocument(state, createDocument(2));
    PDFOCRRegionEdits edits(&state);
    int id = 0;
    QVERIFY(edits.addRegion(0, createRegion(QRectF(10, 10, 50, 40)), &id).isDone());

    QVERIFY(state.setActivity(PDFOCRActivity::Preparing));
    QVERIFY(state.setPagesInWork(revision, { 0 }));

    const QString reason = PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::InWork, 0);
    int otherId = -1;
    PDFOCRPartOutcome outcome = edits.addRegion(0, createRegion(QRectF(100, 10, 50, 40)), &otherId);
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, reason);
    QCOMPARE(otherId, 0);

    PDFOCRRegion region = edits.getRegions(0)[0];
    region.rect = QRectF(20, 20, 50, 40);
    QCOMPARE(edits.changeRegion(0, region).reason, reason);
    QCOMPARE(edits.removeRegion(0, id).reason, reason);
    QCOMPARE(edits.createRegionsFromBlocks(0, nullptr).reason, reason);

    QCOMPARE(edits.getRegions(0).size(), size_t(1));
    QCOMPARE(edits.getRegions(0)[0].rect, QRectF(10, 10, 50, 40));

    // The page that is not in the job stays editable
    QVERIFY(edits.addRegion(1, createRegion(QRectF(10, 10, 50, 40)), &otherId).isDone());
}

void OCRRegionsTest::conflictsAreThePlanners()
{
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    PDFOCRRegionEdits edits(&state);

    // Two regions to recognize, overlapping, with different own settings: the run cannot start
    PDFOCRRegion first = createRegion(QRectF(10, 10, 50, 50), QStringLiteral("Heading"));
    first.configuration.languages = { QStringLiteral("eng") };
    PDFOCRRegion second = createRegion(QRectF(40, 20, 50, 50), QStringLiteral("Table"));
    int firstId = 0;
    int secondId = 0;
    QVERIFY(edits.addRegion(0, first, &firstId).isDone());
    QVERIFY(edits.getRegionConflicts(0).isEmpty());
    QVERIFY(edits.addRegion(0, second, &secondId).isDone());

    // The sentence is the one the planner of the run gives for the same regions
    PDFOCRRunPageInput page;
    page.pageIndex = 0;
    page.regions = edits.getRegions(0);
    PDFOCRRunPlanInput input;
    input.pages.push_back(page);
    const PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(input);
    QCOMPARE(plan.regionConflicts.size(), size_t(1));

    const QStringList conflicts = edits.getRegionConflicts(0);
    QCOMPARE(conflicts.size(), 1);
    QCOMPARE(conflicts[0], plan.regionConflicts[0].second);
    QVERIFY(conflicts[0].contains(QStringLiteral("Heading")));
    QVERIFY(conflicts[0].contains(QStringLiteral("Table")));

    // The pair with its common area
    std::vector<PDFOCRRegionOverlap> overlaps = edits.getRegionOverlaps(0);
    QCOMPARE(overlaps.size(), size_t(1));
    QCOMPARE(overlaps[0].firstRegionId, firstId);
    QCOMPARE(overlaps[0].secondRegionId, secondId);
    QCOMPARE(overlaps[0].rect, QRectF(40, 20, 20, 40));

    // The same settings: an overlap is no conflict
    PDFOCRRegion changed = edits.getRegions(0)[1];
    changed.configuration.languages = { QStringLiteral("eng") };
    QVERIFY(edits.changeRegion(0, changed).isDone());
    QVERIFY(edits.getRegionConflicts(0).isEmpty());
    QVERIFY(edits.getRegionOverlaps(0).empty());

    // An excluded region is never in a conflict
    changed.configuration.languages.clear();
    changed.type = PDFOCRRegionType::Exclude;
    QVERIFY(edits.changeRegion(0, changed).isDone());
    QVERIFY(edits.getRegionConflicts(0).isEmpty());
    QVERIFY(edits.getRegionOverlaps(0).empty());

    // Regions that only touch
    changed.type = PDFOCRRegionType::Recognize;
    changed.rect = QRectF(60, 10, 50, 50);
    QVERIFY(edits.changeRegion(0, changed).isDone());
    QVERIFY(edits.getRegionConflicts(0).isEmpty());
    QVERIFY(edits.getRegionOverlaps(0).empty());

    // A page without a record
    PDFOCRDocumentState other(nullptr);
    setDocument(other, createDocument(1));
    QVERIFY(PDFOCRRegionEdits(&other).getRegionConflicts(0).isEmpty());
    QVERIFY(PDFOCRRegionEdits(&other).getRegionOverlaps(0).empty());
}

void OCRRegionsTest::overlapsAgreeWithThePlanner()
{
    // Many regions of three kinds of settings at made-up places: the pairs are exactly the pairs
    // of the definition (both to recognize, intersecting, different settings), and a page has a
    // pair exactly when the planner refuses its run
    std::vector<PDFOCRRegion> regions;
    quint32 seed = 20261219u;
    const auto next = [&seed](int bound)
    {
        seed = seed * 1664525u + 1013904223u;
        return int((seed >> 8) % quint32(bound));
    };

    for (int i = 0; i < 40; ++i)
    {
        PDFOCRRegion region = createRegion(QRectF(next(150), next(60), 5 + next(40), 5 + next(40)), QStringLiteral("region-%1-end").arg(i, 2, 10, QChar('0')));
        region.id = i + 1;
        region.order = i + 1;
        region.type = (i % 7 == 6) ? PDFOCRRegionType::Exclude : PDFOCRRegionType::Recognize;
        switch (i % 3)
        {
            case 0:
                break;
            case 1:
                region.configuration.languages = { QStringLiteral("eng") };
                break;
            default:
                region.configuration.segmentation = int(PDFOCRLayout::SingleBlock);
                break;
        }
        regions.push_back(std::move(region));
    }

    bool hadConflict = false;
    bool hadNone = false;
    for (size_t count = 1; count <= regions.size(); ++count)
    {
        const std::vector<PDFOCRRegion> subset(regions.cbegin(), regions.cbegin() + count);

        std::set<std::pair<int, int>> expected;
        for (size_t i = 0; i < subset.size(); ++i)
        {
            for (size_t j = i + 1; j < subset.size(); ++j)
            {
                const PDFOCRRegion& a = subset[i];
                const PDFOCRRegion& b = subset[j];
                if (a.type == PDFOCRRegionType::Recognize && b.type == PDFOCRRegionType::Recognize &&
                    a.rect.intersects(b.rect) && !(a.configuration == b.configuration))
                {
                    expected.insert(std::make_pair(qMin(a.id, b.id), qMax(a.id, b.id)));
                }
            }
        }

        const std::vector<PDFOCRRegionOverlap> overlaps = PDFOCRRegionEdits::findRegionOverlaps(subset);
        QCOMPARE(overlaps.size(), qMin(expected.size(), size_t(PDFOCRRegionEdits::MaximumOverlaps)));
        std::set<std::pair<int, int>> found;
        for (const PDFOCRRegionOverlap& overlap : overlaps)
        {
            const std::pair<int, int> pair(qMin(overlap.firstRegionId, overlap.secondRegionId), qMax(overlap.firstRegionId, overlap.secondRegionId));
            QVERIFY(expected.count(pair) > 0);
            QVERIFY(found.insert(pair).second);
            QCOMPARE(overlap.rect, subset[size_t(overlap.firstRegionId - 1)].rect.intersected(subset[size_t(overlap.secondRegionId - 1)].rect));
        }

        PDFOCRRunPageInput page;
        page.pageIndex = 4;
        page.regions = subset;
        PDFOCRRunPlanInput input;
        input.pages.push_back(page);
        const PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(input);
        QCOMPARE(plan.regionConflicts.empty(), overlaps.empty());
        if (!overlaps.empty())
        {
            // The pair the planner names is the first pair here
            const QString text = plan.regionConflicts[0].second;
            QVERIFY2(text.contains(subset[size_t(overlaps[0].firstRegionId - 1)].name), qPrintable(text));
            QVERIFY2(text.contains(subset[size_t(overlaps[0].secondRegionId - 1)].name), qPrintable(text));
            hadConflict = true;
        }
        else
        {
            hadNone = true;
        }
    }
    QVERIFY(hadConflict);
    QVERIFY(hadNone);

    // R12a-14: the boundary cases a random sample may miss, each with its pairs by the definition (an intersection
    // of positive area, QRectF::intersects): equal left edges apart and overlapping, touching by an edge, one region
    // inside another, a region of zero width
    const auto createFixed = [](int id, const QRectF& rect, const QString& language)
    {
        PDFOCRRegion region = createRegion(rect, QStringLiteral("fixed-%1").arg(id));
        region.id = id;
        region.order = id;
        region.configuration.languages = { language };
        return region;
    };
    const std::vector<PDFOCRRegion> fixed = {
        createFixed(1, QRectF(10, 10, 20, 20), QStringLiteral("eng")),     // equal left edge with 2 and 3
        createFixed(2, QRectF(10, 40, 20, 20), QStringLiteral("deu")),     // below 1, apart
        createFixed(3, QRectF(10, 25, 20, 10), QStringLiteral("fra")),     // overlaps 1 (y 25 - 30) and 2 (y 40 - 35: no)
        createFixed(4, QRectF(30, 10, 20, 20), QStringLiteral("ces")),     // touches 1 by its left edge
        createFixed(5, QRectF(100, 10, 60, 60), QStringLiteral("pol")),    // holds 6
        createFixed(6, QRectF(110, 20, 10, 10), QStringLiteral("slk")),
        createFixed(7, QRectF(105, 15, 0, 30), QStringLiteral("ita")),     // zero width inside 5
    };
    std::set<std::pair<int, int>> fixedFound;
    for (const PDFOCRRegionOverlap& overlap : PDFOCRRegionEdits::findRegionOverlaps(fixed))
    {
        fixedFound.insert(std::make_pair(qMin(overlap.firstRegionId, overlap.secondRegionId), qMax(overlap.firstRegionId, overlap.secondRegionId)));
    }
    QCOMPARE(fixedFound, (std::set<std::pair<int, int>>({ { 1, 3 }, { 5, 6 } })));

    for (const std::vector<int>& ids : { std::vector<int>({ 1, 2 }), std::vector<int>({ 1, 4 }), std::vector<int>({ 5, 7 }), std::vector<int>({ 5, 6 }) })
    {
        std::vector<PDFOCRRegion> pair;
        for (const int id : ids)
        {
            pair.push_back(fixed[size_t(id - 1)]);
        }
        PDFOCRRunPageInput page;
        page.pageIndex = 0;
        page.regions = pair;
        PDFOCRRunPlanInput input;
        input.pages.push_back(page);
        QCOMPARE(PDFOCRRunPlanner::plan(input).regionConflicts.empty(), PDFOCRRegionEdits::findRegionOverlaps(pair).empty());
        QCOMPARE(PDFOCRRegionEdits::findRegionOverlaps(pair).empty(), !pair[0].rect.intersects(pair[1].rect));
    }
}

void OCRRegionsTest::overlapsBounded()
{
    // Two hundred regions over each other, each with other settings: 19 900 pairs, 64 are given
    std::vector<PDFOCRRegion> regions;
    for (int i = 0; i < 200; ++i)
    {
        PDFOCRRegion region = createRegion(QRectF(10, 10, 100, 50));
        region.id = i + 1;
        region.configuration.languages = { QStringLiteral("lang%1").arg(i) };
        regions.push_back(std::move(region));
    }
    QCOMPARE(PDFOCRRegionEdits::MaximumOverlaps, 64);
    QCOMPARE(PDFOCRRegionEdits::findRegionOverlaps(regions).size(), size_t(64));
}

// -------------------------------------------------------------------------
// The page exception
// -------------------------------------------------------------------------

void OCRRegionsTest::pageSettingsGuard()
{
    PDFOCRDocumentState empty(nullptr);
    QCOMPARE(PDFOCRRegionEdits(&empty).getPageSettingsGuard(0).status, PDFOCRPartStatus::Refused);
    QCOMPARE(PDFOCRRegionEdits(&empty).getPageSettingsGuard(0).reason, PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::NoRevision, 0));

    PDFOCRDocumentState state(nullptr);
    const PDFDocumentPointer document = createDocument(3);
    quint64 revision = setDocument(state, document);
    PDFOCRRegionEdits edits(&state);
    PDFOCRPageSettings settings;
    settings.rotation = 90;

    QVERIFY(edits.getPageSettingsGuard(0).isDone());
    QCOMPARE(edits.getPageSettingsGuard(3).reason, PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::NoPage, 3));

    QVERIFY(state.setActivity(PDFOCRActivity::Applying));
    QCOMPARE(edits.setPageSettings(0, settings).reason, PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::Applying, 0));
    QVERIFY(state.setActivity(PDFOCRActivity::None));

    QVERIFY(state.setActivity(PDFOCRActivity::Recognizing));
    QVERIFY(state.setPagesInWork(revision, { 1 }));
    QCOMPARE(edits.setPageSettings(1, settings).reason, PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::InWork, 1));
    QCOMPARE(edits.clearPageSettings(1).reason, PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::InWork, 1));
    QCOMPARE(edits.setPageExceptionOn(1, true).reason, PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::InWork, 1));
    QVERIFY(edits.getPageSettingsGuard(0).isDone());
    QVERIFY(state.setActivity(PDFOCRActivity::Stopping));
    QCOMPARE(edits.setPageSettings(0, settings).reason, PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::Stopping, 0));
    QVERIFY(state.setPagesInWork(revision, { }));
    QVERIFY(state.setActivity(PDFOCRActivity::None));

    // Nothing was stored by a refusal
    QVERIFY(!state.getSession()->getPageOverride(0));
    QVERIFY(!state.getSession()->getPageOverride(1));

    // A setting belongs to the page, not to its result: an outdated result does not stop it
    QVERIFY(setResult(state, 0, QByteArrayLiteral("a")));
    revision = setDocument(state, document);
    QCOMPARE(state.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Pending);
    QVERIFY(edits.setPageSettings(0, settings).isDone());
    QVERIFY(state.setPageFingerprint(revision, 0, QByteArrayLiteral("other")));
    QCOMPARE(state.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Changed);
    settings.rotation = 180;
    QVERIFY(edits.setPageSettings(0, settings).isDone());
    QCOMPARE(edits.getPageSettings(0).rotation, std::optional<int>(180));
}

void OCRRegionsTest::pageExceptionOnAndOff()
{
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(3));
    PDFOCRConfiguration configuration = state.getSession()->getConfiguration();
    configuration.languages = { QStringLiteral("eng"), QStringLiteral("deu") };
    configuration.layout = PDFOCRLayout::SingleColumn;
    configuration.preprocessing.rotation = 90;
    state.getSession()->setConfiguration(configuration);
    PDFOCRRegionEdits edits(&state);

    QVERIFY(!edits.isPageExceptionOn(1));
    QVERIFY(edits.getPageSettings(1).isEmpty());

    // Switched on: the page has the common values of now as its own
    QVERIFY(edits.setPageExceptionOn(1, true).isDone());
    QVERIFY(edits.isPageExceptionOn(1));
    QVERIFY(!edits.isPageExceptionOn(0));
    PDFOCRPageSettings settings = edits.getPageSettings(1);
    QCOMPARE(settings.languages, std::optional<QStringList>(QStringList({ QStringLiteral("eng"), QStringLiteral("deu") })));
    QCOMPARE(settings.layout, std::optional<PDFOCRLayout>(PDFOCRLayout::SingleColumn));
    QCOMPARE(settings.rotation, std::optional<int>(90));
    QVERIFY(!settings.recognizeIfBlank);

    // The exception keeps its values when the common ones change
    configuration.layout = PDFOCRLayout::Automatic;
    state.getSession()->setConfiguration(configuration);
    QCOMPARE(state.getSession()->getEffectiveConfiguration(1).layout, PDFOCRLayout::SingleColumn);
    QCOMPARE(state.getSession()->getEffectiveConfiguration(0).layout, PDFOCRLayout::Automatic);

    // A setting is no step of the Undo
    QVERIFY(!state.getSession()->canUndo());

    // "Use common settings": every own value goes, the corners of the perspective stay
    const PDFOCRQuad corners = PDFOCRQuad::fromRect(QRectF(10, 10, 180, 80));
    QVERIFY(edits.setPerspective(1, corners).isDone());
    QVERIFY(edits.setPageExceptionOn(1, false).isDone());
    QVERIFY(!edits.isPageExceptionOn(1));
    QVERIFY(edits.getPageSettings(1).isEmpty());
    QCOMPARE(edits.getPerspective(1), std::optional<PDFOCRQuad>(corners));
    QCOMPARE(state.getSession()->getEffectiveConfiguration(1).layout, PDFOCRLayout::Automatic);

    // "Recognize this page even if blank" alone is an exception
    settings = PDFOCRPageSettings();
    settings.recognizeIfBlank = true;
    QVERIFY(edits.setPageSettings(2, settings).isDone());
    QVERIFY(edits.isPageExceptionOn(2));
    QVERIFY(state.getSession()->getPage(2)->blankDetectionOverridden);
    QVERIFY(edits.getPageSettings(2).recognizeIfBlank);
    QVERIFY(edits.clearPageSettings(2).isDone());
    QVERIFY(!edits.isPageExceptionOn(2));
    QVERIFY(!state.getSession()->getPage(2)->blankDetectionOverridden);
}

void OCRRegionsTest::pageSettingsKeepTheRest()
{
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    PDFOCRRegionEdits edits(&state);

    // What an old project brought and the dialog does not show
    const PDFOCRQuad corners = PDFOCRQuad::fromRect(QRectF(10, 10, 180, 80));
    PDFOCRPageOverride pageOverride;
    pageOverride.dpi = 400.0;
    pageOverride.deskew = true;
    pageOverride.perspective = corners;
    pageOverride.layout = PDFOCRLayout::SingleBlock;
    state.getSession()->setPageOverride(0, pageOverride);
    QVERIFY(edits.isPageExceptionOn(0));

    // The dialog replaces its three values and keeps the rest
    PDFOCRPageSettings settings;
    settings.languages = QStringList({ QStringLiteral("eng") });
    QVERIFY(edits.setPageSettings(0, settings).isDone());
    PDFOCRPageOverride stored = *state.getSession()->getPageOverride(0);
    QCOMPARE(stored.languages, std::optional<QStringList>(QStringList({ QStringLiteral("eng") })));
    QVERIFY(!stored.layout);
    QVERIFY(!stored.rotation);
    QCOMPARE(stored.dpi, std::optional<double>(400.0));
    QCOMPARE(stored.deskew, std::optional<bool>(true));
    QCOMPARE(stored.perspective, std::optional<PDFOCRQuad>(corners));

    // The same values again change nothing and report nothing
    QSignalSpy spy(state.getSession(), &PDFOCRSession::pageChanged);
    QVERIFY(edits.setPageSettings(0, settings).isDone());
    QCOMPARE(spy.count(), 0);

    // "Use common settings" drops also what the dialog does not show; only the corners stay
    QVERIFY(edits.clearPageSettings(0).isDone());
    stored = *state.getSession()->getPageOverride(0);
    QVERIFY(!stored.languages);
    QVERIFY(!stored.dpi);
    QVERIFY(!stored.deskew);
    QCOMPARE(stored.perspective, std::optional<PDFOCRQuad>(corners));
    QVERIFY(!edits.isPageExceptionOn(0));
}

void OCRRegionsTest::pageSettingsValidated()
{
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    PDFOCRRegionEdits edits(&state);
    const QString reason = PDFOCRRegionEdits::getInvalidPageSettingsText();

    // An own list of languages is never empty
    PDFOCRPageSettings settings;
    settings.languages = QStringList();
    QCOMPARE(edits.setPageSettings(0, settings).reason, reason);

    QStringList languages;
    for (int i = 0; i < PDFOCRConfiguration::MaximumLanguageCount; ++i)
    {
        languages << QStringLiteral("lang%1").arg(i);
    }
    settings.languages = languages;
    QVERIFY(PDFOCRRegionEdits::checkPageSettings(settings).isDone());
    languages << QStringLiteral("eng");
    settings.languages = languages;
    QCOMPARE(edits.setPageSettings(0, settings).reason, reason);

    settings.languages = QStringList({ QStringLiteral("..\\models\\eng") });
    QCOMPARE(edits.setPageSettings(0, settings).reason, reason);

    settings = PDFOCRPageSettings();
    settings.rotation = 45;
    QCOMPARE(edits.setPageSettings(0, settings).reason, reason);

    settings = PDFOCRPageSettings();
    settings.layout = PDFOCRLayout(99);
    QCOMPARE(edits.setPageSettings(0, settings).reason, reason);

    // Nothing of it was stored
    QVERIFY(!state.getSession()->getPageOverride(0));
    QVERIFY(!edits.isPageExceptionOn(0));

    for (const int rotation : { 0, 90, 180, 270 })
    {
        settings = PDFOCRPageSettings();
        settings.rotation = rotation;
        QVERIFY(PDFOCRRegionEdits::checkPageSettings(settings).isDone());
    }
}

// -------------------------------------------------------------------------
// The perspective
// -------------------------------------------------------------------------

void OCRRegionsTest::perspectiveValidated()
{
    // The page is 200 x 100 points
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    PDFOCRRegionEdits edits(&state);

    QVERIFY(edits.validatePerspective(0, PDFOCRQuad::fromRect(QRectF(10, 10, 180, 80))).isDone());

    // A corner dragged onto the very edge (within one point) is on the page; five points out is not
    QVERIFY(edits.validatePerspective(0, PDFOCRQuad::fromRect(QRectF(-0.5, -0.5, 201, 101))).isDone());
    PDFOCRPartOutcome outcome = edits.validatePerspective(0, PDFOCRQuad::fromRect(QRectF(10, 10, 195, 80)));
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, PDFOCRRegionEdits::getPerspectiveOutsideText());

    // The rules of the correction itself: at least a fifth of the page, convex, numbers
    outcome = edits.validatePerspective(0, PDFOCRQuad::fromRect(QRectF(10, 10, 50, 50)));
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QVERIFY(!outcome.reason.isEmpty());
    QVERIFY(outcome.reason != PDFOCRRegionEdits::getPerspectiveOutsideText());

    PDFOCRQuad crossed;
    crossed.points = { QPointF(10, 10), QPointF(190, 90), QPointF(190, 10), QPointF(10, 90) };
    QCOMPARE(edits.validatePerspective(0, crossed).status, PDFOCRPartStatus::Refused);

    PDFOCRQuad notNumbers = PDFOCRQuad::fromRect(QRectF(10, 10, 180, 80));
    notNumbers.points[2] = QPointF(std::numeric_limits<double>::quiet_NaN(), 50);
    QCOMPARE(edits.validatePerspective(0, notNumbers).status, PDFOCRPartStatus::Refused);
    QCOMPARE(edits.validatePerspective(0, PDFOCRQuad()).status, PDFOCRPartStatus::Refused);

    // A page the document does not have
    outcome = edits.validatePerspective(5, PDFOCRQuad::fromRect(QRectF(10, 10, 180, 80)));
    QCOMPARE(outcome.reason, PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::NoPage, 5));
}

void OCRRegionsTest::perspectiveSetAndCleared()
{
    PDFOCRDocumentState state(nullptr);
    const quint64 revision = setDocument(state, createDocument(2));
    PDFOCRRegionEdits edits(&state);
    const PDFOCRQuad corners = PDFOCRQuad::fromRect(QRectF(10, 10, 180, 80));

    QVERIFY(!edits.getPerspective(0));
    QVERIFY(edits.setPerspective(0, corners).isDone());
    QCOMPARE(edits.getPerspective(0), std::optional<PDFOCRQuad>(corners));
    QCOMPARE(state.getSession()->getEffectiveConfiguration(0).preprocessing.perspective, std::optional<PDFOCRQuad>(corners));

    // The corners are not a page exception (they have their own tag) and no step of the Undo
    QVERIFY(!edits.isPageExceptionOn(0));
    QVERIFY(!state.getSession()->canUndo());

    // Corners that are not valid are not stored
    QCOMPARE(edits.setPerspective(0, PDFOCRQuad::fromRect(QRectF(10, 10, 250, 80))).reason, PDFOCRRegionEdits::getPerspectiveOutsideText());
    QCOMPARE(edits.getPerspective(0), std::optional<PDFOCRQuad>(corners));

    // A page of the job
    QVERIFY(state.setActivity(PDFOCRActivity::Recognizing));
    QVERIFY(state.setPagesInWork(revision, { 0 }));
    QCOMPARE(edits.clearPerspective(0).reason, PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::InWork, 0));
    QCOMPARE(edits.setPerspective(0, corners).reason, PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::InWork, 0));
    QCOMPARE(edits.getPerspective(0), std::optional<PDFOCRQuad>(corners));
    QVERIFY(state.setPagesInWork(revision, { }));
    QVERIFY(state.setActivity(PDFOCRActivity::None));

    // "Reset Corners"
    QVERIFY(edits.clearPerspective(0).isDone());
    QVERIFY(!edits.getPerspective(0));
    QVERIFY(!state.getSession()->getPageOverride(0));
}

void OCRRegionsTest::perspectiveCopiedToCheckedPages()
{
    // Pages 0 - 3 are equal, page 4 is wider, page 5 is rotated
    std::vector<PageSpec> pages(6);
    pages[4].size = QSizeF(300, 100);
    pages[5].rotation = PageRotation::Rotate90;

    PDFOCRDocumentState state(nullptr);
    const quint64 revision = setDocument(state, createDocument(pages));
    PDFOCRRegionEdits edits(&state);
    const PDFOCRQuad corners = PDFOCRQuad::fromRect(QRectF(10, 10, 180, 80));
    state.setCheckedPages({ 0, 1, 2, 4, 5 });

    // A page without corners gives none
    int changedPages = -1;
    PDFOCRPartOutcome outcome = edits.copyPerspective(3, &changedPages);
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, PDFOCRRegionEdits::getNoPerspectiveText());
    QCOMPARE(changedPages, 0);

    QVERIFY(edits.setPerspective(0, corners).isDone());
    QVERIFY(state.setActivity(PDFOCRActivity::Recognizing));
    QVERIFY(state.setPagesInWork(revision, { 2 }));

    // "Used for 1 page, 2 of a different size skipped": the checked pages of the same box and
    // rotation that are not in the job; the source is not counted, an unchecked page is not touched
    const PDFOCRPerspectiveCopy copy = edits.copyPerspectiveToCheckedPages(0);
    QVERIFY(copy.outcome.isDone());
    QCOMPARE(copy.changedPages, 1);
    QCOMPARE(copy.differentPages, 2);
    QCOMPARE(copy.refusedPages, 1);
    QCOMPARE(edits.getPerspective(1), std::optional<PDFOCRQuad>(corners));
    QVERIFY(!edits.getPerspective(2));
    QVERIFY(!edits.getPerspective(3));
    QVERIFY(!edits.getPerspective(4));
    QVERIFY(!edits.getPerspective(5));
    QVERIFY(!state.getSession()->canUndo());

    // The other own values of a target page stay
    QVERIFY(state.setPagesInWork(revision, { }));
    QVERIFY(state.setActivity(PDFOCRActivity::None));
    PDFOCRPageSettings settings;
    settings.rotation = 180;
    QVERIFY(edits.setPageSettings(2, settings).isDone());
    QVERIFY(edits.copyPerspective(0, &changedPages).isDone());
    QCOMPARE(changedPages, 2);
    QCOMPARE(edits.getPerspective(2), std::optional<PDFOCRQuad>(corners));
    QCOMPARE(edits.getPageSettings(2).rotation, std::optional<int>(180));

    // While a recognition stops no page can be changed
    QVERIFY(state.setActivity(PDFOCRActivity::Recognizing));
    QVERIFY(state.setActivity(PDFOCRActivity::Stopping));
    outcome = edits.copyPerspective(0, &changedPages);
    QCOMPARE(outcome.reason, PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::Stopping, 0));
    QCOMPARE(changedPages, 0);
}

// -------------------------------------------------------------------------
// The costs and the values of a file
// -------------------------------------------------------------------------

void OCRRegionsTest::twoThousandPages()
{
    // Two thousand recognized and saved pages: an edit of the regions of one page touches that
    // one page, the copy of the corners each checked page once
    const int pageCount = 2000;
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(pageCount));
    std::set<PDFInteger> allPages;
    for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        QVERIFY(setResult(state, pageIndex, QByteArray::number(qlonglong(pageIndex))));
        allPages.insert(pageIndex);
    }
    QVERIFY(state.hasUnsavedWork());
    QVERIFY(saveWork(state));
    QVERIFY(!state.hasUnsavedWork());
    PDFOCRRegionEdits edits(&state);

    QSignalSpy pageSpy(&state, &PDFOCRDocumentState::pageChanged);
    QSignalSpy pagesSpy(&state, &PDFOCRDocumentState::pagesChanged);
    int firstId = 0;
    int secondId = 0;
    PDFOCRRegion first = createRegion(QRectF(10, 10, 50, 50));
    first.configuration.rotation = 90;
    QVERIFY(edits.addRegion(1234, first, &firstId).isDone());
    QCOMPARE(pageSpy.count(), 1);
    QCOMPARE(pageSpy[0][0].toLongLong(), qlonglong(1234));
    QVERIFY(edits.addRegion(1234, createRegion(QRectF(40, 20, 50, 50)), &secondId).isDone());
    QCOMPARE(pageSpy.count(), 2);
    QCOMPARE(pagesSpy.count(), 0);
    QCOMPARE(edits.getRegionConflicts(1234).size(), 1);
    QCOMPARE(edits.getRegionOverlaps(1234).size(), size_t(1));
    QVERIFY(edits.getRegionConflicts(1233).isEmpty());

    // The one page is the unsaved work
    QVERIFY(state.hasUnsavedWork());
    QCOMPARE(getUnsavedPages(state), std::set<PDFInteger>({ 1234 }));

    // The corners of page 0 for the 1 999 other checked pages: one write per page, none when
    // nothing changes
    state.setCheckedPages(allPages);
    const PDFOCRQuad corners = PDFOCRQuad::fromRect(QRectF(10, 10, 180, 80));
    QVERIFY(edits.setPerspective(0, corners).isDone());
    QSignalSpy sessionSpy(state.getSession(), &PDFOCRSession::pageChanged);
    PDFOCRPerspectiveCopy copy = edits.copyPerspectiveToCheckedPages(0);
    QVERIFY(copy.outcome.isDone());
    QCOMPARE(copy.changedPages, pageCount - 1);
    QCOMPARE(copy.differentPages, 0);
    QCOMPARE(copy.refusedPages, 0);
    QCOMPARE(sessionSpy.count(), pageCount - 1);
    QCOMPARE(edits.getPerspective(1999), std::optional<PDFOCRQuad>(corners));

    copy = edits.copyPerspectiveToCheckedPages(0);
    QCOMPARE(copy.changedPages, pageCount - 1);
    QCOMPARE(sessionSpy.count(), pageCount - 1);
}

void OCRRegionsTest::valuesOfAProjectFile()
{
    // The checks a project file is validated with: the same rules, for a crop box the caller has
    const QRectF cropBox(0, 0, 200, 100);
    QRectF clipped;
    QVERIFY(PDFOCRRegionEdits::checkRegionOfPage(createRegion(QRectF(150, 50, 100, 100)), cropBox, &clipped).isDone());
    QCOMPARE(clipped, QRectF(150, 50, 50, 50));
    QCOMPARE(PDFOCRRegionEdits::checkRegionOfPage(createRegion(QRectF(400, 400, 10, 10)), cropBox, &clipped).reason, PDFOCRRegionEdits::getRegionTooSmallText());
    QVERIFY(!clipped.isValid());

    PDFOCRPageOverride pageOverride;
    QVERIFY(PDFOCRRegionEdits::checkPageOverride(pageOverride, cropBox).isDone());

    // The resolution: 150 - 1200 DPI, a number
    pageOverride.dpi = 300.0;
    QVERIFY(PDFOCRRegionEdits::checkPageOverride(pageOverride, cropBox).isDone());
    for (const double dpi : { 100.0, 1201.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), -300.0 })
    {
        pageOverride.dpi = dpi;
        QCOMPARE(PDFOCRRegionEdits::checkPageOverride(pageOverride, cropBox).reason, PDFOCRRegionEdits::getInvalidPageSettingsText());
    }

    // A language that would be a path
    pageOverride = PDFOCRPageOverride();
    pageOverride.languages = QStringList({ QStringLiteral("../../eng") });
    QCOMPARE(PDFOCRRegionEdits::checkPageOverride(pageOverride, cropBox).reason, PDFOCRRegionEdits::getInvalidPageSettingsText());

    // Corners outside of the page
    pageOverride = PDFOCRPageOverride();
    pageOverride.perspective = PDFOCRQuad::fromRect(QRectF(10, 10, 180, 80));
    QVERIFY(PDFOCRRegionEdits::checkPageOverride(pageOverride, cropBox).isDone());
    pageOverride.perspective = PDFOCRQuad::fromRect(QRectF(10, 10, 1800, 80));
    QCOMPARE(PDFOCRRegionEdits::checkPageOverride(pageOverride, cropBox).reason, PDFOCRRegionEdits::getPerspectiveOutsideText());
}

// -------------------------------------------------------------------------
// The unsaved work
// -------------------------------------------------------------------------

void OCRRegionsTest::unsavedNewResult()
{
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(3));
    QVERIFY(!state.hasUnsavedWork());

    // What is not work: the checked pages, the settings, a region and an exception of a page
    // without a result, a page that failed
    state.setCheckedPages({ 0, 1 });
    PDFOCRConfiguration configuration = state.getSession()->getConfiguration();
    configuration.languages = { QStringLiteral("eng") };
    state.getSession()->setConfiguration(configuration);
    int id = 0;
    QVERIFY(PDFOCRRegionEdits(&state).addRegion(2, createRegion(QRectF(10, 10, 50, 50)), &id).isDone());
    QVERIFY(PDFOCRRegionEdits(&state).setPageExceptionOn(2, true).isDone());
    PDFOCRPageResult failed;
    failed.pageIndex = 1;
    failed.state = PDFOCRPageState::Error;
    QVERIFY(state.setPageResult(state.getRevision(), failed));
    QVERIFY(!state.hasUnsavedWork());
    QVERIFY(!state.getLeaveBlock().hasUnsavedResults);

    // A result is
    QVERIFY(setResult(state, 0, QByteArrayLiteral("a")));
    QVERIFY(state.hasUnsavedWork());
    QVERIFY(state.isPageWorkUnsaved(0));
    QVERIFY(!state.isPageWorkUnsaved(1));
    QVERIFY(!state.isPageWorkUnsaved(2));
    QVERIFY(state.getLeaveBlock().hasUnsavedResults);
}

void OCRRegionsTest::unsavedAfterSave()
{
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(3));
    QVERIFY(setResult(state, 0, QByteArrayLiteral("a")));
    QVERIFY(setResult(state, 1, QByteArrayLiteral("b")));

    // A save that failed saves nothing; the token of another save is not the running save
    quint64 token = state.beginWorkSave();
    QVERIFY(token != 0);
    QVERIFY(!state.endWorkSave(token + 1, true));
    QVERIFY(!state.endWorkSave(0, true));
    QVERIFY(state.hasUnsavedWork());
    QVERIFY(state.endWorkSave(token, false));
    QVERIFY(state.hasUnsavedWork());

    // A save ends once
    token = state.beginWorkSave();
    QVERIFY(state.endWorkSave(token, true));
    QVERIFY(!state.hasUnsavedWork());
    QVERIFY(!state.endWorkSave(token, true));

    // A correction after the save is newer than the file
    int id = 0;
    QVERIFY(PDFOCRRegionEdits(&state).addRegion(0, createRegion(QRectF(10, 10, 50, 50)), &id).isDone());
    QVERIFY(state.hasUnsavedWork());
    QCOMPARE(getUnsavedPages(state), std::set<PDFInteger>({ 0 }));

    // The Undo back to the saved content stays unsaved: the state compares no contents
    QVERIFY(PDFOCRReviewEdits(&state).undo().isDone());
    QVERIFY(state.hasUnsavedWork());
    QVERIFY(saveWork(state));
    QVERIFY(!state.hasUnsavedWork());

    // A new result of a saved page
    QVERIFY(setResult(state, 1, QByteArrayLiteral("b")));
    QCOMPARE(getUnsavedPages(state), std::set<PDFInteger>({ 1 }));
    QVERIFY(saveWork(state));

    // What changes while the file is being written is not in the file
    token = state.beginWorkSave();
    QVERIFY(setResult(state, 2, QByteArrayLiteral("c")));
    QVERIFY(PDFOCRRegionEdits(&state).addRegion(0, createRegion(QRectF(10, 10, 50, 50)), &id).isDone());
    QVERIFY(state.endWorkSave(token, true));
    QCOMPARE(getUnsavedPages(state), std::set<PDFInteger>({ 0, 2 }));

    // A second save replaces the first one, whose end is ignored
    token = state.beginWorkSave();
    const quint64 second = state.beginWorkSave();
    QVERIFY(second != token);
    QVERIFY(!state.endWorkSave(token, true));
    QVERIFY(state.hasUnsavedWork());
    QVERIFY(state.endWorkSave(second, true));
    QVERIFY(!state.hasUnsavedWork());
}

void OCRRegionsTest::unsavedAfterApply()
{
    const PDFDocumentPointer document = createDocument(3);

    // Everything written into the PDF by Apply and nothing changed since: not unsaved
    {
        PDFOCRDocumentState state(nullptr);
        setDocument(state, document);
        QVERIFY(setResult(state, 0, QByteArrayLiteral("a")));
        QVERIFY(setResult(state, 1, QByteArrayLiteral("b")));
        state.setAppliedRevision(createEnvironment(document), PDFOCRDocumentFacts(), { { 0, QByteArrayLiteral("a2") }, { 1, QByteArrayLiteral("b2") } });
        QVERIFY(!state.hasUnappliedResults());
        QVERIFY(!state.hasUnsavedWork());
        QVERIFY(!state.getLeaveBlock().hasUnsavedResults);

        // A correction after the apply
        int id = 0;
        QVERIFY(PDFOCRRegionEdits(&state).addRegion(1, createRegion(QRectF(10, 10, 50, 50)), &id).isDone());
        QCOMPARE(getUnsavedPages(state), std::set<PDFInteger>({ 1 }));
        QVERIFY(state.hasUnappliedResults());
    }

    // Only one of two pages was written
    {
        PDFOCRDocumentState state(nullptr);
        setDocument(state, document);
        QVERIFY(setResult(state, 0, QByteArrayLiteral("a")));
        QVERIFY(setResult(state, 1, QByteArrayLiteral("b")));
        const quint64 revision = state.setAppliedRevision(createEnvironment(document), PDFOCRDocumentFacts(), { { 0, QByteArrayLiteral("a2") } }).revision;
        QCOMPARE(getUnsavedPages(state), std::set<PDFInteger>({ 1 }));
        QVERIFY(state.setPageFingerprint(revision, 1, QByteArrayLiteral("b")));
        QCOMPARE(getUnsavedPages(state), std::set<PDFInteger>({ 1 }));
    }

    // Only the reviewed words were written: applied, and still unsaved
    {
        PDFOCRDocumentState state(nullptr);
        setDocument(state, document);
        QVERIFY(setResult(state, 0, QByteArrayLiteral("a")));
        state.setAppliedRevision(createEnvironment(document), PDFOCRDocumentFacts(), { { 0, QByteArrayLiteral("a2") } }, false);
        QVERIFY(!state.hasUnappliedResults());
        QVERIFY(state.hasUnsavedWork());

        // The whole text written afterwards makes it safe; the reviewed words only again do not keep it
        state.setAppliedRevision(createEnvironment(document), PDFOCRDocumentFacts(), { { 0, QByteArrayLiteral("a3") } }, true);
        QVERIFY(!state.hasUnsavedWork());
        state.setAppliedRevision(createEnvironment(document), PDFOCRDocumentFacts(), { { 0, QByteArrayLiteral("a4") } }, false);
        QVERIFY(state.hasUnsavedWork());
    }
}

void OCRRegionsTest::unsavedAfterOutsideChange()
{
    const PDFDocumentPointer document = createDocument(2);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    QVERIFY(setResult(state, 0, QByteArrayLiteral("a")));
    state.setAppliedRevision(createEnvironment(document), PDFOCRDocumentFacts(), { { 0, QByteArrayLiteral("a2") } });
    QVERIFY(!state.hasUnsavedWork());

    // The document changed from outside: until the page is compared, its text is not known to be there
    quint64 revision = setDocument(state, document);
    QVERIFY(state.hasUnsavedWork());

    // The page still has the written content: the work is in the document
    QVERIFY(state.setPageFingerprint(revision, 0, QByteArrayLiteral("a2")));
    QVERIFY(!state.hasUnsavedWork());

    // The page has another content (the Undo of the apply in the tab): the work is in no file
    revision = setDocument(state, document);
    QVERIFY(state.setPageFingerprint(revision, 0, QByteArrayLiteral("a")));
    QCOMPARE(state.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Changed);
    QVERIFY(state.hasUnsavedWork());

    // And the written content again (the Redo)
    revision = setDocument(state, document);
    QVERIFY(state.setPageFingerprint(revision, 0, QByteArrayLiteral("a2")));
    QVERIFY(!state.hasUnsavedWork());

    // A saved result does not depend on the document
    QVERIFY(saveWork(state));
    revision = setDocument(state, document);
    QVERIFY(!state.hasUnsavedWork());
    QVERIFY(state.setPageFingerprint(revision, 0, QByteArrayLiteral("z")));
    QVERIFY(!state.hasUnsavedWork());
}

void OCRRegionsTest::unsavedAfterRemoval()
{
    const PDFDocumentPointer document = createDocument(2);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    QVERIFY(setResult(state, 0, QByteArrayLiteral("a")));
    QVERIFY(setResult(state, 1, QByteArrayLiteral("b")));
    state.setAppliedRevision(createEnvironment(document), PDFOCRDocumentFacts(), { { 0, QByteArrayLiteral("a2") }, { 1, QByteArrayLiteral("b2") } });
    QVERIFY(!state.hasUnsavedWork());

    // The text layer of page 0 is removed: its text is in no file any more
    const quint64 revision = state.setRemovedRevision(createEnvironment(document), PDFOCRDocumentFacts(), { { 0, QByteArrayLiteral("a") } }).revision;
    QVERIFY(state.isPageWorkUnsaved(0));

    // Page 1 keeps its layer
    QVERIFY(state.setPageFingerprint(revision, 1, QByteArrayLiteral("b2")));
    QCOMPARE(getUnsavedPages(state), std::set<PDFInteger>({ 0 }));
}

void OCRRegionsTest::unsavedLoadedLayer()
{
    // The text layer read back from the document (frame convert-ocr-reopened) is no work to save
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(3));
    QVERIFY(setResult(state, 0, QByteArrayLiteral("a")));
    state.markResultsApplied();
    QVERIFY(!state.hasUnsavedWork());

    // A recognized page beside it is; a layer loaded then is marked by its page
    QVERIFY(setResult(state, 1, QByteArrayLiteral("b")));
    QVERIFY(setResult(state, 2, QByteArrayLiteral("c")));
    QVERIFY(state.markPageWritten(2));
    QCOMPARE(getUnsavedPages(state), std::set<PDFInteger>({ 1 }));

    // A correction of the loaded text is work
    int id = 0;
    QVERIFY(PDFOCRRegionEdits(&state).addRegion(2, createRegion(QRectF(10, 10, 50, 50)), &id).isDone());
    QCOMPARE(getUnsavedPages(state), std::set<PDFInteger>({ 1, 2 }));

    // Only a result that matches its page can be in the document
    PDFOCRDocumentState other(nullptr);
    const PDFDocumentPointer document = createDocument(2);
    setDocument(other, document);
    QVERIFY(!other.markPageWritten(0));
    QVERIFY(!other.markPageWritten(7));
    QVERIFY(setResult(other, 0, QByteArrayLiteral("a")));
    setDocument(other, document);
    QVERIFY(!other.markPageWritten(0));
    QVERIFY(other.hasUnsavedWork());
}

void OCRRegionsTest::unsavedParkedAndMoved()
{
    const PDFDocumentPointer longDocument = createDocument(3);
    const PDFDocumentPointer shortDocument = createDocument(1);

    // A saved result stays saved when its page leaves the document, and when it comes back
    {
        PDFOCRDocumentState state(nullptr);
        setDocument(state, longDocument);
        QVERIFY(setResult(state, 0, QByteArrayLiteral("a")));
        QVERIFY(setResult(state, 2, QByteArrayLiteral("c")));
        QVERIFY(saveWork(state));

        setDocument(state, shortDocument);
        QCOMPARE(state.getParkedResultCount(), 1);
        QVERIFY(!state.hasUnsavedWork());

        const quint64 revision = setDocument(state, longDocument);
        QVERIFY(state.setPageFingerprint(revision, 2, QByteArrayLiteral("c")));
        QCOMPARE(state.getParkedResultCount(), 0);
        QCOMPARE(state.getResultPages(), std::set<PDFInteger>({ 0, 2 }));
        QVERIFY(!state.hasUnsavedWork());
    }

    // A result that is in no file is unsaved work also while it is parked
    {
        PDFOCRDocumentState state(nullptr);
        setCopyableDocument(state, longDocument);
        QVERIFY(setResult(state, 2, QByteArrayLiteral("c")));
        setCopyableDocument(state, shortDocument);
        QVERIFY(!state.hasResults());
        QCOMPARE(state.getParkedResultCount(), 1);
        QVERIFY(state.hasUnsavedWork());
        QVERIFY(state.getLeaveBlock().hasUnsavedResults);

        // C-10: the save takes the parked results too - a real save through the job writes the parked result at an
        // index past the pages of the document with its own fingerprint, so a load of all pages brings it back parked
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString fileName = directory.filePath(QStringLiteral("parked.ocrproj"));
        QVERIFY(saveThroughTheJob(state, fileName));
        QVERIFY(!state.hasUnsavedWork());

        PDFOCRDocumentState loaded(nullptr);
        setDocument(loaded, shortDocument);
        PDFOCRProjectJob job(&loaded, nullptr);
        QSignalSpy openedSpy(&job, &PDFOCRProjectJob::opened);
        QVERIFY(job.open(fileName).isDone());
        QVERIFY(openedSpy.wait(30000 * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"))));
        QVERIFY2(job.getMatch().outcome.isDone(), qPrintable(job.getMatch().outcome.reason));
        // R12c-8: a result of a removed page is told apart from a page the document does not have
        QCOMPARE(job.getMatch().parkedPages, std::vector<PDFInteger>({ 1 }));
        QVERIFY(job.getMatch().missingPages.empty());
        QVERIFY(job.load(PDFOCRProjectLoadChoice::AllPagesForReview).isDone());
        QCOMPARE(loaded.getParkedResultCount(), 1);
        const PDFOCRPageResult* parked = loaded.getSession()->getPage(findParkedIndex(loaded));
        QVERIFY(parked);
        QCOMPARE(parked->pageFingerprint, QByteArrayLiteral("c"));
        QCOMPARE(parked->getText(), createResult(2, QByteArrayLiteral("c")).getText());
        QVERIFY(!loaded.hasUnsavedWork());
    }

    // An outdated saved result is parked by a new result of its page: the old one stays saved,
    // the new one is not
    {
        PDFOCRDocumentState state(nullptr);
        setCopyableDocument(state, longDocument);
        QVERIFY(setResult(state, 0, QByteArrayLiteral("a")));
        QVERIFY(saveWork(state));
        const quint64 revision = setCopyableDocument(state, longDocument);
        QVERIFY(state.setPageFingerprint(revision, 0, QByteArrayLiteral("z")));
        QVERIFY(!state.hasUnsavedWork());

        QVERIFY(setResult(state, 0, QByteArrayLiteral("z")));
        QCOMPARE(state.getParkedResultCount(), 1);
        QCOMPARE(getUnsavedPages(state), std::set<PDFInteger>({ 0 }));

        // C-10: a real save through the job holds both - the new result at its page, the parked one past the pages
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString fileName = directory.filePath(QStringLiteral("outdated.ocrproj"));
        QVERIFY(saveThroughTheJob(state, fileName));
        QVERIFY(!state.hasUnsavedWork());
        PDFOCRProject project;
        QString error;
        QVERIFY2(PDFOCRProjectSerializer::load(fileName, project, &error), qPrintable(error));
        QCOMPARE(project.pages.size(), size_t(2));
        QCOMPARE(project.pages.at(0).pageFingerprint, QByteArrayLiteral("z"));
        QCOMPARE(project.pages.at(3).pageFingerprint, QByteArrayLiteral("a"));
        QCOMPARE(project.pages.at(3).getText(), createResult(0, QByteArrayLiteral("a")).getText());
    }
}

void OCRRegionsTest::pageExceptionFollowsItsRecord()
{
    // R12a-5: the page exception of a recognized page is work of its record - it moves with the record to the page
    // of its content; an exception of a page without a record stays at its index; a new result of the page (its old
    // one parked) keeps the exception it was recognized with
    const PDFDocumentPointer document = createDocument(3);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    QVERIFY(setResult(state, 0, QByteArrayLiteral("a")));
    PDFOCRPageSettings german;
    german.languages = QStringList({ QStringLiteral("deu") });
    PDFOCRPageSettings rotated;
    rotated.rotation = 90;
    QVERIFY(PDFOCRRegionEdits(&state).setPageSettings(0, german).isDone());
    QVERIFY(PDFOCRRegionEdits(&state).setPageSettings(2, rotated).isDone());

    // A page inserted before page 1: the content of page 1 is page 2 now
    const quint64 revision = setDocument(state, document);
    QVERIFY(state.setPageFingerprint(revision, 0, QByteArrayLiteral("x")));
    QVERIFY(state.setPageFingerprint(revision, 1, QByteArrayLiteral("a")));
    QCOMPARE(state.getResultPages(), std::set<PDFInteger>({ 1 }));
    QCOMPARE(PDFOCRRegionEdits(&state).getPageSettings(1).languages, std::optional<QStringList>(QStringList({ QStringLiteral("deu") })));
    QVERIFY(!PDFOCRRegionEdits(&state).getPageSettings(0).languages.has_value());
    QCOMPARE(PDFOCRRegionEdits(&state).getPageSettings(2).rotation, std::optional<int>(90));

    // The content of page 1 has changed: a new result parks the old one, the page keeps its exception
    const quint64 next = setDocument(state, document);
    QVERIFY(state.setPageFingerprint(next, 1, QByteArrayLiteral("b")));
    QVERIFY(setResult(state, 1, QByteArrayLiteral("b")));
    QCOMPARE(state.getParkedResultCount(), 1);
    QCOMPARE(PDFOCRRegionEdits(&state).getPageSettings(1).languages, std::optional<QStringList>(QStringList({ QStringLiteral("deu") })));
}

void OCRRegionsTest::parkedExceptionComesBack()
{
    // J-1: a record keeps what it is when it moves - page 3 with a result and an own language is removed (a revision of
    // 2 pages parks the result) and comes back as page 2 (its content): the exception came with it; a page without a
    // record keeps its own exception at its index
    const PDFDocumentPointer threePages = createDocument(3);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, threePages);
    QVERIFY(setResult(state, 2, QByteArrayLiteral("a")));
    PDFOCRPageSettings german;
    german.languages = QStringList({ QStringLiteral("deu") });
    QVERIFY(PDFOCRRegionEdits(&state).setPageSettings(2, german).isDone());

    setDocument(state, createDocument(2));
    QCOMPARE(state.getParkedResultCount(), 1);

    const quint64 revision = setDocument(state, threePages);
    QVERIFY(state.setPageFingerprint(revision, 0, QByteArrayLiteral("x")));
    QVERIFY(state.setPageFingerprint(revision, 1, QByteArrayLiteral("a")));
    QCOMPARE(state.getParkedResultCount(), 0);
    QCOMPARE(state.getResultPages(), std::set<PDFInteger>({ 1 }));
    QCOMPARE(PDFOCRRegionEdits(&state).getPageSettings(1).languages, std::optional<QStringList>(QStringList({ QStringLiteral("deu") })));
    QVERIFY(!PDFOCRRegionEdits(&state).getPageSettings(2).languages.has_value());
}

void OCRRegionsTest::perspectiveBoundedByThePixels()
{
    // J-3: the preparer corrects the image to the longer of each two opposite edges of the corners (max edge x max
    // edge); corners the old rule accepts on a page of 1000 x 100 pt - a parallelogram with angles of 20.5 and 159.5
    // degrees, edges 732 and 100 / sin 20.5 = 285.5 - would make 732 x 285.5 = 208 986 pt2, more than twice the page
    // (200 000): refused with the reason. A keystone of a document filling a square page (1.005 times the page) and a
    // skewed quadrilateral (1053 x 1000, 1.05 times) are kept. Numbers only: nothing is rendered.
    const qreal shift = 100.0 / std::tan(20.5 * std::numbers::pi / 180.0);
    PDFOCRQuad thin;
    thin.points = { QPointF(0, 0), QPointF(732, 0), QPointF(732 + shift, 100), QPointF(shift, 100) };
    const QRectF thinPage(0, 0, 1000, 100);
    QVERIFY(PDFOCRPagePreparer::validatePerspective(thin, thinPage).isEmpty());
    PDFOCRPartOutcome outcome = PDFOCRRegionEdits::validatePerspectiveOfPage(thin, thinPage);
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, PDFOCRRegionEdits::getPerspectiveTooLargeText());

    // The same shape with a shorter long edge (680 x 285.5 = 194 140 pt2) is kept
    PDFOCRQuad shorter;
    shorter.points = { QPointF(0, 0), QPointF(680, 0), QPointF(680 + shift, 100), QPointF(shift, 100) };
    QVERIFY(PDFOCRRegionEdits::validatePerspectiveOfPage(shorter, thinPage).isDone());

    const QRectF squarePage(0, 0, 1000, 1000);
    PDFOCRQuad keystone;
    keystone.points = { QPointF(0, 0), QPointF(1000, 0), QPointF(900, 1000), QPointF(100, 1000) };
    QVERIFY(PDFOCRRegionEdits::validatePerspectiveOfPage(keystone, squarePage).isDone());
    PDFOCRQuad skewed;
    skewed.points = { QPointF(0, 0), QPointF(1000, 0), QPointF(1000, 1000), QPointF(0, 670) };
    QVERIFY(PDFOCRRegionEdits::validatePerspectiveOfPage(skewed, squarePage).isDone());
}

void OCRRegionsTest::appliedPagesAreSavedNoMore()
{
    // R12a-9: an apply rebinds the records to the fingerprints of the written pages - a saved project does not match
    // them any more: after the reviewed words only (not written whole) the work is unsaved, after a whole apply it is
    // written and safe
    const PDFDocumentPointer document = createDocument(2);
    for (const bool isWhole : { false, true })
    {
        PDFOCRDocumentState state(nullptr);
        setDocument(state, document);
        QVERIFY(setResult(state, 0, QByteArrayLiteral("a")));
        QVERIFY(setResult(state, 1, QByteArrayLiteral("b")));
        QVERIFY(saveWork(state));
        QVERIFY(!state.hasUnsavedWork());

        state.setAppliedRevision(createEnvironment(document), PDFOCRDocumentFacts(), { { 0, QByteArrayLiteral("a2") } }, isWhole);
        QCOMPARE(state.isPageWorkUnsaved(0), !isWhole);
        QVERIFY(!state.isPageWorkUnsaved(1));
    }

    // The removal of the text layer rebinds too: the saved file does not hold the record of the content of now
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    QVERIFY(setResult(state, 0, QByteArrayLiteral("a")));
    QVERIFY(saveWork(state));
    state.setRemovedRevision(createEnvironment(document), PDFOCRDocumentFacts(), { { 0, QByteArrayLiteral("a3") } });
    QVERIFY(state.isPageWorkUnsaved(0));
}

void OCRRegionsTest::emptyCropBoxRefusal()
{
    // R12a note: a page of the document whose crop box has no area gets its own reason, never "The page is not in
    // the document"
    std::vector<PageSpec> pages(2);
    pages[1].size = QSizeF(0, 100);
    const PDFDocumentPointer document = createDocument(pages);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    const PDFOCRRegionEdits edits(&state);
    QCOMPARE(edits.checkRegion(1, createRegion(QRectF(10, 10, 50, 50)), nullptr).reason, PDFOCRRegionEdits::getEmptyCropBoxText(1));
    QCOMPARE(edits.validatePerspective(1, PDFOCRQuad::fromRect(QRectF(0, 0, 10, 10))).reason, PDFOCRRegionEdits::getEmptyCropBoxText(1));
    QCOMPARE(edits.checkRegion(5, createRegion(QRectF(10, 10, 50, 50)), nullptr).reason, PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::NoPage, 5));
    QVERIFY(PDFOCRRegionEdits::getEmptyCropBoxText(1) != PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::NoPage, 1));
}

void OCRRegionsTest::recordChangesCounted()
{
    // R12a-2: every change of a record moves the count of the state (a question about the work asked at one count
    // is asked again when it has moved); a change that is no change of a record does not
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(2));
    const quint64 start = state.getRecordChangeCount();
    QVERIFY(setResult(state, 0, QByteArrayLiteral("a")));
    const quint64 afterResult = state.getRecordChangeCount();
    QVERIFY(afterResult > start);

    const int wordId = state.getSession()->getPage(0)->blocks.front().lines.front().words.front().id;
    QVERIFY(state.getSession()->setWordText(0, wordId, QStringLiteral("corrected")));
    const quint64 afterCorrection = state.getRecordChangeCount();
    QVERIFY(afterCorrection > afterResult);

    QVERIFY(PDFOCRRegionEdits(&state).addRegion(0, createRegion(QRectF(10, 10, 50, 50)), nullptr).isDone());
    QVERIFY(state.getRecordChangeCount() > afterCorrection);

    const quint64 beforeChecks = state.getRecordChangeCount();
    state.setCheckedPages({ 0, 1 });
    QCOMPARE(state.getRecordChangeCount(), beforeChecks);
}

void OCRRegionsTest::unsavedWrittenResultFollowsItsPage()
{
    // Two written pages; then a page is inserted in front of them (a change from outside). The
    // results move to the pages with their content, where their text still is
    const PDFDocumentPointer document = createDocument(2);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    QVERIFY(setResult(state, 0, QByteArrayLiteral("a")));
    QVERIFY(setResult(state, 1, QByteArrayLiteral("b")));
    state.setAppliedRevision(createEnvironment(document), PDFOCRDocumentFacts(), { { 0, QByteArrayLiteral("a2") }, { 1, QByteArrayLiteral("b2") } });
    QVERIFY(!state.hasUnsavedWork());

    const quint64 revision = setDocument(state, createDocument(3));
    QVERIFY(state.hasUnsavedWork());
    QVERIFY(state.setPageFingerprint(revision, 0, QByteArrayLiteral("new")));
    QVERIFY(state.setPageFingerprint(revision, 1, QByteArrayLiteral("a2")));
    QVERIFY(state.hasUnsavedWork());
    QVERIFY(state.setPageFingerprint(revision, 2, QByteArrayLiteral("b2")));

    QCOMPARE(state.getResultPages(), std::set<PDFInteger>({ 1, 2 }));
    QCOMPARE(state.getResultMatch(1), PDFOCRDocumentState::ResultMatch::Matching);
    QCOMPARE(state.getResultMatch(2), PDFOCRDocumentState::ResultMatch::Matching);
    QCOMPARE(state.getParkedResultCount(), 0);
    QVERIFY(!state.hasUnsavedWork());
}

void OCRRegionsTest::regionOfAResultIsWork()
{
    PDFOCRDocumentState state(nullptr);
    const PDFDocumentPointer document = createDocument(2);
    setDocument(state, document);
    QVERIFY(setResult(state, 0, QByteArrayLiteral("a")));
    state.setAppliedRevision(createEnvironment(document), PDFOCRDocumentFacts(), { { 0, QByteArrayLiteral("a2") } });
    QVERIFY(!state.hasUnsavedWork());
    QVERIFY(!state.hasUnappliedResults());
    PDFOCRRegionEdits edits(&state);

    // A region of a page without a result changes no work
    int id = 0;
    QVERIFY(edits.addRegion(1, createRegion(QRectF(10, 10, 50, 50)), &id).isDone());
    QVERIFY(!state.hasUnsavedWork());

    // A region of a recognized page changes its record: unsaved and unapplied again, as an edit of the review
    QVERIFY(edits.addRegion(0, createRegion(QRectF(10, 10, 50, 50)), &id).isDone());
    QVERIFY(state.hasUnsavedWork());
    QVERIFY(state.hasUnappliedResults());
}

void OCRRegionsTest::leaveBlockReadsTheRule()
{
    // The question on leave is the one rule, not the flag of the session
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    QVERIFY(setResult(state, 0, QByteArrayLiteral("a")));

    state.getSession()->setDirty(false);
    QVERIFY(state.getLeaveBlock().hasUnsavedResults);
    QVERIFY(state.getLeaveBlock().isAny());

    QVERIFY(saveWork(state));
    state.getSession()->setDirty(true);
    QVERIFY(!state.getLeaveBlock().hasUnsavedResults);
    QVERIFY(!state.getLeaveBlock().isAny());
}

// -------------------------------------------------------------------------
// The work of a project file
// -------------------------------------------------------------------------

void OCRRegionsTest::projectResultsLoaded()
{
    // The document has three pages, whose fingerprints the page pass has delivered
    PDFOCRDocumentState state(nullptr);
    const quint64 revision = setDocument(state, createDocument(3));
    QVERIFY(state.setPageFingerprint(revision, 0, QByteArrayLiteral("a")));
    QVERIFY(state.setPageFingerprint(revision, 1, QByteArrayLiteral("b")));
    QVERIFY(state.setPageFingerprint(revision, 2, QByteArrayLiteral("c")));

    // Work the project replaces
    QVERIFY(setResult(state, 2, QByteArrayLiteral("c")));
    int id = 0;
    QVERIFY(PDFOCRRegionEdits(&state).addRegion(2, createRegion(QRectF(10, 10, 50, 50)), &id).isDone());
    QVERIFY(state.getSession()->canUndo());
    QVERIFY(state.hasUnsavedWork());

    // The project: page 0 of the same content, page 1 of another one, page 2 with a region only,
    // pages 5 and 7 the document does not have (5 with a result), a record under a negative index
    PDFOCRProject project;
    project.configuration.languages = { QStringLiteral("deu") };
    project.pages[0] = createResult(0, QByteArrayLiteral("a"));
    project.pages[1] = createResult(1, QByteArrayLiteral("x"));
    PDFOCRPageResult regionsOnly;
    regionsOnly.pageIndex = 2;
    PDFOCRRegion region = createRegion(QRectF(5, 5, 20, 20), QStringLiteral("of the project"));
    region.id = regionsOnly.allocateId();
    regionsOnly.regions.push_back(region);
    project.pages[2] = regionsOnly;
    project.pages[5] = createResult(5, QByteArrayLiteral("five"));
    PDFOCRPageResult skipped;
    skipped.pageIndex = 7;
    skipped.state = PDFOCRPageState::Skipped;
    project.pages[7] = skipped;
    project.pages[-3] = createResult(-3, QByteArrayLiteral("minus"));
    project.pages[4] = createResult(4, QByteArrayLiteral("not asked for"));

    QSignalSpy pagesSpy(&state, &PDFOCRDocumentState::pagesChanged);
    const PDFOCRRevisionChange change = state.setProjectResults(project, { 0, 1, 2, 5, 7, -3, 9 });

    // The same revision; nothing waits, because the fingerprints are known
    QCOMPARE(change.revision, revision);
    QCOMPARE(state.getRevision(), revision);
    QVERIFY(change.pendingPages.empty());
    QVERIFY(pagesSpy.count() >= 1);

    // Page 0 matches; page 1 is outdated, for review and export only; page 2 has the region of
    // the project and no result; the old result of page 2 is gone
    QCOMPARE(state.getResultPages(), std::set<PDFInteger>({ 0, 1 }));
    QCOMPARE(state.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Matching);
    QCOMPARE(state.getResultMatch(1), PDFOCRDocumentState::ResultMatch::Changed);
    const PDFOCRSession* session = state.getSession();
    QCOMPARE(session->getPage(0)->state, PDFOCRPageState::Done);
    QCOMPARE(session->getPage(1)->state, PDFOCRPageState::Stale);
    QVERIFY(session->getPage(1)->reviewOnly);
    QVERIFY(!session->getPage(0)->reviewOnly);
    QVERIFY(session->getPage(2));
    QVERIFY(!session->getPage(2)->hasResult());
    QCOMPARE(session->getPage(2)->regions.size(), size_t(1));
    QCOMPARE(session->getPage(2)->regions[0].name, QStringLiteral("of the project"));

    // The result of page 5 is parked; the record without a result of page 7, the negative index
    // and the page nobody asked for are not in the session
    QCOMPARE(change.droppedPages, std::vector<PDFInteger>({ 5 }));
    QCOMPARE(state.getParkedResultCount(), 1);
    QVERIFY(!session->getPage(5));
    QVERIFY(!session->getPage(7));
    QVERIFY(!session->getPage(-3));
    QVERIFY(!session->getPage(4));

    // The configuration of the project, no history, the phase of a result
    QCOMPARE(session->getConfiguration().languages, QStringList({ QStringLiteral("deu") }));
    QVERIFY(!session->canUndo());
    QCOMPARE(state.getPhase(), PDFOCRPhase::Result);

    // The loaded work is saved (it is in its file) and not applied
    QVERIFY(!state.hasUnsavedWork());
    QVERIFY(!state.getLeaveBlock().hasUnsavedResults);
    QVERIFY(state.hasUnappliedResults());
    QVERIFY(state.refusesOutsideChanges());

    // A correction of a loaded page is newer than the file
    QVERIFY(PDFOCRRegionEdits(&state).addRegion(0, createRegion(QRectF(10, 10, 50, 50)), &id).isDone());
    QCOMPARE(getUnsavedPages(state), std::set<PDFInteger>({ 0 }));
}

void OCRRegionsTest::projectResultsWaitForFingerprints()
{
    // The page pass has not delivered the fingerprints yet: the results wait, then they are decided
    PDFOCRDocumentState state(nullptr);
    const quint64 revision = setDocument(state, createDocument(2));

    PDFOCRProject project;
    project.pages[0] = createResult(0, QByteArrayLiteral("a"));
    project.pages[1] = createResult(1, QByteArrayLiteral("x"));
    const PDFOCRRevisionChange change = state.setProjectResults(project, { 0, 1 });
    QCOMPARE(change.pendingPages, std::vector<PDFInteger>({ 0, 1 }));
    QCOMPARE(state.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Pending);
    QCOMPARE(state.getResultMatch(1), PDFOCRDocumentState::ResultMatch::Pending);
    QVERIFY(!state.hasUnsavedWork());

    QVERIFY(state.setPageFingerprint(revision, 0, QByteArrayLiteral("a")));
    QVERIFY(state.setPageFingerprint(revision, 1, QByteArrayLiteral("b")));
    QCOMPARE(state.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Matching);
    QCOMPARE(state.getResultMatch(1), PDFOCRDocumentState::ResultMatch::Changed);
    QVERIFY(!state.hasUnsavedWork());
}

void OCRRegionsTest::projectResultsRefused()
{
    PDFOCRProject project;
    project.configuration.languages = { QStringLiteral("deu") };
    project.pages[0] = createResult(0, QByteArrayLiteral("p"));

    // Without a document
    PDFOCRDocumentState empty(nullptr);
    QCOMPARE(empty.setProjectResults(project, { 0 }).revision, quint64(0));
    QVERIFY(!empty.getSession()->getPage(0));

    // While a recognition runs: the work and the settings stay as they are
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(2));
    QVERIFY(setResult(state, 1, QByteArrayLiteral("b")));
    QVERIFY(state.setActivity(PDFOCRActivity::Recognizing));
    QSignalSpy pagesSpy(&state, &PDFOCRDocumentState::pagesChanged);
    QCOMPARE(state.setProjectResults(project, { 0 }).revision, quint64(0));
    QCOMPARE(pagesSpy.count(), 0);
    QCOMPARE(state.getResultPages(), std::set<PDFInteger>({ 1 }));
    QVERIFY(!state.getSession()->getPage(0));
    QVERIFY(state.getSession()->getConfiguration().languages != QStringList({ QStringLiteral("deu") }));
    QVERIFY(state.hasUnsavedWork());

    QVERIFY(state.setActivity(PDFOCRActivity::None));
    QVERIFY(state.setActivity(PDFOCRActivity::Applying));
    QCOMPARE(state.setProjectResults(project, { 0 }).revision, quint64(0));
    QCOMPARE(state.getResultPages(), std::set<PDFInteger>({ 1 }));
}

void OCRRegionsTest::projectResultFindsItsPage()
{
    // The pages of the document were reordered since the project was saved: the result of the
    // file is the content of page 2 now
    PDFOCRDocumentState state(nullptr);
    const quint64 revision = setDocument(state, createDocument(3));
    QVERIFY(state.setPageFingerprint(revision, 0, QByteArrayLiteral("a")));
    QVERIFY(state.setPageFingerprint(revision, 1, QByteArrayLiteral("b")));
    QVERIFY(state.setPageFingerprint(revision, 2, QByteArrayLiteral("c")));

    PDFOCRProject project;
    project.pages[9] = createResult(9, QByteArrayLiteral("c"));
    const PDFOCRRevisionChange change = state.setProjectResults(project, { 9 });
    QCOMPARE(change.droppedPages, std::vector<PDFInteger>({ 9 }));
    QCOMPARE(state.getParkedResultCount(), 0);
    QCOMPARE(state.getResultPages(), std::set<PDFInteger>({ 2 }));
    QCOMPARE(state.getResultMatch(2), PDFOCRDocumentState::ResultMatch::Matching);
    QCOMPARE(state.getSession()->getPage(2)->pageIndex, PDFInteger(2));
    QVERIFY(!state.hasUnsavedWork());
}

// -------------------------------------------------------------------------
// The jobs
// -------------------------------------------------------------------------

void OCRRegionsTest::compressionConfirmation()
{
    const PDFDocumentPointer document = createDocument(4);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    for (PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        QVERIFY(setResult(state, pageIndex, QByteArray::number(qlonglong(pageIndex))));
    }
    state.setCheckedPages({ 0, 1, 2 });

    const PDFOCRApplyRequest request;
    const std::vector<PDFInteger> pages = PDFOCRApplyPlanner::getPagesToWrite(&state, request);
    QCOMPARE(pages, std::vector<PDFInteger>({ 0, 1, 2 }));

    PDFOCRCompressionSettings lossless;
    lossless.mode = PDFOCRCompressionMode::Lossless;
    PDFOCRCompressionSettings lossy;
    lossy.mode = PDFOCRCompressionMode::BitonalTextScans;
    QVERIFY(lossy.isLossy());
    QVERIFY(!lossless.isLossy());

    // What changes no pixel needs no confirmation and cannot be confirmed; a lossy mode needs one
    QVERIFY(PDFOCRApplyPlanner::isCompressionConfirmed(&state, PDFOCRCompressionSettings(), pages));
    QVERIFY(PDFOCRApplyPlanner::isCompressionConfirmed(&state, lossless, pages));
    QVERIFY(!PDFOCRApplyPlanner::isCompressionConfirmed(&state, lossy, pages));
    QVERIFY(!PDFOCRApplyPlanner::isCompressionConfirmed(nullptr, lossy, pages));
    int pageCount = -1;
    PDFOCRPartOutcome outcome = PDFOCRApplyPlanner::confirmCompression(&state, request, lossless, &pageCount);
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, PDFOCRApplyPlanner::getCompressionNotLossyText());
    QCOMPARE(pageCount, 0);

    // "Confirm for 3 Pages"
    QVERIFY(PDFOCRApplyPlanner::confirmCompression(&state, request, lossy, &pageCount).isDone());
    QCOMPARE(pageCount, 3);
    QVERIFY(PDFOCRApplyPlanner::isCompressionConfirmed(&state, lossy, pages));
    QCOMPARE(PDFOCRApplyPlanner::getConfirmedPageCount(&state, lossy, pages), 3);

    // Fewer pages are covered; a page that was not confirmed is not
    QVERIFY(PDFOCRApplyPlanner::isCompressionConfirmed(&state, lossy, { 0, 2 }));
    QVERIFY(!PDFOCRApplyPlanner::isCompressionConfirmed(&state, lossy, { 0, 1, 2, 3 }));
    QCOMPARE(PDFOCRApplyPlanner::getConfirmedPageCount(&state, lossy, { 0, 1, 2, 3 }), 0);

    // Any other value of the compression, an image excluded since: not what was confirmed
    PDFOCRCompressionSettings changed = lossy;
    changed.thresholdMethod = PDFOCRThresholdMethod::Manual;
    changed.manualThreshold = 100;
    QVERIFY(!PDFOCRApplyPlanner::isCompressionConfirmed(&state, changed, pages));
    changed = lossy;
    changed.excludedImages.push_back(PDFObjectReference(12, 0));
    QVERIFY(!PDFOCRApplyPlanner::isCompressionConfirmed(&state, changed, pages));
    changed = lossy;
    changed.mode = PDFOCRCompressionMode::Custom;
    QVERIFY(!PDFOCRApplyPlanner::isCompressionConfirmed(&state, changed, pages));

    // The compression a write takes: the one of the session when it is confirmed, else none
    PDFOCRConfiguration configuration = state.getSession()->getConfiguration();
    configuration.compression = lossy;
    state.getSession()->setConfiguration(configuration);
    QCOMPARE(PDFOCRApplyPlanner::getConfirmedWriteCompression(&state, pages), lossy);
    QCOMPARE(PDFOCRApplyPlanner::getConfirmedWriteCompression(&state, { 0, 1, 2, 3 }), PDFOCRCompressionSettings());
    configuration.compression = changed;
    state.getSession()->setConfiguration(configuration);
    QCOMPARE(PDFOCRApplyPlanner::getConfirmedWriteCompression(&state, pages), PDFOCRCompressionSettings());
    configuration.compression = lossless;
    state.getSession()->setConfiguration(configuration);
    QCOMPARE(PDFOCRApplyPlanner::getConfirmedWriteCompression(&state, pages), lossless);

    // A correction of a word or a region changes no image: the confirmation stays
    int id = 0;
    QVERIFY(PDFOCRRegionEdits(&state).addRegion(0, createRegion(QRectF(10, 10, 50, 50)), &id).isDone());
    QVERIFY(PDFOCRApplyPlanner::isCompressionConfirmed(&state, lossy, pages));

    // "Confirm again" forgets it; so does every new revision
    PDFOCRApplyPlanner::clearCompressionConfirmation(&state);
    QVERIFY(!PDFOCRApplyPlanner::isCompressionConfirmed(&state, lossy, pages));
    QVERIFY(PDFOCRApplyPlanner::confirmCompression(&state, request, lossy, nullptr).isDone());
    QVERIFY(PDFOCRApplyPlanner::isCompressionConfirmed(&state, lossy, pages));
    setDocument(state, document);
    QVERIFY(!PDFOCRApplyPlanner::isCompressionConfirmed(&state, lossy, pages));
    QCOMPARE(PDFOCRApplyPlanner::getConfirmedPageCount(&state, lossy, pages), 0);

    // Nothing to write, no document: nothing is confirmed
    PDFOCRDocumentState other(nullptr);
    QCOMPARE(PDFOCRApplyPlanner::confirmCompression(&other, request, lossy, &pageCount).status, PDFOCRPartStatus::Refused);
    setDocument(other, document);
    outcome = PDFOCRApplyPlanner::confirmCompression(&other, request, lossy, &pageCount);
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, PDFOCRApplyPlanner::getNothingToWriteText());
    QVERIFY(!PDFOCRApplyPlanner::isCompressionConfirmed(&other, lossy, { }));

    // The gate has its sentence (frame convert-ocr-compression)
    QVERIFY(PDFOCRApplyPlanner::getCompressionNotConfirmedText().contains(QStringLiteral("confirmed in the preview")));
}

void OCRRegionsTest::projectFileNames()
{
    // Owner 2026-12-19: the tool saves .ocrproj and opens both; the format inside is not changed
    QCOMPARE(QLatin1String(PDFOCRProject::TOOL_FILE_EXTENSION), QLatin1String("ocrproj"));
    QCOMPARE(QLatin1String(PDFOCRProject::FILE_EXTENSION), QLatin1String("pdf4qt-ocr"));
    QCOMPARE(QLatin1String(PDFOCRProject::FORMAT_IDENTIFIER), QLatin1String("pdf4qt-ocr-project"));
    QCOMPARE(PDFOCRProject::FORMAT_VERSION, 1);

    QCOMPARE(PDFOCRProjectJob::getFileNameWithExtension(QStringLiteral("D:/Scans/report")), QStringLiteral("D:/Scans/report.ocrproj"));
    QCOMPARE(PDFOCRProjectJob::getFileNameWithExtension(QStringLiteral("report.ocrproj")), QStringLiteral("report.ocrproj"));
    QCOMPARE(PDFOCRProjectJob::getFileNameWithExtension(QStringLiteral("REPORT.OCRPROJ")), QStringLiteral("REPORT.OCRPROJ"));
    QCOMPARE(PDFOCRProjectJob::getFileNameWithExtension(QStringLiteral("old.pdf4qt-ocr")), QStringLiteral("old.pdf4qt-ocr"));
    QCOMPARE(PDFOCRProjectJob::getFileNameWithExtension(QStringLiteral("report.pdf")), QStringLiteral("report.pdf.ocrproj"));
    QCOMPARE(PDFOCRProjectJob::getFileNameWithExtension(QStringLiteral("ocrproj")), QStringLiteral("ocrproj.ocrproj"));
    QCOMPARE(PDFOCRProjectJob::getFileNameWithExtension(QString()), QString());

    QVERIFY(PDFOCRProjectJob::hasProjectExtension(QStringLiteral("a.ocrproj")));
    QVERIFY(PDFOCRProjectJob::hasProjectExtension(QStringLiteral("a.Pdf4Qt-Ocr")));
    QVERIFY(!PDFOCRProjectJob::hasProjectExtension(QStringLiteral("a.ocrproj.pdf")));
    QVERIFY(!PDFOCRProjectJob::hasProjectExtension(QStringLiteral("a.json")));

    // A save offers the new extension only, an open both
    QVERIFY(PDFOCRProjectJob::getSaveFileFilter().contains(QStringLiteral("(*.ocrproj)")));
    QVERIFY(!PDFOCRProjectJob::getSaveFileFilter().contains(QStringLiteral("pdf4qt")));
    QVERIFY(PDFOCRProjectJob::getOpenFileFilter().contains(QStringLiteral("(*.ocrproj *.pdf4qt-ocr)")));
}

void OCRRegionsTest::exportDefaultFileName()
{
    // Frames convert-ocr-export-dialog and -dialog-structured: the name of the document with the
    // suffix of the format, never a folder
    using Format = PDFOCRExportOptions::Format;
    QCOMPARE(PDFOCRExportJob::getDefaultFileName(QStringLiteral("D:/Scans/Reports/Project_Report_2026.pdf"), Format::Text), QStringLiteral("Project_Report_2026.txt"));
    QCOMPARE(PDFOCRExportJob::getDefaultFileName(QStringLiteral("D:/Scans/Reports/Project_Report_2026.pdf"), Format::Hocr), QStringLiteral("Project_Report_2026.hocr"));
    QCOMPARE(PDFOCRExportJob::getDefaultFileName(QStringLiteral("report.v2.pdf"), Format::Alto),
             QStringLiteral("report.v2.") + PDFOCRStructuredExporter::getFileSuffix(PDFOCRStructuredExporter::Format::Alto));
    QCOMPARE(PDFOCRExportJob::getDefaultFileName(QStringLiteral("report.pdf"), Format::Tsv), QStringLiteral("report.tsv"));
    QCOMPARE(PDFOCRExportJob::getDefaultFileName(QString(), Format::Text), QStringLiteral("document.txt"));
    QCOMPARE(PDFOCRExportJob::getDefaultFileName(QStringLiteral("../../secret/report.pdf"), Format::Text), QStringLiteral("report.txt"));
}

void OCRRegionsTest::declarationsOfTheJobsAnswer()
{
    // What K11 declared for the packages of stage O4 is built by them (stage O4 wave): each job answers by its own rule
    // and changes nothing - the export refuses for the permission (the default PDFOCRDocumentFacts has no CopyContent),
    // the project has saved nothing yet, the preview takes a request of the page to write and refuses another page
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    QVERIFY(setResult(state, 0, QByteArrayLiteral("a")));

    PDFOCRExportJob exportJob(&state, nullptr);
    const PDFOCRExportFacts facts = exportJob.getFacts(PDFOCRExportRequest::Scope::CurrentPage, 0);
    // Built by package EXPORT: the facts of the default PDFOCRDocumentFacts (no CopyContent) are its gate (UnitTestsOCRExport)
    QCOMPARE(facts.outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(facts.scope, PDFOCRExportRequest::Scope::CurrentPage);
    QVERIFY(!facts.canExport());

    PDFOCRProjectJob projectJob(&state, nullptr);
    QCOMPARE(projectJob.getSaveReport().outcome.status, PDFOCRPartStatus::Refused);     // Built by package PROJECT: nothing saved yet
    QVERIFY(!PDFOCRProjectMatch().isMismatch());

    // Built by package OUTPUT (UnitTestsOCRCompression): page 1 has a result to write - the preview of its image is
    // a request of the work (number 1, off the thread, no answer yet); page 2 is no page of the document's write
    // (refused with its reason, no request); a confirmation of settings that are not lossy is refused - nothing is
    // stored
    PDFOCRCompressionPreview preview(&state, nullptr);
    PDFOCRCompressionSettings lossy;
    lossy.mode = PDFOCRCompressionMode::BitonalTextScans;
    quint64 request = 7;
    QCOMPARE(preview.requestImagePreview(PDFOCRApplyRequest(), lossy, 0, 0, &request).status, PDFOCRPartStatus::Done);
    QCOMPARE(request, quint64(1));
    QCOMPARE(preview.getImagePreview().request, quint64(0));
    quint64 otherRequest = 7;
    const PDFOCRPartOutcome otherPage = preview.requestImagePreview(PDFOCRApplyRequest(), lossy, 1, 0, &otherRequest);
    QCOMPARE(otherPage.status, PDFOCRPartStatus::Refused);
    QVERIFY(!otherPage.reason.isEmpty());
    QCOMPARE(otherRequest, quint64(0));
    PDFOCRCompressionSettings lossless;
    lossless.mode = PDFOCRCompressionMode::Lossless;
    int pageCount = 7;
    const PDFOCRPartOutcome confirmation = preview.confirm(PDFOCRApplyRequest(), lossless, &pageCount);
    QCOMPARE(confirmation.status, PDFOCRPartStatus::Refused);
    QCOMPARE(confirmation.reason, PDFOCRApplyPlanner::getCompressionNotLossyText());
    QCOMPARE(pageCount, 0);
    QVERIFY(!preview.isConfirmed(PDFOCRApplyRequest(), lossy));
    QVERIFY(!PDFOCRApplyPlanner::isCompressionConfirmed(&state, lossy, { 0 }));
    QCOMPARE(PDFOCRCompressionPreview::MaximumPreviewPixels, qint64(80000000));
}

QTEST_MAIN(OCRRegionsTest)

#include "tst_ocrregionstest.moc"
