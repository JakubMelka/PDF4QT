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

// Recognize Text, stage O3: the contracts of the review - the guard of an edit and the special
// edits (PDFOCRReviewEdits), the cursor of the review with its order, counts and commands
// (PDFOCRReviewCursor), the rules against an apply, a run and a new revision, and the points of
// the page the packages of the review stand on (the workspace, the menu "More", the slot of the
// review page). The rows build their documents and results by hand: no engine, no file.

#include "pdfappocrcontributions.h"
#include "pdfappocrpagelist.h"
#include "pdfappocrworkspace.h"

#include "pdfconstants.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfocrapplyplan.h"
#include "pdfocrconfiguration.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrenvironment.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrreplacejob.h"
#include "pdfocrrerun.h"
#include "pdfocrreviewcursor.h"
#include "pdfocrreviewedits.h"
#include "pdfocrsession.h"

#include <QtTest>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QLabel>
#include <QMenu>
#include <QPointer>
#include <QThread>
#include <QVBoxLayout>

#include <memory>
#include <set>
#include <utility>
#include <vector>

using namespace pdf;

/// A word of a hand-made result: its text, its score (negative = no score) and what the dictionary
/// of the model said (1 = found, 0 = not found, -1 = nothing)
struct OCRReviewWordSpec
{
    QString text;
    double score = 95.0;
    int dictionary = 1;
};

using OCRReviewLines = std::vector<std::vector<OCRReviewWordSpec>>;

/// An item of a menu for the rows of "More": one action with its text; \p isWordOnly items apply
/// only to a word
class OCRReviewMenuItem : public PDFAppOcrMenuContribution
{
public:
    explicit OCRReviewMenuItem(int order, QString text, bool isWordOnly) : m_order(order), m_text(std::move(text)), m_isWordOnly(isWordOnly) { }

    virtual int getOrder() const override { return m_order; }

    virtual int populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const override
    {
        Q_UNUSED(workspace);
        if (m_isWordOnly && target.wordId <= 0)
        {
            return 0;
        }
        menu->addAction(m_text);
        return 1;
    }

private:
    int m_order = 0;
    QString m_text;
    bool m_isWordOnly = false;
};

class OCRReviewTest : public QObject
{
    Q_OBJECT

private slots:
    void cleanup();

    // The additions to the session
    void sessionStepPagesAndOriginalText();

    // The guard
    void guardReasons();
    void guardAcrossARevision();
    void guardTexts();

    // The special edits
    void textLineOnAPageWithAResult();
    void textLineOnAPageWithoutAResult();
    void textLineRefusals();
    void userWordAdded();
    void userWordOfAWord();
    void copyPermission();

    // Undo and redo
    void undoRedoGuard();
    void undoAcrossARevision();
    void undoOfAParkedResult();

    // The applied results
    void editsMakeResultsUnapplied();

    // The cursor: the rule, the counts, the order
    void toReviewRule();
    void filterCounts();
    void orderOfTheReview();
    void currentWord();
    void filterIsOnlyAView();
    void criteriaChange();
    void reviewChangedOncePerTurn();
    void twoThousandPages();
    void loadedTextLayer();

    // The commands
    void commandConfirmAndNext();
    void commandTypedText();
    void commandTypedLine();
    void commandNotTextAndRestore();
    void commandSkipAndPrevious();
    void commandRefusedByTheGuard();
    void reviewComplete();

    // The cursor follows the state
    void cursorFollowsMergeAndSplit();
    void cursorFollowsRemovals();
    void cursorFollowsRerun();
    void cursorAfterAnotherResult();
    void cursorAcrossRevisions();
    void cursorAfterSwappedPages();

    // The points of the page
    void workspaceHoldsTheReview();
    void moreMenuGroups();
    void reviewSlot();

    // The fixes after the reviews R11a / R11b (stage O3, FX11a)
    void undoAcrossTheOwnApply();
    void forecastCountsByTheCursor();
    void forecastKeptBetweenChanges();
    void undoHistoryByteBudget();
    void lineAboveTheAlignBound();
    void replaceAllCountsWhatItReplaces();
    void restoreOriginalOfAModifiedWord();

    // Stage O7: Replace All off the GUI thread (the contract P1 - P8 of pdfocrreplacejob.h)
    void pageRecordsReplacedAsOneStep();
    void preparedRecordsAreMoved();
    void replacementAlignable();
    void replaceJobReplacesAsTheSession_data();
    void replaceJobReplacesAsTheSession();
    void replaceJobWindowsAndProgress();
    void replaceJobEditMeanwhile();
    void replaceJobStopped();
    void replaceJobEndsWithTheRevision();
    void replaceJobLongLineLeftOut();
    void replaceJobRefusals();
    void replaceJobDeletedByItsReceivers();

private:
    /// A document of pages with one small content stream each; equal seeds give equal pages
    static PDFDocumentPointer createDocument(const std::vector<int>& pageSeeds);

    /// A document of \p count empty pages
    static PDFDocumentPointer createEmptyDocument(int count);

    static PDFOCRRevisionEnvironmentPointer createEnvironment(const PDFDocumentPointer& document);

    /// The state holds the document with the facts read from it
    static void setUp(PDFOCRDocumentState* state, const PDFDocumentPointer& document);

    /// A result Done (NoText without a line) of the page: ONE block with the lines; the ids are
    /// given in the reading order from 1 (the block, then each line followed by its words)
    static PDFOCRPageResult createResult(PDFInteger pageIndex, const OCRReviewLines& lines, const QByteArray& fingerprint = QByteArrayLiteral("fingerprint"));

    static bool setResult(PDFOCRDocumentState* state, PDFOCRPageResult result);

    /// The two lines of the sample page:
    ///   This 97 · chapter 95 · summarizes 78 · deve1oped 61 (not in the dictionary) · during 94
    ///   % (no score) · Nordic 95 (not in the dictionary) · rnarket 90 (not in the dictionary) · x 50 · fifty 70
    static OCRReviewLines getSampleLines();

    /// The id of the first word of the page with the text (0 = none)
    static int wordId(const PDFOCRDocumentState* state, PDFInteger pageIndex, const QString& text);
    static const PDFOCRWord* word(const PDFOCRDocumentState* state, PDFInteger pageIndex, int id);

    /// The texts of the words of the page in the reading order
    static QStringList wordTexts(const PDFOCRDocumentState* state, PDFInteger pageIndex);

    /// The text of the current word of the cursor ("" without one)
    static QString currentText(const PDFOCRDocumentState* state, const PDFOCRReviewCursor& cursor);

    static QString menuTexts(const QMenu* menu);

    /// The request of the pages 0 to \p pageCount - 1
    static PDFOCRReplaceRequest createReplaceRequest(int pageCount, const QString& text, const QString& replacement);

    /// A line of the words of the text
    static std::vector<OCRReviewWordSpec> createLine(const QString& text);

    /// The limit of a wait for a work in milliseconds, scaled by PDF4QT_TEST_TIMEOUT_FACTOR
    static int getTimeLimit() { return 10000 * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR")); }

    /// Waits WITHOUT the event loop until the work of the window in work has computed its pages (false: the scaled timeout)
    static bool waitForPages(const PDFOCRReplaceJob& job, int pages);
};

void OCRReviewTest::cleanup()
{
    PDFAppOcrContributions::clear();
}

PDFDocumentPointer OCRReviewTest::createDocument(const std::vector<int>& pageSeeds)
{
    PDFDocumentBuilder builder;
    for (const int seed : pageSeeds)
    {
        const PDFObjectReference pageReference = builder.appendPage(QRectF(0, 0, 600, 800));

        // The content of the page differs by the seed (a line of another width)
        QByteArray content = QStringLiteral("%1 w 10 10 m 100 100 l S").arg(seed).toLatin1();
        PDFDictionaryBuilder contentDictionary;
        contentDictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(content.size()));
        const PDFObjectReference contentReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(contentDictionary), std::move(content))));

        PDFDictionaryBuilder page;
        page.addEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createReference(contentReference));
        builder.mergeTo(pageReference, PDFObject::createDictionary(std::move(page)));
    }
    return PDFDocumentPointer(new PDFDocument(builder.build()));
}

PDFDocumentPointer OCRReviewTest::createEmptyDocument(int count)
{
    PDFDocumentBuilder builder;
    for (int i = 0; i < count; ++i)
    {
        builder.appendPage(QRectF(0, 0, 600, 800));
    }
    return PDFDocumentPointer(new PDFDocument(builder.build()));
}

PDFOCRRevisionEnvironmentPointer OCRReviewTest::createEnvironment(const PDFDocumentPointer& document)
{
    PDFOCRRevisionSettings settings;
    settings.document = document;
    return PDFOCRRevisionEnvironment::create(settings);
}

void OCRReviewTest::setUp(PDFOCRDocumentState* state, const PDFDocumentPointer& document)
{
    state->setRevision(createEnvironment(document), PDFOCRDocumentFacts::create(document.data(), QString()));
}

PDFOCRPageResult OCRReviewTest::createResult(PDFInteger pageIndex, const OCRReviewLines& lines, const QByteArray& fingerprint)
{
    PDFOCRPageResult result;
    result.pageIndex = pageIndex;
    result.state = lines.empty() ? PDFOCRPageState::NoText : PDFOCRPageState::Done;
    result.pageFingerprint = fingerprint;
    result.provenance.engineId = QStringLiteral("test");
    result.generation = 1;

    if (lines.empty())
    {
        return result;
    }

    PDFOCRBlock block;
    block.id = result.allocateId();
    qreal y = 700.0;
    for (const std::vector<OCRReviewWordSpec>& specs : lines)
    {
        PDFOCRLine line;
        line.id = result.allocateId();
        qreal x = 20.0;
        for (const OCRReviewWordSpec& spec : specs)
        {
            PDFOCRWord word;
            word.id = result.allocateId();
            word.text = spec.text;
            word.originalText = spec.text;
            word.quad = PDFOCRQuad::fromRect(QRectF(x, y, 40.0, 12.0));
            word.confidence = spec.score < 0.0 ? PDFOCRConfidence::unknown() : PDFOCRConfidence::fromRaw(spec.score, 0.0, 100.0, PDFOCRConfidenceLevel::Word);
            if (spec.dictionary >= 0)
            {
                word.inDictionary = spec.dictionary > 0;
            }
            line.words.push_back(std::move(word));
            x += 50.0;
        }
        line.updateGeometryFromWords();
        block.lines.push_back(std::move(line));
        y -= 30.0;
    }
    block.updateGeometryFromLines();
    result.blocks.push_back(std::move(block));
    return result;
}

bool OCRReviewTest::setResult(PDFOCRDocumentState* state, PDFOCRPageResult result)
{
    return state->setPageResult(state->getRevision(), std::move(result));
}

OCRReviewLines OCRReviewTest::getSampleLines()
{
    return {
        { { QStringLiteral("This"), 97.0, 1 }, { QStringLiteral("chapter"), 95.0, 1 }, { QStringLiteral("summarizes"), 78.0, 1 },
          { QStringLiteral("deve1oped"), 61.0, 0 }, { QStringLiteral("during"), 94.0, 1 } },
        { { QStringLiteral("%"), -1.0, -1 }, { QStringLiteral("Nordic"), 95.0, 0 }, { QStringLiteral("rnarket"), 90.0, 0 },
          { QStringLiteral("x"), 50.0, 1 }, { QStringLiteral("fifty"), 70.0, 1 } }
    };
}

int OCRReviewTest::wordId(const PDFOCRDocumentState* state, PDFInteger pageIndex, const QString& text)
{
    const PDFOCRPageResult* page = state->getSession()->getPage(pageIndex);
    if (!page)
    {
        return 0;
    }

    for (const PDFOCRWord* word : page->getWords())
    {
        if (word->text == text)
        {
            return word->id;
        }
    }
    return 0;
}

const PDFOCRWord* OCRReviewTest::word(const PDFOCRDocumentState* state, PDFInteger pageIndex, int id)
{
    const PDFOCRPageResult* page = state->getSession()->getPage(pageIndex);
    return page ? page->findWord(id) : nullptr;
}

QStringList OCRReviewTest::wordTexts(const PDFOCRDocumentState* state, PDFInteger pageIndex)
{
    QStringList texts;
    if (const PDFOCRPageResult* page = state->getSession()->getPage(pageIndex))
    {
        for (const PDFOCRWord* word : page->getWords())
        {
            texts << word->text;
        }
    }
    return texts;
}

QString OCRReviewTest::currentText(const PDFOCRDocumentState* state, const PDFOCRReviewCursor& cursor)
{
    const PDFOCRWord* current = word(state, cursor.getCurrentWord().pageIndex, cursor.getCurrentWord().wordId);
    return current ? current->text : QString();
}

QString OCRReviewTest::menuTexts(const QMenu* menu)
{
    // The captions in brackets, the items plain
    QStringList texts;
    for (const QAction* action : menu->actions())
    {
        texts << (action->isSeparator() ? QStringLiteral("[%1]").arg(action->text()) : action->text());
    }
    return texts.join(QLatin1String(" | "));
}

// -------------------------------------------------------------------------
// The additions to the session
// -------------------------------------------------------------------------

void OCRReviewTest::sessionStepPagesAndOriginalText()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(3));
    QVERIFY(setResult(&state, createResult(0, { { { QStringLiteral("alpha") }, { QStringLiteral("beta") } } })));
    QVERIFY(setResult(&state, createResult(2, { { { QStringLiteral("alpha") }, { QStringLiteral("gamma") } } })));
    PDFOCRSession* session = state.getSession();

    // No step: no pages
    QVERIFY(session->getUndoPages().empty());
    QVERIFY(session->getRedoPages().empty());

    // A step of one page, then a step of two pages (a replacement in both)
    QVERIFY(session->setWordText(2, wordId(&state, 2, QStringLiteral("gamma")), QStringLiteral("delta")));
    QCOMPARE(session->getUndoPages(), std::vector<PDFInteger>({ 2 }));
    QCOMPARE(session->replaceAll({ 2, 0 }, QStringLiteral("alpha"), QStringLiteral("omega"), PDFOCRSession::FindOptions()), 2);
    QCOMPARE(session->getUndoPages(), std::vector<PDFInteger>({ 0, 2 }));
    QVERIFY(session->getRedoPages().empty());

    session->undo();
    QCOMPARE(session->getUndoPages(), std::vector<PDFInteger>({ 2 }));
    QCOMPARE(session->getRedoPages(), std::vector<PDFInteger>({ 0, 2 }));

    // The original text: of an untouched word its own text, of a corrected word the recognized
    // one, of the merge of two words both recognized texts, of an inserted word nothing
    const int beta = wordId(&state, 0, QStringLiteral("beta"));
    QCOMPARE(session->getOriginalText(0, beta), QStringLiteral("beta"));
    QVERIFY(session->setWordText(0, beta, QStringLiteral("better")));
    QCOMPARE(session->getOriginalText(0, beta), QStringLiteral("beta"));

    int inserted = 0;
    const PDFOCRPageResult* page = session->getPage(0);
    QVERIFY(session->insertWord(0, page->findLineOfWord(beta)->id, beta, QStringLiteral("new"), PDFOCRQuad(), &inserted));
    QVERIFY(inserted > 0);
    QCOMPARE(session->getOriginalText(0, inserted), QString());

    int merged = 0;
    QVERIFY(session->mergeWords(0, wordId(&state, 0, QStringLiteral("alpha")), beta, &merged));
    QCOMPARE(session->getOriginalText(0, merged), QStringLiteral("alpha beta"));

    // A word that does not exist
    QCOMPARE(session->getOriginalText(0, 9999), QString());
    QCOMPARE(session->getOriginalText(1, beta), QString());
}

// -------------------------------------------------------------------------
// The guard
// -------------------------------------------------------------------------

void OCRReviewTest::guardReasons()
{
    using Refusal = PDFOCRPageEditRefusal;

    // Without a document
    PDFOCRDocumentState empty(nullptr);
    QCOMPARE(PDFOCRReviewEdits(&empty).getPageEditRefusal(0), Refusal::NoRevision);
    QCOMPARE(PDFOCRReviewEdits(&empty).getPageEditGuard(0).status, PDFOCRPartStatus::Refused);

    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(4));
    QVERIFY(setResult(&state, createResult(0, getSampleLines())));
    QVERIFY(setResult(&state, createResult(1, { })));
    QVERIFY(setResult(&state, createResult(2, { { { QStringLiteral("word") } } })));
    const PDFOCRReviewEdits edits(&state);

    // A page of the document with a result (also a result without text) can be edited
    QCOMPARE(edits.getPageEditRefusal(0), Refusal::None);
    QVERIFY(edits.getPageEditGuard(0).isDone());
    QVERIFY(edits.getPageEditGuard(0).reason.isEmpty());
    QCOMPARE(edits.getPageEditRefusal(1), Refusal::None);

    // No page of the document; a page without a result
    QCOMPARE(edits.getPageEditRefusal(-1), Refusal::NoPage);
    QCOMPARE(edits.getPageEditRefusal(4), Refusal::NoPage);
    QCOMPARE(edits.getPageEditRefusal(3), Refusal::NoResult);
    QCOMPARE(edits.getPageEditGuard(3).status, PDFOCRPartStatus::Refused);
    QCOMPARE(edits.getPageEditGuard(3).reason, PDFOCRReviewEdits::getRefusalText(Refusal::NoResult, 3));
    QCOMPARE(edits.getEditablePages({ 3, 2, 7, 0, 1 }), std::vector<PDFInteger>({ 2, 0, 1 }));

    // A run is prepared: nothing is in work yet, every page with a result can be edited
    QVERIFY(state.setActivity(PDFOCRActivity::Preparing));
    QCOMPARE(edits.getPageEditRefusal(0), Refusal::None);

    // The job runs: only its pages are refused (frame convert-ocr-running-review)
    QVERIFY(state.setActivity(PDFOCRActivity::Recognizing));
    QVERIFY(state.setPagesInWork(state.getRevision(), { 2, 3 }));
    QCOMPARE(edits.getPageEditRefusal(0), Refusal::None);
    QCOMPARE(edits.getPageEditRefusal(2), Refusal::InWork);
    QCOMPARE(edits.getPageEditRefusal(3), Refusal::InWork);
    QCOMPARE(edits.getEditablePages({ 0, 1, 2, 3 }), std::vector<PDFInteger>({ 0, 1 }));

    // The stop: every page, also the ones not in work
    QVERIFY(state.setActivity(PDFOCRActivity::Stopping));
    QCOMPARE(edits.getPageEditRefusal(0), Refusal::Stopping);
    QCOMPARE(edits.getPageEditRefusal(2), Refusal::Stopping);
    QVERIFY(edits.getEditablePages({ 0, 1, 2, 3 }).empty());

    // The end of the run
    QVERIFY(state.setActivity(PDFOCRActivity::None));
    QVERIFY(state.setPagesInWork(state.getRevision(), { }));
    QCOMPARE(edits.getPageEditRefusal(2), Refusal::None);

    // The write: every page
    QVERIFY(state.setActivity(PDFOCRActivity::Applying));
    QCOMPARE(edits.getPageEditRefusal(0), Refusal::Applying);
    QCOMPARE(edits.getPageEditGuard(0).reason, PDFOCRReviewEdits::getRefusalText(Refusal::Applying, 0));
    QVERIFY(state.setActivity(PDFOCRActivity::None));
    QCOMPARE(edits.getPageEditRefusal(0), Refusal::None);
}

void OCRReviewTest::guardAcrossARevision()
{
    using Refusal = PDFOCRPageEditRefusal;

    // Two pages recognized on their content
    const PDFDocumentPointer document = createDocument({ 1, 2 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    const QByteArray fingerprint0 = PDFOCRPagePreparer::computePageFingerprint(document.data(), 0);
    const QByteArray fingerprint1 = PDFOCRPagePreparer::computePageFingerprint(document.data(), 1);
    QVERIFY(!fingerprint0.isEmpty() && fingerprint0 != fingerprint1);
    QVERIFY(setResult(&state, createResult(0, getSampleLines(), fingerprint0)));
    QVERIFY(setResult(&state, createResult(1, getSampleLines(), fingerprint1)));
    const PDFOCRReviewEdits edits(&state);
    QCOMPARE(edits.getPageEditRefusal(0), Refusal::None);

    // A new revision: page 1 has the same content, page 2 another one. Until the page pass delivers
    // the fingerprints both results wait
    const PDFDocumentPointer changed = createDocument({ 1, 3 });
    setUp(&state, changed);
    QCOMPARE(edits.getPageEditRefusal(0), Refusal::Pending);
    QCOMPARE(edits.getPageEditRefusal(1), Refusal::Pending);
    QVERIFY(edits.getEditablePages({ 0, 1 }).empty());

    // The same content: editable again. Another content: outdated for good
    QVERIFY(state.setPageFingerprint(state.getRevision(), 0, PDFOCRPagePreparer::computePageFingerprint(changed.data(), 0)));
    QVERIFY(state.setPageFingerprint(state.getRevision(), 1, PDFOCRPagePreparer::computePageFingerprint(changed.data(), 1)));
    QCOMPARE(edits.getPageEditRefusal(0), Refusal::None);
    QCOMPARE(edits.getPageEditRefusal(1), Refusal::Changed);
    QCOMPARE(edits.getPageEditGuard(1).reason, PDFOCRReviewEdits::getRefusalText(Refusal::Changed, 1));
    QCOMPARE(edits.getEditablePages({ 0, 1 }), std::vector<PDFInteger>({ 0 }));
}

void OCRReviewTest::guardTexts()
{
    using Refusal = PDFOCRPageEditRefusal;

    // Every refusal says why, each in its own words; nothing is said for "can be edited"
    QVERIFY(PDFOCRReviewEdits::getRefusalText(Refusal::None, 0).isEmpty());
    QSet<QString> texts;
    const std::vector<Refusal> refusals = { Refusal::NoRevision, Refusal::NoPage, Refusal::Applying, Refusal::Stopping, Refusal::InWork,
                                            Refusal::NoResult, Refusal::Pending, Refusal::Changed, Refusal::FingerprintUnknown };
    for (const Refusal refusal : refusals)
    {
        const QString text = PDFOCRReviewEdits::getRefusalText(refusal, 6);
        QVERIFY(!text.isEmpty());
        texts.insert(text);
    }
    QCOMPARE(texts.size(), qsizetype(refusals.size()));

    // The reasons of a page name it from 1
    for (const Refusal refusal : { Refusal::InWork, Refusal::NoResult, Refusal::Pending, Refusal::Changed, Refusal::FingerprintUnknown })
    {
        QVERIFY2(PDFOCRReviewEdits::getRefusalText(refusal, 6).contains(QStringLiteral("7")), qPrintable(PDFOCRReviewEdits::getRefusalText(refusal, 6)));
        QVERIFY(!PDFOCRReviewEdits::getRefusalText(refusal, 6).contains(QStringLiteral("6")));
    }
}

// -------------------------------------------------------------------------
// The special edits
// -------------------------------------------------------------------------

void OCRReviewTest::textLineOnAPageWithAResult()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(1));
    QVERIFY(setResult(&state, createResult(0, { { { QStringLiteral("alpha") }, { QStringLiteral("beta") } } })));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewEdits edits(&state);
    QVERIFY(edits.getTextLineGuard(0).isDone());

    int lineId = 0;
    const PDFOCRQuad quad = PDFOCRQuad::fromRect(QRectF(100, 300, 200, 20));
    QVERIFY(edits.addTextLine(0, QStringLiteral("  Figure   12 "), quad, &lineId).isDone());

    // The line with its two words in a block of its own, after the recognized one
    const PDFOCRPageResult* page = session->getPage(0);
    QCOMPARE(wordTexts(&state, 0), QStringList({ QStringLiteral("alpha"), QStringLiteral("beta"), QStringLiteral("Figure"), QStringLiteral("12") }));
    QCOMPARE(page->blocks.size(), size_t(2));
    const PDFOCRLine* line = page->findLine(lineId);
    QVERIFY(line);
    QCOMPARE(page->blocks[1].lines.size(), size_t(1));
    QCOMPARE(page->blocks[1].lines[0].id, lineId);
    QCOMPARE(line->quad, quad);
    QCOMPARE(line->words.size(), size_t(2));
    QCOMPARE(line->words[0].textOrigin, PDFOCRTextOrigin::Manual);
    QCOMPARE(line->words[0].reviewState, PDFOCRReviewState::Modified);

    // ONE undo step
    QVERIFY(session->canUndo());
    session->undo();
    QCOMPARE(wordTexts(&state, 0), QStringList({ QStringLiteral("alpha"), QStringLiteral("beta") }));
    QVERIFY(!session->canUndo());
}

