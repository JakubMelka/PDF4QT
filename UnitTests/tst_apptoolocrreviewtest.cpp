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

// Recognize Text (convert.ocr), stage O3, package TREE: the tab Review of the right panel - the lazy tree over the
// cursor of the review (frames 59 convert-ocr-review, 61 -review-filter, 74 -review-context, 82 -review-complete), the
// list Show, the word card with Details (63, 64), the buttons and the keyboard (60), the items of More of the panel
// (69, 74), the dialogs Move line to block (75), the delete of a line (76) and Confirm all on page (81), the permission
// CopyContent, the bound of 2 000 pages and the deletion order. The expected texts are the texts of the frames
// (GUI_overhaul/ocr_tool/navrh.md); a text without a frame is the text of the package report. Every row works through
// the real workspace, its state and its cursor over hand-written results.

#include "pdfappocrcontributions.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfappocrreviewcommands.h"
#include "pdfappocrreviewdialogs.h"
#include "pdfappocrreviewfield.h"
#include "pdfappocrreviewmodel.h"
#include "pdfappocrreviewpart.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfapplocale.h"
#include "pdfapptoolpanelparts.h"

#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrenvironment.h"
#include "pdfocrreviewcursor.h"
#include "pdfocrreviewedits.h"
#include "pdfocrsession.h"

#include "pdfcomponentdelegates.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfwidgetstyleproperties.h"

#include <QAbstractItemModelTester>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSignalSpy>
#include <QVBoxLayout>
#include <QtTest>

#include <memory>
#include <vector>

using pdf::PDFInteger;
using Command = pdf::PDFAppOcrReviewCommands::Command;
using Filter = pdf::PDFOCRReviewFilter;
using ReviewCommand = pdf::PDFOCRReviewCommand;

/// A word of a hand-made result: its text, its score (negative = no score) and what the dictionary said (1 found,
/// 0 not found, -1 nothing)
struct OcrReviewWordSpec
{
    QString text;
    double score = 95.0;
    int dictionary = 1;
};

using OcrReviewLines = std::vector<std::vector<OcrReviewWordSpec>>;
using OcrReviewBlocks = std::vector<OcrReviewLines>;

/// A workspace without an application context over a document built in memory and the page of the tab Review in a
/// window; the part is created by the tool contribution of the package
class OcrReviewFixture
{
public:
    explicit OcrReviewFixture(int pageCount, bool canCopy = true)
    {
        workspace = new pdf::PDFAppOcrWorkspace(nullptr, nullptr);
        pdf::PDFDocumentBuilder builder;
        for (int i = 0; i < pageCount; ++i)
        {
            builder.appendPage(QRectF(0, 0, 600, 800));
        }
        document = pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
        workspace->setDocument(document, 1, QString(), pdf::PDFDocumentToolRenderContext());
        if (!canCopy)
        {
            // The permission of the document refused (decision D): a revision of the same document without it
            pdf::PDFOCRDocumentFacts facts = pdf::PDFOCRDocumentFacts::create(document.data(), QString());
            facts.canCopyContent = false;
            pdf::PDFOCRRevisionSettings settings;
            settings.document = document;
            state()->setRevision(pdf::PDFOCRRevisionEnvironment::create(settings), facts);
        }

        window = std::make_unique<QWidget>();
        QVBoxLayout* layout = new QVBoxLayout(window.get());
        layout->setContentsMargins(0, 0, 0, 0);
        page = new QWidget(window.get());
        page->setObjectName(QStringLiteral("ocrReviewPage"));
        QVBoxLayout* pageLayout = new QVBoxLayout(page);
        pageLayout->setContentsMargins(0, 0, 0, 0);
        layout->addWidget(page);
        window->resize(360, 1100);
    }

    ~OcrReviewFixture()
    {
        pdf::PDFDeferredDeletion::SynchronousDeletionScope scope;
        window.reset();
        delete workspace.data();
        settle();
    }

