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

// Recognize Text (convert.ocr), stage O2, package LIST: the page list of the tool - the rows (frames 0 convert-ocr,
// 10 -page-tooltip, 50 - 58, 56 -page-no-text, 57 -done-errors, 117 -skewed), the page selection with Check Pages and the
// filter chips (frames 7 -menus-select, 8 -pages-manual, 9 -pages-filter, 58 -done-errors-selected), the row menu (frame 11
// -pages-context, the entries of O2), the keyboard, the bound of a list of 2 000 pages, right-to-left and the deletion
// order. The expected texts are the texts of the frames (GUI_overhaul/ocr_tool/navrh.md); a text without a frame is the
// text of the package report. The workspace of a row is a workspace without an application context over a document
// built in memory; the facts of the pages are put into the state directly. A row that needs the page pass or the planner
// of the package RUN is marked "needs RUN".

#include "pdfappocrcontributions.h"
#include "pdfappocrengine.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrpagedelegate.h"
#include "pdfappocrpagelist.h"
#include "pdfappocrpagemenu.h"
#include "pdfappocrpageselection.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfapplocale.h"
#include "pdfapptoolpanelpopup.h"

#include "pdfcatalog.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrengine.h"
#include "pdfocrpagepass.h"

#include "pdfcomponentpanels.h"
#include "pdfcomponentrows.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QContextMenuEvent>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTextDocumentFragment>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtTest>

#include <memory>
#include <set>
#include <vector>

using pdf::PDFAppOcrFeature;
using pdf::PDFAppOcrFeatures;
using pdf::PDFInteger;
using Mode = pdf::PDFAppOcrPageSelectionData::Mode;
using ListFilter = pdf::PDFAppOcrPageSelectionData::ListFilter;

/// A workspace without an application context over a document built in memory, and the page list part in a window
class OcrPagesFixture
{
public:
    explicit OcrPagesFixture(const std::vector<QSizeF>& pageSizes, QSize windowSize = QSize(320, 760), Qt::LayoutDirection direction = Qt::LeftToRight)
    {
        workspace = new pdf::PDFAppOcrWorkspace(nullptr, nullptr);
        setPages(pageSizes);
        workspace->setCurrentPage(0);

        window = std::make_unique<QWidget>();
        window->setLayoutDirection(direction);
        QVBoxLayout* layout = new QVBoxLayout(window.get());
        layout->setContentsMargins(0, 0, 0, 0);
        part = new pdf::PDFAppOcrPageListPart(workspace, window.get());
        layout->addWidget(part);
        window->resize(windowSize);
        window->show();
        isExposed = QTest::qWaitForWindowExposed(window.get());
        settle();
    }

    ~OcrPagesFixture()
    {
        pdf::PDFDeferredDeletion::SynchronousDeletionScope scope;
        window.reset();
        delete workspace.data();
        settle();
    }

    static std::vector<QSizeF> portraitPages(int count)
    {
        return std::vector<QSizeF>(size_t(count), QSizeF(612, 792));
    }

    static pdf::PDFDocumentPointer createDocument(const std::vector<QSizeF>& pageSizes)
    {
        pdf::PDFDocumentBuilder builder;
        for (const QSizeF& size : pageSizes)
        {
            builder.appendPage(QRectF(QPointF(0, 0), size));
        }
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
    }

    /// A new version of the document (a new revision of the state)
    bool setPages(const std::vector<QSizeF>& pageSizes)
    {
        document = createDocument(pageSizes);
        return workspace->setDocument(document, ++version, QString(), pdf::PDFDocumentToolRenderContext());
    }

    /// The events of now, the deferred deletions too, without a wait for a timer
    static void settle()
    {
        for (int i = 0; i < 5; ++i)
        {
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QCoreApplication::processEvents();
        }
    }

    pdf::PDFOCRDocumentState* state() const { return workspace->getState(); }
    pdf::PDFAppOcrPageListModel* model() const { return part->getModel(); }
    pdf::PDFListView* view() const { return part->getView(); }
    pdf::PDFAppOcrPageSelection* selection() const { return part->getSelection(); }
    pdf::PDFAppOcrPageSelectionData* data() const { return pdf::PDFAppOcrPageSelection::getData(workspace); }

    /// The center of the check box of the row of a page (the viewport of the view)
    QPoint checkBoxPoint(PDFInteger pageIndex) const
    {
        const QRect rowRect = view()->visualRect(model()->getIndex(pageIndex));
        return pdf::PDFAppOcrPageDelegate::getCheckBoxRect(rowRect, view()->layoutDirection()).center().toPoint();
    }

    /// A result of a page in the state of the held revision
    bool setResult(PDFInteger pageIndex, pdf::PDFOCRPageState pageState, const QByteArray& fingerprint = QByteArrayLiteral("fingerprint"))
    {
        pdf::PDFOCRPageResult result;
        result.pageIndex = pageIndex;
        result.state = pageState;
        result.pageFingerprint = fingerprint;
        if (pageState == pdf::PDFOCRPageState::Error)
        {
            result.error = pdf::PDFOCRError::create(pdf::PDFOCRErrorCode::Unknown, QStringLiteral("Out of memory – lower the DPI or the workers"), QStringLiteral("recognition"));
        }
        return state()->setPageResult(state()->getRevision(), result);
    }

    std::unique_ptr<QWidget> window;
    QPointer<pdf::PDFAppOcrWorkspace> workspace;
    QPointer<pdf::PDFAppOcrPageListPart> part;
    pdf::PDFDocumentPointer document;
    quint64 version = 0;
    bool isExposed = false;
};

class AppToolOcrPagesTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();
    void cleanup();

    // The rows
    void rowTexts_data();
    void rowTexts();
    void rowToolTip();
    void rowsFromTheState();
    void rowOfAnOutdatedResult();
    void rowsOfAnAnalysis();
    void rowGeometryRightToLeft();
    void rowPaintedRightToLeft();
    void accessibleTexts();
    void listOf2000Pages();
    void rowFollowsTheCurrentPage();

    // The selection
    void selectionRules_data();
    void selectionRules();
    void formatRange();
    void checkByHandSwitchesToRange();
    void rangeAndFilters();
    void rangeCommittedBeforeTheRun();
    void modesCurrentAndSelected();
    void selectionFromTheEventLoop();
    void newRevisionKeepsTheChecks();
    void checkPagesMenu();
    void checkPagesHelperSelections();
    void checkPagesWhileApplying();
    void chipsAndFooter();
    void chipsOfTheForecast();

    // The keyboard and the menu of a row
    void keyboardSpaceAndArrows();
    void rowMenuEntries();
    void rowMenuQueuesItsWork();
    void rowMenuOfSelectedRows();
    void rowMenuRecognize();
    void moreButtonAndMenuKey();

    // The end
    void deletionOrder_data();
    void deletionOrder();
    void withoutWorkspace();

private:
    static int timeout(int milliseconds = 15000);

    std::shared_ptr<pdf::PDFOCRTestEngineFactory> m_testEngine;
    QLocale m_previousLocale;
};

int AppToolOcrPagesTest::timeout(int milliseconds)
{
    return milliseconds * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
}

void AppToolOcrPagesTest::initTestCase()
{
    // The numbers of the frames are written in American English ("2,480 × 3,508", "1.8°")
    m_previousLocale = QLocale();
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    pdf::PDFAppLocale::setUiLocale(QLocale(QLocale::English, QLocale::UnitedStates));
    m_testEngine = std::make_shared<pdf::PDFOCRTestEngineFactory>();
}

void AppToolOcrPagesTest::cleanupTestCase()
{
    pdf::PDFAppLocale::setUiLocale(pdf::PDFAppLocale::getDefaultUiLocale());
    QLocale::setDefault(m_previousLocale);
}

void AppToolOcrPagesTest::init()
{
    // The tools are registered before the registry is cleared: the context of a row adds no parts, a row has only its own
    pdf::PDFAppToolGUIOcr::registerOcrTools(true);
    pdf::PDFOCREngineRegistry::getInstance()->registerFactory(m_testEngine);
    PDFAppOcrFeatures::reset();
    pdf::PDFAppOcrContributions::clear();
    pdf::PDFAppOcrPageListPart::registerPart();
}

void AppToolOcrPagesTest::cleanup()
{
    pdf::PDFOCREngineRegistry::getInstance()->unregisterFactory(QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER));
    PDFAppOcrFeatures::reset();
    pdf::PDFAppOcrContributions::clear();
}

// ------------------------------------------------------------------ the rows