void OCRReviewTest::textLineOnAPageWithoutAResult()
{
    const PDFDocumentPointer document = createDocument({ 1, 2 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    state.setCheckedPages({ 0, 1 });
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewEdits edits(&state);
    const PDFOCRQuad quad = PDFOCRQuad::fromRect(QRectF(100, 300, 200, 20));

    // The fingerprint of the page is not known yet: refused, and nothing was created
    QCOMPARE(edits.getPageEditRefusal(1), PDFOCRPageEditRefusal::NoResult);
    QCOMPARE(edits.getTextLineRefusal(1), PDFOCRPageEditRefusal::FingerprintUnknown);
    int lineId = 0;
    const PDFOCRPartOutcome early = edits.addTextLine(1, QStringLiteral("Figure 12"), quad, &lineId);
    QCOMPARE(early.status, PDFOCRPartStatus::Refused);
    QCOMPARE(early.reason, PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::FingerprintUnknown, 1));
    QCOMPARE(lineId, 0);
    QVERIFY(!session->getPage(1));
    QVERIFY(!state.hasResults());

    // The page pass has delivered it: the page becomes a result made by hand, bound to its content
    const QByteArray fingerprint = PDFOCRPagePreparer::computePageFingerprint(document.data(), 1);
    QVERIFY(state.setPageFingerprint(state.getRevision(), 1, fingerprint));
    QVERIFY(edits.getTextLineGuard(1).isDone());

    // A line that is no line is refused BEFORE the page gets its result
    QCOMPARE(edits.addTextLine(1, QStringLiteral("   "), quad, &lineId).reason, PDFOCRReviewEdits::getInvalidLineText());
    QCOMPARE(edits.addTextLine(1, QStringLiteral("Figure 12"), PDFOCRQuad(), &lineId).reason, PDFOCRReviewEdits::getInvalidLineText());
    QVERIFY(!session->getPage(1));
    QVERIFY(!state.hasResults());
    QCOMPARE(lineId, 0);

    QVERIFY(edits.addTextLine(1, QStringLiteral("Figure 12"), quad, &lineId).isDone());

    const PDFOCRPageResult* page = session->getPage(1);
    QVERIFY(page);
    QCOMPARE(page->state, PDFOCRPageState::Done);
    QCOMPARE(page->pageFingerprint, fingerprint);
    QCOMPARE(page->provenance.engineId, QLatin1String(PDFOCRReviewEdits::MANUAL_ENGINE_ID));
    QCOMPARE(wordTexts(&state, 1), QStringList({ QStringLiteral("Figure"), QStringLiteral("12") }));
    QVERIFY(page->findLine(lineId));
    QCOMPARE(state.getResultMatch(1), PDFOCRDocumentState::ResultMatch::Matching);
    QVERIFY(PDFOCRValidator::validate(*page).isEmpty());

    // It is a page the apply writes
    QCOMPARE(PDFOCRApplyPlanner::getPagesToWrite(&state, PDFOCRApplyRequest()), std::vector<PDFInteger>({ 1 }));

    // The Undo of the line leaves the page with its empty result
    QVERIFY(session->canUndo());
    session->undo();
    QVERIFY(!session->canUndo());
    QVERIFY(session->getPage(1));
    QCOMPARE(session->getPage(1)->state, PDFOCRPageState::NoText);
    QVERIFY(wordTexts(&state, 1).isEmpty());
    QCOMPARE(edits.getPageEditRefusal(1), PDFOCRPageEditRefusal::None);
}

void OCRReviewTest::textLineRefusals()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(2));
    QVERIFY(setResult(&state, createResult(0, { { { QStringLiteral("alpha") } } })));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewEdits edits(&state);
    const PDFOCRQuad quad = PDFOCRQuad::fromRect(QRectF(100, 300, 200, 20));
    const QString invalid = PDFOCRReviewEdits::getInvalidLineText();
    QVERIFY(!invalid.isEmpty());

    // No text, no rectangle, a text that is no text, a text too long: refused with the reason
    int lineId = 0;
    QCOMPARE(edits.addTextLine(0, QStringLiteral("   "), quad, &lineId).reason, invalid);
    QCOMPARE(edits.addTextLine(0, QStringLiteral("line"), PDFOCRQuad(), &lineId).reason, invalid);
    QCOMPARE(edits.addTextLine(0, QString(1, QChar(0xD800)), quad, &lineId).reason, invalid);
    QCOMPARE(edits.addTextLine(0, QString(PDFOCRValidator::MaximumTextLength + 1, QChar('a')), quad, &lineId).reason, invalid);

    // The page is in work; the text layer is written
    QVERIFY(state.setActivity(PDFOCRActivity::Recognizing));
    QVERIFY(state.setPagesInWork(state.getRevision(), { 0 }));
    QCOMPARE(edits.addTextLine(0, QStringLiteral("line"), quad, &lineId).reason, PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::InWork, 0));
    QVERIFY(state.setActivity(PDFOCRActivity::None));
    QVERIFY(state.setPagesInWork(state.getRevision(), { }));
    QVERIFY(state.setActivity(PDFOCRActivity::Applying));
    QCOMPARE(edits.addTextLine(0, QStringLiteral("line"), quad, &lineId).reason, PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::Applying, 0));
    QVERIFY(state.setActivity(PDFOCRActivity::None));

    // No page of the document
    QCOMPARE(edits.addTextLine(2, QStringLiteral("line"), quad, &lineId).reason, PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::NoPage, 2));

    // Nothing has changed
    QCOMPARE(lineId, 0);
    QCOMPARE(wordTexts(&state, 0), QStringList({ QStringLiteral("alpha") }));
    QVERIFY(!session->canUndo());
    QVERIFY(!session->getPage(1));

    // The longest text is taken
    QVERIFY(edits.addTextLine(0, QString(PDFOCRValidator::MaximumTextLength, QChar('a')), quad, &lineId).isDone());
    QVERIFY(lineId > 0);
}

void OCRReviewTest::userWordAdded()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(1));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewEdits edits(&state);
    QVERIFY(edits.getCopyTextGuard().isDone());

    // The surrounding punctuation goes, the case stays
    QCOMPARE(PDFOCRReviewEdits::getUserWordText(QStringLiteral("(Nordic),")), QStringLiteral("Nordic"));
    QCOMPARE(PDFOCRReviewEdits::getUserWordText(QStringLiteral("e-mail")), QStringLiteral("e-mail"));
    QCOMPARE(PDFOCRReviewEdits::getUserWordText(QStringLiteral("...")), QString());

    QVERIFY(edits.addUserWord(QStringLiteral("(Nordic),")).isDone());
    QCOMPARE(session->getConfiguration().userWords, QStringList({ QStringLiteral("Nordic") }));

    // A word the criteria accept already (the comparison ignores the case) changes nothing
    QVERIFY(edits.addUserWord(QStringLiteral("nordic")).isDone());
    QCOMPARE(session->getConfiguration().userWords, QStringList({ QStringLiteral("Nordic") }));

    // No word; a word longer than the bound of the configuration
    QCOMPARE(edits.addUserWord(QStringLiteral("...")).reason, PDFOCRReviewEdits::getInvalidUserWordText());
    QCOMPARE(edits.addUserWord(QString(PDFOCRConfiguration::MaximumUserEntryLength + 1, QChar('a'))).reason, PDFOCRReviewEdits::getInvalidUserWordText());
    QVERIFY(edits.addUserWord(QString(PDFOCRConfiguration::MaximumUserEntryLength, QChar('b'))).isDone());
    QCOMPARE(session->getConfiguration().userWords.size(), 2);

    // The list is full at the bound of the configuration: refused, and the configuration stays valid
    PDFOCRConfiguration configuration = session->getConfiguration();
    for (int i = configuration.userWords.size(); i < PDFOCRConfiguration::MaximumUserEntryCount; ++i)
    {
        configuration.userWords << QStringLiteral("word%1").arg(i);
    }
    session->setConfiguration(configuration);
    QCOMPARE(session->getConfiguration().userWords.size(), PDFOCRConfiguration::MaximumUserEntryCount);
    const PDFOCRPartOutcome full = edits.addUserWord(QStringLiteral("overflow"));
    QCOMPARE(full.status, PDFOCRPartStatus::Refused);
    QCOMPARE(full.reason, PDFOCRReviewEdits::getTooManyUserWordsText());
    QCOMPARE(session->getConfiguration().userWords.size(), PDFOCRConfiguration::MaximumUserEntryCount);
    QVERIFY(!session->getConfiguration().userWords.contains(QStringLiteral("overflow")));
}

void OCRReviewTest::userWordOfAWord()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(2));
    QVERIFY(setResult(&state, createResult(0, { { { QStringLiteral("(Nordic)"), 95.0, 0 }, { QStringLiteral("Baltic"), 95.0, 0 } } })));
    QVERIFY(setResult(&state, createResult(1, { { { QStringLiteral("Arctic"), 95.0, 0 } } })));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewEdits edits(&state);
    PDFOCRReviewCursor cursor(&state, nullptr);
    QCOMPARE(cursor.getCounts().toReview, qint64(3));

    // "Add to user words" of a word: the word without its punctuation is added, the word confirmed
    const int nordic = wordId(&state, 0, QStringLiteral("(Nordic)"));
    QVERIFY(edits.addUserWord(0, nordic).isDone());
    QCOMPARE(session->getConfiguration().userWords, QStringList({ QStringLiteral("Nordic") }));
    QCOMPARE(word(&state, 0, nordic)->reviewState, PDFOCRReviewState::Confirmed);
    QCOMPARE(cursor.getCounts().toReview, qint64(2));

    // The Undo takes the confirmation back, not the user word; the word needs no review any more
    QCOMPARE(session->getUndoPages(), std::vector<PDFInteger>({ 0 }));
    session->undo();
    QVERIFY(!session->canUndo());
    QCOMPARE(word(&state, 0, nordic)->reviewState, PDFOCRReviewState::Unreviewed);
    QCOMPARE(session->getConfiguration().userWords, QStringList({ QStringLiteral("Nordic") }));
    QCOMPARE(cursor.getCounts().toReview, qint64(2));

    // The page of the word is in work: the user word is added, the word stays as it is
    QVERIFY(state.setActivity(PDFOCRActivity::Recognizing));
    QVERIFY(state.setPagesInWork(state.getRevision(), { 1 }));
    const int arctic = wordId(&state, 1, QStringLiteral("Arctic"));
    QVERIFY(edits.addUserWord(1, arctic).isDone());
    QVERIFY(session->getConfiguration().userWords.contains(QStringLiteral("Arctic")));
    QCOMPARE(word(&state, 1, arctic)->reviewState, PDFOCRReviewState::Unreviewed);
    QVERIFY(!session->canUndo());

    // A word that is gone
    QCOMPARE(edits.addUserWord(0, 9999).reason, PDFOCRReviewEdits::getNoWordText());
}

void OCRReviewTest::copyPermission()
{
    // Decision D: without CopyContent no recognized text leaves the tool
    const PDFDocumentPointer document = createEmptyDocument(1);
    PDFOCRDocumentState state(nullptr);
    PDFOCRReviewEdits edits(&state);

    // No document: nothing is allowed
    QCOMPARE(edits.getCopyTextGuard().status, PDFOCRPartStatus::Refused);
    QCOMPARE(edits.getCopyTextGuard().reason, PDFOCRReviewEdits::getCopyNotPermittedText());
    QCOMPARE(PDFOCRReviewEdits::getCopyNotPermittedText(), QStringLiteral("The permissions of the document do not allow copying its content"));

    PDFOCRDocumentFacts facts = PDFOCRDocumentFacts::create(document.data(), QString());
    facts.canCopyContent = false;
    state.setRevision(createEnvironment(document), facts);
    QVERIFY(setResult(&state, createResult(0, { { { QStringLiteral("Nordic"), 95.0, 0 } } })));
    const int nordic = wordId(&state, 0, QStringLiteral("Nordic"));

    QCOMPARE(edits.getCopyTextGuard().status, PDFOCRPartStatus::Refused);
    QCOMPARE(edits.addUserWord(QStringLiteral("Nordic")).reason, PDFOCRReviewEdits::getCopyNotPermittedText());
    QCOMPARE(edits.addUserWord(0, nordic).reason, PDFOCRReviewEdits::getCopyNotPermittedText());
    QVERIFY(state.getSession()->getConfiguration().userWords.isEmpty());
    QCOMPARE(word(&state, 0, nordic)->reviewState, PDFOCRReviewState::Unreviewed);

    // The corrections themselves need no permission of the document
    QVERIFY(edits.getPageEditGuard(0).isDone());

    // The permission of the tab (an unlocked owner password) allows it
    facts.canCopyContent = true;
    state.setRevision(createEnvironment(document), facts);
    QVERIFY(edits.getCopyTextGuard().isDone());
    QVERIFY(edits.addUserWord(QStringLiteral("Nordic")).isDone());
    QCOMPARE(state.getSession()->getConfiguration().userWords, QStringList({ QStringLiteral("Nordic") }));
}

// -------------------------------------------------------------------------
// Undo and redo
// -------------------------------------------------------------------------

void OCRReviewTest::undoRedoGuard()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(2));
    QVERIFY(setResult(&state, createResult(0, { { { QStringLiteral("alpha") } } })));
    QVERIFY(setResult(&state, createResult(1, { { { QStringLiteral("beta") } } })));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewEdits edits(&state);
    const int alpha = wordId(&state, 0, QStringLiteral("alpha"));

    // No step
    QCOMPARE(edits.getUndoGuard().reason, PDFOCRReviewEdits::getNoStepText(true));
    QCOMPARE(edits.getRedoGuard().reason, PDFOCRReviewEdits::getNoStepText(false));
    QCOMPARE(edits.undo().status, PDFOCRPartStatus::Refused);
    QVERIFY(PDFOCRReviewEdits::getNoStepText(true) != PDFOCRReviewEdits::getNoStepText(false));

    QVERIFY(session->setWordText(0, alpha, QStringLiteral("omega")));
    QVERIFY(edits.getUndoGuard().isDone());

    // The text layer is written: no step is undone
    QVERIFY(state.setActivity(PDFOCRActivity::Applying));
    QCOMPARE(edits.getUndoGuard().reason, PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::Applying, -1));
    QCOMPARE(edits.undo().status, PDFOCRPartStatus::Refused);
    QCOMPARE(word(&state, 0, alpha)->text, QStringLiteral("omega"));
    QVERIFY(state.setActivity(PDFOCRActivity::None));

    // A recognition stops
    QVERIFY(state.setActivity(PDFOCRActivity::Recognizing));
    QVERIFY(state.setActivity(PDFOCRActivity::Stopping));
    QCOMPARE(edits.undo().reason, PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::Stopping, -1));
    QCOMPARE(word(&state, 0, alpha)->text, QStringLiteral("omega"));
    QVERIFY(state.setActivity(PDFOCRActivity::None));

    // The page of the step is in work (the session alone would undo it: the page keeps its state)
    QVERIFY(state.setActivity(PDFOCRActivity::Recognizing));
    QVERIFY(state.setPagesInWork(state.getRevision(), { 0 }));
    QCOMPARE(edits.undo().reason, PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::InWork, 0));
    QCOMPARE(word(&state, 0, alpha)->text, QStringLiteral("omega"));
    QVERIFY(session->canUndo());

    // Another page is in work: the step is undone while the run goes on
    QVERIFY(state.setPagesInWork(state.getRevision(), { 1 }));
    QVERIFY(edits.undo().isDone());
    QCOMPARE(word(&state, 0, alpha)->text, QStringLiteral("alpha"));
    QVERIFY(!session->canUndo());

    // And the redo by the same rule
    QVERIFY(state.setPagesInWork(state.getRevision(), { 0 }));
    QCOMPARE(edits.redo().reason, PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::InWork, 0));
    QCOMPARE(word(&state, 0, alpha)->text, QStringLiteral("alpha"));
    QVERIFY(state.setPagesInWork(state.getRevision(), { }));
    QVERIFY(edits.getRedoGuard().isDone());
    QVERIFY(edits.redo().isDone());
    QCOMPARE(word(&state, 0, alpha)->text, QStringLiteral("omega"));
}

