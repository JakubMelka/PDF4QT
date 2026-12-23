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

// Recognize Text, stage O4, package EXPORT: the export job of the core (PDFOCRExportJob) - the gate CopyContent in
// the facts and in start, the facts of the scopes (frames convert-ocr-export-dialog 96, -no-result 98), the bytes of
// the four formats (the plain text of the old exporter, the TSV columns of Tesseract, hOCR 1.2, ALTO 4), what the job
// neutralizes (SECURITY_TODO item 105), the files (one, one per page, a write error, a cancel, a new revision) and
// what it never changes. Hand-made results, no engine; every file in the temporary folder of the row.

#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrenvironment.h"
#include "pdfocrexport.h"
#include "pdfocrexportjob.h"
#include "pdfocrreviewedits.h"
#include "pdfocrsession.h"
#include "pdffilerename.h"

#include <QtTest>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QThread>
#include <QThreadPool>
#include <QXmlStreamReader>

#include <algorithm>
#include <filesystem>
#include <set>
#include <string>
#include <system_error>
#include <vector>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winioctl.h>
#endif

using namespace pdf;

/// A document of pages of 200 x 100 pt in a state of the tool, the results made by hand
class OCRExportFixture
{
public:
    explicit OCRExportFixture(int pageCount, bool canCopyContent = true, bool isEncrypted = false) :
        state(nullptr)
    {
        PDFDocumentBuilder builder;
        for (int i = 0; i < pageCount; ++i)
        {
            builder.appendPage(QRectF(0, 0, 200, 100));
        }
        document = PDFDocumentPointer(new PDFDocument(builder.build()));
        setRevision(canCopyContent, isEncrypted);
    }

    void setRevision(bool canCopyContent, bool isEncrypted = false)
    {
        PDFOCRRevisionSettings settings;
        settings.document = document;
        PDFOCRDocumentFacts facts;
        facts.fileName = QStringLiteral("Project_Report_2026.pdf");
        facts.canCopyContent = canCopyContent;
        facts.isEncrypted = isEncrypted;
        state.setRevision(PDFOCRRevisionEnvironment::create(settings), facts);
    }

    /// A result Done of the page: each line one block of its words (split at the spaces), a word 40 x 10 pt, the
    /// first one at (20, 60) of the page, the next ones 50 pt to the right, the next line 20 pt lower; confidence 95.
    /// No line = a result without text (NoText).
    bool setResult(PDFInteger pageIndex, const QStringList& lines, const QByteArray& fingerprint = QByteArrayLiteral("fp"))
    {
        PDFOCRPageResult result;
        result.pageIndex = pageIndex;
        result.state = lines.isEmpty() ? PDFOCRPageState::NoText : PDFOCRPageState::Done;
        result.pageFingerprint = fingerprint;
        result.provenance.engineId = QStringLiteral("test");
        result.generation = 1;
        result.geometry.dpi = 72.0;
        for (int lineIndex = 0; lineIndex < lines.size(); ++lineIndex)
        {
            PDFOCRBlock block;
            block.id = result.allocateId();
            PDFOCRLine line;
            line.id = result.allocateId();
            const QStringList words = lines[lineIndex].split(QChar(' '), Qt::SkipEmptyParts);
            for (int i = 0; i < words.size(); ++i)
            {
                PDFOCRWord word;
                word.id = result.allocateId();
                word.text = words[i];
                word.originalText = words[i];
                word.quad = PDFOCRQuad::fromRect(QRectF(20 + 50 * i, 60 - 20 * lineIndex, 40, 10));
                word.confidence = PDFOCRConfidence::fromRaw(95.0, 0.0, 100.0, PDFOCRConfidenceLevel::Word);
                line.words.push_back(std::move(word));
            }
            line.updateGeometryFromWords();
            block.lines.push_back(std::move(line));
            block.updateGeometryFromLines();
            result.blocks.push_back(std::move(block));
        }
        return state.setPageResult(state.getRevision(), std::move(result));
    }

    /// The first word of the page with the text (nullptr = none)
    int wordId(PDFInteger pageIndex, const QString& text) const
    {
        const PDFOCRPageResult* result = state.getSession()->getPage(pageIndex);
        for (const PDFOCRWord* word : result ? result->getWords() : std::vector<const PDFOCRWord*>())
        {
            if (word->text == text)
            {
                return word->id;
            }
        }
        return 0;
    }

    QString path(const QString& name) const { return directory.filePath(name); }

    QStringList files() const { return QDir(directory.path()).entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name); }

    static QByteArray read(const QString& fileName)
    {
        QFile file(fileName);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    /// A file with the content "old"
    static bool writeOld(const QString& fileName)
    {
        QFile file(fileName);
        return file.open(QIODevice::WriteOnly) && file.write("old") == 3;
    }

    static bool setReadOnly(const QString& fileName, bool isReadOnly)
    {
        const QFile::Permissions readOnly = QFile::ReadOwner | QFile::ReadUser | QFile::ReadGroup | QFile::ReadOther;
        return QFile::setPermissions(fileName, isReadOnly ? readOnly : readOnly | QFile::WriteOwner | QFile::WriteUser);
    }

    /// An export of the request, its report (false: refused or no report in time)
    bool exportFile(PDFOCRExportJob& job, const PDFOCRExportRequest& request, PDFOCRExportReport* report)
    {
        QSignalSpy spy(&job, &PDFOCRExportJob::finished);
        const PDFOCRPartOutcome outcome = job.start(request);
        if (!outcome.isDone())
        {
            qWarning("start: %s", qPrintable(outcome.reason));
            return false;
        }
        if (!spy.wait(timeout()))
        {
            return false;
        }
        *report = spy.front().front().value<PDFOCRExportReport>();
        return spy.size() == 1;
    }

    static int timeout(int milliseconds = 30000)
    {
        return milliseconds * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
    }

    /// The canceled works of the pool have ended (their holders have removed their files)
    static bool waitForWorks()
    {
        return QThreadPool::globalInstance()->waitForDone(timeout());
    }

    /// The work of the job has written its first page (the polled counter; the event loop does not run, so the job
    /// stays running even when the work has ended meanwhile)
    static bool waitForWrittenPage(const PDFOCRExportJob& job)
    {
        QDeadlineTimer deadline(timeout());
        while (job.getDone() < 1 && !deadline.hasExpired())
        {
            QThread::msleep(1);
        }
        return job.getDone() >= 1 && job.isRunning();
    }

    static PDFOCRExportRequest createRequest(PDFOCRExportOptions::Format format, const QString& fileName, PDFOCRExportRequest::Scope scope = PDFOCRExportRequest::Scope::AllResults)
    {
        PDFOCRExportRequest request;
        request.scope = scope;
        request.options.format = format;
        request.options.dpi = format == PDFOCRExportOptions::Format::Text ? 0 : 72;
        request.fileName = fileName;
        return request;
    }

    QTemporaryDir directory;
    PDFDocumentPointer document;
    PDFOCRDocumentState state;
};

class OCRExportTest : public QObject
{
    Q_OBJECT

private slots:
    // The gate and the facts
    void gateRefusesWithoutCopyContent();
    void factsOfTheScopes();
    void factsFollowAChangedPage();
    void outdatedResultIsExported();

    // The formats
    void textOfThePages();
    void textOptions();
    void tsvColumnsOfTesseract();
    void tsvFormulaCellsNeutralized();
    void controlCharactersDropped();
    void hocrAndAltoAreWellFormed();

    // The files
    void filePerPage();
    void writeErrorLeavesNoFile();
    void filePerPageErrorRemovesTheWrittenFiles();
    void existingFileReplaced();
    void canceledExportLeavesNoFile();
    void newRevisionCancels();
    void oneExportAtATime();
    void optionsOutOfRangeRefused();
    void fileNameChecked();

    // What it is and what it never does
    void reportOfTheExport();
    void exportChangesNothing();

    // Stage O4, the fix wave
    void failedExportKeepsTheReplacedFiles();
    void canceledExportKeepsTheReplacedFiles();
    void failedRenameRestoresTheReplacedFiles();
    void tsvSignOnlyCellsKept();
    void fileNameWithTheSuffixOfTheFormat();

    // The control review R12c (FX12c)
    void readOnlyTargetRefused();
    void readOnlyTargetRefusedAtTheStart();
    void targetMadeReadOnlyRefusedAtTheRename();
    void backupThatCannotBeRemovedIsNamed();

    // Fix wave FX13a
    void linkTargetRefused();

private:
    /// A link of a folder at \p link whose folder \p aim does not exist any more (a junction on Windows - no privilege
    /// needed -, a symbolic link of a folder elsewhere). False where the system refuses it.
    static bool createDanglingFolderLink(const QString& aim, const QString& link);
};

// -------------------------------------------------------------------------
// The gate and the facts
// -------------------------------------------------------------------------