void AppToolOcrPagesTest::rowTexts_data()
{
    using State = pdf::PDFOCRPageState;
    using Class = pdf::PDFOCRPageContentClass;
    using Skip = pdf::PDFOCRRunPagePlan::SkipReason;
    using Activity = pdf::PDFOCRActivity;

    QTest::addColumn<int>("pageIndex");
    QTest::addColumn<QString>("label");
    QTest::addColumn<bool>("isAnalyzed");
    QTest::addColumn<int>("contentClass");
    QTest::addColumn<bool>("hasOwnLayer");
    QTest::addColumn<int>("pageState");         // -1 = no result
    QTest::addColumn<bool>("isChanged");
    QTest::addColumn<int>("words");
    QTest::addColumn<int>("review");
    QTest::addColumn<bool>("isEmptyNotEmpty");
    QTest::addColumn<double>("skew");           // 0 = none
    QTest::addColumn<int>("skip");              // -1 = no forecast, -2 = a reduced resolution 450 / 600
    QTest::addColumn<int>("activity");
    QTest::addColumn<bool>("hasResults");
    QTest::addColumn<bool>("isInWork");
    QTest::addColumn<bool>("isChecked");
    QTest::addColumn<QString>("title");
    QTest::addColumn<QString>("detail");
    QTest::addColumn<QString>("stateText");     // empty = no pill
    QTest::addColumn<QString>("stateIcon");
    QTest::addColumn<int>("stateHue");
    QTest::addColumn<bool>("isError");
    QTest::addColumn<bool>("isCheckable");

    const int none = -1;
    const int neutral = int(pdf::PDFAccentHue::Neutral);

    // Before the first result (frame 0): no pill; the skipped pages say why, the classes their class, a scan nothing
    QTest::newRow("not analyzed") << 0 << QString() << false << int(Class::Unknown) << false << none << false << 0 << 0 << false << 0.0 << none << int(Activity::None) << false << false << true
                                  << "Page 1" << "Not analyzed yet" << QString() << QString() << 0 << false << true;
    QTest::newRow("scan") << 0 << QString() << true << int(Class::Image) << false << none << false << 0 << 0 << false << 0.0 << none << int(Activity::None) << false << false << true
                          << "Page 1" << QString() << QString() << QString() << 0 << false << true;
    QTest::newRow("empty page") << 6 << QString() << true << int(Class::Empty) << false << none << false << 0 << 0 << false << 0.0 << none << int(Activity::None) << false << false << true
                                << "Page 7" << "Empty page" << QString() << QString() << 0 << false << true;
    QTest::newRow("skipped visible text") << 3 << QString() << true << int(Class::VisibleText) << false << none << false << 0 << 0 << false << 0.0 << int(Skip::VisibleText) << int(Activity::None) << false << false << true
                                          << "Page 4" << "Skipped · visible text" << QString() << QString() << 0 << false << true;
    QTest::newRow("skipped mixed") << 4 << QString() << true << int(Class::Mixed) << false << none << false << 0 << 0 << false << 0.0 << int(Skip::MixedContent) << int(Activity::None) << false << false << true
                                   << "Page 5" << "Skipped · text and scanned images" << QString() << QString() << 0 << false << true;
    QTest::newRow("skipped own layer") << 5 << QString() << true << int(Class::InvisibleText) << true << none << false << 0 << 0 << false << 0.0 << int(Skip::OwnLayer) << int(Activity::None) << false << false << true
                                       << "Page 6" << "Skipped · text layer from PDF4QT" << QString() << QString() << 0 << false << true;
    QTest::newRow("label") << 2 << QStringLiteral("iii") << true << int(Class::Image) << false << none << false << 0 << 0 << false << 0.0 << none << int(Activity::None) << false << false << true
                           << "Page 3 · iii" << QString() << QString() << QString() << 0 << false << true;
    QTest::newRow("label equal to the number") << 2 << QStringLiteral("3") << true << int(Class::Image) << false << none << false << 0 << 0 << false << 0.0 << none << int(Activity::None) << false << false << true
                                               << "Page 3" << QString() << QString() << QString() << 0 << false << true;
    QTest::newRow("skewed") << 9 << QString() << true << int(Class::Image) << false << none << false << 0 << 0 << false << 1.8 << none << int(Activity::None) << false << false << true
                            << "Page 10" << "Skewed 1.8°" << QString() << QString() << 0 << false << true;
    QTest::newRow("skew below the bound") << 9 << QString() << true << int(Class::Image) << false << none << false << 0 << 0 << false << 0.4 << none << int(Activity::None) << false << false << true
                                          << "Page 10" << QString() << QString() << QString() << 0 << false << true;
    QTest::newRow("too large, reduced") << 11 << QString() << true << int(Class::Image) << false << none << false << 0 << 0 << false << 0.0 << -2 << int(Activity::None) << false << false << true
                                        << "Page 12" << "450 DPI instead of 600 DPI" << QString() << QString() << 0 << false << true;

    // A run (frames 48 - 52): the page in work, the pages waiting; the check box of the page in work is disabled
    QTest::newRow("in work") << 8 << QString() << true << int(Class::Image) << false << none << false << 0 << 0 << false << 0.0 << none << int(Activity::Recognizing) << false << true << true
                             << "Page 9" << QString() << "Recognizing" << "play" << int(pdf::PDFAccentHue::Blue) << false << false;
    QTest::newRow("in work, stopping") << 8 << QString() << true << int(Class::Empty) << false << none << false << 0 << 0 << false << 0.0 << none << int(Activity::Stopping) << false << true << true
                                       << "Page 9" << "Empty page · Finishing the recognition" << "Recognizing" << "play" << int(pdf::PDFAccentHue::Blue) << false << false;
    QTest::newRow("waiting") << 9 << QString() << true << int(Class::Image) << false << none << false << 0 << 0 << false << 0.0 << none << int(Activity::Recognizing) << false << false << true
                             << "Page 10" << QString() << "Waiting" << "clock" << neutral << false << true;

    // After the first result (frames 53 - 57)
    QTest::newRow("done") << 2 << QString() << true << int(Class::Image) << false << int(State::Done) << false << 196 << 11 << false << 0.0 << none << int(Activity::None) << true << false << true
                          << "Page 3" << "196 words · 11 to review" << "Done" << "check" << int(pdf::PDFAccentHue::Green) << false << true;
    QTest::newRow("done without review") << 2 << QString() << true << int(Class::Image) << false << int(State::Done) << false << 13624 << 0 << false << 0.0 << none << int(Activity::None) << true << false << true
                                         << "Page 3" << "13,624 words" << "Done" << "check" << int(pdf::PDFAccentHue::Green) << false << true;
    QTest::newRow("no text, picture") << 8 << QString() << true << int(Class::Image) << false << int(State::NoText) << false << 0 << 0 << true << 0.0 << none << int(Activity::None) << true << false << true
                                      << "Page 9" << "Picture only" << "No text" << "file" << neutral << false << true;
    QTest::newRow("no text, empty") << 6 << QString() << true << int(Class::Empty) << false << int(State::NoText) << false << 0 << 0 << false << 0.0 << none << int(Activity::None) << true << false << true
                                    << "Page 7" << "Empty page" << "No text" << "file" << neutral << false << true;
    QTest::newRow("skipped after the result") << 3 << QString() << true << int(Class::VisibleText) << false << none << false << 0 << 0 << false << 0.0 << int(Skip::VisibleText) << int(Activity::None) << true << false << true
                                              << "Page 4" << "Visible text" << "Skipped" << "skip" << neutral << false << true;
    QTest::newRow("error") << 7 << QString() << true << int(Class::Image) << false << int(State::Error) << false << 0 << 0 << false << 0.0 << none << int(Activity::None) << true << false << true
                           << "Page 8" << "Out of memory – lower the DPI or the workers" << "Error" << "alert-circle" << int(pdf::PDFAccentHue::Red) << true << true;
    QTest::newRow("not recognized") << 9 << QString() << true << int(Class::Image) << false << none << false << 0 << 0 << false << 0.0 << none << int(Activity::None) << true << false << true
                                    << "Page 10" << QString() << "Not recognized" << "clock" << neutral << false << true;
    QTest::newRow("not checked after the result") << 9 << QString() << true << int(Class::Image) << false << none << false << 0 << 0 << false << 0.0 << none << int(Activity::None) << true << false << false
                                                  << "Page 10" << QString() << QString() << QString() << 0 << false << true;
    QTest::newRow("outdated") << 2 << QString() << true << int(Class::Image) << false << int(State::Done) << true << 196 << 0 << false << 0.0 << none << int(Activity::None) << true << false << true
                              << "Page 3" << "Changed since the recognition · for review and export only" << "Outdated" << "alert-triangle" << int(pdf::PDFAccentHue::Amber) << false << true;
    QTest::newRow("while applying") << 2 << QString() << true << int(Class::Image) << false << int(State::Done) << false << 1 << 0 << false << 0.0 << none << int(Activity::Applying) << true << false << true
                                    << "Page 3" << "1 word" << "Done" << "check" << int(pdf::PDFAccentHue::Green) << false << false;
}

void AppToolOcrPagesTest::rowTexts()
{
    QFETCH(int, pageIndex);
    QFETCH(QString, label);
    QFETCH(bool, isAnalyzed);
    QFETCH(int, contentClass);
    QFETCH(bool, hasOwnLayer);
    QFETCH(int, pageState);
    QFETCH(bool, isChanged);
    QFETCH(int, words);
    QFETCH(int, review);
    QFETCH(bool, isEmptyNotEmpty);
    QFETCH(double, skew);
    QFETCH(int, skip);
    QFETCH(int, activity);
    QFETCH(bool, hasResults);
    QFETCH(bool, isInWork);
    QFETCH(bool, isChecked);
    QFETCH(QString, title);
    QFETCH(QString, detail);
    QFETCH(QString, stateText);
    QFETCH(QString, stateIcon);
    QFETCH(int, stateHue);
    QFETCH(bool, isError);
    QFETCH(bool, isCheckable);

    pdf::PDFAppOcrPageRowInput input;
    input.facts.pageIndex = pageIndex;
    input.facts.pageLabel = label;
    input.facts.isAnalyzed = isAnalyzed;
    input.facts.contentClass = pdf::PDFOCRPageContentClass(contentClass);
    input.facts.hasOwnLayer = hasOwnLayer;
    if (pageState >= 0)
    {
        input.facts.state = pdf::PDFOCRPageState(pageState);
        input.facts.hasResult = pageState == int(pdf::PDFOCRPageState::Done) || pageState == int(pdf::PDFOCRPageState::NoText);
        input.facts.wordCount = words;
        input.facts.reviewWordCount = review;
        input.facts.isEmptyResultOfNonEmptyPage = isEmptyNotEmpty;
        if (pageState == int(pdf::PDFOCRPageState::Error))
        {
            input.facts.error = pdf::PDFOCRError::create(pdf::PDFOCRErrorCode::Unknown, QStringLiteral("Out of memory – lower the DPI or the workers"));
        }
    }
    input.facts.match = isChanged ? pdf::PDFOCRDocumentState::ResultMatch::Changed : pdf::PDFOCRDocumentState::ResultMatch::Matching;
    if (skew != 0.0)
    {
        input.facts.skewAngle = skew;
    }
    if (skip >= 0)
    {
        pdf::PDFOCRRunPagePlan plan;
        plan.pageIndex = pageIndex;
        plan.outcome = pdf::PDFOCRRunPagePlan::Outcome::Skip;
        plan.skipReason = pdf::PDFOCRRunPagePlan::SkipReason(skip);
        input.forecast = plan;
    }
    else if (skip == -2)
    {
        pdf::PDFOCRRunPagePlan plan;
        plan.pageIndex = pageIndex;
        plan.outcome = pdf::PDFOCRRunPagePlan::Outcome::Recognize;
        plan.isResolutionReduced = true;
        plan.requestedDpi = 600.0;
        plan.usedDpi = 450.0;
        input.forecast = plan;
    }
    input.activity = pdf::PDFOCRActivity(activity);
    input.hasResults = hasResults;
    input.isInWork = isInWork;
    input.isChecked = isChecked;

    const pdf::PDFAppOcrPageRow row = pdf::PDFAppOcrPageTexts::createRow(input);
    QCOMPARE(row.pageIndex, PDFInteger(pageIndex));
    QCOMPARE(row.title, title);
    QCOMPARE(row.detail, detail);
    QCOMPARE(row.hasState, !stateText.isEmpty());
    QCOMPARE(row.stateText, stateText);
    if (row.hasState)
    {
        QCOMPARE(row.stateIconName, stateIcon);
        QCOMPARE(int(row.stateHue), stateHue);
    }
    QCOMPARE(row.isError, isError);
    QCOMPARE(row.isCheckable, isCheckable);
    QCOMPARE(row.isChecked, isChecked);

    // The screen reader hears the page, the check, the state and the detail
    QVERIFY(row.accessibleText.startsWith(title + QStringLiteral(", ") + (isChecked ? QStringLiteral("checked") : QStringLiteral("not checked"))));
    if (row.hasState)
    {
        QVERIFY(row.accessibleText.contains(stateText));
    }
    if (!detail.isEmpty())
    {
        QVERIFY(row.accessibleText.endsWith(detail));
    }
}