void OCRReviewTest::undoAcrossARevision()
{
    // Two pages with a correction each; the step of page 2 is the last one
    const PDFDocumentPointer document = createDocument({ 1, 2 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(setResult(&state, createResult(0, { { { QStringLiteral("alpha") } } }, PDFOCRPagePreparer::computePageFingerprint(document.data(), 0))));
    QVERIFY(setResult(&state, createResult(1, { { { QStringLiteral("beta") } } }, PDFOCRPagePreparer::computePageFingerprint(document.data(), 1))));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewEdits edits(&state);
    const int alpha = wordId(&state, 0, QStringLiteral("alpha"));
    const int beta = wordId(&state, 1, QStringLiteral("beta"));
    QVERIFY(session->setWordText(0, alpha, QStringLiteral("alpha2")));
    QVERIFY(session->setWordText(1, beta, QStringLiteral("beta2")));

    // A new revision, in which page 2 has another content. The history is kept; while the results
    // wait for their fingerprints no step is undone and none is dropped
    const PDFDocumentPointer changed = createDocument({ 1, 3 });
    setUp(&state, changed);
    QVERIFY(session->canUndo());
    QCOMPARE(edits.getUndoGuard().reason, PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::Pending, 1));
    QVERIFY(!edits.isStepOutdated(true));
    QCOMPARE(edits.undo().status, PDFOCRPartStatus::Refused);
    QCOMPARE(session->getUndoPages(), std::vector<PDFInteger>({ 1 }));
    QCOMPARE(word(&state, 1, beta)->text, QStringLiteral("beta2"));

    QVERIFY(state.setPageFingerprint(state.getRevision(), 0, PDFOCRPagePreparer::computePageFingerprint(changed.data(), 0)));
    QVERIFY(state.setPageFingerprint(state.getRevision(), 1, PDFOCRPagePreparer::computePageFingerprint(changed.data(), 1)));
    QCOMPARE(state.getResultMatch(1), PDFOCRDocumentState::ResultMatch::Changed);

    // The step of the outdated page cannot be applied to the document: it is dropped by the call,
    // which says so and undoes nothing else
    QCOMPARE(edits.getUndoGuard().reason, PDFOCRReviewEdits::getOutdatedStepText());
    QVERIFY(edits.isStepOutdated(true));
    QVERIFY(!edits.isStepOutdated(false));
    const PDFOCRPartOutcome dropped = edits.undo();
    QCOMPARE(dropped.status, PDFOCRPartStatus::Refused);
    QCOMPARE(dropped.reason, PDFOCRReviewEdits::getOutdatedStepText());
    QCOMPARE(word(&state, 1, beta)->text, QStringLiteral("beta2"));
    QCOMPARE(word(&state, 0, alpha)->text, QStringLiteral("alpha2"));
    QCOMPARE(session->getUndoPages(), std::vector<PDFInteger>({ 0 }));

    // The next Undo is the step of the page that still matches
    QVERIFY(!edits.isStepOutdated(true));
    QVERIFY(edits.getUndoGuard().isDone());
    QVERIFY(edits.undo().isDone());
    QCOMPARE(word(&state, 0, alpha)->text, QStringLiteral("alpha"));
    QVERIFY(!session->canUndo());
    QVERIFY(edits.redo().isDone());
    QCOMPARE(word(&state, 0, alpha)->text, QStringLiteral("alpha2"));
}

void OCRReviewTest::undoOfAParkedResult()
{
    // The last correction is on a page the new revision does not have any more
    const PDFDocumentPointer document = createDocument({ 1, 2 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(setResult(&state, createResult(0, { { { QStringLiteral("alpha") } } }, PDFOCRPagePreparer::computePageFingerprint(document.data(), 0))));
    QVERIFY(setResult(&state, createResult(1, { { { QStringLiteral("beta") } } }, PDFOCRPagePreparer::computePageFingerprint(document.data(), 1))));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewEdits edits(&state);
    const int alpha = wordId(&state, 0, QStringLiteral("alpha"));
    QVERIFY(session->setWordText(0, alpha, QStringLiteral("alpha2")));
    QVERIFY(session->setWordText(1, wordId(&state, 1, QStringLiteral("beta")), QStringLiteral("beta2")));

    const PDFDocumentPointer shorter = createDocument({ 1 });
    setUp(&state, shorter);
    QCOMPARE(state.getParkedResultCount(), 1);
    QVERIFY(state.setPageFingerprint(state.getRevision(), 0, PDFOCRPagePreparer::computePageFingerprint(shorter.data(), 0)));

    // The step of the parked result is dropped, the result itself stays parked with its text
    QVERIFY(PDFOCRDocumentState::isParkingIndex(session->getUndoPages().front()));
    QCOMPARE(edits.undo().reason, PDFOCRReviewEdits::getOutdatedStepText());
    QCOMPARE(state.getParkedResultCount(), 1);
    QCOMPARE(session->getUndoPages(), std::vector<PDFInteger>({ 0 }));
    QCOMPARE(word(&state, 0, alpha)->text, QStringLiteral("alpha2"));

    QVERIFY(edits.undo().isDone());
    QCOMPARE(word(&state, 0, alpha)->text, QStringLiteral("alpha"));
}

// -------------------------------------------------------------------------
// The applied results
// -------------------------------------------------------------------------

void OCRReviewTest::editsMakeResultsUnapplied()
{
    const PDFDocumentPointer document = createDocument({ 1 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    const QByteArray fingerprint = PDFOCRPagePreparer::computePageFingerprint(document.data(), 0);
    QVERIFY(setResult(&state, createResult(0, getSampleLines(), fingerprint)));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewEdits edits(&state);
    PDFOCRReviewCursor cursor(&state, nullptr);
    const PDFOCRDocumentFacts facts = PDFOCRDocumentFacts::create(document.data(), QString());
    QVERIFY(state.hasUnappliedResults());

    // The own apply: the results are in the document
    auto apply = [&]()
    {
        state.setAppliedRevision(createEnvironment(document), facts, { { 0, fingerprint } });
        return !state.hasUnappliedResults() && !state.refusesOutsideChanges();
    };
    QVERIFY(apply());

    // What changes no record leaves them applied: the cursor, the filter, a skip, a user word, a
    // confirmation of a confirmed word, a command refused by the guard
    QVERIFY(cursor.setCurrentWord(0, wordId(&state, 0, QStringLiteral("chapter"))));
    cursor.setFilter(PDFOCRReviewFilter::AllWords);
    QVERIFY(cursor.execute(PDFOCRReviewCommand::Skip).outcome.isDone());
    QVERIFY(cursor.execute(PDFOCRReviewCommand::Previous).outcome.isDone());
    QVERIFY(edits.addUserWord(QStringLiteral("Baltic")).isDone());
    QVERIFY(!state.hasUnappliedResults());

    // A command of the review changes a word: unapplied again
    QVERIFY(cursor.setCurrentWord(0, wordId(&state, 0, QStringLiteral("deve1oped"))));
    QVERIFY(!state.hasUnappliedResults());
    const PDFOCRReviewCommandResult confirmed = cursor.execute(PDFOCRReviewCommand::ConfirmAndNext);
    QVERIFY(confirmed.isEdited);
    QVERIFY(state.hasUnappliedResults());
    QVERIFY(state.refusesOutsideChanges());

    // Applied again; the confirmation of the confirmed word is no change
    QVERIFY(apply());
    QVERIFY(cursor.setCurrentWord(0, wordId(&state, 0, QStringLiteral("deve1oped"))));
    const PDFOCRReviewCommandResult again = cursor.execute(PDFOCRReviewCommand::ConfirmAndNext);
    QVERIFY(again.outcome.isDone());
    QVERIFY(!again.isEdited);
    QVERIFY(!state.hasUnappliedResults());

    // An Undo changes the record: unapplied - also though the content is the one of before the confirmation
    QVERIFY(session->canUndo());
    QVERIFY(edits.undo().isDone());
    QVERIFY(state.hasUnappliedResults());

    // ... and a Redo back to the very content that was written does not make them applied: the
    // state compares no contents
    QVERIFY(apply());
    QVERIFY(edits.redo().isDone());
    QVERIFY(state.hasUnappliedResults());
    QVERIFY(edits.undo().isDone());
    QVERIFY(state.hasUnappliedResults());

    // A special edit and a call of the session after the guard too
    QVERIFY(apply());
    int lineId = 0;
    QVERIFY(edits.addTextLine(0, QStringLiteral("Figure 12"), PDFOCRQuad::fromRect(QRectF(100, 300, 200, 20)), &lineId).isDone());
    QVERIFY(state.hasUnappliedResults());
    QVERIFY(apply());
    QVERIFY(session->setWordReviewState(0, wordId(&state, 0, QStringLiteral("x")), PDFOCRReviewState::Discarded));
    QVERIFY(state.hasUnappliedResults());

    // While the text layer is written nothing can be edited: what is marked applied is what was written
    QVERIFY(apply());
    QVERIFY(state.setActivity(PDFOCRActivity::Applying));
    QVERIFY(cursor.setCurrentWord(0, wordId(&state, 0, QStringLiteral("fifty"))));
    const PDFOCRReviewCommandResult refused = cursor.execute(PDFOCRReviewCommand::ConfirmAndNext);
    QCOMPARE(refused.outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(word(&state, 0, wordId(&state, 0, QStringLiteral("fifty")))->reviewState, PDFOCRReviewState::Unreviewed);
    QCOMPARE(edits.undo().status, PDFOCRPartStatus::Refused);
    QVERIFY(state.setActivity(PDFOCRActivity::None));
    QVERIFY(!state.hasUnappliedResults());
}

// -------------------------------------------------------------------------
// The cursor: the rule, the counts, the order
// -------------------------------------------------------------------------

void OCRReviewTest::toReviewRule()
{
    const PDFOCRReviewCriteria criteria = PDFOCRReviewCriteria::create(80.0, true, { QStringLiteral("Baltic") });
    const PDFOCRReviewCriteria noDictionary = PDFOCRReviewCriteria::create(80.0, false, { });

    auto create = [](const QString& text, double score, int dictionary, PDFOCRReviewState state)
    {
        PDFOCRWord word;
        word.id = 1;
        word.text = text;
        word.originalText = text;
        word.quad = PDFOCRQuad::fromRect(QRectF(0, 0, 40, 12));
        word.confidence = score < 0.0 ? PDFOCRConfidence::unknown() : PDFOCRConfidence::fromRaw(score, 0.0, 100.0, PDFOCRConfidenceLevel::Word);
        if (dictionary >= 0)
        {
            word.inDictionary = dictionary > 0;
        }
        word.reviewState = state;
        return word;
    };

    using State = PDFOCRReviewState;

    // Not reviewed yet: a score below the threshold, no score, not in the dictionary
    QVERIFY(PDFOCRReviewCursor::isToReview(create(QStringLiteral("deve1oped"), 61.0, 1, State::Unreviewed), criteria));
    QVERIFY(PDFOCRReviewCursor::isToReview(create(QStringLiteral("edge"), 79.9, 1, State::Unreviewed), criteria));
    QVERIFY(!PDFOCRReviewCursor::isToReview(create(QStringLiteral("edge"), 80.0, 1, State::Unreviewed), criteria));
    QVERIFY(!PDFOCRReviewCursor::isToReview(create(QStringLiteral("chapter"), 95.0, 1, State::Unreviewed), criteria));
    QVERIFY(PDFOCRReviewCursor::isToReview(create(QStringLiteral("%"), -1.0, -1, State::Unreviewed), criteria));
    QVERIFY(PDFOCRReviewCursor::isToReview(create(QStringLiteral("Nordic"), 95.0, 0, State::Unreviewed), criteria));

    // ... unless the dictionary is not asked, or the user accepts the word
    QVERIFY(!PDFOCRReviewCursor::isToReview(create(QStringLiteral("Nordic"), 95.0, 0, State::Unreviewed), noDictionary));
    QVERIFY(!PDFOCRReviewCursor::isToReview(create(QStringLiteral("Baltic"), 95.0, 0, State::Unreviewed), criteria));

    // Decided by the user: never to review, whatever the score - also a corrected word, which
    // the review of the old dialog still named (PDFOCRReview::requiresReview)
    for (const State state : { State::Modified, State::Confirmed, State::Discarded })
    {
        QVERIFY(!PDFOCRReviewCursor::isToReview(create(QStringLiteral("deve1oped"), 61.0, 0, state), criteria));
        QVERIFY(!PDFOCRReviewCursor::isToReview(create(QStringLiteral("%"), -1.0, -1, state), criteria));
    }
    QVERIFY(PDFOCRReview::requiresReview(create(QStringLiteral("deve1oped"), 61.0, 0, State::Modified), criteria));

    // The filters of the list "Show"
    const PDFOCRWord low = create(QStringLiteral("deve1oped"), 61.0, 0, State::Unreviewed);
    using Filter = PDFOCRReviewFilter;
    QVERIFY(PDFOCRReviewCursor::matchesFilter(low, Filter::AllWords, criteria));
    QVERIFY(PDFOCRReviewCursor::matchesFilter(low, Filter::ToReview, criteria));
    QVERIFY(PDFOCRReviewCursor::matchesFilter(low, Filter::BelowThreshold, criteria));
    QVERIFY(PDFOCRReviewCursor::matchesFilter(low, Filter::OutsideDictionary, criteria));
    QVERIFY(!PDFOCRReviewCursor::matchesFilter(low, Filter::UnknownConfidence, criteria));
    QVERIFY(!PDFOCRReviewCursor::matchesFilter(low, Filter::Corrected, criteria));
    QVERIFY(!PDFOCRReviewCursor::matchesFilter(low, Filter::Confirmed, criteria));
    QVERIFY(!PDFOCRReviewCursor::matchesFilter(low, Filter::NotText, criteria));
    QVERIFY(PDFOCRReviewCursor::matchesFilter(create(QStringLiteral("%"), -1.0, -1, State::Confirmed), Filter::UnknownConfidence, criteria));
    QVERIFY(PDFOCRReviewCursor::matchesFilter(create(QStringLiteral("a"), 95.0, 1, State::Modified), Filter::Corrected, criteria));
    QVERIFY(PDFOCRReviewCursor::matchesFilter(create(QStringLiteral("a"), 95.0, 1, State::Confirmed), Filter::Confirmed, criteria));
    QVERIFY(PDFOCRReviewCursor::matchesFilter(create(QStringLiteral("a"), 95.0, 1, State::Discarded), Filter::NotText, criteria));
    QVERIFY(PDFOCRReviewCursor::matchesFilter(create(QStringLiteral("a"), 95.0, 1, State::Discarded), Filter::AllWords, criteria));

    // The order of the list of the frame
    const std::array<Filter, PDFOCRReviewCursor::FILTER_COUNT> filters = PDFOCRReviewCursor::getFilters();
    QCOMPARE(filters[0], Filter::AllWords);
    QCOMPARE(filters[1], Filter::ToReview);
    QCOMPARE(filters[2], Filter::BelowThreshold);
    QCOMPARE(filters[3], Filter::OutsideDictionary);
    QCOMPARE(filters[4], Filter::UnknownConfidence);
    QCOMPARE(filters[5], Filter::Corrected);
    QCOMPARE(filters[6], Filter::Confirmed);
    QCOMPARE(filters[7], Filter::NotText);
}

void OCRReviewTest::filterCounts()
{
    using Filter = PDFOCRReviewFilter;

    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(5));
    QVERIFY(setResult(&state, createResult(0, getSampleLines())));
    QVERIFY(setResult(&state, createResult(1, { })));
    QVERIFY(setResult(&state, createResult(2, { { { QStringLiteral("ok"), 99.0, 1 }, { QStringLiteral("bad"), 10.0, 1 } } })));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewCursor cursor(&state, nullptr);

    // The sample page as it was recognized: to review are summarizes (78), deve1oped (61), % (no
    // score), Nordic and rnarket (not in the dictionary), x (50), fifty (70)
    PDFOCRReviewCounts page = cursor.getPageCounts(0);
    QCOMPARE(page.words, qint64(10));
    QCOMPARE(page.toReview, qint64(7));
    QCOMPARE(page.belowThreshold, qint64(4));
    QCOMPARE(page.outsideDictionary, qint64(3));
    QCOMPARE(page.unknownConfidence, qint64(1));
    QCOMPARE(page.unreviewed, qint64(10));
    QCOMPARE(page.getReviewedCount(), qint64(0));
    QCOMPARE(page.getConfirmableCount(), qint64(10));

    // The user decides three words: chapter confirmed, rnarket corrected, x not text
    QVERIFY(session->setWordReviewState(0, wordId(&state, 0, QStringLiteral("chapter")), PDFOCRReviewState::Confirmed));
    QVERIFY(session->setWordText(0, wordId(&state, 0, QStringLiteral("rnarket")), QStringLiteral("market")));
    QVERIFY(session->setWordReviewState(0, wordId(&state, 0, QStringLiteral("x")), PDFOCRReviewState::Discarded));

    page = cursor.getPageCounts(0);
    QCOMPARE(page.words, qint64(10));
    QCOMPARE(page.toReview, qint64(5));             // summarizes, deve1oped, %, Nordic, fifty
    QCOMPARE(page.belowThreshold, qint64(4));       // summarizes, deve1oped, x, fifty
    QCOMPARE(page.outsideDictionary, qint64(2));    // deve1oped, Nordic
    QCOMPARE(page.unknownConfidence, qint64(1));
    QCOMPARE(page.unreviewed, qint64(7));
    QCOMPARE(page.corrected, qint64(1));
    QCOMPARE(page.confirmed, qint64(1));
    QCOMPARE(page.notText, qint64(1));
    QCOMPARE(page.getReviewedCount(), qint64(3));
    QCOMPARE(page.getConfirmableCount(), qint64(8));
    QCOMPARE(page.getCount(Filter::AllWords), qint64(10));
    QCOMPARE(page.getCount(Filter::ToReview), qint64(5));
    QCOMPARE(page.getCount(Filter::BelowThreshold), qint64(4));
    QCOMPARE(page.getCount(Filter::OutsideDictionary), qint64(2));
    QCOMPARE(page.getCount(Filter::UnknownConfidence), qint64(1));
    QCOMPARE(page.getCount(Filter::Corrected), qint64(1));
    QCOMPARE(page.getCount(Filter::Confirmed), qint64(1));
    QCOMPARE(page.getCount(Filter::NotText), qint64(1));

    // A count is the number of the words its filter shows
    const PDFOCRPageResult* result = session->getPage(0);
    for (const Filter filter : PDFOCRReviewCursor::getFilters())
    {
        qint64 shown = 0;
        for (const PDFOCRWord* word : result->getWords())
        {
            shown += PDFOCRReviewCursor::matchesFilter(*word, filter, cursor.getCriteria()) ? 1 : 0;
        }
        QCOMPARE(page.getCount(filter), shown);
    }

    // A page without text and a page without a result count nothing
    QCOMPARE(cursor.getPageCounts(1), PDFOCRReviewCounts());
    QCOMPARE(cursor.getPageCounts(3), PDFOCRReviewCounts());
    QCOMPARE(cursor.getPageCounts(-1), PDFOCRReviewCounts());
    QVERIFY(cursor.isReviewPage(1));
    QVERIFY(!cursor.isReviewPage(3));
    QVERIFY(!cursor.isReviewPage(5));

    const PDFOCRReviewCounts other = cursor.getPageCounts(2);
    QCOMPARE(other.words, qint64(2));
    QCOMPARE(other.toReview, qint64(1));
    QCOMPARE(other.belowThreshold, qint64(1));

    // The document: the sums ("6 to review · 3 done")
    const PDFOCRReviewCounts all = cursor.getCounts();
    QCOMPARE(all.words, qint64(12));
    QCOMPARE(all.toReview, qint64(6));
    QCOMPARE(all.belowThreshold, qint64(5));
    QCOMPARE(all.outsideDictionary, qint64(2));
    QCOMPARE(all.unknownConfidence, qint64(1));
    QCOMPARE(all.unreviewed, qint64(9));
    QCOMPARE(all.getReviewedCount(), qint64(3));

    // The pages of a filter (the groups of the tree, the chip "To review")
    QCOMPARE(cursor.getPages(Filter::AllWords), std::vector<PDFInteger>({ 0, 2 }));
    QCOMPARE(cursor.getPages(Filter::ToReview), std::vector<PDFInteger>({ 0, 2 }));
    QCOMPARE(cursor.getPages(Filter::BelowThreshold), std::vector<PDFInteger>({ 0, 2 }));
    QCOMPARE(cursor.getPages(Filter::Corrected), std::vector<PDFInteger>({ 0 }));
    QCOMPARE(cursor.getPages(Filter::NotText), std::vector<PDFInteger>({ 0 }));
    QCOMPARE(cursor.getPageCount(Filter::ToReview), 2);
    QCOMPARE(cursor.getPageCount(Filter::Confirmed), 1);

    // The last word to review of a page is decided: the page leaves the filter
    QVERIFY(session->setWordReviewState(2, wordId(&state, 2, QStringLiteral("bad")), PDFOCRReviewState::Confirmed));
    QCOMPARE(cursor.getPages(Filter::ToReview), std::vector<PDFInteger>({ 0 }));
    QCOMPARE(cursor.getPages(Filter::Confirmed), std::vector<PDFInteger>({ 0, 2 }));
    QCOMPARE(cursor.getCounts().toReview, qint64(5));

    // The result of a page is dropped: its words leave the counts
    session->clearPageResult(0);
    QCOMPARE(cursor.getCounts().words, qint64(2));
    QCOMPARE(cursor.getCounts().toReview, qint64(0));
    QVERIFY(cursor.getPages(Filter::ToReview).empty());
    QCOMPARE(cursor.getPages(Filter::AllWords), std::vector<PDFInteger>({ 2 }));
}

void OCRReviewTest::orderOfTheReview()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(4));
    PDFOCRReviewCursor cursor(&state, nullptr);

    // No result: no word to review
    QVERIFY(!cursor.findWordToReview(PDFOCRReviewWord(), true).isValid());
    QVERIFY(!cursor.moveToWordToReview(true));

    QVERIFY(setResult(&state, createResult(0, getSampleLines())));
    QVERIFY(setResult(&state, createResult(1, { { { QStringLiteral("fine"), 99.0, 1 } } })));
    QVERIFY(setResult(&state, createResult(2, { { { QStringLiteral("ok"), 99.0, 1 }, { QStringLiteral("bad"), 10.0, 1 } } })));

    auto reference = [&state](PDFInteger pageIndex, const QString& text)
    {
        return PDFOCRReviewWord{ pageIndex, wordId(&state, pageIndex, text) };
    };
    auto next = [&cursor](const PDFOCRReviewWord& from) { return cursor.findWordToReview(from, true); };
    auto previous = [&cursor](const PDFOCRReviewWord& from) { return cursor.findWordToReview(from, false); };

    // Forward: the reading order of a page, then the next page with a word to review, then around
    QCOMPARE(next(PDFOCRReviewWord()), reference(0, QStringLiteral("summarizes")));
    QCOMPARE(next(reference(0, QStringLiteral("summarizes"))), reference(0, QStringLiteral("deve1oped")));
    QCOMPARE(next(reference(0, QStringLiteral("deve1oped"))), reference(0, QStringLiteral("%")));
    QCOMPARE(next(reference(0, QStringLiteral("%"))), reference(0, QStringLiteral("Nordic")));
    QCOMPARE(next(reference(0, QStringLiteral("x"))), reference(0, QStringLiteral("fifty")));
    QCOMPARE(next(reference(0, QStringLiteral("fifty"))), reference(2, QStringLiteral("bad")));
    QCOMPARE(next(reference(2, QStringLiteral("bad"))), reference(0, QStringLiteral("summarizes")));

    // From a word that is not to review
    QCOMPARE(next(reference(0, QStringLiteral("This"))), reference(0, QStringLiteral("summarizes")));
    QCOMPARE(next(reference(0, QStringLiteral("during"))), reference(0, QStringLiteral("%")));
    QCOMPARE(next(reference(1, QStringLiteral("fine"))), reference(2, QStringLiteral("bad")));
    QCOMPARE(next(reference(2, QStringLiteral("ok"))), reference(2, QStringLiteral("bad")));

    // Backward
    QCOMPARE(previous(PDFOCRReviewWord()), reference(2, QStringLiteral("bad")));
    QCOMPARE(previous(reference(2, QStringLiteral("bad"))), reference(0, QStringLiteral("fifty")));
    QCOMPARE(previous(reference(0, QStringLiteral("fifty"))), reference(0, QStringLiteral("x")));
    QCOMPARE(previous(reference(0, QStringLiteral("during"))), reference(0, QStringLiteral("deve1oped")));
    QCOMPARE(previous(reference(0, QStringLiteral("summarizes"))), reference(2, QStringLiteral("bad")));
    QCOMPARE(previous(reference(0, QStringLiteral("This"))), reference(2, QStringLiteral("bad")));

    // From a page ("Review N Words" from the page the canvas shows): before its first word, after its last
    QCOMPARE(next(PDFOCRReviewWord{ 0, 0 }), reference(0, QStringLiteral("summarizes")));
    QCOMPARE(next(PDFOCRReviewWord{ 1, 0 }), reference(2, QStringLiteral("bad")));
    QCOMPARE(next(PDFOCRReviewWord{ 3, 0 }), reference(0, QStringLiteral("summarizes")));
    QCOMPARE(previous(PDFOCRReviewWord{ 0, 0 }), reference(0, QStringLiteral("fifty")));
    QCOMPARE(previous(PDFOCRReviewWord{ 1, 0 }), reference(0, QStringLiteral("fifty")));

    // The cursor moves along it
    QVERIFY(cursor.setCurrentWord(0, wordId(&state, 0, QStringLiteral("fifty"))));
    QVERIFY(cursor.moveToWordToReview(true));
    QCOMPARE(cursor.getCurrentWord(), reference(2, QStringLiteral("bad")));
    QVERIFY(cursor.moveToWordToReview(false));
    QCOMPARE(cursor.getCurrentWord(), reference(0, QStringLiteral("fifty")));

    // The only word to review is its own neighbor: the cursor does not move
    state.getSession()->clearPageResult(0);
    QCOMPARE(next(reference(2, QStringLiteral("bad"))), reference(2, QStringLiteral("bad")));
    QCOMPARE(previous(reference(2, QStringLiteral("bad"))), reference(2, QStringLiteral("bad")));
    QVERIFY(cursor.setCurrentWord(2, wordId(&state, 2, QStringLiteral("bad"))));
    QVERIFY(!cursor.moveToWordToReview(true));
    QVERIFY(!cursor.moveToWordToReview(false));
    QCOMPARE(cursor.getCurrentWord(), reference(2, QStringLiteral("bad")));

    // From another word the only one is reached
    QVERIFY(cursor.setCurrentWord(2, wordId(&state, 2, QStringLiteral("ok"))));
    QVERIFY(cursor.moveToWordToReview(false));
    QCOMPARE(cursor.getCurrentWord(), reference(2, QStringLiteral("bad")));
}

void OCRReviewTest::currentWord()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(3));
    QVERIFY(setResult(&state, createResult(0, getSampleLines())));
    PDFOCRReviewCursor cursor(&state, nullptr);
    QSignalSpy spy(&cursor, &PDFOCRReviewCursor::currentWordChanged);

    QVERIFY(!cursor.hasCurrentWord());
    QVERIFY(!cursor.getCurrentWord().isValid());

    // Any word of a page of the review, also one that needs no review
    const int chapter = wordId(&state, 0, QStringLiteral("chapter"));
    QVERIFY(cursor.setCurrentWord(0, chapter));
    QVERIFY(cursor.hasCurrentWord());
    QCOMPARE(cursor.getCurrentWord(), (PDFOCRReviewWord{ 0, chapter }));
    QCOMPARE(spy.count(), 1);

    // The same word again is no change
    QVERIFY(cursor.setCurrentWord(0, chapter));
    QCOMPARE(spy.count(), 1);

    // No such word, a page without a result, no page: refused, nothing changes
    QVERIFY(!cursor.setCurrentWord(0, 9999));
    QVERIFY(!cursor.setCurrentWord(0, 0));
    QVERIFY(!cursor.setCurrentWord(1, chapter));
    QVERIFY(!cursor.setCurrentWord(-1, chapter));
    QVERIFY(!cursor.setCurrentWord(7, chapter));
    QCOMPARE(cursor.getCurrentWord(), (PDFOCRReviewWord{ 0, chapter }));
    QCOMPARE(spy.count(), 1);

    cursor.clearCurrentWord();
    QVERIFY(!cursor.hasCurrentWord());
    QCOMPARE(spy.count(), 2);
    cursor.clearCurrentWord();
    QCOMPARE(spy.count(), 2);
}

void OCRReviewTest::filterIsOnlyAView()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(1));
    QVERIFY(setResult(&state, createResult(0, getSampleLines())));
    PDFOCRReviewCursor cursor(&state, nullptr);
    QSignalSpy spy(&cursor, &PDFOCRReviewCursor::filterChanged);

    // The tree starts with the words to review (frame convert-ocr-review)
    QCOMPARE(cursor.getFilter(), PDFOCRReviewFilter::ToReview);
    const PDFOCRReviewCounts counts = cursor.getCounts();
    const PDFOCRReviewWord first = cursor.findWordToReview(PDFOCRReviewWord(), true);

    cursor.setFilter(PDFOCRReviewFilter::Confirmed);
    QCOMPARE(cursor.getFilter(), PDFOCRReviewFilter::Confirmed);
    QCOMPARE(spy.count(), 1);
    cursor.setFilter(PDFOCRReviewFilter::Confirmed);
    QCOMPARE(spy.count(), 1);

    // The filter changes neither a count nor the order of the review
    QCOMPARE(cursor.getCounts(), counts);
    QCOMPARE(cursor.findWordToReview(PDFOCRReviewWord(), true), first);
}