void OCRExportTest::gateRefusesWithoutCopyContent()
{
    // Decision D of the owner (2026-12-16), ISO 32000-2 Table 22 bit 5: without CopyContent no text leaves the
    // document - the facts are refused with the reason of the one gate, and so is start itself (the GUI is not the gate)
    OCRExportFixture fixture(2, false);
    QVERIFY(fixture.setResult(0, { QStringLiteral("alpha beta") }));
    PDFOCRExportJob job(&fixture.state, nullptr);

    const PDFOCRExportFacts facts = job.getFacts(PDFOCRExportRequest::Scope::AllResults, 0);
    QCOMPARE(facts.outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(facts.outcome.reason, PDFOCRReviewEdits::getCopyNotPermittedText());
    QVERIFY(facts.textPages.empty());
    QVERIFY(!facts.canExport());

    QSignalSpy spy(&job, &PDFOCRExportJob::finished);
    const PDFOCRPartOutcome outcome = job.start(OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Text, fixture.path(QStringLiteral("out.txt"))));
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, PDFOCRReviewEdits::getCopyNotPermittedText());
    QVERIFY(!job.isRunning());
    QVERIFY(OCRExportFixture::waitForWorks());
    QCoreApplication::processEvents();
    QCOMPARE(spy.size(), 0);
    QCOMPARE(fixture.files(), QStringList());

    // The permission of a new revision (an unlocked owner password) opens the gate
    fixture.setRevision(true);
    QVERIFY(fixture.setResult(0, { QStringLiteral("alpha beta") }));
    QVERIFY(job.getFacts(PDFOCRExportRequest::Scope::AllResults, 0).canExport());
}

void OCRExportTest::factsOfTheScopes()
{
    // Frames 96 and 98: the pages of the scope with text, their words (not discarded, not blank), the pages left out
    // (no result, in the job) and the pages without text
    OCRExportFixture fixture(6, true, true);
    QVERIFY(fixture.setResult(0, { QStringLiteral("alpha beta gamma") }));
    QVERIFY(fixture.setResult(1, { QStringLiteral("delta") }));
    QVERIFY(fixture.setResult(3, { }));
    QVERIFY(fixture.setResult(4, { QStringLiteral("epsilon") }));
    PDFOCRSession* session = fixture.state.getSession();
    QVERIFY(session->setWordReviewState(0, fixture.wordId(0, QStringLiteral("gamma")), PDFOCRReviewState::Discarded));
    QVERIFY(fixture.state.setPagesInWork(fixture.state.getRevision(), { 4 }));
    fixture.state.setCheckedPages({ 0, 2, 3, 4 });
    PDFOCRExportJob job(&fixture.state, nullptr);

    PDFOCRExportFacts facts = job.getFacts(PDFOCRExportRequest::Scope::CheckedPages, 1);
    QVERIFY(facts.outcome.isDone());
    QCOMPARE(facts.revision, fixture.state.getRevision());
    QCOMPARE(facts.textPages, std::vector<PDFInteger>({ 0 }));
    QCOMPARE(facts.words, qint64(2));
    QCOMPARE(facts.skippedPages, std::vector<PDFInteger>({ 2, 4 }));
    QCOMPARE(facts.noTextPages, std::vector<PDFInteger>({ 3 }));
    QVERIFY(facts.isSourceEncrypted);
    QVERIFY(facts.canExport());

    // All results: the pages of the results (the page in the job is left out)
    facts = job.getFacts(PDFOCRExportRequest::Scope::AllResults, 1);
    QCOMPARE(facts.textPages, std::vector<PDFInteger>({ 0, 1 }));
    QCOMPARE(facts.words, qint64(3));
    QCOMPARE(facts.skippedPages, std::vector<PDFInteger>({ 4 }));
    QCOMPARE(facts.noTextPages, std::vector<PDFInteger>({ 3 }));

    // Current page: the page given, not the checked ones; a page without a result has nothing to export (frame 98)
    facts = job.getFacts(PDFOCRExportRequest::Scope::CurrentPage, 1);
    QCOMPARE(facts.textPages, std::vector<PDFInteger>({ 1 }));
    QCOMPARE(facts.words, qint64(1));
    facts = job.getFacts(PDFOCRExportRequest::Scope::CurrentPage, 2);
    QVERIFY(facts.outcome.isDone());
    QVERIFY(facts.textPages.empty());
    QCOMPARE(facts.skippedPages, std::vector<PDFInteger>({ 2 }));
    QVERIFY(!facts.canExport());
    facts = job.getFacts(PDFOCRExportRequest::Scope::CurrentPage, -1);
    QVERIFY(facts.textPages.empty() && facts.skippedPages.empty());
    QVERIFY(!facts.canExport());
}

void OCRExportTest::factsFollowAChangedPage()
{
    // The words of a page are counted once and kept until the page changes (the state's pageChanged), so the
    // facts of the open dialog follow a change of the review
    OCRExportFixture fixture(2);
    QVERIFY(fixture.setResult(0, { QStringLiteral("alpha beta gamma") }));
    QVERIFY(fixture.setResult(1, { QStringLiteral("delta") }));
    PDFOCRExportJob job(&fixture.state, nullptr);
    QCOMPARE(job.getFacts(PDFOCRExportRequest::Scope::AllResults, 0).words, qint64(4));

    QVERIFY(fixture.state.getSession()->setWordReviewState(0, fixture.wordId(0, QStringLiteral("beta")), PDFOCRReviewState::Discarded));
    QCOMPARE(job.getFacts(PDFOCRExportRequest::Scope::AllResults, 0).words, qint64(3));

    QVERIFY(fixture.state.getSession()->setWordText(1, fixture.wordId(1, QStringLiteral("delta")), QStringLiteral(" ")));
    const PDFOCRExportFacts facts = job.getFacts(PDFOCRExportRequest::Scope::AllResults, 0);
    QCOMPARE(facts.words, qint64(2));
    QCOMPARE(facts.noTextPages, std::vector<PDFInteger>({ 1 }));
}

void OCRExportTest::outdatedResultIsExported()
{
    // The contract of the header: an outdated result (the page has another content now: Changed, Stale and for
    // review and export only) is exported - that is what it is kept for
    OCRExportFixture fixture(2);
    QVERIFY(fixture.setResult(0, { QStringLiteral("alpha") }, QByteArrayLiteral("old")));
    fixture.setRevision(true);
    QVERIFY(fixture.state.setPageFingerprint(fixture.state.getRevision(), 0, QByteArrayLiteral("new")));
    QCOMPARE(fixture.state.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Changed);
    QCOMPARE(fixture.state.getSession()->getPage(0)->state, PDFOCRPageState::Stale);

    PDFOCRExportJob job(&fixture.state, nullptr);
    QCOMPARE(job.getFacts(PDFOCRExportRequest::Scope::AllResults, 0).textPages, std::vector<PDFInteger>({ 0 }));

    PDFOCRExportReport report;
    PDFOCRExportRequest request = OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Text, fixture.path(QStringLiteral("out.txt")));
    request.options.pageSeparator = PDFOCRExportOptions::PageSeparator::None;
    QVERIFY(fixture.exportFile(job, request, &report));
    QVERIFY2(report.outcome.isDone(), qPrintable(report.outcome.reason));
    QCOMPARE(OCRExportFixture::read(fixture.path(QStringLiteral("out.txt"))), QByteArray("alpha"));
}

// -------------------------------------------------------------------------
// The formats
// -------------------------------------------------------------------------

void OCRExportTest::textOfThePages()
{
    // Requirement EX03 (the plain text of the old dialog): UTF-8, the pages divided by an empty line, a page label line
    // "==== Page N ====" before each page, a form feed before every page but the first one, or nothing between them
    OCRExportFixture fixture(3);
    QVERIFY(fixture.setResult(0, { QStringLiteral("alpha beta") }));
    QVERIFY(fixture.setResult(2, { QStringLiteral("gamma \u010Dtvrt\u00FD") }));
    PDFOCRExportJob job(&fixture.state, nullptr);

    struct Case
    {
        PDFOCRExportOptions::PageSeparator separator;
        QByteArray expected;
    };
    const QByteArray gamma = QStringLiteral("gamma \u010Dtvrt\u00FD").toUtf8();
    const std::vector<Case> cases =
    {
        { PDFOCRExportOptions::PageSeparator::Label, QByteArray("==== Page 1 ====\nalpha beta\n\n==== Page 3 ====\n") + gamma },
        { PDFOCRExportOptions::PageSeparator::FormFeed, QByteArray("alpha beta\n\n\f") + gamma },
        { PDFOCRExportOptions::PageSeparator::None, QByteArray("alpha beta\n\n") + gamma },
    };

    for (const Case& item : cases)
    {
        PDFOCRExportRequest request = OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Text, fixture.path(QStringLiteral("out.txt")));
        request.options.pageSeparator = item.separator;
        PDFOCRExportReport report;
        QVERIFY(fixture.exportFile(job, request, &report));
        QVERIFY2(report.outcome.isDone(), qPrintable(report.outcome.reason));
        QCOMPARE(OCRExportFixture::read(fixture.path(QStringLiteral("out.txt"))), item.expected);
    }
}

