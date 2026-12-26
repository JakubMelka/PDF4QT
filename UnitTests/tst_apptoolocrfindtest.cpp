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

// Recognize Text, stage O3: the tab Find (frames convert-ocr-find 83, -find-menus 84,
// -find-replace-all 85) - the card, the scope, Find Next over the search of the session shown by
// the cursor of the review, Replace All with its confirmation as one undo step, the search page by
// page from the event loop, the permission CopyContent, the contribution and the deletion order.
// The rows build their documents and results by hand: no engine, no file.

#include "appdocumentfixture.h"

#include "pdfappocrcontributions.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrfind.h"
#include "pdfappocrworkspace.h"
#include "pdfapplocale.h"

#include "pdfcomponentdelegates.h"
#include "pdfconstants.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrenvironment.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrreviewcursor.h"
#include "pdfocrreviewedits.h"
#include "pdfocrsession.h"

#include <QtTest>
#include <QCheckBox>
#include <QDeadlineTimer>
#include <QLabel>
#include <QPushButton>
#include <QThread>
#include <QTimer>
#include <QTimerEvent>
#include <QVBoxLayout>

#include <map>
#include <memory>
#include <set>
#include <vector>

using namespace pdf;
using pdftest::AppDocumentFixture;

/// The lines of a hand-made result (each line a text, its words split at the spaces)
using OCRFindLines = QStringList;

/// A workspace with a document, the page of the tab and the part in it
class OCRFindFixture
{
public:
    explicit OCRFindFixture(int pageCount)
    {
        workspace = std::make_unique<PDFAppOcrWorkspace>(nullptr, nullptr);
        document = createDocument(pageCount);
        workspace->setDocument(document, 1, QString(), PDFDocumentToolRenderContext());
        host = std::make_unique<QWidget>();
        page = new QWidget(host.get());
        new QVBoxLayout(page);
    }

    ~OCRFindFixture()
    {
        host.reset();
        workspace.reset();
    }

    PDFOCRDocumentState* getState() const { return workspace->getState(); }
    PDFOCRSession* getSession() const { return workspace->getState()->getSession(); }
    PDFOCRReviewCursor* getCursor() const { return workspace->getReviewCursor(); }

    /// The part in the page of the tab (by its contribution)
    PDFAppOcrFindPart* createPart()
    {
        PDFAppOcrToolParts parts;
        parts.workspace = workspace.get();
        parts.findPage = page;
        part = PDFAppOcrFindContribution::createPart(parts);
        return part;
    }

    /// A document of pages with one small content stream each, distinct by the seed (page index + \p seed)
    static PDFDocumentPointer createDocument(int pageCount, int seed = 1)
    {
        PDFDocumentBuilder builder;
        for (int i = 0; i < pageCount; ++i)
        {
            const PDFObjectReference pageReference = builder.appendPage(QRectF(0, 0, 600, 800));
            QByteArray content = QStringLiteral("%1 w 10 10 m 100 100 l S").arg(i + seed).toLatin1();
            PDFDictionaryBuilder contentDictionary;
            contentDictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(content.size()));
            const PDFObjectReference contentReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(contentDictionary), std::move(content))));
            PDFDictionaryBuilder pageDictionary;
            pageDictionary.addEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createReference(contentReference));
            builder.mergeTo(pageReference, PDFObject::createDictionary(std::move(pageDictionary)));
        }
        return PDFDocumentPointer(new PDFDocument(builder.build()));
    }

    /// A result Done of the page: one block with the lines, the ids in the reading order from 1,
    /// recognized on the content of the page of the document
    bool setResult(PDFInteger pageIndex, const OCRFindLines& lines)
    {
        PDFOCRPageResult result;
        result.pageIndex = pageIndex;
        result.state = lines.isEmpty() ? PDFOCRPageState::NoText : PDFOCRPageState::Done;
        result.pageFingerprint = PDFOCRPagePreparer::computePageFingerprint(document.data(), pageIndex);
        result.provenance.engineId = QStringLiteral("test");
        result.generation = 1;
        if (!lines.isEmpty())
        {
            PDFOCRBlock block;
            block.id = result.allocateId();
            qreal y = 700.0;
            for (const QString& text : lines)
            {
                PDFOCRLine line;
                line.id = result.allocateId();
                qreal x = 20.0;
                for (const QString& wordText : text.split(QChar(' '), Qt::SkipEmptyParts))
                {
                    PDFOCRWord word;
                    word.id = result.allocateId();
                    word.text = wordText;
                    word.originalText = wordText;
                    word.quad = PDFOCRQuad::fromRect(QRectF(x, y, 30.0, 12.0));
                    word.confidence = PDFOCRConfidence::fromRaw(95.0, 0.0, 100.0, PDFOCRConfidenceLevel::Word);
                    word.inDictionary = true;
                    line.words.push_back(std::move(word));
                    x += 35.0;
                }
                line.updateGeometryFromWords();
                block.lines.push_back(std::move(line));
                y -= 20.0;
            }
            block.updateGeometryFromLines();
            result.blocks.push_back(std::move(block));
        }
        return getState()->setPageResult(getState()->getRevision(), std::move(result));
    }

    /// The id of the n-th word (from 1) of the page with the text (0 = none)
    int wordId(PDFInteger pageIndex, const QString& text, int occurrence = 1) const
    {
        const PDFOCRPageResult* result = getSession()->getPage(pageIndex);
        int found = 0;
        for (const PDFOCRWord* word : result ? result->getWords() : std::vector<const PDFOCRWord*>())
        {
            if (word->text == text && ++found == occurrence)
            {
                return word->id;
            }
        }
        return 0;
    }

    /// The text of the current word of the cursor ("" without one)
    QString currentText() const
    {
        const PDFOCRReviewWord current = getCursor()->getCurrentWord();
        const PDFOCRPageResult* result = getSession()->getPage(current.pageIndex);
        const PDFOCRWord* word = result ? result->findWord(current.wordId) : nullptr;
        return word ? word->text : QString();
    }

    /// The texts of the words of the page in the reading order, joined by one space
    QString pageText(PDFInteger pageIndex) const
    {
        QStringList texts;
        if (const PDFOCRPageResult* result = getSession()->getPage(pageIndex))
        {
            for (const PDFOCRWord* word : result->getWords())
            {
                texts << word->text;
            }
        }
        return texts.join(QChar(' '));
    }

    /// The pages of frame 85 (3, 8, 12, 19, 23 with seven occurrences of “deve1oped”) and page 5
    /// with a result without it, in a document of 24 pages, all checked
    void setFramePages()
    {
        QVERIFY(setResult(2, { QStringLiteral("This chapter summarizes how the market deve1oped during the reporting period and how the individual"),
                               QStringLiteral("while the northern region deve1oped faster than the southern region of the country") }));
        QVERIFY(setResult(4, { QStringLiteral("Revenue grew by 18 % year over year") }));
        QVERIFY(setResult(7, { QStringLiteral("in a market that deve1oped slowly in 2025") }));
        QVERIFY(setResult(11, { QStringLiteral("the tools deve1oped in-house by the team"), QStringLiteral("and the plan deve1oped by the partners") }));
        QVERIFY(setResult(18, { QStringLiteral("since the pilot has deve1oped into a product") }));
        QVERIFY(setResult(22, { QStringLiteral("the newly deve1oped services for the public sector") }));
        std::set<PDFInteger> checked;
        for (PDFInteger pageIndex = 0; pageIndex < 24; ++pageIndex)
        {
            checked.insert(pageIndex);
        }
        getState()->setCheckedPages(checked);
    }

    /// Types into a field as the user does
    static void type(PDFLineEdit* field, const QString& text)
    {
        field->selectAll();
        QTest::keyClick(field, Qt::Key_Backspace);
        QTest::keyClicks(field, text);
    }

    /// Chooses the scope as the user does (the signal of the list)
    void chooseScope(PDFAppOcrFindScope scope) const
    {
        PDFAppOcrFindScopeBox* box = part->getScopeBox();
        const int index = box->findValue(int(scope));
        box->setCurrentIndex(index);
        Q_EMIT box->activated(index);
    }

    PDFDocumentPointer document;
    std::unique_ptr<PDFAppOcrWorkspace> workspace;
    std::unique_ptr<QWidget> host;
    QPointer<QWidget> page;
    QPointer<PDFAppOcrFindPart> part;
};

class AppToolOcrFindTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void cleanup();

    // The card
    void cardOfTheFrame();
    void scopeList();
    void emptyTextDisablesTheButtons();

    // Find Next
    void findNextOnTheCurrentPage();
    void findNextOverTheScope();
    void oneStopPerWord();
    void optionsAreTheSessionsMatching();
    void nothingFound();
    void enterFindsNext();
    void hitOnAPendingPage();

    // The search page by page
    void largeSearchRunsFromTheEventLoop();
    void searchCanceled();
    void numbersKeptPerPage();

    // Replace All
    void replaceAllDialog();
    void replaceAllCountedAgain();
    void replaceAllCountedAgainWhileRunning();
    void replaceAllRowsBounded();
    void replaceAllWithoutAnEditablePage();
    void replaceAllCanceled();

    // The fixes after the reviews R11a / R11b (stage O3, FX11a)
    void replacementRefusedBeforeTheDialog();
    void replacementOfAPhraseSplitsTheWords();
    void emptyReplacementSaysItRemoves();
    void countsKeptOverAnalyses();
    void confirmedReplaceRunsWithItsKey();
    void confirmedReplaceCoversTheDialogsPages();

    // Replace All off the GUI thread (stage O7, PERF)
    void replaceShowsItsProgress();
    void replaceStopped();
    void replaceEndsWithTheRevision();
    void replaceEndsWithThePanel();
    void replaceAnnouncements();
    void replaceKeepsTheFocus();

    // The rest
    void contextAndLineStart();
    void copyPermission();
    void sessionDataRestored();
    void contribution();
    void deletionOrder();

private:
    static QString subtitle(const PDFAppOcrFindScopeBox* box, PDFAppOcrFindScope scope);

    /// A label of the widget shows the text
    static bool hasText(const QWidget* widget, const QString& text);

    /// Runs the event loop until the part waits for nothing: no counting pass, no running Replace All (bounded by the
    /// scaled timeout)
    static bool waitForSearch(const PDFAppOcrFindPart* part);

    /// \p pageCount pages "a deve1oped page"; Replace All of "deve1oped" by "developed" over all of them, confirmed in
    /// its dialog: the replacement runs and the event loop has not run since
    static bool startReplace(OCRFindFixture& fixture, int pageCount);

    /// Lets REPLACE_PROGRESS_DELAY pass without the event loop (the job cannot end) and gives the timer of the progress
    /// one timeout
    static bool showProgress(PDFAppOcrFindPart* part);
};

void AppToolOcrFindTest::initTestCase()
{
    // The numbers of the texts are those of the user interface (English, United States), not of the system
    PDFAppLocale::setUiLocale(PDFAppLocale::getDefaultUiLocale());
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::FindTab, true);
}

void AppToolOcrFindTest::cleanupTestCase()
{
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::FindTab, false);
}

void AppToolOcrFindTest::cleanup()
{
    PDFAppOcrContributions::clear();
    AppDocumentFixture::settle();
}

QString AppToolOcrFindTest::subtitle(const PDFAppOcrFindScopeBox* box, PDFAppOcrFindScope scope)
{
    return box->itemData(box->findValue(int(scope)), PDFComponentRoles::SubtitleRole).toString();
}

bool AppToolOcrFindTest::hasText(const QWidget* widget, const QString& text)
{
    for (const QLabel* label : widget->findChildren<QLabel*>())
    {
        if (label->text() == text)
        {
            return true;
        }
    }
    return false;
}