void AppToolOcrPagesTest::rowToolTip()
{
    // Frame 10: the tooltip of a recognized page with a label
    pdf::PDFOCRPageResult result;
    result.pageIndex = 2;
    result.state = pdf::PDFOCRPageState::Done;
    result.elapsedMilliseconds = 2100;
    result.geometry.dpi = 300.0;
    result.geometry.requestedDpi = 300.0;
    result.geometry.rasterSize = QSize(2480, 3508);
    result.geometry.pipeline = QStringList{ QStringLiteral("grayscale"), QStringLiteral("binarization by the engine") };
    result.provenance.engineId = QStringLiteral("Tesseract");
    result.provenance.engineVersion = QStringLiteral("5.5.2");
    result.provenance.modelIds = QStringList{ QStringLiteral("tesseract/fast/ces"), QStringLiteral("tesseract/fast/eng") };

    pdf::PDFAppOcrPageRowInput input;
    input.facts.pageIndex = 2;
    input.facts.pageLabel = QStringLiteral("iii");
    input.facts.isAnalyzed = true;
    input.facts.contentClass = pdf::PDFOCRPageContentClass::Image;
    input.facts.state = pdf::PDFOCRPageState::Done;
    input.facts.hasResult = true;
    input.facts.wordCount = 196;
    input.facts.reviewWordCount = 11;
    input.result = &result;
    input.hasResults = true;
    input.isChecked = true;

    const pdf::PDFAppOcrPageRow row = pdf::PDFAppOcrPageTexts::createRow(input);
    QVERIFY(row.toolTip.startsWith(QStringLiteral("<b>Page 3 (label iii)</b>")));
    const QStringList lines = QTextDocumentFragment::fromHtml(row.toolTip).toPlainText().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    QVERIFY2(lines.contains(QStringLiteral("Page 3 (label iii)")), qPrintable(lines.join(QLatin1Char('|'))));
    QVERIFY2(lines.contains(QStringLiteral("Recognized in 2.1 s at 300 DPI (requested 300 DPI), image 2,480 × 3,508 pixels")), qPrintable(lines.join(QLatin1Char('|'))));
    QVERIFY2(lines.contains(QStringLiteral("Engine: Tesseract 5.5.2; models: ces, eng (Fast)")), qPrintable(lines.join(QLatin1Char('|'))));
    QVERIFY2(lines.contains(QStringLiteral("Pipeline: grayscale > binarization by the engine")), qPrintable(lines.join(QLatin1Char('|'))));
    QVERIFY2(lines.contains(QStringLiteral("196 words · 11 to review")), qPrintable(lines.join(QLatin1Char('|'))));

    // The mean confidence of the words of the result (frame 10: "196 words · 11 to review · mean confidence 91/100"):
    // the mean of the scores the engine gave; a word without a score is not counted
    pdf::PDFOCRBlock block;
    pdf::PDFOCRLine line;
    for (const std::optional<double>& score : { std::optional<double>(90.0), std::optional<double>(92.0), std::optional<double>() })
    {
        pdf::PDFOCRWord word;
        word.id = result.allocateId();
        word.text = QStringLiteral("word");
        word.confidence.normalized = score;
        word.confidence.raw = score;
        line.words.push_back(word);
    }
    block.lines.push_back(line);
    result.blocks.push_back(block);
    const QStringList scoredLines = QTextDocumentFragment::fromHtml(pdf::PDFAppOcrPageTexts::createRow(input).toolTip).toPlainText().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    QVERIFY2(scoredLines.contains(QStringLiteral("196 words · 11 to review · mean confidence 91/100")), qPrintable(scoredLines.join(QLatin1Char('|'))));

    // A label of a hostile document is text, not markup
    input.facts.pageLabel = QStringLiteral("<i>x</i>");
    const pdf::PDFAppOcrPageRow hostile = pdf::PDFAppOcrPageTexts::createRow(input);
    QVERIFY(hostile.toolTip.contains(QStringLiteral("&lt;i&gt;x&lt;/i&gt;")));
    QVERIFY(!hostile.toolTip.contains(QStringLiteral("<i>")));
}

void AppToolOcrPagesTest::rowsFromTheState()
{
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(6));
    QVERIFY(fixture.isExposed);
    pdf::PDFAppOcrPageListModel* model = fixture.model();
    pdf::PDFOCRDocumentState* state = fixture.state();

    // The first revision checks all pages ("Pages: All"); the rows say it
    QCOMPARE(model->rowCount(), 6);
    QCOMPARE(model->data(model->index(1, 0), Qt::CheckStateRole).toInt(), int(Qt::Checked));
    QVERIFY(model->flags(model->index(1, 0)).testFlag(Qt::ItemIsUserCheckable));
    QVERIFY(!model->getRow(1).hasState);

    // A result: the pills appear on every page (frame 55); the page of the result "Done"
    QVERIFY(fixture.setResult(1, pdf::PDFOCRPageState::Done));
    QVERIFY(fixture.setResult(2, pdf::PDFOCRPageState::NoText));
    QCOMPARE(model->getRow(1).stateText, QStringLiteral("Done"));
    QCOMPARE(model->getRow(2).stateText, QStringLiteral("No text"));
    QCOMPARE(model->getRow(4).stateText, QStringLiteral("Not recognized"));

    // A run: the page in work is "Recognizing", its check box disabled (frame 50); a page of the run "Waiting"
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::Preparing));
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::Recognizing));
    QVERIFY(state->setPagesInWork(state->getRevision(), { 3 }));
    QCOMPARE(model->getRow(3).stateText, QStringLiteral("Recognizing"));
    QVERIFY(!model->getRow(3).isCheckable);
    QVERIFY(!model->flags(model->index(3, 0)).testFlag(Qt::ItemIsUserCheckable));
    QCOMPARE(model->getRow(4).stateText, QStringLiteral("Waiting"));

    // Its check cannot be changed, by the model nor by a click on the check box
    QVERIFY(!model->setData(model->index(3, 0), int(Qt::Unchecked), Qt::CheckStateRole));
    QTest::mouseClick(fixture.view()->viewport(), Qt::LeftButton, Qt::NoModifier, fixture.checkBoxPoint(3));
    OcrPagesFixture::settle();
    QVERIFY(state->getCheckedPages().count(3) > 0);

    // The check box of another page writes the state (from the click, frame 8)
    QTest::mouseClick(fixture.view()->viewport(), Qt::LeftButton, Qt::NoModifier, fixture.checkBoxPoint(4));
    OcrPagesFixture::settle();
    QCOMPARE(state->getCheckedPages(), std::set<PDFInteger>({ 0, 1, 2, 3, 5 }));
    QCOMPARE(model->data(model->index(4, 0), Qt::CheckStateRole).toInt(), int(Qt::Unchecked));
}

void AppToolOcrPagesTest::rowOfAnOutdatedResult()
{
    // A result follows the content of its page: another content in a new revision marks it outdated (the contract of the
    // state), the row says "Outdated"
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(3));
    QVERIFY(fixture.isExposed);
    QVERIFY(fixture.setResult(1, pdf::PDFOCRPageState::Done, QByteArrayLiteral("A")));
    QCOMPARE(fixture.model()->getRow(1).stateText, QStringLiteral("Done"));

    QVERIFY(fixture.setPages(OcrPagesFixture::portraitPages(3)));
    pdf::PDFOCRDocumentState* state = fixture.state();
    QCOMPARE(state->getResultMatch(1), pdf::PDFOCRDocumentState::ResultMatch::Pending);
    QVERIFY(state->setPageFingerprint(state->getRevision(), 1, QByteArrayLiteral("B")));
    QCOMPARE(state->getResultMatch(1), pdf::PDFOCRDocumentState::ResultMatch::Changed);

    const pdf::PDFAppOcrPageRow row = fixture.model()->getRow(1);
    QCOMPARE(row.stateText, QStringLiteral("Outdated"));
    QCOMPARE(row.detail, QStringLiteral("Changed since the recognition · for review and export only"));

    // The same content again: the result matches, the row is "Done" again
    QVERIFY(fixture.setPages(OcrPagesFixture::portraitPages(3)));
    QVERIFY(fixture.state()->setPageFingerprint(fixture.state()->getRevision(), 1, QByteArrayLiteral("A")));
    QCOMPARE(fixture.model()->getRow(1).stateText, QStringLiteral("Done"));
}

void AppToolOcrPagesTest::rowsOfAnAnalysis()
{
    // needs RUN: the class of a page comes from the facts of the page pass over the analysis in the state
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(3));
    QVERIFY(fixture.isExposed);
    pdf::PDFOCRPageAnalysis analysis;
    analysis.contentClass = pdf::PDFOCRPageContentClass::Empty;
    QVERIFY(fixture.state()->setPageAnalysis(fixture.state()->getRevision(), 2, analysis));
    QCOMPARE(fixture.model()->getRow(2).detail, QStringLiteral("Empty page"));
}

void AppToolOcrPagesTest::rowGeometryRightToLeft()
{
    // The parts of a row mirror in a right-to-left layout (frame convert-ocr: check box 18, thumbnail 32 x 44, the "…"
    // button 24 at the trailing end; paddings 8)
    using Delegate = pdf::PDFAppOcrPageDelegate;
    const QRectF rowRect(0, 0, 300, Delegate::ROW_HEIGHT);

    QCOMPARE(Delegate::getCheckBoxRect(rowRect, Qt::LeftToRight).left(), 8.0);
    QCOMPARE(Delegate::getCheckBoxRect(rowRect, Qt::RightToLeft).right(), 292.0);
    QCOMPARE(Delegate::getThumbnailRect(rowRect, Qt::LeftToRight).left(), 34.0);
    QCOMPARE(Delegate::getThumbnailRect(rowRect, Qt::LeftToRight).size(), QSizeF(32, 44));
    QCOMPARE(Delegate::getThumbnailRect(rowRect, Qt::RightToLeft).right(), 266.0);
    QCOMPARE(Delegate::getMoreButtonRect(rowRect, Qt::LeftToRight).right(), 292.0);
    QCOMPARE(Delegate::getMoreButtonRect(rowRect, Qt::RightToLeft).left(), 8.0);
}

void AppToolOcrPagesTest::rowPaintedRightToLeft()
{
    // The view of a right-to-left window draws the checked check box at the right edge of a row
    for (const Qt::LayoutDirection direction : { Qt::LeftToRight, Qt::RightToLeft })
    {
        OcrPagesFixture fixture(OcrPagesFixture::portraitPages(3), QSize(320, 760), direction);
        QVERIFY(fixture.isExposed);
        pdf::PDFListView* view = fixture.view();
        const QRect rowRect = view->visualRect(fixture.model()->index(1, 0));
        const QImage image = view->viewport()->grab().toImage();
        const qreal ratio = image.devicePixelRatio();

        // Ink of the check box: pixels which differ from the fill of the row between the check box and the thumbnail
        const QRectF leftBox = pdf::PDFAppOcrPageDelegate::getCheckBoxRect(rowRect, Qt::LeftToRight);
        const QRectF rightBox = pdf::PDFAppOcrPageDelegate::getCheckBoxRect(rowRect, Qt::RightToLeft);
        const QColor background = image.pixelColor(QPointF(rowRect.center().x(), rowRect.bottom() - 2).toPoint() * ratio);
        int leftInk = 0;
        int rightInk = 0;
        for (int y = int(leftBox.top() * ratio); y < int(leftBox.bottom() * ratio); ++y)
        {
            for (int x = int(leftBox.left() * ratio); x < int(leftBox.right() * ratio); ++x)
            {
                leftInk += image.pixelColor(x, y) != background ? 1 : 0;
            }
            for (int x = int(rightBox.left() * ratio); x < int(rightBox.right() * ratio); ++x)
            {
                rightInk += image.pixelColor(x, y) != background ? 1 : 0;
            }
        }

        const int boxPixels = int(leftBox.width() * leftBox.height() * ratio * ratio);
        if (direction == Qt::LeftToRight)
        {
            QVERIFY2(leftInk > boxPixels / 2 && rightInk == 0, qPrintable(QStringLiteral("%1 %2").arg(leftInk).arg(rightInk)));
        }
        else
        {
            QVERIFY2(rightInk > boxPixels / 2 && leftInk == 0, qPrintable(QStringLiteral("%1 %2").arg(leftInk).arg(rightInk)));
        }
    }
}

void AppToolOcrPagesTest::accessibleTexts()
{
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(3));
    QVERIFY(fixture.isExposed);
    pdf::PDFAppOcrPageListModel* model = fixture.model();
    pdf::PDFAppOcrPageSelection* selection = fixture.selection();

    // Every control has its name
    QCOMPARE(fixture.view()->accessibleName(), QStringLiteral("Pages"));
    QCOMPARE(selection->getModeControl()->accessibleName(), QStringLiteral("Pages"));
    QCOMPARE(selection->getRangeField()->accessibleName(), QStringLiteral("Page range"));
    QCOMPARE(selection->getCheckPagesButton()->accessibleName(), QStringLiteral("Check Pages"));
    QCOMPARE(selection->getChip(ListFilter::All)->accessibleName(), QStringLiteral("All"));
    QCOMPARE(selection->getChip(ListFilter::All)->accessibleDescription(), QStringLiteral("3 pages"));
    QCOMPARE(selection->getStatusLabel()->accessibleName(), QStringLiteral("3 checked"));

    // A row: the page, its check, its state, its detail (no page pass ran: "not analyzed yet" is a state, PG03)
    QCOMPARE(model->data(model->index(1, 0), Qt::AccessibleTextRole).toString(), QStringLiteral("Page 2, checked, Not analyzed yet"));
    fixture.state()->setPageChecked(1, false);
    QCOMPARE(model->data(model->index(1, 0), Qt::AccessibleTextRole).toString(), QStringLiteral("Page 2, not checked, Not analyzed yet"));
    QVERIFY(fixture.setResult(1, pdf::PDFOCRPageState::NoText));
    QCOMPARE(model->data(model->index(1, 0), Qt::AccessibleTextRole).toString(), QStringLiteral("Page 2, not checked, No text, Not analyzed yet"));
}