void OCRExportTest::textOptions()
{
    // Frame 96: "Preserve lines" (the line breaks of the recognized lines, else one line per block), "Join words
    // hyphenated at the line end" (only a lowercase continuation), "Normalize Unicode (NFC)"
    OCRExportFixture fixture(1);
    PDFOCRPageResult result;
    result.pageIndex = 0;
    result.state = PDFOCRPageState::Done;
    result.pageFingerprint = QByteArrayLiteral("fp");
    PDFOCRBlock block;
    block.id = result.allocateId();
    const QStringList lineTexts = { QStringLiteral("an exam-"), QStringLiteral("ple of"), QStringLiteral("cafe\u0301") };
    for (int lineIndex = 0; lineIndex < lineTexts.size(); ++lineIndex)
    {
        PDFOCRLine line;
        line.id = result.allocateId();
        const QStringList words = lineTexts[lineIndex].split(QChar(' '));
        for (int i = 0; i < words.size(); ++i)
        {
            PDFOCRWord word;
            word.id = result.allocateId();
            word.text = words[i];
            word.quad = PDFOCRQuad::fromRect(QRectF(20 + 50 * i, 70 - 15 * lineIndex, 40, 10));
            line.words.push_back(word);
        }
        line.updateGeometryFromWords();
        block.lines.push_back(line);
    }
    block.updateGeometryFromLines();
    result.blocks.push_back(block);
    QVERIFY(fixture.state.setPageResult(fixture.state.getRevision(), result));
    PDFOCRExportJob job(&fixture.state, nullptr);

    PDFOCRExportRequest request = OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Text, fixture.path(QStringLiteral("out.txt")));
    request.options.pageSeparator = PDFOCRExportOptions::PageSeparator::None;
    PDFOCRExportReport report;
    QVERIFY(fixture.exportFile(job, request, &report));
    QCOMPARE(OCRExportFixture::read(fixture.path(QStringLiteral("out.txt"))), QStringLiteral("an exam-\nple of\ncafe\u0301").toUtf8());

    request.options.joinHyphenated = true;
    QVERIFY(fixture.exportFile(job, request, &report));
    QCOMPARE(OCRExportFixture::read(fixture.path(QStringLiteral("out.txt"))), QStringLiteral("an example\nof\ncafe\u0301").toUtf8());

    request.options.joinHyphenated = false;
    request.options.preserveLines = false;
    request.options.normalizeNfc = true;
    QVERIFY(fixture.exportFile(job, request, &report));
    QCOMPARE(OCRExportFixture::read(fixture.path(QStringLiteral("out.txt"))), QStringLiteral("an exam- ple of caf\u00E9").toUtf8());
}

void OCRExportTest::tsvColumnsOfTesseract()
{
    // The TSV of Tesseract (renderer TSV of tesseract 4/5): the header of twelve columns, a row of each level - 1 page,
    // 2 block, 3 paragraph, 4 line, 5 word - with the box in the pixels of the export (top-left origin; at 72 DPI the
    // page of 200 x 100 pt is 200 x 100 pixels, the word at (20, 60) pt of 40 x 10 pt has the top 100 - 70 = 30),
    // conf -1 where there is none
    OCRExportFixture fixture(1);
    QVERIFY(fixture.setResult(0, { QStringLiteral("alpha") }));
    PDFOCRExportJob job(&fixture.state, nullptr);

    PDFOCRExportReport report;
    QVERIFY(fixture.exportFile(job, OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Tsv, fixture.path(QStringLiteral("out.tsv"))), &report));
    QVERIFY2(report.outcome.isDone(), qPrintable(report.outcome.reason));
    const QByteArray expected = "level\tpage_num\tblock_num\tpar_num\tline_num\tword_num\tleft\ttop\twidth\theight\tconf\ttext\n"
                                "1\t1\t0\t0\t0\t0\t0\t0\t200\t100\t-1\t\n"
                                "2\t1\t1\t0\t0\t0\t20\t30\t40\t10\t-1\t\n"
                                "3\t1\t1\t1\t0\t0\t20\t30\t40\t10\t-1\t\n"
                                "4\t1\t1\t1\t1\t0\t20\t30\t40\t10\t-1\t\n"
                                "5\t1\t1\t1\t1\t1\t20\t30\t40\t10\t95.000000\talpha\n";
    QCOMPARE(OCRExportFixture::read(fixture.path(QStringLiteral("out.tsv"))), expected);

    // Without the confidence (frame 100 "Include the confidence of the words" off): -1
    PDFOCRExportRequest request = OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Tsv, fixture.path(QStringLiteral("out.tsv")));
    request.options.writeConfidence = false;
    QVERIFY(fixture.exportFile(job, request, &report));
    QVERIFY(OCRExportFixture::read(fixture.path(QStringLiteral("out.tsv"))).endsWith("5\t1\t1\t1\t1\t1\t20\t30\t40\t10\t-1\talpha\n"));

    // 144 DPI: twice the pixels
    request.options.dpi = 144;
    QVERIFY(fixture.exportFile(job, request, &report));
    QVERIFY(OCRExportFixture::read(fixture.path(QStringLiteral("out.tsv"))).endsWith("5\t1\t1\t1\t1\t1\t40\t60\t80\t20\t-1\talpha\n"));
}

void OCRExportTest::tsvFormulaCellsNeutralized()
{
    // SECURITY_TODO item 105 (a), the rule of OWASP "CSV Injection": a text cell a spreadsheet would read as a formula
    // (starting with "=", "+", "-", "@" or their full width forms) starts with an apostrophe; a plain number stays a
    // number ("-3", "+420", "12.5%")
    OCRExportFixture fixture(1);
    QVERIFY(fixture.setResult(0, { QStringLiteral("=HYPERLINK(1) @SUM(A1) +cmd|calc"), QStringLiteral("-3 +420 12.5%"), QStringLiteral("-x \uFF1D1+1 plain") }));
    PDFOCRExportJob job(&fixture.state, nullptr);

    PDFOCRExportReport report;
    QVERIFY(fixture.exportFile(job, OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Tsv, fixture.path(QStringLiteral("out.tsv"))), &report));
    QStringList texts;
    const QList<QByteArray> rows = OCRExportFixture::read(fixture.path(QStringLiteral("out.tsv"))).split('\n');
    for (const QByteArray& row : rows)
    {
        const QList<QByteArray> cells = row.split('\t');
        if (cells.size() == 12 && cells[0] == "5")
        {
            texts << QString::fromUtf8(cells[11]);
        }
    }
    QCOMPARE(texts, QStringList({ QStringLiteral("'=HYPERLINK(1)"), QStringLiteral("'@SUM(A1)"), QStringLiteral("'+cmd|calc"),
                                  QStringLiteral("-3"), QStringLiteral("+420"), QStringLiteral("12.5%"),
                                  QStringLiteral("'-x"), QStringLiteral("'\uFF1D1+1"), QStringLiteral("plain") }));

    // The plain text keeps the words as they are (no spreadsheet reads it)
    PDFOCRExportRequest request = OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Text, fixture.path(QStringLiteral("out.txt")));
    request.options.pageSeparator = PDFOCRExportOptions::PageSeparator::None;
    QVERIFY(fixture.exportFile(job, request, &report));
    QVERIFY(OCRExportFixture::read(fixture.path(QStringLiteral("out.txt"))).startsWith("=HYPERLINK(1) @SUM(A1)"));
}