    /// The part by the contribution of the package, the window shown
    pdf::PDFAppOcrReviewPart* createPart()
    {
        pdf::PDFAppOcrToolParts parts;
        parts.workspace = workspace;
        parts.reviewPage = page;
        part = pdf::PDFAppOcrReviewPart::createPart(parts);
        window->show();
        isExposed = QTest::qWaitForWindowExposed(window.get());
        settle();
        return part;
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

    static pdf::PDFOCRPageResult createResult(PDFInteger pageIndex, const OcrReviewBlocks& blocks)
    {
        pdf::PDFOCRPageResult result;
        result.pageIndex = pageIndex;
        result.state = blocks.empty() ? pdf::PDFOCRPageState::NoText : pdf::PDFOCRPageState::Done;
        result.pageFingerprint = QByteArrayLiteral("fingerprint");
        result.provenance.engineId = QStringLiteral("test");
        result.generation = 1;

        qreal y = 700.0;
        for (const OcrReviewLines& lines : blocks)
        {
            pdf::PDFOCRBlock block;
            block.id = result.allocateId();
            for (const std::vector<OcrReviewWordSpec>& specs : lines)
            {
                pdf::PDFOCRLine line;
                line.id = result.allocateId();
                line.confidence = pdf::PDFOCRConfidence::fromRaw(84.0, 0.0, 100.0, pdf::PDFOCRConfidenceLevel::Line);
                qreal x = 20.0;
                for (const OcrReviewWordSpec& spec : specs)
                {
                    pdf::PDFOCRWord word;
                    word.id = result.allocateId();
                    word.text = spec.text;
                    word.originalText = spec.text;
                    word.language = QStringLiteral("eng");
                    word.quad = pdf::PDFOCRQuad::fromRect(QRectF(x, y, 40.0, 12.0));
                    word.confidence = spec.score < 0.0 ? pdf::PDFOCRConfidence::unknown() : pdf::PDFOCRConfidence::fromRaw(spec.score, 0.0, 100.0, pdf::PDFOCRConfidenceLevel::Word);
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
        }
        return result;
    }

    bool setResult(PDFInteger pageIndex, const OcrReviewBlocks& blocks)
    {
        return state()->setPageResult(state()->getRevision(), createResult(pageIndex, blocks));
    }

    /// The page of the frames: block 1 with two lines, block 2 with one; to review: summarizes (78), deve1oped (61, not
    /// in the dictionary), % (no score), Nordic (not in the dictionary), fifty (70)
    static OcrReviewBlocks getSampleBlocks()
    {
        return {
            { { { QStringLiteral("This"), 97.0, 1 }, { QStringLiteral("chapter"), 95.0, 1 }, { QStringLiteral("summarizes"), 78.0, 1 },
                { QStringLiteral("deve1oped"), 61.0, 0 }, { QStringLiteral("during"), 94.0, 1 } },
              { { QStringLiteral("%"), -1.0, -1 }, { QStringLiteral("Nordic"), 95.0, 0 }, { QStringLiteral("fifty"), 70.0, 1 } } },
            { { { QStringLiteral("Market"), 99.0, 1 }, { QStringLiteral("Analysis"), 98.0, 1 } } }
        };
    }

    pdf::PDFOCRDocumentState* state() const { return workspace->getState(); }
    pdf::PDFOCRReviewCursor* cursor() const { return workspace->getReviewCursor(); }
    pdf::PDFOCRSession* session() const { return state()->getSession(); }
    pdf::PDFAppOcrReviewModel* model() const { return part->getModel(); }
    pdf::PDFAppOcrReviewCommands* commands() const { return pdf::PDFAppOcrReviewCommands::get(workspace); }

    int wordId(PDFInteger pageIndex, const QString& text) const
    {
        const pdf::PDFOCRPageResult* result = session()->getPage(pageIndex);
        for (const pdf::PDFOCRWord* word : result ? result->getWords() : std::vector<const pdf::PDFOCRWord*>())
        {
            if (word->text == text)
            {
                return word->id;
            }
        }
        return 0;
    }

    const pdf::PDFOCRWord* word(PDFInteger pageIndex, int id) const
    {
        const pdf::PDFOCRPageResult* result = session()->getPage(pageIndex);
        return result ? result->findWord(id) : nullptr;
    }

    int lineIdOf(PDFInteger pageIndex, const QString& text) const
    {
        const pdf::PDFOCRPageResult* result = session()->getPage(pageIndex);
        const pdf::PDFOCRLine* line = result ? result->findLineOfWord(wordId(pageIndex, text)) : nullptr;
        return line ? line->id : 0;
    }

    /// The lines of a page as "block: text" in the reading order
    QStringList lineTexts(PDFInteger pageIndex) const
    {
        QStringList texts;
        const pdf::PDFOCRPageResult* result = session()->getPage(pageIndex);
        for (size_t b = 0; result && b < result->blocks.size(); ++b)
        {
            for (const pdf::PDFOCRLine& line : result->blocks[b].lines)
            {
                texts << QStringLiteral("%1: %2").arg(b + 1).arg(line.getText());
            }
        }
        return texts;
    }

    bool select(PDFInteger pageIndex, const QString& text) const
    {
        return cursor()->setCurrentWord(pageIndex, wordId(pageIndex, text));
    }

    /// The texts of the rows under a parent, of one column
    QStringList rowTexts(const QModelIndex& parent, int column = 0) const
    {
        QStringList texts;
        for (int row = 0; row < model()->rowCount(parent); ++row)
        {
            texts << model()->index(row, column, parent).data().toString();
        }
        return texts;
    }

    /// The menu "More" of the target, its items as "[CAPTION]" and texts (a disabled item with "-")
    QStringList moreTexts(const pdf::PDFAppOcrMenuTarget& target) const
    {
        QStringList texts;
        QMenu* menu = workspace->openMenu(pdf::PDFAppOcrMenuPoint::More, target, QPoint(0, 0), part.data());
        for (const QAction* action : menu ? menu->actions() : QList<QAction*>())
        {
            texts << (action->isSeparator() ? QStringLiteral("[%1]").arg(action->text()) : (action->isEnabled() ? action->text() : QStringLiteral("-") + action->text()));
        }
        workspace->closeMenu();
        settle();
        return texts;
    }

    QAction* moreAction(const pdf::PDFAppOcrMenuTarget& target, const QString& text) const
    {
        QMenu* menu = workspace->openMenu(pdf::PDFAppOcrMenuPoint::More, target, QPoint(0, 0), part.data());
        for (QAction* action : menu ? menu->actions() : QList<QAction*>())
        {
            if (action->text() == text)
            {
                return action;
            }
        }
        return nullptr;
    }

    pdf::PDFAppOcrMenuTarget target(PDFInteger pageIndex, const QString& wordText) const
    {
        pdf::PDFAppOcrMenuTarget result;
        result.pageIndex = pageIndex;
        result.wordId = wordId(pageIndex, wordText);
        result.lineId = lineIdOf(pageIndex, wordText);
        return result;
    }

    static bool hasLabel(const QWidget* widget, const QString& text)
    {
        for (const QLabel* label : widget ? widget->findChildren<QLabel*>() : QList<QLabel*>())
        {
            if (label->text() == text)
            {
                return true;
            }
        }
        return false;
    }

    std::unique_ptr<QWidget> window;
    QPointer<QWidget> page;
    QPointer<pdf::PDFAppOcrWorkspace> workspace;
    QPointer<pdf::PDFAppOcrReviewPart> part;
    pdf::PDFDocumentPointer document;
    bool isExposed = false;
};

class AppToolOcrReviewTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();
    void cleanup();

    // The tree
    void treeOf2000Pages();
    void rowsOfTheFilters();
    void decisionUpdatesTheRowNotTheTree();
    void otherWordsLoadThePageAgain();
    void pagesLeaveAndCome();
    void showList();
    void currentRowIsTheCursorsWord();

    // The word
    void wordCardTexts();
    void enterSavesTheCorrectionAndMoves();
    void keysOfTheReview();
    void focusLossWritesNothing();
    void typedTextIsNotLostSilently();
    void disabledButtonsSayWhy();
    void lineFieldSavesTheLine();
    void emptiedLineAsksToDeleteIt();

    // More and its dialogs
    void moreOfAWordAndOfALine();
    void moreItemsAreOneUndoStep();
    void moveLineToBlock();
    void confirmAllOnPage();
    void copyNeedsThePermission();

    // The rest
    void reviewComplete();
    void currentWordOutsideTheFilter();
    void accessibleTexts();
    void contributionFillsEveryPanel();
    void deletionOrder_data();
    void deletionOrder();

    // The fixes of stage O3 after R11a / R11b (FX11b) and the builds B4, B5
    void treeCopyNeedsThePermission();
    void filterRowsComeForMatchingWords();
    void blockCaptions();
    void resetKeepsPagesOpen();
    void lineFieldBounds();
    void lineFieldKeysEditTheLine();
    void deleteLineQuestionWithoutCopy();
    void statisticsSection();
    void regionsOfThePage();

    // The fix wave of stage O4 (FX12b)
    void markupShownAsText();
    void contentStaysAtTheTop();
    void splitNeedsAVisibleField();

private:
    QLocale m_previousLocale;
};

void AppToolOcrReviewTest::initTestCase()
{
    // The numbers of the frames are written in American English
    m_previousLocale = QLocale();
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    pdf::PDFAppLocale::setUiLocale(QLocale(QLocale::English, QLocale::UnitedStates));
}

void AppToolOcrReviewTest::cleanupTestCase()
{
    pdf::PDFAppLocale::setUiLocale(pdf::PDFAppLocale::getDefaultUiLocale());
    QLocale::setDefault(m_previousLocale);
}

void AppToolOcrReviewTest::init()
{
    // The tools are registered before the registry is cleared: the context of a row adds no parts, a row has only its own
    pdf::PDFAppToolGUIOcr::registerOcrTools(true);
    pdf::PDFAppOcrContributions::clear();
    pdf::PDFAppOcrReviewPart::registerPart();
}

void AppToolOcrReviewTest::cleanup()
{
    pdf::PDFAppOcrContributions::clear();
}

// ------------------------------------------------------------------ the tree

void AppToolOcrReviewTest::treeOf2000Pages()
{
    // 2 000 pages of 100 words, two of them to review on each page (scores below the threshold 80)
    OcrReviewFixture fixture(2000);
    for (int pageIndex = 0; pageIndex < 2000; ++pageIndex)
    {
        OcrReviewLines lines(2);
        for (int i = 0; i < 100; ++i)
        {
            lines[size_t(i / 50)].push_back({ QStringLiteral("w%1").arg(i), i == 10 || i == 60 ? 50.0 : 95.0, 1 });
        }
        QVERIFY(fixture.setResult(pageIndex, { lines }));
    }
    fixture.createPart();

    // The top level is the pages of the filter, nothing per word of a collapsed page
    pdf::PDFAppOcrReviewModel* model = fixture.model();
    QCOMPARE(model->rowCount(), 2000);
    QCOMPARE(model->rowCount(), fixture.cursor()->getPageCount(Filter::ToReview));
    QCOMPARE(model->getBuiltRowCount(), qint64(0));
    QCOMPARE(model->getLoadedPageCount(), 0);
    QCOMPARE(model->rowCount(model->getPageRow(1500)), 0);
    QVERIFY(model->hasChildren(model->getPageRow(1500)));

    // The view expands a page: the words of that page only
    fixture.part->getTree()->expand(model->getPageRow(1500));
    QCOMPARE(model->getLoadedPageCount(), 1);
    QCOMPARE(model->getBuiltRowCount(), qint64(2));
    QCOMPARE(fixture.rowTexts(model->getPageRow(1500)), QStringList({ QStringLiteral("w10"), QStringLiteral("w60") }));

    // A decision on a word of the page: its row and the numbers of its page, no rows built again
    QVERIFY(fixture.select(1500, QStringLiteral("w10")));
    QVERIFY(fixture.cursor()->execute(ReviewCommand::NotText).outcome.isDone());
    OcrReviewFixture::settle();
    QCOMPARE(model->getBuiltRowCount(), qint64(2));
    QCOMPARE(model->index(0, pdf::PDFAppOcrReviewModel::StateColumn, model->getPageRow(1500)).data().toString(), QStringLiteral("Not text"));
    QCOMPARE(model->getPageRow(1500).data().toString(), QStringLiteral("Page 1,501 · 1 to review"));

    // The view collapses the page: its rows go (from the event loop)
    fixture.part->getTree()->collapse(model->getPageRow(1500));
    QCOMPARE(model->getLoadedPageCount(), 1);
    OcrReviewFixture::settle();
    QCOMPARE(model->getLoadedPageCount(), 0);
    QCOMPARE(model->rowCount(model->getPageRow(1500)), 0);
}

void AppToolOcrReviewTest::rowsOfTheFilters()
{
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    pdf::PDFAppOcrReviewModel* model = fixture.model();

    // Frame 59: the header, the group with its count, the words to review in the reading order
    QCOMPARE(model->headerData(0, Qt::Horizontal).toString(), QStringLiteral("Text"));
    QCOMPARE(model->headerData(1, Qt::Horizontal).toString(), QStringLiteral("Confidence"));
    QCOMPARE(model->headerData(2, Qt::Horizontal).toString(), QStringLiteral("State"));
    QCOMPARE(fixture.rowTexts(QModelIndex()), QStringList({ QStringLiteral("Page 1 · 5 to review") }));
    const QModelIndex page = model->getPageRow(0);
    model->loadPage(0);
    QCOMPARE(fixture.rowTexts(page), QStringList({ QStringLiteral("summarizes"), QStringLiteral("deve1oped"), QStringLiteral("%"), QStringLiteral("Nordic"), QStringLiteral("fifty") }));
    QCOMPARE(fixture.rowTexts(page, 1), QStringList({ QStringLiteral("78"), QStringLiteral("61"), QStringLiteral("n/a"), QStringLiteral("95"), QStringLiteral("70") }));
    QCOMPARE(fixture.rowTexts(page, 2), QStringList(5, QStringLiteral("To review")));

    // The marks of the row: Semi Bold to review, the dictionary mark of deve1oped and Nordic
    QVERIFY(model->index(1, 0, page).data(pdf::PDFAppOcrReviewModel::IsToReviewRole).toBool());
    QVERIFY(model->index(1, 0, page).data(pdf::PDFAppOcrReviewModel::IsOutsideDictionaryRole).toBool());
    QVERIFY(!model->index(0, 0, page).data(pdf::PDFAppOcrReviewModel::IsOutsideDictionaryRole).toBool());
    QVERIFY(model->index(3, 0, page).data(pdf::PDFAppOcrReviewModel::IsOutsideDictionaryRole).toBool());
    QCOMPARE(model->index(1, 2, page).data(pdf::PDFAppOcrReviewModel::StateColorRole).toInt(), int(pdf::PDFThemeColors::AccentAmberIcon));

    // Frame 61: "All words" shows the lines with their words (no region level), each block after its caption (B5)
    fixture.cursor()->setFilter(Filter::AllWords);
    QCOMPARE(model->getFilter(), Filter::AllWords);
    QCOMPARE(fixture.rowTexts(QModelIndex()), QStringList({ QStringLiteral("Page 1 · 10 words") }));
    model->loadPage(0);
    const QModelIndex allPage = model->getPageRow(0);
    QCOMPARE(fixture.rowTexts(allPage), QStringList({ QStringLiteral("Block 1 (Text block)"), QStringLiteral("This chapter summarizes deve1oped during"), QStringLiteral("% Nordic fifty"),
                                                      QStringLiteral("Block 2 (Text block)"), QStringLiteral("Market Analysis") }));
    QCOMPARE(fixture.rowTexts(allPage, 1), QStringList({ QString(), QStringLiteral("84"), QStringLiteral("84"), QString(), QStringLiteral("84") }));
    const QModelIndex firstLine = model->index(1, 0, allPage);
    QCOMPARE(model->getRowKind(firstLine), pdf::PDFAppOcrReviewModel::RowKind::Line);
    QCOMPARE(fixture.rowTexts(firstLine), QStringList({ QStringLiteral("This"), QStringLiteral("chapter"), QStringLiteral("summarizes"), QStringLiteral("deve1oped"), QStringLiteral("during") }));
    QCOMPARE(fixture.rowTexts(firstLine, 2), QStringList({ QString(), QString(), QStringLiteral("To review"), QStringLiteral("To review"), QString() }));
    QVERIFY(!model->index(0, 0, firstLine).data(pdf::PDFAppOcrReviewModel::IsToReviewRole).toBool());
    QCOMPARE(model->getWord(model->index(3, 0, firstLine)), (pdf::PDFOCRReviewWord{ 0, fixture.wordId(0, QStringLiteral("deve1oped")) }));

    // The other filters (frame 61 lists them): below the threshold
    fixture.cursor()->setFilter(Filter::BelowThreshold);
    model->loadPage(0);
    QCOMPARE(fixture.rowTexts(QModelIndex()), QStringList({ QStringLiteral("Page 1 · 3 below threshold") }));
    QCOMPARE(fixture.rowTexts(model->getPageRow(0)), QStringList({ QStringLiteral("summarizes"), QStringLiteral("deve1oped"), QStringLiteral("fifty") }));

    // The text of an empty tree of a filter without a word
    fixture.cursor()->setFilter(Filter::Corrected);
    QCOMPARE(model->rowCount(), 0);
    QVERIFY(fixture.part->getEmptyLabel()->isVisible());
    QCOMPARE(fixture.part->getEmptyLabel()->text(), QStringLiteral("No word of the document is shown by this filter."));
}

void AppToolOcrReviewTest::decisionUpdatesTheRowNotTheTree()
{
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    pdf::PDFAppOcrReviewModel* model = fixture.model();
    QVERIFY(fixture.select(0, QStringLiteral("deve1oped")));
    OcrReviewFixture::settle();

    QSignalSpy removed(model, &QAbstractItemModel::rowsRemoved);
    QSignalSpy inserted(model, &QAbstractItemModel::rowsInserted);
    QSignalSpy reset(model, &QAbstractItemModel::modelReset);
    QSignalSpy changed(model, &QAbstractItemModel::dataChanged);

    // Confirm and Next: the row stays with its new state (frame 64), the group counts again
    QVERIFY(fixture.cursor()->execute(ReviewCommand::ConfirmAndNext).outcome.isDone());
    QCOMPARE(changed.count(), 0);   // only from the slot of reviewChanged (queued)
    OcrReviewFixture::settle();
    QCOMPARE(removed.count(), 0);
    QCOMPARE(inserted.count(), 0);
    QCOMPARE(reset.count(), 0);
    QVERIFY(changed.count() > 0);
    const QModelIndex page = model->getPageRow(0);
    QCOMPARE(fixture.rowTexts(page), QStringList({ QStringLiteral("summarizes"), QStringLiteral("deve1oped"), QStringLiteral("%"), QStringLiteral("Nordic"), QStringLiteral("fifty") }));
    QCOMPARE(model->index(1, 2, page).data().toString(), QStringLiteral("Confirmed"));
    QCOMPARE(page.data().toString(), QStringLiteral("Page 1 · 4 to review"));
}

void AppToolOcrReviewTest::otherWordsLoadThePageAgain()
{
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    fixture.cursor()->setFilter(Filter::AllWords);
    pdf::PDFAppOcrReviewModel* model = fixture.model();
    model->loadPage(0);
    OcrReviewFixture::settle();
    QSignalSpy reset(model, &QAbstractItemModel::modelReset);
    QSignalSpy removed(model, &QAbstractItemModel::rowsRemoved);

    // A merge of the session (EDIT-08: the texts joined): the page gets its rows again, the tree is not reset
    int newId = 0;
    QVERIFY(fixture.session()->mergeWords(0, fixture.wordId(0, QStringLiteral("summarizes")), fixture.wordId(0, QStringLiteral("deve1oped")), &newId));
    OcrReviewFixture::settle();
    QCOMPARE(reset.count(), 0);
    QCOMPARE(removed.count(), 1);
    const QModelIndex firstLine = model->index(1, 0, model->getPageRow(0));
    QCOMPARE(fixture.rowTexts(firstLine), QStringList({ QStringLiteral("This"), QStringLiteral("chapter"), QStringLiteral("summarizesdeve1oped"), QStringLiteral("during") }));
}

void AppToolOcrReviewTest::pagesLeaveAndCome()
{
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    QVERIFY(fixture.setResult(2, { { { { QStringLiteral("ok"), 99.0, 1 }, { QStringLiteral("bad"), 10.0, 1 } } } }));
    fixture.createPart();
    pdf::PDFAppOcrReviewModel* model = fixture.model();
    QCOMPARE(fixture.rowTexts(QModelIndex()), QStringList({ QStringLiteral("Page 1 · 5 to review"), QStringLiteral("Page 3 · 1 to review") }));
    QSignalSpy reset(model, &QAbstractItemModel::modelReset);
    QSignalSpy removed(model, &QAbstractItemModel::rowsRemoved);
    QSignalSpy inserted(model, &QAbstractItemModel::rowsInserted);

    // Page 3 has no word to review any more: its group goes, the tree stays
    int count = 0;
    QVERIFY(fixture.session()->confirmAllWords(2, &count));
    OcrReviewFixture::settle();
    QCOMPARE(fixture.rowTexts(QModelIndex()), QStringList({ QStringLiteral("Page 1 · 5 to review") }));
    QCOMPARE(reset.count(), 0);
    QCOMPARE(removed.count(), 1);
    QVERIFY(!removed.first().at(0).value<QModelIndex>().isValid());

    // Undo: it comes back at its place
    fixture.session()->undo();
    OcrReviewFixture::settle();
    QCOMPARE(fixture.rowTexts(QModelIndex()), QStringList({ QStringLiteral("Page 1 · 5 to review"), QStringLiteral("Page 3 · 1 to review") }));
    QCOMPARE(inserted.count(), 1);
    QCOMPARE(reset.count(), 0);
}

void AppToolOcrReviewTest::showList()
{
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    pdf::PDFAppOcrChoiceBox* list = fixture.part->getShowList();

    // Frame 61: the eight entries in their order, the count as the description line, the icons
    const QStringList titles = { QStringLiteral("All words"), QStringLiteral("Words to review"), QStringLiteral("Words below the confidence threshold"),
                                 QStringLiteral("Words not found in the dictionary"), QStringLiteral("Words with unknown confidence"),
                                 QStringLiteral("Corrected words"), QStringLiteral("Confirmed words"), QStringLiteral("Not text") };
    const QStringList counts = { QString(), QStringLiteral("5"), QStringLiteral("3"), QStringLiteral("2"), QStringLiteral("1"), QStringLiteral("0"), QStringLiteral("0"), QStringLiteral("0") };
    const QStringList icons = { QStringLiteral("list"), QStringLiteral("ocr-review"), QStringLiteral("confidence"), QStringLiteral("dictionary"),
                                QStringLiteral("help-circle"), QStringLiteral("edit"), QStringLiteral("check"), QStringLiteral("not-text") };
    QCOMPARE(list->count(), 8);
    for (int i = 0; i < 8; ++i)
    {
        QCOMPARE(list->itemText(i), titles[i]);
        QCOMPARE(list->itemData(i, pdf::PDFComponentRoles::SubtitleRole).toString(), counts[i]);
        QCOMPARE(list->itemData(i, pdf::PDFComponentRoles::IconNameRole).toString(), icons[i]);
    }
    QCOMPARE(list->currentText(), QStringLiteral("Words to review"));
    QCOMPARE(list->accessibleName(), QStringLiteral("Show"));

    // The choice of the user is the filter of the cursor; the counts follow a decision
    list->setCurrentIndex(0);
    Q_EMIT list->activated(0);
    QCOMPARE(fixture.cursor()->getFilter(), Filter::AllWords);
    QCOMPARE(fixture.model()->getFilter(), Filter::AllWords);
    QVERIFY(fixture.select(0, QStringLiteral("fifty")));
    QVERIFY(fixture.cursor()->execute(ReviewCommand::NotText).outcome.isDone());
    OcrReviewFixture::settle();
    QCOMPARE(list->itemData(1, pdf::PDFComponentRoles::SubtitleRole).toString(), QStringLiteral("4"));
    QCOMPARE(list->itemData(7, pdf::PDFComponentRoles::SubtitleRole).toString(), QStringLiteral("1"));
    QCOMPARE(list->currentText(), QStringLiteral("All words"));

    // A filter set from outside: the list follows
    fixture.cursor()->setFilter(Filter::NotText);
    QCOMPARE(list->currentText(), QStringLiteral("Not text"));
}

void AppToolOcrReviewTest::currentRowIsTheCursorsWord()
{
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    pdf::PDFAppOcrReviewModel* model = fixture.model();
    pdf::PDFTreeView* tree = fixture.part->getTree();

    // The cursor moves (the canvas, Find): its page opens, its word is the current row
    QVERIFY(fixture.select(0, QStringLiteral("Nordic")));
    QVERIFY(tree->isExpanded(model->getPageRow(0)));
    QCOMPARE(model->getWord(tree->currentIndex()), (pdf::PDFOCRReviewWord{ 0, fixture.wordId(0, QStringLiteral("Nordic")) }));

    // The user chooses a row: the cursor follows from the event loop
    const QModelIndex fifty = model->getWordRow({ 0, fixture.wordId(0, QStringLiteral("fifty")) });
    tree->setCurrentIndex(fifty);
    QCOMPARE(fixture.cursor()->getCurrentWord().wordId, fixture.wordId(0, QStringLiteral("Nordic")));
    QCoreApplication::processEvents();
    QCOMPARE(fixture.cursor()->getCurrentWord().wordId, fixture.wordId(0, QStringLiteral("fifty")));
    QCOMPARE(fixture.part->getTextField()->text(), QStringLiteral("fifty"));

    // Under "All words" the line of the word opens too
    fixture.cursor()->setFilter(Filter::AllWords);
    QVERIFY(fixture.select(0, QStringLiteral("Market")));
    const QModelIndex market = model->getWordRow({ 0, fixture.wordId(0, QStringLiteral("Market")) });
    QVERIFY(market.isValid());
    QVERIFY(tree->isExpanded(market.parent()));
    QCOMPARE(tree->currentIndex(), market);
}

// ------------------------------------------------------------------ the word

void AppToolOcrReviewTest::wordCardTexts()
{
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    pdf::PDFAppOcrReviewPart* part = fixture.part;

    // Frames 59 and 63
    QCOMPARE(part->getTitleLabel()->text(), QStringLiteral("5 to review · 0 done"));
    QVERIFY(fixture.select(0, QStringLiteral("deve1oped")));
    QCOMPARE(part->getStatsLabel()->text(), QStringLiteral("10 words · 3 below threshold 80 · unknown confidence 1 · not in dictionary 2 · to review 5"));
    QCOMPARE(part->getTextField()->text(), QStringLiteral("deve1oped"));
    QCOMPARE(part->getTextField()->selectedText(), QStringLiteral("deve1oped"));
    QCOMPARE(part->getLineField()->text(), QStringLiteral("This chapter summarizes deve1oped during"));
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("61/100 · not in dictionary · To review"));
    QCOMPARE(part->getDetailText(QStringLiteral("Original")), QStringLiteral("deve1oped"));
    QCOMPARE(part->getDetailText(QStringLiteral("Confidence")), QStringLiteral("61/100 · a score of the engine, not a probability"));
    QCOMPARE(part->getDetailText(QStringLiteral("State")), QStringLiteral("To review"));
    QCOMPARE(part->getDetailText(QStringLiteral("Language")), QStringLiteral("English (eng) · test"));
    QCOMPARE(part->getDetailText(QStringLiteral("Geometry")), QStringLiteral("Block 1, line 1 · from the engine"));
    QVERIFY(!part->getDetails()->isVisible());
    part->getDetailsButton()->click();
    QVERIFY(part->getDetails()->isVisible());

    // Frame 110: no score
    QVERIFY(fixture.select(0, QStringLiteral("%")));
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("Unknown confidence · To review"));
    QCOMPARE(part->getDetailText(QStringLiteral("Confidence")), QStringLiteral("Not available"));
    QCOMPARE(part->getDetailText(QStringLiteral("Geometry")), QStringLiteral("Block 1, line 2 · from the engine"));