void AppToolOcrPagesTest::listOf2000Pages()
{
    // A document of 2 000 pages opens the list at once: one viewport reads the rows it shows, the page pass is asked for
    // the thumbnails of the visible rows only - after a scroll to the end too (counts, never a time)
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(2000), QSize(320, 900));
    QVERIFY(fixture.isExposed);
    pdf::PDFAppOcrPageListModel* model = fixture.model();
    pdf::PDFListView* view = fixture.view();
    QCOMPARE(model->rowCount(), 2000);

    const int visibleRows = view->viewport()->height() / pdf::PDFAppOcrPageDelegate::ROW_HEIGHT + 2;
    QTRY_VERIFY_WITH_TIMEOUT(!model->getVisiblePages().empty(), timeout());
    QVERIFY(int(model->getVisiblePages().size()) <= visibleRows);
    QCOMPARE(model->getVisiblePages().front(), PDFInteger(0));

    // A repaint reads at most a few rows per visible row (the delegate, its actions), not the document
    quint64 before = model->getRowReadCount();
    view->viewport()->repaint();
    quint64 reads = model->getRowReadCount() - before;
    QVERIFY2(reads > 0 && reads <= quint64(3 * visibleRows), qPrintable(QString::number(reads)));

    // The counts of the chips read no row
    before = model->getRowReadCount();
    model->updateFacts();
    QCOMPARE(model->getRowReadCount(), before);

    // The end of the list: the visible pages are the last ones
    view->scrollToBottom();
    OcrPagesFixture::settle();
    QTRY_COMPARE_WITH_TIMEOUT(model->getVisiblePages().back(), PDFInteger(1999), timeout());
    QVERIFY(int(model->getVisiblePages().size()) <= visibleRows);
    QVERIFY(model->getVisiblePages().front() >= PDFInteger(2000 - visibleRows));
    before = model->getRowReadCount();
    view->viewport()->repaint();
    reads = model->getRowReadCount() - before;
    QVERIFY2(reads > 0 && reads <= quint64(3 * visibleRows), qPrintable(QString::number(reads)));

    // A check of one page repaints its row only through the model (the state keeps the checks)
    QCOMPARE(fixture.state()->getCheckedPages().size(), size_t(2000));
}

void AppToolOcrPagesTest::rowFollowsTheCurrentPage()
{
    // The current row is the current page of the workspace (the title of its row in the accent color), both ways; a
    // click on a row sets the current page from the event loop
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(6));
    QVERIFY(fixture.isExposed);
    pdf::PDFListView* view = fixture.view();
    QVERIFY(fixture.model()->getRow(0).isCurrent);

    fixture.workspace->setCurrentPage(4);
    QCOMPARE(view->currentIndex().row(), 4);
    QVERIFY(fixture.model()->getRow(4).isCurrent);
    QVERIFY(!fixture.model()->getRow(0).isCurrent);

    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, view->visualRect(fixture.model()->index(2, 0)).center());
    QCOMPARE(fixture.workspace->getCurrentPage(), PDFInteger(4));
    QCoreApplication::processEvents();
    QCOMPARE(fixture.workspace->getCurrentPage(), PDFInteger(2));
    QCOMPARE(view->currentIndex().row(), 2);
}

// ------------------------------------------------------------------ the selection

void AppToolOcrPagesTest::selectionRules_data()
{
    QTest::addColumn<int>("mode");
    QTest::addColumn<QString>("range");
    QTest::addColumn<int>("filters");       // 1 even, 2 odd, 4 portrait, 8 landscape
    QTest::addColumn<int>("currentPage");
    QTest::addColumn<QList<int>>("listSelection");
    QTest::addColumn<QList<int>>("pages");
    QTest::addColumn<QString>("error");

    // Ten pages: 1 - 5 portrait, 6 - 10 landscape
    QTest::newRow("all") << int(Mode::All) << QString() << 0 << 0 << QList<int>() << QList<int>{ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 } << QString();
    QTest::newRow("all even") << int(Mode::All) << QString() << 1 << 0 << QList<int>() << QList<int>{ 1, 3, 5, 7, 9 } << QString();
    QTest::newRow("all odd") << int(Mode::All) << QString() << 2 << 0 << QList<int>() << QList<int>{ 0, 2, 4, 6, 8 } << QString();
    QTest::newRow("all even and odd") << int(Mode::All) << QString() << 3 << 0 << QList<int>() << QList<int>{ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 } << QString();
    QTest::newRow("all landscape") << int(Mode::All) << QString() << 8 << 0 << QList<int>() << QList<int>{ 5, 6, 7, 8, 9 } << QString();
    QTest::newRow("all portrait even") << int(Mode::All) << QString() << 5 << 0 << QList<int>() << QList<int>{ 1, 3 } << QString();
    QTest::newRow("all portrait and landscape") << int(Mode::All) << QString() << 12 << 0 << QList<int>() << QList<int>{ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 } << QString();
    QTest::newRow("current") << int(Mode::Current) << QString() << 0 << 4 << QList<int>() << QList<int>{ 4 } << QString();
    QTest::newRow("current odd") << int(Mode::Current) << QString() << 2 << 4 << QList<int>() << QList<int>{ 4 } << QString();
    QTest::newRow("current even") << int(Mode::Current) << QString() << 1 << 4 << QList<int>() << QList<int>() << QString();
    QTest::newRow("selected") << int(Mode::Selected) << QString() << 0 << 0 << QList<int>{ -1, 2, 5, 11 } << QList<int>{ 2, 5 } << QString();
    QTest::newRow("range en dash") << int(Mode::Range) << QStringLiteral("1–3, 8") << 0 << 0 << QList<int>() << QList<int>{ 0, 1, 2, 7 } << QString();
    QTest::newRow("range even") << int(Mode::Range) << QStringLiteral("2-4") << 1 << 0 << QList<int>() << QList<int>{ 1, 3 } << QString();
    QTest::newRow("range empty text") << int(Mode::Range) << QString() << 0 << 0 << QList<int>() << QList<int>() << QString();
    QTest::newRow("range removed by the filter") << int(Mode::Range) << QStringLiteral("1-3") << 8 << 0 << QList<int>() << QList<int>() << QStringLiteral("Selected page range is empty.");
    QTest::newRow("range of a missing page") << int(Mode::Range) << QStringLiteral("11") << 0 << 0 << QList<int>() << QList<int>() << pdf::PDFPageRange::getMissingPageText(11, 10);
    QTest::newRow("range reversed") << int(Mode::Range) << QStringLiteral("3-1") << 0 << 0 << QList<int>() << QList<int>() << QStringLiteral("The first page (3) is after the last page (1).");
}

void AppToolOcrPagesTest::selectionRules()
{
    QFETCH(int, mode);
    QFETCH(QString, range);
    QFETCH(int, filters);
    QFETCH(int, currentPage);
    QFETCH(QList<int>, listSelection);
    QFETCH(QList<int>, pages);
    QFETCH(QString, error);

    std::vector<QSizeF> sizes = OcrPagesFixture::portraitPages(5);
    for (int i = 0; i < 5; ++i)
    {
        sizes.push_back(QSizeF(792, 612));
    }
    const pdf::PDFDocumentPointer document = OcrPagesFixture::createDocument(sizes);

    pdf::PDFAppOcrPageSelectionData data;
    data.mode = Mode(mode);
    data.range = range;
    data.isEven = filters & 1;
    data.isOdd = filters & 2;
    data.isPortrait = filters & 4;
    data.isLandscape = filters & 8;
    for (const int page : listSelection)
    {
        data.listSelection.push_back(page);
    }

    const pdf::PDFAppOcrPageSelectionRules::Result result = pdf::PDFAppOcrPageSelectionRules::computePages(data, 10, currentPage, document.data());
    std::set<PDFInteger> expected;
    for (const int page : pages)
    {
        expected.insert(page);
    }
    QCOMPARE(result.pages, expected);
    QCOMPARE(result.error, error);
}

void AppToolOcrPagesTest::formatRange()
{
    using Rules = pdf::PDFAppOcrPageSelectionRules;

    // The text of the field of frames 8 and 58: runs with the en dash, numbers from 1
    QCOMPARE(Rules::formatRange({}), QString());
    QCOMPARE(Rules::formatRange({ 5 }), QStringLiteral("6"));
    QCOMPARE(Rules::formatRange({ 7, 9 }), QStringLiteral("8, 10"));
    QCOMPARE(Rules::formatRange({ 0, 1, 2, 4, 5, 6, 7 }), QStringLiteral("1–3, 5–8"));

    // The field reads its own text back
    pdf::PDFAppOcrPageSelectionData data;
    data.mode = Mode::Range;
    data.range = Rules::formatRange({ 0, 1, 2, 4, 7, 8, 9 });
    QCOMPARE(Rules::computePages(data, 10, 0, nullptr).pages, std::set<PDFInteger>({ 0, 1, 2, 4, 7, 8, 9 }));
}

void AppToolOcrPagesTest::checkByHandSwitchesToRange()
{
    // Frame 8: page 4 unchecked by its check box - Page selection switches to Range 1–3, 5–48
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(48));
    QVERIFY(fixture.isExposed);
    pdf::PDFAppOcrPageSelection* selection = fixture.selection();
    QCOMPARE(fixture.data()->mode, Mode::All);
    QCOMPARE(selection->getStatusLabel()->text(), QStringLiteral("48 checked"));
    QVERIFY(!selection->getRangeField()->isVisible());

    QSignalSpy statusSpy(selection, &pdf::PDFAppOcrPageSelection::statusTextChanged);
    QTest::mouseClick(fixture.view()->viewport(), Qt::LeftButton, Qt::NoModifier, fixture.checkBoxPoint(3));
    OcrPagesFixture::settle();

    QCOMPARE(fixture.state()->getCheckedPages().size(), size_t(47));
    QCOMPARE(fixture.state()->getCheckedPages().count(3), size_t(0));
    QCOMPARE(fixture.data()->mode, Mode::Range);
    QCOMPARE(selection->getModeControl()->getCurrentIndex(), int(Mode::Range));
    QVERIFY(selection->getRangeField()->isVisible());
    QCOMPARE(selection->getRangeField()->text(), QStringLiteral("1–3, 5–48"));
    QCOMPARE(selection->getStatusLabel()->text(), QStringLiteral("47 checked"));
    QCOMPARE(selection->getStatusText(), QStringLiteral("Page 4 unchecked by hand – Page selection switched to Range 1–3, 5–48 · Enter in the field applies a typed range"));
    QVERIFY(statusSpy.count() >= 1);

    // Checked again: the range follows, the mode stays Range
    QTest::mouseClick(fixture.view()->viewport(), Qt::LeftButton, Qt::NoModifier, fixture.checkBoxPoint(3));
    OcrPagesFixture::settle();
    QCOMPARE(fixture.state()->getCheckedPages().size(), size_t(48));
    QCOMPARE(selection->getRangeField()->text(), QStringLiteral("1–48"));
    QCOMPARE(selection->getStatusText(), QStringLiteral("Page 4 checked by hand – Range 1–48"));
}