bool AppToolOcrFindTest::waitForSearch(const PDFAppOcrFindPart* part)
{
    QDeadlineTimer deadline(10000 * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR")));
    while ((part->isSearching() || part->isReplacing()) && !deadline.hasExpired())
    {
        QCoreApplication::processEvents();
    }
    return !part->isSearching() && !part->isReplacing();
}

bool AppToolOcrFindTest::startReplace(OCRFindFixture& fixture, int pageCount)
{
    for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        if (!fixture.setResult(pageIndex, { QStringLiteral("a deve1oped page") }))
        {
            return false;
        }
    }
    fixture.workspace->setCurrentPage(0);
    PDFAppOcrFindPart* part = fixture.createPart();
    fixture.host->show();
    fixture.chooseScope(PDFAppOcrFindScope::AllResults);
    OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));
    OCRFindFixture::type(part->getReplaceField(), QStringLiteral("developed"));
    if (!part->replaceAll() || !waitForSearch(part) || !part->getReplaceDialog())
    {
        return false;
    }
    part->getReplaceDialog()->getChoiceButton(PDFAppDocumentChoice::Save)->click();
    return part->isReplacing() && part->getReplaceJob()->isRunning();
}

bool AppToolOcrFindTest::showProgress(PDFAppOcrFindPart* part)
{
    QThread::msleep(PDFAppOcrFindPart::REPLACE_PROGRESS_DELAY + 20);
    for (QTimer* timer : part->findChildren<QTimer*>(Qt::FindDirectChildrenOnly))
    {
        if (timer->interval() == PDFAppOcrFindPart::REPLACE_POLL_INTERVAL && timer->isActive())
        {
            QTimerEvent event(timer->timerId());
            QCoreApplication::sendEvent(timer, &event);
            return true;
        }
    }
    return false;
}

// -------------------------------------------------------------------------
// The card
// -------------------------------------------------------------------------

void AppToolOcrFindTest::cardOfTheFrame()
{
    OCRFindFixture fixture(24);
    fixture.setFramePages();
    PDFAppOcrFindPart* part = fixture.createPart();
    QVERIFY(part);

    // Frame 83: the fields, the list, the options, the buttons, the note
    QCOMPARE(part->getFindField()->accessibleName(), QStringLiteral("Find"));
    QCOMPARE(part->getReplaceField()->accessibleName(), QStringLiteral("Replace"));
    QCOMPARE(part->getScopeBox()->accessibleName(), QStringLiteral("Scope"));
    QCOMPARE(part->getScopeBox()->currentText(), QStringLiteral("Current page"));
    QCOMPARE(part->getScopeBox()->toolTip(), QStringLiteral("Scope: where Find Next and Replace All look."));
    QCOMPARE(part->getCaseSensitiveBox()->text(), QStringLiteral("Case sensitive"));
    QCOMPARE(part->getWholeWordsBox()->text(), QStringLiteral("Whole words"));
    QVERIFY(!part->getCaseSensitiveBox()->isChecked());
    QVERIFY(!part->getWholeWordsBox()->isChecked());
    QCOMPARE(part->getFindNextButton()->text(), QStringLiteral("Find Next"));
    QCOMPARE(part->getReplaceAllButton()->text(), QStringLiteral("Replace All…"));
    QCOMPARE(part->getNoteLabel()->text(), QStringLiteral("Replacement changes only the invisible text, not the scanned image. Replace All shows the occurrences first and is a single undo step. "
                                                          "Enter in Find finds the next occurrence."));

    // Nothing found yet: no info line
    fixture.host->show();
    QVERIFY(part->getInfoLabel()->isHidden());

    // Frame 83: "deve1oped" / "developed", Current page = page 3, Find Next
    fixture.workspace->setCurrentPage(2);
    OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));
    OCRFindFixture::type(part->getReplaceField(), QStringLiteral("developed"));
    part->getFindNextButton()->click();
    QVERIFY(!part->isSearching());
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("Found on page 3, word 7 of the line “This chapter summarizes…”. 2 occurrences on this page."));
    QVERIFY(part->getInfoLabel()->isVisible());

    // The status of the frame without the shortcut hint of the status bar ("Ctrl+F · Found “deve1oped” on page 3")
    QCOMPARE(part->getStatusText(), QStringLiteral("Found “deve1oped” on page 3"));
}

void AppToolOcrFindTest::scopeList()
{
    OCRFindFixture fixture(24);
    fixture.setFramePages();
    fixture.workspace->setCurrentPage(2);
    PDFAppOcrFindPart* part = fixture.createPart();
    PDFAppOcrFindScopeBox* box = part->getScopeBox();

    // Frame 84: the three items with their icons and their second lines
    QCOMPARE(box->count(), 3);
    QCOMPARE(box->itemText(0), QStringLiteral("Current page"));
    QCOMPARE(box->itemText(1), QStringLiteral("Checked pages"));
    QCOMPARE(box->itemText(2), QStringLiteral("All results"));
    QCOMPARE(box->itemData(0, PDFComponentRoles::IconNameRole).toString(), QStringLiteral("page-current"));
    QCOMPARE(box->itemData(1, PDFComponentRoles::IconNameRole).toString(), QStringLiteral("check-circle"));
    QCOMPARE(box->itemData(2, PDFComponentRoles::IconNameRole).toString(), QStringLiteral("list"));

    // Page 3 has 15 + 13 words; 24 checked pages, 6 of them with a result
    QCOMPARE(subtitle(box, PDFAppOcrFindScope::CurrentPage), QStringLiteral("Page 3 · 28 words"));
    QCOMPARE(subtitle(box, PDFAppOcrFindScope::CheckedPages), QStringLiteral("24 pages, 6 with a result"));
    QCOMPARE(subtitle(box, PDFAppOcrFindScope::AllResults), QStringLiteral("6 pages with a result"));

    // The numbers are those of the moment the list opens, not of every change
    fixture.workspace->setCurrentPage(4);
    fixture.getState()->setCheckedPages({ 2, 3, 7 });
    QCOMPARE(subtitle(box, PDFAppOcrFindScope::CurrentPage), QStringLiteral("Page 3 · 28 words"));
    fixture.host->show();
    box->showPopup();
    QCOMPARE(subtitle(box, PDFAppOcrFindScope::CurrentPage), QStringLiteral("Page 5 · 8 words"));
    QCOMPARE(subtitle(box, PDFAppOcrFindScope::CheckedPages), QStringLiteral("3 pages, 2 with a result"));
    box->hidePopup();
    fixture.workspace->setCurrentPage(5);
    box->showPopup();
    QCOMPARE(subtitle(box, PDFAppOcrFindScope::CurrentPage), QStringLiteral("Page 6 · no result"));
    box->hidePopup();

    // The pages each scope searches: the pages of the review of it, ascending
    QCOMPARE(part->getScopePages(PDFAppOcrFindScope::CurrentPage), std::vector<PDFInteger>());
    fixture.workspace->setCurrentPage(7);
    QCOMPARE(part->getScopePages(PDFAppOcrFindScope::CurrentPage), std::vector<PDFInteger>({ 7 }));
    QCOMPARE(part->getScopePages(PDFAppOcrFindScope::CheckedPages), std::vector<PDFInteger>({ 2, 7 }));
    QCOMPARE(part->getScopePages(PDFAppOcrFindScope::AllResults), std::vector<PDFInteger>({ 2, 4, 7, 11, 18, 22 }));

    // The choice of the user is the scope of the search (session data)
    fixture.chooseScope(PDFAppOcrFindScope::AllResults);
    QCOMPARE(fixture.getState()->getSessionData<PDFAppOcrFindSessionData>().scope, PDFAppOcrFindScope::AllResults);
}

void AppToolOcrFindTest::emptyTextDisablesTheButtons()
{
    OCRFindFixture fixture(24);
    fixture.setFramePages();
    PDFAppOcrFindPart* part = fixture.createPart();

    // An empty Find finds nothing; the disabled buttons say why
    for (QPushButton* button : { part->getFindNextButton(), part->getReplaceAllButton() })
    {
        QVERIFY(!button->isEnabled());
        QCOMPARE(button->toolTip(), QStringLiteral("Type the text to find."));
        QCOMPARE(button->accessibleDescription(), QStringLiteral("Type the text to find."));
    }
    QVERIFY(!part->findNext());
    QVERIFY(!part->replaceAll());
    QVERIFY(!fixture.getCursor()->hasCurrentWord());

    OCRFindFixture::type(part->getFindField(), QStringLiteral("market"));
    for (QPushButton* button : { part->getFindNextButton(), part->getReplaceAllButton() })
    {
        QVERIFY(button->isEnabled());
        QVERIFY(button->toolTip().isEmpty());
        QVERIFY(button->accessibleDescription().isEmpty());
    }

    // Emptied again
    OCRFindFixture::type(part->getFindField(), QString());
    QVERIFY(!part->getFindNextButton()->isEnabled());
    QVERIFY(!part->getReplaceAllButton()->isEnabled());
    QTest::keyClick(part->getFindField(), Qt::Key_Return);
    QVERIFY(!fixture.getCursor()->hasCurrentWord());
}

// -------------------------------------------------------------------------
// Find Next
// -------------------------------------------------------------------------

void AppToolOcrFindTest::findNextOnTheCurrentPage()
{
    OCRFindFixture fixture(24);
    fixture.setFramePages();
    fixture.workspace->setCurrentPage(2);
    PDFAppOcrFindPart* part = fixture.createPart();
    OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));

    // Without a current word: from before the first word of the current page
    QVERIFY(!fixture.getCursor()->hasCurrentWord());
    QVERIFY(part->findNext());
    QCOMPARE(fixture.getCursor()->getCurrentWord(), (PDFOCRReviewWord{ 2, fixture.wordId(2, QStringLiteral("deve1oped"), 1) }));
    QCOMPARE(fixture.getState()->getSessionData<PDFAppOcrFindSessionData>().lastHit, fixture.getCursor()->getCurrentWord());

    // The next one of the page, then around the page to the first one again
    QVERIFY(part->findNext());
    QCOMPARE(fixture.getCursor()->getCurrentWord(), (PDFOCRReviewWord{ 2, fixture.wordId(2, QStringLiteral("deve1oped"), 2) }));
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("Found on page 3, word 5 of the line “while the northern…”. 2 occurrences on this page."));
    QVERIFY(part->findNext());
    QCOMPARE(fixture.getCursor()->getCurrentWord(), (PDFOCRReviewWord{ 2, fixture.wordId(2, QStringLiteral("deve1oped"), 1) }));

    // A current word chosen elsewhere (the tree, the canvas) is where Find Next goes from
    QVERIFY(fixture.getCursor()->setCurrentWord(2, fixture.wordId(2, QStringLiteral("region"), 1)));
    QVERIFY(part->findNext());
    QCOMPARE(fixture.getCursor()->getCurrentWord(), (PDFOCRReviewWord{ 2, fixture.wordId(2, QStringLiteral("deve1oped"), 2) }));
    QCOMPARE(fixture.workspace->getCurrentPage(), PDFInteger(2));
}

void AppToolOcrFindTest::findNextOverTheScope()
{
    OCRFindFixture fixture(24);
    fixture.setFramePages();
    fixture.workspace->setCurrentPage(2);
    PDFAppOcrFindPart* part = fixture.createPart();
    fixture.chooseScope(PDFAppOcrFindScope::CheckedPages);
    OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));

    // Frame 85: the info of a scope of more pages
    QVERIFY(part->findNext());
    QVERIFY(waitForSearch(part));
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("Found on page 3, word 7 of the line “This chapter summarizes…”. 7 occurrences on 5 pages."));

    // The pages ascending, in a page the reading order; the canvas follows the cursor to the page
    const std::vector<std::pair<PDFInteger, int>> order = { { 2, 2 }, { 7, 1 }, { 11, 1 }, { 11, 2 }, { 18, 1 }, { 22, 1 }, { 2, 1 }, { 2, 2 } };
    for (const std::pair<PDFInteger, int>& stop : order)
    {
        QVERIFY(part->findNext());
        QVERIFY(waitForSearch(part));
        QCOMPARE(fixture.getCursor()->getCurrentWord(), (PDFOCRReviewWord{ stop.first, fixture.wordId(stop.first, QStringLiteral("deve1oped"), stop.second) }));
        QCOMPARE(fixture.workspace->getCurrentPage(), stop.first);
    }
    QCOMPARE(part->getStatusText(), QStringLiteral("Found “deve1oped” on page 3"));

    // Without a current word on a page after the last hit: around to the first one
    fixture.getCursor()->clearCurrentWord();
    fixture.workspace->setCurrentPage(23);
    QVERIFY(part->findNext());
    QCOMPARE(fixture.getCursor()->getCurrentWord(), (PDFOCRReviewWord{ 2, fixture.wordId(2, QStringLiteral("deve1oped"), 1) }));

    // The only stop of the scope is its own successor
    OCRFindFixture::type(part->getFindField(), QStringLiteral("pilot"));
    QVERIFY(part->findNext());
    QVERIFY(waitForSearch(part));
    QCOMPARE(fixture.getCursor()->getCurrentWord(), (PDFOCRReviewWord{ 18, fixture.wordId(18, QStringLiteral("pilot")) }));
    QVERIFY(part->findNext());
    QCOMPARE(fixture.getCursor()->getCurrentWord(), (PDFOCRReviewWord{ 18, fixture.wordId(18, QStringLiteral("pilot")) }));
    QVERIFY2(part->getInfoLabel()->text().startsWith(QStringLiteral("Found on page 19, word 3 of the line “since the pilot has…”. ")), qPrintable(part->getInfoLabel()->text()));
}