void OCRReviewTest::criteriaChange()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(1));
    QVERIFY(setResult(&state, createResult(0, getSampleLines())));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewCursor cursor(&state, nullptr);
    QCOMPARE(cursor.getCounts().toReview, qint64(7));
    QCOMPARE(cursor.getCountedPageCount(), qint64(1));

    // A setting that is no criterion of the review counts nothing again
    PDFOCRConfiguration configuration = session->getConfiguration();
    configuration.keepReviewDataInDocument = !configuration.keepReviewDataInDocument;
    session->setConfiguration(configuration);
    QCOMPARE(cursor.getCounts().toReview, qint64(7));
    QCOMPARE(cursor.getCountedPageCount(), qint64(1));

    // The threshold 65: summarizes (78) and fifty (70) need no review any more; deve1oped (61), x (50) do
    configuration.reviewThreshold = 65.0;
    session->setConfiguration(configuration);
    QCOMPARE(cursor.getCounts().toReview, qint64(5));
    QCOMPARE(cursor.getCounts().belowThreshold, qint64(2));
    QCOMPARE(cursor.getCountedPageCount(), qint64(2));
    QCOMPARE(cursor.getCriteria().threshold, 65.0);

    // A user word: Nordic is accepted
    configuration.userWords << QStringLiteral("Nordic");
    session->setConfiguration(configuration);
    QCOMPARE(cursor.getCounts().toReview, qint64(4));
    QCOMPARE(cursor.getCounts().outsideDictionary, qint64(2));

    // The dictionary is not asked: rnarket (90) needs no review, deve1oped (61) still does
    configuration.reviewOutsideDictionary = false;
    session->setConfiguration(configuration);
    QCOMPARE(cursor.getCounts().toReview, qint64(3));   // deve1oped, %, x
    QCOMPARE(cursor.findWordToReview(PDFOCRReviewWord(), true), (PDFOCRReviewWord{ 0, wordId(&state, 0, QStringLiteral("deve1oped")) }));
}

void OCRReviewTest::reviewChangedOncePerTurn()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(3));
    PDFOCRReviewCursor cursor(&state, nullptr);
    QCoreApplication::processEvents();
    QSignalSpy spy(&cursor, &PDFOCRReviewCursor::reviewChanged);

    // Three pages get results, two words are decided: nothing is reported inside of the calls,
    // one report comes from the event loop
    for (PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        QVERIFY(setResult(&state, createResult(pageIndex, getSampleLines())));
    }
    QVERIFY(state.getSession()->setWordReviewState(0, wordId(&state, 0, QStringLiteral("x")), PDFOCRReviewState::Confirmed));
    QVERIFY(state.getSession()->setWordReviewState(2, wordId(&state, 2, QStringLiteral("x")), PDFOCRReviewState::Discarded));
    QCOMPARE(spy.count(), 0);
    QCoreApplication::processEvents();
    QCOMPARE(spy.count(), 1);
    QCOMPARE(cursor.getCounts().toReview, qint64(19));

    // Nothing changed: nothing is reported
    QCoreApplication::processEvents();
    QCOMPARE(spy.count(), 1);

    // A new revision (a bulk change), a criterion: one report each turn
    setUp(&state, createEmptyDocument(3));
    QCoreApplication::processEvents();
    QCOMPARE(spy.count(), 2);

    PDFOCRConfiguration configuration = state.getSession()->getConfiguration();
    configuration.reviewThreshold = 10.0;
    state.getSession()->setConfiguration(configuration);
    QCOMPARE(spy.count(), 2);
    QCoreApplication::processEvents();
    QCOMPARE(spy.count(), 3);

    // A move of the cursor is no change of the review
    QVERIFY(cursor.setCurrentWord(1, wordId(&state, 1, QStringLiteral("This"))));
    QCoreApplication::processEvents();
    QCOMPARE(spy.count(), 3);
}

void OCRReviewTest::twoThousandPages()
{
    // A document of 2 000 pages, three words each, the middle one to review: 6 000 words
    const int pageCount = 2000;
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(pageCount));
    for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        QVERIFY(setResult(&state, createResult(pageIndex, { { { QStringLiteral("first"), 99.0, 1 }, { QStringLiteral("doubt"), 40.0, 1 }, { QStringLiteral("last"), 99.0, 1 } } })));
    }
    PDFOCRReviewCursor cursor(&state, nullptr);

    // The first read counts every page once
    QCOMPARE(cursor.getCounts().words, qint64(3 * pageCount));
    QCOMPARE(cursor.getCounts().toReview, qint64(pageCount));
    QCOMPARE(cursor.getPageCount(PDFOCRReviewFilter::ToReview), pageCount);
    QCOMPARE(cursor.getCountedPageCount(), qint64(pageCount));

    // The whole review is walked page by page and around; no page is counted again by it
    for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        QVERIFY(cursor.execute(PDFOCRReviewCommand::Skip).isMoved);
        QCOMPARE(cursor.getCurrentWord().pageIndex, pageIndex);
        QCOMPARE(currentText(&state, cursor), QStringLiteral("doubt"));
    }
    QVERIFY(cursor.execute(PDFOCRReviewCommand::Skip).isMoved);
    QCOMPARE(cursor.getCurrentWord().pageIndex, PDFInteger(0));
    QVERIFY(cursor.execute(PDFOCRReviewCommand::Previous).isMoved);
    QCOMPARE(cursor.getCurrentWord().pageIndex, PDFInteger(pageCount - 1));
    QCOMPARE(cursor.getCountedPageCount(), qint64(pageCount));

    // A decision counts its page again and no other one - fifty decisions, fifty pages
    for (PDFInteger pageIndex = 1000; pageIndex < 1050; ++pageIndex)
    {
        QVERIFY(cursor.setCurrentWord(pageIndex, wordId(&state, pageIndex, QStringLiteral("doubt"))));
        const PDFOCRReviewCommandResult result = cursor.execute(PDFOCRReviewCommand::ConfirmAndNext);
        QVERIFY(result.isEdited);
        QCOMPARE(cursor.getCurrentWord().pageIndex, pageIndex + 1);
        QCOMPARE(cursor.getCounts().toReview, qint64(pageCount - (pageIndex - 999)));
    }
    QCOMPARE(cursor.getCountedPageCount(), qint64(pageCount + 50));
    QCOMPARE(cursor.getPageCount(PDFOCRReviewFilter::ToReview), pageCount - 50);

    // The page pass delivers data of pages (no result changes): each page is looked at once more at most
    for (PDFInteger pageIndex = 0; pageIndex < 100; ++pageIndex)
    {
        QVERIFY(state.setPageAnalysis(state.getRevision(), pageIndex, PDFOCRPageAnalysis()));
    }
    QCOMPARE(cursor.getCounts().toReview, qint64(pageCount - 50));
    QCOMPARE(cursor.getCountedPageCount(), qint64(pageCount + 150));

    // Bulk changes: however many, ONE walk at the next read
    for (int i = 0; i < 3; ++i)
    {
        Q_EMIT state.pagesChanged();
    }
    QCOMPARE(cursor.getCounts().toReview, qint64(pageCount - 50));
    QCOMPARE(cursor.getCounts().words, qint64(3 * pageCount));
    QCOMPARE(cursor.getCountedPageCount(), qint64(2 * pageCount + 150));
}

void OCRReviewTest::loadedTextLayer()
{
    // Frame convert-ocr-reopened: the text layer of the document read back without review data -
    // its words come from the document, have no score and are not reviewed
    PDFOCRPageResult result = createResult(0, { { { QStringLiteral("Loaded") }, { QStringLiteral("text") }, { QStringLiteral("layer") } } });
    for (PDFOCRWord* word : result.getWords())
    {
        word->textOrigin = PDFOCRTextOrigin::Imported;
        word->geometryOrigin = PDFOCRGeometryOrigin::Imported;
        word->confidence = PDFOCRConfidence::unknown();
        word->inDictionary.reset();
    }

    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(1));
    QVERIFY(setResult(&state, std::move(result)));
    PDFOCRReviewCursor cursor(&state, nullptr);

    // "Unknown confidence 3 · to review 3": every word is to review
    PDFOCRReviewCounts counts = cursor.getCounts();
    QCOMPARE(counts.words, qint64(3));
    QCOMPARE(counts.toReview, qint64(3));
    QCOMPARE(counts.unknownConfidence, qint64(3));
    QCOMPARE(counts.getReviewedCount(), qint64(0));
    QCOMPARE(counts.getConfirmableCount(), qint64(3));
    QVERIFY(!cursor.isReviewComplete());

    // "Confirm all on page…" confirms the page at once
    int confirmed = 0;
    QVERIFY(PDFOCRReviewEdits(&state).getPageEditGuard(0).isDone());
    QVERIFY(state.getSession()->confirmAllWords(0, &confirmed));
    QCOMPARE(confirmed, 3);
    counts = cursor.getCounts();
    QCOMPARE(counts.toReview, qint64(0));
    QCOMPARE(counts.confirmed, qint64(3));
    QCOMPARE(counts.unknownConfidence, qint64(3));
    QVERIFY(cursor.isReviewComplete());
}

// -------------------------------------------------------------------------
// The commands
// -------------------------------------------------------------------------

void OCRReviewTest::commandConfirmAndNext()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(1));
    QVERIFY(setResult(&state, createResult(0, getSampleLines())));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewCursor cursor(&state, nullptr);
    const int developed = wordId(&state, 0, QStringLiteral("deve1oped"));
    QVERIFY(cursor.setCurrentWord(0, developed));
    QSignalSpy spy(&cursor, &PDFOCRReviewCursor::currentWordChanged);
    QVERIFY(cursor.getCommandGuard(PDFOCRReviewCommand::ConfirmAndNext).isDone());

    // Enter: the word is confirmed, the cursor is at the next word to review; the cursor reports once
    const PDFOCRReviewCommandResult result = cursor.execute(PDFOCRReviewCommand::ConfirmAndNext);
    QVERIFY(result.outcome.isDone());
    QVERIFY(result.isEdited);
    QVERIFY(result.isMoved);
    QVERIFY(!result.isReviewComplete);
    QCOMPARE(word(&state, 0, developed)->reviewState, PDFOCRReviewState::Confirmed);
    QCOMPARE(word(&state, 0, developed)->text, QStringLiteral("deve1oped"));
    QCOMPARE(currentText(&state, cursor), QStringLiteral("%"));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(cursor.getCounts().toReview, qint64(6));
    QCOMPARE(cursor.getCounts().confirmed, qint64(1));

    // ONE undo step: the word is not reviewed again; the cursor stays where the user is
    session->undo();
    QVERIFY(!session->canUndo());
    QCOMPARE(word(&state, 0, developed)->reviewState, PDFOCRReviewState::Unreviewed);
    QCOMPARE(currentText(&state, cursor), QStringLiteral("%"));
    QCOMPARE(spy.count(), 1);

    // Enter on a word that needs no review confirms it too (any word can be chosen)
    const int chapter = wordId(&state, 0, QStringLiteral("chapter"));
    QVERIFY(cursor.setCurrentWord(0, chapter));
    const PDFOCRReviewCommandResult plain = cursor.execute(PDFOCRReviewCommand::ConfirmAndNext);
    QVERIFY(plain.isEdited);
    QCOMPARE(word(&state, 0, chapter)->reviewState, PDFOCRReviewState::Confirmed);
    QCOMPARE(currentText(&state, cursor), QStringLiteral("summarizes"));

    // Enter on a confirmed word: no step, the cursor still goes on
    QVERIFY(cursor.setCurrentWord(0, chapter));
    const PDFOCRReviewCommandResult again = cursor.execute(PDFOCRReviewCommand::ConfirmAndNext);
    QVERIFY(again.outcome.isDone());
    QVERIFY(!again.isEdited);
    QVERIFY(again.isMoved);
    QCOMPARE(currentText(&state, cursor), QStringLiteral("summarizes"));
    session->undo();
    QVERIFY(!session->canUndo());
    QCOMPARE(word(&state, 0, chapter)->reviewState, PDFOCRReviewState::Unreviewed);
}

void OCRReviewTest::commandTypedText()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(1));
    QVERIFY(setResult(&state, createResult(0, getSampleLines())));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewCursor cursor(&state, nullptr);
    const int developed = wordId(&state, 0, QStringLiteral("deve1oped"));
    QVERIFY(cursor.setCurrentWord(0, developed));
    QSignalSpy spy(&cursor, &PDFOCRReviewCursor::currentWordChanged);

    // Frame convert-ocr-review-popup-edited: "Enter saves “developed” as Corrected and goes to
    // the next word to review"
    const PDFOCRReviewCommandResult result = cursor.execute(PDFOCRReviewCommand::ConfirmAndNext, QStringLiteral(" developed "));
    QVERIFY(result.outcome.isDone());
    QVERIFY(result.isEdited);
    QVERIFY(result.isMoved);
    QCOMPARE(word(&state, 0, developed)->text, QStringLiteral("developed"));
    QCOMPARE(word(&state, 0, developed)->originalText, QStringLiteral("deve1oped"));
    QCOMPARE(word(&state, 0, developed)->reviewState, PDFOCRReviewState::Modified);
    QCOMPARE(currentText(&state, cursor), QStringLiteral("%"));
    QCOMPARE(spy.count(), 1);

    // Corrected is decided: it is no word to review, and it is one of the words done
    QCOMPARE(cursor.getCounts().toReview, qint64(6));
    QCOMPARE(cursor.getCounts().corrected, qint64(1));
    QCOMPARE(cursor.getCounts().getReviewedCount(), qint64(1));
    QVERIFY(cursor.findWordToReview(PDFOCRReviewWord{ 0, wordId(&state, 0, QStringLiteral("summarizes")) }, true) != (PDFOCRReviewWord{ 0, developed }));

    // The correction is ONE undo step (not a correction and a confirmation)
    session->undo();
    QVERIFY(!session->canUndo());
    QCOMPARE(word(&state, 0, developed)->text, QStringLiteral("deve1oped"));
    QCOMPARE(word(&state, 0, developed)->reviewState, PDFOCRReviewState::Unreviewed);
    session->redo();
    QCOMPARE(word(&state, 0, developed)->reviewState, PDFOCRReviewState::Modified);

    // Enter on the corrected word later confirms it; its text stays corrected (frame
    // convert-ocr-review-complete: "corrected by hand · Confirmed")
    QVERIFY(cursor.setCurrentWord(0, developed));
    QVERIFY(cursor.execute(PDFOCRReviewCommand::ConfirmAndNext, QStringLiteral("developed")).isEdited);
    QCOMPARE(word(&state, 0, developed)->reviewState, PDFOCRReviewState::Confirmed);
    QCOMPARE(word(&state, 0, developed)->text, QStringLiteral("developed"));
    QVERIFY(word(&state, 0, developed)->isTextModified());

    // An emptied field is no text of a word: the word is confirmed as it is
    const int fifty = wordId(&state, 0, QStringLiteral("fifty"));
    QVERIFY(cursor.setCurrentWord(0, fifty));
    QVERIFY(cursor.execute(PDFOCRReviewCommand::ConfirmAndNext, QStringLiteral("   ")).isEdited);
    QCOMPARE(word(&state, 0, fifty)->text, QStringLiteral("fifty"));
    QCOMPARE(word(&state, 0, fifty)->reviewState, PDFOCRReviewState::Confirmed);

    // A text that is no text (an unpaired surrogate), a text too long: refused, nothing changes
    const int summarizes = wordId(&state, 0, QStringLiteral("summarizes"));
    QVERIFY(cursor.setCurrentWord(0, summarizes));
    const int reportCount = spy.count();
    const QString undoText = session->getUndoText();
    for (const QString& text : { QString(1, QChar(0xD800)), QString(PDFOCRValidator::MaximumTextLength + 1, QChar('a')) })
    {
        const PDFOCRReviewCommandResult refused = cursor.execute(PDFOCRReviewCommand::ConfirmAndNext, text);
        QCOMPARE(refused.outcome.status, PDFOCRPartStatus::Refused);
        QCOMPARE(refused.outcome.reason, PDFOCRReviewCursor::getInvalidTextText());
        QVERIFY(!refused.isEdited);
        QVERIFY(!refused.isMoved);
    }
    QCOMPARE(word(&state, 0, summarizes)->text, QStringLiteral("summarizes"));
    QCOMPARE(word(&state, 0, summarizes)->reviewState, PDFOCRReviewState::Unreviewed);
    QCOMPARE(cursor.getCurrentWord(), (PDFOCRReviewWord{ 0, summarizes }));
    QCOMPARE(spy.count(), reportCount);
    QCOMPARE(session->getUndoText(), undoText);

    // A word marked Not text stays so on Enter; the cursor goes on
    const int x = wordId(&state, 0, QStringLiteral("x"));
    QVERIFY(session->setWordReviewState(0, x, PDFOCRReviewState::Discarded));
    QVERIFY(cursor.setCurrentWord(0, x));
    const PDFOCRReviewCommandResult discarded = cursor.execute(PDFOCRReviewCommand::ConfirmAndNext);
    QVERIFY(discarded.outcome.isDone());
    QVERIFY(!discarded.isEdited);
    QCOMPARE(word(&state, 0, x)->reviewState, PDFOCRReviewState::Discarded);
    QCOMPARE(currentText(&state, cursor), QStringLiteral("summarizes"));
}

void OCRReviewTest::commandTypedLine()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(1));
    QVERIFY(setResult(&state, createResult(0, getSampleLines())));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewCursor cursor(&state, nullptr);
    const int developed = wordId(&state, 0, QStringLiteral("deve1oped"));
    const int during = wordId(&state, 0, QStringLiteral("during"));
    QVERIFY(cursor.setCurrentWord(0, developed));
    QSignalSpy spy(&cursor, &PDFOCRReviewCursor::currentWordChanged);

    // Two words typed for one: the line of the word is edited, the word replaced by the typed words
    const PDFOCRReviewCommandResult result = cursor.execute(PDFOCRReviewCommand::ConfirmAndNext, QStringLiteral("deve loped"));
    QVERIFY(result.outcome.isDone());
    QVERIFY(result.isEdited);
    QVERIFY(result.isMoved);
    QCOMPARE(wordTexts(&state, 0).mid(0, 6), QStringList({ QStringLiteral("This"), QStringLiteral("chapter"), QStringLiteral("summarizes"),
                                                             QStringLiteral("deve"), QStringLiteral("loped"), QStringLiteral("during") }));
    QVERIFY(!word(&state, 0, developed));
    QCOMPARE(wordId(&state, 0, QStringLiteral("during")), during);

    // The typed words are decided by the user: the cursor is at the next word to review, reported once
    QCOMPARE(word(&state, 0, wordId(&state, 0, QStringLiteral("deve")))->reviewState, PDFOCRReviewState::Modified);
    QCOMPARE(currentText(&state, cursor), QStringLiteral("%"));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(cursor.getCounts().words, qint64(11));
    QCOMPARE(cursor.getCounts().toReview, qint64(6));
    QCOMPARE(cursor.getCounts().corrected, qint64(2));

    // ONE undo step brings the word back
    session->undo();
    QVERIFY(!session->canUndo());
    QCOMPARE(wordTexts(&state, 0).mid(0, 5), QStringList({ QStringLiteral("This"), QStringLiteral("chapter"), QStringLiteral("summarizes"),
                                                             QStringLiteral("deve1oped"), QStringLiteral("during") }));
    QVERIFY(word(&state, 0, developed));
}

void OCRReviewTest::commandNotTextAndRestore()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(1));
    QVERIFY(setResult(&state, createResult(0, getSampleLines())));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewCursor cursor(&state, nullptr);
    const int developed = wordId(&state, 0, QStringLiteral("deve1oped"));
    const PDFOCRReviewWord current{ 0, developed };
    QVERIFY(cursor.setCurrentWord(0, developed));
    QSignalSpy spy(&cursor, &PDFOCRReviewCursor::currentWordChanged);

    // Frame convert-ocr-review-popup: "Restore Original - not available: the word is not corrected"
    QCOMPARE(cursor.getCommandGuard(PDFOCRReviewCommand::RestoreOriginal).reason, PDFOCRReviewCursor::getNotCorrectedText());
    const PDFOCRReviewCommandResult notCorrected = cursor.execute(PDFOCRReviewCommand::RestoreOriginal);
    QCOMPARE(notCorrected.outcome.status, PDFOCRPartStatus::Refused);
    QVERIFY(!notCorrected.isEdited);
    QVERIFY(!session->canUndo());

    // Not Text: the word is marked, the cursor stays (one undo step)
    QVERIFY(cursor.getCommandGuard(PDFOCRReviewCommand::NotText).isDone());
    const PDFOCRReviewCommandResult notText = cursor.execute(PDFOCRReviewCommand::NotText);
    QVERIFY(notText.outcome.isDone());
    QVERIFY(notText.isEdited);
    QVERIFY(!notText.isMoved);
    QCOMPARE(word(&state, 0, developed)->reviewState, PDFOCRReviewState::Discarded);
    QCOMPARE(cursor.getCurrentWord(), current);
    QCOMPARE(cursor.getCounts().notText, qint64(1));
    QCOMPARE(cursor.getCounts().toReview, qint64(6));

    // Again: nothing to do, no second step
    QVERIFY(!cursor.execute(PDFOCRReviewCommand::NotText).isEdited);
    session->undo();
    QVERIFY(!session->canUndo());
    session->redo();

    // Restore Original takes the mark back: a word again, not reviewed
    QVERIFY(cursor.getCommandGuard(PDFOCRReviewCommand::RestoreOriginal).isDone());
    const PDFOCRReviewCommandResult unmarked = cursor.execute(PDFOCRReviewCommand::RestoreOriginal);
    QVERIFY(unmarked.isEdited);
    QVERIFY(!unmarked.isMoved);
    QCOMPARE(word(&state, 0, developed)->reviewState, PDFOCRReviewState::Unreviewed);
    QCOMPARE(cursor.getCounts().toReview, qint64(7));

    // A corrected word gets its recognized text back (frame convert-ocr-review-popup-corrected)
    QVERIFY(cursor.execute(PDFOCRReviewCommand::ConfirmAndNext, QStringLiteral("developed")).isEdited);
    QVERIFY(cursor.setCurrentWord(0, developed));
    QVERIFY(cursor.getCommandGuard(PDFOCRReviewCommand::RestoreOriginal).isDone());
    const PDFOCRReviewCommandResult restored = cursor.execute(PDFOCRReviewCommand::RestoreOriginal);
    QVERIFY(restored.outcome.isDone());
    QVERIFY(restored.isEdited);
    QVERIFY(!restored.isMoved);
    QCOMPARE(word(&state, 0, developed)->text, QStringLiteral("deve1oped"));
    QCOMPARE(word(&state, 0, developed)->reviewState, PDFOCRReviewState::Unreviewed);
    QCOMPARE(cursor.getCurrentWord(), current);

    // A confirmed word that was not corrected has nothing to restore (frame convert-ocr-review-popup-word)
    QVERIFY(session->setWordReviewState(0, developed, PDFOCRReviewState::Confirmed));
    QCOMPARE(cursor.getCommandGuard(PDFOCRReviewCommand::RestoreOriginal).reason, PDFOCRReviewCursor::getNotCorrectedText());
    QVERIFY(!cursor.execute(PDFOCRReviewCommand::RestoreOriginal).isEdited);
    QCOMPARE(word(&state, 0, developed)->reviewState, PDFOCRReviewState::Confirmed);

    // A word added by hand has no recognized text
    int inserted = 0;
    QVERIFY(session->insertWord(0, session->getPage(0)->findLineOfWord(developed)->id, developed, QStringLiteral("rapidly"), PDFOCRQuad(), &inserted));
    QVERIFY(cursor.setCurrentWord(0, inserted));
    QCOMPARE(cursor.getCommandGuard(PDFOCRReviewCommand::RestoreOriginal).reason, PDFOCRReviewCursor::getNoOriginalText());
    QVERIFY(PDFOCRReviewCursor::getNoOriginalText() != PDFOCRReviewCursor::getNotCorrectedText());
}

