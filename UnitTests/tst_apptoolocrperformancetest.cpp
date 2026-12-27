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

// Recognize Text, stage O7, package PERF: THE MEASUREMENT of the three OCR tools over large documents, in the real
// pages of the tools (the test engine, documents built here). The rows measure and assert no time: they run only with
// PDF4QT_OCR_MEASURE=<file> and append the lines "part;what;milliseconds;note" to the file; without the variable they
// are skipped. The bounds of the work - counts and orders - are asserted by the rows of the parts.
//
// A TURN is one call of QCoreApplication::processEvents: what the user waits for before the next key or paint. The
// longest one of an action is reported.

#include "apptoolowntabfixture.h"
#include "apptoolshellfixture.h"
#include "ocrbatchscriptedjob.h"
#include "testocrengine.h"

#include "pdfappdocument.h"
#include "pdfappdocumentdialogs.h"
#include "pdfappdocumenttab.h"
#include "pdfappmainwindow.h"
#include "pdfappocrbatchfiles.h"
#include "pdfappocrcanvas.h"
#include "pdfappocrfind.h"
#include "pdfappocrpagelist.h"
#include "pdfappocrpageselection.h"
#include "pdfappocrpanel.h"
#include "pdfappocrworkspace.h"
#include "pdfapppreparelist.h"
#include "pdfapppreparepage.h"
#include "pdfapppreparetable.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfapptoolgui_ocrbatch.h"
#include "pdfapptoolgui_preparescans.h"
#include "pdfapptooltab.h"
#include "pdffluentwidgets.h"

#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool_ocr.h"
#include "pdfdocumenttool_ocrbatch.h"
#include "pdfdocumenttool_preparescans.h"
#include "pdfdocumenttoolshell.h"
#include "pdfocrbatchjob.h"
#include "pdfocrbatchplanner.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrengine.h"
#include "pdfocrpagepass.h"
#include "pdfocrrepository.h"
#include "pdfocrreviewcursor.h"
#include "pdfocrrun.h"
#include "pdfocrsession.h"
#include "pdfocrsettings.h"
#include "pdfscanpreparationsession.h"

#include <QtTest>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QPainter>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QThread>
#include <QToolButton>

#include <algorithm>
#include <functional>
#include <memory>
#include <set>
#include <vector>

using pdf::PDFInteger;
using pdftest::AppDocumentSamples;
using pdftest::AppToolOwnTabFixture;
using pdftest::AppToolShellFixture;

/// The turns of the event loop of one action
struct OcrTurns
{
    double longest = 0.0;       ///< Milliseconds of the longest turn
    double second = 0.0;        ///< ... and of the second longest one
    double total = 0.0;         ///< Milliseconds from the start to the condition
    int above = 0;              ///< Turns above 50 ms
    bool isReached = false;
};

class AppToolOcrPerformanceTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();
    void cleanup();

    void largeDocument();
    void review();
    void findAndReplace();
    void batchOfManyFiles();
    void prepareManyPages();

private:
    static constexpr int PAGE_COUNT = 2000;
    static constexpr int PREPARE_PAGE_COUNT = 4500;
    static constexpr int LIMIT = 600000;            ///< Milliseconds: a row that does not end

    static bool isMeasured() { return !qEnvironmentVariableIsEmpty("PDF4QT_OCR_MEASURE"); }

    /// Appends the line to the file
    static void record(const QString& part, const QString& what, double milliseconds, const QString& note = QString());
    static void record(const QString& part, const QString& what, const OcrTurns& turns);

    /// Runs the event loop until the condition holds and measures its turns
    static OcrTurns runUntil(const std::function<bool()>& condition);

    /// The turns of the next \p milliseconds: the queued work and the timers after an action
    static OcrTurns runFor(int milliseconds);

    /// The action and the turn after it (the paint) in milliseconds
    static double timeAction(const std::function<void()>& action);

    static double median(std::vector<double> values);
    static double maximum(const std::vector<double>& values);

    /// Scans: each page one small image with a dark bar, a little skewed
    static QString writeScan(const QString& folder, const QString& name, int pageCount);

    /// The tool Recognize Text open on \p pageCount pages with the test engine
    pdf::PDFAppToolGUIOcr* openOcr(AppToolShellFixture& fixture, int pageCount, bool isOpenMeasured);

    /// A result of the page: lines of ten words, every \p reviewStep -th word below the threshold, one word "needle"
    static pdf::PDFOCRPageResult createResult(PDFInteger pageIndex, const QByteArray& fingerprint, int words, int reviewStep);

    /// Results of every page of the document put into the state of the tool
    static bool setResults(pdf::PDFAppOcrWorkspace* workspace, int words);

    std::shared_ptr<pdftest::TestOcrEngineFactory> m_engine;
    QTemporaryDir m_temporaryDirectory;
};

void AppToolOcrPerformanceTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    qputenv("PDF4QT_OCR_USER_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-user")).toUtf8());
    qputenv("PDF4QT_OCR_DATA_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-built-in")).toUtf8());
    m_engine = std::make_shared<pdftest::TestOcrEngineFactory>();
}

void AppToolOcrPerformanceTest::cleanupTestCase()
{
    qunsetenv("PDF4QT_OCR_USER_DIRECTORY");
    qunsetenv("PDF4QT_OCR_DATA_DIRECTORY");
}

void AppToolOcrPerformanceTest::init()
{
    if (!isMeasured())
    {
        QSKIP("The measurement runs only with PDF4QT_OCR_MEASURE=<file>");
    }

    m_engine->setRecognitionDelay(0);
    m_engine->setHandler([](const pdf::PDFOCRRecognitionInput& input, const pdf::PDFOperationControl*)
    {
        pdf::PDFOCRRecognitionOutput output;
        output.imageSize = input.image.size();
        pdf::PDFOCRRawBlock block;
        block.rect = QRectF(0, 0, 100, 20);
        pdf::PDFOCRRawLine line;
        line.rect = QRectF(0, 0, 100, 20);
        line.text = QStringLiteral("recognized line");
        block.lines.push_back(line);
        output.blocks.push_back(block);
        return output;
    });
    pdf::PDFOCREngineRegistry::getInstance()->registerFactory(m_engine);
    pdf::PDFAppToolGUIOcr::registerOcrTools(true);
}

void AppToolOcrPerformanceTest::cleanup()
{
    pdf::PDFOCREngineRegistry::getInstance()->unregisterFactory(QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER));
}

void AppToolOcrPerformanceTest::record(const QString& part, const QString& what, double milliseconds, const QString& note)
{
    const QString line = QStringLiteral("%1;%2;%3;%4").arg(part, what, QString::number(milliseconds, 'f', 1), note);
    qInfo("%s", qPrintable(line));
    QFile file(qEnvironmentVariable("PDF4QT_OCR_MEASURE"));
    if (file.open(QIODevice::Append | QIODevice::Text))
    {
        file.write(line.toUtf8() + '\n');
    }
}

void AppToolOcrPerformanceTest::record(const QString& part, const QString& what, const OcrTurns& turns)
{
    record(part, what + QStringLiteral(", longest turn"), turns.longest,
           QStringLiteral("second %1 ms, %2 turns above 50 ms, in all %3 ms%4").arg(turns.second, 0, 'f', 1).arg(turns.above).arg(turns.total, 0, 'f', 0)
           .arg(turns.isReached ? QString() : QStringLiteral(", NOT REACHED")));
}

OcrTurns AppToolOcrPerformanceTest::runUntil(const std::function<bool()>& condition)
{
    OcrTurns turns;
    QElapsedTimer total;
    total.start();
    while (total.elapsed() < LIMIT)
    {
        if (condition())
        {
            turns.isReached = true;
            break;
        }

        QElapsedTimer timer;
        timer.start();
        QCoreApplication::processEvents();
        const double duration = double(timer.nsecsElapsed()) / 1.0e6;
        if (duration > turns.longest)
        {
            turns.second = turns.longest;
            turns.longest = duration;
        }
        else
        {
            turns.second = qMax(turns.second, duration);
        }
        turns.above += duration > 50.0 ? 1 : 0;
        if (duration < 0.05)
        {
            QThread::usleep(200);
        }
    }
    turns.total = double(total.nsecsElapsed()) / 1.0e6;
    return turns;
}

OcrTurns AppToolOcrPerformanceTest::runFor(int milliseconds)
{
    QElapsedTimer timer;
    timer.start();
    return runUntil([&timer, milliseconds]() { return timer.elapsed() >= milliseconds; });
}

double AppToolOcrPerformanceTest::timeAction(const std::function<void()>& action)
{
    QElapsedTimer timer;
    timer.start();
    action();
    QCoreApplication::processEvents();
    return double(timer.nsecsElapsed()) / 1.0e6;
}