    // Frame 68: a word in the dictionary, not to review
    QVERIFY(fixture.select(0, QStringLiteral("This")));
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("97/100 · in dictionary · Not reviewed"));

    // Frame 64: corrected (the panel's Confirm and Next with a typed text)
    QVERIFY(fixture.select(0, QStringLiteral("deve1oped")));
    part->getTextField()->setText(QStringLiteral("developed"));
    part->getTextField()->setModified(true);
    QVERIFY(part->executeCommand(ReviewCommand::ConfirmAndNext).isDone());
    QVERIFY(fixture.select(0, QStringLiteral("developed")));
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("61/100 · corrected by hand · Corrected"));
    QCOMPARE(part->getDetailText(QStringLiteral("State")), QStringLiteral("Corrected – not confirmed yet"));
    OcrReviewFixture::settle();
    QCOMPARE(part->getTitleLabel()->text(), QStringLiteral("4 to review · 1 done"));

    // Frame 82: the corrected word confirmed later
    QVERIFY(part->executeCommand(ReviewCommand::ConfirmAndNext).isDone());
    QVERIFY(fixture.select(0, QStringLiteral("developed")));
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("61/100 · corrected by hand · Confirmed"));
}

void AppToolOcrReviewTest::enterSavesTheCorrectionAndMoves()
{
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    pdf::PDFAppOcrReviewField* field = fixture.part->getTextField();
    const int developed = fixture.wordId(0, QStringLiteral("deve1oped"));
    QVERIFY(fixture.select(0, QStringLiteral("deve1oped")));
    fixture.part->focusTextField();

    // Frame 60 / 66: the whole word selected, the typed text replaces it, Enter saves it as Corrected and moves on
    QCOMPARE(field->selectedText(), QStringLiteral("deve1oped"));
    QTest::keyClicks(field, QStringLiteral("developed"));
    QCOMPARE(fixture.word(0, developed)->text, QStringLiteral("deve1oped"));
    QTest::keyClick(field, Qt::Key_Return);
    QCOMPARE(fixture.word(0, developed)->text, QStringLiteral("developed"));
    QCOMPARE(fixture.word(0, developed)->reviewState, pdf::PDFOCRReviewState::Modified);
    QCOMPARE(fixture.cursor()->getCurrentWord().wordId, fixture.wordId(0, QStringLiteral("%")));

    // After the move the field has the next word, whole, with the focus; no notice (the text was saved)
    QCOMPARE(field->text(), QStringLiteral("%"));
    QCOMPARE(field->selectedText(), QStringLiteral("%"));
    QVERIFY(field->hasFocus());
    QVERIFY(!fixture.part->getNoticeLabel()->isVisible());

    // One undo step
    fixture.session()->undo();
    QCOMPARE(fixture.word(0, developed)->text, QStringLiteral("deve1oped"));
    QVERIFY(!fixture.session()->canUndo());
}

void AppToolOcrReviewTest::keysOfTheReview()
{
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    pdf::PDFAppOcrReviewPart* part = fixture.part;
    pdf::PDFAppOcrReviewField* field = part->getTextField();
    QVERIFY(fixture.select(0, QStringLiteral("%")));
    part->focusTextField();

    // Ctrl+Right Skip, Shift+Enter Previous (frame 60; the order of the words to review)
    QTest::keyClick(field, Qt::Key_Right, Qt::ControlModifier);
    QCOMPARE(fixture.cursor()->getCurrentWord().wordId, fixture.wordId(0, QStringLiteral("Nordic")));
    QTest::keyClick(field, Qt::Key_Return, Qt::ShiftModifier);
    QCOMPARE(fixture.cursor()->getCurrentWord().wordId, fixture.wordId(0, QStringLiteral("%")));
    QTest::keyClick(part->getTree(), Qt::Key_Right, Qt::ControlModifier);
    QCOMPARE(fixture.cursor()->getCurrentWord().wordId, fixture.wordId(0, QStringLiteral("Nordic")));

    // Ctrl+Delete Not Text: the word stays current
    const int nordic = fixture.wordId(0, QStringLiteral("Nordic"));
    QTest::keyClick(field, Qt::Key_Delete, Qt::ControlModifier);
    QCOMPARE(fixture.word(0, nordic)->reviewState, pdf::PDFOCRReviewState::Discarded);
    QCOMPARE(fixture.cursor()->getCurrentWord().wordId, nordic);
    QCOMPARE(field->text(), QStringLiteral("Nordic"));

    // Esc in the field: the typed text back, the tree has the focus; F2 in the tree: the field with the word selected
    QTest::keyClicks(field, QStringLiteral("xyz"));
    QTest::keyClick(field, Qt::Key_Escape);
    QCOMPARE(field->text(), QStringLiteral("Nordic"));
    QVERIFY(part->getTree()->hasFocus());
    QTest::keyClick(part->getTree(), Qt::Key_F2);
    QVERIFY(field->hasFocus());
    QCOMPARE(field->selectedText(), QStringLiteral("Nordic"));

    // Enter in the tree: Confirm and Next
    part->getTree()->setFocus();
    QVERIFY(fixture.select(0, QStringLiteral("fifty")));
    QTest::keyClick(part->getTree(), Qt::Key_Return);
    QCOMPARE(fixture.word(0, fixture.wordId(0, QStringLiteral("fifty")))->reviewState, pdf::PDFOCRReviewState::Confirmed);

    // Alt+M: More of the current word
    QVERIFY(!fixture.workspace->getMenu());
    QTest::keyClick(field, Qt::Key_M, Qt::AltModifier);
    QVERIFY(fixture.workspace->getMenu());
    fixture.workspace->closeMenu();
}

void AppToolOcrReviewTest::focusLossWritesNothing()
{
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    pdf::PDFAppOcrReviewField* field = fixture.part->getTextField();
    pdf::PDFAppOcrReviewField* lineField = fixture.part->getLineField();
    const int developed = fixture.wordId(0, QStringLiteral("deve1oped"));
    QVERIFY(fixture.select(0, QStringLiteral("deve1oped")));
    fixture.part->focusTextField();

    QTest::keyClicks(field, QStringLiteral("abc"));
    lineField->setFocus();
    lineField->selectAll();
    QTest::keyClicks(lineField, QStringLiteral("new line"));
    fixture.part->getTree()->setFocus();
    OcrReviewFixture::settle();

    // Nothing written, the typed texts stay in their fields
    QCOMPARE(fixture.word(0, developed)->text, QStringLiteral("deve1oped"));
    QVERIFY(!fixture.session()->canUndo());
    QCOMPARE(field->text(), QStringLiteral("abc"));
    QCOMPARE(lineField->text(), QStringLiteral("new line"));
}

void AppToolOcrReviewTest::typedTextIsNotLostSilently()
{
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    pdf::PDFAppOcrReviewField* field = fixture.part->getTextField();
    QVERIFY(fixture.select(0, QStringLiteral("deve1oped")));
    fixture.part->focusTextField();
    QTest::keyClicks(field, QStringLiteral("developed"));

    // Another word from outside (the canvas, Find): the field shows it, the notice names the text not saved
    QVERIFY(fixture.select(0, QStringLiteral("Nordic")));
    QCOMPARE(field->text(), QStringLiteral("Nordic"));
    QVERIFY(fixture.part->getNoticeLabel()->isVisible());
    QCOMPARE(fixture.part->getNoticeLabel()->text(), QStringLiteral("The text “developed” typed for “deve1oped” was not saved."));

    // Skip with a typed text: the same rule
    QTest::keyClicks(field, QStringLiteral("Nordlc"));
    QTest::keyClick(field, Qt::Key_Right, Qt::ControlModifier);
    QCOMPARE(fixture.part->getNoticeLabel()->text(), QStringLiteral("The text “Nordlc” typed for “Nordic” was not saved."));

    // A change of the line typed and left: the notice of the line
    fixture.part->getLineField()->setText(QStringLiteral("other words"));
    fixture.part->getLineField()->setModified(true);
    QVERIFY(fixture.select(0, QStringLiteral("summarizes")));
    QCOMPARE(fixture.part->getNoticeLabel()->text(), QStringLiteral("The line “other words” typed in the field Line was not saved."));
    QCOMPARE(fixture.part->getLineField()->text(), QStringLiteral("This chapter summarizes deve1oped during"));

    // A move without a typed text: no notice
    QVERIFY(fixture.select(0, QStringLiteral("fifty")));
    QVERIFY(!fixture.part->getNoticeLabel()->isVisible());

    // R11b-11: both fields typed - both texts are told (the text first, then the line)
    QVERIFY(fixture.select(0, QStringLiteral("Nordic")));
    fixture.part->getTextField()->setText(QStringLiteral("Nordlc"));
    fixture.part->getTextField()->setModified(true);
    fixture.part->getLineField()->setText(QStringLiteral("% Nordlc fifty"));
    fixture.part->getLineField()->setModified(true);
    QVERIFY(fixture.select(0, QStringLiteral("summarizes")));
    QCOMPARE(fixture.part->getNoticeLabel()->text(),
             QStringLiteral("The text “Nordlc” typed for “Nordic” was not saved. The line “% Nordlc fifty” typed in the field Line was not saved."));
}