void AppToolOcrPagesTest::rangeAndFilters()
{
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(10));
    QVERIFY(fixture.isExposed);
    pdf::PDFAppOcrPageSelection* selection = fixture.selection();
    pdf::PDFOCRDocumentState* state = fixture.state();

    // A typed range applies by Enter
    selection->getModeControl()->setCurrentIndex(int(Mode::Range));
    OcrPagesFixture::settle();
    QCOMPARE(fixture.data()->mode, Mode::Range);
    QLineEdit* field = selection->getRangeField();
    field->setFocus();
    field->selectAll();
    QTest::keyClicks(field, QStringLiteral("2-4, 9"));
    QCOMPARE(state->getCheckedPages().size(), size_t(0));   // the text of the empty range of the switch
    QTest::keyClick(field, Qt::Key_Return);
    OcrPagesFixture::settle();
    QCOMPARE(state->getCheckedPages(), std::set<PDFInteger>({ 1, 2, 3, 8 }));
    QVERIFY(selection->getRangeError()->isHidden());

    // "Only" narrows the range: Odd pages
    selection->getFilterBox(1)->click();
    OcrPagesFixture::settle();
    QCOMPARE(state->getCheckedPages(), std::set<PDFInteger>({ 2, 8 }));
    QCOMPARE(fixture.data()->mode, Mode::Range);

    // All with Odd pages
    selection->getModeControl()->setCurrentIndex(int(Mode::All));
    OcrPagesFixture::settle();
    QCOMPARE(state->getCheckedPages(), std::set<PDFInteger>({ 0, 2, 4, 6, 8 }));
    selection->getFilterBox(1)->click();
    OcrPagesFixture::settle();
    QCOMPARE(state->getCheckedPages().size(), size_t(10));

    // A page the document does not have: the message of the range, nothing checked
    selection->getModeControl()->setCurrentIndex(int(Mode::Range));
    field->setFocus();
    field->selectAll();
    QTest::keyClicks(field, QStringLiteral("12"));
    QTest::keyClick(field, Qt::Key_Return);
    OcrPagesFixture::settle();
    QCOMPARE(state->getCheckedPages().size(), size_t(0));
    QVERIFY(!selection->getRangeError()->isHidden());
    QCOMPARE(selection->getRangeError()->text(), pdf::PDFPageRange::getMissingPageText(12, 10));
    QCOMPARE(field->accessibleDescription(), pdf::PDFPageRange::getMissingPageText(12, 10));
    QCOMPARE(selection->getStatusLabel()->text(), QStringLiteral("0 checked"));
}

void AppToolOcrPagesTest::rangeCommittedBeforeTheRun()
{
    // Ctrl+Enter reaches the confirm button while the range field has the focus: the GUI commits the
    // typed range first (commitPendingValues), as Enter in the field would
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(10));
    QVERIFY(fixture.isExposed);
    pdf::PDFAppOcrPageSelection* selection = fixture.selection();
    pdf::PDFOCRDocumentState* state = fixture.state();
    QCOMPARE(state->getCheckedPages().size(), size_t(10));

    // Nothing typed: the commit changes nothing
    fixture.part->commitPendingValues();
    QCOMPARE(fixture.data()->mode, Mode::All);
    QCOMPARE(state->getCheckedPages().size(), size_t(10));

    // Range, "2" typed without Enter: not applied until the commit
    selection->getModeControl()->setCurrentIndex(int(Mode::Range));
    OcrPagesFixture::settle();
    QLineEdit* field = selection->getRangeField();
    field->selectAll();
    QTest::keyClicks(field, QStringLiteral("2"));
    const std::set<PDFInteger> beforeCommit = state->getCheckedPages();
    QVERIFY(beforeCommit != std::set<PDFInteger>({ 1 }));
    fixture.part->commitPendingValues();
    QCOMPARE(state->getCheckedPages(), std::set<PDFInteger>({ 1 }));
    QCOMPARE(fixture.data()->range, QStringLiteral("2"));
    QCOMPARE(fixture.data()->mode, Mode::Range);

    // A typed range that is not valid: its error, nothing checked (as Enter)
    field->selectAll();
    QTest::keyClicks(field, QStringLiteral("12"));
    fixture.part->commitPendingValues();
    QVERIFY(state->getCheckedPages().empty());
    QVERIFY(!selection->getRangeError()->isHidden());
}

void AppToolOcrPagesTest::modesCurrentAndSelected()
{
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(8));
    QVERIFY(fixture.isExposed);
    pdf::PDFAppOcrPageSelection* selection = fixture.selection();
    pdf::PDFOCRDocumentState* state = fixture.state();

    // Current: the current page of the workspace, also when it changes
    fixture.workspace->setCurrentPage(5);
    selection->getModeControl()->setCurrentIndex(int(Mode::Current));
    OcrPagesFixture::settle();
    QCOMPARE(state->getCheckedPages(), std::set<PDFInteger>({ 5 }));
    fixture.workspace->setCurrentPage(2);
    OcrPagesFixture::settle();
    QCOMPARE(state->getCheckedPages(), std::set<PDFInteger>({ 2 }));
    QCOMPARE(fixture.data()->mode, Mode::Current);

    // Selected: the selected rows of the list (Ctrl+click as an item view)
    selection->getModeControl()->setCurrentIndex(int(Mode::Selected));
    OcrPagesFixture::settle();
    pdf::PDFListView* view = fixture.view();
    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, view->visualRect(fixture.model()->index(1, 0)).center());
    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::ControlModifier, view->visualRect(fixture.model()->index(4, 0)).center());
    OcrPagesFixture::settle();
    QCOMPARE(fixture.part->getSelectedPages(), std::vector<PDFInteger>({ 1, 4 }));
    QCOMPARE(state->getCheckedPages(), std::set<PDFInteger>({ 1, 4 }));
    QCOMPARE(fixture.data()->mode, Mode::Selected);

    // A chip is a view filter, not a selection (frame 9; the checks change only by the user): page 5
    // needs attention, the chip "Attention" resets the rows to that page and "All" back - the checks
    // of Selected stay, and so does the current page
    QVERIFY(fixture.setResult(4, pdf::PDFOCRPageState::NoText));
    OcrPagesFixture::settle();
    QVERIFY(!selection->getChip(ListFilter::Attention)->isHidden());
    QTest::mouseClick(selection->getChip(ListFilter::Attention), Qt::LeftButton);
    OcrPagesFixture::settle();
    QCOMPARE(fixture.model()->rowCount(), 1);
    QCOMPARE(state->getCheckedPages(), std::set<PDFInteger>({ 1, 4 }));
    QCOMPARE(fixture.data()->listSelection, std::vector<PDFInteger>({ 1, 4 }));
    QCOMPARE(fixture.model()->getPageIndex(view->currentIndex()), PDFInteger(4));
    QTest::mouseClick(selection->getChip(ListFilter::All), Qt::LeftButton);
    OcrPagesFixture::settle();
    QCOMPARE(fixture.model()->rowCount(), 8);
    QCOMPARE(state->getCheckedPages(), std::set<PDFInteger>({ 1, 4 }));
    QCOMPARE(fixture.data()->mode, Mode::Selected);
    QCOMPARE(fixture.model()->getPageIndex(view->currentIndex()), PDFInteger(4));

    // R10c-3: after the chips the view shows the selection of the user again, and a Ctrl+click ADDS to it
    QCOMPARE(fixture.part->getSelectedPages(), std::vector<PDFInteger>({ 1, 4 }));
    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::ControlModifier, view->visualRect(fixture.model()->index(6, 0)).center());
    OcrPagesFixture::settle();
    QCOMPARE(state->getCheckedPages(), std::set<PDFInteger>({ 1, 4, 6 }));
    QCOMPARE(fixture.data()->listSelection, std::vector<PDFInteger>({ 1, 4, 6 }));

    // Under the chip "Attention" (one row, page 5) a Ctrl+click on its row removes page 5 from the selection: the pages
    // without a row stay selected - the checks change only by the user
    QTest::mouseClick(selection->getChip(ListFilter::Attention), Qt::LeftButton);
    OcrPagesFixture::settle();
    QCOMPARE(fixture.model()->rowCount(), 1);
    QCOMPARE(fixture.part->getSelectedPages(), std::vector<PDFInteger>({ 4 }));
    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::ControlModifier, view->visualRect(fixture.model()->index(0, 0)).center());
    OcrPagesFixture::settle();
    QCOMPARE(state->getCheckedPages(), std::set<PDFInteger>({ 1, 6 }));
    QTest::mouseClick(selection->getChip(ListFilter::All), Qt::LeftButton);
    OcrPagesFixture::settle();
    QCOMPARE(fixture.part->getSelectedPages(), std::vector<PDFInteger>({ 1, 6 }));
    QCOMPARE(state->getCheckedPages(), std::set<PDFInteger>({ 1, 6 }));

    // A selection of the user under the chip is still the user's change
    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, view->visualRect(fixture.model()->index(6, 0)).center());
    OcrPagesFixture::settle();
    QCOMPARE(state->getCheckedPages(), std::set<PDFInteger>({ 6 }));
}

void AppToolOcrPagesTest::selectionFromTheEventLoop()
{
    // A slot of selectionChanged that runs application code reacts from the event loop (PDFAppItemViewSignalRelay)
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(6));
    QVERIFY(fixture.isExposed);
    fixture.selection()->getModeControl()->setCurrentIndex(int(Mode::Selected));
    OcrPagesFixture::settle();

    QItemSelectionModel* selectionModel = fixture.view()->selectionModel();
    selectionModel->select(QItemSelection(fixture.model()->index(2, 0), fixture.model()->index(3, 0)), QItemSelectionModel::ClearAndSelect);

    // Not yet: the relay queues it
    QVERIFY(fixture.data()->listSelection != std::vector<PDFInteger>({ 2, 3 }));
    QVERIFY(fixture.state()->getCheckedPages() != std::set<PDFInteger>({ 2, 3 }));

    QCoreApplication::processEvents();
    QCOMPARE(fixture.data()->listSelection, std::vector<PDFInteger>({ 2, 3 }));
    QCOMPARE(fixture.state()->getCheckedPages(), std::set<PDFInteger>({ 2, 3 }));
}