void OCRReviewTest::commandSkipAndPrevious()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(2));
    QVERIFY(setResult(&state, createResult(0, { { { QStringLiteral("one"), 10.0, 1 }, { QStringLiteral("fine"), 99.0, 1 }, { QStringLiteral("two"), 20.0, 1 } } })));
    QVERIFY(setResult(&state, createResult(1, { { { QStringLiteral("three"), 30.0, 1 } } })));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewCursor cursor(&state, nullptr);
    QSignalSpy spy(&cursor, &PDFOCRReviewCursor::currentWordChanged);

    // Without a current word Skip starts at the first word to review, Previous at the last
    QVERIFY(cursor.getCommandGuard(PDFOCRReviewCommand::Skip).isDone());
    PDFOCRReviewCommandResult result = cursor.execute(PDFOCRReviewCommand::Skip);
    QVERIFY(result.outcome.isDone());
    QVERIFY(result.isMoved);
    QVERIFY(!result.isEdited);
    QCOMPARE(currentText(&state, cursor), QStringLiteral("one"));
    QCOMPARE(spy.count(), 1);

    QVERIFY(cursor.execute(PDFOCRReviewCommand::Skip).isMoved);
    QCOMPARE(currentText(&state, cursor), QStringLiteral("two"));
    QVERIFY(cursor.execute(PDFOCRReviewCommand::Skip).isMoved);
    QCOMPARE(currentText(&state, cursor), QStringLiteral("three"));
    QVERIFY(cursor.execute(PDFOCRReviewCommand::Skip).isMoved);
    QCOMPARE(currentText(&state, cursor), QStringLiteral("one"));
    QVERIFY(cursor.execute(PDFOCRReviewCommand::Previous).isMoved);
    QCOMPARE(currentText(&state, cursor), QStringLiteral("three"));
    QVERIFY(cursor.execute(PDFOCRReviewCommand::Previous).isMoved);
    QCOMPARE(currentText(&state, cursor), QStringLiteral("two"));
    QCOMPARE(spy.count(), 6);

    // No word was changed by it
    QVERIFY(!session->canUndo());
    QCOMPARE(cursor.getCounts().toReview, qint64(3));

    // The only word to review: there is no other one
    QVERIFY(session->setWordReviewState(0, wordId(&state, 0, QStringLiteral("one")), PDFOCRReviewState::Confirmed));
    QVERIFY(session->setWordReviewState(1, wordId(&state, 1, QStringLiteral("three")), PDFOCRReviewState::Confirmed));
    for (const PDFOCRReviewCommand command : { PDFOCRReviewCommand::Skip, PDFOCRReviewCommand::Previous })
    {
        QCOMPARE(cursor.getCommandGuard(command).reason, PDFOCRReviewCursor::getNoOtherWordText());
        result = cursor.execute(command);
        QCOMPARE(result.outcome.status, PDFOCRPartStatus::Refused);
        QCOMPARE(result.outcome.reason, PDFOCRReviewCursor::getNoOtherWordText());
        QVERIFY(!result.isMoved);
        QVERIFY(!result.isReviewComplete);
    }
    QCOMPARE(currentText(&state, cursor), QStringLiteral("two"));
    QCOMPARE(spy.count(), 6);
    QCOMPARE(PDFOCRReviewCursor::getNoOtherWordText(), QStringLiteral("No other word requires a review"));

    // From a word that needs no review the only one is the next
    QVERIFY(cursor.setCurrentWord(0, wordId(&state, 0, QStringLiteral("fine"))));
    QVERIFY(cursor.execute(PDFOCRReviewCommand::Skip).isMoved);
    QCOMPARE(currentText(&state, cursor), QStringLiteral("two"));

    // No word to review at all: the review is complete
    QVERIFY(session->setWordReviewState(0, wordId(&state, 0, QStringLiteral("two")), PDFOCRReviewState::Confirmed));
    result = cursor.execute(PDFOCRReviewCommand::Skip);
    QCOMPARE(result.outcome.status, PDFOCRPartStatus::Refused);
    QVERIFY(result.isReviewComplete);
    QCOMPARE(currentText(&state, cursor), QStringLiteral("two"));
}

void OCRReviewTest::commandRefusedByTheGuard()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(2));
    QVERIFY(setResult(&state, createResult(0, { { { QStringLiteral("one"), 10.0, 1 }, { QStringLiteral("two"), 20.0, 1 } } })));
    QVERIFY(setResult(&state, createResult(1, { { { QStringLiteral("three"), 30.0, 1 } } })));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewCursor cursor(&state, nullptr);

    // No word is chosen
    for (const PDFOCRReviewCommand command : { PDFOCRReviewCommand::ConfirmAndNext, PDFOCRReviewCommand::NotText, PDFOCRReviewCommand::RestoreOriginal })
    {
        QCOMPARE(cursor.getCommandGuard(command).reason, PDFOCRReviewCursor::getNoWordSelectedText());
        QCOMPARE(cursor.execute(command).outcome.status, PDFOCRPartStatus::Refused);
    }

    const int one = wordId(&state, 0, QStringLiteral("one"));
    QVERIFY(cursor.setCurrentWord(0, one));
    QSignalSpy spy(&cursor, &PDFOCRReviewCursor::currentWordChanged);

    // The page of the word is recognized again: every edit is refused with the reason of the
    // guard, nothing changes and the cursor does not move
    QVERIFY(state.setActivity(PDFOCRActivity::Recognizing));
    QVERIFY(state.setPagesInWork(state.getRevision(), { 0 }));
    const QString inWork = PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::InWork, 0);
    for (const PDFOCRReviewCommand command : { PDFOCRReviewCommand::ConfirmAndNext, PDFOCRReviewCommand::NotText, PDFOCRReviewCommand::RestoreOriginal })
    {
        QCOMPARE(cursor.getCommandGuard(command).reason, inWork);
        const PDFOCRReviewCommandResult result = cursor.execute(command, QStringLiteral("typed"));
        QCOMPARE(result.outcome.status, PDFOCRPartStatus::Refused);
        QCOMPARE(result.outcome.reason, inWork);
        QVERIFY(!result.isEdited);
        QVERIFY(!result.isMoved);
    }
    QCOMPARE(word(&state, 0, one)->text, QStringLiteral("one"));
    QCOMPARE(word(&state, 0, one)->reviewState, PDFOCRReviewState::Unreviewed);
    QVERIFY(!session->canUndo());
    QCOMPARE(cursor.getCurrentWord(), (PDFOCRReviewWord{ 0, one }));
    QCOMPARE(spy.count(), 0);

    // The words of the page stay counted and reachable; a page that is not in work is reviewed
    QCOMPARE(cursor.getCounts().toReview, qint64(3));
    QVERIFY(cursor.execute(PDFOCRReviewCommand::Skip).isMoved);
    QVERIFY(cursor.execute(PDFOCRReviewCommand::Skip).isMoved);
    QCOMPARE(currentText(&state, cursor), QStringLiteral("three"));
    QVERIFY(cursor.execute(PDFOCRReviewCommand::ConfirmAndNext).isEdited);
    QCOMPARE(word(&state, 1, wordId(&state, 1, QStringLiteral("three")))->reviewState, PDFOCRReviewState::Confirmed);

    // The text layer is written: every page is refused
    QVERIFY(state.setActivity(PDFOCRActivity::None));
    QVERIFY(state.setPagesInWork(state.getRevision(), { }));
    QVERIFY(state.setActivity(PDFOCRActivity::Applying));
    QVERIFY(cursor.setCurrentWord(0, one));
    const PDFOCRReviewCommandResult applying = cursor.execute(PDFOCRReviewCommand::NotText);
    QCOMPARE(applying.outcome.reason, PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::Applying, 0));
    QCOMPARE(word(&state, 0, one)->reviewState, PDFOCRReviewState::Unreviewed);
    QVERIFY(state.setActivity(PDFOCRActivity::None));
    QVERIFY(cursor.execute(PDFOCRReviewCommand::NotText).isEdited);
}

void OCRReviewTest::reviewComplete()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(2));
    PDFOCRReviewCursor cursor(&state, nullptr);

    // Nothing recognized: nothing is complete
    QVERIFY(!cursor.isReviewComplete());

    QVERIFY(setResult(&state, createResult(0, { { { QStringLiteral("one"), 10.0, 1 }, { QStringLiteral("fine"), 99.0, 1 } } })));
    QVERIFY(setResult(&state, createResult(1, { { { QStringLiteral("two"), 20.0, 1 } } })));
    QVERIFY(!cursor.isReviewComplete());

    QVERIFY(cursor.execute(PDFOCRReviewCommand::Skip).isMoved);
    PDFOCRReviewCommandResult result = cursor.execute(PDFOCRReviewCommand::ConfirmAndNext, QStringLiteral("won"));
    QVERIFY(result.isEdited);
    QVERIFY(!result.isReviewComplete);
    QCOMPARE(currentText(&state, cursor), QStringLiteral("two"));

    // The last word to review is decided (frame convert-ocr-review-complete): the command says so,
    // the cursor stays at the word
    result = cursor.execute(PDFOCRReviewCommand::ConfirmAndNext);
    QVERIFY(result.outcome.isDone());
    QVERIFY(result.isEdited);
    QVERIFY(!result.isMoved);
    QVERIFY(result.isReviewComplete);
    QVERIFY(cursor.isReviewComplete());
    QCOMPARE(currentText(&state, cursor), QStringLiteral("two"));
    QCOMPARE(cursor.getCounts().toReview, qint64(0));
    QCOMPARE(cursor.getCounts().getReviewedCount(), qint64(2));
    QVERIFY(cursor.getPages(PDFOCRReviewFilter::ToReview).empty());

    // Restore Original of the corrected word: a word is to review again
    QVERIFY(cursor.setCurrentWord(0, wordId(&state, 0, QStringLiteral("won"))));
    result = cursor.execute(PDFOCRReviewCommand::RestoreOriginal);
    QVERIFY(result.isEdited);
    QVERIFY(!result.isReviewComplete);
    QVERIFY(!cursor.isReviewComplete());
}

// -------------------------------------------------------------------------
// The cursor follows the state
// -------------------------------------------------------------------------

void OCRReviewTest::cursorFollowsMergeAndSplit()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(1));
    QVERIFY(setResult(&state, createResult(0, { { { QStringLiteral("one") }, { QStringLiteral("two") }, { QStringLiteral("three") }, { QStringLiteral("four") } } })));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewCursor cursor(&state, nullptr);
    const int two = wordId(&state, 0, QStringLiteral("two"));
    const int three = wordId(&state, 0, QStringLiteral("three"));
    QVERIFY(cursor.setCurrentWord(0, three));
    QSignalSpy spy(&cursor, &PDFOCRReviewCursor::currentWordChanged);

    // The current word is merged with its neighbor (a call of the session after the guard - the
    // cursor is told nothing): the merged word is the current one
    int merged = 0;
    QVERIFY(session->mergeWords(0, two, three, &merged));
    QCOMPARE(cursor.getCurrentWord(), (PDFOCRReviewWord{ 0, merged }));
    QCOMPARE(currentText(&state, cursor), QStringLiteral("twothree"));
    QCOMPARE(spy.count(), 1);

    // The Undo of the merge: the first of the two words it was made of
    session->undo();
    QCOMPARE(cursor.getCurrentWord(), (PDFOCRReviewWord{ 0, two }));
    QCOMPARE(spy.count(), 2);

    // The Redo: the merged word again
    session->redo();
    QCOMPARE(cursor.getCurrentWord(), (PDFOCRReviewWord{ 0, merged }));
    QCOMPARE(spy.count(), 3);

    // A split of the current word: its first part
    int right = 0;
    QVERIFY(session->splitWord(0, merged, 3, &right));
    QCOMPARE(currentText(&state, cursor), QStringLiteral("two"));
    QVERIFY(cursor.getCurrentWord().wordId != right);
    QVERIFY(cursor.getCurrentWord().wordId != merged);
    QCOMPARE(spy.count(), 4);

    // An edit of another word leaves the cursor alone
    QVERIFY(session->setWordText(0, wordId(&state, 0, QStringLiteral("four")), QStringLiteral("for")));
    QCOMPARE(currentText(&state, cursor), QStringLiteral("two"));
    QCOMPARE(spy.count(), 4);
    session->undo();

    // The second part of the split is current and the split is undone: the word the part was
    // made of - not the word that stands at the place of the part now ("four")
    QVERIFY(cursor.setCurrentWord(0, right));
    QCOMPARE(currentText(&state, cursor), QStringLiteral("three"));
    session->undo();
    QCOMPARE(wordTexts(&state, 0), QStringList({ QStringLiteral("one"), QStringLiteral("twothree"), QStringLiteral("four") }));
    QCOMPARE(cursor.getCurrentWord(), (PDFOCRReviewWord{ 0, merged }));
}

void OCRReviewTest::cursorFollowsRemovals()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(1));
    QVERIFY(setResult(&state, createResult(0, { { { QStringLiteral("one") }, { QStringLiteral("two") }, { QStringLiteral("three") } },
                                                { { QStringLiteral("four") }, { QStringLiteral("five") } } })));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewCursor cursor(&state, nullptr);
    QVERIFY(cursor.setCurrentWord(0, wordId(&state, 0, QStringLiteral("two"))));
    QSignalSpy spy(&cursor, &PDFOCRReviewCursor::currentWordChanged);

    // The current word is deleted: the word that stands at its place now
    QVERIFY(session->removeWord(0, wordId(&state, 0, QStringLiteral("two"))));
    QCOMPARE(currentText(&state, cursor), QStringLiteral("three"));
    QCOMPARE(spy.count(), 1);

    // Its Undo leaves the cursor at the word it is on
    session->undo();
    QCOMPARE(currentText(&state, cursor), QStringLiteral("three"));
    QCOMPARE(spy.count(), 1);

    // A word inserted and chosen, then its insertion undone: the place again
    int inserted = 0;
    const int three = wordId(&state, 0, QStringLiteral("three"));
    QVERIFY(session->insertWord(0, session->getPage(0)->findLineOfWord(three)->id, three, QStringLiteral("new"), PDFOCRQuad(), &inserted));
    QVERIFY(cursor.setCurrentWord(0, inserted));
    session->undo();
    QCOMPARE(currentText(&state, cursor), QStringLiteral("four"));

    // The line of the current word is deleted (the emptied field Line): the place in what is left
    QVERIFY(cursor.setCurrentWord(0, wordId(&state, 0, QStringLiteral("five"))));
    QVERIFY(session->removeLine(0, session->getPage(0)->findLineOfWord(wordId(&state, 0, QStringLiteral("five")))->id));
    QCOMPARE(wordTexts(&state, 0), QStringList({ QStringLiteral("one"), QStringLiteral("two"), QStringLiteral("three") }));
    QCOMPARE(currentText(&state, cursor), QStringLiteral("three"));

    // The last words of the page go: no current word
    const int reportCount = spy.count();
    QVERIFY(session->removeLine(0, session->getPage(0)->findLineOfWord(wordId(&state, 0, QStringLiteral("three")))->id));
    QVERIFY(wordTexts(&state, 0).isEmpty());
    QVERIFY(!cursor.hasCurrentWord());
    QCOMPARE(spy.count(), reportCount + 1);

    // The result of the page is dropped while a word is current
    session->undo();
    QVERIFY(cursor.setCurrentWord(0, wordId(&state, 0, QStringLiteral("one"))));
    session->clearPageResult(0);
    QVERIFY(!cursor.hasCurrentWord());
}

void OCRReviewTest::cursorFollowsRerun()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(1));
    QVERIFY(setResult(&state, createResult(0, { { { QStringLiteral("one") }, { QStringLiteral("deve1oped"), 61.0, 0 }, { QStringLiteral("three") } },
                                                { { QStringLiteral("tail") } } })));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewCursor cursor(&state, nullptr);
    const int developed = wordId(&state, 0, QStringLiteral("deve1oped"));
    QVERIFY(cursor.setCurrentWord(0, developed));

    auto create = [](const QString& text, const QRectF& rectangle)
    {
        PDFOCRWord word;
        word.text = text;
        word.originalText = text;
        word.quad = PDFOCRQuad::fromRect(rectangle);
        word.confidence = PDFOCRConfidence::fromRaw(90.0, 0.0, 100.0, PDFOCRConfidenceLevel::Word);
        return word;
    };

    // The word is recognized again and replaced: the cursor is at the word that replaced it
    QVERIFY(session->replaceWord(0, developed, { create(QStringLiteral("developed"), QRectF(70, 700, 40, 12)) }));
    QVERIFY(!word(&state, 0, developed));
    QCOMPARE(currentText(&state, cursor), QStringLiteral("developed"));

    // The line is recognized again: the word at the place of the current one
    const int lineId = session->getPage(0)->findLineOfWord(cursor.getCurrentWord().wordId)->id;
    QVERIFY(session->replaceLineWords(0, lineId, { create(QStringLiteral("uno"), QRectF(20, 700, 40, 12)), create(QStringLiteral("due"), QRectF(70, 700, 40, 12)),
                                                    create(QStringLiteral("tre"), QRectF(120, 700, 40, 12)) }));
    QCOMPARE(currentText(&state, cursor), QStringLiteral("due"));

    // A shorter line: the place of the word belongs to the next line now ("tail") - the cursor is
    // at the first word of the line that replaced its own
    QVERIFY(cursor.setCurrentWord(0, wordId(&state, 0, QStringLiteral("tre"))));
    const int newLineId = session->getPage(0)->findLineOfWord(cursor.getCurrentWord().wordId)->id;
    QVERIFY(session->replaceLineWords(0, newLineId, { create(QStringLiteral("solo"), QRectF(20, 700, 40, 12)), create(QStringLiteral("duo"), QRectF(70, 700, 40, 12)) }));
    QCOMPARE(wordTexts(&state, 0), QStringList({ QStringLiteral("solo"), QStringLiteral("duo"), QStringLiteral("tail") }));
    QCOMPARE(currentText(&state, cursor), QStringLiteral("solo"));
}

void OCRReviewTest::cursorAfterAnotherResult()
{
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(2));
    const OCRReviewLines lines = { { { QStringLiteral("one"), 10.0, 1 }, { QStringLiteral("two"), 20.0, 1 } } };
    QVERIFY(setResult(&state, createResult(0, lines)));
    QVERIFY(setResult(&state, createResult(1, lines)));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewCursor cursor(&state, nullptr);
    const int two = wordId(&state, 0, QStringLiteral("two"));
    QVERIFY(cursor.setCurrentWord(0, two));
    QSignalSpy spy(&cursor, &PDFOCRReviewCursor::currentWordChanged);

    // Another page is recognized again: nothing happens to the cursor
    PDFOCRPageResult other = createResult(1, lines);
    other.generation = 2;
    QVERIFY(setResult(&state, std::move(other)));
    QCOMPARE(cursor.getCurrentWord(), (PDFOCRReviewWord{ 0, two }));
    QCOMPARE(spy.count(), 0);

    // The page of the cursor is recognized again: its ids name other words now (here even the same
    // id with the same text) - there is no current word, the cursor does not guess
    PDFOCRPageResult again = createResult(0, lines);
    again.generation = 2;
    QVERIFY(setResult(&state, std::move(again)));
    QVERIFY(word(&state, 0, two));
    QVERIFY(!cursor.hasCurrentWord());
    QCOMPARE(spy.count(), 1);

    // A comparison of the whole page replaced (PDFOCRSession::applyCandidate): the same
    QVERIFY(cursor.setCurrentWord(0, two));
    PDFOCRPageResult candidate = createResult(0, lines);
    candidate.generation = 3;
    QVERIFY(session->applyCandidate(0, candidate, PDFOCRSession::CandidateMode::Replace, 0));
    QVERIFY(!cursor.hasCurrentWord());

    // The words of the new result are counted
    QCOMPARE(cursor.getCounts().toReview, qint64(4));
}