void AppToolOcrFindTest::oneStopPerWord()
{
    OCRFindFixture fixture(3);
    QVERIFY(fixture.setResult(0, { QStringLiteral("aa aaaa x"), QStringLiteral("market deve1oped market") }));
    PDFAppOcrFindPart* part = fixture.createPart();

    // "aa" is three times in two words: three occurrences, two stops
    OCRFindFixture::type(part->getFindField(), QStringLiteral("aa"));
    const std::vector<PDFAppOcrFindStop> stops = part->getStops(0);
    QCOMPARE(stops.size(), size_t(2));
    QCOMPARE(stops[0].wordId, fixture.wordId(0, QStringLiteral("aa")));
    QCOMPARE(stops[0].wordIndex, 0);
    QCOMPARE(stops[1].wordId, fixture.wordId(0, QStringLiteral("aaaa")));
    QCOMPARE(stops[1].wordIndex, 1);
    QVERIFY(part->findNext());
    QCOMPARE(fixture.currentText(), QStringLiteral("aa"));
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("Found on page 1, word 1 of the line “aa aaaa x”. 3 occurrences on this page."));
    QVERIFY(part->findNext());
    QCOMPARE(fixture.currentText(), QStringLiteral("aaaa"));
    QVERIFY(part->findNext());
    QCOMPARE(fixture.currentText(), QStringLiteral("aa"));

    // A phrase over two words is shown by its first word (coordinator's decision 2)
    OCRFindFixture::type(part->getFindField(), QStringLiteral("market deve1oped"));
    QVERIFY(part->findNext());
    QCOMPARE(fixture.getCursor()->getCurrentWord(), (PDFOCRReviewWord{ 0, fixture.wordId(0, QStringLiteral("market"), 1) }));
    QVERIFY2(part->getInfoLabel()->text().startsWith(QStringLiteral("Found on page 1, word 1 of the line “market deve1oped market”. ")), qPrintable(part->getInfoLabel()->text()));

    // A word marked Not text is no word of the line for the search and for the count of the words
    QVERIFY(fixture.getSession()->setWordReviewState(0, fixture.wordId(0, QStringLiteral("market"), 1), PDFOCRReviewState::Discarded));
    OCRFindFixture::type(part->getFindField(), QStringLiteral("market"));
    QVERIFY(part->findNext());
    QCOMPARE(fixture.getCursor()->getCurrentWord(), (PDFOCRReviewWord{ 0, fixture.wordId(0, QStringLiteral("market"), 2) }));
    QVERIFY2(part->getInfoLabel()->text().startsWith(QStringLiteral("Found on page 1, word 2 of the line “deve1oped market”. ")), qPrintable(part->getInfoLabel()->text()));
}

void AppToolOcrFindTest::optionsAreTheSessionsMatching()
{
    OCRFindFixture fixture(3);
    QVERIFY(fixture.setResult(0, { QStringLiteral("Market market develop developed Market develop") }));
    fixture.host->show();
    PDFAppOcrFindPart* part = fixture.createPart();

    // Case insensitive: all three; case sensitive: the two capital ones
    OCRFindFixture::type(part->getFindField(), QStringLiteral("Market"));
    QVERIFY(part->findNext());
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("Found on page 1, word 1 of the line “Market market develop…”. 3 occurrences on this page."));
    QVERIFY(part->findNext());
    QCOMPARE(fixture.getCursor()->getCurrentWord(), (PDFOCRReviewWord{ 0, fixture.wordId(0, QStringLiteral("market")) }));
    part->getCaseSensitiveBox()->click();
    QVERIFY(fixture.getState()->getSessionData<PDFAppOcrFindSessionData>().isCaseSensitive);
    QVERIFY(part->getInfoLabel()->isHidden());
    QVERIFY(part->findNext());
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("Found on page 1, word 5 of the line “Market market develop…”. 2 occurrences on this page."));
    QCOMPARE(fixture.getCursor()->getCurrentWord(), (PDFOCRReviewWord{ 0, fixture.wordId(0, QStringLiteral("Market"), 2) }));
    part->getCaseSensitiveBox()->click();

    // Whole words: "develop" is no more in "developed"
    OCRFindFixture::type(part->getFindField(), QStringLiteral("develop"));
    fixture.getCursor()->clearCurrentWord();
    QVERIFY(part->findNext());
    QVERIFY(part->findNext());
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("Found on page 1, word 4 of the line “Market market develop…”. 3 occurrences on this page."));
    QCOMPARE(fixture.currentText(), QStringLiteral("developed"));
    part->getWholeWordsBox()->click();
    QVERIFY(fixture.getState()->getSessionData<PDFAppOcrFindSessionData>().isWholeWords);
    QVERIFY(part->findNext());
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("Found on page 1, word 6 of the line “Market market develop…”. 2 occurrences on this page."));
    QVERIFY(part->findNext());
    QCOMPARE(fixture.getCursor()->getCurrentWord(), (PDFOCRReviewWord{ 0, fixture.wordId(0, QStringLiteral("develop"), 1) }));
}

void AppToolOcrFindTest::nothingFound()
{
    OCRFindFixture fixture(24);
    fixture.setFramePages();
    fixture.workspace->setCurrentPage(2);
    PDFAppOcrFindPart* part = fixture.createPart();
    QVERIFY(fixture.getCursor()->setCurrentWord(2, fixture.wordId(2, QStringLiteral("market"))));
    const PDFOCRReviewWord current = fixture.getCursor()->getCurrentWord();

    // The cursor stays where it is
    OCRFindFixture::type(part->getFindField(), QStringLiteral("xyz"));
    QVERIFY(part->findNext());
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("“xyz” was not found on the current page."));
    QCOMPARE(part->getStatusText(), QStringLiteral("“xyz” was not found"));
    QCOMPARE(fixture.getCursor()->getCurrentWord(), current);

    fixture.chooseScope(PDFAppOcrFindScope::CheckedPages);
    QVERIFY(part->findNext());
    QVERIFY(waitForSearch(part));
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("“xyz” was not found on the checked pages."));
    fixture.chooseScope(PDFAppOcrFindScope::AllResults);
    QVERIFY(part->findNext());
    QVERIFY(waitForSearch(part));
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("“xyz” was not found in the recognized text."));
    QCOMPARE(fixture.getCursor()->getCurrentWord(), current);

    // A scope without a page of the review
    fixture.chooseScope(PDFAppOcrFindScope::CurrentPage);
    fixture.workspace->setCurrentPage(0);
    QVERIFY(part->findNext());
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("The current page has no recognized text to search."));
    fixture.getState()->setCheckedPages({ 0, 1 });
    fixture.chooseScope(PDFAppOcrFindScope::CheckedPages);
    QVERIFY(part->findNext());
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("No checked page has recognized text to search."));
    QCOMPARE(fixture.getCursor()->getCurrentWord(), current);
}

void AppToolOcrFindTest::enterFindsNext()
{
    OCRFindFixture fixture(24);
    fixture.setFramePages();
    fixture.workspace->setCurrentPage(7);
    PDFAppOcrFindPart* part = fixture.createPart();
    fixture.host->show();

    // The note of frame 83: Enter in Find finds the next occurrence
    QTest::keyClicks(part->getFindField(), QStringLiteral("market"));
    QTest::keyClick(part->getFindField(), Qt::Key_Return);
    QCOMPARE(fixture.getCursor()->getCurrentWord(), (PDFOCRReviewWord{ 7, fixture.wordId(7, QStringLiteral("market")) }));
}

void AppToolOcrFindTest::hitOnAPendingPage()
{
    OCRFindFixture fixture(24);
    fixture.setFramePages();
    PDFAppOcrFindPart* part = fixture.createPart();
    fixture.chooseScope(PDFAppOcrFindScope::AllResults);
    OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));
    OCRFindFixture::type(part->getReplaceField(), QStringLiteral("developed"));

    // A new version of the document with the same pages: every result waits for its fingerprint
    // (Pending) - it is a page of the review, its hits are shown
    QVERIFY(fixture.workspace->setDocument(OCRFindFixture::createDocument(24), 2, QString(), PDFDocumentToolRenderContext()));
    QCOMPARE(fixture.getState()->getResultMatch(2), PDFOCRDocumentState::ResultMatch::Pending);
    fixture.workspace->setCurrentPage(0);
    QVERIFY(part->findNext());
    QVERIFY(waitForSearch(part));
    QCOMPARE(fixture.getCursor()->getCurrentWord(), (PDFOCRReviewWord{ 2, fixture.wordId(2, QStringLiteral("deve1oped"), 1) }));

    // ... but never replaced: no dialog, the reasons of the guard
    QVERIFY(part->replaceAll());
    QVERIFY(waitForSearch(part));
    QVERIFY(!part->getReplaceDialog());
    const QString pending3 = PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::Pending, 2);
    const QString pending8 = PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::Pending, 7);
    const QString pending12 = PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::Pending, 11);
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("Nothing was replaced. %1 %2 %3 5 pages with an occurrence are left out.").arg(pending3, pending8, pending12));
    QCOMPARE(part->getStatusText(), QStringLiteral("Nothing was replaced"));
    QCOMPARE(fixture.pageText(2).count(QStringLiteral("deve1oped")), qsizetype(2));

    // The page pass delivers the fingerprint of page 12: only its occurrences are replaced
    QVERIFY(fixture.getState()->setPageFingerprint(fixture.getState()->getRevision(), 11, PDFOCRPagePreparer::computePageFingerprint(fixture.document.data(), 11)));
    QCOMPARE(fixture.getState()->getResultMatch(11), PDFOCRDocumentState::ResultMatch::Matching);
    QVERIFY(part->replaceAll());
    QVERIFY(waitForSearch(part));
    QPointer<PDFAppDocumentChoiceDialog> dialog = part->getReplaceDialog();
    QVERIFY(dialog);
    QCOMPARE(dialog->findChildren<QWidget*>(QStringLiteral("ocrFindOccurrence")).size(), qsizetype(2));
    dialog->getChoiceButton(PDFAppDocumentChoice::Save)->click();
    QVERIFY(waitForSearch(part));
    QCOMPARE(fixture.pageText(11), QStringLiteral("the tools developed in-house by the team and the plan developed by the partners"));
    QCOMPARE(fixture.pageText(2).count(QStringLiteral("deve1oped")), qsizetype(2));
}

// -------------------------------------------------------------------------
// The search page by page
// -------------------------------------------------------------------------