void AppToolOcrReviewTest::disabledButtonsSayWhy()
{
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    pdf::PDFAppOcrReviewPart* part = fixture.part;

    // No word: the commands of a word are disabled with the reason
    fixture.cursor()->clearCurrentWord();
    const QString noWord = pdf::PDFOCRReviewCursor::getNoWordSelectedText();
    QVERIFY(!part->getConfirmButton()->isEnabled());
    QCOMPARE(part->getConfirmButton()->toolTip(), QStringLiteral("Confirm and Next (Enter) – not available: %1").arg(noWord));
    QCOMPARE(part->getNotTextButton()->toolTip(), QStringLiteral("Not Text (Ctrl+Delete) – not available: %1").arg(noWord));
    QCOMPARE(part->getConfirmButton()->accessibleDescription(), noWord);
    QVERIFY(!part->getMoreButton()->isEnabled());

    // A word: the tooltips of frame 60
    QVERIFY(fixture.select(0, QStringLiteral("deve1oped")));
    QVERIFY(part->getConfirmButton()->isEnabled());
    QCOMPARE(part->getConfirmButton()->toolTip(), QStringLiteral("Confirm and Next (Enter)"));
    QCOMPARE(part->getPreviousButton()->toolTip(), QStringLiteral("Previous (Shift+Enter)"));
    QCOMPARE(part->getSkipButton()->toolTip(), QStringLiteral("Skip (Ctrl+Right)"));
    QCOMPARE(part->getNotTextButton()->toolTip(), QStringLiteral("Not Text (Ctrl+Delete)"));
    QCOMPARE(part->getMoreButton()->toolTip(), QStringLiteral("More (Alt+M)"));

    // The page in work (a rerun): the edits are refused with the reason of the guard, a refused command shows it
    QVERIFY(fixture.state()->setPagesInWork(fixture.state()->getRevision(), { 0 }));
    OcrReviewFixture::settle();
    QVERIFY(fixture.select(0, QStringLiteral("deve1oped")));
    part->getTextField()->setText(QString());
    const QString inWork = pdf::PDFOCRReviewEdits::getRefusalText(pdf::PDFOCRPageEditRefusal::InWork, 0);
    QVERIFY(!part->getConfirmButton()->isEnabled());
    QCOMPARE(part->getConfirmButton()->accessibleDescription(), inWork);
    QCOMPARE(part->executeCommand(ReviewCommand::NotText).reason, inWork);
    QVERIFY(part->getNoticeLabel()->isVisible());
    QCOMPARE(part->getNoticeLabel()->text(), inWork);

    // The field Line asks the same guard
    const QStringList lines = fixture.lineTexts(0);
    part->getLineField()->setText(QStringLiteral("other words"));
    part->getLineField()->setModified(true);
    QCOMPARE(part->commitLine().reason, inWork);
    QCOMPARE(fixture.lineTexts(0), lines);
}

void AppToolOcrReviewTest::lineFieldSavesTheLine()
{
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    pdf::PDFAppOcrReviewField* lineField = fixture.part->getLineField();
    QVERIFY(fixture.select(0, QStringLiteral("Nordic")));
    QCOMPARE(lineField->text(), QStringLiteral("% Nordic fifty"));

    // Enter in the field Line: the line gets the typed words (one undo step)
    lineField->setFocus();
    lineField->selectAll();
    QTest::keyClicks(lineField, QStringLiteral("% Nordic fifty-one"));
    QTest::keyClick(lineField, Qt::Key_Return);
    QCOMPARE(fixture.lineTexts(0), QStringList({ QStringLiteral("1: This chapter summarizes deve1oped during"), QStringLiteral("1: % Nordic fifty-one"), QStringLiteral("2: Market Analysis") }));
    fixture.session()->undo();
    QCOMPARE(fixture.lineTexts(0), QStringList({ QStringLiteral("1: This chapter summarizes deve1oped during"), QStringLiteral("1: % Nordic fifty"), QStringLiteral("2: Market Analysis") }));
    QVERIFY(!fixture.session()->canUndo());
}

void AppToolOcrReviewTest::emptiedLineAsksToDeleteIt()
{
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    pdf::PDFAppOcrReviewField* lineField = fixture.part->getLineField();
    QVERIFY(fixture.select(0, QStringLiteral("Nordic")));

    // Frame 76: the emptied field asks
    lineField->clear();
    lineField->setModified(true);
    QTest::keyClick(lineField, Qt::Key_Return);
    QPointer<QDialog> question = fixture.part->getDeleteLineQuestion();
    QVERIFY(question);
    QCOMPARE(pdf::PDFAppOcrReviewDialogs::getDeleteLineTitle(2, 1), QStringLiteral("Delete the whole line 2 of block 1?"));
    QVERIFY(OcrReviewFixture::hasLabel(question, QStringLiteral("Delete the whole line 2 of block 1?")));
    QCOMPARE(pdf::PDFAppOcrReviewDialogs::getDeleteLineText(QStringLiteral("This chapter summarizes how the market developed during"), 2),
             QStringLiteral("The field Line is empty. Delete Line removes the line “This chapter summarizes how the market…” with all its words from page 3; Cancel restores the text of the line."));
    QVERIFY(lineField->text().isEmpty());

    // Cancel: the line stays, the field has its text again
    qobject_cast<pdf::PDFAppDocumentChoiceDialog*>(question.data())->getChoiceButton(pdf::PDFAppDocumentChoice::Cancel)->click();
    OcrReviewFixture::settle();
    QVERIFY(!question);
    QCOMPARE(lineField->text(), QStringLiteral("% Nordic fifty"));
    QCOMPARE(fixture.lineTexts(0).size(), 3);

    // Delete Line: the line with its words is gone, one undo step
    lineField->clear();
    lineField->setModified(true);
    QVERIFY(fixture.part->commitLine().isDone());
    question = fixture.part->getDeleteLineQuestion();
    QVERIFY(question);
    qobject_cast<pdf::PDFAppDocumentChoiceDialog*>(question.data())->getChoiceButton(pdf::PDFAppDocumentChoice::Discard)->click();
    OcrReviewFixture::settle();
    QCOMPARE(fixture.lineTexts(0), QStringList({ QStringLiteral("1: This chapter summarizes deve1oped during"), QStringLiteral("2: Market Analysis") }));
    fixture.session()->undo();
    QCOMPARE(fixture.lineTexts(0).size(), 3);
    QVERIFY(!fixture.session()->canUndo());
}

// ------------------------------------------------------------------ More

void AppToolOcrReviewTest::moreOfAWordAndOfALine()
{
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    QVERIFY(fixture.select(0, QStringLiteral("deve1oped")));

    // Frame 69 (the items of TREE; the canvas and the rerun add theirs): the groups, a disabled item with "-"
    const QStringList wordItems = fixture.moreTexts(fixture.target(0, QStringLiteral("deve1oped")));
    QCOMPARE(wordItems, QStringList({ QStringLiteral("[WORD]"), QStringLiteral("Merge with next"), QStringLiteral("-Split at cursor"),
                                      QStringLiteral("-Restore original"), QStringLiteral("Delete word"),
                                      QStringLiteral("[LINE]"), QStringLiteral("Merge with next line"), QStringLiteral("Split line after word"),
                                      QStringLiteral("Move line to block…"), QStringLiteral("-Move up"), QStringLiteral("Move down"),
                                      QStringLiteral("[COPY]"), QStringLiteral("Copy text of the item"), QStringLiteral("Copy text of the page"),
                                      QStringLiteral("[DICTIONARY AND PAGE]"), QStringLiteral("Add to user words"), QStringLiteral("Confirm all on page…") }));

    // The reasons of the disabled items, the danger of Delete word
    QAction* restore = fixture.moreAction(fixture.target(0, QStringLiteral("deve1oped")), QStringLiteral("Restore original"));
    QCOMPARE(restore->toolTip(), QStringLiteral("Restore original – not available: %1").arg(pdf::PDFOCRReviewCursor::getNotCorrectedText()));
    QVERIFY(fixture.workspace->getMenu()->toolTipsVisible());
    fixture.workspace->closeMenu();
    QAction* moveUp = fixture.moreAction(fixture.target(0, QStringLiteral("deve1oped")), QStringLiteral("Move up"));
    QCOMPARE(moveUp->toolTip(), QStringLiteral("Move up – not available: %1").arg(pdf::PDFAppOcrReviewCommands::getFirstLineText()));
    fixture.workspace->closeMenu();
    QAction* split = fixture.moreAction(fixture.target(0, QStringLiteral("deve1oped")), QStringLiteral("Split at cursor"));
    QCOMPARE(split->toolTip(), QStringLiteral("Split at cursor – not available: %1").arg(pdf::PDFAppOcrReviewCommands::getNoSplitPlaceText()));
    fixture.workspace->closeMenu();
    QAction* remove = fixture.moreAction(fixture.target(0, QStringLiteral("deve1oped")), QStringLiteral("Delete word"));
    QVERIFY(remove->property(pdf::PDFWidgetStyleProperties::DESTRUCTIVE).toBool());
    fixture.workspace->closeMenu();

    // Frame 74: a line of the tree - LINE, COPY, PAGE; Split line after word needs a word; the last line of its block
    pdf::PDFAppOcrMenuTarget line = fixture.target(0, QStringLiteral("Market"));
    line.wordId = 0;
    QCOMPARE(fixture.moreTexts(line), QStringList({ QStringLiteral("[LINE]"), QStringLiteral("-Merge with next line"), QStringLiteral("-Split line after word"),
                                                    QStringLiteral("Move line to block…"), QStringLiteral("Move up"), QStringLiteral("-Move down"),
                                                    QStringLiteral("[COPY]"), QStringLiteral("Copy text of the item"), QStringLiteral("Copy text of the page"),
                                                    QStringLiteral("[PAGE]"), QStringLiteral("Confirm all on page…") }));

    // The context menu of a word row makes the word current (its items work on it)
    fixture.cursor()->setFilter(Filter::ToReview);
    const QModelIndex fiftyRow = fixture.model()->getWordRow({ 0, fixture.wordId(0, QStringLiteral("fifty")) });
    QVERIFY(fiftyRow.isValid());
    const QPoint point = fixture.part->getTree()->visualRect(fiftyRow).center();
    Q_EMIT fixture.part->getTree()->customContextMenuRequested(point);
    QCOMPARE(fixture.cursor()->getCurrentWord().wordId, fixture.wordId(0, QStringLiteral("fifty")));
    QVERIFY(fixture.workspace->getMenu());
    fixture.workspace->closeMenu();
}

void AppToolOcrReviewTest::moreItemsAreOneUndoStep()
{
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    pdf::PDFAppOcrReviewCommands* commands = fixture.commands();
    const QStringList original = fixture.lineTexts(0);

    // An item queues its work (Qt reads the menu after triggered); the work is one undo step
    QAction* merge = fixture.moreAction(fixture.target(0, QStringLiteral("This")), QStringLiteral("Merge with next"));
    QVERIFY(merge && merge->isEnabled());
    merge->trigger();
    QCOMPARE(fixture.lineTexts(0), original);
    OcrReviewFixture::settle();
    QCOMPARE(fixture.lineTexts(0).first(), QStringLiteral("1: Thischapter summarizes deve1oped during"));
    fixture.session()->undo();
    QCOMPARE(fixture.lineTexts(0), original);

    const QList<std::pair<Command, QStringList>> cases = {
        { Command::DeleteWord, { QStringLiteral("1: This chapter summarizes during"), QStringLiteral("1: % Nordic fifty"), QStringLiteral("2: Market Analysis") } },
        { Command::MergeWithNextLine, { QStringLiteral("1: This chapter summarizes deve1oped during % Nordic fifty"), QStringLiteral("2: Market Analysis") } },
        { Command::SplitLineAfterWord, { QStringLiteral("1: This chapter summarizes deve1oped"), QStringLiteral("1: during"), QStringLiteral("1: % Nordic fifty"), QStringLiteral("2: Market Analysis") } },
        { Command::MoveDown, { QStringLiteral("1: % Nordic fifty"), QStringLiteral("1: This chapter summarizes deve1oped during"), QStringLiteral("2: Market Analysis") } }
    };
    for (const auto& [command, expected] : cases)
    {
        QVERIFY(fixture.select(0, QStringLiteral("deve1oped")));
        QVERIFY2(commands->run(command, fixture.target(0, QStringLiteral("deve1oped")), fixture.part).isDone(), qPrintable(pdf::PDFAppOcrReviewCommands::getText(command)));
        QCOMPARE(fixture.lineTexts(0), expected);
        fixture.session()->undo();
        QCOMPARE(fixture.lineTexts(0), original);
        QVERIFY(!fixture.session()->canUndo());
    }

    // Move up of the only line of a block moves its block
    QVERIFY(commands->run(Command::MoveUp, fixture.target(0, QStringLiteral("Market")), fixture.part).isDone());
    QCOMPARE(fixture.lineTexts(0), QStringList({ QStringLiteral("1: Market Analysis"), QStringLiteral("2: This chapter summarizes deve1oped during"), QStringLiteral("2: % Nordic fifty") }));
    fixture.session()->undo();

    // Split at cursor: the place of the text cursor in the field Text
    QVERIFY(fixture.select(0, QStringLiteral("deve1oped")));
    fixture.part->getTextField()->setCursorPosition(4);
    QVERIFY(commands->getGuard(Command::SplitAtCursor, fixture.target(0, QStringLiteral("deve1oped"))).isDone());
    QVERIFY(commands->run(Command::SplitAtCursor, fixture.target(0, QStringLiteral("deve1oped")), fixture.part).isDone());
    QCOMPARE(fixture.lineTexts(0).first(), QStringLiteral("1: This chapter summarizes deve 1oped during"));
    fixture.session()->undo();

    // Restore original of the current corrected word (through the cursor)
    QVERIFY(fixture.select(0, QStringLiteral("fifty")));
    QVERIFY(fixture.session()->setWordText(0, fixture.wordId(0, QStringLiteral("fifty")), QStringLiteral("fifly")));
    QVERIFY(commands->run(Command::RestoreOriginal, fixture.target(0, QStringLiteral("fifly")), fixture.part).isDone());
    QVERIFY(fixture.wordId(0, QStringLiteral("fifty")) > 0);

    // A refused run is told
    QSignalSpy refused(commands, &pdf::PDFAppOcrReviewCommands::refused);
    QCOMPARE(commands->run(Command::MergeWithNext, fixture.target(0, QStringLiteral("during")), fixture.part).reason, pdf::PDFAppOcrReviewCommands::getLastWordText());
    QCOMPARE(refused.count(), 1);
    QCOMPARE(fixture.part->getNoticeLabel()->text(), pdf::PDFAppOcrReviewCommands::getLastWordText());
}