double AppToolOcrPerformanceTest::median(std::vector<double> values)
{
    std::sort(values.begin(), values.end());
    return values.empty() ? 0.0 : values[values.size() / 2];
}

double AppToolOcrPerformanceTest::maximum(const std::vector<double>& values)
{
    return values.empty() ? 0.0 : *std::max_element(values.cbegin(), values.cend());
}

QString AppToolOcrPerformanceTest::writeScan(const QString& folder, const QString& name, int pageCount)
{
    pdf::PDFDocumentBuilder builder;
    for (int i = 0; i < pageCount; ++i)
    {
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 400));
        pdf::PDFPageContentStreamBuilder content(&builder);
        QPainter* painter = content.begin(page);
        if (!painter)
        {
            return QString();
        }
        QImage image(150, 200, QImage::Format_RGB32);
        image.fill(QColor(240, 240, 240));
        for (int line = 0; line < 8; ++line)
        {
            for (int x = 20; x < 120; ++x)
            {
                const int y = 30 + line * 15 + x * (i % 5) / 100 + (i % 10);
                image.setPixel(x, y, qRgb(20, 20, 20));
                image.setPixel(x, y + 1, qRgb(20, 20, 20));
            }
        }
        painter->drawImage(QRectF(0, 0, 300, 400), image);
        content.end(painter);
    }

    pdf::PDFDocument document = builder.build();
    const QString filePath = QDir(folder).absoluteFilePath(name);
    return AppDocumentSamples::write(document, filePath) ? filePath : QString();
}

pdf::PDFAppToolGUIOcr* AppToolOcrPerformanceTest::openOcr(AppToolShellFixture& fixture, int pageCount, bool isOpenMeasured)
{
    pdf::PDFAppDocumentTab* tab = fixture.open(writeScan(fixture.folder(), QStringLiteral("Scan.pdf"), pageCount));
    if (!tab || !AppToolShellFixture::waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }, LIMIT))
    {
        return nullptr;
    }
    AppToolShellFixture::settle();

    QElapsedTimer timer;
    timer.start();
    pdf::PDFDocumentToolShell* shell = fixture.openTool(tab, QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID));
    const double openMilliseconds = double(timer.nsecsElapsed()) / 1.0e6;
    pdf::PDFAppToolGUIOcr* gui = shell ? qobject_cast<pdf::PDFAppToolGUIOcr*>(shell->getGUI()) : nullptr;
    if (!gui)
    {
        return nullptr;
    }

    if (isOpenMeasured)
    {
        // The first row: painted with its values of the page pass
        const pdf::PDFOCRDocumentState* state = gui->getWorkspace()->getState();
        const OcrTurns turns = runUntil([state]() { return state->getPageAnalysis(0) != nullptr; });
        record(QStringLiteral("Page list"), QStringLiteral("opening the tool to the first analyzed row (2 000 pages)"), openMilliseconds + turns.total,
               QStringLiteral("the call %1 ms, longest turn after it %2 ms").arg(openMilliseconds, 0, 'f', 1).arg(turns.longest, 0, 'f', 1));
    }

    pdf::PDFOCRConfiguration configuration = gui->getWorkspace()->getState()->getSession()->getConfiguration();
    configuration.engineId = QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER);
    configuration.languages = { QStringLiteral("eng") };
    configuration.detectBlankPages = false;
    configuration.dpi = pdf::PDFOCRConfiguration::MinimumDpi;
    gui->getWorkspace()->getState()->getSession()->setConfiguration(configuration);
    return gui;
}

