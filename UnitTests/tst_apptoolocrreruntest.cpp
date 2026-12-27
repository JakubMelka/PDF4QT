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

// Recognize Text, stage O3, package RERUN: the application side of the rerun (frames
// convert-ocr-corrections-exist 47, -review-recognize-again 77, -review-compare-line 78,
// -review-nothing-found 79, -review-compare 80) - the texts, the comparison rows, the item of
// "More", the dialogs and the cards with the real rerun of the core over the test engine, the
// comparison of the corrected pages one after another, the deletion order. No row reads a model or a
// file outside of its temporary folder.

#include "appdocumentfixture.h"
#include "testocrengine.h"

#include "pdfappocrcontributions.h"
#include "pdfappocrrerun.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfapptoolpanelparts.h"

#include "pdfcomponentpanels.h"
#include "pdfconstants.h"
#include "pdffluentwidgets.h"
#include "pdfocrruntime.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrengine.h"
#include "pdfocrreviewcursor.h"
#include "pdfocrreviewedits.h"
#include "pdfocrrun.h"
#include "pdfocrsession.h"
#include "pdfstylepainter.h"

#include <QtTest>
#include <QAction>
#include <QMenu>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>
#include <QVBoxLayout>

#include <atomic>
#include <memory>
#include <vector>

using namespace pdf;
using pdftest::AppDocumentFixture;

/// A workspace (with the runtime of the context of \p fixture, or without one), a document, the
/// review page of the tab and the rerun part
class OCRRerunFixture
{
public:
    explicit OCRRerunFixture(PDFAppContext* context, int pageCount)
    {
        workspace = std::make_unique<PDFAppOcrWorkspace>(context, nullptr);
        workspace->setDocument(createDocument(pageCount), 1, QString(), PDFDocumentToolRenderContext());

        // The settings are read again when the first list of the models arrives: the configuration of
        // the test is set after it (bounded by the time limit of the tests)
        if (PDFOCRRuntime* runtime = workspace->getRuntime())
        {
            QElapsedTimer timer;
            timer.start();
            while (!runtime->isModelListReady() && timer.elapsed() < 30000 * AppDocumentFixture::getTimeoutFactor())
            {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            }
            AppDocumentFixture::settle();
        }

        PDFOCRConfiguration configuration = workspace->getState()->getSession()->getConfiguration();
        configuration.engineId = QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER);
        configuration.languages = { QStringLiteral("eng") };
        configuration.workerCount = 1;
        configuration.detectBlankPages = false;
        configuration.dpi = PDFOCRConfiguration::MinimumDpi;
        workspace->getState()->getSession()->setConfiguration(configuration);

        host = std::make_unique<QWidget>();
        page = new QWidget(host.get());
        new QVBoxLayout(page);
        host->show();
        part = PDFAppOcrRerunPart::get(workspace.get());
        part->setReviewPage(page);
    }

    ~OCRRerunFixture()
    {
        host.reset();
        AppDocumentFixture::deleteNow(workspace.release());
        AppDocumentFixture::settle();
    }

    PDFOCRDocumentState* getState() const { return workspace->getState(); }
    PDFOCRSession* getSession() const { return workspace->getState()->getSession(); }
    PDFOCRRerun* getRerun() const { return workspace->getRerun(); }

    static PDFDocumentPointer createDocument(int pageCount)
    {
        PDFDocumentBuilder builder;
        for (int i = 0; i < pageCount; ++i)
        {
            const PDFObjectReference pageReference = builder.appendPage(QRectF(0, 0, 300, 200));
            QByteArray content = QStringLiteral("%1 w 10 10 m 100 100 l S").arg(i + 1).toLatin1();
            PDFDictionaryBuilder contentDictionary;
            contentDictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(content.size()));
            const PDFObjectReference contentReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(contentDictionary), std::move(content))));
            PDFDictionaryBuilder pageDictionary;
            pageDictionary.addEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createReference(contentReference));
            builder.mergeTo(pageReference, PDFObject::createDictionary(std::move(pageDictionary)));
        }
        return PDFDocumentPointer(new PDFDocument(builder.build()));
    }

    /// A result of one line of the words (25 wide, 30 apart)
    static PDFOCRPageResult createResult(PDFInteger pageIndex, const QStringList& texts)
    {
        PDFOCRPageResult result;
        result.pageIndex = pageIndex;
        result.state = PDFOCRPageState::Done;
        result.generation = 1;
        PDFOCRBlock block;
        block.id = result.allocateId();
        PDFOCRLine line;
        line.id = result.allocateId();
        qreal x = 5.0;
        for (const QString& text : texts)
        {
            PDFOCRWord word;
            word.id = result.allocateId();
            word.text = text;
            word.originalText = text;
            word.quad = PDFOCRQuad::fromRect(QRectF(x, 60.0, 25.0, 15.0));
            word.confidence = PDFOCRConfidence::fromRaw(60.0, 0.0, 100.0, PDFOCRConfidenceLevel::Word);
            line.words.push_back(std::move(word));
            x += 30.0;
        }
        line.updateGeometryFromWords();
        block.lines.push_back(std::move(line));
        block.updateGeometryFromLines();
        result.blocks.push_back(std::move(block));
        return result;
    }

    bool setResult(PDFInteger pageIndex, const QStringList& texts)
    {
        return getState()->setPageResult(getState()->getRevision(), createResult(pageIndex, texts));
    }

    int wordId(PDFInteger pageIndex, const QString& text) const
    {
        if (const PDFOCRPageResult* result = getSession()->getPage(pageIndex))
        {
            for (const PDFOCRWord* word : result->getWords())
            {
                if (word->text == text)
                {
                    return word->id;
                }
            }
        }
        return 0;
    }

    QStringList texts(PDFInteger pageIndex) const
    {
        QStringList result;
        if (const PDFOCRPageResult* record = getSession()->getPage(pageIndex))
        {
            for (const PDFOCRWord* word : record->getWords())
            {
                result << word->text;
            }
        }
        return result;
    }

    QWidget* getSlot() const { return page->findChild<QWidget*>(QLatin1String(PDFAppOcrContributions::REVIEW_SLOT_NAME), Qt::FindDirectChildrenOnly); }

    std::unique_ptr<PDFAppOcrWorkspace> workspace;
    std::unique_ptr<QWidget> host;
    QWidget* page = nullptr;
    QPointer<PDFAppOcrRerunPart> part;
};

class AppToolOcrRerunTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();
    void cleanup();

    // The texts and the rows of the frames
    void textsOfTheFrames();
    void comparisonRows();
    void correctionsDialog();
    void compareDialogContent();

    // The item of "More"
    void menuItemOfMore();

    // The flows with the rerun of the core
    void wordRerunThroughTheDialogs();
    void lineRerunNothingFound();
    void stopFromTheCard();
    void refusalsAreShown();
    void comparePagesOneAfterAnother();

    // The fixes after the reviews R11a / R11b (stage O3, FX11a)
    void samePagesSkippedWithoutAQuestion();
    void sameAndChangedPagesMixed();
    void differencesSayTheLostReviews();
    void runningCardInAPanelBuiltAgain();

    // Lifetime
    void deletionOrder_data();
    void deletionOrder();

private:
    static int timeout(int milliseconds = 30000) { return milliseconds * AppDocumentFixture::getTimeoutFactor(); }

    /// The handler of the test engine: the layout SingleWord answers m_wordText, SingleLine
    /// m_lineText (empty: no word); waits for the gate while it is closed (or the stop)
    void setHandler();

    std::shared_ptr<pdftest::TestOcrEngineFactory> m_testEngine;
    QTemporaryDir m_temporaryDirectory;
    std::atomic<bool> m_isGateOpen = { true };
    std::atomic<int> m_entered = { 0 };
    QString m_wordText;
    QString m_lineText;
};

void AppToolOcrRerunTest::initTestCase()
{
    // The model folders of the application are folders of the test (empty: no model is read)
    QVERIFY(m_temporaryDirectory.isValid());
    qputenv("PDF4QT_OCR_USER_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-user")).toUtf8());
    qputenv("PDF4QT_OCR_DATA_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-built-in")).toUtf8());
    m_testEngine = std::make_shared<pdftest::TestOcrEngineFactory>();
}

void AppToolOcrRerunTest::cleanupTestCase()
{
    qunsetenv("PDF4QT_OCR_USER_DIRECTORY");
    qunsetenv("PDF4QT_OCR_DATA_DIRECTORY");
}

void AppToolOcrRerunTest::init()
{
    m_isGateOpen = true;
    m_entered = 0;
    m_wordText = QStringLiteral("developed");
    m_lineText = QStringLiteral("the market developed");
    setHandler();
    PDFOCREngineRegistry::getInstance()->registerFactory(m_testEngine);

    // The tools are registered before the registry is cleared: the context of a row adds no parts, a row has only its own
    pdf::PDFAppToolGUIOcr::registerOcrTools(true);
    PDFAppOcrContributions::clear();
}

void AppToolOcrRerunTest::cleanup()
{
    m_isGateOpen = true;
    PDFOCREngineRegistry::getInstance()->unregisterFactory(QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER));
    PDFAppOcrContributions::clear();
}

void AppToolOcrRerunTest::setHandler()
{
    const QString wordText = m_wordText;
    const QString lineText = m_lineText;
    m_testEngine->setRecognitionDelay(0);
    m_testEngine->setHandler([this, wordText, lineText](const PDFOCRRecognitionInput& input, const PDFOperationControl* control)
    {
        ++m_entered;
        QElapsedTimer timer;
        timer.start();
        while (!m_isGateOpen.load() && !PDFOperationControl::isOperationCanceled(control) && timer.elapsed() < timeout())
        {
            QThread::msleep(2);
        }

        PDFOCRRecognitionOutput output;
        output.imageSize = input.image.size();
        if (PDFOperationControl::isOperationCanceled(control))
        {
            output.canceled = true;
            return output;
        }

        const QString text = input.configuration.layout == PDFOCRLayout::SingleWord ? wordText : lineText;
        const QStringList words = text.split(QChar(' '), Qt::SkipEmptyParts);
        if (!words.isEmpty())
        {
            const QRectF area = input.region.isValid() ? QRectF(input.region) : QRectF(QPointF(0, 0), QSizeF(input.image.size()));
            const qreal width = area.width() / words.size();
            PDFOCRRawBlock block;
            block.rect = area;
            PDFOCRRawLine line;
            line.rect = area;
            line.text = text;
            for (int i = 0; i < words.size(); ++i)
            {
                PDFOCRRawWord word;
                word.text = words[i];
                word.rect = QRectF(area.left() + i * width, area.top(), qMax<qreal>(1.0, width - 1.0), area.height());
                word.rawConfidence = 90.0;
                line.words.push_back(word);
            }
            block.lines.push_back(line);
            output.blocks.push_back(block);
        }
        return output;
    });
}

// -------------------------------------------------------------------------
// The texts and the rows of the frames
// -------------------------------------------------------------------------