void AppToolOcrPagesTest::newRevisionKeepsTheChecks()
{
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(6));
    QVERIFY(fixture.isExposed);
    pdf::PDFAppOcrPageSelection* selection = fixture.selection();

    // Range: the state keeps the checks by index, pages the revision does not have are dropped, the text follows
    fixture.state()->setCheckedPages({ 0, 1, 2, 4 });
    OcrPagesFixture::settle();
    QCOMPARE(fixture.data()->mode, Mode::Range);
    QCOMPARE(selection->getRangeField()->text(), QStringLiteral("1–3, 5"));
    QVERIFY(fixture.setPages(OcrPagesFixture::portraitPages(4)));
    OcrPagesFixture::settle();
    QCOMPARE(fixture.model()->rowCount(), 4);
    QCOMPARE(fixture.state()->getCheckedPages(), std::set<PDFInteger>({ 0, 1, 2 }));
    QCOMPARE(fixture.data()->mode, Mode::Range);
    QCOMPARE(selection->getRangeField()->text(), QStringLiteral("1–3"));

    // All is a rule: the new pages of a longer revision are checked
    selection->getModeControl()->setCurrentIndex(int(Mode::All));
    OcrPagesFixture::settle();
    QVERIFY(fixture.setPages(OcrPagesFixture::portraitPages(7)));
    OcrPagesFixture::settle();
    QCOMPARE(fixture.state()->getCheckedPages().size(), size_t(7));
    QCOMPARE(fixture.data()->mode, Mode::All);
    QCOMPARE(selection->getStatusLabel()->text(), QStringLiteral("7 checked"));

    // Selected (R10c-3): the selection of the list stays by index as the checks of Range do - a new revision (Apply ->
    // Keep, Remove Layer -> Keep, a reload) keeps the checks of pages 2 and 5 and the view shows their rows selected;
    // pages the revision does not have are dropped
    selection->getModeControl()->setCurrentIndex(int(Mode::Selected));
    OcrPagesFixture::settle();
    pdf::PDFListView* view = fixture.view();
    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, view->visualRect(fixture.model()->index(1, 0)).center());
    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::ControlModifier, view->visualRect(fixture.model()->index(4, 0)).center());
    OcrPagesFixture::settle();
    QCOMPARE(fixture.state()->getCheckedPages(), std::set<PDFInteger>({ 1, 4 }));
    QVERIFY(fixture.setPages(OcrPagesFixture::portraitPages(7)));
    OcrPagesFixture::settle();
    QCOMPARE(fixture.model()->rowCount(), 7);
    QCOMPARE(fixture.data()->mode, Mode::Selected);
    QCOMPARE(fixture.state()->getCheckedPages(), std::set<PDFInteger>({ 1, 4 }));
    QCOMPARE(fixture.data()->listSelection, std::vector<PDFInteger>({ 1, 4 }));
    QCOMPARE(fixture.part->getSelectedPages(), std::vector<PDFInteger>({ 1, 4 }));
    QVERIFY(fixture.setPages(OcrPagesFixture::portraitPages(3)));
    OcrPagesFixture::settle();
    QCOMPARE(fixture.state()->getCheckedPages(), std::set<PDFInteger>({ 1 }));
    QCOMPARE(fixture.part->getSelectedPages(), std::vector<PDFInteger>({ 1 }));
}

void AppToolOcrPagesTest::checkPagesMenu()
{
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(48));
    QVERIFY(fixture.isExposed);
    pdf::PDFAppOcrPageSelection* selection = fixture.selection();
    using Choice = pdf::PDFAppOcrPageSelection::Choice;

    // Frame 7: the entries, their descriptions; errors and words to review only after the recognition
    selection->setShownPages({ 2, 3 });
    QTest::mouseClick(selection->getCheckPagesButton(), Qt::LeftButton);
    OcrPagesFixture::settle();
    QPointer<pdf::PDFAppToolPanelPopup> panel = selection->getCheckPagesPanel();
    QVERIFY(panel);
    QVERIFY(panel->isVisible());
    const std::vector<std::pair<QString, QString>> entries =
    {
        { QStringLiteral("None"), QStringLiteral("Unchecks all pages") },
        { QStringLiteral("Invert"), QStringLiteral("Checked pages become unchecked and the other way round") },
        { QStringLiteral("Visible pages"), QStringLiteral("Checks only pages 3–4 shown in the document view") },
        { QStringLiteral("Pages without text"), QStringLiteral("Checks only pages without text – found automatically, look the result over") },
        { QStringLiteral("Pages with a text layer from PDF4QT"), QStringLiteral("Checks only pages with a layer written by PDF4QT earlier") },
        { QStringLiteral("Pages with errors"), QStringLiteral("Available after the recognition") },
        { QStringLiteral("Pages with words to review"), QStringLiteral("Available after the recognition") }
    };
    QCOMPARE(panel->getRows().size(), entries.size());
    for (size_t i = 0; i < entries.size(); ++i)
    {
        QCOMPARE(panel->getRows()[i]->getTitle(), entries[i].first);
        QCOMPARE(panel->getRows()[i]->getDescription(), entries[i].second);
        QCOMPARE(panel->getRows()[i]->isEnabled(), i < 5);
    }

    // A choice closes the panel and checks only its pages; Page selection switches to Range (frame 7 note, frame 58)
    QTest::mouseClick(selection->getChoiceRow(Choice::VisiblePages), Qt::LeftButton);
    OcrPagesFixture::settle();
    QVERIFY(!panel || !panel->isVisible());
    QCOMPARE(fixture.state()->getCheckedPages(), std::set<PDFInteger>({ 2, 3 }));
    QCOMPARE(fixture.data()->mode, Mode::Range);
    QCOMPARE(selection->getRangeField()->text(), QStringLiteral("3–4"));
    QCOMPARE(selection->getStatusText(), QStringLiteral("Pages 3 and 4 checked – Page selection switched to Range 3–4"));

    // Invert, None
    selection->applyChoice(Choice::Invert);
    QCOMPARE(fixture.state()->getCheckedPages().size(), size_t(46));
    QCOMPARE(selection->getRangeField()->text(), QStringLiteral("1–2, 5–48"));
    selection->applyChoice(Choice::None);
    QCOMPARE(fixture.state()->getCheckedPages().size(), size_t(0));
    QCOMPARE(selection->getRangeField()->text(), QString());
    QCOMPARE(selection->getStatusLabel()->text(), QStringLiteral("0 checked"));

    // Before the recognition the choices of the results do nothing
    fixture.state()->setCheckedPages({ 1 });
    selection->applyChoice(Choice::WithErrors);
    QCOMPARE(fixture.state()->getCheckedPages(), std::set<PDFInteger>({ 1 }));

    // Without the shown pages of the view: the current page
    selection->setShownPages({});
    fixture.workspace->setCurrentPage(9);
    selection->applyChoice(Choice::VisiblePages);
    QCOMPARE(fixture.state()->getCheckedPages(), std::set<PDFInteger>({ 9 }));
}

void AppToolOcrPagesTest::checkPagesHelperSelections()
{
    // needs RUN: the helper selections are the rules of the page pass (PG08): without text = no own layer and the class
    // Image or Empty; errors = Error or Canceled
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(4));
    QVERIFY(fixture.isExposed);
    pdf::PDFOCRDocumentState* state = fixture.state();
    pdf::PDFOCRPageAnalysis image;
    image.contentClass = pdf::PDFOCRPageContentClass::Image;
    pdf::PDFOCRPageAnalysis text;
    text.contentClass = pdf::PDFOCRPageContentClass::VisibleText;
    QVERIFY(state->setPageAnalysis(state->getRevision(), 0, text));
    QVERIFY(state->setPageAnalysis(state->getRevision(), 1, image));
    QVERIFY(state->setPageAnalysis(state->getRevision(), 2, text));
    QVERIFY(state->setPageAnalysis(state->getRevision(), 3, image));
    fixture.selection()->applyChoice(pdf::PDFAppOcrPageSelection::Choice::WithoutText);
    QCOMPARE(state->getCheckedPages(), std::set<PDFInteger>({ 1, 3 }));
}

void AppToolOcrPagesTest::checkPagesWhileApplying()
{
    // Check Pages is disabled while the apply runs, the check boxes too (frame 86)
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(4));
    QVERIFY(fixture.isExposed);
    pdf::PDFAppOcrPageSelection* selection = fixture.selection();
    QVERIFY(selection->getCheckPagesButton()->isEnabled());

    QVERIFY(fixture.state()->setActivity(pdf::PDFOCRActivity::Applying));
    OcrPagesFixture::settle();
    QVERIFY(!selection->getCheckPagesButton()->isEnabled());
    QVERIFY(!fixture.model()->flags(fixture.model()->index(1, 0)).testFlag(Qt::ItemIsUserCheckable));
    selection->openCheckPages();
    QVERIFY(!selection->getCheckPagesPanel());
    selection->applyChoice(pdf::PDFAppOcrPageSelection::Choice::None);
    QCOMPARE(fixture.state()->getCheckedPages().size(), size_t(4));

    QVERIFY(fixture.state()->setActivity(pdf::PDFOCRActivity::None));
    OcrPagesFixture::settle();
    QVERIFY(selection->getCheckPagesButton()->isEnabled());
}

void AppToolOcrPagesTest::chipsAndFooter()
{
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(10));
    QVERIFY(fixture.isExposed);
    pdf::PDFAppOcrPageSelection* selection = fixture.selection();

    // Before the first result: All 10; no page is skipped, so no "Will be skipped"; no footer
    QCOMPARE(selection->getChip(ListFilter::All)->property("chipCount").toInt(), 10);
    QVERIFY(selection->getChip(ListFilter::All)->isChecked());
    QVERIFY(selection->getChip(ListFilter::Skipped)->isHidden());
    QVERIFY(selection->getChip(ListFilter::Attention)->isHidden());
    QVERIFY(selection->getChip(ListFilter::ToReview)->isHidden());
    QVERIFY(fixture.part->getFooter()->isHidden());

    // Results (frame 55): "10 checked · 2 done"; Attention counts the page without text
    QVERIFY(fixture.setResult(2, pdf::PDFOCRPageState::Done));
    QVERIFY(fixture.setResult(5, pdf::PDFOCRPageState::NoText));
    OcrPagesFixture::settle();
    QCOMPARE(selection->getStatusLabel()->text(), QStringLiteral("10 checked · 2 done"));
    QVERIFY(!selection->getChip(ListFilter::Attention)->isHidden());
    QCOMPARE(selection->getChip(ListFilter::Attention)->property("chipCount").toInt(), 1);

    // The chip filters the list (frame 9) and the footer counts its pages
    QTest::mouseClick(selection->getChip(ListFilter::Attention), Qt::LeftButton);
    OcrPagesFixture::settle();
    QCOMPARE(fixture.data()->listFilter, ListFilter::Attention);
    QCOMPARE(fixture.model()->rowCount(), 1);
    QCOMPARE(fixture.model()->getPageIndex(fixture.model()->index(0, 0)), PDFInteger(5));
    QVERIFY(!fixture.part->getFooter()->isHidden());
    QCOMPARE(fixture.part->getFooter()->text(), QStringLiteral("1 of 10 pages needs attention"));
    QCOMPARE(selection->getStatusText(), QStringLiteral("Attention: 6"));

    // Another page needs attention: the filtered list grows (once per turn of the event loop)
    QVERIFY(fixture.setResult(7, pdf::PDFOCRPageState::NoText));
    OcrPagesFixture::settle();
    QCOMPARE(fixture.model()->rowCount(), 2);
    QCOMPARE(fixture.part->getFooter()->text(), QStringLiteral("2 of 10 pages need attention"));

    // All again
    QTest::mouseClick(selection->getChip(ListFilter::All), Qt::LeftButton);
    OcrPagesFixture::settle();
    QCOMPARE(fixture.model()->rowCount(), 10);
    QVERIFY(fixture.part->getFooter()->isHidden());
    QCOMPARE(selection->getStatusText(), QString());
}