void AppToolOcrFindTest::largeSearchRunsFromTheEventLoop()
{
    // 2 000 pages of 25 words: 50 000 words, the needle on the last page only
    const int pageCount = 2000;
    OCRFindFixture fixture(pageCount);
    for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        const QString line = QStringLiteral("alpha beta gamma delta epsilon");
        QVERIFY(fixture.setResult(pageIndex, { line, line, line, line, pageIndex == pageCount - 1 ? QStringLiteral("alpha beta needle delta epsilon") : line }));
    }
    fixture.workspace->setCurrentPage(0);
    PDFAppOcrFindPart* part = fixture.createPart();
    fixture.chooseScope(PDFAppOcrFindScope::AllResults);
    OCRFindFixture::type(part->getFindField(), QStringLiteral("needle"));

    // The click returns at once: nothing is counted yet, the cursor has not moved
    PDFAppOcrFindCounter* counter = part->getCounter();
    QVERIFY(part->findNext());
    QVERIFY(part->isSearching());
    QCOMPARE(counter->getCountedPageCount(), qint64(0));
    QVERIFY(!fixture.getCursor()->hasCurrentWord());
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("Searching… 0 of 2,000 pages"));

    // One turn of the event loop counts the pages of 20 000 words: 800 pages
    QCoreApplication::processEvents();
    QCOMPARE(counter->getTurnCount(), qint64(1));
    QCOMPARE(counter->getCountedPageCount(), qint64(PDFAppOcrFindCounter::WORDS_PER_TURN / 25));
    QVERIFY(part->isSearching());
    QVERIFY(!fixture.getCursor()->hasCurrentWord());
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("Searching… 800 of 2,000 pages"));

    // The rest in two more turns; then the hit
    QVERIFY(waitForSearch(part));
    QCOMPARE(counter->getTurnCount(), qint64(3));
    QCOMPARE(counter->getCountedPageCount(), qint64(pageCount));
    QCOMPARE(fixture.getCursor()->getCurrentWord(), (PDFOCRReviewWord{ pageCount - 1, fixture.wordId(pageCount - 1, QStringLiteral("needle")) }));
    QVERIFY2(part->getInfoLabel()->text().startsWith(QStringLiteral("Found on page 2,000, word 3 of the line “alpha beta needle delta…”. ")), qPrintable(part->getInfoLabel()->text()));
}

void AppToolOcrFindTest::searchCanceled()
{
    const int pageCount = 2000;
    OCRFindFixture fixture(pageCount);
    for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        const QString line = QStringLiteral("alpha beta gamma delta epsilon");
        QVERIFY(fixture.setResult(pageIndex, { line, line, line, line, line }));
    }
    fixture.workspace->setCurrentPage(0);
    PDFAppOcrFindPart* part = fixture.createPart();
    fixture.chooseScope(PDFAppOcrFindScope::AllResults);
    OCRFindFixture::type(part->getFindField(), QStringLiteral("gamma"));
    PDFAppOcrFindCounter* counter = part->getCounter();

    // A new request (another text) ends the waiting Find Next: it never shows a hit
    QVERIFY(part->findNext());
    QCoreApplication::processEvents();
    QVERIFY(part->isSearching());
    OCRFindFixture::type(part->getFindField(), QStringLiteral("delta"));
    QVERIFY(!part->isSearching());
    QVERIFY(!counter->isRunning());
    const qint64 turns = counter->getTurnCount();
    AppDocumentFixture::settle();
    QCOMPARE(counter->getTurnCount(), turns);
    QVERIFY(!fixture.getCursor()->hasCurrentWord());
    QVERIFY(part->getInfoLabel()->isHidden());

    // Another scope ends it too
    QVERIFY(part->findNext());
    QVERIFY(part->isSearching());
    fixture.chooseScope(PDFAppOcrFindScope::CheckedPages);
    QVERIFY(!part->isSearching());
    AppDocumentFixture::settle();
    QVERIFY(!fixture.getCursor()->hasCurrentWord());

    // A new revision ends it
    fixture.chooseScope(PDFAppOcrFindScope::AllResults);
    QVERIFY(part->findNext());
    QCoreApplication::processEvents();
    QVERIFY(part->isSearching());
    QVERIFY(fixture.workspace->setDocument(OCRFindFixture::createDocument(pageCount), 2, QString(), PDFDocumentToolRenderContext()));
    QVERIFY(!part->isSearching());
    AppDocumentFixture::settle();
    QVERIFY(!fixture.getCursor()->hasCurrentWord());
    QVERIFY(part->getInfoLabel()->isHidden());

    // The retire of the part ends it: nothing of it runs from the event loop
    QVERIFY(part->findNext());
    QVERIFY(part->isSearching());
    QPointer<PDFAppOcrFindPart> watched = part;
    QPointer<PDFAppOcrFindCounter> watchedCounter = counter;
    PDFDeferredDeletion::retire(part);
    AppDocumentFixture::settle();
    QVERIFY(!watched);
    QVERIFY(!watchedCounter);
    QVERIFY(!fixture.getCursor()->hasCurrentWord());
}

void AppToolOcrFindTest::numbersKeptPerPage()
{
    OCRFindFixture fixture(24);
    fixture.setFramePages();
    fixture.workspace->setCurrentPage(2);
    PDFAppOcrFindPart* part = fixture.createPart();
    fixture.chooseScope(PDFAppOcrFindScope::AllResults);
    OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));
    PDFAppOcrFindCounter* counter = part->getCounter();

    // The first Find Next counts the six pages of the review once
    QVERIFY(part->findNext());
    QVERIFY(waitForSearch(part));
    QCOMPARE(counter->getCountedPageCount(), qint64(6));
    QCOMPARE(counter->getCount(2), 2);
    QCOMPARE(counter->getCount(4), 0);

    // The next ones count nothing and run at once
    QVERIFY(part->findNext());
    QVERIFY(!part->isSearching());
    QCOMPARE(counter->getCountedPageCount(), qint64(6));

    // An edit of one page: only that page is counted again (at once, one page)
    QVERIFY(fixture.getSession()->setWordText(7, fixture.wordId(7, QStringLiteral("deve1oped")), QStringLiteral("developed")));
    QCOMPARE(counter->getCount(7), -1);
    QVERIFY(part->findNext());
    QVERIFY(!part->isSearching());
    QCOMPARE(counter->getCountedPageCount(), qint64(7));
    QCOMPARE(counter->getCount(7), 0);
    QCOMPARE(part->getInfoLabel()->text().right(QStringLiteral("6 occurrences on 4 pages.").size()), QStringLiteral("6 occurrences on 4 pages."));

    // Another text forgets every number
    OCRFindFixture::type(part->getFindField(), QStringLiteral("the"));
    QCOMPARE(counter->getCount(2), -1);
}

// -------------------------------------------------------------------------
// Replace All
// -------------------------------------------------------------------------

void AppToolOcrFindTest::replaceAllDialog()
{
    OCRFindFixture fixture(24);
    fixture.setFramePages();
    fixture.workspace->setCurrentPage(2);
    PDFAppOcrFindPart* part = fixture.createPart();
    fixture.host->show();
    fixture.chooseScope(PDFAppOcrFindScope::CheckedPages);
    OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));
    OCRFindFixture::type(part->getReplaceField(), QStringLiteral("developed"));

    // Frame 85: the dialog with the count, the text and the rows page + context
    part->getReplaceAllButton()->click();
    QVERIFY(waitForSearch(part));
    QPointer<PDFAppDocumentChoiceDialog> dialog = part->getReplaceDialog();
    QVERIFY(dialog);
    QVERIFY(dialog->isVisible());
    QVERIFY(hasText(dialog, QStringLiteral("Replace 7 occurrences of “deve1oped” with “developed” on 5 pages?")));
    QVERIFY(hasText(dialog, QStringLiteral("The replacement changes only the invisible text, not the scanned image. The whole replacement can be undone in a single step.")));
    const QList<QWidget*> rows = dialog->findChildren<QWidget*>(QStringLiteral("ocrFindOccurrence"));
    QCOMPARE(rows.size(), qsizetype(7));
    QStringList pages;
    for (const QWidget* row : rows)
    {
        pages << row->findChild<PDFLabel*>(QStringLiteral("ocrFindOccurrencePage"))->text();
    }
    QCOMPARE(pages, QStringList({ QStringLiteral("Page 3"), QStringLiteral("Page 3"), QStringLiteral("Page 8"), QStringLiteral("Page 12"), QStringLiteral("Page 12"), QStringLiteral("Page 19"), QStringLiteral("Page 23") }));
    QCOMPARE(rows.front()->findChild<PDFLabel*>(QStringLiteral("ocrFindOccurrenceContext"))->text(), QStringLiteral("…how the market deve1oped during the reporting period…"));
    QVERIFY(!dialog->findChild<QWidget*>(QStringLiteral("ocrFindMoreOccurrences")));
    QVERIFY(!dialog->findChild<QWidget*>(QStringLiteral("ocrFindLeftOut")));
    QCOMPARE(dialog->getChoiceButton(PDFAppDocumentChoice::Save)->text(), QStringLiteral("Replace All"));
    QCOMPARE(dialog->getChoiceButton(PDFAppDocumentChoice::Cancel)->text(), QStringLiteral("Cancel"));

    // Replace All: ONE undo step over the five pages
    const bool couldUndo = fixture.getSession()->canUndo();
    QVERIFY(!couldUndo);
    dialog->getChoiceButton(PDFAppDocumentChoice::Save)->click();
    QVERIFY(waitForSearch(part));
    QVERIFY(!part->getReplaceDialog());
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("7 occurrences replaced on 5 pages."));
    QCOMPARE(part->getStatusText(), QStringLiteral("7 occurrences replaced"));
    QCOMPARE(fixture.pageText(7), QStringLiteral("in a market that developed slowly in 2025"));
    QCOMPARE(fixture.getSession()->getUndoPages(), std::vector<PDFInteger>({ 2, 7, 11, 18, 22 }));
    fixture.getSession()->undo();
    QVERIFY(!fixture.getSession()->canUndo());
    QCOMPARE(fixture.pageText(7), QStringLiteral("in a market that deve1oped slowly in 2025"));
    QCOMPARE(fixture.pageText(22), QStringLiteral("the newly deve1oped services for the public sector"));
}

void AppToolOcrFindTest::replaceAllCountedAgain()
{
    OCRFindFixture fixture(24);
    fixture.setFramePages();
    fixture.workspace->setCurrentPage(2);
    PDFAppOcrFindPart* part = fixture.createPart();
    fixture.host->show();
    fixture.chooseScope(PDFAppOcrFindScope::CheckedPages);
    OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));
    OCRFindFixture::type(part->getReplaceField(), QStringLiteral("developed"));
    QVERIFY(part->replaceAll());
    QVERIFY(waitForSearch(part));
    QPointer<PDFAppDocumentChoiceDialog> dialog = part->getReplaceDialog();
    QVERIFY(dialog);

    // While the dialog is open: page 8 is corrected by hand, pages 19 and 23 go into a run
    QVERIFY(fixture.getSession()->setWordText(7, fixture.wordId(7, QStringLiteral("deve1oped")), QStringLiteral("evolved")));
    QVERIFY(fixture.getState()->setActivity(PDFOCRActivity::Recognizing));
    QVERIFY(fixture.getState()->setPagesInWork(fixture.getState()->getRevision(), { 18, 22 }));

    // The answer replaces on the pages of the dialog that may be edited now: four occurrences on pages 3 and 12; 19 and
    // 23 left out with their reason; the number differs from the dialog's seven - the line says it was counted again
    // (R11b-6, the rule of this row since FX11a)
    dialog->getChoiceButton(PDFAppDocumentChoice::Save)->click();
    QVERIFY(waitForSearch(part));
    const QString inWork19 = PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::InWork, 18);
    const QString inWork23 = PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::InWork, 22);
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("4 occurrences replaced on 2 pages. %1 %2 %3 2 pages with an occurrence are left out.").arg(PDFAppOcrFindPart::getRecountedText(), inWork19, inWork23));
    QCOMPARE(fixture.getSession()->getUndoPages(), std::vector<PDFInteger>({ 2, 11 }));
    QCOMPARE(fixture.pageText(7), QStringLiteral("in a market that evolved slowly in 2025"));
    QCOMPARE(fixture.pageText(18), QStringLiteral("since the pilot has deve1oped into a product"));
    QCOMPARE(fixture.pageText(11), QStringLiteral("the tools developed in-house by the team and the plan developed by the partners"));

    // The dialog says the pages left out when it opens: page 19 is done, page 23 still in work
    QVERIFY(fixture.getState()->setPagesInWork(fixture.getState()->getRevision(), { 22 }));
    QVERIFY(part->replaceAll());
    QVERIFY(waitForSearch(part));
    dialog = part->getReplaceDialog();
    QVERIFY(dialog);
    const QList<QWidget*> rows = dialog->findChildren<QWidget*>(QStringLiteral("ocrFindOccurrence"));
    QCOMPARE(rows.size(), qsizetype(1));
    QCOMPARE(rows.front()->findChild<PDFLabel*>(QStringLiteral("ocrFindOccurrencePage"))->text(), QStringLiteral("Page 19"));
    const QList<PDFLabel*> reasons = dialog->findChildren<PDFLabel*>(QStringLiteral("ocrFindLeftOutReason"));
    QCOMPARE(reasons.size(), qsizetype(1));
    QCOMPARE(reasons.front()->text(), inWork23);
    QVERIFY(dialog->findChild<PDFLabel*>(QStringLiteral("ocrFindLeftOutCount")));
    dialog->getChoiceButton(PDFAppDocumentChoice::Cancel)->click();
    AppDocumentFixture::settle();
    QCOMPARE(fixture.getSession()->getUndoPages(), std::vector<PDFInteger>({ 2, 11 }));
}