pdf::PDFOCRPageResult AppToolOcrPerformanceTest::createResult(PDFInteger pageIndex, const QByteArray& fingerprint, int words, int reviewStep)
{
    pdf::PDFOCRPageResult result;
    result.pageIndex = pageIndex;
    result.state = pdf::PDFOCRPageState::Done;
    result.pageFingerprint = fingerprint;
    result.provenance.engineId = QStringLiteral("test");
    result.generation = 1;

    pdf::PDFOCRBlock block;
    block.id = result.allocateId();
    pdf::PDFOCRLine line;
    for (int i = 0; i < words; ++i)
    {
        if (line.words.empty())
        {
            line.id = result.allocateId();
        }
        pdf::PDFOCRWord word;
        word.id = result.allocateId();
        word.text = i == words / 2 ? QStringLiteral("needle") : QStringLiteral("word%1").arg(i % 97);
        word.originalText = word.text;
        word.quad = pdf::PDFOCRQuad::fromRect(QRectF(20.0 + (i % 10) * 25.0, 380.0 - (i / 10) * 11.0, 22.0, 8.0));
        word.confidence = pdf::PDFOCRConfidence::fromRaw(i % reviewStep == 0 ? 50.0 : 95.0, 0.0, 100.0, pdf::PDFOCRConfidenceLevel::Word);
        word.inDictionary = true;
        line.words.push_back(std::move(word));
        if (line.words.size() == 10 || i + 1 == words)
        {
            line.updateGeometryFromWords();
            block.lines.push_back(std::move(line));
            line = pdf::PDFOCRLine();
        }
    }
    block.updateGeometryFromLines();
    result.blocks.push_back(std::move(block));
    return result;
}

bool AppToolOcrPerformanceTest::setResults(pdf::PDFAppOcrWorkspace* workspace, int words)
{
    pdf::PDFOCRDocumentState* state = workspace->getState();
    const int pageCount = int(state->getPageFingerprints().size());
    for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        if (!state->setPageResult(state->getRevision(), createResult(pageIndex, state->getPageFingerprint(pageIndex), words, 25)))
        {
            return false;
        }
    }
    return pageCount > 0;
}

void AppToolOcrPerformanceTest::largeDocument()
{
    AppToolShellFixture fixture;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, PAGE_COUNT, true);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();

    // The list scrolled while the page pass runs
    pdf::PDFListView* view = gui->getPageListPart()->getView();
    QScrollBar* scrollBar = view->verticalScrollBar();
    QVERIFY(scrollBar->maximum() > 0);
    std::vector<double> times;
    for (int i = 0; i < 200; ++i)
    {
        const int value = int(qint64(scrollBar->maximum()) * ((i * 37) % 200) / 200);
        times.push_back(timeAction([scrollBar, value]() { scrollBar->setValue(value); }));
    }
    record(QStringLiteral("Page list"), QStringLiteral("scrolling during the page pass, 200 jumps, longest turn"), maximum(times), QStringLiteral("median %1 ms").arg(median(times), 0, 'f', 1));

    record(QStringLiteral("Page pass"), QStringLiteral("the pass of 2 000 pages"), runUntil([workspace, state]() { return state->getPageAnalyses().size() == size_t(PAGE_COUNT) && !workspace->getPagePass()->isRunning(); }));
    AppToolShellFixture::settle();

    times.clear();
    for (int i = 0; i < 200; ++i)
    {
        times.push_back(timeAction([scrollBar, i]() { scrollBar->setValue(scrollBar->value() + (i < 100 ? 60 : -60)); }));
    }
    record(QStringLiteral("Page list"), QStringLiteral("scrolling after the pass, 200 steps, longest turn"), maximum(times), QStringLiteral("median %1 ms").arg(median(times), 0, 'f', 1));

    // The check of all pages by one click, then of one page
    pdf::PDFAppOcrPageSelection* selection = gui->getPageListPart()->getSelection();
    using Choice = pdf::PDFAppOcrPageSelection::Choice;
    times.clear();
    for (const Choice choice : { Choice::None, Choice::Invert, Choice::Invert, Choice::Invert })
    {
        const double time = timeAction([selection, choice]() { selection->applyChoice(choice); });
        times.push_back(qMax(time, runFor(300).longest));
    }
    record(QStringLiteral("Forecast"), QStringLiteral("check of 2 000 pages by one click, longest of 4"), maximum(times), QStringLiteral("median %1 ms").arg(median(times), 0, 'f', 1));
    times.clear();
    pdf::PDFAppOcrPageListModel* model = gui->getPageListPart()->getModel();
    for (int i = 0; i < 20; ++i)
    {
        times.push_back(timeAction([model, i]() { model->setPagesChecked({ PDFInteger(100 + i / 2) }, i % 2 != 0); }));
    }
    record(QStringLiteral("Forecast"), QStringLiteral("check of one page, longest of 20"), maximum(times), QStringLiteral("median %1 ms").arg(median(times), 0, 'f', 1));

    // The canvas: another page until its image is shown
    pdf::PDFAppOcrCanvasPart* canvas = gui->getCanvasPart();
    times.clear();
    double longest = 0.0;
    for (int i = 0; i < 20; ++i)
    {
        const PDFInteger pageIndex = (i * 97 + 13) % PAGE_COUNT;
        const double time = timeAction([workspace, pageIndex]() { workspace->setCurrentPage(pageIndex); });
        const OcrTurns turns = runUntil([canvas]() { return !canvas->isBusy(); });
        times.push_back(time + turns.total);
        longest = qMax(longest, qMax(time, turns.longest));
    }
    record(QStringLiteral("Canvas"), QStringLiteral("change of a page until its image, longest of 20"), maximum(times), QStringLiteral("median %1 ms, longest turn %2 ms").arg(median(times), 0, 'f', 1).arg(longest, 0, 'f', 1));

    // The run by the test engine
    selection->applyChoice(Choice::None);
    selection->applyChoice(Choice::Invert);
    AppToolShellFixture::settle();
    QCOMPARE(state->getCheckedPages().size(), size_t(PAGE_COUNT));
    const double startTime = timeAction([workspace]() { workspace->startRecognition(); });
    record(QStringLiteral("Run"), QStringLiteral("the start of the run of 2 000 pages"), startTime);
    record(QStringLiteral("Run"), QStringLiteral("the run of 2 000 pages"), runUntil([workspace, state]() { return state->getResultPages().size() == size_t(PAGE_COUNT) && !workspace->getRun()->isRunning(); }));
    qint64 bytes = 0;
    for (const PDFInteger pageIndex : state->getResultPages())
    {
        bytes += pdf::PDFOCRSession::getEstimatedSize(*state->getSession()->getPage(pageIndex));
    }
    record(QStringLiteral("Run"), QStringLiteral("memory of the results per page, bytes (estimate)"), double(bytes) / PAGE_COUNT, QStringLiteral("not milliseconds"));
}