void AppToolOcrPagesTest::chipsOfTheForecast()
{
    // needs RUN: the planner skips a page with visible text (Skip them): "Will be skipped 1", its row says why (frame 0),
    // the chip shows its page (frame 9) and the footer "1 of 3 pages will be skipped"
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(3));
    QVERIFY(fixture.isExposed);
    pdf::PDFOCRDocumentState* state = fixture.state();
    pdf::PDFOCRPageAnalysis text;
    text.contentClass = pdf::PDFOCRPageContentClass::VisibleText;
    pdf::PDFOCRPageAnalysis image;
    image.contentClass = pdf::PDFOCRPageContentClass::Image;
    QVERIFY(state->setPageAnalysis(state->getRevision(), 0, image));
    QVERIFY(state->setPageAnalysis(state->getRevision(), 1, text));
    QVERIFY(state->setPageAnalysis(state->getRevision(), 2, image));
    OcrPagesFixture::settle();

    pdf::PDFAppOcrPageSelection* selection = fixture.selection();
    QVERIFY(!selection->getChip(ListFilter::Skipped)->isHidden());
    QCOMPARE(selection->getChip(ListFilter::Skipped)->property("chipCount").toInt(), 1);
    QCOMPARE(fixture.model()->getRow(1).detail, QStringLiteral("Skipped · visible text"));
    QTest::mouseClick(selection->getChip(ListFilter::Skipped), Qt::LeftButton);
    OcrPagesFixture::settle();
    QCOMPARE(fixture.model()->rowCount(), 1);
    QCOMPARE(fixture.part->getFooter()->text(), QStringLiteral("1 of 3 pages will be skipped"));
    QCOMPARE(selection->getStatusText(), QStringLiteral("Will be skipped: page 2 has visible text"));

    // One planning (W03): the forecast is the kept plan of the workspace, the plan the confirm button starts -
    // its skipped pages are the pages of the chip; an unchecked page is not planned, so nothing forecasts it
    QTest::mouseClick(selection->getChip(ListFilter::All), Qt::LeftButton);
    OcrPagesFixture::settle();
    QCOMPARE(fixture.workspace->getRunPlan().skipCount, 1);
    state->setCheckedPages({ 0, 2 });
    OcrPagesFixture::settle();
    QCOMPARE(fixture.workspace->getRunPlan().skipCount, 0);
    QCOMPARE(fixture.model()->getCounts().skipped, 0);
    QVERIFY(!fixture.model()->getForecast(1));
    QVERIFY(fixture.model()->getChipPages(ListFilter::Skipped).empty());
    QVERIFY(selection->getChip(ListFilter::Skipped)->isHidden());
    state->setCheckedPages({ 0, 1, 2 });
    OcrPagesFixture::settle();
    QCOMPARE(fixture.model()->getChipPages(ListFilter::Skipped), std::vector<PDFInteger>({ 1 }));
    QCOMPARE(fixture.model()->getRow(1).detail, QStringLiteral("Skipped · visible text"));
}

// ------------------------------------------------------------------ the keyboard and the menu of a row

void AppToolOcrPagesTest::keyboardSpaceAndArrows()
{
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(8));
    QVERIFY(fixture.isExposed);
    pdf::PDFListView* view = fixture.view();
    pdf::PDFOCRDocumentState* state = fixture.state();
    view->setFocus();
    view->setCurrentIndex(fixture.model()->index(2, 0));
    OcrPagesFixture::settle();
    QCOMPARE(fixture.workspace->getCurrentPage(), PDFInteger(2));

    // Space toggles the check of the current row
    QTest::keyClick(view, Qt::Key_Space);
    OcrPagesFixture::settle();
    QCOMPARE(state->getCheckedPages().count(2), size_t(0));

    // Down moves the current row, the current page follows from the event loop
    QTest::keyClick(view, Qt::Key_Down);
    OcrPagesFixture::settle();
    QCOMPARE(fixture.workspace->getCurrentPage(), PDFInteger(3));

    // Shift+Down selects two rows; Space gives both the opposite of the current row's check (checked -> unchecked)
    QTest::keyClick(view, Qt::Key_Down, Qt::ShiftModifier);
    OcrPagesFixture::settle();
    QCOMPARE(fixture.part->getSelectedPages(), std::vector<PDFInteger>({ 3, 4 }));
    QTest::keyClick(view, Qt::Key_Space);
    OcrPagesFixture::settle();
    QCOMPARE(state->getCheckedPages(), std::set<PDFInteger>({ 0, 1, 5, 6, 7 }));
    QTest::keyClick(view, Qt::Key_Space);
    OcrPagesFixture::settle();
    QCOMPARE(state->getCheckedPages(), std::set<PDFInteger>({ 0, 1, 3, 4, 5, 6, 7 }));
    QCOMPARE(fixture.selection()->getStatusText(), QStringLiteral("2 pages checked by hand – Range 1–2, 4–8"));

    // Ctrl+Space is the selection of the item view, no check
    QTest::keyClick(view, Qt::Key_Space, Qt::ControlModifier);
    OcrPagesFixture::settle();
    QCOMPARE(state->getCheckedPages(), std::set<PDFInteger>({ 0, 1, 3, 4, 5, 6, 7 }));
}

void AppToolOcrPagesTest::rowMenuEntries()
{
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(5));
    QVERIFY(fixture.isExposed);
    pdf::PDFAppOcrWorkspace* workspace = fixture.workspace;
    pdf::PDFListView* view = fixture.view();

    // Frame 11 without the page exceptions of O4; the start of a recognition is hidden while Recognition is not built
    Q_EMIT view->customContextMenuRequested(view->visualRect(fixture.model()->index(1, 0)).center());
    QPointer<QMenu> menu = workspace->getMenu();
    QVERIFY(menu);
    QStringList texts;
    for (const QAction* action : menu->actions())
    {
        texts << (action->isSeparator() ? QStringLiteral("-") : action->text());
    }
    QCOMPARE(texts, QStringList({ QStringLiteral("Uncheck this page"), QStringLiteral("Check only this page") }));

    // With the feature: "Recognize this page" (no result), "Recognize this page again" (frame 11, a result)
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::Recognition, true);
    fixture.state()->setPageChecked(2, false);
    QVERIFY(fixture.setResult(2, pdf::PDFOCRPageState::Done));
    Q_EMIT view->customContextMenuRequested(view->visualRect(fixture.model()->index(2, 0)).center());
    menu = workspace->getMenu();
    QVERIFY(menu);
    texts.clear();
    for (const QAction* action : menu->actions())
    {
        texts << (action->isSeparator() ? QStringLiteral("-") : action->text());
    }
    QCOMPARE(texts, QStringList({ QStringLiteral("Check this page"), QStringLiteral("Check only this page"), QStringLiteral("-"), QStringLiteral("Recognize this page again") }));
    QVERIFY(menu->actions().constLast()->isEnabled());

    // A page in work: nothing of it can change, nothing starts
    QVERIFY(fixture.state()->setActivity(pdf::PDFOCRActivity::Preparing));
    QVERIFY(fixture.state()->setActivity(pdf::PDFOCRActivity::Recognizing));
    QVERIFY(fixture.state()->setPagesInWork(fixture.state()->getRevision(), { 3 }));
    Q_EMIT view->customContextMenuRequested(view->visualRect(fixture.model()->index(3, 0)).center());
    menu = workspace->getMenu();
    QVERIFY(menu);
    for (const QAction* action : menu->actions())
    {
        QVERIFY2(action->isSeparator() || !action->isEnabled(), qPrintable(action->text()));
    }

    // Another page while the run works: its checks can change, a second run cannot start
    Q_EMIT view->customContextMenuRequested(view->visualRect(fixture.model()->index(0, 0)).center());
    menu = workspace->getMenu();
    QVERIFY(menu);
    QVERIFY(menu->actions().constFirst()->isEnabled());
    QVERIFY(!menu->actions().constLast()->isEnabled());
}

void AppToolOcrPagesTest::rowMenuQueuesItsWork()
{
    // A slot of a menu queues the work that may delete the menu: the checks change from the event loop
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(5));
    QVERIFY(fixture.isExposed);
    pdf::PDFListView* view = fixture.view();
    Q_EMIT view->customContextMenuRequested(view->visualRect(fixture.model()->index(3, 0)).center());
    QPointer<QMenu> menu = fixture.workspace->getMenu();
    QVERIFY(menu);
    QAction* only = menu->findChild<QAction*>(QStringLiteral("ocrPageCheckOnly"));
    QVERIFY(only);
    only->trigger();
    QCOMPARE(fixture.state()->getCheckedPages().size(), size_t(5));

    QCoreApplication::processEvents();
    QCOMPARE(fixture.state()->getCheckedPages(), std::set<PDFInteger>({ 3 }));
    QCOMPARE(fixture.data()->mode, Mode::Range);
    QCOMPARE(fixture.selection()->getRangeField()->text(), QStringLiteral("4"));

    // The menu deleted before its queued work runs: the work still runs (its receiver is the workspace's)
    Q_EMIT view->customContextMenuRequested(view->visualRect(fixture.model()->index(1, 0)).center());
    menu = fixture.workspace->getMenu();
    QVERIFY(menu);
    QAction* toggle = menu->findChild<QAction*>(QStringLiteral("ocrPageToggleCheck"));
    QVERIFY(toggle);
    QCOMPARE(toggle->text(), QStringLiteral("Check this page"));
    toggle->trigger();
    fixture.workspace->closeMenu();
    OcrPagesFixture::settle();
    QVERIFY(!menu);
    QCOMPARE(fixture.state()->getCheckedPages(), std::set<PDFInteger>({ 1, 3 }));
}

void AppToolOcrPagesTest::rowMenuOfSelectedRows()
{
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(6));
    QVERIFY(fixture.isExposed);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::Recognition, true);
    pdf::PDFListView* view = fixture.view();

    // The menu of a selected row acts on all selected rows
    view->selectionModel()->select(QItemSelection(fixture.model()->index(1, 0), fixture.model()->index(3, 0)), QItemSelectionModel::ClearAndSelect);
    OcrPagesFixture::settle();
    Q_EMIT view->customContextMenuRequested(view->visualRect(fixture.model()->index(2, 0)).center());
    QPointer<QMenu> menu = fixture.workspace->getMenu();
    QVERIFY(menu);
    QCOMPARE(menu->findChild<QAction*>(QStringLiteral("ocrPageToggleCheck"))->text(), QStringLiteral("Uncheck the selected pages"));
    QCOMPARE(menu->findChild<QAction*>(QStringLiteral("ocrPageCheckOnly"))->text(), QStringLiteral("Check only the selected pages"));
    QCOMPARE(menu->findChild<QAction*>(QStringLiteral("ocrPageRecognize"))->text(), QStringLiteral("Recognize the 3 selected pages"));
    menu->findChild<QAction*>(QStringLiteral("ocrPageToggleCheck"))->trigger();
    OcrPagesFixture::settle();
    QCOMPARE(fixture.state()->getCheckedPages(), std::set<PDFInteger>({ 0, 4, 5 }));

    // The menu of a row outside of the selection acts on its page only
    Q_EMIT view->customContextMenuRequested(view->visualRect(fixture.model()->index(5, 0)).center());
    menu = fixture.workspace->getMenu();
    QVERIFY(menu);
    QCOMPARE(menu->findChild<QAction*>(QStringLiteral("ocrPageToggleCheck"))->text(), QStringLiteral("Uncheck this page"));
}

void AppToolOcrPagesTest::rowMenuRecognize()
{
    // "Recognize this page": the workspace recognizes exactly this page (PDFAppOcrPageCommands, the one place;
    // PDFAppOcrWorkspace::startRecognition(pages)), the checked pages stay as they are; the start itself is the run of
    // the package RUN
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(4));
    QVERIFY(fixture.isExposed);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::Recognition, true);
    pdf::PDFListView* view = fixture.view();
    Q_EMIT view->customContextMenuRequested(view->visualRect(fixture.model()->index(2, 0)).center());
    QPointer<QMenu> menu = fixture.workspace->getMenu();
    QVERIFY(menu);
    QAction* recognize = menu->findChild<QAction*>(QStringLiteral("ocrPageRecognize"));
    QVERIFY(recognize);
    QCOMPARE(recognize->text(), QStringLiteral("Recognize this page"));
    QVERIFY(recognize->isEnabled());
    const std::set<PDFInteger> checkedPages = fixture.state()->getCheckedPages();
    recognize->trigger();
    OcrPagesFixture::settle();
    QCOMPARE(fixture.state()->getCheckedPages(), checkedPages);
    pdf::PDFAppOcrPageCommands* commands = pdf::PDFAppOcrPageCommands::get(fixture.workspace);
    QVERIFY(commands);

    // The workspace answered the start (no dialog): started, or refused with its reason
    QVERIFY(commands->getLastOutcome().status != pdf::PDFOCRPartStatus::NotBuilt);
    QVERIFY(commands->getLastOutcome().isDone() || !commands->getLastOutcome().reason.isEmpty());
    OcrPagesFixture::settle();

    // Without an engine nothing starts (the entry is disabled)
    pdf::PDFOCREngineRegistry::getInstance()->unregisterFactory(QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER));
    fixture.workspace->updateEngine();
    Q_EMIT view->customContextMenuRequested(view->visualRect(fixture.model()->index(1, 0)).center());
    menu = fixture.workspace->getMenu();
    QVERIFY(menu);
    QVERIFY(!menu->findChild<QAction*>(QStringLiteral("ocrPageRecognize"))->isEnabled());
}