void AppToolOcrReviewTest::moveLineToBlock()
{
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    pdf::PDFAppOcrReviewCommands* commands = fixture.commands();
    const QStringList original = fixture.lineTexts(0);

    // Frame 75: the dialog with the other blocks of the page
    QVERIFY(commands->run(Command::MoveLineToBlock, fixture.target(0, QStringLiteral("Nordic")), fixture.part).isDone());
    QPointer<pdf::PDFAppOcrMoveLineDialog> dialog = qobject_cast<pdf::PDFAppOcrMoveLineDialog*>(commands->getDialog());
    QVERIFY(dialog);
    QVERIFY(OcrReviewFixture::hasLabel(dialog, QStringLiteral("Move line 2 of block 1 to another block")));
    QVERIFY(OcrReviewFixture::hasLabel(dialog, QStringLiteral("The line keeps its words and corrections; the reading order of the target block changes.")));
    QAbstractItemModel* blocks = dialog->getList()->model();
    QCOMPARE(blocks->rowCount(), 1);
    QCOMPARE(blocks->index(0, 0).data().toString(), QStringLiteral("Block 2"));
    QCOMPARE(blocks->index(0, 0).data(pdf::PDFComponentRoles::SubtitleRole).toString(), QStringLiteral("Market Analysis"));
    QCOMPARE(blocks->index(0, 0).data(Qt::CheckStateRole).toInt(), int(Qt::Checked));

    // Cancel: nothing
    dialog->getCancelButton()->click();
    OcrReviewFixture::settle();
    QVERIFY(!dialog);
    QCOMPARE(fixture.lineTexts(0), original);

    // Move Line: the line at the end of block 2, one undo step
    QVERIFY(commands->run(Command::MoveLineToBlock, fixture.target(0, QStringLiteral("Nordic")), fixture.part).isDone());
    dialog = qobject_cast<pdf::PDFAppOcrMoveLineDialog*>(commands->getDialog());
    QVERIFY(dialog);
    dialog->getMoveButton()->click();
    OcrReviewFixture::settle();
    QVERIFY(!dialog);
    QCOMPARE(fixture.lineTexts(0), QStringList({ QStringLiteral("1: This chapter summarizes deve1oped during"), QStringLiteral("2: Market Analysis"), QStringLiteral("2: % Nordic fifty") }));
    fixture.session()->undo();
    QCOMPARE(fixture.lineTexts(0), original);
}

void AppToolOcrReviewTest::confirmAllOnPage()
{
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    pdf::PDFAppOcrReviewCommands* commands = fixture.commands();

    // Frame 81: the texts by the counts of the page
    QCOMPARE(pdf::PDFAppOcrReviewDialogs::getConfirmAllTitle(196, 2), QStringLiteral("Confirm 196 words of page 3 as reviewed?"));
    QCOMPARE(pdf::PDFAppOcrReviewDialogs::getConfirmAllText(11),
             QStringLiteral("Including 11 words to review. The confidence scores are not changed. Confirming does not find text the recognition missed – look the page over for missing lines."));
    pdf::PDFAppOcrMenuTarget page;
    page.pageIndex = 0;

    // Cancel: nothing
    QVERIFY(commands->run(Command::ConfirmAllOnPage, page, fixture.part).isDone());
    QPointer<pdf::PDFAppDocumentChoiceDialog> dialog = qobject_cast<pdf::PDFAppDocumentChoiceDialog*>(commands->getDialog());
    QVERIFY(dialog);
    dialog->getChoiceButton(pdf::PDFAppDocumentChoice::Cancel)->click();
    OcrReviewFixture::settle();
    QVERIFY(!dialog);
    QCOMPARE(fixture.cursor()->getPageCounts(0).toReview, qint64(5));
    QVERIFY(!fixture.session()->canUndo());

    QVERIFY(commands->run(Command::ConfirmAllOnPage, page, fixture.part).isDone());
    dialog = qobject_cast<pdf::PDFAppDocumentChoiceDialog*>(commands->getDialog());
    QVERIFY(dialog);
    QVERIFY(OcrReviewFixture::hasLabel(dialog, QStringLiteral("Confirm 10 words of page 1 as reviewed?")));

    // Confirm All: every word confirmed, one undo step
    dialog->getChoiceButton(pdf::PDFAppDocumentChoice::Save)->click();
    OcrReviewFixture::settle();
    QVERIFY(!dialog);
    QCOMPARE(fixture.cursor()->getPageCounts(0).confirmed, qint64(10));
    QCOMPARE(fixture.cursor()->getPageCounts(0).toReview, qint64(0));
    fixture.session()->undo();
    QCOMPARE(fixture.cursor()->getPageCounts(0).toReview, qint64(5));
    QVERIFY(!fixture.session()->canUndo());

    // A page without a word left to confirm: the item says why
    int count = 0;
    QVERIFY(fixture.session()->confirmAllWords(0, &count));
    QCOMPARE(commands->getGuard(Command::ConfirmAllOnPage, page).reason, pdf::PDFAppOcrReviewCommands::getAllReviewedText());
}

void AppToolOcrReviewTest::copyNeedsThePermission()
{
    {
        // Decision D: without CopyContent no text leaves the panel - the items say why, the fields copy nothing
        OcrReviewFixture fixture(3, false);
        QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
        fixture.createPart();
        QVERIFY(fixture.select(0, QStringLiteral("deve1oped")));
        const QString reason = pdf::PDFOCRReviewEdits::getCopyNotPermittedText();
        const QStringList items = fixture.moreTexts(fixture.target(0, QStringLiteral("deve1oped")));
        QVERIFY(items.contains(QStringLiteral("-Copy text of the item")));
        QVERIFY(items.contains(QStringLiteral("-Copy text of the page")));
        QVERIFY(items.contains(QStringLiteral("-Add to user words")));
        QAction* copy = fixture.moreAction(fixture.target(0, QStringLiteral("deve1oped")), QStringLiteral("Copy text of the item"));
        QCOMPARE(copy->toolTip(), QStringLiteral("Copy text of the item – not available: %1").arg(reason));
        fixture.workspace->closeMenu();

        pdf::PDFAppOcrReviewField* field = fixture.part->getTextField();
        QCOMPARE(field->getCopyRefusal(), reason);
        QCOMPARE(fixture.part->getLineField()->getCopyRefusal(), reason);
        QVERIFY(!field->dragEnabled());
        QGuiApplication::clipboard()->setText(QStringLiteral("sentinel"));
        fixture.part->focusTextField();
        QTest::keyClick(field, Qt::Key_C, Qt::ControlModifier);
        QTest::keyClick(field, Qt::Key_X, Qt::ControlModifier);
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("sentinel"));
        QCOMPARE(field->text(), QStringLiteral("deve1oped"));
        QCOMPARE(fixture.commands()->run(Command::CopyItem, fixture.target(0, QStringLiteral("deve1oped")), fixture.part).reason, reason);
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("sentinel"));
    }

    {
        // With the permission: the item and the field copy
        OcrReviewFixture fixture(3, true);
        QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
        fixture.createPart();
        QVERIFY(fixture.select(0, QStringLiteral("deve1oped")));
        QVERIFY(fixture.part->getTextField()->isCopyAllowed());
        QVERIFY(fixture.commands()->run(Command::CopyItem, fixture.target(0, QStringLiteral("deve1oped")), fixture.part).isDone());
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("deve1oped"));
        QVERIFY(fixture.commands()->run(Command::CopyPage, fixture.target(0, QStringLiteral("deve1oped")), fixture.part).isDone());
        // The text of the page: the lines of a block by a line break, the blocks by an empty line (PDFOCRPageResult::getText)
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("This chapter summarizes deve1oped during\n% Nordic fifty\n\nMarket Analysis"));
        QGuiApplication::clipboard()->setText(QStringLiteral("sentinel"));
        fixture.part->focusTextField();
        QTest::keyClick(fixture.part->getTextField(), Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("deve1oped"));

        // Add to user words: the word is accepted and confirmed (one undo step)
        QVERIFY(fixture.commands()->run(Command::AddToUserWords, fixture.target(0, QStringLiteral("Nordic")), fixture.part).isDone());
        QCOMPARE(fixture.session()->getConfiguration().userWords, QStringList({ QStringLiteral("Nordic") }));
        QCOMPARE(fixture.word(0, fixture.wordId(0, QStringLiteral("Nordic")))->reviewState, pdf::PDFOCRReviewState::Confirmed);
    }
}

// ------------------------------------------------------------------ the rest

void AppToolOcrReviewTest::reviewComplete()
{
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, { { { { QStringLiteral("ok"), 99.0, 1 }, { QStringLiteral("bad"), 10.0, 1 } } } }));
    fixture.createPart();
    QWidget* slot = fixture.page->findChild<QWidget*>(QLatin1String(pdf::PDFAppOcrContributions::REVIEW_SLOT_NAME));
    QVERIFY(slot);
    QVERIFY(!fixture.part->getCompleteCard());
    QVERIFY(!fixture.part->getEmptyLabel()->isVisible());

    // Frame 82: the last word reviewed - the callout in the slot, the empty tree with its text
    QVERIFY(fixture.select(0, QStringLiteral("bad")));
    QVERIFY(fixture.part->executeCommand(ReviewCommand::ConfirmAndNext).isDone());
    OcrReviewFixture::settle();
    QPointer<pdf::PDFAppToolCallout> card = fixture.part->getCompleteCard();
    QVERIFY(card);
    QCOMPARE(card->parentWidget(), slot);
    QVERIFY(slot->isVisible());
    QCOMPARE(card->getTitleLabel()->text(), QStringLiteral("No other word requires a review"));
    QCOMPARE(card->getTextLabel()->text(), QStringLiteral("A complete review also includes the areas where no text was detected – look the pages over for missing lines."));
    QCOMPARE(fixture.part->getEmptyLabel()->text(), QStringLiteral("No word to review is left in the document."));
    QVERIFY(fixture.part->getEmptyLabel()->isVisible());
    QCOMPARE(fixture.part->getTitleLabel()->text(), QStringLiteral("0 to review · 1 done"));

    // Undo: a word to review again, the callout goes
    fixture.session()->undo();
    OcrReviewFixture::settle();
    QVERIFY(!card);
    QVERIFY(!fixture.part->getEmptyLabel()->isVisible());
}

void AppToolOcrReviewTest::currentWordOutsideTheFilter()
{
    // Owner 2026-12-18 (WIRE item B): a word shown by Find or the canvas outside of the filter "Show" does not switch the
    // filter - the tree shows the group of its page with its row; the row (and a group only it needs) leaves when the
    // current word moves elsewhere. The tree follows from the event loop.
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, { { { { QStringLiteral("ok"), 99.0, 1 }, { QStringLiteral("bad"), 10.0, 1 } } } }));
    QVERIFY(fixture.setResult(1, { { { { QStringLiteral("fine"), 99.0, 1 } } } }));
    fixture.createPart();
    pdf::PDFAppOcrReviewModel* model = fixture.model();
    QCOMPARE(fixture.cursor()->getFilter(), pdf::PDFOCRReviewFilter::ToReview);
    QCOMPARE(model->getPages(), std::vector<pdf::PDFInteger>({ 0 }));

    // "fine" of page 2 (needs no review): its page becomes a group with its row only, selected in the tree
    const pdf::PDFOCRReviewWord fine{ 1, fixture.wordId(1, QStringLiteral("fine")) };
    QVERIFY(fixture.cursor()->setCurrentWord(fine.pageIndex, fine.wordId));
    QCOMPARE(fixture.cursor()->getFilter(), pdf::PDFOCRReviewFilter::ToReview);
    OcrReviewFixture::settle();
    QCOMPARE(model->getPages(), std::vector<pdf::PDFInteger>({ 0, 1 }));
    QCOMPARE(model->getExtraRow(), fine);
    const QModelIndex fineRow = model->getWordRow(fine);
    QVERIFY(fineRow.isValid());
    QCOMPARE(model->rowCount(model->getPageRow(1)), 1);
    QCOMPARE(fixture.part->getTree()->currentIndex(), fineRow);

    // "ok" of page 1 (a group of the filter, loaded with the row of "bad"): its row is added at its place, before "bad";
    // the group of page 2 leaves with the row of "fine"
    const pdf::PDFOCRReviewWord ok{ 0, fixture.wordId(0, QStringLiteral("ok")) };
    model->loadPage(0);
    QCOMPARE(model->rowCount(model->getPageRow(0)), 1);
    QVERIFY(fixture.cursor()->setCurrentWord(ok.pageIndex, ok.wordId));
    OcrReviewFixture::settle();
    QCOMPARE(model->getPages(), std::vector<pdf::PDFInteger>({ 0 }));
    QVERIFY(!model->getWordRow(fine).isValid());
    QCOMPARE(model->rowCount(model->getPageRow(0)), 2);
    QCOMPARE(model->getWordRow(ok).row(), 0);
    QCOMPARE(model->getExtraRow(), ok);

    // "bad", a word of the filter: the row of "ok" leaves, the row of "bad" stays
    const pdf::PDFOCRReviewWord bad{ 0, fixture.wordId(0, QStringLiteral("bad")) };
    QVERIFY(fixture.cursor()->setCurrentWord(bad.pageIndex, bad.wordId));
    OcrReviewFixture::settle();
    QVERIFY(!model->getWordRow(ok).isValid());
    QVERIFY(model->getWordRow(bad).isValid());
    QCOMPARE(model->rowCount(model->getPageRow(0)), 1);
    QVERIFY(!model->getExtraRow().isValid());
}