void AppToolOcrFindTest::replaceAllCountedAgainWhileRunning()
{
    // The dialog is answered and the replacement runs; a word of a page with an occurrence is corrected before its result
    // is taken over (R14b-2). The line says what is true here too: the pages changed meanwhile - not "after the dialog
    // was opened". Three pages were announced, two are replaced
    OCRFindFixture fixture(3);
    QVERIFY(startReplace(fixture, 3));
    PDFAppOcrFindPart* part = fixture.part;
    QVERIFY(fixture.getSession()->setWordText(1, fixture.wordId(1, QStringLiteral("deve1oped")), QStringLiteral("evolved")));
    QVERIFY(part->isReplacing());
    QVERIFY(waitForSearch(part));
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("2 occurrences replaced on 2 pages. Some pages changed meanwhile: the occurrences were counted again."));
    QCOMPARE(fixture.pageText(0), QStringLiteral("a developed page"));
    QCOMPARE(fixture.pageText(1), QStringLiteral("a evolved page"));
    QCOMPARE(fixture.pageText(2), QStringLiteral("a developed page"));
}

void AppToolOcrFindTest::replaceAllRowsBounded()
{
    OCRFindFixture fixture(3);
    QStringList lines;
    for (int i = 0; i < 20; ++i)
    {
        lines << QStringLiteral("word %1 deve1oped here").arg(i + 1);
    }
    QVERIFY(fixture.setResult(0, lines));
    QVERIFY(fixture.setResult(1, { QStringLiteral("deve1oped again") }));
    fixture.workspace->setCurrentPage(0);
    PDFAppOcrFindPart* part = fixture.createPart();
    fixture.host->show();
    fixture.chooseScope(PDFAppOcrFindScope::AllResults);
    OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));

    // 21 occurrences: 15 rows and the row of the rest
    QVERIFY(part->replaceAll());
    QVERIFY(waitForSearch(part));
    PDFAppDocumentChoiceDialog* dialog = part->getReplaceDialog();
    QVERIFY(dialog);
    const QList<QWidget*> rows = dialog->findChildren<QWidget*>(QStringLiteral("ocrFindOccurrence"));
    QCOMPARE(rows.size(), qsizetype(PDFAppOcrFindPart::MAXIMUM_ROWS));
    QCOMPARE(rows.back()->findChild<PDFLabel*>(QStringLiteral("ocrFindOccurrenceContext"))->text(), QStringLiteral("word 15 deve1oped here"));
    const PDFLabel* more = dialog->findChild<PDFLabel*>(QStringLiteral("ocrFindMoreOccurrences"));
    QVERIFY(more);
    QCOMPARE(more->text(), QStringLiteral("… and 6 more occurrences"));

    // An empty replacement marks the words Not text (the rule of the session), one step
    dialog->getChoiceButton(PDFAppDocumentChoice::Save)->click();
    QVERIFY(waitForSearch(part));
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("21 occurrences replaced on 2 pages."));
    const PDFOCRWord* word = fixture.getSession()->getPage(1)->findWord(fixture.wordId(1, QStringLiteral("deve1oped")));
    QCOMPARE(word->reviewState, PDFOCRReviewState::Discarded);
}

void AppToolOcrFindTest::replaceAllWithoutAnEditablePage()
{
    OCRFindFixture fixture(24);
    fixture.setFramePages();
    fixture.workspace->setCurrentPage(2);
    PDFAppOcrFindPart* part = fixture.createPart();
    fixture.chooseScope(PDFAppOcrFindScope::CheckedPages);
    OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));

    // The text layer is being written: every page is refused with ONE reason, no dialog
    QVERIFY(fixture.getState()->setActivity(PDFOCRActivity::Applying));
    QVERIFY(part->replaceAll());
    QVERIFY(waitForSearch(part));
    QVERIFY(!part->getReplaceDialog());
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("Nothing was replaced. %1 5 pages with an occurrence are left out.")
                                               .arg(PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::Applying, 2)));
    QVERIFY(!fixture.getSession()->canUndo());

    // Find Next still shows the hits (the review)
    QVERIFY(part->findNext());
    QCOMPARE(fixture.currentText(), QStringLiteral("deve1oped"));
    QVERIFY(fixture.getState()->setActivity(PDFOCRActivity::None));

    // No occurrence at all: not found, no dialog
    OCRFindFixture::type(part->getFindField(), QStringLiteral("xyz"));
    QVERIFY(part->replaceAll());
    QVERIFY(waitForSearch(part));
    QVERIFY(!part->getReplaceDialog());
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("“xyz” was not found on the checked pages."));
}

void AppToolOcrFindTest::replaceAllCanceled()
{
    OCRFindFixture fixture(24);
    fixture.setFramePages();
    fixture.workspace->setCurrentPage(2);
    PDFAppOcrFindPart* part = fixture.createPart();
    fixture.host->show();
    OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));
    OCRFindFixture::type(part->getReplaceField(), QStringLiteral("developed"));

    // Cancel and Escape change nothing
    QVERIFY(part->replaceAll());
    QPointer<PDFAppDocumentChoiceDialog> dialog = part->getReplaceDialog();
    QVERIFY(dialog);
    QCOMPARE(dialog->findChildren<QWidget*>(QStringLiteral("ocrFindOccurrence")).size(), qsizetype(2));
    dialog->getChoiceButton(PDFAppDocumentChoice::Cancel)->click();
    AppDocumentFixture::settle();
    QVERIFY(!dialog);
    QVERIFY(!part->getReplaceDialog());
    QVERIFY(!fixture.getSession()->canUndo());

    QVERIFY(part->replaceAll());
    dialog = part->getReplaceDialog();
    QVERIFY(dialog);
    QTest::keyClick(dialog, Qt::Key_Escape);
    AppDocumentFixture::settle();
    QVERIFY(!dialog);
    QVERIFY(!fixture.getSession()->canUndo());
    QCOMPARE(fixture.pageText(2).count(QStringLiteral("deve1oped")), qsizetype(2));
}

// -------------------------------------------------------------------------
// The rest
// -------------------------------------------------------------------------

void AppToolOcrFindTest::contextAndLineStart()
{
    // The start of a line: whole words of at most 24 characters
    QCOMPARE(PDFAppOcrFindPart::getLineStart(QStringLiteral("This chapter summarizes how the market")), QStringLiteral("This chapter summarizes…"));
    QCOMPARE(PDFAppOcrFindPart::getLineStart(QStringLiteral("short line")), QStringLiteral("short line"));
    QCOMPARE(PDFAppOcrFindPart::getLineStart(QStringLiteral("exactly twenty-four char")), QStringLiteral("exactly twenty-four char"));
    QCOMPARE(PDFAppOcrFindPart::getLineStart(QStringLiteral("Antidisestablishmentarianisms rule")), QStringLiteral("Antidisestablishmentaria…"));

    // The context of a hit: 20 characters before, 28 after, cut at whole words (frame 85, first row)
    const QString line = QStringLiteral("This chapter summarizes how the market deve1oped during the reporting period and how the individual");
    QCOMPARE(PDFAppOcrFindPart::getContext(line, 39, 9), QStringLiteral("…how the market deve1oped during the reporting period…"));
    QCOMPARE(PDFAppOcrFindPart::getContext(QStringLiteral("in a market that deve1oped slowly"), 17, 9), QStringLiteral("in a market that deve1oped slowly"));
    QCOMPARE(PDFAppOcrFindPart::getContext(line, 0, 4), QStringLiteral("This chapter summarizes how the…"));

    // The window ends inside "region": the context ends before it
    const QString second = QStringLiteral("while the northern region deve1oped faster than the southern region of the country");
    QCOMPARE(PDFAppOcrFindPart::getContext(second, 26, 9), QStringLiteral("…the northern region deve1oped faster than the southern…"));

    // A hit inside a long word: nothing of a word cut in half
    QCOMPARE(PDFAppOcrFindPart::getContext(QStringLiteral("xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxneedle"), 40, 6), QStringLiteral("…needle"));

    // The line as the search sees it: Not text is skipped, the offsets of the words
    PDFOCRLine ocrLine;
    for (const QString& text : { QStringLiteral("one"), QStringLiteral("two"), QStringLiteral("three") })
    {
        PDFOCRWord word;
        word.id = int(ocrLine.words.size()) + 1;
        word.text = text;
        ocrLine.words.push_back(word);
    }
    ocrLine.words[1].reviewState = PDFOCRReviewState::Discarded;
    std::map<int, int> offsets;
    QCOMPARE(PDFAppOcrFindPart::getLineText(ocrLine, &offsets), QStringLiteral("one three"));
    QCOMPARE(offsets, (std::map<int, int>{ { 1, 0 }, { 3, 4 } }));
}

void AppToolOcrFindTest::copyPermission()
{
    OCRFindFixture fixture(24);

    // A document which does not allow copying its content (decision D)
    PDFOCRDocumentFacts facts = PDFOCRDocumentFacts::create(fixture.document.data(), QString());
    facts.canCopyContent = false;
    PDFOCRRevisionSettings settings;
    settings.document = fixture.document;
    fixture.getState()->setRevision(PDFOCRRevisionEnvironment::create(settings), facts);
    fixture.setFramePages();
    QCOMPARE(PDFOCRReviewEdits(fixture.getState()).getCopyTextGuard().status, PDFOCRPartStatus::Refused);
    fixture.workspace->setCurrentPage(2);
    PDFAppOcrFindPart* part = fixture.createPart();
    fixture.host->show();
    OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));

    // The info line shows the text of the line (it is the review), but none of it can leave
    QVERIFY(part->findNext());
    QVERIFY(part->getInfoLabel()->text().contains(QStringLiteral("This chapter summarizes")));
    QCOMPARE(part->getInfoLabel()->textInteractionFlags(), Qt::TextInteractionFlags(Qt::NoTextInteraction));
    QCOMPARE(part->getInfoLabel()->contextMenuPolicy(), Qt::NoContextMenu);

    // The rows of the dialog and the reasons the same
    QVERIFY(part->replaceAll());
    PDFAppDocumentChoiceDialog* dialog = part->getReplaceDialog();
    QVERIFY(dialog);
    const QList<PDFLabel*> labels = dialog->findChild<QWidget*>(QStringLiteral("ocrFindOccurrences"))->findChildren<PDFLabel*>();
    QCOMPARE(labels.size(), qsizetype(4));
    for (const PDFLabel* label : labels)
    {
        QCOMPARE(label->textInteractionFlags(), Qt::TextInteractionFlags(Qt::NoTextInteraction));
        QCOMPARE(label->contextMenuPolicy(), Qt::NoContextMenu);
    }
    dialog->getChoiceButton(PDFAppDocumentChoice::Cancel)->click();
}