void OCRExportTest::controlCharactersDropped()
{
    // SECURITY_TODO item 105 (b), XML 1.0 section 2.2 (Char): a control of C0 (but the white space, which becomes a
    // space), DEL, C1 and U+FFFE / U+FFFF never reach a file - a word of a loaded project or of a text layer read back
    OCRExportFixture fixture(1);
    PDFOCRPageResult result;
    result.pageIndex = 0;
    result.state = PDFOCRPageState::Done;
    result.pageFingerprint = QByteArrayLiteral("fp");
    result.pageLabel = QStringLiteral("i\u0007v");
    PDFOCRBlock block;
    block.id = result.allocateId();
    PDFOCRLine line;
    line.id = result.allocateId();
    const QStringList words = { QStringLiteral("a\u0001b\u001Bc"), QStringLiteral("d\u007Fe\u0085f"), QStringLiteral("g\uFFFEh\uFFFF"), QStringLiteral("x\ty"), QStringLiteral("\u0002\u0003") };
    for (int i = 0; i < words.size(); ++i)
    {
        PDFOCRWord word;
        word.id = result.allocateId();
        word.text = words[i];
        word.quad = PDFOCRQuad::fromRect(QRectF(5 + 35 * i, 60, 30, 10));
        line.words.push_back(word);
    }
    line.updateGeometryFromWords();
    block.lines.push_back(line);
    block.updateGeometryFromLines();
    result.blocks.push_back(block);
    QVERIFY(fixture.state.setPageResult(fixture.state.getRevision(), result));
    PDFOCRExportJob job(&fixture.state, nullptr);

    // A word of controls only is no word (blank): four words
    QCOMPARE(job.getFacts(PDFOCRExportRequest::Scope::AllResults, 0).words, qint64(4));

    PDFOCRExportRequest request = OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Text, fixture.path(QStringLiteral("out.txt")));
    PDFOCRExportReport report;
    QVERIFY(fixture.exportFile(job, request, &report));
    QCOMPARE(report.words, qint64(4));
    QCOMPARE(OCRExportFixture::read(fixture.path(QStringLiteral("out.txt"))), QByteArray("==== Page 1 (iv) ====\nabc def gh x y"));

    for (const PDFOCRExportOptions::Format format : { PDFOCRExportOptions::Format::Hocr, PDFOCRExportOptions::Format::Alto, PDFOCRExportOptions::Format::Tsv })
    {
        QVERIFY(fixture.exportFile(job, OCRExportFixture::createRequest(format, fixture.path(QStringLiteral("out.dat"))), &report));
        QVERIFY2(report.outcome.isDone(), qPrintable(report.outcome.reason));
        const QString text = QString::fromUtf8(OCRExportFixture::read(fixture.path(QStringLiteral("out.dat"))));
        for (const QChar character : text)
        {
            const char16_t unit = character.unicode();
            QVERIFY2(!((unit < 0x20 && unit != u'\t' && unit != u'\n' && unit != u'\r') || (unit >= 0x7F && unit <= 0x9F) || unit == 0xFFFE || unit == 0xFFFF),
                     qPrintable(QStringLiteral("U+%1").arg(int(unit), 4, 16, QChar('0'))));
        }
        QVERIFY(text.contains(QStringLiteral("abc")));
        QVERIFY(text.contains(QStringLiteral("def")));
    }
}

void OCRExportTest::hocrAndAltoAreWellFormed()
{
    // hOCR 1.2 (XHTML: the pages "ocr_page", the words "ocrx_word", the meta "ocr-number-of-pages") and ALTO 4 (the
    // namespace http://www.loc.gov/standards/alto/ns-v4#, a Page of each page, a String of each word with CONTENT)
    // are well-formed XML, also with the characters XML must escape
    OCRExportFixture fixture(3);
    QVERIFY(fixture.setResult(0, { QStringLiteral("a<b c&d"), QStringLiteral("\"e\" f'") }));
    QVERIFY(fixture.setResult(2, { QStringLiteral("g") }));
    PDFOCRExportJob job(&fixture.state, nullptr);

    PDFOCRExportReport report;
    QVERIFY(fixture.exportFile(job, OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Hocr, fixture.path(QStringLiteral("out.hocr"))), &report));
    {
        QXmlStreamReader reader(OCRExportFixture::read(fixture.path(QStringLiteral("out.hocr"))));
        QStringList words;
        int pages = 0;
        QString pageCount;
        while (!reader.atEnd())
        {
            if (reader.readNext() == QXmlStreamReader::StartElement)
            {
                const QString classes = reader.attributes().value(QStringLiteral("class")).toString();
                if (classes == QStringLiteral("ocr_page"))
                {
                    ++pages;
                }
                else if (classes == QStringLiteral("ocrx_word"))
                {
                    words << reader.readElementText();
                }
                else if (reader.name() == QStringLiteral("meta") && reader.attributes().value(QStringLiteral("name")) == QStringLiteral("ocr-number-of-pages"))
                {
                    pageCount = reader.attributes().value(QStringLiteral("content")).toString();
                }
            }
        }
        QVERIFY2(!reader.hasError(), qPrintable(reader.errorString()));
        QCOMPARE(pages, 2);
        QCOMPARE(pageCount, QStringLiteral("2"));
        QCOMPARE(words, QStringList({ QStringLiteral("a<b"), QStringLiteral("c&d"), QStringLiteral("\"e\""), QStringLiteral("f'"), QStringLiteral("g") }));
    }

    QVERIFY(fixture.exportFile(job, OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Alto, fixture.path(QStringLiteral("out.xml"))), &report));
    {
        QXmlStreamReader reader(OCRExportFixture::read(fixture.path(QStringLiteral("out.xml"))));
        QStringList words;
        QStringList pages;
        while (!reader.atEnd())
        {
            if (reader.readNext() == QXmlStreamReader::StartElement)
            {
                QCOMPARE(reader.namespaceUri().toString(), QStringLiteral("http://www.loc.gov/standards/alto/ns-v4#"));
                if (reader.name() == QStringLiteral("Page"))
                {
                    pages << reader.attributes().value(QStringLiteral("PHYSICAL_IMG_NR")).toString();
                }
                else if (reader.name() == QStringLiteral("String"))
                {
                    words << reader.attributes().value(QStringLiteral("CONTENT")).toString();
                }
            }
        }
        QVERIFY2(!reader.hasError(), qPrintable(reader.errorString()));
        QCOMPARE(pages, QStringList({ QStringLiteral("1"), QStringLiteral("3") }));
        QCOMPARE(words, QStringList({ QStringLiteral("a<b"), QStringLiteral("c&d"), QStringLiteral("\"e\""), QStringLiteral("f'"), QStringLiteral("g") }));
    }
}

// -------------------------------------------------------------------------
// The files
// -------------------------------------------------------------------------

void OCRExportTest::filePerPage()
{
    // Frame 100 "One file per page": a file of each exported page, the physical page number appended to the name with
    // at least three digits ("book.hocr" -> "book_p001.hocr"); the plain text has no such option (one file)
    OCRExportFixture fixture(3);
    QVERIFY(fixture.setResult(0, { QStringLiteral("alpha") }));
    QVERIFY(fixture.setResult(2, { QStringLiteral("gamma") }));
    PDFOCRExportJob job(&fixture.state, nullptr);

    PDFOCRExportRequest request = OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Hocr, fixture.path(QStringLiteral("book.hocr")));
    request.options.isFilePerPage = true;
    PDFOCRExportReport report;
    QVERIFY(fixture.exportFile(job, request, &report));
    QVERIFY2(report.outcome.isDone(), qPrintable(report.outcome.reason));
    QCOMPARE(report.files, QStringList({ fixture.path(QStringLiteral("book_p001.hocr")), fixture.path(QStringLiteral("book_p003.hocr")) }));
    QCOMPARE(fixture.files(), QStringList({ QStringLiteral("book_p001.hocr"), QStringLiteral("book_p003.hocr") }));
    QVERIFY(QString::fromUtf8(OCRExportFixture::read(fixture.path(QStringLiteral("book_p001.hocr")))).contains(QStringLiteral(">alpha<")));
    QVERIFY(!QString::fromUtf8(OCRExportFixture::read(fixture.path(QStringLiteral("book_p001.hocr")))).contains(QStringLiteral(">gamma<")));
    QVERIFY(QString::fromUtf8(OCRExportFixture::read(fixture.path(QStringLiteral("book_p003.hocr")))).contains(QStringLiteral(">gamma<")));

    PDFOCRExportRequest textRequest = OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Text, fixture.path(QStringLiteral("book.txt")));
    textRequest.options.isFilePerPage = true;
    QVERIFY(fixture.exportFile(job, textRequest, &report));
    QCOMPARE(report.files, QStringList({ fixture.path(QStringLiteral("book.txt")) }));
}

void OCRExportTest::writeErrorLeavesNoFile()
{
    // Frame 99: a file that cannot be written is a write error with the file and the reason; nothing stays under the
    // final name; the job never makes a folder
    OCRExportFixture fixture(1);
    QVERIFY(fixture.setResult(0, { QStringLiteral("alpha") }));
    PDFOCRExportJob job(&fixture.state, nullptr);

    const QString fileName = fixture.path(QStringLiteral("missing/out.txt"));
    PDFOCRExportReport report;
    QVERIFY(fixture.exportFile(job, OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Text, fileName), &report));
    QCOMPARE(report.outcome.status, PDFOCRPartStatus::Failed);
    QVERIFY(report.isWriteError);
    QCOMPARE(report.failedFileName, fileName);
    QVERIFY(report.outcome.reason.contains(QDir::toNativeSeparators(fileName)));
    QVERIFY(report.files.isEmpty());
    QVERIFY(report.exportedPageList.empty());
    QCOMPARE(fixture.files(), QStringList());
}