void AppToolOcrRerunTest::textsOfTheFrames()
{
    // Frame 77
    QCOMPARE(PDFAppOcrRerunWhatDialog::getTitle(), QStringLiteral("What should be recognized again?"));
    QCOMPARE(PDFAppOcrRerunWhatDialog::getText(2), QStringLiteral("The area of the selected word or of its whole line on page 3 is recognized again with the current settings. The previous text is kept if nothing is found."));

    // Frame 47
    QCOMPARE(PDFAppOcrCorrectionsDialog::getTitle({ 2, 7, 9 }), QStringLiteral("Pages 3, 8 and 10 contain manual corrections"));
    QCOMPARE(PDFAppOcrCorrectionsDialog::getTitle({ 5 }), QStringLiteral("Page 6 contains manual corrections"));
    QCOMPARE(PDFAppOcrCorrectionsDialog::getTitle({ 0, 1, 2, 3, 4, 5 }), QStringLiteral("6 pages contain manual corrections"));
    QCOMPARE(PDFAppOcrCorrectionsDialog::getText(), QStringLiteral("The repeated recognition does not overwrite the corrections automatically. Keep the current results of these pages, or compare the new recognition with the current text after it finishes and decide for every page."));

    // Frame 78
    PDFOCRRerunCandidate line;
    line.target = PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Line, 2, 7 };
    line.blockNumber = 3;
    line.lineNumber = 1;
    line.comparison.changedWords = 1;
    QCOMPARE(PDFAppOcrRerunCompareDialog::getTitle(line), QStringLiteral("Replace line 1 of block 3 with the new recognition?"));
    QCOMPARE(PDFAppOcrRerunCompareDialog::getText(line, 0, 0), QStringLiteral("The line was recognized again. The replacement can be undone."));
    QCOMPARE(PDFAppOcrRerunCompareDialog::getDifferencesText(line.comparison), QStringLiteral("1 word"));

    // Frame 80
    PDFOCRRerunCandidate page;
    page.target = PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Page, 2, 0 };
    page.comparison.changedWords = 3;
    page.comparison.lostCorrections = 1;
    QCOMPARE(PDFAppOcrRerunCompareDialog::getTitle(page), QStringLiteral("Replace the corrected text of page 3?"));
    QCOMPARE(PDFAppOcrRerunCompareDialog::getText(page, 1, 3), QStringLiteral("Page 1 of 3 · The new recognition differs from the current text. The replacement can be undone."));
    QCOMPARE(PDFAppOcrRerunCompareDialog::getDifferencesText(page.comparison), QStringLiteral("3 words · 1 manual correction would be lost"));
    PDFOCRRerunLineDifference difference;
    difference.blockNumber = 3;
    difference.lineNumber = 1;
    QCOMPARE(PDFAppOcrRerunCompareDialog::getLineCaption(difference), QStringLiteral("Block 3, line 1"));
    QVERIFY(PDFAppOcrRerunCompareDialog::getLineCaption(PDFOCRRerunLineDifference()).isEmpty());

    // Frame 79
    PDFOCRRerunCandidate word;
    word.target = PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 2, 5 };
    word.currentText = QStringLiteral("deve1oped");
    QCOMPARE(PDFAppOcrRerunPart::getNothingFoundTitle(), QStringLiteral("No text found in the selected area"));
    QCOMPARE(PDFAppOcrRerunPart::getNothingFoundText(word), QStringLiteral("The previous text of the word “deve1oped” is kept."));
    QCOMPARE(PDFAppOcrRerunPart::getNothingFoundStatus(2), QStringLiteral("Page 3: no text was found in the selected area – the previous result is kept"));

    // Frame 69
    QCOMPARE(PDFAppOcrRerunMenuItem::getText(), QStringLiteral("Recognize again…"));
}

void AppToolOcrRerunTest::comparisonRows()
{
    // Frame 78: "…summarizes how the market [deve1oped] during the…" - four words before, two after
    const QStringList words = { QStringLiteral("This"), QStringLiteral("chapter"), QStringLiteral("summarizes"), QStringLiteral("how"), QStringLiteral("the"),
                                QStringLiteral("market"), QStringLiteral("deve1oped"), QStringLiteral("during"), QStringLiteral("the"), QStringLiteral("reporting"),
                                QStringLiteral("period") };
    std::vector<PDFOCRRerunToken> tokens;
    for (const QString& text : words)
    {
        tokens.push_back(PDFOCRRerunToken{ text, text == QStringLiteral("deve1oped"), false });
    }
    QCOMPARE(PDFAppOcrRerunCompareDialog::getShownRange(tokens), std::make_pair(2, 9));
    QCOMPARE(PDFAppOcrRerunCompareDialog::getLinePlainText(tokens), QStringLiteral("…summarizes how the market deve1oped during the…"));

    // The changed word on the red tint (current) or green tint (new), the colors of the theme
    const QString red = PDFStylePainter::color(PDFThemeColors::AccentRedBg).name();
    const QString green = PDFStylePainter::color(PDFThemeColors::AccentGreenBg).name();
    const QString current = PDFAppOcrRerunCompareDialog::getLineHtml(tokens, false);
    const QString recognized = PDFAppOcrRerunCompareDialog::getLineHtml(tokens, true);
    QVERIFY(current.contains(QStringLiteral("background-color:%1;\">deve1oped<").arg(red)));
    QVERIFY(!current.contains(green));
    QVERIFY(recognized.contains(QStringLiteral("background-color:%1;\">deve1oped<").arg(green)));
    QVERIFY(!current.contains(QStringLiteral("reporting")));
    QCOMPARE(current.count(QStringLiteral("background-color")), 1);

    // A text of the document is escaped; a corrected word is Semi Bold in the accent color
    std::vector<PDFOCRRerunToken> markup = { { QStringLiteral("a<b>&"), true, true } };
    const QString escaped = PDFAppOcrRerunCompareDialog::getLineHtml(markup, false);
    QVERIFY(escaped.contains(QStringLiteral("a&lt;b&gt;&amp;")));
    QVERIFY(!escaped.contains(QStringLiteral("<b>")));
    QVERIFY(escaped.contains(QStringLiteral("font-weight:600;")));
    QVERIFY(escaped.contains(PDFStylePainter::color(PDFThemeColors::AccentBlueIcon).name()));

    // A side without a change shows its first words; a long changed run is cut
    std::vector<PDFOCRRerunToken> unchanged(20, PDFOCRRerunToken{ QStringLiteral("w"), false, false });
    QCOMPARE(PDFAppOcrRerunCompareDialog::getShownRange(unchanged), std::make_pair(0, PDFAppOcrRerunCompareDialog::CONTEXT_BEFORE + PDFAppOcrRerunCompareDialog::CONTEXT_AFTER + 1));
    std::vector<PDFOCRRerunToken> allChanged(500, PDFOCRRerunToken{ QStringLiteral("w"), true, false });
    QCOMPARE(PDFAppOcrRerunCompareDialog::getShownRange(allChanged), std::make_pair(0, PDFAppOcrRerunCompareDialog::MAXIMUM_SHOWN_WORDS));
    QVERIFY(PDFAppOcrRerunCompareDialog::getLinePlainText(allChanged).endsWith(QChar(0x2026)));
}