void OCRReviewTest::cursorAcrossRevisions()
{
    const PDFDocumentPointer document = createDocument({ 1, 2 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    const OCRReviewLines lines = { { { QStringLiteral("one"), 10.0, 1 }, { QStringLiteral("two"), 20.0, 1 } } };
    const OCRReviewLines otherLines = { { { QStringLiteral("uno"), 10.0, 1 }, { QStringLiteral("due"), 99.0, 1 } } };
    QVERIFY(setResult(&state, createResult(0, lines, PDFOCRPagePreparer::computePageFingerprint(document.data(), 0))));
    QVERIFY(setResult(&state, createResult(1, otherLines, PDFOCRPagePreparer::computePageFingerprint(document.data(), 1))));
    PDFOCRReviewCursor cursor(&state, nullptr);
    const int two = wordId(&state, 0, QStringLiteral("two"));
    QVERIFY(cursor.setCurrentWord(0, two));
    QSignalSpy spy(&cursor, &PDFOCRReviewCursor::currentWordChanged);
    QCOMPARE(cursor.getCounts().toReview, qint64(3));

    // The own apply (the same pages, the result still stands at its page): the word stays current,
    // the counts stay - also while the other result waits for its fingerprint
    state.setAppliedRevision(createEnvironment(document), PDFOCRDocumentFacts::create(document.data(), QString()),
                             { { 0, PDFOCRPagePreparer::computePageFingerprint(document.data(), 0) } });
    QCOMPARE(state.getResultMatch(1), PDFOCRDocumentState::ResultMatch::Pending);
    QCOMPARE(cursor.getCurrentWord(), (PDFOCRReviewWord{ 0, two }));
    QCOMPARE(spy.count(), 0);
    QCOMPARE(cursor.getCounts().toReview, qint64(3));
    QVERIFY(cursor.isReviewPage(1));
    QVERIFY(state.setPageFingerprint(state.getRevision(), 1, PDFOCRPagePreparer::computePageFingerprint(document.data(), 1)));
    QCOMPARE(cursor.getCounts().toReview, qint64(3));

    // A page is inserted in front: the result of page 1 is outdated at its index, then moves to
    // page 2, whose own result moves to page 3. The cursor never names a word of another result
    const PDFDocumentPointer inserted = createDocument({ 7, 1, 2 });
    setUp(&state, inserted);
    QCOMPARE(cursor.getCurrentWord(), (PDFOCRReviewWord{ 0, two }));
    for (PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        QVERIFY(state.setPageFingerprint(state.getRevision(), pageIndex, PDFOCRPagePreparer::computePageFingerprint(inserted.data(), pageIndex)));
    }
    QVERIFY(!state.getSession()->getPage(0) || !state.getSession()->getPage(0)->hasResult());
    QCOMPARE(wordTexts(&state, 1), QStringList({ QStringLiteral("one"), QStringLiteral("two") }));
    QCOMPARE(wordTexts(&state, 2), QStringList({ QStringLiteral("uno"), QStringLiteral("due") }));
    QVERIFY(!cursor.hasCurrentWord());
    QCOMPARE(spy.count(), 1);

    // The results count at their new pages
    QCOMPARE(cursor.getCounts().toReview, qint64(3));
    QCOMPARE(cursor.getPages(PDFOCRReviewFilter::ToReview), std::vector<PDFInteger>({ 1, 2 }));
    QCOMPARE(cursor.getPageCounts(0), PDFOCRReviewCounts());

    // The content of a page changes: its result is outdated - no page of the review, its words
    // leave the counts and the cursor
    QVERIFY(cursor.setCurrentWord(2, wordId(&state, 2, QStringLiteral("uno"))));
    const PDFDocumentPointer changed = createDocument({ 7, 1, 9 });
    setUp(&state, changed);
    QVERIFY(cursor.hasCurrentWord());
    for (PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        QVERIFY(state.setPageFingerprint(state.getRevision(), pageIndex, PDFOCRPagePreparer::computePageFingerprint(changed.data(), pageIndex)));
    }
    QCOMPARE(state.getResultMatch(2), PDFOCRDocumentState::ResultMatch::Changed);
    QVERIFY(!cursor.isReviewPage(2));
    QVERIFY(!cursor.hasCurrentWord());
    QCOMPARE(cursor.getCounts().toReview, qint64(2));
    QCOMPARE(cursor.getPages(PDFOCRReviewFilter::ToReview), std::vector<PDFInteger>({ 1 }));

    // The page of the cursor leaves the document: its result is parked
    QVERIFY(cursor.setCurrentWord(1, wordId(&state, 1, QStringLiteral("one"))));
    setUp(&state, createDocument({ 7 }));
    QVERIFY(!cursor.hasCurrentWord());
    QCOMPARE(cursor.getCounts().words, qint64(0));
    QVERIFY(!cursor.findWordToReview(PDFOCRReviewWord(), true).isValid());
}

void OCRReviewTest::cursorAfterSwappedPages()
{
    // Two pages whose results have the same ids at the same places (as every result has: the ids
    // start from 1) and other words
    const PDFDocumentPointer document = createDocument({ 1, 2 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(setResult(&state, createResult(0, { { { QStringLiteral("one"), 10.0, 1 }, { QStringLiteral("two"), 20.0, 1 } } },
                                           PDFOCRPagePreparer::computePageFingerprint(document.data(), 0))));
    QVERIFY(setResult(&state, createResult(1, { { { QStringLiteral("uno"), 10.0, 1 }, { QStringLiteral("due"), 20.0, 1 } } },
                                           PDFOCRPagePreparer::computePageFingerprint(document.data(), 1))));
    PDFOCRReviewCursor cursor(&state, nullptr);
    const int two = wordId(&state, 0, QStringLiteral("two"));
    QCOMPARE(wordId(&state, 1, QStringLiteral("due")), two);
    QVERIFY(cursor.setCurrentWord(0, two));

    // The pages are swapped in the document. The fingerprint of the second page comes first, so
    // the two results change their places in ONE change of the state
    const PDFDocumentPointer swapped = createDocument({ 2, 1 });
    setUp(&state, swapped);
    QCOMPARE(cursor.getCurrentWord(), (PDFOCRReviewWord{ 0, two }));
    QVERIFY(state.setPageFingerprint(state.getRevision(), 1, PDFOCRPagePreparer::computePageFingerprint(swapped.data(), 1)));
    QCOMPARE(cursor.getCurrentWord(), (PDFOCRReviewWord{ 0, two }));
    QVERIFY(state.setPageFingerprint(state.getRevision(), 0, PDFOCRPagePreparer::computePageFingerprint(swapped.data(), 0)));
    QCOMPARE(wordTexts(&state, 0), QStringList({ QStringLiteral("uno"), QStringLiteral("due") }));
    QCOMPARE(wordTexts(&state, 1), QStringList({ QStringLiteral("one"), QStringLiteral("two") }));

    // The id of the current word names "due" on its page now: the cursor has no word
    QVERIFY(!cursor.hasCurrentWord());
    QCOMPARE(cursor.getCounts().toReview, qint64(4));
    QCOMPARE(cursor.getPageCounts(0).toReview, qint64(2));
}

// -------------------------------------------------------------------------
// The points of the page
// -------------------------------------------------------------------------

void OCRReviewTest::workspaceHoldsTheReview()
{
    std::unique_ptr<PDFAppOcrWorkspace> workspace = std::make_unique<PDFAppOcrWorkspace>(nullptr, nullptr);

    // ONE cursor and ONE rerun per open tool, owned by the workspace
    PDFOCRReviewCursor* cursor = workspace->getReviewCursor();
    QVERIFY(cursor);
    QCOMPARE(workspace->getReviewCursor(), cursor);
    QCOMPARE(cursor->parent(), workspace.get());
    PDFOCRRerun* rerun = workspace->getRerun();
    QVERIFY(rerun);
    QCOMPARE(rerun->parent(), workspace.get());
    QVERIFY(!rerun->isRunning());

    QVERIFY(workspace->setDocument(createEmptyDocument(4), 1, QString(), PDFDocumentToolRenderContext()));
    PDFOCRDocumentState* state = workspace->getState();
    QVERIFY(setResult(state, createResult(0, getSampleLines())));
    QVERIFY(setResult(state, createResult(2, { { { QStringLiteral("ok"), 99.0, 1 }, { QStringLiteral("bad"), 10.0, 1 } } })));
    QCOMPARE(workspace->getCurrentPage(), PDFInteger(0));

    // The cursor is the cursor of the state of the workspace
    QCOMPARE(cursor->getCounts().toReview, qint64(8));

    // The page of the current word is the page the canvas shows
    QSignalSpy pageSpy(workspace.get(), &PDFAppOcrWorkspace::currentPageChanged);
    QVERIFY(cursor->setCurrentWord(2, wordId(state, 2, QStringLiteral("bad"))));
    QCOMPARE(workspace->getCurrentPage(), PDFInteger(2));
    QCOMPARE(pageSpy.count(), 1);

    // A word of the same page: the page does not change
    QVERIFY(cursor->setCurrentWord(2, wordId(state, 2, QStringLiteral("ok"))));
    QCOMPARE(pageSpy.count(), 1);

    // The user looks at another page: the cursor stays at its word
    workspace->setCurrentPage(1);
    QCOMPARE(pageSpy.count(), 2);
    QCOMPARE(cursor->getCurrentWord(), (PDFOCRReviewWord{ 2, wordId(state, 2, QStringLiteral("ok")) }));

    // A command moves the cursor to a word of another page: the canvas follows
    QVERIFY(cursor->execute(PDFOCRReviewCommand::Skip).isMoved);
    QVERIFY(cursor->execute(PDFOCRReviewCommand::Skip).isMoved);
    QCOMPARE(cursor->getCurrentWord().pageIndex, PDFInteger(0));
    QCOMPARE(workspace->getCurrentPage(), PDFInteger(0));

    // Without a current word the page stays
    workspace->setCurrentPage(3);
    cursor->clearCurrentWord();
    QCOMPARE(workspace->getCurrentPage(), PDFInteger(3));

    // After the shutDown the workspace follows nothing; its end with a current word set is clean
    workspace->shutDown();
    QVERIFY(cursor->setCurrentWord(2, wordId(state, 2, QStringLiteral("bad"))));
    QCOMPARE(workspace->getCurrentPage(), PDFInteger(3));
    workspace.reset();
}

void OCRReviewTest::moreMenuGroups()
{
    using Group = PDFAppOcrMoreGroup;

    PDFAppOcrContributions::clear();

    // Nothing registered: no menu
    PDFAppOcrMenuTarget wordTarget;
    wordTarget.pageIndex = 2;
    wordTarget.wordId = 7;
    wordTarget.lineId = 3;
    PDFAppOcrMenuTarget lineTarget;
    lineTarget.pageIndex = 2;
    lineTarget.lineId = 3;
    {
        QMenu menu;
        QCOMPARE(PDFAppOcrContributions::populate(&menu, PDFAppOcrMenuPoint::More, nullptr, wordTarget), 0);
        QVERIFY(menu.actions().isEmpty());
    }

    // The items of three packages, registered in another order than the frame shows them
    PDFAppOcrContributions::addMoreItem(Group::Page, std::make_shared<OCRReviewMenuItem>(20, QStringLiteral("Confirm all on page…"), false));
    PDFAppOcrContributions::addMoreItem(Group::Word, std::make_shared<OCRReviewMenuItem>(30, QStringLiteral("Merge with next"), true));
    PDFAppOcrContributions::addMoreItem(Group::Line, std::make_shared<OCRReviewMenuItem>(10, QStringLiteral("Add text line…"), false));
    PDFAppOcrContributions::addMoreItem(Group::Word, std::make_shared<OCRReviewMenuItem>(10, QStringLiteral("Edit box"), true));
    PDFAppOcrContributions::addMoreItem(Group::Word, std::make_shared<OCRReviewMenuItem>(20, QStringLiteral("Recognize again…"), true));
    PDFAppOcrContributions::addMoreItem(Group::Page, std::make_shared<OCRReviewMenuItem>(10, QStringLiteral("Add to user words"), true));
    PDFAppOcrContributions::addMoreItem(Group::Line, std::make_shared<OCRReviewMenuItem>(40, QStringLiteral("Move line to block…"), false));
    PDFAppOcrContributions::addMoreItem(Group::Word, nullptr);
    QCOMPARE(PDFAppOcrContributions::getMoreItems(Group::Word).size(), size_t(3));
    QCOMPARE(PDFAppOcrContributions::getMoreItems(Group::Word)[0]->getOrder(), 10);
    QCOMPARE(PDFAppOcrContributions::getMoreItems(Group::Word)[2]->getOrder(), 30);
    QVERIFY(PDFAppOcrContributions::getMoreItems(Group::Copy).empty());

    // On a word (frame convert-ocr-review-more): each group under its caption, its items in the
    // order of their places with no separator between them; a group without an item has no caption
    {
        QMenu menu;
        QCOMPARE(PDFAppOcrContributions::populate(&menu, PDFAppOcrMenuPoint::More, nullptr, wordTarget), 7);
        QCOMPARE(menuTexts(&menu), QStringLiteral("[WORD] | Edit box | Recognize again… | Merge with next | [LINE] | Add text line… | Move line to block… | "
                                                  "[DICTIONARY AND PAGE] | Add to user words | Confirm all on page…"));
    }

    // On a line (frame convert-ocr-review-context): no group of the word, the last caption is "PAGE"
    {
        QMenu menu;
        QCOMPARE(PDFAppOcrContributions::populate(&menu, PDFAppOcrMenuPoint::More, nullptr, lineTarget), 3);
        QCOMPARE(menuTexts(&menu), QStringLiteral("[LINE] | Add text line… | Move line to block… | [PAGE] | Confirm all on page…"));
    }

    // The items of "More" are no items of another menu
    {
        QMenu menu;
        QCOMPARE(PDFAppOcrContributions::populate(&menu, PDFAppOcrMenuPoint::PageRow, nullptr, wordTarget), 0);
        QVERIFY(menu.actions().isEmpty());
    }

    // A plain group of the point comes first, divided from the captioned groups by their caption
    PDFAppOcrContributions::addMenu(PDFAppOcrMenuPoint::More, std::make_shared<OCRReviewMenuItem>(200, QStringLiteral("Plain"), false));
    {
        QMenu menu;
        QCOMPARE(PDFAppOcrContributions::populate(&menu, PDFAppOcrMenuPoint::More, nullptr, lineTarget), 4);
        QCOMPARE(menuTexts(&menu), QStringLiteral("Plain | [LINE] | Add text line… | Move line to block… | [PAGE] | Confirm all on page…"));
    }

    // The captions
    QCOMPARE(PDFAppOcrContributions::getMoreGroupText(Group::Word, wordTarget), QStringLiteral("WORD"));
    QCOMPARE(PDFAppOcrContributions::getMoreGroupText(Group::Copy, wordTarget), QStringLiteral("COPY"));

    // clear() forgets them
    PDFAppOcrContributions::clear();
    QVERIFY(PDFAppOcrContributions::getMoreItems(Group::Word).empty());
    QVERIFY(PDFAppOcrContributions::getMoreItems(Group::Page).empty());
}

void OCRReviewTest::reviewSlot()
{
    QVERIFY(!PDFAppOcrContributions::getReviewSlot(nullptr));

    // The page of the tab Review as the panel makes it: a widget with a vertical layout; a package
    // has already put its content there
    QWidget page;
    QVBoxLayout* layout = new QVBoxLayout(&page);
    QLabel* content = new QLabel(QStringLiteral("content"), &page);
    layout->addWidget(content);

    // Whoever asks first creates the slot above the content; everybody gets the same one
    QWidget* slot = PDFAppOcrContributions::getReviewSlot(&page);
    QVERIFY(slot);
    QCOMPARE(slot->objectName(), QLatin1String(PDFAppOcrContributions::REVIEW_SLOT_NAME));
    QCOMPARE(slot->parentWidget(), &page);
    QCOMPARE(layout->count(), 2);
    QCOMPARE(layout->itemAt(0)->widget(), slot);
    QCOMPARE(layout->itemAt(1)->widget(), content);
    QCOMPARE(PDFAppOcrContributions::getReviewSlot(&page), slot);
    QCOMPARE(layout->count(), 2);
    QVERIFY(slot->layout());

    // Empty it takes no room of the page; with a card it is shown; without it again not
    QVERIFY(slot->isHidden());
    QLabel* card = new QLabel(QStringLiteral("card"));
    slot->layout()->addWidget(card);
    QVERIFY(!slot->isHidden());
    QLabel* second = new QLabel(QStringLiteral("second"));
    slot->layout()->addWidget(second);
    delete card;
    QVERIFY(!slot->isHidden());
    delete second;
    QVERIFY(slot->isHidden());

    // A panel built again has a slot of its own
    QWidget otherPage;
    new QVBoxLayout(&otherPage);
    QWidget* otherSlot = PDFAppOcrContributions::getReviewSlot(&otherPage);
    QVERIFY(otherSlot);
    QVERIFY(otherSlot != slot);
    QCOMPARE(otherSlot->parentWidget(), &otherPage);
}

// -------------------------------------------------------------------------
// The fixes after the reviews R11a / R11b (stage O3, FX11a)
// -------------------------------------------------------------------------

void OCRReviewTest::undoAcrossTheOwnApply()
{
    // R11a-1: the fingerprint binds the record to the content of its page, it is no part of an edit. An apply
    // writes the layer and rebinds the record to the written content ("written"); an Undo or a Redo of a step made
    // before it keeps that binding - the page stays a page to write and matches the next revision
    const PDFDocumentPointer document = createDocument({ 1 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    const QByteArray recognized = PDFOCRPagePreparer::computePageFingerprint(document.data(), 0);
    QVERIFY(setResult(&state, createResult(0, getSampleLines(), recognized)));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewEdits edits(&state);
    const PDFOCRDocumentFacts facts = PDFOCRDocumentFacts::create(document.data(), QString());
    QVERIFY(session->setWordText(0, wordId(&state, 0, QStringLiteral("deve1oped")), QStringLiteral("developed")));

    const QByteArray written = QByteArrayLiteral("written");
    state.setAppliedRevision(createEnvironment(document), facts, { { 0, written } });
    QCOMPARE(session->getPage(0)->pageFingerprint, written);

    auto checkWritable = [&]()
    {
        // The record is bound to the written content; the planner and the processor keep the page
        const PDFOCRApplyRequest request;
        const std::vector<PDFInteger> pages = PDFOCRApplyPlanner::getPagesToWrite(&state, request);
        const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, request);
        const PDFOCRApplyWork* work = std::any_cast<PDFOCRApplyWork>(&plan.work);
        return session->getPage(0)->pageFingerprint == written && state.getResultMatch(0) == PDFOCRDocumentState::ResultMatch::Matching &&
               pages == std::vector<PDFInteger>{ 0 } && work && work->processorPlan.getPages() == std::vector<PDFInteger>{ 0 };
    };

    QVERIFY(edits.undo().isDone());
    QCOMPARE(wordId(&state, 0, QStringLiteral("deve1oped")) > 0, true);
    QVERIFY(checkWritable());

    // A later revision of the written content: the result matches it (no outdated review)
    auto nextRevision = [&]()
    {
        setUp(&state, document);
        QVERIFY(state.setPageFingerprint(state.getRevision(), 0, written));
    };
    nextRevision();
    QCOMPARE(state.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Matching);
    QVERIFY(!session->getPage(0)->reviewOnly);
    QVERIFY(session->getPage(0)->state != PDFOCRPageState::Stale);

    // The same for the Redo of the step
    QVERIFY(edits.redo().isDone());
    QCOMPARE(wordId(&state, 0, QStringLiteral("developed")) > 0, true);
    QVERIFY(checkWritable());
    nextRevision();
    QCOMPARE(state.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Matching);
    QVERIFY(session->getPage(0)->state != PDFOCRPageState::Stale);
}

void OCRReviewTest::forecastCountsByTheCursor()
{
    // R11a-3: "Still to review" of the apply is the rule of the cursor - not reviewed yet AND requiring a review; a
    // confirmed word of a low score is decided
    const PDFDocumentPointer document = createDocument({ 1, 2 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(setResult(&state, createResult(0, getSampleLines(), PDFOCRPagePreparer::computePageFingerprint(document.data(), 0))));
    QVERIFY(setResult(&state, createResult(1, getSampleLines(), PDFOCRPagePreparer::computePageFingerprint(document.data(), 1))));
    PDFOCRReviewCursor cursor(&state, nullptr);
    const PDFOCRApplyRequest request;

    // Equal to the counts of the cursor (the tab Review and the card)
    QCOMPARE(qint64(PDFOCRApplyPlanner::forecast(&state, request).reviewWordCount), cursor.getCounts().toReview);
    QVERIFY(cursor.getCounts().toReview > 0);

    // Every word of page 0 confirmed: the words of a low score there are no words to review any more
    int confirmed = 0;
    QVERIFY(state.getSession()->confirmAllWords(0, &confirmed));
    QVERIFY(confirmed > 0);
    QCOMPARE(qint64(PDFOCRApplyPlanner::forecast(&state, request).reviewWordCount), cursor.getPageCounts(1).toReview);

    // A corrected word of page 1 (Modified) is decided too - the old rule of the statistics still named it
    const qint64 beforeCorrection = cursor.getPageCounts(1).toReview;
    QVERIFY(state.getSession()->setWordText(1, wordId(&state, 1, QStringLiteral("deve1oped")), QStringLiteral("developed")));
    QCOMPARE(cursor.getPageCounts(1).toReview, beforeCorrection - 1);
    QCOMPARE(qint64(PDFOCRApplyPlanner::forecast(&state, request).reviewWordCount), beforeCorrection - 1);

    // "Review complete": every word decided - nothing to review, also with the corrected word
    QVERIFY(state.getSession()->confirmAllWords(1, &confirmed));
    QCOMPARE(cursor.getCounts().toReview, qint64(0));
    QCOMPARE(PDFOCRApplyPlanner::forecast(&state, request).reviewWordCount, 0);
}

void OCRReviewTest::forecastKeptBetweenChanges()
{
    // R11a-4: 2 000 pages, 50 review commands - the forecast of the apply and the facts of the page list count only
    // the page each command changed (counted pages, not time); the counts stay those of the uncached forecast
    const int pageCount = 2000;
    std::unique_ptr<PDFAppOcrWorkspace> workspace = std::make_unique<PDFAppOcrWorkspace>(nullptr, nullptr);
    QVERIFY(workspace->setDocument(createEmptyDocument(pageCount), 1, QString(), PDFDocumentToolRenderContext()));
    PDFOCRDocumentState* state = workspace->getState();
    for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        QVERIFY(setResult(state, createResult(pageIndex, { { { QStringLiteral("first"), 99.0, 1 }, { QStringLiteral("doubt"), 40.0, 1 }, { QStringLiteral("last"), 99.0, 1 } } })));
    }
    PDFOCRReviewCursor* cursor = workspace->getReviewCursor();
    PDFAppOcrPageListModel model(workspace.get(), nullptr);
    model.updateFacts();
    QCOMPARE(model.getCounts().done, pageCount);

    // The first read decides and counts every page once
    QCOMPARE(workspace->getApplyForecast().reviewWordCount, pageCount);
    QCOMPARE(workspace->getForecastPageCount(), qint64(pageCount));
    const quint64 factsBefore = model.getFactsPageReadCount();

    // Fifty confirmations: fifty pages decided again, fifty pages of facts read
    for (PDFInteger pageIndex = 100; pageIndex < 150; ++pageIndex)
    {
        QVERIFY(cursor->setCurrentWord(pageIndex, wordId(state, pageIndex, QStringLiteral("doubt"))));
        QVERIFY(cursor->execute(PDFOCRReviewCommand::ConfirmAndNext).isEdited);
        QCOMPARE(workspace->getApplyForecast().reviewWordCount, int(pageCount - (pageIndex - 99)));
        model.updateFacts();
    }
    QCOMPARE(workspace->getForecastPageCount(), qint64(pageCount + 50));
    QCOMPARE(model.getFactsPageReadCount(), factsBefore + 50);
    QCOMPARE(model.getCounts().done, pageCount);

    // The kept answer is the answer of the planner
    const PDFOCRApplyForecast uncached = PDFOCRApplyPlanner::forecast(state, state->getSessionData<PDFOCRApplyRequest>());
    const PDFOCRApplyForecast& kept = workspace->getApplyForecast();
    QCOMPARE(kept.reviewWordCount, uncached.reviewWordCount);
    QCOMPARE(kept.wordCount, uncached.wordCount);
    QCOMPARE(kept.pagesToWrite, uncached.pagesToWrite);
    QCOMPARE(kept.skippedPages, uncached.skippedPages);

    // A change of the criteria (the threshold) decides every page again
    PDFOCRConfiguration configuration = state->getSession()->getConfiguration();
    configuration.reviewThreshold = 30.0;
    state->getSession()->setConfiguration(configuration);
    QCOMPARE(workspace->getApplyForecast().reviewWordCount, 0);
    QCOMPARE(workspace->getForecastPageCount(), qint64(2 * pageCount + 50));
    workspace->shutDown();
}

void OCRReviewTest::undoHistoryByteBudget()
{
    // R11a-10: the history is bounded by the size of its copies too - above the budget the oldest steps go, the newest
    // step always stays and undoes
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(1));
    QVERIFY(setResult(&state, createResult(0, getSampleLines())));
    PDFOCRSession* session = state.getSession();
    QCOMPARE(session->getUndoByteBudget(), PDFOCRSession::DefaultUndoByteBudget);

    // The default budget holds three small steps
    for (const QString& text : { QStringLiteral("This"), QStringLiteral("chapter"), QStringLiteral("during") })
    {
        QVERIFY(session->setWordReviewState(0, wordId(&state, 0, text), PDFOCRReviewState::Confirmed));
    }
    QVERIFY(session->getUndoByteSize() > 0);
    QVERIFY(session->getUndoByteSize() <= session->getUndoByteBudget());

    // A budget smaller than one step: the two oldest go at once, the newest stays (the bound cannot be turned off:
    // a budget below 1 is 1)
    session->setUndoByteBudget(0);
    QCOMPARE(session->getUndoByteBudget(), qint64(1));
    QVERIFY(session->canUndo());
    session->undo();
    QVERIFY(!session->canUndo());
    QCOMPARE(word(&state, 0, wordId(&state, 0, QStringLiteral("during")))->reviewState, PDFOCRReviewState::Unreviewed);
    QCOMPARE(word(&state, 0, wordId(&state, 0, QStringLiteral("chapter")))->reviewState, PDFOCRReviewState::Confirmed);

    // New steps under the small budget: always only the newest one
    session->redo();
    QVERIFY(session->setWordReviewState(0, wordId(&state, 0, QStringLiteral("fifty")), PDFOCRReviewState::Confirmed));
    QVERIFY(session->setWordReviewState(0, wordId(&state, 0, QStringLiteral("x")), PDFOCRReviewState::Confirmed));
    session->undo();
    QVERIFY(!session->canUndo());
    QCOMPARE(word(&state, 0, wordId(&state, 0, QStringLiteral("x")))->reviewState, PDFOCRReviewState::Unreviewed);
    QCOMPARE(word(&state, 0, wordId(&state, 0, QStringLiteral("fifty")))->reviewState, PDFOCRReviewState::Confirmed);

    // The size of a copy grows with the words of the record (an upper estimate: the texts count as copies)
    PDFOCRPageResult small = createResult(0, { { { QStringLiteral("a"), 90.0, 1 } } });
    PDFOCRPageResult large = createResult(0, { std::vector<OCRReviewWordSpec>(100, OCRReviewWordSpec{ QStringLiteral("a"), 90.0, 1 }) });
    QVERIFY(PDFOCRSession::getEstimatedSize(large) >= PDFOCRSession::getEstimatedSize(small) + 99 * qint64(sizeof(PDFOCRWord)));
}

void OCRReviewTest::lineAboveTheAlignBound()
{
    // R11a-11: an edit that aligns a whole line word by word is refused with its reason above
    // PDFOCRReviewEdits::MaximumAlignedLineWords words (the work is quadratic in the words); at the bound it works,
    // and the edits of one word stay possible on the long line
    const qsizetype bound = PDFOCRReviewEdits::MaximumAlignedLineWords;
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(2));
    std::vector<OCRReviewWordSpec> longLine(size_t(bound + 1), OCRReviewWordSpec{ QStringLiteral("w"), 40.0, 1 });
    longLine.front().text = QStringLiteral("first");
    std::vector<OCRReviewWordSpec> boundLine(size_t(bound - 1), OCRReviewWordSpec{ QStringLiteral("w"), 40.0, 1 });
    boundLine.front().text = QStringLiteral("first");
    QVERIFY(setResult(&state, createResult(0, { longLine })));
    QVERIFY(setResult(&state, createResult(1, { boundLine })));
    const PDFOCRReviewEdits edits(&state);
    const int longLineId = state.getSession()->getPage(0)->blocks.front().lines.front().id;
    const int boundLineId = state.getSession()->getPage(1)->blocks.front().lines.front().id;

    // The guards
    const PDFOCRPartOutcome longGuard = edits.getLineAlignGuard(0, longLineId);
    QCOMPARE(longGuard.status, PDFOCRPartStatus::Refused);
    QCOMPARE(longGuard.reason, PDFOCRReviewEdits::getLineTooLongText());
    QVERIFY(edits.getLineAlignGuard(1, boundLineId).isDone());
    QCOMPARE(edits.getLineTextGuard(1, boundLineId, QStringLiteral("a b")).status, PDFOCRPartStatus::Done);
    QCOMPARE(edits.getLineTextGuard(1, boundLineId, QString(QStringLiteral("a ")).repeated(int(bound) + 1)).reason, PDFOCRReviewEdits::getLineTooLongText());
    QCOMPARE(edits.getLineTextGuard(1, boundLineId, QString(PDFOCRValidator::MaximumTextLength + 1, QChar('a'))).reason, PDFOCRReviewEdits::getInvalidTextText());
    QCOMPARE(edits.getLineTextGuard(1, boundLineId, QStringLiteral("a") + QChar(QChar::Null)).reason, PDFOCRReviewEdits::getInvalidTextText());
    QCOMPARE(edits.getLineAlignGuard(0, 9999).reason, PDFOCRReviewEdits::getNoWordText());
    QCOMPARE(PDFOCRReviewEdits::getTextWordCount(QStringLiteral("  one two\tthree  ")), qsizetype(3));

    // A typed text with a space on the long line: refused with the reason, nothing changed
    PDFOCRReviewCursor cursor(&state, nullptr);
    QVERIFY(cursor.setCurrentWord(0, wordId(&state, 0, QStringLiteral("first"))));
    const PDFOCRReviewCommandResult refused = cursor.execute(PDFOCRReviewCommand::ConfirmAndNext, QStringLiteral("fir st"));
    QCOMPARE(refused.outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(refused.outcome.reason, PDFOCRReviewEdits::getLineTooLongText());
    QVERIFY(!state.getSession()->canUndo());

    // ... a word of it is still corrected alone
    QVERIFY(cursor.setCurrentWord(0, wordId(&state, 0, QStringLiteral("first"))));
    QVERIFY(cursor.execute(PDFOCRReviewCommand::ConfirmAndNext, QStringLiteral("firsts")).isEdited);

    // Up to the bound the typed words split the word: a line of bound - 1 words gets bound words
    QVERIFY(cursor.setCurrentWord(1, wordId(&state, 1, QStringLiteral("first"))));
    QVERIFY(cursor.execute(PDFOCRReviewCommand::ConfirmAndNext, QStringLiteral("fir st")).isEdited);
    const PDFOCRLine& splitLine = state.getSession()->getPage(1)->blocks.front().lines.front();
    QCOMPARE(splitLine.words.size(), size_t(bound));
    QVERIFY(edits.getLineAlignGuard(1, splitLine.id).isDone());

    // ... one word more would be above it: refused
    QVERIFY(cursor.setCurrentWord(1, wordId(&state, 1, QStringLiteral("fir"))));
    const PDFOCRReviewCommandResult above = cursor.execute(PDFOCRReviewCommand::ConfirmAndNext, QStringLiteral("f ir"));
    QCOMPARE(above.outcome.reason, PDFOCRReviewEdits::getLineTooLongText());
    QCOMPARE(state.getSession()->getPage(1)->blocks.front().lines.front().words.size(), size_t(bound));
}

void OCRReviewTest::replaceAllCountsWhatItReplaces()
{
    // R11a-12: the count of Replace All is the count of the matcher of find - non-overlapping, as replace() replaces:
    // "ana" in "banana" is one occurrence
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(1));
    QVERIFY(setResult(&state, createResult(0, { { { QStringLiteral("banana"), 90.0, 1 }, { QStringLiteral("ananas"), 90.0, 1 } } })));
    PDFOCRSession* session = state.getSession();
    QCOMPARE(session->find({ 0 }, QStringLiteral("ana"), PDFOCRSession::FindOptions()).size(), size_t(2));
    QCOMPARE(session->replaceAll({ 0 }, QStringLiteral("ana"), QStringLiteral("X"), PDFOCRSession::FindOptions()), 2);
    QCOMPARE(wordTexts(&state, 0), (QStringList{ QStringLiteral("bXna"), QStringLiteral("Xnas") }));
}

void OCRReviewTest::restoreOriginalOfAModifiedWord()
{
    // R11a-16: Restore Original is refused only for a word with its original text that was not corrected (Unreviewed or
    // Confirmed); a Modified word - its box edited, or its text typed back - is restored and is a word to review again
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(1));
    QVERIFY(setResult(&state, createResult(0, getSampleLines())));
    PDFOCRSession* session = state.getSession();
    PDFOCRReviewCursor cursor(&state, nullptr);

    // The box of "rnarket" edited: Modified, the text unchanged
    const int boxWord = wordId(&state, 0, QStringLiteral("rnarket"));
    QVERIFY(session->setWordQuad(0, boxWord, PDFOCRQuad::fromRect(QRectF(130, 670, 60, 14))));
    QCOMPARE(word(&state, 0, boxWord)->reviewState, PDFOCRReviewState::Modified);
    QVERIFY(cursor.setCurrentWord(0, boxWord));
    QVERIFY(cursor.getCommandGuard(PDFOCRReviewCommand::RestoreOriginal).isDone());
    QVERIFY(cursor.execute(PDFOCRReviewCommand::RestoreOriginal).isEdited);
    QCOMPARE(word(&state, 0, boxWord)->reviewState, PDFOCRReviewState::Unreviewed);

    // A word retyped back to its recognized text
    const int typedWord = wordId(&state, 0, QStringLiteral("deve1oped"));
    QVERIFY(session->setWordText(0, typedWord, QStringLiteral("developed")));
    QVERIFY(session->setWordText(0, typedWord, QStringLiteral("deve1oped")));
    QCOMPARE(word(&state, 0, typedWord)->reviewState, PDFOCRReviewState::Modified);
    QVERIFY(cursor.setCurrentWord(0, typedWord));
    QVERIFY(cursor.getCommandGuard(PDFOCRReviewCommand::RestoreOriginal).isDone());

    // Frame 68: a confirmed word that was not corrected has nothing to restore
    const int confirmedWord = wordId(&state, 0, QStringLiteral("chapter"));
    QVERIFY(session->setWordReviewState(0, confirmedWord, PDFOCRReviewState::Confirmed));
    QVERIFY(cursor.setCurrentWord(0, confirmedWord));
    QCOMPARE(cursor.getCommandGuard(PDFOCRReviewCommand::RestoreOriginal).reason, PDFOCRReviewCursor::getNotCorrectedText());
    QVERIFY(cursor.setCurrentWord(0, wordId(&state, 0, QStringLiteral("during"))));
    QCOMPARE(cursor.getCommandGuard(PDFOCRReviewCommand::RestoreOriginal).reason, PDFOCRReviewCursor::getNotCorrectedText());
}

PDFOCRReplaceRequest OCRReviewTest::createReplaceRequest(int pageCount, const QString& text, const QString& replacement)
{
    PDFOCRReplaceRequest request;
    for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        request.pages.push_back(pageIndex);
    }
    request.text = text;
    request.replacement = replacement;
    return request;
}

std::vector<OCRReviewWordSpec> OCRReviewTest::createLine(const QString& text)
{
    std::vector<OCRReviewWordSpec> line;
    for (const QString& word : text.split(QChar(' '), Qt::SkipEmptyParts))
    {
        line.push_back({ word, 90.0, 1 });
    }
    return line;
}

bool OCRReviewTest::waitForPages(const PDFOCRReplaceJob& job, int pages)
{
    QDeadlineTimer deadline(getTimeLimit());
    while (job.getDone() < pages && !deadline.hasExpired())
    {
        QThread::msleep(1);
    }
    return job.getDone() == pages;
}

void OCRReviewTest::pageRecordsReplacedAsOneStep()
{
    // The addition to the session (P3): the records of the pages that may be edited and have one, as ONE step
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(5));
    for (PDFInteger pageIndex = 0; pageIndex < 4; ++pageIndex)
    {
        QVERIFY(setResult(&state, createResult(pageIndex, { createLine(QStringLiteral("old text")) })));
    }
    PDFOCRSession* session = state.getSession();
    QVERIFY(session->setWordReviewState(3, wordId(&state, 3, QStringLiteral("old")), PDFOCRReviewState::Confirmed));
    session->clearHistory();
    const PDFOCRPageResult before = *session->getPage(1);

    QSignalSpy pageSpy(session, &PDFOCRSession::pageChanged);
    QSignalSpy undoSpy(session, &PDFOCRSession::undoRedoChanged);

    // Page 5 has no record; the second record of page 2 is not taken
    std::vector<std::pair<PDFInteger, PDFOCRPageResult>> records;
    records.emplace_back(0, createResult(0, { createLine(QStringLiteral("new first")) }));
    records.emplace_back(1, createResult(1, { createLine(QStringLiteral("new second")) }));
    records.emplace_back(1, createResult(1, { createLine(QStringLiteral("twice")) }));
    records.emplace_back(4, createResult(4, { createLine(QStringLiteral("nowhere")) }));
    QCOMPARE(session->replacePageRecords(std::move(records), QStringLiteral("The step")), std::vector<PDFInteger>({ 0, 1 }));
    QCOMPARE(wordTexts(&state, 0), QStringList({ QStringLiteral("new"), QStringLiteral("first") }));
    QCOMPARE(wordTexts(&state, 1), QStringList({ QStringLiteral("new"), QStringLiteral("second") }));
    QCOMPARE(wordTexts(&state, 2), QStringList({ QStringLiteral("old"), QStringLiteral("text") }));
    QVERIFY(!session->getPage(4));
    QVERIFY(session->getPage(1)->isModified);
    QCOMPARE(session->getUndoText(), QStringLiteral("The step"));
    QCOMPARE(session->getUndoPages(), std::vector<PDFInteger>({ 0, 1 }));
    QCOMPARE(pageSpy.size(), qsizetype(2));
    QCOMPARE(undoSpy.size(), qsizetype(1));

    // One undo brings both records back
    session->undo();
    QVERIFY(!session->canUndo());
    QCOMPARE(wordTexts(&state, 0), QStringList({ QStringLiteral("old"), QStringLiteral("text") }));
    QCOMPARE(session->getPage(1)->blocks, before.blocks);

    // No page that may be edited: no step and no signal
    pageSpy.clear();
    undoSpy.clear();
    session->clearHistory();
    undoSpy.clear();
    records.clear();
    records.emplace_back(4, createResult(4, { createLine(QStringLiteral("nowhere")) }));
    QVERIFY(session->replacePageRecords(std::move(records), QStringLiteral("Nothing")).empty());
    QVERIFY(session->replacePageRecords({ }, QStringLiteral("Nothing")).empty());
    QVERIFY(!session->canUndo());
    QCOMPARE(pageSpy.size(), qsizetype(0));
    QCOMPARE(undoSpy.size(), qsizetype(0));
}

void OCRReviewTest::preparedRecordsAreMoved()
{
    // The take-over of prepared records copies no word: the memory of the prepared record becomes the page, and the
    // memory of the old page goes to the step. The bounds of the history are those of every edit
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(3));
    for (PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        QVERIFY(setResult(&state, createResult(pageIndex, { createLine(QStringLiteral("old text")) })));
    }
    PDFOCRSession* session = state.getSession();
    session->clearHistory();

    PDFOCRPageResult reviewOnly = createResult(1, { createLine(QStringLiteral("review only")) });
    reviewOnly.reviewOnly = !session->getPage(1)->reviewOnly;
    std::vector<PDFOCRSession::PreparedRecord> records;
    records.push_back(PDFOCRSession::prepareRecord(0, createResult(0, { createLine(QStringLiteral("new first")) })));
    records.push_back(PDFOCRSession::prepareRecord(1, std::move(reviewOnly)));
    QVERIFY(records[0].record.isModified);
    QCOMPARE(records[0].snapshot.blocks, records[0].record.blocks);
    QCOMPARE(records[0].byteSize, PDFOCRSession::getEstimatedSize(records[0].record));
    const PDFOCRBlock* blocks = records[0].record.blocks.data();
    const qint64 expectedSize = records[0].byteSize + records[1].byteSize + PDFOCRSession::getEstimatedSize(*session->getPage(0)) + PDFOCRSession::getEstimatedSize(*session->getPage(1));
    QCOMPARE(session->replacePreparedRecords(std::move(records), QStringLiteral("First")), std::vector<PDFInteger>({ 0, 1 }));
    QCOMPARE(session->getPage(0)->blocks.data(), blocks);
    QCOMPARE(session->getUndoByteSize(), expectedSize);

    // The flag the step changed goes back with it and comes again
    const bool isReviewOnly = session->getPage(1)->reviewOnly;
    session->undo();
    QCOMPARE(session->getPage(1)->reviewOnly, !isReviewOnly);
    QCOMPARE(wordTexts(&state, 0), QStringList({ QStringLiteral("old"), QStringLiteral("text") }));
    session->redo();
    QCOMPARE(session->getPage(1)->reviewOnly, isReviewOnly);
    QCOMPARE(wordTexts(&state, 0), QStringList({ QStringLiteral("new"), QStringLiteral("first") }));

    // A new step forgets the redo; above the budget only the newest step stays
    session->undo();
    QVERIFY(session->canRedo());
    records.clear();
    records.push_back(PDFOCRSession::prepareRecord(2, createResult(2, { createLine(QStringLiteral("second step")) })));
    QCOMPARE(session->replacePreparedRecords(std::move(records), QStringLiteral("Second")).size(), size_t(1));
    QVERIFY(!session->canRedo());
    session->setUndoByteBudget(1);
    records.clear();
    records.push_back(PDFOCRSession::prepareRecord(2, createResult(2, { createLine(QStringLiteral("third step")) })));
    QCOMPARE(session->replacePreparedRecords(std::move(records), QStringLiteral("Third")).size(), size_t(1));
    QCOMPARE(session->getUndoText(), QStringLiteral("Third"));
    session->undo();
    QVERIFY(!session->canUndo());
    QCOMPARE(wordTexts(&state, 2), QStringList({ QStringLiteral("second"), QStringLiteral("step") }));

    // The number of the steps is bounded too
    session->clearHistory();
    session->setUndoByteBudget(PDFOCRSession::DefaultUndoByteBudget);
    int undoCount = 0;
    for (int i = 0; i < 201; ++i)
    {
        records.clear();
        records.push_back(PDFOCRSession::prepareRecord(2, createResult(2, { createLine(QStringLiteral("step")) })));
        QCOMPARE(session->replacePreparedRecords(std::move(records), QString::number(i)).size(), size_t(1));
    }
    while (session->canUndo())
    {
        session->undo();
        ++undoCount;
    }
    QCOMPARE(undoCount, 200);
}