void AppToolOcrReviewTest::accessibleTexts()
{
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    QVERIFY(fixture.select(0, QStringLiteral("deve1oped")));
    pdf::PDFAppOcrReviewPart* part = fixture.part;

    // Every control has a name
    const QList<QWidget*> controls = { part->getShowList(), part->getTree(), part->getTextField(), part->getLineField(), part->getDetailsButton(),
                                       part->getConfirmButton(), part->getPreviousButton(), part->getSkipButton(), part->getNotTextButton(), part->getMoreButton() };
    const QStringList names = { QStringLiteral("Show"), QStringLiteral("Words of the review"), QStringLiteral("Text"), QStringLiteral("Line"), QStringLiteral("Details"),
                                QStringLiteral("Confirm and Next"), QStringLiteral("Previous"), QStringLiteral("Skip"), QStringLiteral("Not Text"), QStringLiteral("More") };
    for (int i = 0; i < controls.size(); ++i)
    {
        QCOMPARE(controls[i]->accessibleName(), names[i]);
    }
    QCOMPARE(part->getTextField()->accessibleDescription(), QStringLiteral("61/100 · not in dictionary · To review"));

    // The rows: the word with its confidence, its state and the dictionary mark; the group
    const QModelIndex row = fixture.model()->getWordRow({ 0, fixture.wordId(0, QStringLiteral("deve1oped")) });
    QCOMPARE(row.data(Qt::AccessibleTextRole).toString(), QStringLiteral("deve1oped · 61 · To review · not in dictionary"));
    QCOMPARE(fixture.model()->getPageRow(0).data(Qt::AccessibleTextRole).toString(), QStringLiteral("Page 1 · 5 to review"));
    fixture.cursor()->setFilter(Filter::AllWords);
    fixture.model()->loadPage(0);
    QCOMPARE(fixture.model()->index(2, 0, fixture.model()->getPageRow(0)).data(Qt::AccessibleTextRole).toString(), QStringLiteral("Line 2 of block 1: % Nordic fifty · 84"));
    QCOMPARE(fixture.model()->index(0, 0, fixture.model()->getPageRow(0)).data(Qt::AccessibleTextRole).toString(), QStringLiteral("Block 1 (Text block)"));
}

void AppToolOcrReviewTest::contributionFillsEveryPanel()
{
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));

    // registerPart: one tool contribution and the items of TREE at their places of frame 69
    QCOMPARE(pdf::PDFAppOcrContributions::getTools().size(), size_t(1));
    std::vector<int> orders;
    for (const auto& item : pdf::PDFAppOcrContributions::getMoreItems(pdf::PDFAppOcrMoreGroup::Word))
    {
        orders.push_back(item->getOrder());
    }
    QCOMPARE(orders, std::vector<int>({ 30, 40, 60, 70 }));
    QCOMPARE(pdf::PDFAppOcrContributions::getMoreItems(pdf::PDFAppOcrMoreGroup::Line).size(), size_t(5));
    QCOMPARE(pdf::PDFAppOcrContributions::getMoreItems(pdf::PDFAppOcrMoreGroup::Copy).size(), size_t(2));
    QCOMPARE(pdf::PDFAppOcrContributions::getMoreItems(pdf::PDFAppOcrMoreGroup::Page).size(), size_t(2));

    // attach fills the page once; the panel built again gets a part in its new page
    pdf::PDFAppOcrToolParts parts;
    parts.workspace = fixture.workspace;
    parts.reviewPage = fixture.page;
    pdf::PDFAppOcrContributions::attachTool(parts);
    pdf::PDFAppOcrContributions::attachTool(parts);
    QCOMPARE(fixture.page->findChildren<pdf::PDFAppOcrReviewPart*>().size(), qsizetype(1));
    QWidget* slot = fixture.page->findChild<QWidget*>(QLatin1String(pdf::PDFAppOcrContributions::REVIEW_SLOT_NAME));
    QCOMPARE(fixture.page->layout()->indexOf(slot), 0);

    QWidget* newPage = new QWidget(fixture.window.get());
    new QVBoxLayout(newPage);
    parts.reviewPage = newPage;
    pdf::PDFAppOcrContributions::attachPanel(parts);
    QCOMPARE(newPage->findChildren<pdf::PDFAppOcrReviewPart*>().size(), qsizetype(1));
}

void AppToolOcrReviewTest::deletionOrder_data()
{
    QTest::addColumn<int>("scenario");
    QTest::newRow("part retired with the delete question open") << 0;
    QTest::newRow("window deleted with the delete question open") << 1;
    QTest::newRow("workspace deleted with the delete question open") << 2;
    QTest::newRow("workspace deleted with Move line open") << 3;
    QTest::newRow("part retired from its own button") << 4;
    QTest::newRow("part deleted with a menu open") << 5;
}

void AppToolOcrReviewTest::deletionOrder()
{
    QFETCH(int, scenario);

    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    QVERIFY(fixture.select(0, QStringLiteral("Nordic")));
    const QStringList original = fixture.lineTexts(0);

    QPointer<QDialog> dialog;
    if (scenario <= 2)
    {
        fixture.part->getLineField()->clear();
        fixture.part->getLineField()->setModified(true);
        QVERIFY(fixture.part->commitLine().isDone());
        dialog = fixture.part->getDeleteLineQuestion();
        QVERIFY(dialog);
    }

    switch (scenario)
    {
        case 0:
            pdf::PDFDeferredDeletion::retire(fixture.part.data());
            break;

        case 1:
        {
            pdf::PDFDeferredDeletion::SynchronousDeletionScope scope;
            fixture.window.reset();
            break;
        }

        case 2:
        {
            pdf::PDFDeferredDeletion::SynchronousDeletionScope scope;
            delete fixture.workspace.data();
            break;
        }

        case 3:
        {
            QVERIFY(fixture.commands()->run(Command::MoveLineToBlock, fixture.target(0, QStringLiteral("Nordic")), fixture.part).isDone());
            dialog = fixture.commands()->getDialog();
            QVERIFY(dialog);
            pdf::PDFDeferredDeletion::SynchronousDeletionScope scope;
            delete fixture.workspace.data();
            break;
        }

        case 4:
        {
            QPointer<pdf::PDFAppOcrReviewPart> part = fixture.part;
            QObject::connect(part->getSkipButton(), &QPushButton::clicked, part.data(), [part]() { pdf::PDFDeferredDeletion::retireLater(part.data()); });
            part->getSkipButton()->click();
            break;
        }

        case 5:
        {
            // The menu of the part's More outlives the part (it belongs to the workspace): its item still works
            QMenu* menu = fixture.part->openMore();
            QVERIFY(menu);
            {
                pdf::PDFDeferredDeletion::SynchronousDeletionScope scope;
                delete fixture.part.data();
            }
            QAction* moveUp = nullptr;
            for (QAction* action : menu->actions())
            {
                moveUp = action->text() == QStringLiteral("Move up") ? action : moveUp;
            }
            QVERIFY(moveUp);
            moveUp->trigger();
            break;
        }

        default:
            break;
    }
    OcrReviewFixture::settle();

    // Without its workspace the part keeps its question: its answer does nothing and closes it
    if (scenario == 2)
    {
        QVERIFY(dialog);
        qobject_cast<pdf::PDFAppDocumentChoiceDialog*>(dialog.data())->getChoiceButton(pdf::PDFAppDocumentChoice::Discard)->click();
        OcrReviewFixture::settle();
        QVERIFY(!fixture.part->getNoticeLabel()->isVisible());
    }

    // The question is closed unanswered (nothing deleted); the part is gone where it was closed
    QVERIFY(!dialog);
    if (fixture.workspace && scenario != 5)
    {
        QCOMPARE(fixture.lineTexts(0), original);
    }
    if (scenario == 4)
    {
        // The click itself ran before the retire (the rest of the emission is not cut)
        QCOMPARE(fixture.cursor()->getCurrentWord().wordId, fixture.wordId(0, QStringLiteral("fifty")));
    }
    if (scenario == 5)
    {
        QCOMPARE(fixture.lineTexts(0), QStringList({ QStringLiteral("1: % Nordic fifty"), QStringLiteral("1: This chapter summarizes deve1oped during"), QStringLiteral("2: Market Analysis") }));
    }
    if (scenario == 0 || scenario == 1 || scenario == 4 || scenario == 5)
    {
        QVERIFY(!fixture.part);
    }
    if (scenario == 2 && fixture.part)
    {
        // The part without its workspace refuses everything
        QVERIFY(!fixture.part->executeCommand(ReviewCommand::ConfirmAndNext).isDone());
        QVERIFY(!fixture.part->openMore());
    }
}

// ------------------------------------------------------------------ the fixes of stage O3 (FX11b)

void AppToolOcrReviewTest::treeCopyNeedsThePermission()
{
    {
        // R11b-1, decision D: without CopyContent Ctrl+C and Ctrl+X on the tree copy nothing - a word row and a line row
        OcrReviewFixture fixture(3, false);
        QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
        fixture.createPart();
        QVERIFY(fixture.select(0, QStringLiteral("deve1oped")));
        OcrReviewFixture::settle();
        pdf::PDFTreeView* tree = fixture.part->getTree();
        QCOMPARE(fixture.model()->getWord(tree->currentIndex()).wordId, fixture.wordId(0, QStringLiteral("deve1oped")));
        tree->setFocus();
        QGuiApplication::clipboard()->setText(QStringLiteral("sentinel"));
        QTest::keyClick(tree, Qt::Key_C, Qt::ControlModifier);
        QTest::keyClick(tree, Qt::Key_X, Qt::ControlModifier);
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("sentinel"));

        fixture.cursor()->setFilter(Filter::AllWords);
        fixture.model()->loadPage(0);
        const QModelIndex lineRow = fixture.model()->getLineRow(0, fixture.lineIdOf(0, QStringLiteral("Nordic")));
        QVERIFY(lineRow.isValid());
        tree->setCurrentIndex(lineRow);
        QTest::keyClick(tree, Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("sentinel"));
    }

    {
        // With the permission the copy of the view stays (its current row)
        OcrReviewFixture fixture(3, true);
        QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
        fixture.createPart();
        QVERIFY(fixture.select(0, QStringLiteral("deve1oped")));
        OcrReviewFixture::settle();
        pdf::PDFTreeView* tree = fixture.part->getTree();
        tree->setFocus();
        QGuiApplication::clipboard()->setText(QStringLiteral("sentinel"));
        QTest::keyClick(tree, Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("deve1oped"));
    }
}