void AppToolOcrRerunTest::correctionsDialog()
{
    // The pages of a plan skipped for their corrections only
    PDFOCRRunPlan plan;
    auto addPage = [&plan](PDFInteger pageIndex, PDFOCRRunPagePlan::Outcome outcome, PDFOCRRunPagePlan::SkipReason reason)
    {
        PDFOCRRunPagePlan page;
        page.pageIndex = pageIndex;
        page.outcome = outcome;
        page.skipReason = reason;
        plan.pages.push_back(page);
    };
    addPage(9, PDFOCRRunPagePlan::Outcome::Skip, PDFOCRRunPagePlan::SkipReason::ManualCorrections);
    addPage(1, PDFOCRRunPagePlan::Outcome::Recognize, PDFOCRRunPagePlan::SkipReason::None);
    addPage(2, PDFOCRRunPagePlan::Outcome::Skip, PDFOCRRunPagePlan::SkipReason::ManualCorrections);
    addPage(4, PDFOCRRunPagePlan::Outcome::Skip, PDFOCRRunPagePlan::SkipReason::VisibleText);
    QCOMPARE(PDFAppOcrCorrectionsDialog::getCorrectedPages(plan), std::vector<PDFInteger>({ 2, 9 }));

    // The buttons of frame 47 and their answers
    QWidget window;
    for (const int expected : { int(PDFAppOcrCorrectionsDialog::Skip), int(PDFAppOcrCorrectionsDialog::Compare), int(PDFAppOcrCorrectionsDialog::Cancel) })
    {
        std::unique_ptr<PDFAppOcrCorrectionsDialog> dialog = std::make_unique<PDFAppOcrCorrectionsDialog>(std::vector<PDFInteger>({ 2, 7, 9 }), &window);
        QSignalSpy finishedSpy(dialog.get(), &QDialog::finished);
        QCOMPARE(dialog->getSkipButton()->text(), QStringLiteral("Keep Corrections (Skip Pages)"));
        QCOMPARE(dialog->getCompareButton()->text(), QStringLiteral("Recognize and Compare"));
        dialog->open();
        QPushButton* button = expected == PDFAppOcrCorrectionsDialog::Skip ? dialog->getSkipButton()
                              : expected == PDFAppOcrCorrectionsDialog::Compare ? dialog->getCompareButton() : dialog->getCancelButton();
        button->click();
        QCOMPARE(finishedSpy.count(), 1);
        QCOMPARE(finishedSpy.front().front().toInt(), expected);
        AppDocumentFixture::deleteNow(dialog.release());
    }
}

void AppToolOcrRerunTest::compareDialogContent()
{
    // Frame 80: the facts, a caption per line, Current / New, the legend of a lost correction
    PDFOCRRerunCandidate candidate;
    candidate.target = PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Page, 2, 0 };
    candidate.result = PDFOCRRerunCandidate::Result::Found;
    candidate.comparison = PDFOCRRerun::compare({ { QStringLiteral("the"), 3, 1, false }, { QStringLiteral("market"), 3, 1, true }, { QStringLiteral("deve1oped"), 3, 1, false },
                                                  { QStringLiteral("Nordic"), 4, 2, false } },
                                                { QStringLiteral("the"), QStringLiteral("rnarket"), QStringLiteral("developed"), QStringLiteral("Nordlc") });
    QCOMPARE(candidate.comparison.changedWords, 3);

    QWidget window;
    std::unique_ptr<PDFAppOcrRerunCompareDialog> dialog = std::make_unique<PDFAppOcrRerunCompareDialog>(candidate, 1, 3, &window);
    QCOMPARE(dialog->getReplaceButton()->text(), QStringLiteral("Replace"));
    QCOMPARE(dialog->getKeepButton()->text(), QStringLiteral("Keep Current"));
    QVERIFY(dialog->findChild<QWidget*>(QStringLiteral("ocrRerunLegend")));

    QStringList captions;
    for (PDFLabel* label : dialog->findChildren<PDFLabel*>())
    {
        if (label->text().startsWith(QStringLiteral("Block ")))
        {
            captions << label->text();
        }
    }
    QCOMPARE(captions, QStringList({ QStringLiteral("Block 3, line 1"), QStringLiteral("Block 4, line 2") }));
    const QList<PDFLabel*> currentRows = dialog->findChildren<PDFLabel*>(QStringLiteral("ocrRerunCurrent"));
    QCOMPARE(currentRows.size(), qsizetype(2));
    QCOMPARE(currentRows.front()->accessibleDescription(), QStringLiteral("the market deve1oped"));

    // Keep Current is the answer of Esc too
    QSignalSpy finishedSpy(dialog.get(), &QDialog::finished);
    dialog->open();
    dialog->getReplaceButton()->click();
    QCOMPARE(finishedSpy.front().front().toInt(), int(PDFAppOcrRerunCompareDialog::Replace));
    AppDocumentFixture::deleteNow(dialog.release());

    // A word or a line (frame 78): blue, no caption, no legend without a lost correction
    PDFOCRRerunCandidate word;
    word.target = PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, 5 };
    word.currentText = QStringLiteral("deve1oped");
    word.comparison = PDFOCRRerun::compare({ { QStringLiteral("deve1oped"), 1, 1, false } }, { QStringLiteral("developed") });
    std::unique_ptr<PDFAppOcrRerunCompareDialog> wordDialog = std::make_unique<PDFAppOcrRerunCompareDialog>(word, 0, 0, &window);
    QVERIFY(!wordDialog->findChild<QWidget*>(QStringLiteral("ocrRerunLegend")));
    QSignalSpy keepSpy(wordDialog.get(), &QDialog::finished);
    wordDialog->open();
    QTest::keyClick(wordDialog.get(), Qt::Key_Escape);
    QCOMPARE(keepSpy.count(), 1);
    QCOMPARE(keepSpy.front().front().toInt(), int(PDFAppOcrRerunCompareDialog::Keep));
    AppDocumentFixture::deleteNow(wordDialog.release());
}