void AppToolOcrFindTest::sessionDataRestored()
{
    OCRFindFixture fixture(24);
    fixture.setFramePages();
    fixture.workspace->setCurrentPage(2);
    QPointer<PDFAppOcrFindPart> part = fixture.createPart();

    // The user's search
    OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));
    OCRFindFixture::type(part->getReplaceField(), QStringLiteral("developed"));
    part->getCaseSensitiveBox()->click();
    part->getWholeWordsBox()->click();
    fixture.chooseScope(PDFAppOcrFindScope::CheckedPages);
    QVERIFY(part->findNext());
    QVERIFY(waitForSearch(part));
    const QString info = part->getInfoLabel()->text();
    QCOMPARE(info, QStringLiteral("Found on page 3, word 7 of the line “This chapter summarizes…”. 7 occurrences on 5 pages."));

    const PDFAppOcrFindSessionData& data = fixture.getState()->getSessionData<PDFAppOcrFindSessionData>();
    QCOMPARE(data.findText, QStringLiteral("deve1oped"));
    QCOMPARE(data.replaceText, QStringLiteral("developed"));
    QVERIFY(data.isCaseSensitive);
    QVERIFY(data.isWholeWords);
    QCOMPARE(data.scope, PDFAppOcrFindScope::CheckedPages);
    QCOMPARE(data.lastHit, (PDFOCRReviewWord{ 2, fixture.wordId(2, QStringLiteral("deve1oped")) }));

    // The panel built again (a change of the language): the new part shows the same search
    PDFDeferredDeletion::retire(part);
    AppDocumentFixture::settle();
    QVERIFY(!part);
    delete fixture.page.data();
    fixture.page = new QWidget(fixture.host.get());
    new QVBoxLayout(fixture.page);
    PDFAppOcrFindPart* rebuilt = fixture.createPart();
    QCOMPARE(rebuilt->getFindField()->text(), QStringLiteral("deve1oped"));
    QCOMPARE(rebuilt->getReplaceField()->text(), QStringLiteral("developed"));
    QVERIFY(rebuilt->getCaseSensitiveBox()->isChecked());
    QVERIFY(rebuilt->getWholeWordsBox()->isChecked());
    QCOMPARE(rebuilt->getScopeBox()->getValue(-1), int(PDFAppOcrFindScope::CheckedPages));
    QCOMPARE(rebuilt->getInfoLabel()->text(), info);
    QVERIFY(rebuilt->getFindNextButton()->isEnabled());

    // It goes on from the cursor
    QVERIFY(rebuilt->findNext());
    QVERIFY(waitForSearch(rebuilt));
    QCOMPARE(fixture.getCursor()->getCurrentWord(), (PDFOCRReviewWord{ 2, fixture.wordId(2, QStringLiteral("deve1oped"), 2) }));
}

void AppToolOcrFindTest::contribution()
{
    OCRFindFixture fixture(24);
    fixture.setFramePages();

    // registerPart: one tool contribution
    PDFAppOcrContributions::clear();
    PDFAppOcrFindPart::registerPart();
    QCOMPARE(PDFAppOcrContributions::getTools().size(), size_t(1));

    // attach puts the part into the page of the tab Find, once
    PDFAppOcrToolParts parts;
    parts.workspace = fixture.workspace.get();
    parts.findPage = fixture.page;
    PDFAppOcrContributions::attachTool(parts);
    PDFAppOcrFindPart* part = PDFAppOcrFindContribution::getPart(fixture.page);
    QVERIFY(part);
    QCOMPARE(part->parentWidget(), fixture.page.data());
    QCOMPARE(fixture.page->layout()->indexOf(part), 0);
    PDFAppOcrContributions::attachTool(parts);
    QCOMPARE(fixture.page->findChildren<PDFAppOcrFindPart*>().size(), qsizetype(1));

    // Without the page of the tab nothing
    PDFAppOcrToolParts noPage;
    noPage.workspace = fixture.workspace.get();
    PDFAppOcrContributions::attachTool(noPage);
    QVERIFY(!PDFAppOcrFindContribution::createPart(noPage));

    // attachPanel: the part in the new page
    OCRFindFixture::type(part->getFindField(), QStringLiteral("market"));
    QWidget* newPage = new QWidget(fixture.host.get());
    new QVBoxLayout(newPage);
    parts.findPage = newPage;
    PDFAppOcrContributions::attachPanel(parts);
    PDFAppOcrFindPart* newPart = PDFAppOcrFindContribution::getPart(newPage);
    QVERIFY(newPart);
    QVERIFY(newPart != part);
    QCOMPARE(newPart->getFindField()->text(), QStringLiteral("market"));

    // The entry of Ctrl+F: the field with its text selected and the focus
    fixture.host->show();
    QVERIFY(QTest::qWaitForWindowActive(fixture.host.get()));
    newPart->getReplaceField()->setFocus();
    newPart->focusFindField();
    QCOMPARE(newPart->getFindField()->selectedText(), QStringLiteral("market"));
    QVERIFY(newPart->getFindField()->hasFocus());

    // Also when the field has the focus already (no focus event selects it)
    newPart->getFindField()->deselect();
    newPart->focusFindField();
    QCOMPARE(newPart->getFindField()->selectedText(), QStringLiteral("market"));

    // The status of the tool follows the part
    fixture.workspace->setCurrentPage(2);
    QSignalSpy statusSpy(newPart, &PDFAppOcrFindPart::statusChanged);
    QVERIFY(newPart->findNext());
    QCOMPARE(statusSpy.count(), 1);
    QCOMPARE(newPart->getStatusText(), QStringLiteral("Found “market” on page 3"));
}

void AppToolOcrFindTest::deletionOrder()
{
    // The part retired with the Replace All dialog open: the dialog goes, nothing is replaced
    {
        OCRFindFixture fixture(24);
        fixture.setFramePages();
        fixture.workspace->setCurrentPage(2);
        QPointer<PDFAppOcrFindPart> part = fixture.createPart();
        fixture.host->show();
        OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));
        QVERIFY(part->replaceAll());
        QPointer<PDFAppDocumentChoiceDialog> dialog = part->getReplaceDialog();
        QVERIFY(dialog);
        QVERIFY(dialog->isVisible());
        PDFDeferredDeletion::retire(part);

        // Inert at once: it searches nothing, takes no focus
        part->getFindField()->deselect();
        QVERIFY(!part->findNext());
        part->focusFindField();
        QVERIFY(!part->getFindField()->hasSelectedText());
        AppDocumentFixture::settle();
        QVERIFY(!part);
        QVERIFY(!dialog);
        QVERIFY(!fixture.getSession()->canUndo());
        QCOMPARE(fixture.pageText(2).count(QStringLiteral("deve1oped")), qsizetype(2));
    }

    // The panel (the page of the tab) retired with the dialog open
    {
        OCRFindFixture fixture(24);
        fixture.setFramePages();
        fixture.workspace->setCurrentPage(2);
        QPointer<PDFAppOcrFindPart> part = fixture.createPart();
        fixture.host->show();
        OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));
        QVERIFY(part->replaceAll());
        QPointer<PDFAppDocumentChoiceDialog> dialog = part->getReplaceDialog();
        PDFDeferredDeletion::retire(fixture.page);
        AppDocumentFixture::settle();
        QVERIFY(!part);
        QVERIFY(!dialog);
        QVERIFY(!fixture.getSession()->canUndo());
    }

    // The dialog answered after the workspace shut down: nothing is replaced
    {
        OCRFindFixture fixture(24);
        fixture.setFramePages();
        fixture.workspace->setCurrentPage(2);
        QPointer<PDFAppOcrFindPart> part = fixture.createPart();
        fixture.host->show();
        OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));
        QVERIFY(part->replaceAll());
        QPointer<PDFAppDocumentChoiceDialog> dialog = part->getReplaceDialog();
        fixture.workspace->shutDown();
        dialog->getChoiceButton(PDFAppDocumentChoice::Save)->click();
        AppDocumentFixture::settle();
        QVERIFY(!fixture.getSession()->canUndo());
        QVERIFY(!part->findNext());
    }

    // The workspace deleted first: the part forgets it, its controls do nothing
    {
        OCRFindFixture fixture(24);
        fixture.setFramePages();
        QPointer<PDFAppOcrFindPart> part = fixture.createPart();
        fixture.host->show();
        OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));
        fixture.workspace.reset();
        QVERIFY(!part->findNext());
        QVERIFY(!part->replaceAll());
        part->getFindNextButton()->click();
        part->getCaseSensitiveBox()->click();
        OCRFindFixture::type(part->getFindField(), QStringLiteral("x"));
        part->getScopeBox()->updateChoices();
        AppDocumentFixture::settle();
        QVERIFY(part);
        PDFDeferredDeletion::retire(part);
        AppDocumentFixture::settle();
        QVERIFY(!part);
    }

    // The workspace deleted while a search waits for the event loop
    {
        const int pageCount = 100;
        OCRFindFixture fixture(pageCount);
        for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
        {
            QVERIFY(fixture.setResult(pageIndex, { QStringLiteral("alpha beta gamma") }));
        }
        QPointer<PDFAppOcrFindPart> part = fixture.createPart();
        fixture.chooseScope(PDFAppOcrFindScope::AllResults);
        OCRFindFixture::type(part->getFindField(), QStringLiteral("gamma"));
        QVERIFY(part->findNext());
        QVERIFY(part->isSearching());
        fixture.workspace.reset();
        AppDocumentFixture::settle();
        QVERIFY(part);
        QVERIFY(!part->getCounter()->isRunning());
    }
}

// -------------------------------------------------------------------------
// The fixes after the reviews R11a / R11b (stage O3, FX11a)
// -------------------------------------------------------------------------

void AppToolOcrFindTest::replacementRefusedBeforeTheDialog()
{
    // R11a-9: a replacement the session would turn into an invalid word (over PDFOCRValidator::MaximumTextLength,
    // invalid characters) or into ONE word with a space (a hit inside a single word) is refused before the dialog,
    // with the reason; nothing is replaced
    OCRFindFixture fixture(24);
    fixture.setFramePages();
    fixture.workspace->setCurrentPage(2);
    PDFAppOcrFindPart* part = fixture.createPart();
    fixture.host->show();
    fixture.chooseScope(PDFAppOcrFindScope::CheckedPages);
    OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));

    // The field holds at most the text of one word
    QCOMPARE(part->getReplaceField()->maxLength(), PDFOCRValidator::MaximumTextLength);

    // A longer replacement (the session data of a panel built again keep what was there): refused
    PDFAppOcrFindSessionData& searchData = fixture.getState()->getSessionData<PDFAppOcrFindSessionData>();
    searchData.replaceText = QString(PDFOCRValidator::MaximumTextLength + 1, QChar('a'));
    QVERIFY(part->replaceAll());
    QVERIFY(!part->getReplaceDialog());
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("Nothing was replaced. %1").arg(PDFOCRReviewEdits::getInvalidTextText()));
    QCOMPARE(part->getStatusText(), QStringLiteral("Nothing was replaced"));

    // A space in the replacement of a single word: refused with its own reason
    OCRFindFixture::type(part->getReplaceField(), QStringLiteral("deve loped"));
    QVERIFY(part->replaceAll());
    QVERIFY(!part->getReplaceDialog());
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("Nothing was replaced. %1").arg(PDFAppOcrFindPart::getSpaceInReplacementText()));
    QVERIFY(!fixture.getSession()->canUndo());
    QCOMPARE(fixture.pageText(7), QStringLiteral("in a market that deve1oped slowly in 2025"));

    // The rules of the refusal as a function: a valid word passes
    QVERIFY(PDFAppOcrFindPart::getReplacementRefusal(QStringLiteral("deve1oped"), QStringLiteral("developed")).isEmpty());
    QVERIFY(PDFAppOcrFindPart::getReplacementRefusal(QStringLiteral("deve1oped"), QString()).isEmpty());
    QCOMPARE(PDFAppOcrFindPart::getReplacementRefusal(QStringLiteral("x"), QStringLiteral("a") + QChar(QChar::Null)), PDFOCRReviewEdits::getInvalidTextText());
    QVERIFY(PDFAppOcrFindPart::getReplacementRefusal(QStringLiteral("the market"), QStringLiteral("this market")).isEmpty());
}