void AppToolOcrPagesTest::moreButtonAndMenuKey()
{
    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(5));
    QVERIFY(fixture.isExposed);
    pdf::PDFListView* view = fixture.view();

    // The "…" button of a row opens the menu of its row (frame 11)
    const QRect rowRect = view->visualRect(fixture.model()->index(3, 0));
    const QPoint morePoint = pdf::PDFAppOcrPageDelegate::getMoreButtonRect(rowRect, Qt::LeftToRight).center().toPoint();
    QTest::mouseMove(view->viewport(), morePoint);
    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, morePoint);
    OcrPagesFixture::settle();
    QPointer<QMenu> menu = fixture.workspace->getMenu();
    QVERIFY(menu);
    menu->findChild<QAction*>(QStringLiteral("ocrPageCheckOnly"))->trigger();
    OcrPagesFixture::settle();
    QCOMPARE(fixture.state()->getCheckedPages(), std::set<PDFInteger>({ 3 }));

    // The menu key opens the menu of the current row
    view->setFocus();
    view->setCurrentIndex(fixture.model()->index(1, 0));
    OcrPagesFixture::settle();
    QContextMenuEvent event(QContextMenuEvent::Keyboard, QPoint(2, 2), view->mapToGlobal(QPoint(2, 2)));
    QApplication::sendEvent(view, &event);
    menu = fixture.workspace->getMenu();
    QVERIFY(menu);
    menu->findChild<QAction*>(QStringLiteral("ocrPageCheckOnly"))->trigger();
    OcrPagesFixture::settle();
    QCOMPARE(fixture.state()->getCheckedPages(), std::set<PDFInteger>({ 1 }));
}

// ------------------------------------------------------------------ the end

void AppToolOcrPagesTest::deletionOrder_data()
{
    QTest::addColumn<QString>("order");
    QTest::newRow("part first") << QStringLiteral("part");
    QTest::newRow("workspace first") << QStringLiteral("workspace");
    QTest::newRow("row menu open, part first") << QStringLiteral("menu-part");
    QTest::newRow("row menu open, workspace first") << QStringLiteral("menu-workspace");
    QTest::newRow("panel open, part first") << QStringLiteral("panel-part");
    QTest::newRow("panel open, workspace first") << QStringLiteral("panel-workspace");
    QTest::newRow("part from its own signal") << QStringLiteral("signal");
}

void AppToolOcrPagesTest::deletionOrder()
{
    QFETCH(QString, order);

    OcrPagesFixture fixture(OcrPagesFixture::portraitPages(6));
    QVERIFY(fixture.isExposed);
    QPointer<pdf::PDFAppOcrPageListPart> part = fixture.part;
    QPointer<pdf::PDFAppOcrPageSelection> selection = part->getSelection();
    QPointer<pdf::PDFAppOcrPageListModel> model = part->getModel();
    QPointer<pdf::PDFAppOcrWorkspace> workspace = fixture.workspace;

    QPointer<QMenu> menu;
    QPointer<pdf::PDFAppToolPanelPopup> panel;
    if (order.startsWith(QLatin1String("menu")))
    {
        Q_EMIT part->getView()->customContextMenuRequested(part->getView()->visualRect(model->index(1, 0)).center());
        menu = workspace->getMenu();
        QVERIFY(menu);
    }
    if (order.startsWith(QLatin1String("panel")))
    {
        selection->openCheckPages();
        panel = selection->getCheckPagesPanel();
        QVERIFY(panel);
    }

    if (order == QLatin1String("signal"))
    {
        // The part is closed from the status of its own selection (a hand change), the rest of the change runs
        QObject::connect(selection.data(), &pdf::PDFAppOcrPageSelection::statusTextChanged, part.data(), [part]() { pdf::PDFDeferredDeletion::retireLater(part.data()); });
        QTest::mouseClick(part->getView()->viewport(), Qt::LeftButton, Qt::NoModifier, fixture.checkBoxPoint(2));
        OcrPagesFixture::settle();
        QVERIFY(!part);
        QCOMPARE(workspace->getState()->getCheckedPages().count(2), size_t(0));
    }
    else if (order.endsWith(QLatin1String("part")))
    {
        // The part goes; the workspace lives on and changes nothing of the part
        pdf::PDFDeferredDeletion::retire(part.data());
        OcrPagesFixture::settle();
        QVERIFY(!part);
        QVERIFY(!selection);
        QVERIFY(!model);
        QVERIFY(!panel);
        workspace->getState()->setCheckedPages({ 1 });
        QCOMPARE(workspace->getState()->getCheckedPages(), std::set<PDFInteger>({ 1 }));
        if (menu)
        {
            // The row menu belongs to the workspace; its entries still act on the state from the event loop
            workspace->getState()->setCheckedPages({ 0 });
            menu->findChild<QAction*>(QStringLiteral("ocrPageCheckOnly"))->trigger();
            OcrPagesFixture::settle();
            QCOMPARE(workspace->getState()->getCheckedPages(), std::set<PDFInteger>({ 1 }));
            workspace->closeMenu();
            OcrPagesFixture::settle();
            QVERIFY(!menu);
        }
    }
    else
    {
        // The workspace goes first: the part keeps its rows and does nothing more
        {
            pdf::PDFDeferredDeletion::SynchronousDeletionScope scope;
            delete workspace.data();
        }
        OcrPagesFixture::settle();
        QVERIFY(!workspace);
        QVERIFY(part);
        QVERIFY(!menu);
        QCOMPARE(model->rowCount(), 6);
        QCOMPARE(model->data(model->index(0, 0), Qt::DisplayRole).toString(), QStringLiteral("Page 1"));
        QVERIFY(!pdf::PDFAppOcrPageSelection::getData(nullptr));
        if (panel)
        {
            // A choice of the open panel changes nothing and opens nothing
            QPointer<pdf::PDFTileRow> row = selection->getChoiceRow(pdf::PDFAppOcrPageSelection::Choice::None);
            QVERIFY(row);
            QTest::mouseClick(row.data(), Qt::LeftButton);
            OcrPagesFixture::settle();
        }
        selection->openCheckPages();
        QCOMPARE(selection->getCheckPagesPanel(), panel.data());
        QTest::keyClick(part->getView(), Qt::Key_Space);
        part->getView()->verticalScrollBar()->setValue(10);
        OcrPagesFixture::settle();
        QVERIFY(model->getVisiblePages().empty() || model->getVisiblePages().size() <= 6);

        pdf::PDFDeferredDeletion::retire(part.data());
        OcrPagesFixture::settle();
        QVERIFY(!part);
        QVERIFY(!panel);
    }
}

void AppToolOcrPagesTest::withoutWorkspace()
{
    // The part, the model and the selection built without a workspace (the contract: every function accepts a null
    // workspace): every public entry and every slot of the view is driven once - neutral answers, nothing happens
    QWidget window;
    QVBoxLayout* layout = new QVBoxLayout(&window);
    QPointer<pdf::PDFAppOcrPageListPart> part = new pdf::PDFAppOcrPageListPart(nullptr, &window);
    layout->addWidget(part);
    window.resize(320, 600);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    OcrPagesFixture::settle();

    pdf::PDFAppOcrPageListModel* model = part->getModel();
    pdf::PDFAppOcrPageSelection* selection = part->getSelection();
    QVERIFY(model);
    QVERIFY(selection);

    // The model: no rows, invalid indices, nothing checkable, nothing to forecast
    QCOMPARE(model->rowCount(), 0);
    QVERIFY(!model->data(model->index(0, 0), Qt::DisplayRole).isValid());
    QVERIFY(!model->setData(model->index(0, 0), int(Qt::Checked), Qt::CheckStateRole));
    QVERIFY(model->flags(model->index(0, 0)) == Qt::ItemFlags());
    QVERIFY(!model->getIndex(0).isValid());
    QCOMPARE(model->getPageIndex(QModelIndex()), PDFInteger(-1));
    QCOMPARE(model->getRow(0).title, QStringLiteral("Page 1"));
    QSignalSpy handSpy(model, &pdf::PDFAppOcrPageListModel::checkedByHand);
    model->setPagesChecked({ 0, 1 }, true);
    QCOMPARE(handSpy.count(), 0);
    QVERIFY(!model->isPageCheckable(0));
    QVERIFY(!model->getForecast(0));
    QVERIFY(model->getChipPages(ListFilter::Skipped).empty());
    model->setListFilter(ListFilter::Attention);
    QCOMPARE(model->rowCount(), 0);
    model->setListFilter(ListFilter::All);
    model->setVisibleRows(0, 5, QSize(40, 52));
    QVERIFY(model->getVisiblePages().empty());
    model->updateFacts();
    QVERIFY(model->getCounts() == pdf::PDFAppOcrPageListModel::Counts());

    // The part: no selected page, the slots of the view do nothing
    QVERIFY(part->getSelectedPages().empty());
    part->commitPendingValues();
    pdf::PDFListView* view = part->getView();
    Q_EMIT view->customContextMenuRequested(QPoint(10, 10));
    Q_EMIT static_cast<pdf::PDFAppOcrPageListView*>(view)->checkToggleRequested();
    Q_EMIT part->getDelegate()->actionTriggered(QModelIndex(), pdf::PDFAppOcrPageDelegate::MoreAction);
    view->selectAll();
    OcrPagesFixture::settle();

    // The selection: no data, every control and every choice does nothing
    QVERIFY(!pdf::PDFAppOcrPageSelection::getData(nullptr));
    selection->setShownPages({ 0 });
    selection->openCheckPages();
    QVERIFY(!selection->getCheckPagesPanel());
    for (const pdf::PDFAppOcrPageSelection::Choice choice : { pdf::PDFAppOcrPageSelection::Choice::None, pdf::PDFAppOcrPageSelection::Choice::Invert,
                                                             pdf::PDFAppOcrPageSelection::Choice::VisiblePages, pdf::PDFAppOcrPageSelection::Choice::WithoutText,
                                                             pdf::PDFAppOcrPageSelection::Choice::WithOwnLayer, pdf::PDFAppOcrPageSelection::Choice::WithErrors,
                                                             pdf::PDFAppOcrPageSelection::Choice::ToReview })
    {
        selection->applyChoice(choice);
    }
    selection->updateListSelection();
    selection->noteHandChange(0, 1, true);
    QVERIFY(selection->getStatusText().isEmpty());
    selection->getModeControl()->setCurrentIndex(int(Mode::Range));
    QTest::keyClicks(selection->getRangeField(), QStringLiteral("2"));
    selection->commitPendingValues();
    Q_EMIT selection->getRangeField()->editingFinished();
    selection->getFilterBox(0)->click();
    for (const ListFilter filter : { ListFilter::All, ListFilter::Skipped, ListFilter::Attention, ListFilter::ToReview })
    {
        selection->getChip(filter)->click();
    }
    QTest::mouseClick(selection->getCheckPagesButton(), Qt::LeftButton);
    OcrPagesFixture::settle();
    QVERIFY(!selection->getCheckPagesPanel());
    QVERIFY(part);
}

QTEST_MAIN(AppToolOcrPagesTest)

#include "tst_apptoolocrpagestest.moc"