void OCRExportTest::filePerPageErrorRemovesTheWrittenFiles()
{
    // "One file per page": when file N cannot be written (here a folder has its name), the export stops and the files
    // 1 to N - 1 it wrote are removed again - nothing of the export stays
    OCRExportFixture fixture(3);
    QVERIFY(fixture.setResult(0, { QStringLiteral("alpha") }));
    QVERIFY(fixture.setResult(1, { QStringLiteral("beta") }));
    QVERIFY(fixture.setResult(2, { QStringLiteral("gamma") }));
    QVERIFY(QDir(fixture.directory.path()).mkdir(QStringLiteral("book_p002.xml")));
    PDFOCRExportJob job(&fixture.state, nullptr);

    PDFOCRExportRequest request = OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Alto, fixture.path(QStringLiteral("book.xml")));
    request.options.isFilePerPage = true;
    PDFOCRExportReport report;
    QVERIFY(fixture.exportFile(job, request, &report));
    QCOMPARE(report.outcome.status, PDFOCRPartStatus::Failed);
    QVERIFY(report.isWriteError);
    QCOMPARE(report.failedFileName, fixture.path(QStringLiteral("book_p002.xml")));
    QCOMPARE(fixture.files(), QStringList({ QStringLiteral("book_p002.xml") }));
}

void OCRExportTest::existingFileReplaced()
{
    // The job overwrites a file because the user chose its name (the dialog asked before)
    OCRExportFixture fixture(1);
    QVERIFY(fixture.setResult(0, { QStringLiteral("alpha") }));
    {
        QFile file(fixture.path(QStringLiteral("out.txt")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("an older and longer content");
    }
    PDFOCRExportJob job(&fixture.state, nullptr);
    PDFOCRExportRequest request = OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Text, fixture.path(QStringLiteral("out.txt")));
    request.options.pageSeparator = PDFOCRExportOptions::PageSeparator::None;
    PDFOCRExportReport report;
    QVERIFY(fixture.exportFile(job, request, &report));
    QCOMPARE(OCRExportFixture::read(fixture.path(QStringLiteral("out.txt"))), QByteArray("alpha"));
}

void OCRExportTest::canceledExportLeavesNoFile()
{
    // A canceled export: finished once with Canceled at once, no file stays (the work ends by itself)
    OCRExportFixture fixture(40);
    for (PDFInteger pageIndex = 0; pageIndex < 40; ++pageIndex)
    {
        QVERIFY(fixture.setResult(pageIndex, { QStringLiteral("alpha beta gamma delta"), QStringLiteral("epsilon zeta eta") }));
    }
    PDFOCRExportJob job(&fixture.state, nullptr);
    PDFOCRExportRequest request = OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Hocr, fixture.path(QStringLiteral("book.hocr")));
    request.options.isFilePerPage = true;

    QSignalSpy spy(&job, &PDFOCRExportJob::finished);
    QVERIFY(job.start(request).isDone());
    QVERIFY(job.isRunning());

    // At least one file is written (its holder must remove it); the event loop does not run, so the job still runs
    QVERIFY(OCRExportFixture::waitForWrittenPage(job));
    job.cancel();
    QVERIFY(!job.isRunning());
    QCOMPARE(spy.size(), 1);
    QCOMPARE(spy.front().front().value<PDFOCRExportReport>().outcome.status, PDFOCRPartStatus::Canceled);
    QVERIFY(spy.front().front().value<PDFOCRExportReport>().files.isEmpty());

    QVERIFY(OCRExportFixture::waitForWorks());
    QCoreApplication::processEvents();
    QCOMPARE(spy.size(), 1);
    QCOMPARE(fixture.files(), QStringList());
}

void OCRExportTest::newRevisionCancels()
{
    // A new revision of the document cancels the running export (the contract of the header): finished with
    // Canceled, its files are removed, a late result reaches nobody
    OCRExportFixture fixture(40);
    for (PDFInteger pageIndex = 0; pageIndex < 40; ++pageIndex)
    {
        QVERIFY(fixture.setResult(pageIndex, { QStringLiteral("alpha beta gamma delta") }));
    }
    PDFOCRExportJob job(&fixture.state, nullptr);
    PDFOCRExportRequest request = OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Alto, fixture.path(QStringLiteral("book.xml")));
    request.options.isFilePerPage = true;

    QSignalSpy spy(&job, &PDFOCRExportJob::finished);
    QVERIFY(job.start(request).isDone());
    QVERIFY(OCRExportFixture::waitForWrittenPage(job));
    fixture.setRevision(true);
    QCOMPARE(spy.size(), 1);
    QCOMPARE(spy.front().front().value<PDFOCRExportReport>().outcome.status, PDFOCRPartStatus::Canceled);
    QVERIFY(!job.isRunning());

    QVERIFY(OCRExportFixture::waitForWorks());
    QCoreApplication::processEvents();
    QCOMPARE(spy.size(), 1);
    QCOMPARE(fixture.files(), QStringList());
}

void OCRExportTest::oneExportAtATime()
{
    OCRExportFixture fixture(20);
    for (PDFInteger pageIndex = 0; pageIndex < 20; ++pageIndex)
    {
        QVERIFY(fixture.setResult(pageIndex, { QStringLiteral("alpha beta") }));
    }
    PDFOCRExportJob job(&fixture.state, nullptr);
    QSignalSpy spy(&job, &PDFOCRExportJob::finished);
    QVERIFY(job.start(OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Tsv, fixture.path(QStringLiteral("a.tsv")))).isDone());
    QCOMPARE(job.start(OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Tsv, fixture.path(QStringLiteral("b.tsv")))).status, PDFOCRPartStatus::Refused);
    QVERIFY(spy.wait(OCRExportFixture::timeout()));
    QCOMPARE(spy.size(), 1);
    QVERIFY(spy.front().front().value<PDFOCRExportReport>().outcome.isDone());
    QCOMPARE(fixture.files(), QStringList({ QStringLiteral("a.tsv") }));
}

void OCRExportTest::optionsOutOfRangeRefused()
{
    // PDFOCRExportOptions: the resolution of the coordinates is 0 (of the recognition) or 72 - 1200 DPI; a value
    // outside of its range refuses the export (never clamped silently); the plain text does not read it
    OCRExportFixture fixture(1);
    QVERIFY(fixture.setResult(0, { QStringLiteral("alpha") }));
    PDFOCRExportJob job(&fixture.state, nullptr);

    for (const int dpi : { 71, 1201, -1 })
    {
        PDFOCRExportRequest request = OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Hocr, fixture.path(QStringLiteral("out.hocr")));
        request.options.dpi = dpi;
        QCOMPARE(job.start(request).status, PDFOCRPartStatus::Refused);
    }
    QCOMPARE(fixture.files(), QStringList());

    for (const int dpi : { 0, 72, 1200 })
    {
        PDFOCRExportRequest request = OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Hocr, fixture.path(QStringLiteral("out.hocr")));
        request.options.dpi = dpi;
        PDFOCRExportReport report;
        QVERIFY(fixture.exportFile(job, request, &report));
        QVERIFY(report.outcome.isDone());
    }

    PDFOCRExportRequest textRequest = OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Text, fixture.path(QStringLiteral("out.txt")));
    textRequest.options.dpi = 5;
    PDFOCRExportReport report;
    QVERIFY(fixture.exportFile(job, textRequest, &report));
    QVERIFY(report.outcome.isDone());
}

void OCRExportTest::fileNameChecked()
{
    // The name of the file is checked before a file is opened: a plain name in an absolute folder - no relative
    // path, no character no file system allows, no reserved name of a device of Windows, no name too long
    OCRExportFixture fixture(1);
    QVERIFY(fixture.setResult(0, { QStringLiteral("alpha") }));
    PDFOCRExportJob job(&fixture.state, nullptr);

    const QString folder = fixture.directory.path() + QChar('/');
    const QStringList names = { QStringLiteral("relative.txt"), folder + QStringLiteral("CON.txt"), folder + QStringLiteral("a?b.txt"),
                                folder + QStringLiteral("a:b.txt"), folder + QStringLiteral("a|b.txt"), folder + QStringLiteral("trailing."),
                                folder + QString(256, QChar('x')), QString() };
    for (const QString& name : names)
    {
        QCOMPARE(job.start(OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Text, name)).status, PDFOCRPartStatus::Refused);
    }
    QVERIFY(!job.isRunning());
    QCOMPARE(fixture.files(), QStringList());
}

// -------------------------------------------------------------------------
// What it is and what it never does
// -------------------------------------------------------------------------