void AppToolOcrFindTest::replacementOfAPhraseSplitsTheWords()
{
    // R11a-9: a phrase (a search text with a space) edits its line as a whole: the replacement with a space gives two
    // words, never one word with a space
    OCRFindFixture fixture(3);
    QVERIFY(fixture.setResult(0, { QStringLiteral("the data set was large") }));
    fixture.workspace->setCurrentPage(0);
    PDFAppOcrFindPart* part = fixture.createPart();
    fixture.host->show();
    OCRFindFixture::type(part->getFindField(), QStringLiteral("data set"));
    OCRFindFixture::type(part->getReplaceField(), QStringLiteral("big dataset"));
    QVERIFY(part->replaceAll());
    QVERIFY(waitForSearch(part));
    PDFAppDocumentChoiceDialog* dialog = part->getReplaceDialog();
    QVERIFY(dialog);
    dialog->getChoiceButton(PDFAppDocumentChoice::Save)->click();
    QVERIFY(waitForSearch(part));
    QCOMPARE(fixture.pageText(0), QStringLiteral("the big dataset was large"));
    for (const PDFOCRWord* word : fixture.getSession()->getPage(0)->getWords())
    {
        QVERIFY(!word->text.contains(QChar(' ')));
    }

    // R11a-11: a phrase on a line above PDFOCRReviewEdits::MaximumAlignedLineWords words is not aligned - its page is
    // left out with the reason (the line stays as it is)
    QString longLine = QStringLiteral("the data set");
    for (qsizetype i = 0; i < PDFOCRReviewEdits::MaximumAlignedLineWords; ++i)
    {
        longLine += QStringLiteral(" w");
    }
    QVERIFY(fixture.setResult(1, { longLine }));
    fixture.chooseScope(PDFAppOcrFindScope::AllResults);
    OCRFindFixture::type(part->getFindField(), QStringLiteral("data set"));
    QVERIFY(part->replaceAll());
    QVERIFY(waitForSearch(part));
    QVERIFY(!part->getReplaceDialog());
    QVERIFY2(part->getInfoLabel()->text().startsWith(QStringLiteral("Nothing was replaced. ")), qPrintable(part->getInfoLabel()->text()));
    QVERIFY(part->getInfoLabel()->text().contains(PDFOCRReviewEdits::getLineTooLongText()));
    QVERIFY(fixture.pageText(1).startsWith(QStringLiteral("the data set w")));

    // R11c-2: the bound holds for the NEW line too. A line of 500 words, "a b" 250 times (at the bound, accepted as it
    // is): replaced by three words it would have 250 x 3 = 750 words - the page is left out with the reason, nothing is
    // replaced; replaced by two words it keeps 500 words - replaced
    QString pairs;
    for (qsizetype i = 0; i < PDFOCRReviewEdits::MaximumAlignedLineWords / 2; ++i)
    {
        pairs += pairs.isEmpty() ? QStringLiteral("a b") : QStringLiteral(" a b");
    }
    QVERIFY(fixture.setResult(2, { pairs }));
    OCRFindFixture::type(part->getFindField(), QStringLiteral("a b"));
    OCRFindFixture::type(part->getReplaceField(), QStringLiteral("x y z"));
    QVERIFY(part->replaceAll());
    QVERIFY(waitForSearch(part));
    QVERIFY(!part->getReplaceDialog());
    QVERIFY2(part->getInfoLabel()->text().startsWith(QStringLiteral("Nothing was replaced. ")), qPrintable(part->getInfoLabel()->text()));
    QVERIFY(part->getInfoLabel()->text().contains(PDFOCRReviewEdits::getLineTooLongText()));
    QCOMPARE(fixture.pageText(2), pairs);

    OCRFindFixture::type(part->getReplaceField(), QStringLiteral("x y"));
    QVERIFY(part->replaceAll());
    QVERIFY(waitForSearch(part));
    dialog = part->getReplaceDialog();
    QVERIFY(dialog);
    dialog->getChoiceButton(PDFAppDocumentChoice::Save)->click();
    QVERIFY(waitForSearch(part));
    QCOMPARE(fixture.pageText(2), QString(pairs).replace(QStringLiteral("a b"), QStringLiteral("x y")));

    // ... and again at the answer: the dialog asked for a short line (10 hits, 30 words -> 40); the line the answer
    // finds has 250 hits (750 words) - the page is left out with the reason, the info line says the page left out
    QString shortLine = pairs.left(QStringLiteral("a b").size() * 10 + 9);
    for (int i = 0; i < 10; ++i)
    {
        shortLine += QStringLiteral(" w");
    }
    QVERIFY(fixture.setResult(2, { shortLine }));
    OCRFindFixture::type(part->getReplaceField(), QStringLiteral("x y z"));
    QVERIFY(part->replaceAll());
    QVERIFY(waitForSearch(part));
    dialog = part->getReplaceDialog();
    QVERIFY(dialog);
    QVERIFY(fixture.setResult(2, { pairs }));
    dialog->getChoiceButton(PDFAppDocumentChoice::Save)->click();
    QVERIFY(waitForSearch(part));
    QCOMPARE(fixture.pageText(2), pairs);
    QVERIFY2(part->getInfoLabel()->text().startsWith(QStringLiteral("Nothing was replaced. ")), qPrintable(part->getInfoLabel()->text()));
    QVERIFY(part->getInfoLabel()->text().contains(PDFOCRReviewEdits::getLineTooLongText()));
}

void AppToolOcrFindTest::emptyReplacementSaysItRemoves()
{
    // R11a-13, R11b-16: an empty replacement removes the occurrences - the dialog says "Remove …" and that words which
    // become empty are marked as not text
    OCRFindFixture fixture(24);
    fixture.setFramePages();
    fixture.workspace->setCurrentPage(2);
    PDFAppOcrFindPart* part = fixture.createPart();
    fixture.host->show();
    fixture.chooseScope(PDFAppOcrFindScope::CheckedPages);
    OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));
    QVERIFY(part->replaceAll());
    QVERIFY(waitForSearch(part));
    PDFAppDocumentChoiceDialog* dialog = part->getReplaceDialog();
    QVERIFY(dialog);
    QVERIFY(hasText(dialog, QStringLiteral("Remove 7 occurrences of “deve1oped” on 5 pages?")));
    QVERIFY(hasText(dialog, QStringLiteral("The replacement changes only the invisible text, not the scanned image. The whole replacement can be undone in a single step. "
                                           "Words that become empty are marked as not text.")));
    dialog->getChoiceButton(PDFAppDocumentChoice::Cancel)->click();
    AppDocumentFixture::settle();

    // With a replacement the dialog stays the one of frame 85
    QCOMPARE(PDFAppOcrFindPart::getDialogTitle(7, QStringLiteral("deve1oped"), QStringLiteral("developed"), 5), QStringLiteral("Replace 7 occurrences of “deve1oped” with “developed” on 5 pages?"));
    QCOMPARE(PDFAppOcrFindPart::getDialogText(QStringLiteral("developed")), PDFAppOcrFindPart::getDialogText());
}

void AppToolOcrFindTest::countsKeptOverAnalyses()
{
    // R11a-14: a count is forgotten only when the words of its page change - an analysis or a fingerprint the page
    // pass delivers is no change of the words
    OCRFindFixture fixture(24);
    fixture.setFramePages();
    fixture.workspace->setCurrentPage(2);
    PDFAppOcrFindPart* part = fixture.createPart();
    fixture.chooseScope(PDFAppOcrFindScope::AllResults);
    OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));
    PDFAppOcrFindCounter* counter = part->getCounter();
    QVERIFY(part->findNext());
    QVERIFY(waitForSearch(part));
    QCOMPARE(counter->getCount(2), 2);
    const qint64 counted = counter->getCountedPageCount();

    PDFOCRDocumentState* state = fixture.getState();
    QVERIFY(state->setPageAnalysis(state->getRevision(), 2, PDFOCRPageAnalysis()));
    QVERIFY(state->setPageFingerprint(state->getRevision(), 11, PDFOCRPagePreparer::computePageFingerprint(fixture.document.data(), 11)));
    QCOMPARE(counter->getCount(2), 2);
    QCOMPARE(counter->getCount(11), 2);
    QVERIFY(part->findNext());
    QVERIFY(!part->isSearching());
    QCOMPARE(counter->getCountedPageCount(), counted);

    // An edit of the words forgets the count of its page
    QVERIFY(fixture.getSession()->setWordText(2, fixture.wordId(2, QStringLiteral("deve1oped")), QStringLiteral("developed")));
    QCOMPARE(counter->getCount(2), -1);
}

void AppToolOcrFindTest::confirmedReplaceRunsWithItsKey()
{
    // R11a-15: a confirmed Replace All runs with the key of its dialog - a change of the field Find, the options or the
    // scope after the question was asked neither cancels it silently nor changes what it replaces
    OCRFindFixture fixture(24);
    fixture.setFramePages();
    fixture.workspace->setCurrentPage(2);
    PDFAppOcrFindPart* part = fixture.createPart();
    fixture.host->show();
    fixture.chooseScope(PDFAppOcrFindScope::CheckedPages);
    OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));
    OCRFindFixture::type(part->getReplaceField(), QStringLiteral("developed"));
    QVERIFY(part->replaceAll());
    QVERIFY(waitForSearch(part));
    PDFAppDocumentChoiceDialog* dialog = part->getReplaceDialog();
    QVERIFY(dialog);

    // The fields change before the answer (a panel built again, a script): the answer keeps the key it confirmed
    PDFAppOcrFindSessionData& searchData = fixture.getState()->getSessionData<PDFAppOcrFindSessionData>();
    searchData.findText = QStringLiteral("market");
    searchData.replaceText = QStringLiteral("place");
    searchData.isWholeWords = true;
    dialog->getChoiceButton(PDFAppDocumentChoice::Save)->click();

    // ... and the user types into the field Find right after the answer, while the replacement runs: the confirmed
    // replacement is not canceled
    QVERIFY(part->isReplacing());
    OCRFindFixture::type(part->getFindField(), QStringLiteral("other"));
    QVERIFY(part->isReplacing());
    QVERIFY(waitForSearch(part));
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("7 occurrences replaced on 5 pages."));
    QCOMPARE(fixture.pageText(7), QStringLiteral("in a market that developed slowly in 2025"));
    QCOMPARE(fixture.getSession()->getUndoPages(), std::vector<PDFInteger>({ 2, 7, 11, 18, 22 }));
}

void AppToolOcrFindTest::confirmedReplaceCoversTheDialogsPages()
{
    // R11b-6: the confirmation covers what is written - a page that gets an occurrence while the dialog is open (a
    // recognition delivers it) is not replaced; the pages the dialog listed are
    OCRFindFixture fixture(24);
    fixture.setFramePages();
    fixture.workspace->setCurrentPage(2);
    PDFAppOcrFindPart* part = fixture.createPart();
    fixture.host->show();
    fixture.chooseScope(PDFAppOcrFindScope::AllResults);
    OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));
    OCRFindFixture::type(part->getReplaceField(), QStringLiteral("developed"));
    QVERIFY(part->replaceAll());
    QVERIFY(waitForSearch(part));
    PDFAppDocumentChoiceDialog* dialog = part->getReplaceDialog();
    QVERIFY(dialog);
    QVERIFY(hasText(dialog, QStringLiteral("Replace 7 occurrences of “deve1oped” with “developed” on 5 pages?")));

    // A new result of page 1 with the text while the question is open
    QVERIFY(fixture.setResult(0, { QStringLiteral("a newly deve1oped page") }));
    dialog->getChoiceButton(PDFAppDocumentChoice::Save)->click();
    QVERIFY(waitForSearch(part));
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("7 occurrences replaced on 5 pages."));
    QCOMPARE(fixture.pageText(0), QStringLiteral("a newly deve1oped page"));
    QCOMPARE(fixture.getSession()->getUndoPages(), std::vector<PDFInteger>({ 2, 7, 11, 18, 22 }));
}

// -------------------------------------------------------------------------
// Replace All off the GUI thread (stage O7, PERF)
// -------------------------------------------------------------------------