// -------------------------------------------------------------------------
// The item of "More"
// -------------------------------------------------------------------------

void AppToolOcrRerunTest::menuItemOfMore()
{
    OCRRerunFixture fixture(nullptr, 2);
    QVERIFY(fixture.setResult(0, { QStringLiteral("deve1oped"), QStringLiteral("during") }));
    PDFAppOcrRerunPart::registerPart();
    QCOMPARE(PDFAppOcrContributions::getMoreItems(PDFAppOcrMoreGroup::Word).size(), size_t(1));
    QCOMPARE(PDFAppOcrContributions::getMoreItems(PDFAppOcrMoreGroup::Word).front()->getOrder(), 20);

    // On a word: the item in the group WORD, enabled
    PDFAppOcrMenuTarget target;
    target.pageIndex = 0;
    target.wordId = fixture.wordId(0, QStringLiteral("deve1oped"));
    {
        QMenu menu;
        QCOMPARE(PDFAppOcrContributions::populate(&menu, PDFAppOcrMenuPoint::More, fixture.workspace.get(), target), 1);
        QAction* action = menu.findChild<QAction*>(QStringLiteral("ocrRerunAction"));
        QVERIFY(action);
        QCOMPARE(action->text(), QStringLiteral("Recognize again…"));
        QVERIFY(action->isEnabled());
        QCOMPARE(menu.actions().front()->text(), QStringLiteral("WORD"));
    }

    // The page in work: disabled, the reason is its tooltip
    QVERIFY(fixture.getState()->setPagesInWork(fixture.getState()->getRevision(), { 0 }));
    {
        QMenu menu;
        QCOMPARE(PDFAppOcrContributions::populate(&menu, PDFAppOcrMenuPoint::More, fixture.workspace.get(), target), 1);
        QAction* action = menu.findChild<QAction*>(QStringLiteral("ocrRerunAction"));
        QVERIFY(!action->isEnabled());
        QCOMPARE(action->toolTip(), PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::InWork, 0));
        QVERIFY(menu.toolTipsVisible());
    }
    QVERIFY(fixture.getState()->setPagesInWork(fixture.getState()->getRevision(), {}));

    // A line (no word): no item; the triggered item opens the question of frame 77 from the event loop
    {
        QMenu menu;
        PDFAppOcrMenuTarget lineTarget;
        lineTarget.pageIndex = 0;
        lineTarget.lineId = 2;
        QCOMPARE(PDFAppOcrContributions::populate(&menu, PDFAppOcrMenuPoint::More, fixture.workspace.get(), lineTarget), 0);
    }
    {
        QMenu menu;
        PDFAppOcrContributions::populate(&menu, PDFAppOcrMenuPoint::More, fixture.workspace.get(), target);
        menu.findChild<QAction*>(QStringLiteral("ocrRerunAction"))->trigger();
        QVERIFY(!fixture.part->getDialog());
    }
    QCoreApplication::processEvents();
    PDFAppOcrRerunWhatDialog* question = qobject_cast<PDFAppOcrRerunWhatDialog*>(fixture.part->getDialog());
    QVERIFY(question);
    QVERIFY(question->isVisible());
    question->getCancelButton()->click();
    QVERIFY(!fixture.part->getDialog());
    QVERIFY(!fixture.getRerun()->isRunning());
}

// -------------------------------------------------------------------------
// The flows with the rerun of the core
// -------------------------------------------------------------------------

void AppToolOcrRerunTest::wordRerunThroughTheDialogs()
{
    // Frames 77 -> running card -> 78 -> Replace: the word replaced as one undo step
    AppDocumentFixture app;
    OCRRerunFixture fixture(app.context.get(), 1);
    QVERIFY(fixture.setResult(0, { QStringLiteral("the"), QStringLiteral("market"), QStringLiteral("deve1oped") }));
    m_isGateOpen = false;

    QDialog* question = fixture.part->askRerun(0, fixture.wordId(0, QStringLiteral("deve1oped")));
    QVERIFY(qobject_cast<PDFAppOcrRerunWhatDialog*>(question));
    QSignalSpy readySpy(fixture.getRerun(), &PDFOCRRerun::candidateReady);
    QSignalSpy statusSpy(fixture.part.data(), &PDFAppOcrRerunPart::statusTextChanged);
    qobject_cast<PDFAppOcrRerunWhatDialog*>(question)->getWordButton()->click();

    // Running: the card with Stop in the slot of the review page
    QVERIFY(fixture.getRerun()->isRunning());
    QWidget* card = fixture.part->getCard();
    QVERIFY(card);
    QCOMPARE(card->objectName(), QStringLiteral("ocrRerunRunningCard"));
    QCOMPARE(card->parentWidget(), fixture.getSlot());
    QVERIFY(card->findChild<QPushButton*>(QStringLiteral("ocrRerunStop")));
    QCOMPARE(statusSpy.count(), 1);
    QCOMPARE(fixture.part->getStatusText(), QStringLiteral("Page 1: recognizing the selected area again"));

    m_isGateOpen = true;
    QVERIFY(readySpy.wait(timeout()));

    // Frame 78 for the word
    PDFAppOcrRerunCompareDialog* compare = qobject_cast<PDFAppOcrRerunCompareDialog*>(fixture.part->getDialog());
    QVERIFY(compare);
    QVERIFY(compare->isVisible());
    QCOMPARE(compare->findChild<PDFKeyValueList*>(QStringLiteral("ocrRerunFactList")) != nullptr, true);
    QVERIFY(!fixture.part->getCard());
    QVERIFY(!fixture.getSession()->canUndo());

    compare->getReplaceButton()->click();
    QVERIFY(!fixture.part->getDialog());
    QCOMPARE(fixture.texts(0), QStringList({ QStringLiteral("the"), QStringLiteral("market"), QStringLiteral("developed") }));
    QVERIFY(fixture.getSession()->canUndo());
    QVERIFY(!fixture.getRerun()->hasCandidate());
    AppDocumentFixture::settle();
}