void OCRExportTest::reportOfTheExport()
{
    // Frame 102: the counts and the three lists of the done dialog, the files; the reasons of the skipped pages
    OCRExportFixture fixture(5, true, true);
    QVERIFY(fixture.setResult(0, { QStringLiteral("alpha beta") }));
    QVERIFY(fixture.setResult(1, { QStringLiteral("gamma") }));
    QVERIFY(fixture.setResult(2, { }));
    fixture.state.setCheckedPages({ 0, 1, 2, 3 });
    PDFOCRExportJob job(&fixture.state, nullptr);

    PDFOCRExportReport report;
    QVERIFY(fixture.exportFile(job, OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Text, fixture.path(QStringLiteral("out.txt")), PDFOCRExportRequest::Scope::CheckedPages), &report));
    QVERIFY(report.outcome.isDone());
    QCOMPARE(report.exportedPageList, std::vector<PDFInteger>({ 0, 1 }));
    QCOMPARE(report.exportedPages, 2);
    QCOMPARE(report.words, qint64(3));
    QCOMPARE(report.noTextPageList, std::vector<PDFInteger>({ 2 }));
    QCOMPARE(report.noTextPages, 1);
    QCOMPARE(report.skippedPages.size(), size_t(1));
    QCOMPARE(report.skippedPages.front().first, PDFInteger(3));
    QVERIFY(!report.skippedPages.front().second.isEmpty());
    QCOMPARE(report.files, QStringList({ fixture.path(QStringLiteral("out.txt")) }));
    QVERIFY(report.isSourceEncrypted);
    QVERIFY(!report.isWriteError);
    QCOMPARE(job.getDone(), qint64(0));
    QVERIFY(!job.isRunning());
}

void OCRExportTest::exportChangesNothing()
{
    // The export never changes the state, the session or the document; it is no unsaved work and saves none
    OCRExportFixture fixture(2);
    QVERIFY(fixture.setResult(0, { QStringLiteral("alpha beta") }));
    QVERIFY(fixture.setResult(1, { QStringLiteral("gamma") }));
    QVERIFY(fixture.state.hasUnsavedWork());
    const quint64 revision = fixture.state.getRevision();
    const PDFOCRPageResult before = *fixture.state.getSession()->getPage(0);
    const QString undoText = fixture.state.getSession()->getUndoText();
    const bool isUnapplied = fixture.state.hasUnappliedResults();

    QSignalSpy pageSpy(&fixture.state, &PDFOCRDocumentState::pageChanged);
    QSignalSpy pagesSpy(&fixture.state, &PDFOCRDocumentState::pagesChanged);
    QSignalSpy undoSpy(&fixture.state, &PDFOCRDocumentState::undoRedoChanged);
    PDFOCRExportJob job(&fixture.state, nullptr);
    PDFOCRExportReport report;
    QVERIFY(fixture.exportFile(job, OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Alto, fixture.path(QStringLiteral("out.xml"))), &report));
    QVERIFY(report.outcome.isDone());

    QCOMPARE(fixture.state.getRevision(), revision);
    QVERIFY(fixture.state.hasUnsavedWork());
    QCOMPARE(fixture.state.isPageWorkUnsaved(0), true);
    QCOMPARE(fixture.state.hasUnappliedResults(), isUnapplied);
    QVERIFY(*fixture.state.getSession()->getPage(0) == before);
    QCOMPARE(fixture.state.getSession()->getUndoText(), undoText);
    QCOMPARE(pageSpy.size(), 0);
    QCOMPARE(pagesSpy.size(), 0);
    QCOMPARE(undoSpy.size(), 0);
}

// -------------------------------------------------------------------------
// Stage O4, the fix wave
// -------------------------------------------------------------------------

void OCRExportTest::failedExportKeepsTheReplacedFiles()
{
    // R12a-3: "One file per page" into a folder with the files of an earlier export, the replace was answered; page 2
    // cannot be written (a folder has its name) - the export fails and the user's old page 1 is still there, nothing
    // else is left (the files are written beside their targets and renamed only when all are written)
    OCRExportFixture fixture(3);
    QVERIFY(fixture.setResult(0, { QStringLiteral("alpha") }));
    QVERIFY(fixture.setResult(1, { QStringLiteral("beta") }));
    QVERIFY(fixture.setResult(2, { QStringLiteral("gamma") }));
    {
        QFile file(fixture.path(QStringLiteral("book_p001.xml")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("old");
    }
    QVERIFY(QDir(fixture.directory.path()).mkdir(QStringLiteral("book_p002.xml")));
    PDFOCRExportJob job(&fixture.state, nullptr);

    PDFOCRExportRequest request = OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Alto, fixture.path(QStringLiteral("book.xml")));
    request.options.isFilePerPage = true;
    PDFOCRExportReport report;
    QVERIFY(fixture.exportFile(job, request, &report));
    QCOMPARE(report.outcome.status, PDFOCRPartStatus::Failed);
    QVERIFY(report.isWriteError);
    QCOMPARE(report.failedFileName, fixture.path(QStringLiteral("book_p002.xml")));
    QCOMPARE(OCRExportFixture::read(fixture.path(QStringLiteral("book_p001.xml"))), QByteArray("old"));
    QCOMPARE(fixture.files(), QStringList({ QStringLiteral("book_p001.xml"), QStringLiteral("book_p002.xml") }));
}

void OCRExportTest::canceledExportKeepsTheReplacedFiles()
{
    // R12a-3: a cancel and a new revision after the first page was written leave the user's old file of that page
    // as it was, and no file of the export
    for (const bool isRevision : { false, true })
    {
        OCRExportFixture fixture(40);
        for (PDFInteger pageIndex = 0; pageIndex < 40; ++pageIndex)
        {
            QVERIFY(fixture.setResult(pageIndex, { QStringLiteral("alpha beta gamma delta"), QStringLiteral("epsilon zeta eta") }));
        }
        {
            QFile file(fixture.path(QStringLiteral("book_p001.hocr")));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("old");
        }
        PDFOCRExportJob job(&fixture.state, nullptr);
        PDFOCRExportRequest request = OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Hocr, fixture.path(QStringLiteral("book.hocr")));
        request.options.isFilePerPage = true;

        QSignalSpy spy(&job, &PDFOCRExportJob::finished);
        QVERIFY(job.start(request).isDone());
        QVERIFY(OCRExportFixture::waitForWrittenPage(job));
        if (isRevision)
        {
            fixture.setRevision(true);
        }
        else
        {
            job.cancel();
        }
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy.front().front().value<PDFOCRExportReport>().outcome.status, PDFOCRPartStatus::Canceled);

        QVERIFY(OCRExportFixture::waitForWorks());
        QCoreApplication::processEvents();
        QCOMPARE(fixture.files(), QStringList({ QStringLiteral("book_p001.hocr") }));
        QCOMPARE(OCRExportFixture::read(fixture.path(QStringLiteral("book_p001.hocr"))), QByteArray("old"));
    }
}

void OCRExportTest::failedRenameRestoresTheReplacedFiles()
{
    // R12a-3: the renames onto the targets fail midway (the old file of page 2 is held open, so it cannot be replaced):
    // the file of page 1 already renamed is taken back and the user's old page 1 restored; the reason names page 2
    OCRExportFixture fixture(2);
    QVERIFY(fixture.setResult(0, { QStringLiteral("alpha") }));
    QVERIFY(fixture.setResult(1, { QStringLiteral("beta") }));
    for (const char* name : { "book_p001.tsv", "book_p002.tsv" })
    {
        QFile file(fixture.path(QLatin1String(name)));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(name);
    }
    PDFOCRExportJob job(&fixture.state, nullptr);
    PDFOCRExportRequest request = OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Tsv, fixture.path(QStringLiteral("book.tsv")));
    request.options.isFilePerPage = true;

    QFile held(fixture.path(QStringLiteral("book_p002.tsv")));
    QVERIFY(held.open(QIODevice::ReadOnly));
    if (QFile::rename(fixture.path(QStringLiteral("book_p002.tsv")), fixture.path(QStringLiteral("probe.tsv"))))
    {
        // The file system lets a held file be renamed: the failure cannot be made here
        QVERIFY(QFile::rename(fixture.path(QStringLiteral("probe.tsv")), fixture.path(QStringLiteral("book_p002.tsv"))));
        held.close();
        QSKIP("A file held open can be renamed on this file system");
    }

    PDFOCRExportReport report;
    QVERIFY(fixture.exportFile(job, request, &report));
    held.close();
    QCOMPARE(report.outcome.status, PDFOCRPartStatus::Failed);
    QVERIFY(report.isWriteError);
    QCOMPARE(report.failedFileName, fixture.path(QStringLiteral("book_p002.tsv")));
    QCOMPARE(OCRExportFixture::read(fixture.path(QStringLiteral("book_p001.tsv"))), QByteArray("book_p001.tsv"));
    QCOMPARE(OCRExportFixture::read(fixture.path(QStringLiteral("book_p002.tsv"))), QByteArray("book_p002.tsv"));
    QCOMPARE(fixture.files(), QStringList({ QStringLiteral("book_p001.tsv"), QStringLiteral("book_p002.tsv") }));
}