void OCRReviewTest::replacementAlignable()
{
    // SECURITY_TODO item 100, R11a-11, R11c-2: a line with a hit across its words is aligned again by the session, at
    // most MaximumAlignedLineWords words of it - as it is and as the replacement makes it
    const int bound = int(PDFOCRReviewEdits::MaximumAlignedLineWords);
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(3));
    const QString pairs = QStringLiteral("a b ").repeated(bound / 2);
    QVERIFY(setResult(&state, createResult(0, { createLine(QStringLiteral("a b")), createLine(pairs), createLine(QStringLiteral("a b c")) })));
    QVERIFY(setResult(&state, createResult(1, { createLine(QStringLiteral("a b ") + QStringLiteral("w ").repeated(bound - 1)) })));
    const PDFOCRSession* session = state.getSession();
    const PDFOCRPageResult& first = *session->getPage(0);
    const PDFOCRPageResult& second = *session->getPage(1);

    // The second line of page 1 has 500 words: two words for two keep it, three for two make 750
    const std::vector<PDFOCRSession::FindHit> hits = session->find({ 0 }, QStringLiteral("a b"), PDFOCRSession::FindOptions());
    QCOMPARE(hits.size(), size_t(bound / 2 + 2));
    QVERIFY(PDFOCRReviewEdits::isReplacementAlignable(first, hits, QStringLiteral("x y")));
    QVERIFY(PDFOCRReviewEdits::isReplacementAlignable(first, hits, QString()));
    QVERIFY(!PDFOCRReviewEdits::isReplacementAlignable(first, hits, QStringLiteral("x y z")));

    // A line of 501 words is not aligned by any phrase; hits inside single words align nothing
    QVERIFY(!PDFOCRReviewEdits::isReplacementAlignable(second, session->find({ 1 }, QStringLiteral("a b"), PDFOCRSession::FindOptions()), QStringLiteral("x")));
    QVERIFY(PDFOCRReviewEdits::isReplacementAlignable(second, session->find({ 1 }, QStringLiteral("w"), PDFOCRSession::FindOptions()), QStringLiteral("x")));

    // The quick answer from the lengths: a line of usual words needs no search; it never says yes where the hits say no,
    // and it leaves a line near the bound to them
    QVERIFY(setResult(&state, createResult(2, { createLine(QStringLiteral("the market of the market")) })));
    QVERIFY(PDFOCRReviewEdits::isAnyReplacementAlignable(*session->getPage(2), QStringLiteral("the market"), QStringLiteral("a new market")));
    QVERIFY(!PDFOCRReviewEdits::isAnyReplacementAlignable(first, QStringLiteral("a b"), QStringLiteral("x y z")));
    QVERIFY(!PDFOCRReviewEdits::isAnyReplacementAlignable(second, QStringLiteral("a b"), QStringLiteral("x")));
    for (int pairCount = 1; pairCount <= bound / 2; ++pairCount)
    {
        QVERIFY(setResult(&state, createResult(2, { createLine(QStringLiteral("a b ").repeated(pairCount)) })));
        const PDFOCRPageResult& page = *session->getPage(2);
        const std::vector<PDFOCRSession::FindHit> pageHits = session->find({ 2 }, QStringLiteral("a b"), PDFOCRSession::FindOptions());
        const QString replacement = QStringLiteral("x y z u");
        QVERIFY(!PDFOCRReviewEdits::isAnyReplacementAlignable(page, QStringLiteral("a b"), replacement) || PDFOCRReviewEdits::isReplacementAlignable(page, pageHits, replacement));
    }

    // Without a hit there is nothing to align; the hits of another record are refused
    QVERIFY(PDFOCRReviewEdits::isReplacementAlignable(second, { }, QStringLiteral("x")));
    QVERIFY(setResult(&state, createResult(2, { createLine(QStringLiteral("a b")) })));
    QVERIFY(!PDFOCRReviewEdits::isReplacementAlignable(*session->getPage(2), session->find({ 0 }, QStringLiteral("c"), PDFOCRSession::FindOptions()), QStringLiteral("x")));
}