void AppToolOcrRerunTest::lineRerunNothingFound()
{
    // Frame 79: Whole Line, nothing found - the blue card stays until another word is current
    AppDocumentFixture app;
    m_lineText = QString();
    setHandler();
    OCRRerunFixture fixture(app.context.get(), 1);
    QVERIFY(fixture.setResult(0, { QStringLiteral("the"), QStringLiteral("market"), QStringLiteral("deve1oped") }));

    QDialog* question = fixture.part->askRerun(0, fixture.wordId(0, QStringLiteral("market")));
    QSignalSpy readySpy(fixture.getRerun(), &PDFOCRRerun::candidateReady);
    qobject_cast<PDFAppOcrRerunWhatDialog*>(question)->getLineButton()->click();
    QCOMPARE(fixture.getRerun()->getTarget().kind, PDFOCRRerunTarget::Kind::Line);
    QVERIFY(readySpy.wait(timeout()));

    QWidget* card = fixture.part->getCard();
    QVERIFY(card);
    QCOMPARE(card->objectName(), QStringLiteral("ocrRerunNothingFoundCard"));
    PDFAppToolCallout* callout = qobject_cast<PDFAppToolCallout*>(card);
    QVERIFY(callout);
    QCOMPARE(callout->getTitleLabel()->text(), QStringLiteral("No text found in the selected area"));
    QCOMPARE(callout->accessibleDescription(), QStringLiteral("The previous text of the line is kept."));
    QCOMPARE(fixture.part->getStatusText(), PDFAppOcrRerunPart::getNothingFoundStatus(0));
    QVERIFY(!fixture.part->getDialog());
    QCOMPARE(fixture.texts(0), QStringList({ QStringLiteral("the"), QStringLiteral("market"), QStringLiteral("deve1oped") }));

    // Another word: the card goes
    QPointer<QWidget> guard(card);
    QVERIFY(fixture.workspace->getReviewCursor()->setCurrentWord(0, fixture.wordId(0, QStringLiteral("the"))));
    QVERIFY(!fixture.part->getCard());
    AppDocumentFixture::settle();
    QVERIFY(!guard);
}

void AppToolOcrRerunTest::stopFromTheCard()
{
    // Stop of the running card: the rerun ends Canceled, the text stays, no dialog, no card
    AppDocumentFixture app;
    OCRRerunFixture fixture(app.context.get(), 1);
    QVERIFY(fixture.setResult(0, { QStringLiteral("deve1oped") }));
    m_isGateOpen = false;

    QVERIFY(fixture.part->startRerun(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, fixture.wordId(0, QStringLiteral("deve1oped")) }).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
    QSignalSpy readySpy(fixture.getRerun(), &PDFOCRRerun::candidateReady);
    QPushButton* stop = fixture.part->getCard()->findChild<QPushButton*>(QStringLiteral("ocrRerunStop"));
    QVERIFY(stop);
    stop->click();
    QVERIFY(readySpy.count() == 1 || readySpy.wait(timeout()));

    QCOMPARE(fixture.getRerun()->getCandidate().outcome.status, PDFOCRPartStatus::Canceled);
    QVERIFY(!fixture.part->getCard());
    QVERIFY(!fixture.part->getDialog());
    QCOMPARE(fixture.part->getStatusText(), fixture.getRerun()->getCandidate().outcome.reason);
    QCOMPARE(fixture.texts(0), QStringList({ QStringLiteral("deve1oped") }));
    QCOMPARE(fixture.getState()->getActivity(), PDFOCRActivity::None);
    AppDocumentFixture::settle();
}

void AppToolOcrRerunTest::refusalsAreShown()
{
    // Without a runtime the rerun of a word is refused: nothing runs, no card; a page that cannot be
    // edited opens no question
    OCRRerunFixture fixture(nullptr, 2);
    QVERIFY(fixture.setResult(0, { QStringLiteral("deve1oped") }));
    const PDFOCRPartOutcome outcome = fixture.part->startRerun(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, fixture.wordId(0, QStringLiteral("deve1oped")) });
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QVERIFY(!outcome.reason.isEmpty());
    QVERIFY(!fixture.part->getCard());
    QVERIFY(!fixture.getRerun()->isRunning());

    QVERIFY(!fixture.part->askRerun(1, 1));
    QVERIFY(!fixture.part->getDialog());
    QVERIFY(fixture.getState()->setPagesInWork(fixture.getState()->getRevision(), { 0 }));
    QVERIFY(!fixture.part->askRerun(0, fixture.wordId(0, QStringLiteral("deve1oped"))));
}