void AppToolOcrFindTest::replaceShowsItsProgress()
{
    // P6, P7: the answer returns at once; the first window of 32 of the 100 pages is computed outside of the thread
    const int pageCount = 100;
    OCRFindFixture fixture(pageCount);
    QVERIFY(startReplace(fixture, pageCount));
    PDFAppOcrFindPart* part = fixture.part;
    QVERIFY(!fixture.getSession()->canUndo());
    QVERIFY(part->getInfoLabel()->isHidden());
    QVERIFY(part->getStopButton()->isHidden());

    // Both buttons say why they are disabled, and nothing starts a second action
    for (QPushButton* button : { part->getFindNextButton(), part->getReplaceAllButton() })
    {
        QVERIFY(!button->isEnabled());
        QCOMPARE(button->toolTip(), QStringLiteral("Replace All is running. Wait until it ends or stop it."));
        QCOMPARE(button->accessibleDescription(), button->toolTip());
    }
    QVERIFY(!part->findNext());
    QVERIFY(!part->replaceAll());

    // After 300 ms: the page in work and Stop
    QVERIFY(showProgress(part));
    QCOMPARE(part->getReplaceJob()->getDone(), PDFOCRReplaceJob::WINDOW_PAGES);
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("Replacing on page 33 of 100"));
    QCOMPARE(part->getStatusText(), QStringLiteral("Replacing on page 33 of 100"));
    QVERIFY(part->getInfoLabel()->isVisible());
    QVERIFY(part->getStopButton()->isVisible());
    QCOMPARE(part->getStopButton()->text(), QStringLiteral("Stop"));
    QCOMPARE(part->getStopButton()->accessibleName(), QStringLiteral("Stop Replace All"));

    // A text typed meanwhile leaves the line of the replacement and the buttons alone
    OCRFindFixture::type(part->getFindField(), QStringLiteral("page"));
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("Replacing on page 33 of 100"));
    QVERIFY(!part->getFindNextButton()->isEnabled());

    // The end: one step, the line of the result, the buttons back
    QVERIFY(waitForSearch(part));
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("100 occurrences replaced on 100 pages."));
    QVERIFY(part->getStopButton()->isHidden());
    QVERIFY(part->getFindNextButton()->isEnabled());
    QVERIFY(part->getFindNextButton()->toolTip().isEmpty());
    QVERIFY(part->getReplaceAllButton()->isEnabled());
    QCOMPARE(fixture.pageText(99), QStringLiteral("a developed page"));
    fixture.getSession()->undo();
    QVERIFY(!fixture.getSession()->canUndo());
    QCOMPARE(fixture.pageText(99), QStringLiteral("a deve1oped page"));
}

void AppToolOcrFindTest::replaceStopped()
{
    // P5: Stop replaces nothing and says it; the next Replace All runs
    const int pageCount = 100;
    OCRFindFixture fixture(pageCount);
    QVERIFY(startReplace(fixture, pageCount));
    PDFAppOcrFindPart* part = fixture.part;
    QVERIFY(showProgress(part));
    part->getStopButton()->click();
    QVERIFY(waitForSearch(part));
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("Replace All was stopped. Nothing was replaced."));
    QCOMPARE(part->getStatusText(), QStringLiteral("Nothing was replaced"));
    QVERIFY(part->getStopButton()->isHidden());
    QVERIFY(part->getReplaceAllButton()->isEnabled());
    QVERIFY(!fixture.getSession()->canUndo());
    QCOMPARE(fixture.pageText(0), QStringLiteral("a deve1oped page"));

    QVERIFY(part->replaceAll());
    QVERIFY(waitForSearch(part));
    QVERIFY(part->getReplaceDialog());
    part->getReplaceDialog()->getChoiceButton(PDFAppDocumentChoice::Save)->click();
    QVERIFY(waitForSearch(part));
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("100 occurrences replaced on 100 pages."));
}

void AppToolOcrFindTest::replaceEndsWithTheRevision()
{
    // P5: a new version of the document ends the replacement as Stop does
    const int pageCount = 40;
    OCRFindFixture fixture(pageCount);
    QVERIFY(startReplace(fixture, pageCount));
    PDFAppOcrFindPart* part = fixture.part;
    QVERIFY(fixture.workspace->setDocument(OCRFindFixture::createDocument(pageCount), 2, QString(), PDFDocumentToolRenderContext()));
    QVERIFY(waitForSearch(part));
    QCOMPARE(part->getInfoLabel()->text(), QStringLiteral("Replace All was stopped. Nothing was replaced."));
    QVERIFY(!fixture.getSession()->canUndo());
    QCOMPARE(fixture.pageText(0), QStringLiteral("a deve1oped page"));
}

void AppToolOcrFindTest::replaceEndsWithThePanel()
{
    const int pageCount = 40;

    // The panel built again (a change of the language): the replacement of the old part ends, the new part says it
    {
        OCRFindFixture fixture(pageCount);
        QVERIFY(startReplace(fixture, pageCount));
        QPointer<PDFAppOcrFindPart> part = fixture.part;
        QPointer<PDFOCRReplaceJob> job = part->getReplaceJob();
        QVERIFY(showProgress(part));
        PDFDeferredDeletion::retire(fixture.page);
        QVERIFY(job);
        QCOMPARE(job->getTotal(), 0);
        fixture.page = new QWidget(fixture.host.get());
        new QVBoxLayout(fixture.page);
        PDFAppOcrFindPart* rebuilt = fixture.createPart();
        QCOMPARE(rebuilt->getInfoLabel()->text(), QStringLiteral("Replace All was stopped. Nothing was replaced."));
        QVERIFY(rebuilt->getStopButton()->isHidden());
        QVERIFY(rebuilt->getReplaceAllButton()->isEnabled());
        AppDocumentFixture::settle();
        QTest::qWait(50);
        QVERIFY(!part);
        QVERIFY(!job);
        QVERIFY(!fixture.getSession()->canUndo());
        QCOMPARE(fixture.pageText(0), QStringLiteral("a deve1oped page"));
        QCOMPARE(rebuilt->getInfoLabel()->text(), QStringLiteral("Replace All was stopped. Nothing was replaced."));

        // Said once: a third panel after another search shows that search
        QVERIFY(rebuilt->findNext());
        QVERIFY(waitForSearch(rebuilt));
        QVERIFY2(rebuilt->getInfoLabel()->text().startsWith(QStringLiteral("Found on page 1, ")), qPrintable(rebuilt->getInfoLabel()->text()));
    }

    // The workspace shut down (the tool is closed), then deleted while the replacement runs: nothing is replaced and the
    // part, which still lives, ends its run without a report
    for (const bool isDeleted : { false, true })
    {
        OCRFindFixture fixture(pageCount);
        QVERIFY(startReplace(fixture, pageCount));
        QPointer<PDFAppOcrFindPart> part = fixture.part;
        QSignalSpy spy(part.data(), &PDFAppOcrFindPart::announcementRequested);
        if (isDeleted)
        {
            fixture.workspace.reset();
        }
        else
        {
            fixture.workspace->shutDown();
        }
        QVERIFY(waitForSearch(part));
        QTest::qWait(50);
        QVERIFY(part);
        QVERIFY(!part->getReplaceJob()->isRunning());
        QVERIFY(!part->getReplaceAllButton()->isEnabled());
        QCOMPARE(spy.size(), qsizetype(0));
        PDFDeferredDeletion::retire(part);
        AppDocumentFixture::settle();
        QVERIFY(!part);
    }

    // The part closed by a slot of its own announcement at the end
    {
        OCRFindFixture fixture(pageCount);
        QVERIFY(startReplace(fixture, pageCount));
        QPointer<PDFAppOcrFindPart> part = fixture.part;
        connect(part.data(), &PDFAppOcrFindPart::announcementRequested, fixture.host.get(), [part]() { delete part.data(); });
        QTRY_VERIFY(!part);
        QCOMPARE(fixture.pageText(0), QStringLiteral("a developed page"));
        AppDocumentFixture::settle();
    }
}

void AppToolOcrFindTest::replaceAnnouncements()
{
    // The texts for a screen reader: the start once the progress is shown, at most every tenth, the end - never per page
    const int pageCount = 1000;
    OCRFindFixture fixture(pageCount);
    QVERIFY(startReplace(fixture, pageCount));
    PDFAppOcrFindPart* part = fixture.part;
    QSignalSpy spy(part, &PDFAppOcrFindPart::announcementRequested);
    QVERIFY(showProgress(part));
    QCOMPARE(spy.size(), qsizetype(1));
    QCOMPARE(spy.back().front().toString(), QStringLiteral("Replace All has started on 1,000 pages."));
    QVERIFY(showProgress(part));
    QCOMPARE(spy.size(), qsizetype(1));

    // Past some windows of the event loop: the tenth reached, once
    QDeadlineTimer deadline(10000 * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR")));
    while (part->isReplacing() && part->getReplaceJob()->getDone() < 200 && !deadline.hasExpired())
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
    }
    QVERIFY(part->isReplacing());
    QVERIFY(showProgress(part));
    const int percent = part->getReplaceJob()->getDone() / 100 * 10;
    QVERIFY(percent >= 20);
    QCOMPARE(spy.back().front().toString(), QStringLiteral("Replace All: %1 % done.").arg(percent));
    const qsizetype announced = spy.size();
    QVERIFY(showProgress(part));
    QCOMPARE(spy.size(), announced);

    QVERIFY(waitForSearch(part));
    QCOMPARE(spy.back().front().toString(), QStringLiteral("1,000 occurrences replaced on 1,000 pages."));
    QVERIFY2(spy.size() <= 11, qPrintable(QString::number(spy.size())));

    // The other ends say the info line too: found, not found, refused
    spy.clear();
    OCRFindFixture::type(part->getFindField(), QStringLiteral("developed"));
    QVERIFY(part->findNext());
    QVERIFY(waitForSearch(part));
    QCOMPARE(spy.size(), qsizetype(1));
    QCOMPARE(spy.back().front().toString(), part->getInfoLabel()->text());
    OCRFindFixture::type(part->getFindField(), QStringLiteral("xyz"));
    QVERIFY(part->findNext());
    QVERIFY(waitForSearch(part));
    QCOMPARE(spy.back().front().toString(), QStringLiteral("“xyz” was not found in the recognized text."));
    OCRFindFixture::type(part->getReplaceField(), QStringLiteral("x y"));
    QVERIFY(part->replaceAll());
    QCOMPARE(spy.back().front().toString(), QStringLiteral("Nothing was replaced. %1").arg(PDFAppOcrFindPart::getSpaceInReplacementText()));
    QCOMPARE(spy.size(), qsizetype(3));
}

void AppToolOcrFindTest::replaceKeepsTheFocus()
{
    // The button Replace All has the focus when the answer disables it: the focus waits at Stop and returns
    const int pageCount = 40;
    OCRFindFixture fixture(pageCount);
    for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        QVERIFY(fixture.setResult(pageIndex, { QStringLiteral("a deve1oped page") }));
    }
    PDFAppOcrFindPart* part = fixture.createPart();
    fixture.host->show();
    QVERIFY(QTest::qWaitForWindowActive(fixture.host.get()));
    fixture.chooseScope(PDFAppOcrFindScope::AllResults);
    OCRFindFixture::type(part->getFindField(), QStringLiteral("deve1oped"));
    OCRFindFixture::type(part->getReplaceField(), QStringLiteral("developed"));

    for (const bool isMoved : { false, true })
    {
        part->getReplaceAllButton()->setFocus();
        QTest::keyClick(part->getReplaceAllButton(), Qt::Key_Space);
        QVERIFY(waitForSearch(part));
        QVERIFY(part->getReplaceDialog());
        QTest::keyClick(part->getReplaceDialog()->getChoiceButton(PDFAppDocumentChoice::Save), Qt::Key_Space);
        QVERIFY(part->isReplacing());
        QVERIFY(showProgress(part));
        QCOMPARE(fixture.host->focusWidget(), part->getStopButton());
        if (isMoved)
        {
            // The user goes on elsewhere: the end takes nothing from him
            part->getFindField()->setFocus();
        }
        QVERIFY(waitForSearch(part));
        QCOMPARE(fixture.host->focusWidget(), isMoved ? static_cast<QWidget*>(part->getFindField()) : static_cast<QWidget*>(part->getReplaceAllButton()));
        fixture.getSession()->undo();
    }
}

QTEST_MAIN(AppToolOcrFindTest)
#include "tst_apptoolocrfindtest.moc"