void AppToolOcrPerformanceTest::review()
{
    AppToolShellFixture fixture;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, PAGE_COUNT, false);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QVERIFY(runUntil([workspace, state]() { return state->getPageAnalyses().size() == size_t(PAGE_COUNT) && !workspace->getPagePass()->isRunning(); }).isReached);

    // 250 words on a page, ten of them to review
    QVERIFY(setResults(workspace, 250));
    AppToolShellFixture::settle();
    record(QStringLiteral("Review"), QStringLiteral("the tab Review opened"), timeAction([gui]() { gui->getPanelPart()->setCurrentTab(pdf::PDFAppOcrPanelPart::TabReview); }));
    AppToolShellFixture::settle();

    pdf::PDFOCRReviewCursor* cursor = workspace->getReviewCursor();
    for (const pdf::PDFOCRReviewCommand command : { pdf::PDFOCRReviewCommand::Skip, pdf::PDFOCRReviewCommand::Previous, pdf::PDFOCRReviewCommand::ConfirmAndNext })
    {
        workspace->setCurrentPage(command == pdf::PDFOCRReviewCommand::Skip ? 0 : PAGE_COUNT / 2);
        cursor->setCurrentWord(workspace->getCurrentPage(), state->getSession()->getPage(workspace->getCurrentPage())->getWords().front()->id);
        AppToolShellFixture::settle();
        std::vector<double> times;
        for (int i = 0; i < 100; ++i)
        {
            const double time = timeAction([cursor, command]() { cursor->execute(command, QString()); });
            times.push_back(qMax(time, runFor(20).longest));
        }
        const QString name = command == pdf::PDFOCRReviewCommand::Skip ? QStringLiteral("Next") : (command == pdf::PDFOCRReviewCommand::Previous ? QStringLiteral("Previous") : QStringLiteral("Confirm and Next"));
        record(QStringLiteral("Review"), name + QStringLiteral(" over 2 000 pages of 250 words, longest of 100"), maximum(times), QStringLiteral("median %1 ms").arg(median(times), 0, 'f', 1));
    }
}