void AppToolOcrRerunTest::comparePagesOneAfterAnother()
{
    // Frame 80: three corrected pages with a new recognition of the run; page 2 is in work (refused,
    // its candidate stays), pages 1 and 3 are decided one after another, compareFinished once
    OCRRerunFixture fixture(nullptr, 3);
    for (PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        QVERIFY(fixture.setResult(pageIndex, { QStringLiteral("the"), QStringLiteral("market"), QStringLiteral("deve1oped") }));
    }
    PDFOCRRunData* runData = fixture.getState()->getRevisionData<PDFOCRRunData>(fixture.getState()->getRevision());
    for (PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        runData->candidates[pageIndex] = OCRRerunFixture::createResult(pageIndex, { QStringLiteral("the"), QStringLiteral("market"), QStringLiteral("developed") });
    }
    QVERIFY(fixture.getState()->setPagesInWork(fixture.getState()->getRevision(), { 1 }));

    QSignalSpy finishedSpy(fixture.part.data(), &PDFAppOcrRerunPart::compareFinished);
    QCOMPARE(fixture.part->startCompare(), 3);
    QVERIFY(fixture.part->isComparing());
    QCOMPARE(fixture.part->getCompareTotal(), 3);
    QVERIFY(!fixture.part->getDialog());

    // Page 1 of 3 from the event loop
    QTRY_VERIFY_WITH_TIMEOUT(fixture.part->getDialog(), timeout());
    PDFAppOcrRerunCompareDialog* first = qobject_cast<PDFAppOcrRerunCompareDialog*>(fixture.part->getDialog());
    QVERIFY(first);
    QCOMPARE(first->getTitle(fixture.getRerun()->getCandidate()), QStringLiteral("Replace the corrected text of page 1?"));
    QCOMPARE(fixture.part->getComparePosition(), 1);
    first->getReplaceButton()->click();
    QCOMPARE(fixture.texts(0), QStringList({ QStringLiteral("the"), QStringLiteral("market"), QStringLiteral("developed") }));

    // Page 2 refused (in work), page 3 of 3
    QTRY_VERIFY_WITH_TIMEOUT(fixture.part->getDialog(), timeout());
    QCOMPARE(fixture.part->getComparePosition(), 3);
    QCOMPARE(fixture.getRerun()->getCandidate().target.pageIndex, PDFInteger(2));
    qobject_cast<PDFAppOcrRerunCompareDialog*>(fixture.part->getDialog())->getKeepButton()->click();
    QCOMPARE(fixture.texts(2), QStringList({ QStringLiteral("the"), QStringLiteral("market"), QStringLiteral("deve1oped") }));

    QCOMPARE(finishedSpy.count(), 1);
    QVERIFY(!fixture.part->isComparing());
    QCOMPARE(fixture.getRerun()->getComparePages(), std::vector<PDFInteger>({ 1 }));
    QCOMPARE(fixture.getSession()->getUndoPages(), std::vector<PDFInteger>({ 0 }));

    // Nothing waits any more beside the refused page: a new comparison starts with it
    QVERIFY(fixture.getState()->setPagesInWork(fixture.getState()->getRevision(), {}));
    QCOMPARE(fixture.part->startCompare(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(fixture.part->getDialog(), timeout());
    QCOMPARE(fixture.part->startCompare(), 0);
    qobject_cast<PDFAppOcrRerunCompareDialog*>(fixture.part->getDialog())->getKeepButton()->click();
    QCOMPARE(finishedSpy.count(), 2);
    QVERIFY(fixture.getRerun()->getComparePages().empty());
}

// -------------------------------------------------------------------------
// The fixes after the reviews R11a / R11b (stage O3, FX11a)
// -------------------------------------------------------------------------

void AppToolOcrRerunTest::samePagesSkippedWithoutAQuestion()
{
    // B1 (owner 2026-12-18): a corrected page whose new recognition is the same text is skipped without a question -
    // its candidate dropped, nothing replaced, no undo step; every page the same: no dialog at all, the status says it
    OCRRerunFixture fixture(nullptr, 2);
    PDFOCRRunData* runData = fixture.getState()->getRevisionData<PDFOCRRunData>(fixture.getState()->getRevision());
    for (PDFInteger pageIndex = 0; pageIndex < 2; ++pageIndex)
    {
        QVERIFY(fixture.setResult(pageIndex, { QStringLiteral("the"), QStringLiteral("market") }));
        runData->candidates[pageIndex] = OCRRerunFixture::createResult(pageIndex, { QStringLiteral("the"), QStringLiteral("market") });
    }

    QSignalSpy finishedSpy(fixture.part.data(), &PDFAppOcrRerunPart::compareFinished);
    QCOMPARE(fixture.part->startCompare(), 0);
    AppDocumentFixture::settle();
    QVERIFY(!fixture.part->getDialog());
    QVERIFY(!fixture.part->isComparing());
    QCOMPARE(finishedSpy.count(), 1);
    QCOMPARE(fixture.part->getSameTextPageCount(), 2);
    QCOMPARE(fixture.part->getStatusText(), QStringLiteral("2 pages were recognized with the same text"));
    QVERIFY(fixture.getRerun()->getComparePages().empty());
    QVERIFY(!fixture.getSession()->canUndo());
    QCOMPARE(fixture.texts(0), QStringList({ QStringLiteral("the"), QStringLiteral("market") }));
}

void AppToolOcrRerunTest::sameAndChangedPagesMixed()
{
    // B1: pages 1 and 3 the same, page 2 changed - only page 2 is asked, as "Page 1 of 1"; the end of the sequence says
    // the two skipped pages
    OCRRerunFixture fixture(nullptr, 3);
    PDFOCRRunData* runData = fixture.getState()->getRevisionData<PDFOCRRunData>(fixture.getState()->getRevision());
    for (PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        QVERIFY(fixture.setResult(pageIndex, { QStringLiteral("the"), QStringLiteral("market") }));
        runData->candidates[pageIndex] = OCRRerunFixture::createResult(pageIndex, { QStringLiteral("the"), pageIndex == 1 ? QStringLiteral("rnarket") : QStringLiteral("market") });
    }

    // A confirmed word of a page with the same text is review work the replacement would lose: that page is asked
    // too - here not: the pages have no decided word
    QSignalSpy finishedSpy(fixture.part.data(), &PDFAppOcrRerunPart::compareFinished);
    QCOMPARE(fixture.part->startCompare(), 1);
    QCOMPARE(fixture.part->getCompareTotal(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(fixture.part->getDialog(), timeout());
    QCOMPARE(fixture.part->getComparePosition(), 1);
    QCOMPARE(fixture.getRerun()->getCandidate().target.pageIndex, PDFInteger(1));
    QVERIFY(PDFAppOcrRerunCompareDialog::getText(fixture.getRerun()->getCandidate(), 1, 1).startsWith(QStringLiteral("Page 1 of 1 · ")));
    qobject_cast<PDFAppOcrRerunCompareDialog*>(fixture.part->getDialog())->getKeepButton()->click();
    QCOMPARE(finishedSpy.count(), 1);
    QCOMPARE(fixture.part->getStatusText(), QStringLiteral("2 pages were recognized with the same text"));
    QVERIFY(fixture.getRerun()->getComparePages().empty());
    QVERIFY(!fixture.getSession()->canUndo());

    // A page with the same text and a confirmed word is no same text: it is asked
    QVERIFY(fixture.getSession()->setWordReviewState(0, fixture.wordId(0, QStringLiteral("market")), PDFOCRReviewState::Confirmed));
    runData = fixture.getState()->getRevisionData<PDFOCRRunData>(fixture.getState()->getRevision());
    runData->candidates[0] = OCRRerunFixture::createResult(0, { QStringLiteral("the"), QStringLiteral("market") });
    QCOMPARE(fixture.part->startCompare(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(fixture.part->getDialog(), timeout());
    QCOMPARE(fixture.getRerun()->getCandidate().comparison.lostReviews, 1);
    qobject_cast<PDFAppOcrRerunCompareDialog*>(fixture.part->getDialog())->getKeepButton()->click();
}

void AppToolOcrRerunTest::differencesSayTheLostReviews()
{
    // R11a-7: the facts of frame 80 name the decided words whose review the replacement drops
    PDFOCRRerunComparison comparison;
    QCOMPARE(PDFAppOcrRerunCompareDialog::getDifferencesText(comparison), QStringLiteral("None"));
    comparison.lostReviews = 12;
    QCOMPARE(PDFAppOcrRerunCompareDialog::getDifferencesText(comparison), QStringLiteral("None · 12 reviewed words would be reviewed again"));
    comparison.changedWords = 3;
    comparison.lostCorrections = 1;
    QCOMPARE(PDFAppOcrRerunCompareDialog::getDifferencesText(comparison), QStringLiteral("3 words · 1 manual correction would be lost · 12 reviewed words would be reviewed again"));
}

void AppToolOcrRerunTest::runningCardInAPanelBuiltAgain()
{
    // R11b-17: the panel built again (a change of the language) while a rerun of a word runs: the new tab Review gets
    // the running card with its Stop again, and the Stop works
    AppDocumentFixture app;
    OCRRerunFixture fixture(app.context.get(), 1);
    QVERIFY(fixture.setResult(0, { QStringLiteral("deve1oped") }));
    m_isGateOpen = false;
    QVERIFY(fixture.part->startRerun(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, fixture.wordId(0, QStringLiteral("deve1oped")) }).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
    QVERIFY(fixture.part->getCard());

    // The old page goes, a new one comes
    AppDocumentFixture::deleteNow(fixture.page);
    fixture.page = new QWidget(fixture.host.get());
    new QVBoxLayout(fixture.page);
    PDFAppOcrToolParts parts;
    parts.workspace = fixture.workspace.get();
    parts.reviewPage = fixture.page;
    PDFAppOcrRerunTool().attachPanel(parts);

    QWidget* card = fixture.part->getCard();
    QVERIFY(card);
    QCOMPARE(card->objectName(), QStringLiteral("ocrRerunRunningCard"));
    QCOMPARE(card->parentWidget(), fixture.getSlot());
    QPushButton* stop = card->findChild<QPushButton*>(QStringLiteral("ocrRerunStop"));
    QVERIFY(stop);
    QSignalSpy readySpy(fixture.getRerun(), &PDFOCRRerun::candidateReady);
    stop->click();
    QVERIFY(readySpy.count() == 1 || readySpy.wait(timeout()));
    QCOMPARE(fixture.getRerun()->getCandidate().outcome.status, PDFOCRPartStatus::Canceled);
    AppDocumentFixture::settle();
}

// -------------------------------------------------------------------------
// Lifetime
// -------------------------------------------------------------------------

void AppToolOcrRerunTest::deletionOrder_data()
{
    QTest::addColumn<int>("order");
    QTest::newRow("part retired") << 0;
    QTest::newRow("review page deleted") << 1;
    QTest::newRow("workspace deleted") << 2;
    QTest::newRow("workspace shut down") << 3;
}

void AppToolOcrRerunTest::deletionOrder()
{
    // With an open question and a card in the slot: each order ends without an answer reaching
    // anything and without the rerun running on
    QFETCH(int, order);
    std::unique_ptr<OCRRerunFixture> fixture = std::make_unique<OCRRerunFixture>(nullptr, 2);
    QVERIFY(fixture->setResult(0, { QStringLiteral("deve1oped") }));
    PDFOCRRunData* runData = fixture->getState()->getRevisionData<PDFOCRRunData>(fixture->getState()->getRevision());
    runData->candidates[0] = OCRRerunFixture::createResult(0, QStringList());
    QCOMPARE(fixture->part->startCompare(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(fixture->part->getCard(), timeout());
    QPointer<QWidget> card(fixture->part->getCard());
    QPointer<QDialog> question(fixture->part->askRerun(0, fixture->wordId(0, QStringLiteral("deve1oped"))));
    QVERIFY(question);
    QPointer<PDFAppOcrRerunPart> part(fixture->part);

    switch (order)
    {
        case 0:
            PDFDeferredDeletion::retire(part.data());
            break;
        case 1:
            AppDocumentFixture::deleteNow(fixture->page);
            fixture->page = nullptr;
            break;
        case 2:
            AppDocumentFixture::deleteNow(fixture->workspace.release());
            break;
        case 3:
            fixture->workspace->shutDown();
            break;
        default:
            break;
    }
    AppDocumentFixture::settle();

    switch (order)
    {
        case 0:
        case 2:
            // The question belongs to the part: it goes with it, unanswered
            QVERIFY(!question || !question->isVisible());
            break;

        case 1:
            // The card belongs to the review page; the question stays and its answer finds the part
            QVERIFY(!card);
            QVERIFY(question && question->isVisible());
            question->close();
            AppDocumentFixture::settle();
            QVERIFY(!fixture->getRerun()->isRunning());
            break;

        case 3:
            // After the end of the workspace an answer starts nothing
            QVERIFY(question);
            qobject_cast<PDFAppOcrRerunWhatDialog*>(question.data())->getWordButton()->click();
            AppDocumentFixture::settle();
            QVERIFY(!fixture->getRerun()->isRunning());
            QVERIFY(!fixture->part->getCard() || fixture->part->getCard()->objectName() != QStringLiteral("ocrRerunRunningCard"));
            break;

        default:
            break;
    }
    fixture.reset();
    AppDocumentFixture::settle();
    QVERIFY(!part);
    QVERIFY(!question);
}

QTEST_MAIN(AppToolOcrRerunTest)

#include "tst_apptoolocrreruntest.moc"