void AppToolOcrReviewTest::filterRowsComeForMatchingWords()
{
    // R11b-4: "Corrected words", page 1 expanded with its one corrected word; two other words corrected (not by the
    // panel): the group says 3 and the page has a row for each of them, in the reading order (the extra row of the
    // current word aside). R11c-8: a QAbstractItemModelTester checks every signal of the filter shape - the loads, both
    // branches of insertMatchingRows and a release - attached after each reset of the model (its own run at modelReset
    // fetches inside of the reset in flight, see blockCaptions)
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    pdf::PDFAppOcrReviewModel* model = fixture.model();
    QVERIFY(fixture.session()->setWordText(0, fixture.wordId(0, QStringLiteral("deve1oped")), QStringLiteral("developed")));
    fixture.cursor()->clearCurrentWord();
    fixture.cursor()->setFilter(Filter::Corrected);
    OcrReviewFixture::settle();
    std::unique_ptr<QAbstractItemModelTester> tester = std::make_unique<QAbstractItemModelTester>(model, QAbstractItemModelTester::FailureReportingMode::QtTest);
    model->loadPage(0);
    QCOMPARE(fixture.rowTexts(model->getPageRow(0)), QStringList({ QStringLiteral("developed") }));

    QVERIFY(fixture.session()->setWordText(0, fixture.wordId(0, QStringLiteral("Market")), QStringLiteral("Markets")));
    QVERIFY(fixture.session()->setWordText(0, fixture.wordId(0, QStringLiteral("This")), QStringLiteral("These")));
    OcrReviewFixture::settle();
    QCOMPARE(model->getPageRow(0).data().toString(), QStringLiteral("Page 1 · 3 corrected"));
    QCOMPARE(fixture.cursor()->getPageCounts(0).corrected, qint64(3));
    QCOMPARE(fixture.rowTexts(model->getPageRow(0)), QStringList({ QStringLiteral("These"), QStringLiteral("developed"), QStringLiteral("Markets") }));

    // The row of a word, which left the filter, stays (the owner's decision); a word, which comes back, has one row
    fixture.session()->undo();
    OcrReviewFixture::settle();
    QCOMPARE(fixture.rowTexts(model->getPageRow(0)).size(), 3);
    fixture.session()->redo();
    OcrReviewFixture::settle();
    QCOMPARE(fixture.rowTexts(model->getPageRow(0)), QStringList({ QStringLiteral("These"), QStringLiteral("developed"), QStringLiteral("Markets") }));

    // More than RESET_RUNS (32) runs of new rows on one page: 80 words w0 .. w79 in one line, the 40 odd words corrected
    // and loaded; the 40 even words corrected in one turn - each new row between two rows of the page: 40 runs, the rows
    // of the page are given again at once: 80 rows v0, v1, ..., v79 in the reading order
    std::vector<OcrReviewWordSpec> line;
    for (int i = 0; i < 80; ++i)
    {
        line.push_back(OcrReviewWordSpec{ QStringLiteral("w%1").arg(i), 95.0, 1 });
    }

    // A new result of a page may reset the model: the tester is made again after it
    tester.reset();
    QVERIFY(fixture.setResult(1, { { line } }));
    for (int i = 1; i < 80; i += 2)
    {
        QVERIFY(fixture.session()->setWordText(1, fixture.wordId(1, QStringLiteral("w%1").arg(i)), QStringLiteral("v%1").arg(i)));
    }
    OcrReviewFixture::settle();
    tester = std::make_unique<QAbstractItemModelTester>(model, QAbstractItemModelTester::FailureReportingMode::QtTest);
    model->loadPage(1);
    QCOMPARE(fixture.rowTexts(model->getPageRow(1)).size(), 40);
    for (int i = 0; i < 80; i += 2)
    {
        QVERIFY(fixture.session()->setWordText(1, fixture.wordId(1, QStringLiteral("w%1").arg(i)), QStringLiteral("v%1").arg(i)));
    }
    OcrReviewFixture::settle();
    QStringList expected;
    for (int i = 0; i < 80; ++i)
    {
        expected << QStringLiteral("v%1").arg(i);
    }
    QCOMPARE(fixture.rowTexts(model->getPageRow(1)), expected);
    QCOMPARE(fixture.cursor()->getPageCounts(1).corrected, qint64(80));

    // A release is checked without the tester: its runAllTests, connected to rowsRemoved before its own bookkeeping of
    // the removal, fetches the released page again inside of the emission (qabstractitemmodeltester.cpp) and then
    // reports its own insert as one in flight - a limit of the tester, the model is consistent at each signal
    tester.reset();
    model->releasePage(1);
    QCOMPARE(model->rowCount(model->getPageRow(1)), 0);
    QVERIFY(model->canFetchMore(model->getPageRow(1)));
    tester = std::make_unique<QAbstractItemModelTester>(model, QAbstractItemModelTester::FailureReportingMode::QtTest);
    model->fetchMore(model->getPageRow(1));
    QCOMPARE(fixture.rowTexts(model->getPageRow(1)), expected);
    tester.reset();
}

void AppToolOcrReviewTest::splitNeedsAVisibleField()
{
    // R11b-13: the field Text of the panel is the split source only while the user sees it: the text cursor at 4 of
    // "deve1oped" gives the place while the window is shown; hidden, Split at cursor says the reason of the field
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    QVERIFY(fixture.select(0, QStringLiteral("deve1oped")));
    fixture.part->getTextField()->setCursorPosition(4);
    const pdf::PDFAppOcrMenuTarget target = fixture.target(0, QStringLiteral("deve1oped"));
    QVERIFY(fixture.commands()->getGuard(Command::SplitAtCursor, target).isDone());
    fixture.window->hide();
    QCOMPARE(fixture.commands()->getGuard(Command::SplitAtCursor, target).reason, pdf::PDFAppOcrReviewCommands::getNoSplitPlaceText());
}

void AppToolOcrReviewTest::blockCaptions()
{
    // B5, frame 61: under "All words" the rows of a page are the caption of each block before its lines; a caption has
    // no children, is not selectable, has no word and no line; its current row and its menu do nothing to a word. The
    // model keeps the rules of QAbstractItemModel through loads, an edit of the lines, a filter and a release.
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    pdf::PDFAppOcrReviewModel* model = fixture.model();

    // The tester is attached while no reset of the model comes: its own runs at modelReset call fetchMore before it
    // ends the reset it has in flight, and this model loads a page in fetchMore at once (a change of the filter resets
    // the model - the tester is made again after it)
    fixture.cursor()->setFilter(Filter::AllWords);
    std::unique_ptr<QAbstractItemModelTester> tester = std::make_unique<QAbstractItemModelTester>(model, QAbstractItemModelTester::FailureReportingMode::QtTest);
    model->loadPage(0);
    const QModelIndex page = model->getPageRow(0);
    const QModelIndex caption = model->index(3, 0, page);
    QCOMPARE(model->getRowKind(caption), pdf::PDFAppOcrReviewModel::RowKind::Block);
    QCOMPARE(caption.data().toString(), QStringLiteral("Block 2 (Text block)"));
    QCOMPARE(caption.data(pdf::PDFAppOcrReviewModel::RowKindRole).toInt(), int(pdf::PDFAppOcrReviewModel::RowKind::Block));
    QVERIFY(!model->hasChildren(caption));
    QCOMPARE(model->rowCount(caption), 0);
    QCOMPARE(model->flags(caption), Qt::ItemFlags(Qt::ItemIsEnabled));
    QVERIFY(!model->getWord(caption).isValid());
    const pdf::PDFAppOcrMenuTarget target = model->getMenuTarget(caption);
    QCOMPARE(target.pageIndex, PDFInteger(0));
    QCOMPARE(target.wordId, 0);
    QCOMPARE(target.lineId, 0);
    QCOMPARE(model->parent(caption), page);
    QCOMPARE(pdf::PDFAppOcrReviewModel::getBlockText(4, pdf::PDFOCRBlockType::Table), QStringLiteral("Block 4 (Table)"));

    // The current row on a caption changes nothing of the cursor
    QVERIFY(fixture.select(0, QStringLiteral("Nordic")));
    OcrReviewFixture::settle();
    fixture.part->getTree()->setCurrentIndex(model->index(0, 0, page));
    OcrReviewFixture::settle();
    QCOMPARE(fixture.cursor()->getCurrentWord().wordId, fixture.wordId(0, QStringLiteral("Nordic")));

    // An edit of the lines (another line count), a filter, a release: the tester checks every signal
    QVERIFY(fixture.session()->removeLine(0, fixture.lineIdOf(0, QStringLiteral("Market"))));
    OcrReviewFixture::settle();
    QCOMPARE(fixture.rowTexts(model->getPageRow(0)), QStringList({ QStringLiteral("Block 1 (Text block)"), QStringLiteral("This chapter summarizes deve1oped during"), QStringLiteral("% Nordic fifty") }));
    fixture.session()->undo();
    OcrReviewFixture::settle();
    QCOMPARE(fixture.rowTexts(model->getPageRow(0)).size(), 5);
    tester.reset();
    fixture.cursor()->setFilter(Filter::ToReview);
    OcrReviewFixture::settle();
    fixture.cursor()->setFilter(Filter::AllWords);
    OcrReviewFixture::settle();
    tester = std::make_unique<QAbstractItemModelTester>(model, QAbstractItemModelTester::FailureReportingMode::QtTest);
    model->loadPage(0);
    QCOMPARE(model->rowCount(model->getPageRow(0)), 5);

    // A release is checked without the tester (its own runs at rowsRemoved fetch the released page again at once)
    tester.reset();
    model->releasePage(0);
    QCOMPARE(model->rowCount(model->getPageRow(0)), 0);
    QVERIFY(model->canFetchMore(model->getPageRow(0)));
    OcrReviewFixture::settle();
}

void AppToolOcrReviewTest::resetKeepsPagesOpen()
{
    // R11b-14: more than RESET_RUNS (32) runs of pages leave at once (the even pages 0 .. 78 settled): the tree is reset;
    // afterwards the pages, which were open and are still groups (2 and 4 of the user, 6 of the current word), are open
    // again and the row of the current word is the current row
    OcrReviewFixture fixture(81);
    for (PDFInteger pageIndex = 0; pageIndex < 81; ++pageIndex)
    {
        QVERIFY(fixture.setResult(pageIndex, { { { { QStringLiteral("ok"), 99.0, 1 }, { QStringLiteral("bad%1").arg(pageIndex), 10.0, 1 } } } }));
    }
    fixture.createPart();
    pdf::PDFAppOcrReviewModel* model = fixture.model();
    pdf::PDFTreeView* tree = fixture.part->getTree();
    QSignalSpy reset(model, &QAbstractItemModel::modelReset);
    for (const PDFInteger pageIndex : { PDFInteger(1), PDFInteger(3), PDFInteger(4) })
    {
        model->loadPage(pageIndex);
        tree->expand(model->getPageRow(pageIndex));
    }
    QVERIFY(fixture.select(5, QStringLiteral("bad5")));
    OcrReviewFixture::settle();

    for (PDFInteger pageIndex = 0; pageIndex < 80; pageIndex += 2)
    {
        int count = 0;
        QVERIFY(fixture.session()->confirmAllWords(pageIndex, &count));
    }
    OcrReviewFixture::settle();
    QCOMPARE(reset.count(), 1);
    QCOMPARE(model->getPages().size(), size_t(41));
    QVERIFY(tree->isExpanded(model->getPageRow(1)));
    QVERIFY(tree->isExpanded(model->getPageRow(3)));
    QVERIFY(!model->getPageRow(4).isValid());
    QVERIFY(tree->isExpanded(model->getPageRow(5)));
    QCOMPARE(model->getWord(tree->currentIndex()), (pdf::PDFOCRReviewWord{ 5, fixture.wordId(5, QStringLiteral("bad5")) }));
    QVERIFY(!tree->isExpanded(model->getPageRow(7)));
}

void AppToolOcrReviewTest::lineFieldBounds()
{
    // R11b-15, R11a-9, R11a-11: the fields hold at most PDFOCRValidator::MaximumTextLength (4 096) characters; Enter in
    // the field Line writes only a typed text; a line longer than the field (450 words of 10 letters: 4 949 characters)
    // and a line of more than PDFOCRReviewEdits::MaximumAlignedLineWords (500) words are read-only with the reason; a
    // typed text the session does not take (a lone surrogate) is refused before the edit
    OcrReviewFixture fixture(3);
    std::vector<OcrReviewWordSpec> longWords(450, OcrReviewWordSpec{ QStringLiteral("abcdefghij"), 95.0, 1 });
    std::vector<OcrReviewWordSpec> manyWords(501, OcrReviewWordSpec{ QStringLiteral("a"), 95.0, 1 });
    std::vector<OcrReviewWordSpec> boundWords(500, OcrReviewWordSpec{ QStringLiteral("b"), 95.0, 1 });
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    QVERIFY(fixture.setResult(1, { { longWords } }));
    QVERIFY(fixture.setResult(2, { { manyWords }, { boundWords } }));
    fixture.createPart();
    pdf::PDFAppOcrReviewField* lineField = fixture.part->getLineField();
    QCOMPARE(lineField->maxLength(), pdf::PDFOCRValidator::MaximumTextLength);
    QCOMPARE(fixture.part->getTextField()->maxLength(), pdf::PDFOCRValidator::MaximumTextLength);

    // An ordinary line: Enter without a change writes nothing
    QVERIFY(fixture.select(0, QStringLiteral("Nordic")));
    lineField->setFocus();
    QTest::keyClick(lineField, Qt::Key_Return);
    QVERIFY(!fixture.session()->canUndo());
    QVERIFY(!lineField->isReadOnly());

    // A lone surrogate: refused with the reason of the check of the text, nothing written
    lineField->setText(QStringLiteral("% Nordic ") + QChar(0xD800));
    lineField->setModified(true);
    QCOMPARE(fixture.part->commitLine().reason, pdf::PDFOCRReviewEdits::getInvalidTextText());
    QVERIFY(!fixture.session()->canUndo());

    // The long line: read-only with the reason, Enter writes nothing (no cut line)
    QVERIFY(fixture.cursor()->setCurrentWord(1, fixture.wordId(1, QStringLiteral("abcdefghij"))));
    QVERIFY(lineField->isReadOnly());
    QCOMPARE(lineField->toolTip(), pdf::PDFAppOcrReviewPart::getLineTooLongToEditText());
    QCOMPARE(lineField->accessibleDescription(), pdf::PDFAppOcrReviewPart::getLineTooLongToEditText());
    QCOMPARE(lineField->text().size(), pdf::PDFOCRValidator::MaximumTextLength);
    lineField->setModified(true);
    QTest::keyClick(lineField, Qt::Key_Return);
    QVERIFY(!fixture.session()->canUndo());
    QCOMPARE(fixture.session()->getPage(1)->blocks.front().lines.front().words.size(), size_t(450));

    // 501 words: read-only with the reason of the bound; 500 words: editable, a changed line is written
    QVERIFY(fixture.cursor()->setCurrentWord(2, fixture.wordId(2, QStringLiteral("a"))));
    QVERIFY(lineField->isReadOnly());
    QCOMPARE(lineField->toolTip(), pdf::PDFOCRReviewEdits::getLineTooLongText());
    QVERIFY(fixture.cursor()->setCurrentWord(2, fixture.wordId(2, QStringLiteral("b"))));
    QVERIFY(!lineField->isReadOnly());
    QString boundLine = lineField->text();
    boundLine.replace(0, 1, QStringLiteral("c"));
    lineField->setText(boundLine);
    lineField->setModified(true);
    QVERIFY(fixture.part->commitLine().isDone());
    QVERIFY(fixture.session()->canUndo());
}