void OCRExportTest::tsvSignOnlyCellsKept()
{
    // C-9 (the rule of R12a): a cell starting with a formula sign is prefixed UNLESS it is a plain number or holds no
    // character but formula signs - a formula without an operand evaluates nothing (a dash, a separator); a digit is an
    // operand, so "--1" (evaluated to 1) is prefixed
    OCRExportFixture fixture(1);
    QVERIFY(fixture.setResult(0, { QStringLiteral("- -- +- @ --1 -x =1+1 +420 -12.5") }));
    PDFOCRExportJob job(&fixture.state, nullptr);

    PDFOCRExportReport report;
    QVERIFY(fixture.exportFile(job, OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Tsv, fixture.path(QStringLiteral("out.tsv"))), &report));
    QStringList texts;
    for (const QByteArray& row : OCRExportFixture::read(fixture.path(QStringLiteral("out.tsv"))).split('\n'))
    {
        const QList<QByteArray> cells = row.split('\t');
        if (cells.size() == 12 && cells[0] == "5")
        {
            texts << QString::fromUtf8(cells[11]);
        }
    }
    QCOMPARE(texts, QStringList({ QStringLiteral("-"), QStringLiteral("--"), QStringLiteral("+-"), QStringLiteral("@"), QStringLiteral("'--1"),
                                  QStringLiteral("'-x"), QStringLiteral("'=1+1"), QStringLiteral("+420"), QStringLiteral("-12.5") }));
}

void OCRExportTest::fileNameWithTheSuffixOfTheFormat()
{
    // R12b-14: the file keeps the suffix of its format (a typed "notes.bat" is never a script); compared without
    // case; the report names the format
    using Format = PDFOCRExportOptions::Format;
    QCOMPARE(PDFOCRExportJob::getFileNameWithExtension(QStringLiteral("D:/out/notes.bat"), Format::Text), QStringLiteral("D:/out/notes.bat.txt"));
    QCOMPARE(PDFOCRExportJob::getFileNameWithExtension(QStringLiteral("D:/out/notes.TXT"), Format::Text), QStringLiteral("D:/out/notes.TXT"));
    QCOMPARE(PDFOCRExportJob::getFileNameWithExtension(QStringLiteral("D:/out/report"), Format::Hocr), QStringLiteral("D:/out/report.hocr"));
    QCOMPARE(PDFOCRExportJob::getFileNameWithExtension(QStringLiteral("D:/out/report.hocr"), Format::Alto), QStringLiteral("D:/out/report.hocr.xml"));
    QCOMPARE(PDFOCRExportJob::getFileNameWithExtension(QStringLiteral("D:/out/words"), Format::Tsv), QStringLiteral("D:/out/words.tsv"));
    QCOMPARE(PDFOCRExportJob::getFileNameWithExtension(QString(), Format::Tsv), QString());

    OCRExportFixture fixture(1);
    QVERIFY(fixture.setResult(0, { QStringLiteral("alpha") }));
    PDFOCRExportJob job(&fixture.state, nullptr);
    PDFOCRExportReport report;
    QVERIFY(fixture.exportFile(job, OCRExportFixture::createRequest(Format::Alto, fixture.path(QStringLiteral("out.xml"))), &report));
    QCOMPARE(report.format, Format::Alto);
}

void OCRExportTest::readOnlyTargetRefused()
{
    // R12c-5: a read-only target is refused before anything is written, with its reason (as QSaveFile refused it before
    // the two-phase commit; no permission of a file of the user is changed): the TXT file and page 2 of "One file per
    // page" - the folder holds only the old files afterwards, with their old content. The row makes the files
    // writable again before its folder is removed.
    OCRExportFixture fixture(3);
    QVERIFY(fixture.setResult(0, { QStringLiteral("alpha") }));
    QVERIFY(fixture.setResult(1, { QStringLiteral("beta") }));
    QVERIFY(fixture.setResult(2, { QStringLiteral("gamma") }));
    const QStringList oldFiles = { QStringLiteral("book.txt"), QStringLiteral("book_p001.xml"), QStringLiteral("book_p002.xml") };
    for (const QString& name : oldFiles)
    {
        QFile file(fixture.path(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("old");
    }
    const QFile::Permissions readOnly = QFile::ReadOwner | QFile::ReadUser | QFile::ReadGroup | QFile::ReadOther;
    auto writableAgain = qScopeGuard([&fixture, &oldFiles]()
    {
        for (const QString& name : oldFiles)
        {
            QFile::setPermissions(fixture.path(name), QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser);
        }
    });
    QVERIFY(QFile::setPermissions(fixture.path(QStringLiteral("book.txt")), readOnly));
    QVERIFY(QFile::setPermissions(fixture.path(QStringLiteral("book_p002.xml")), readOnly));
    QVERIFY(!QFileInfo(fixture.path(QStringLiteral("book.txt"))).isWritable());

    PDFOCRExportJob job(&fixture.state, nullptr);
    PDFOCRExportReport report;
    QVERIFY(fixture.exportFile(job, OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Text, fixture.path(QStringLiteral("book.txt"))), &report));
    QCOMPARE(report.outcome.status, PDFOCRPartStatus::Failed);
    QVERIFY(report.isWriteError);
    QCOMPARE(report.failedFileName, fixture.path(QStringLiteral("book.txt")));
    QCOMPARE(report.outcome.reason, QStringLiteral("The file cannot be written: %1 is read-only. Choose another folder or another name.").arg(QDir::toNativeSeparators(fixture.path(QStringLiteral("book.txt")))));
    QCOMPARE(fixture.files(), oldFiles);
    QCOMPARE(OCRExportFixture::read(fixture.path(QStringLiteral("book.txt"))), QByteArray("old"));

    PDFOCRExportRequest perPage = OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Alto, fixture.path(QStringLiteral("book.xml")));
    perPage.options.isFilePerPage = true;
    QVERIFY(fixture.exportFile(job, perPage, &report));
    QCOMPARE(report.outcome.status, PDFOCRPartStatus::Failed);
    QCOMPARE(report.failedFileName, fixture.path(QStringLiteral("book_p002.xml")));
    QCOMPARE(fixture.files(), oldFiles);
    QCOMPARE(OCRExportFixture::read(fixture.path(QStringLiteral("book_p001.xml"))), QByteArray("old"));

    // Writable again: the same export replaces the files and leaves no backup
    writableAgain.dismiss();
    for (const QString& name : oldFiles)
    {
        QVERIFY(QFile::setPermissions(fixture.path(name), QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser));
    }
    QVERIFY(fixture.exportFile(job, OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Text, fixture.path(QStringLiteral("book.txt"))), &report));
    QVERIFY2(report.outcome.isDone(), qPrintable(report.outcome.reason));
    QVERIFY(report.notice.isEmpty());
    QCOMPARE(fixture.files(), oldFiles);
    QVERIFY(OCRExportFixture::read(fixture.path(QStringLiteral("book.txt"))) != QByteArray("old"));
}

void OCRExportTest::readOnlyTargetRefusedAtTheStart()
{
    // The check at the START of the work: a target that is read-only from the beginning is refused before anything is
    // formatted or written. The event loop does not run until the work has ended, so the commit (in the thread of the
    // job) has not begun - and no temporary file is there
    OCRExportFixture fixture(3);
    for (PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        QVERIFY(fixture.setResult(pageIndex, { QStringLiteral("alpha") }));
    }
    const QString target = fixture.path(QStringLiteral("book_p002.xml"));
    QVERIFY(OCRExportFixture::writeOld(target));
    QVERIFY(OCRExportFixture::setReadOnly(target, true));
    auto writableAgain = qScopeGuard([&target]() { OCRExportFixture::setReadOnly(target, false); });

    PDFOCRExportRequest request = OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Alto, fixture.path(QStringLiteral("book.xml")));
    request.options.isFilePerPage = true;
    PDFOCRExportJob job(&fixture.state, nullptr);
    QSignalSpy spy(&job, &PDFOCRExportJob::finished);
    QVERIFY(job.start(request).isDone());
    QVERIFY(OCRExportFixture::waitForWorks());
    QCOMPARE(fixture.files(), QStringList({ QStringLiteral("book_p002.xml") }));
    QCOMPARE(job.getDone(), qint64(0));

    QVERIFY(spy.wait(OCRExportFixture::timeout()));
    const PDFOCRExportReport report = spy.front().front().value<PDFOCRExportReport>();
    QCOMPARE(report.outcome.status, PDFOCRPartStatus::Failed);
    QVERIFY(report.isWriteError);
    QCOMPARE(report.failedFileName, target);
}