void AppToolOcrPerformanceTest::findAndReplace()
{
    AppToolShellFixture fixture;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, PAGE_COUNT, false);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    pdf::PDFOCRSession* session = state->getSession();
    QVERIFY(runUntil([workspace, state]() { return state->getPageAnalyses().size() == size_t(PAGE_COUNT) && !workspace->getPagePass()->isRunning(); }).isReached);
    QVERIFY(setResults(workspace, 300));
    gui->getPanelPart()->setCurrentTab(pdf::PDFAppOcrPanelPart::TabFind);
    AppToolShellFixture::settle();
    pdf::PDFAppOcrFindPart* part = pdf::PDFAppOcrFindContribution::getPart(gui->getPanelPart()->getTabPage(pdf::PDFAppOcrPanelPart::TabFind));
    QVERIFY(part);

    // The options of the user: the scope of all results
    pdf::PDFAppOcrFindSessionData& data = state->getSessionData<pdf::PDFAppOcrFindSessionData>();
    data.scope = pdf::PDFAppOcrFindScope::AllResults;

    // Before stage O7: PDFOCRSession::replaceAll in one turn, with the receivers of the page
    std::vector<PDFInteger> pages(state->getResultPages().cbegin(), state->getResultPages().cend());
    record(QStringLiteral("Replace All"), QStringLiteral("before: replaceAll in one turn"), timeAction([session, &pages]()
    {
        session->replaceAll(pages, QStringLiteral("needle"), QStringLiteral("thread"), pdf::PDFOCRSession::FindOptions());
    }), QStringLiteral("2 000 pages of 300 words, one hit on each"));
    record(QStringLiteral("Replace All"), QStringLiteral("undo of the step in one turn"), timeAction([session]() { session->undo(); }));
    AppToolShellFixture::settle();

    for (const bool isPhrase : { false, true })
    {
        const QString kind = isPhrase ? QStringLiteral(" (a phrase)") : QStringLiteral(" (a word)");
        part->getFindField()->clear();
        QTest::keyClicks(part->getFindField(), isPhrase ? QStringLiteral("needle word54") : QStringLiteral("needle"));
        part->getReplaceField()->clear();
        QTest::keyClicks(part->getReplaceField(), isPhrase ? QStringLiteral("a fine thread") : QStringLiteral("thread"));
        AppToolShellFixture::settle();

        const double click = timeAction([part]() { part->findNext(); });
        const pdf::PDFAppOcrFindCounter* counter = part->getCounter();
        const OcrTurns first = runUntil([counter]() { return counter->getCountedPageCount() > 0; });
        record(QStringLiteral("Find"), QStringLiteral("the first number") + kind, click + first.total);
        OcrTurns rest = runUntil([part]() { return !part->isSearching(); });
        rest.longest = qMax(rest.longest, qMax(click, first.longest));
        record(QStringLiteral("Find"), QStringLiteral("the search of 600 000 words") + kind, rest);

        const double open = timeAction([part]() { part->replaceAll(); });
        QVERIFY(runUntil([part]() { return !part->isSearching(); }).isReached);
        QVERIFY(part->getReplaceDialog());
        record(QStringLiteral("Replace All"), QStringLiteral("the click until the dialog") + kind, open);
        AppToolShellFixture::settle();

        for (const bool isStopped : { true, false })
        {
            if (!part->getReplaceDialog())
            {
                part->replaceAll();
                QVERIFY(runUntil([part]() { return part->getReplaceDialog() != nullptr; }).isReached);
                AppToolShellFixture::settle();
            }
            QPushButton* button = part->getReplaceDialog()->getChoiceButton(pdf::PDFAppDocumentChoice::Save);
            const double answer = timeAction([button]() { button->click(); });

            // The turns of the windows end where the take-over begins
            const pdf::PDFOCRReplaceJob* job = part->getReplaceJob();
            const OcrTurns windows = runUntil([part, job]() { return !part->isReplacing() || job->getDone() >= PAGE_COUNT * 9 / 10; });
            record(QStringLiteral("Replace All"), QStringLiteral("the turn of the answer") + kind, answer);
            record(QStringLiteral("Replace All"), QStringLiteral("the windows") + kind, windows);
            if (isStopped)
            {
                record(QStringLiteral("Replace All"), QStringLiteral("Stop at 90 %") + kind, timeAction([part]() { part->getStopButton()->click(); }));
            }
            const OcrTurns end = runUntil([part]() { return !part->isReplacing(); });
            record(QStringLiteral("Replace All"), (isStopped ? QStringLiteral("the end of the stopped run") : QStringLiteral("the take-over with the receivers")) + kind, end);
            const OcrTurns after = runFor(500);
            record(QStringLiteral("Replace All"), QStringLiteral("after the end") + kind, after);
        }
        QCOMPARE(session->getUndoPages().size(), size_t(PAGE_COUNT));
        session->undo();
        AppToolShellFixture::settle();
    }
}