void AppToolOcrReviewTest::lineFieldKeysEditTheLine()
{
    // R11b-12: in the field Line Ctrl+Right and Ctrl+Delete are the field's (the word stays, its state too); in the field
    // Text they are Skip and Not Text (keysOfTheReview)
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    pdf::PDFAppOcrReviewField* lineField = fixture.part->getLineField();
    const int nordic = fixture.wordId(0, QStringLiteral("Nordic"));
    QVERIFY(fixture.select(0, QStringLiteral("Nordic")));
    lineField->setFocus();
    lineField->setCursorPosition(0);

    QTest::keyClick(lineField, Qt::Key_Right, Qt::ControlModifier);
    QCOMPARE(fixture.cursor()->getCurrentWord().wordId, nordic);
    QVERIFY(lineField->cursorPosition() > 0);
    QTest::keyClick(lineField, Qt::Key_Delete, Qt::ControlModifier);
    QCOMPARE(fixture.cursor()->getCurrentWord().wordId, nordic);
    QCOMPARE(fixture.word(0, nordic)->reviewState, pdf::PDFOCRReviewState::Unreviewed);
    QVERIFY(lineField->text() != QStringLiteral("% Nordic fifty"));
    QVERIFY(lineField->isModified());
    QVERIFY(!fixture.session()->canUndo());
}

void AppToolOcrReviewTest::deleteLineQuestionWithoutCopy()
{
    // R11b-5: without CopyContent the question of frame 76 has no label that can be selected while it shows the text of
    // the line: the message is the text without the line, the line is a row that cannot be selected
    OcrReviewFixture fixture(3, false);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    pdf::PDFAppOcrReviewField* lineField = fixture.part->getLineField();
    QVERIFY(fixture.select(0, QStringLiteral("Nordic")));
    lineField->clear();
    lineField->setModified(true);
    QVERIFY(fixture.part->commitLine().isDone());
    QPointer<QDialog> question = fixture.part->getDeleteLineQuestion();
    QVERIFY(question);

    bool hasLineRow = false;
    for (const QLabel* label : question->findChildren<QLabel*>())
    {
        if (label->text().contains(QStringLiteral("Nordic")))
        {
            QCOMPARE(label->textInteractionFlags(), Qt::TextInteractionFlags(Qt::NoTextInteraction));
            hasLineRow = hasLineRow || label->text() == QStringLiteral("“% Nordic fifty”");
        }
    }
    QVERIFY(hasLineRow);
    QVERIFY(OcrReviewFixture::hasLabel(question, pdf::PDFAppOcrReviewDialogs::getDeleteLineStaticText(0)));
    QCOMPARE(pdf::PDFAppOcrReviewDialogs::getDeleteLineStaticText(2),
             QStringLiteral("The field Line is empty. Delete Line removes the line below with all its words from page 3; Cancel restores the text of the line."));
    qobject_cast<pdf::PDFAppDocumentChoiceDialog*>(question.data())->getChoiceButton(pdf::PDFAppDocumentChoice::Cancel)->click();
    OcrReviewFixture::settle();
    QVERIFY(!question);
}

void AppToolOcrReviewTest::statisticsSection()
{
    // B4, frame 74: "Statistics" of the page the canvas shows, collapsed; opened: "Mean confidence" of the word scores
    // (97 + 95 + 78 + 61 + 94 + 95 + 70 + 99 + 98 = 787 of 9 words with a score: 87.4 -> "87/100 (word scores)"), "Added
    // by hand" (the words typed by the user), "Lines and blocks" "3 lines in 2 blocks", "Regions without text" ("None";
    // two regions, one with a block: "1 of 2"), the hint of the frame
    OcrReviewFixture fixture(3);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    pdf::PDFAppOcrReviewPart* part = fixture.part;
    fixture.workspace->setCurrentPage(0);
    OcrReviewFixture::settle();
    QVERIFY(part->getStatisticsButton()->isVisible());
    QCOMPARE(part->getStatisticsButton()->text(), QStringLiteral("Statistics"));
    QVERIFY(!part->getStatistics()->isVisible());
    QVERIFY(part->getStatisticsText(QStringLiteral("Mean confidence")).isEmpty());

    part->getStatisticsButton()->click();
    QVERIFY(part->getStatistics()->isVisible());
    QCOMPARE(part->getStatisticsText(QStringLiteral("Mean confidence")), QStringLiteral("87/100 (word scores)"));
    QCOMPARE(part->getStatisticsText(QStringLiteral("Added by hand")), QStringLiteral("0 words"));
    QCOMPARE(part->getStatisticsText(QStringLiteral("Lines and blocks")), QStringLiteral("3 lines in 2 blocks"));
    QCOMPARE(part->getStatisticsText(QStringLiteral("Regions without text")), QStringLiteral("None"));
    QVERIFY(OcrReviewFixture::hasLabel(part->getStatistics(), QStringLiteral("High scores do not prove that the transcript of the page is complete.")));

    // Two words inserted by hand: the row follows the change of the review
    int newId = 0;
    const int lineId = fixture.lineIdOf(0, QStringLiteral("Nordic"));
    QVERIFY(fixture.session()->insertWord(0, lineId, fixture.wordId(0, QStringLiteral("Nordic")), QStringLiteral("x"), pdf::PDFOCRQuad(), &newId));
    QVERIFY(fixture.session()->insertWord(0, lineId, newId, QStringLiteral("y"), pdf::PDFOCRQuad(), &newId));
    OcrReviewFixture::settle();
    QCOMPARE(part->getStatisticsText(QStringLiteral("Added by hand")), QStringLiteral("2 words"));

    // The regions of a result: one of two without a block
    pdf::PDFOCRPageResult result = OcrReviewFixture::createResult(1, { { { { QStringLiteral("text"), 50.0, 1 } } } });
    result.blocks.front().regionId = 7;
    pdf::PDFOCRRegion withText;
    withText.id = 7;
    pdf::PDFOCRRegion withoutText;
    withoutText.id = 8;
    pdf::PDFOCRRegion excluded;
    excluded.id = 9;
    excluded.type = pdf::PDFOCRRegionType::Exclude;
    result.regions = { withText, withoutText, excluded };
    QVERIFY(fixture.state()->setPageResult(fixture.state()->getRevision(), std::move(result)));
    fixture.workspace->setCurrentPage(1);
    OcrReviewFixture::settle();
    // Stage O4 (frame 62): the region without text is named - this one has no name: the second region to recognize
    QCOMPARE(part->getStatisticsText(QStringLiteral("Regions without text")), QStringLiteral("1 of 2 (Region 2)"));
    QCOMPARE(part->getStatisticsText(QStringLiteral("Mean confidence")), QStringLiteral("50/100 (word scores)"));

    // A page without a result: no section
    fixture.workspace->setCurrentPage(2);
    OcrReviewFixture::settle();
    QVERIFY(!part->getStatisticsButton()->isVisible());
}

void AppToolOcrReviewTest::regionsOfThePage()
{
    // Stage O4, frame 62: under "All words" the caption of a block of a region names the region (a block without a
    // region names its type); under the numbers of the page the amber row of its regions without text, the status of
    // the tab names the region; a page whose regions all have text has no row
    OcrReviewFixture fixture(2);
    pdf::PDFOCRPageResult result = OcrReviewFixture::createResult(0, { { { { QStringLiteral("head"), 90.0, 1 } } }, { { { QStringLiteral("body"), 90.0, 1 } } } });
    result.blocks.at(0).regionId = 4;
    result.blocks.at(1).regionId = -1;
    pdf::PDFOCRRegion header;
    header.id = 4;
    header.name = QStringLiteral("Header");
    pdf::PDFOCRRegion stamp;
    stamp.id = 5;
    stamp.name = QStringLiteral("Stamp");
    pdf::PDFOCRRegion excluded;
    excluded.id = 6;
    excluded.name = QStringLiteral("Chart");
    excluded.type = pdf::PDFOCRRegionType::Exclude;
    result.regions = { header, stamp, excluded };
    QVERIFY(fixture.state()->setPageResult(fixture.state()->getRevision(), std::move(result)));
    fixture.createPart();
    QVERIFY(fixture.isExposed);
    pdf::PDFAppOcrReviewPart* part = fixture.part;
    fixture.workspace->setCurrentPage(0);
    OcrReviewFixture::settle();

    fixture.cursor()->setFilter(Filter::AllWords);
    OcrReviewFixture::settle();
    pdf::PDFAppOcrReviewModel* model = fixture.model();
    model->loadPage(0);
    const QModelIndex page = model->getPageRow(0);
    QCOMPARE(model->index(0, 0, page).data().toString(), QStringLiteral("Block 1 (Header)"));
    QCOMPARE(model->index(2, 0, page).data().toString(), QStringLiteral("Block 2 (Text block)"));
    QCOMPARE(pdf::PDFAppOcrReviewModel::getBlockText(3, pdf::PDFOCRBlockType::Table, QString()), QStringLiteral("Block 3 (Table)"));

    QVERIFY(part->getRegionWarning()->isVisible());
    QCOMPARE(part->getRegionWarningLabel()->text(), QStringLiteral("Regions without text: 1 of 2 (Stamp)"));
    QCOMPARE(part->getRegionStatusText(), QStringLiteral("Page 1: the region \u201CStamp\u201D has no recognized text"));
    part->getStatisticsButton()->click();
    QCOMPARE(part->getStatisticsText(QStringLiteral("Regions without text")), QStringLiteral("1 of 2 (Stamp)"));

    // Two regions without text (no frame): counted in the status, named in the row
    pdf::PDFOCRRegion seal;
    seal.id = 7;
    seal.name = QStringLiteral("Seal");
    pdf::PDFAppOcrRegionsWithoutText regions = pdf::PDFAppOcrReviewPart::getRegionsWithoutText(*fixture.session()->getPage(0));
    QCOMPARE(regions.regions, 2);
    QCOMPARE(regions.withoutText, 1);
    pdf::PDFOCRPageResult twoMissing = *fixture.session()->getPage(0);
    twoMissing.regions.push_back(seal);
    regions = pdf::PDFAppOcrReviewPart::getRegionsWithoutText(twoMissing);
    QCOMPARE(regions.names, QStringList({ QStringLiteral("Stamp"), QStringLiteral("Seal") }));
    QCOMPARE(pdf::PDFAppOcrReviewPart::getRegionWarningText(regions), QStringLiteral("Regions without text: 2 of 3 (Stamp, Seal)"));
    QCOMPARE(pdf::PDFAppOcrReviewPart::getRegionStatusText(0, regions), QStringLiteral("Page 1: 2 regions have no recognized text"));

    // A page without such a region: no row, no status
    fixture.workspace->setCurrentPage(1);
    OcrReviewFixture::settle();
    QVERIFY(!part->getRegionWarning()->isVisible());
    QVERIFY(part->getRegionStatusText().isEmpty());
}

void AppToolOcrReviewTest::markupShownAsText()
{
    // Fix wave of stage O4 (R12b-2): a region name of a project file and a recognized word are untrusted text - the
    // warning row of frame 62, the value of Statistics and the details card of the word show "<b>…</b>" as it is,
    // never as bold rich text
    OcrReviewFixture fixture(1);
    pdf::PDFOCRPageResult result = OcrReviewFixture::createResult(0, { { { { QStringLiteral("<b>x</b>"), 61.0, 0 } } } });
    result.blocks.at(0).regionId = -1;
    pdf::PDFOCRRegion stamp;
    stamp.id = 5;
    stamp.name = QStringLiteral("<b>Stamp</b>");
    result.regions = { stamp };
    QVERIFY(fixture.state()->setPageResult(fixture.state()->getRevision(), std::move(result)));
    fixture.createPart();
    QVERIFY(fixture.isExposed);
    pdf::PDFAppOcrReviewPart* part = fixture.part;
    fixture.workspace->setCurrentPage(0);
    OcrReviewFixture::settle();

    QVERIFY(part->getRegionWarning()->isVisible());
    QCOMPARE(part->getRegionWarningLabel()->textFormat(), Qt::PlainText);
    QCOMPARE(part->getRegionWarningLabel()->text(), QStringLiteral("Regions without text: 1 of 1 (<b>Stamp</b>)"));

    part->getStatisticsButton()->click();
    QLabel* regions = part->findChild<QLabel*>(QStringLiteral("ocrReviewStatisticsRegions"));
    QVERIFY(regions);
    QCOMPARE(regions->textFormat(), Qt::PlainText);
    QCOMPARE(regions->text(), QStringLiteral("1 of 1 (<b>Stamp</b>)"));

    fixture.cursor()->setFilter(Filter::AllWords);
    OcrReviewFixture::settle();
    QVERIFY(fixture.select(0, QStringLiteral("<b>x</b>")));
    QLabel* original = part->findChild<QLabel*>(QStringLiteral("ocrReviewDetailOriginal"));
    QVERIFY(original);
    QCOMPARE(original->textFormat(), Qt::PlainText);
    QCOMPARE(original->text(), QStringLiteral("<b>x</b>"));
    QCOMPARE(part->getInfoLabel()->textFormat(), Qt::PlainText);
}

void AppToolOcrReviewTest::contentStaysAtTheTop()
{
    // C-7: the tab Review taller than its content keeps the content at the top (the trailing stretch) - the title of
    // the tab keeps its own height instead of taking the free space
    OcrReviewFixture fixture(1);
    QVERIFY(fixture.setResult(0, OcrReviewFixture::getSampleBlocks()));
    fixture.createPart();
    QVERIFY(fixture.isExposed);
    pdf::PDFAppOcrReviewPart* part = fixture.part;
    OcrReviewFixture::settle();
    QVERIFY2(part->height() > part->sizeHint().height() + 100, qPrintable(QStringLiteral("%1 / %2").arg(part->height()).arg(part->sizeHint().height())));

    QLabel* title = part->getTitleLabel();
    QCOMPARE(title->y(), 0);
    QCOMPARE(title->height(), title->sizeHint().height());
    QVERIFY(part->getStatsLabel()->geometry().bottom() < part->height() / 2);
}

QTEST_MAIN(AppToolOcrReviewTest)
#include "tst_apptoolocrreviewtest.moc"