void OCRReviewTest::replaceJobReplacesAsTheSession_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<QString>("replacement");
    QTest::addColumn<bool>("isCaseSensitive");
    QTest::addColumn<bool>("isWholeWords");

    QTest::newRow("word") << QStringLiteral("deve1oped") << QStringLiteral("developed") << false << false;
    QTest::newRow("inside") << QStringLiteral("e") << QStringLiteral("EE") << false << false;
    QTest::newRow("case") << QStringLiteral("Market") << QStringLiteral("Plan") << true << false;
    QTest::newRow("whole words") << QStringLiteral("develop") << QStringLiteral("grow") << false << true;
    QTest::newRow("phrase") << QStringLiteral("the market") << QStringLiteral("a new market") << false << false;
    QTest::newRow("emptied") << QStringLiteral("market") << QString() << false << false;
    QTest::newRow("nothing") << QStringLiteral("absent") << QStringLiteral("x") << false << false;
}

void OCRReviewTest::replaceJobReplacesAsTheSession()
{
    // P1 - P3: what the job makes over more windows is what PDFOCRSession::replaceAll makes in one call - every record,
    // the count, the pages, ONE step with its text and its size
    QFETCH(QString, text);
    QFETCH(QString, replacement);
    QFETCH(bool, isCaseSensitive);
    QFETCH(bool, isWholeWords);

    const int pageCount = 2 * PDFOCRReplaceJob::WINDOW_PAGES + 6;
    PDFOCRDocumentState state(nullptr);
    PDFOCRDocumentState expected(nullptr);
    for (PDFOCRDocumentState* current : { &state, &expected })
    {
        setUp(current, createEmptyDocument(pageCount));
        for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
        {
            // Every fifth page has no text to replace, every seventh a word marked Not text
            OCRReviewLines lines = { createLine(QStringLiteral("page %1").arg(pageIndex)) };
            if (pageIndex % 5 != 0)
            {
                lines.push_back(createLine(QStringLiteral("the market deve1oped and the Market will develop")));
                lines.push_back(createLine(QStringLiteral("what develops the market")));
            }
            QVERIFY(setResult(current, createResult(pageIndex, lines)));
            if (pageIndex % 5 != 0 && pageIndex % 7 == 0)
            {
                QVERIFY(current->getSession()->setWordReviewState(pageIndex, wordId(current, pageIndex, QStringLiteral("market")), PDFOCRReviewState::Discarded));
            }
        }
        current->getSession()->clearHistory();
    }

    PDFOCRReplaceRequest request = createReplaceRequest(pageCount, text, replacement);
    request.options.caseSensitive = isCaseSensitive;
    request.options.wholeWords = isWholeWords;
    const int count = expected.getSession()->replaceAll(request.pages, text, replacement, request.options);
    QCOMPARE(count > 0, text != QStringLiteral("absent"));

    PDFOCRReplaceJob job(&state, nullptr);
    QSignalSpy finishedSpy(&job, &PDFOCRReplaceJob::finished);
    QSignalSpy undoSpy(state.getSession(), &PDFOCRSession::undoRedoChanged);
    QVERIFY(job.start(request).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.size(), qsizetype(1), getTimeLimit());
    const PDFOCRReplaceReport report = finishedSpy.front().front().value<PDFOCRReplaceReport>();
    QCOMPARE(report.outcome.status, PDFOCRPartStatus::Done);
    QCOMPARE(report.occurrences, count);
    QCOMPARE(report.changedPages, expected.getSession()->getUndoPages());
    QVERIFY(report.leftOutPages.empty());
    QVERIFY(!job.isRunning());
    QCOMPARE(undoSpy.size(), qsizetype(count > 0 ? 1 : 0));

    // The records are equal in every value; of the times of the edits (now) only their presence
    const QDateTime anyTime(QDate(2026, 1, 1), QTime(0, 0));
    for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        PDFOCRPageResult actualPage = *state.getSession()->getPage(pageIndex);
        PDFOCRPageResult expectedPage = *expected.getSession()->getPage(pageIndex);
        for (PDFOCRPageResult* page : { &actualPage, &expectedPage })
        {
            for (PDFOCRBlock& block : page->blocks)
            {
                for (PDFOCRLine& line : block.lines)
                {
                    for (PDFOCRWord& pageWord : line.words)
                    {
                        if (pageWord.reviewTime)
                        {
                            pageWord.reviewTime = anyTime;
                        }
                    }
                }
            }
        }
        QVERIFY2(actualPage == expectedPage, qPrintable(wordTexts(&state, pageIndex).join(QChar(' '))));
    }
    QCOMPARE(state.getSession()->canUndo(), count > 0);
    QCOMPARE(state.getSession()->getUndoText(), expected.getSession()->getUndoText());
    QCOMPARE(state.getSession()->getUndoPages(), expected.getSession()->getUndoPages());
    if (count > 0)
    {
        state.getSession()->undo();
        QVERIFY(!state.getSession()->canUndo());
        QCOMPARE(wordTexts(&state, 1), QStringList({ QStringLiteral("page"), QStringLiteral("1"), QStringLiteral("the"), QStringLiteral("market"), QStringLiteral("deve1oped"),
                                                     QStringLiteral("and"), QStringLiteral("the"), QStringLiteral("Market"), QStringLiteral("will"), QStringLiteral("develop"),
                                                     QStringLiteral("what"), QStringLiteral("develops"), QStringLiteral("the"), QStringLiteral("market") }));
    }
}

void OCRReviewTest::replaceJobWindowsAndProgress()
{
    // P1, P6: at most WINDOW_PAGES pages are copied and computed at once, the next ones only from the event loop; the
    // progress counts pages. Nothing is replaced before the last window
    const int pageCount = PDFOCRReplaceJob::WINDOW_PAGES + 8;
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(pageCount));
    for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        QVERIFY(setResult(&state, createResult(pageIndex, { createLine(QStringLiteral("banana")) })));
    }

    PDFOCRReplaceJob job(&state, nullptr);
    QSignalSpy finishedSpy(&job, &PDFOCRReplaceJob::finished);
    QSignalSpy pageSpy(state.getSession(), &PDFOCRSession::pageChanged);
    QCOMPARE(job.getDone(), 0);
    QCOMPARE(job.getTotal(), 0);
    QVERIFY(job.start(createReplaceRequest(pageCount, QStringLiteral("banana"), QStringLiteral("apple"))).isDone());
    QVERIFY(job.isRunning());
    QCOMPARE(job.getTotal(), pageCount);
    QVERIFY(waitForPages(job, PDFOCRReplaceJob::WINDOW_PAGES));
    QThread::msleep(20);
    QCOMPARE(job.getDone(), PDFOCRReplaceJob::WINDOW_PAGES);
    QCOMPARE(pageSpy.size(), qsizetype(0));
    QCOMPARE(wordTexts(&state, 0), QStringList({ QStringLiteral("banana") }));

    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.size(), qsizetype(1), getTimeLimit());
    QCOMPARE(finishedSpy.front().front().value<PDFOCRReplaceReport>().occurrences, pageCount);
    QCOMPARE(pageSpy.size(), qsizetype(pageCount));
    QCOMPARE(job.getDone(), 0);
    QCOMPARE(job.getTotal(), 0);

    // Large pages: a window ends after 20 000 words, whatever the number of its pages (P8). Three pages of 12 000 words:
    // the first two reach the bound, the third one waits
    PDFOCRDocumentState large(nullptr);
    setUp(&large, createEmptyDocument(3));
    const OCRReviewLines lines(40, std::vector<OCRReviewWordSpec>(300, OCRReviewWordSpec{ QStringLiteral("banana"), 90.0, 1 }));
    for (PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        QVERIFY(setResult(&large, createResult(pageIndex, lines)));
    }
    PDFOCRReplaceJob largeJob(&large, nullptr);
    QSignalSpy largeSpy(&largeJob, &PDFOCRReplaceJob::finished);
    QVERIFY(largeJob.start(createReplaceRequest(3, QStringLiteral("banana"), QStringLiteral("apple"))).isDone());
    QVERIFY(waitForPages(largeJob, 2));
    QThread::msleep(100);
    QCOMPARE(largeJob.getDone(), 2);
    QTRY_COMPARE_WITH_TIMEOUT(largeSpy.size(), qsizetype(1), getTimeLimit());
    QCOMPARE(largeSpy.front().front().value<PDFOCRReplaceReport>().occurrences, 3 * 12000);
}

void OCRReviewTest::replaceJobEditMeanwhile()
{
    // P4: the review goes on. A page changed after its copy is computed again from its new record; a page in work at the
    // end is left out; the edit of the user stays a step of its own under the one of the replacement
    const int pageCount = PDFOCRReplaceJob::WINDOW_PAGES + 4;
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(pageCount));
    for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        QVERIFY(setResult(&state, createResult(pageIndex, { createLine(QStringLiteral("banana split banana")) })));
    }
    PDFOCRSession* session = state.getSession();
    session->clearHistory();

    PDFOCRReplaceJob job(&state, nullptr);
    QSignalSpy finishedSpy(&job, &PDFOCRReplaceJob::finished);
    QVERIFY(job.start(createReplaceRequest(pageCount, QStringLiteral("banana"), QStringLiteral("apple"))).isDone());

    // Page 1 is computed already (its result waits for the event loop), the last page is not copied yet
    QVERIFY(waitForPages(job, PDFOCRReplaceJob::WINDOW_PAGES));
    QVERIFY(session->setWordText(0, wordId(&state, 0, QStringLiteral("split")), QStringLiteral("shake")));
    QVERIFY(session->setWordText(pageCount - 1, wordId(&state, pageCount - 1, QStringLiteral("banana")), QStringLiteral("cherry")));
    QCOMPARE(job.getDone(), PDFOCRReplaceJob::WINDOW_PAGES - 1);
    QVERIFY(state.setActivity(PDFOCRActivity::Recognizing));
    QVERIFY(state.setPagesInWork(state.getRevision(), { 5 }));

    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.size(), qsizetype(1), getTimeLimit());
    const PDFOCRReplaceReport report = finishedSpy.front().front().value<PDFOCRReplaceReport>();
    QCOMPARE(report.outcome.status, PDFOCRPartStatus::Done);
    QCOMPARE(report.leftOutPages, std::vector<PDFInteger>({ 5 }));
    QCOMPARE(report.changedPages.size(), size_t(pageCount - 1));
    QCOMPARE(report.occurrences, 2 * (pageCount - 1) - 1);
    QCOMPARE(wordTexts(&state, 0), QStringList({ QStringLiteral("apple"), QStringLiteral("shake"), QStringLiteral("apple") }));
    QCOMPARE(wordTexts(&state, 5), QStringList({ QStringLiteral("banana"), QStringLiteral("split"), QStringLiteral("banana") }));
    QCOMPARE(wordTexts(&state, pageCount - 1), QStringList({ QStringLiteral("cherry"), QStringLiteral("split"), QStringLiteral("apple") }));

    // One undo takes the replacement back and keeps the two corrections
    session->undo();
    QCOMPARE(wordTexts(&state, 0), QStringList({ QStringLiteral("banana"), QStringLiteral("shake"), QStringLiteral("banana") }));
    QCOMPARE(wordTexts(&state, pageCount - 1), QStringList({ QStringLiteral("cherry"), QStringLiteral("split"), QStringLiteral("banana") }));
    QVERIFY(session->canUndo());

    // A page whose only occurrence the user corrected meanwhile is no page of the step
    QVERIFY(state.setPagesInWork(state.getRevision(), { }));
    session->clearHistory();
    finishedSpy.clear();
    QVERIFY(job.start(createReplaceRequest(2, QStringLiteral("split"), QStringLiteral("bread"))).isDone());
    QVERIFY(waitForPages(job, 2));
    QVERIFY(session->setWordText(1, wordId(&state, 1, QStringLiteral("split")), QStringLiteral("cake")));
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.size(), qsizetype(1), getTimeLimit());
    QCOMPARE(finishedSpy.front().front().value<PDFOCRReplaceReport>().occurrences, 0);
    QCOMPARE(wordTexts(&state, 1), QStringList({ QStringLiteral("banana"), QStringLiteral("cake"), QStringLiteral("banana") }));
    QCOMPARE(session->getUndoPages(), std::vector<PDFInteger>({ 1 }));
}

void OCRReviewTest::replaceJobStopped()
{
    // P5: Stop replaces nothing - no step, no signal of the session; the report comes from the event loop. P7: until it
    // has come no other run starts
    const int pageCount = PDFOCRReplaceJob::WINDOW_PAGES + 4;
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(pageCount));
    for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        QVERIFY(setResult(&state, createResult(pageIndex, { createLine(QStringLiteral("banana")) })));
    }
    PDFOCRReplaceJob job(&state, nullptr);
    QSignalSpy finishedSpy(&job, &PDFOCRReplaceJob::finished);
    QSignalSpy pageSpy(state.getSession(), &PDFOCRSession::pageChanged);
    QSignalSpy undoSpy(state.getSession(), &PDFOCRSession::undoRedoChanged);
    const PDFOCRReplaceRequest request = createReplaceRequest(pageCount, QStringLiteral("banana"), QStringLiteral("apple"));

    // Without a run a stop is nothing
    job.stop();
    QCoreApplication::processEvents();
    QCOMPARE(finishedSpy.size(), qsizetype(0));

    QVERIFY(job.start(request).isDone());
    QVERIFY(waitForPages(job, PDFOCRReplaceJob::WINDOW_PAGES));
    QCOMPARE(job.start(request).status, PDFOCRPartStatus::Refused);
    job.stop();
    job.stop();
    QCOMPARE(finishedSpy.size(), qsizetype(0));
    QVERIFY(job.isRunning());
    const PDFOCRPartOutcome second = job.start(request);
    QCOMPARE(second.status, PDFOCRPartStatus::Refused);
    QVERIFY(!second.reason.isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.size(), qsizetype(1), getTimeLimit());
    const PDFOCRReplaceReport report = finishedSpy.front().front().value<PDFOCRReplaceReport>();
    QCOMPARE(report.outcome.status, PDFOCRPartStatus::Canceled);
    QCOMPARE(report.occurrences, 0);
    QVERIFY(report.changedPages.empty());
    QVERIFY(!job.isRunning());
    QTest::qWait(50);
    QCOMPARE(finishedSpy.size(), qsizetype(1));
    QCOMPARE(pageSpy.size(), qsizetype(0));
    QCOMPARE(undoSpy.size(), qsizetype(0));
    QVERIFY(!state.getSession()->canUndo());
    QCOMPARE(wordTexts(&state, 0), QStringList({ QStringLiteral("banana") }));

    // The next run is a whole one; a stop out of a slot of the take-over comes too late
    connect(state.getSession(), &PDFOCRSession::pageChanged, &job, &PDFOCRReplaceJob::stop);
    QVERIFY(job.start(request).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.size(), qsizetype(2), getTimeLimit());
    QCOMPARE(finishedSpy.back().front().value<PDFOCRReplaceReport>().outcome.status, PDFOCRPartStatus::Done);
    QCOMPARE(finishedSpy.back().front().value<PDFOCRReplaceReport>().occurrences, pageCount);
    QCoreApplication::processEvents();
    QCOMPARE(finishedSpy.size(), qsizetype(2));
}

void OCRReviewTest::replaceJobEndsWithTheRevision()
{
    // P5: a new revision, records moved to other pages and a project loaded over the results stop the run
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(3));
    for (PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        QVERIFY(setResult(&state, createResult(pageIndex, { createLine(QStringLiteral("banana")) })));
    }
    PDFOCRReplaceJob job(&state, nullptr);
    QSignalSpy finishedSpy(&job, &PDFOCRReplaceJob::finished);
    const PDFOCRReplaceRequest request = createReplaceRequest(3, QStringLiteral("banana"), QStringLiteral("apple"));

    QVERIFY(job.start(request).isDone());
    state.getSession()->renumberPages({ { 0, 1 }, { 1, 0 } }, { });
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.size(), qsizetype(1), getTimeLimit());
    QCOMPARE(finishedSpy.back().front().value<PDFOCRReplaceReport>().outcome.status, PDFOCRPartStatus::Canceled);

    QVERIFY(job.start(request).isDone());
    setUp(&state, createEmptyDocument(3));
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.size(), qsizetype(2), getTimeLimit());
    QCOMPARE(finishedSpy.back().front().value<PDFOCRReplaceReport>().outcome.status, PDFOCRPartStatus::Canceled);
    for (PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        QCOMPARE(wordTexts(&state, pageIndex), QStringList({ QStringLiteral("banana") }));
    }
    QVERIFY(!state.getSession()->canUndo());

    // A closed document has no report: closed during the window, and closed after a stop
    for (const bool isStopped : { false, true })
    {
        auto closed = std::make_unique<PDFOCRDocumentState>(nullptr);
        setUp(closed.get(), createEmptyDocument(1));
        QVERIFY(setResult(closed.get(), createResult(0, { createLine(QStringLiteral("banana")) })));
        PDFOCRReplaceJob closedJob(closed.get(), nullptr);
        QSignalSpy closedSpy(&closedJob, &PDFOCRReplaceJob::finished);
        QVERIFY(closedJob.start(createReplaceRequest(1, QStringLiteral("banana"), QStringLiteral("apple"))).isDone());
        if (isStopped)
        {
            closedJob.stop();
        }
        closed.reset();
        QTRY_VERIFY_WITH_TIMEOUT(!closedJob.isRunning(), getTimeLimit());
        QCOMPARE(closedSpy.size(), qsizetype(0));
        QCOMPARE(closedJob.start(request).status, PDFOCRPartStatus::Refused);
    }
}

void OCRReviewTest::replaceJobLongLineLeftOut()
{
    // P8, SECURITY_TODO item 100: the bound of the alignment holds for the line the work finds
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(2));
    const QString pairs = QStringLiteral("a b ").repeated(int(PDFOCRReviewEdits::MaximumAlignedLineWords) / 2);
    QVERIFY(setResult(&state, createResult(0, { createLine(pairs) })));
    QVERIFY(setResult(&state, createResult(1, { createLine(QStringLiteral("a b")) })));

    PDFOCRReplaceJob job(&state, nullptr);
    QSignalSpy finishedSpy(&job, &PDFOCRReplaceJob::finished);
    QVERIFY(job.start(createReplaceRequest(2, QStringLiteral("a b"), QStringLiteral("x y z"))).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.size(), qsizetype(1), getTimeLimit());
    const PDFOCRReplaceReport report = finishedSpy.front().front().value<PDFOCRReplaceReport>();
    QCOMPARE(report.outcome.status, PDFOCRPartStatus::Done);
    QCOMPARE(report.occurrences, 1);
    QCOMPARE(report.changedPages, std::vector<PDFInteger>({ 1 }));
    QCOMPARE(report.leftOutPages, std::vector<PDFInteger>({ 0 }));
    QCOMPARE(wordTexts(&state, 0).join(QChar(' ')), pairs.trimmed());
    QCOMPARE(wordTexts(&state, 1), QStringList({ QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z") }));
}

void OCRReviewTest::replaceJobRefusals()
{
    // Refused with a reason and without a report: no document, no text to find
    PDFOCRDocumentState state(nullptr);
    PDFOCRReplaceJob job(&state, nullptr);
    PDFOCRReplaceJob orphan(nullptr, nullptr);
    QSignalSpy finishedSpy(&job, &PDFOCRReplaceJob::finished);
    const PDFOCRReplaceRequest request = createReplaceRequest(1, QStringLiteral("banana"), QStringLiteral("apple"));
    for (PDFOCRReplaceJob* current : { &job, &orphan })
    {
        const PDFOCRPartOutcome outcome = current->start(request);
        QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
        QVERIFY(!outcome.reason.isEmpty());
        QVERIFY(!current->isRunning());
    }
    setUp(&state, createEmptyDocument(2));
    const PDFOCRPartOutcome noText = job.start(createReplaceRequest(1, QString(), QStringLiteral("apple")));
    QCOMPARE(noText.status, PDFOCRPartStatus::Refused);
    QVERIFY(!noText.reason.isEmpty());
    QCoreApplication::processEvents();
    QCOMPARE(finishedSpy.size(), qsizetype(0));

    // A request without a page, or of pages without a record, ends as Done with nothing replaced and no step
    for (const int pageCount : { 0, 2 })
    {
        finishedSpy.clear();
        QVERIFY(job.start(createReplaceRequest(pageCount, QStringLiteral("banana"), QStringLiteral("apple"))).isDone());
        QCOMPARE(finishedSpy.size(), qsizetype(0));
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.size(), qsizetype(1), getTimeLimit());
        const PDFOCRReplaceReport report = finishedSpy.front().front().value<PDFOCRReplaceReport>();
        QCOMPARE(report.outcome.status, PDFOCRPartStatus::Done);
        QCOMPARE(report.occurrences, 0);
        QVERIFY(!state.getSession()->canUndo());
    }

    // P7: a second start while one runs, also while a stopped one has not reported yet; the first one ends as if alone
    QVERIFY(setResult(&state, createResult(0, { createLine(QStringLiteral("banana")) })));
    for (const bool isStopped : { false, true })
    {
        finishedSpy.clear();
        QVERIFY(job.start(createReplaceRequest(1, QStringLiteral("banana"), QStringLiteral("apple"))).isDone());
        if (isStopped)
        {
            job.stop();
        }
        const PDFOCRPartOutcome second = job.start(createReplaceRequest(1, QStringLiteral("apple"), QStringLiteral("cherry")));
        QCOMPARE(second.status, PDFOCRPartStatus::Refused);
        QVERIFY(!second.reason.isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.size(), qsizetype(1), getTimeLimit());
        QCOMPARE(finishedSpy.front().front().value<PDFOCRReplaceReport>().outcome.status, isStopped ? PDFOCRPartStatus::Canceled : PDFOCRPartStatus::Done);
        QCOMPARE(wordTexts(&state, 0), QStringList({ QStringLiteral("apple") }));
    }
}

void OCRReviewTest::replaceJobDeletedByItsReceivers()
{
    // The job deleted while its work runs, by a slot of the take-over and by a slot of its report
    PDFOCRDocumentState state(nullptr);
    setUp(&state, createEmptyDocument(3));
    const PDFOCRReplaceRequest request = createReplaceRequest(3, QStringLiteral("banana"), QStringLiteral("apple"));
    for (int step = 0; step < 3; ++step)
    {
        for (PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
        {
            QVERIFY(setResult(&state, createResult(pageIndex, { createLine(QStringLiteral("banana")) })));
        }
        state.getSession()->clearHistory();

        QPointer<PDFOCRReplaceJob> job = new PDFOCRReplaceJob(&state, nullptr);
        int reports = 0;
        QObject context;
        connect(job.data(), &PDFOCRReplaceJob::finished, &context, [&reports, &job, step]()
        {
            ++reports;
            if (step == 2)
            {
                delete job.data();
            }
        });
        if (step == 1)
        {
            connect(state.getSession(), &PDFOCRSession::pageChanged, &context, [&job]() { delete job.data(); });
        }
        QVERIFY(job->start(request).isDone());
        if (step == 0)
        {
            delete job.data();
            QTest::qWait(50);
        }
        QTRY_VERIFY_WITH_TIMEOUT(!job, getTimeLimit());
        QCOMPARE(reports, step == 2 ? 1 : 0);

        // The step of the take-over is whole, whoever deletes the job in it
        QCOMPARE(state.getSession()->canUndo(), step > 0);
        QCOMPARE(wordTexts(&state, 2), QStringList({ step > 0 ? QStringLiteral("apple") : QStringLiteral("banana") }));
    }
}

QTEST_MAIN(OCRReviewTest)

#include "tst_ocrreviewtest.moc"