void AppToolOcrPerformanceTest::batchOfManyFiles()
{
    AppToolOwnTabFixture fixture;
    pdf::PDFOcrRepository repository(fixture.context->getDatabase());
    pdf::PDFOCRSettings settings(&repository);
    pdf::PDFOCRConfiguration configuration;
    configuration.engineId = QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER);
    configuration.languages = { QStringLiteral("eng") };
    configuration.workerCount = 1;
    QVERIFY(settings.saveConfiguration(configuration));

    // 10 000 copies of one small file
    const QString folder = m_temporaryDirectory.filePath(QStringLiteral("batch"));
    QVERIFY(QDir().mkpath(folder));
    const QString original = folder + QStringLiteral("/f_00000.pdf");
    QVERIFY(pdftest::OcrBatchTestFiles::write(*pdftest::OcrBatchTestFiles::createDocument(1), original));
    QStringList names{ original };
    for (int i = 1; i < pdf::PDFOCRBatchJob::MAXIMUM_FILES; ++i)
    {
        names << folder + QStringLiteral("/f_%1.pdf").arg(i, 5, 10, QLatin1Char('0'));
        QVERIFY(QFile::copy(original, names.back()));
    }

    QPointer<pdf::PDFAppToolTab> tab = fixture.createToolTab(QString::fromLatin1(pdf::PDFDocumentToolOcrBatch::TOOL_ID));
    QVERIFY(tab);
    pdf::PDFAppToolGUIOcrBatch* gui = qobject_cast<pdf::PDFAppToolGUIOcrBatch*>(AppToolOwnTabFixture::getShell(tab.data())->getGUI());
    QVERIFY(gui);
    AppToolShellFixture::settle();

    // The look-up of the keys alone: one name after the other (as before stage O7) and by several threads
    for (int i = 0; i < 3; ++i)
    {
        QHash<QString, QString> folderKeys;
        record(QStringLiteral("Batch"), QStringLiteral("the keys of 10 000 names, one after the other"), timeAction([&]()
        {
            for (const QString& name : names)
            {
                pdf::PDFOCRBatchPlanner::getPathKey(name, &folderKeys);
            }
        }));
        folderKeys.clear();
        record(QStringLiteral("Batch"), QStringLiteral("the keys of 10 000 names, in parallel"), timeAction([&]() { pdf::PDFOCRBatchPlanner::getPathKeys(names, &folderKeys); }));
    }

    record(QStringLiteral("Batch"), QStringLiteral("addFiles of 10 000 names, the call and its turn"), timeAction([gui, &names]() { gui->addFiles(names); }));
    const pdf::PDFOCRBatchJob* job = gui->getJob();
    QCOMPARE(job->getFileCount(), pdf::PDFOCRBatchJob::MAXIMUM_FILES);

    // The table scrolled while the page counts are read
    pdf::PDFTreeView* table = gui->getFilesView()->getTable();
    QScrollBar* scrollBar = table->verticalScrollBar();
    std::vector<double> times;
    for (int i = 0; i < 200; ++i)
    {
        const int value = int(qint64(scrollBar->maximum()) * ((i * 37) % 200) / 200);
        times.push_back(timeAction([scrollBar, value]() { scrollBar->setValue(value); }));
    }
    record(QStringLiteral("Batch"), QStringLiteral("scrolling the table, 200 jumps, longest turn"), maximum(times), QStringLiteral("median %1 ms, maximum of the bar %2").arg(median(times), 0, 'f', 1).arg(scrollBar->maximum()));
    record(QStringLiteral("Batch"), QStringLiteral("the page counts of 10 000 files"), runUntil([job]() { return job->getKnownPageCount() == pdf::PDFOCRBatchJob::MAXIMUM_FILES; }));
    record(QStringLiteral("Batch"), QStringLiteral("the plan after them"), runUntil([gui]() { return gui->isConfirmEnabled(); }));
}