void OCRExportTest::targetMadeReadOnlyRefusedAtTheRename()
{
    // The check at the RENAME: the target of page 2 is made read-only after the work has checked and written every
    // page and before the commit (the event loop does not run between them). Nothing is renamed - also not page 1,
    // which comes first -, the temporary files are gone and the old files are what they were
    OCRExportFixture fixture(3);
    for (PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        QVERIFY(fixture.setResult(pageIndex, { QStringLiteral("alpha") }));
    }
    const QStringList oldFiles = { QStringLiteral("book_p001.xml"), QStringLiteral("book_p002.xml") };
    for (const QString& name : oldFiles)
    {
        QVERIFY(OCRExportFixture::writeOld(fixture.path(name)));
    }
    const QString target = fixture.path(QStringLiteral("book_p002.xml"));

    PDFOCRExportRequest request = OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Alto, fixture.path(QStringLiteral("book.xml")));
    request.options.isFilePerPage = true;
    PDFOCRExportJob job(&fixture.state, nullptr);
    QSignalSpy spy(&job, &PDFOCRExportJob::finished);
    QVERIFY(job.start(request).isDone());
    QVERIFY(OCRExportFixture::waitForWorks());

    // The check at the start let it pass: the three pages are written under temporary names
    QCOMPARE(job.getDone(), qint64(3));
    QCOMPARE(fixture.files().size(), qsizetype(5));
    QVERIFY(spy.isEmpty());

    QVERIFY(OCRExportFixture::setReadOnly(target, true));
    auto writableAgain = qScopeGuard([&target]() { OCRExportFixture::setReadOnly(target, false); });
    QVERIFY(spy.wait(OCRExportFixture::timeout()));
    const PDFOCRExportReport report = spy.front().front().value<PDFOCRExportReport>();
    QCOMPARE(report.outcome.status, PDFOCRPartStatus::Failed);
    QVERIFY(report.isWriteError);
    QCOMPARE(report.failedFileName, target);
    QCOMPARE(report.outcome.reason, QStringLiteral("The file cannot be written: %1 is read-only. Choose another folder or another name.").arg(QDir::toNativeSeparators(target)));
    QVERIFY(report.files.isEmpty());
    QCOMPARE(fixture.files(), oldFiles);
    for (const QString& name : oldFiles)
    {
        QCOMPARE(OCRExportFixture::read(fixture.path(name)), QByteArray("old"));
    }
}

void OCRExportTest::backupThatCannotBeRemovedIsNamed()
{
    // R12c-5: every file is in place, but the replaced one cannot be removed: the export is done and its notice names
    // where the old file is kept. On Windows a program file mapped as an image can be renamed and not deleted: the old
    // file is a copy of this test program, mapped by the row itself (no other program; nothing of it is run). Elsewhere
    // a folder that allows the rename allows the removal too: there the notice stays empty.
    OCRExportFixture fixture(1);
    QVERIFY(fixture.setResult(0, { QStringLiteral("alpha") }));
    const QString target = fixture.path(QStringLiteral("book.txt"));
    QVERIFY(QFile::copy(QCoreApplication::applicationFilePath(), target));
    const QByteArray oldData = OCRExportFixture::read(target);
    QVERIFY(!oldData.isEmpty());

#ifdef Q_OS_WIN
    const std::wstring nativeName = QDir::toNativeSeparators(target).toStdWString();
    const HANDLE file = CreateFileW(nativeName.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    QVERIFY(file != INVALID_HANDLE_VALUE);
    const HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY | SEC_IMAGE, 0, 0, nullptr);
    CloseHandle(file);
    QVERIFY(mapping);
    void* view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
    CloseHandle(mapping);
    QVERIFY(view);
    auto unmap = qScopeGuard([view]() { UnmapViewOfFile(view); });
#endif

    PDFOCRExportJob job(&fixture.state, nullptr);
    PDFOCRExportReport report;
    QVERIFY(fixture.exportFile(job, OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Text, target), &report));
    QVERIFY2(report.outcome.isDone(), qPrintable(report.outcome.reason));
    QCOMPARE(report.files, QStringList({ target }));
    QVERIFY(OCRExportFixture::read(target).contains("alpha"));

#ifdef Q_OS_WIN
    const QStringList files = fixture.files();
    QCOMPARE(files.size(), qsizetype(2));
    const QString backup = fixture.path(files[0] == QStringLiteral("book.txt") ? files[1] : files[0]);
    QCOMPARE(report.notice, QStringLiteral("The replaced files are kept as: %1").arg(QDir::toNativeSeparators(backup)));
    QVERIFY(OCRExportFixture::read(backup) == oldData);
#else
    QVERIFY(report.notice.isEmpty());
    QCOMPARE(fixture.files(), QStringList({ QStringLiteral("book.txt") }));
#endif
}

bool OCRExportTest::createDanglingFolderLink(const QString& aim, const QString& link)
{
    if (!QDir().mkpath(aim))
    {
        return false;
    }

#ifdef Q_OS_WIN
    // A junction: a mount point reparse point (IO_REPARSE_TAG_MOUNT_POINT) on an empty folder, its data naming the aim as
    // "\??\<path>" and as its print name (the layout of REPARSE_DATA_BUFFER / MountPointReparseBuffer)
    struct MountPointBuffer
    {
        DWORD reparseTag;
        WORD reparseDataLength;
        WORD reserved;
        WORD substituteNameOffset;
        WORD substituteNameLength;
        WORD printNameOffset;
        WORD printNameLength;
    };

    if (!QDir().mkdir(link))
    {
        return false;
    }
    const std::wstring print = QDir::toNativeSeparators(QDir::cleanPath(aim)).toStdWString();
    const std::wstring substitute = L"\\??\\" + print;
    const size_t pathBytes = (substitute.size() + 1 + print.size() + 1) * sizeof(wchar_t);
    std::vector<char> buffer(sizeof(MountPointBuffer) + pathBytes, 0);
    MountPointBuffer* header = reinterpret_cast<MountPointBuffer*>(buffer.data());
    header->reparseTag = IO_REPARSE_TAG_MOUNT_POINT;
    header->reparseDataLength = WORD(8 + pathBytes);
    header->substituteNameLength = WORD(substitute.size() * sizeof(wchar_t));
    header->printNameOffset = WORD((substitute.size() + 1) * sizeof(wchar_t));
    header->printNameLength = WORD(print.size() * sizeof(wchar_t));
    wchar_t* paths = reinterpret_cast<wchar_t*>(buffer.data() + sizeof(MountPointBuffer));
    std::copy(substitute.cbegin(), substitute.cend(), paths);
    std::copy(print.cbegin(), print.cend(), paths + substitute.size() + 1);

    const std::wstring linkPath = QDir::toNativeSeparators(link).toStdWString();
    HANDLE handle = CreateFileW(linkPath.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
    {
        QDir().rmdir(link);
        return false;
    }
    DWORD returned = 0;
    const BOOL isSet = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, buffer.data(), DWORD(buffer.size()), nullptr, 0, &returned, nullptr);
    CloseHandle(handle);
    if (!isSet)
    {
        QDir().rmdir(link);
        return false;
    }
#else
    std::error_code error;
    std::filesystem::create_directory_symlink(std::filesystem::path(aim.toStdU16String()), std::filesystem::path(link.toStdU16String()), error);
    if (error)
    {
        return false;
    }
#endif
    return QDir().rmdir(aim) && PDFFileRename::isLink(link);
}

void OCRExportTest::linkTargetRefused()
{
    // R13a-2, the commit of an export (the same helper as the batch, PDFFileRename): a target that is a dangling link of
    // a folder is refused before anything is renamed - Failed, a write error naming the file, nothing exists where the
    // link points, the link stays, no temporary file
    OCRExportFixture fixture(1);
    QVERIFY(fixture.setResult(0, { QStringLiteral("alpha") }));
    const QString aim = fixture.path(QStringLiteral("aim"));
    const QString target = fixture.path(QStringLiteral("book.txt"));
    QVERIFY(createDanglingFolderLink(aim, target));

    PDFOCRExportJob job(&fixture.state, nullptr);
    PDFOCRExportReport report;
    QVERIFY(fixture.exportFile(job, OCRExportFixture::createRequest(PDFOCRExportOptions::Format::Text, target), &report));
    QCOMPARE(report.outcome.status, PDFOCRPartStatus::Failed);
    QVERIFY(report.isWriteError);
    QCOMPARE(report.failedFileName, target);
    QCOMPARE(report.outcome.reason, QStringLiteral("The file cannot be written: %1 is a link (a symbolic link or a junction). Choose another folder or another name.").arg(QDir::toNativeSeparators(target)));
    QVERIFY(!QFileInfo::exists(aim));
    QVERIFY(PDFFileRename::isLink(target));
    QVERIFY(QFile::remove(target) || QDir().rmdir(target));
    QVERIFY(fixture.files().isEmpty());
}

QTEST_MAIN(OCRExportTest)

#include "tst_ocrexporttest.moc"