void AppToolOcrPerformanceTest::prepareManyPages()
{
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(writeScan(fixture.folder(), QStringLiteral("Scan.pdf"), PREPARE_PAGE_COUNT));
    QVERIFY(tab);
    QVERIFY(AppToolShellFixture::waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }, LIMIT));
    AppToolShellFixture::settle();
    pdf::PDFDocumentToolShell* shell = nullptr;
    record(QStringLiteral("Prepare"), QStringLiteral("opening the tool on 4 500 pages"), timeAction([&]() { shell = fixture.openTool(tab, QString::fromLatin1(pdf::PDFDocumentToolPrepareScans::TOOL_ID)); }));
    pdf::PDFAppToolGUIPrepareScans* gui = shell ? qobject_cast<pdf::PDFAppToolGUIPrepareScans*>(shell->getGUI()) : nullptr;
    QVERIFY(gui);
    AppToolShellFixture::settle();
    pdf::PDFScanPreparationSession* session = gui->getSession();

    std::set<PDFInteger> pages;
    for (PDFInteger pageIndex = 0; pageIndex < PREPARE_PAGE_COUNT; ++pageIndex)
    {
        pages.insert(pages.cend(), pageIndex);
    }
    record(QStringLiteral("Prepare"), QStringLiteral("check of 4 500 pages"), timeAction([session, &pages]() { session->setCheckedPages(pages); }));

    pdf::PDFOCRPartOutcome outcome;
    record(QStringLiteral("Prepare"), QStringLiteral("the start of the detection"), timeAction([gui, &outcome]() { outcome = gui->startDetection(); }));
    QVERIFY2(outcome.isDone(), qPrintable(outcome.reason));
    record(QStringLiteral("Prepare"), QStringLiteral("the detection of 4 500 pages in calls"), runUntil([gui]() { return !gui->isOwnRunActive(); }));
    AppToolShellFixture::settle();

    // The table: shown by its button, sorted by every column, a value written
    pdf::PDFAppPreparePageToolbar* toolbar = qobject_cast<pdf::PDFAppPreparePageToolbar*>(gui->getToolbarZone());
    QVERIFY(toolbar);
    record(QStringLiteral("Prepare"), QStringLiteral("the table shown"), timeAction([toolbar]() { toolbar->getButton(pdf::PDFAppPreparePageToolbar::Button::TableView)->click(); }));
    AppToolShellFixture::settle();
    pdf::PDFAppPrepareTableModel* model = gui->getTableView()->getModel();
    pdf::PDFAppPrepareTableTree* tree = gui->getTableView()->getTree();
    for (int column = 0; column < model->columnCount(); ++column)
    {
        const double time = timeAction([tree, column]() { tree->sortByColumn(column, Qt::DescendingOrder); });
        record(QStringLiteral("Prepare"), QStringLiteral("sort of 4 500 pages by column %1").arg(column), time);
    }
    pdf::PDFAppPreparePageListModel* listModel = nullptr;
    for (pdf::PDFAppOcrPageListView* listView : gui->getPagesZone()->findChildren<pdf::PDFAppOcrPageListView*>())
    {
        listModel = qobject_cast<pdf::PDFAppPreparePageListModel*>(listView->model());
    }
    QVERIFY(listModel);
    std::vector<double> times;
    for (const pdf::PDFAppPreparePageListModel::Filter filter : { pdf::PDFAppPreparePageListModel::Filter::Changed, pdf::PDFAppPreparePageListModel::Filter::Skew,
                                                                  pdf::PDFAppPreparePageListModel::Filter::Warnings, pdf::PDFAppPreparePageListModel::Filter::All })
    {
        times.push_back(timeAction([listModel, filter]() { listModel->setFilter(filter, 0.1); }));
    }
    record(QStringLiteral("Prepare"), QStringLiteral("a filter of the list, longest of 4"), maximum(times), QStringLiteral("median %1 ms").arg(median(times), 0, 'f', 1));
    times.clear();
    for (int i = 0; i < 20; ++i)
    {
        pdf::PDFScanPreparationPageSettings pageSettings = session->getPageSettings(i);
        pageSettings.isDeskewOn = true;
        pageSettings.deskewAngle = 0.5 + 0.05 * i;
        times.push_back(timeAction([session, i, &pageSettings]() { session->setPageSettings(i, pageSettings); }));
    }
    record(QStringLiteral("Prepare"), QStringLiteral("a value written, longest of 20"), maximum(times), QStringLiteral("median %1 ms").arg(median(times), 0, 'f', 1));
    record(QStringLiteral("Prepare"), QStringLiteral("Copy to checked, 4 500 pages"), timeAction([session]()
    {
        int changed = 0;
        int refused = 0;
        session->copyToCheckedPages(0, pdf::PDFScanPreparationCopy::All, &changed, &refused);
    }));
}

QTEST_MAIN(AppToolOcrPerformanceTest)
#include "tst_apptoolocrperformancetest.moc"
