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

// Recognize Text, stage O4, package PROJECT: the project file of the tool (PDFOCRProjectJob) - the
// save with the one rule of the unsaved work and the gate of the permission, the open of an
// untrusted file with every bound of pdfocrprojectjob.h (each a hostile file made here in the
// temporary folder of the test), the match against the document and the load. No engine, no file
// outside of the temporary folder; the program runs without PDF4QT_ENABLE_OCR too.

#include "pdfcatalog.h"
#include "pdfconstants.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfocrapplyplan.h"
#include "pdfocrconfiguration.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrengine.h"
#include "pdfocrenvironment.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrproject.h"
#include "pdfocrprojectjob.h"
#include "pdfocrprojectrules.h"
#include "pdfocrregionedits.h"
#include "pdfocrreviewedits.h"
#include "pdfocrsession.h"
#include "testocrengine.h"

#include <QtTest>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <functional>
#include <limits>
#include <memory>
#include <set>
#include <vector>

using namespace pdf;

class OCRProjectTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    // The save
    void saveWritesTheProject();
    void saveKeepsAChangeDuringTheSaveUnsaved();
    void saveGatedByThePermission();
    void saveRefusedWhileBusy();
    void saveFailureIsShownAndKeepsTheWork();
    void saveCanceledByANewRevision();
    void savedFileReadByTheOldLoader();
    void oldFileOpenedByTheJob();

    // The bounds the old loader keeps
    void fileTooLarge();
    void formatAndVersion();
    void pageCountBound();
    void regionCountBound();
    void wordCountBound();
    void wordTextBound();

    // The bounds the job adds
    void notJsonTruncatedTooDeep();
    void blockAndLineCountBound();
    void predecessorBound();
    void analysisListBounds();
    void provenanceBounds();
    void selectedPagesAndSettingsBound();
    void numbersConvertedToIntegers();
    void identifiersBound();
    void stringsOfTheRecord();
    void numbersNotFinite();
    void recordValidated();
    void configurationValidated();

    // Dropped, counted, made again
    void regionsDroppedAndCounted();
    void regionOrderAtTheLargestInt();
    void pageSettingsDroppedAndCounted();
    void identifiersMadeAgain();
    void pageIndicesTakenOnce();
    void fileNameOfTheProjectNotUsed();

    // The match and the load
    void matchOfTheDocument();
    void loadMatchingPagesOnly();
    void loadAllForReviewWritesNothingChanged();
    void loadRefusals();
    void newRevisionDropsTheMatch();
    void cancelAndDeletion();

    // The document of a project opened from outside of the tool
    void documentName();

    // Stage O4, the fix wave
    void wholeFileContainerBudget();
    void wholeFileUnitBudget();
    void densestFileOfTheToolAccepted();
    void geometryNumbersInTheirRanges_data();
    void geometryNumbersInTheirRanges();
    void saveCanceledBeforeTheCommit();
    void saveTokenEndedByTheDestructor();
    void identifiersKeptAsTheFileGivesThem();
    void blankSwitchSavedAndOpened();
    void excludedRegionCostBound();

    // The control review R12c (FX12c)
    void userUnitOfThePageSavedAndOpened();
    void rectanglesOfTheToolOpen();
    void parkedResultsRoundTrip();

    // The reserve agent REZ
    void perspectiveOfTheSettingsOnEveryPage();

private:
    static int timeout(int milliseconds = 30000) { return milliseconds * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR")); }

    /// A document of pages 200 x 100 whose content differs by the width of its line (\p widths)
    static PDFDocumentPointer createDocument(const std::vector<int>& widths);
    static PDFDocumentPointer createDocument(int pageCount);
    static PDFOCRDocumentFacts createFacts(bool canCopyContent = true, bool isEncrypted = false);
    static quint64 setDocument(PDFOCRDocumentState& state, const PDFDocumentPointer& document, const PDFOCRDocumentFacts& facts = createFacts());

    /// A result of one line of two words on the page, with the fingerprint of the page of \p document
    static PDFOCRPageResult createResult(const PDFDocument* document, PDFInteger pageIndex);

    /// A project of the pages of \p document (results of createResult) with a valid configuration
    static PDFOCRProject createProject(const PDFDocument* document, const std::vector<PDFInteger>& pages);

    QString writeFile(const QString& name, const QByteArray& data) const;
    QString writeProject(const QString& name, const QJsonObject& root) const;

    /// Waits for the signal (true = it came within the time limit)
    static bool waitFor(QSignalSpy& spy) { return QTest::qWaitFor([&spy]() { return !spy.isEmpty(); }, timeout()); }

    /// Opens the file by a job of the state; \returns the match (its outcome Failed with the reason
    /// of a refused file)
    static PDFOCRProjectMatch openFile(PDFOCRProjectJob& job, const QString& fileName);

    /// The reason of the refusal of the file (empty = it was accepted)
    QString refusalOf(const QString& name, const QByteArray& data);
    QString refusalOf(const QString& name, const QJsonObject& root) { return refusalOf(name, QJsonDocument(root).toJson(QJsonDocument::Compact)); }

    /// The JSON of a valid project of one page with one result (two words) on a document of 3 pages
    QJsonObject createValidRoot() const;

    /// Changes the first page record of \p root
    static void patchPage(QJsonObject& root, const std::function<void(QJsonObject&)>& patch);

    /// Changes the first word of the first page record of \p root
    static void patchWord(QJsonObject& root, const std::function<void(QJsonObject&)>& patch);

    /// "[item,item,...]" of \p count items (an object or a list padded to PaddedItemBytes)
    static QByteArray repeated(const QByteArray& item, qint64 count);
    static constexpr qsizetype PaddedItemBytes = qsizetype(PDFOCRProjectRules::MinimumBytesPerProjectUnit) + 8;

    /// The text of a project whose first page has the members \p pageMembers (JSON text)
    static QByteArray createProjectText(const QByteArray& pageMembers, const QByteArray& rootMembers = QByteArray());

    std::unique_ptr<QTemporaryDir> m_directory;
    std::unique_ptr<PDFOCRDocumentState> m_state;
    PDFDocumentPointer m_document;
};

void OCRProjectTest::init()
{
    m_directory = std::make_unique<QTemporaryDir>();
    QVERIFY(m_directory->isValid());
    m_state = std::make_unique<PDFOCRDocumentState>(nullptr);
    m_document = createDocument(3);
    QVERIFY(setDocument(*m_state, m_document) != 0);
}

void OCRProjectTest::cleanup()
{
    m_state.reset();
    m_directory.reset();
    PDFOCREngineRegistry::getInstance()->unregisterFactory(QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER));
}

PDFDocumentPointer OCRProjectTest::createDocument(const std::vector<int>& widths)
{
    PDFDocumentBuilder builder;
    for (const int width : widths)
    {
        const PDFObjectReference pageReference = builder.appendPage(QRectF(0, 0, 200, 100));
        QByteArray content = QStringLiteral("%1 w 10 10 m 100 90 l S").arg(width).toLatin1();
        PDFDictionaryBuilder contentDictionary;
        contentDictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(content.size()));
        const PDFObjectReference contentReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(contentDictionary), std::move(content))));
        PDFDictionaryBuilder pageDictionary;
        pageDictionary.addEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createReference(contentReference));
        builder.mergeTo(pageReference, PDFObject::createDictionary(std::move(pageDictionary)));
    }
    return PDFDocumentPointer(new PDFDocument(builder.build()));
}

PDFDocumentPointer OCRProjectTest::createDocument(int pageCount)
{
    std::vector<int> widths;
    for (int i = 0; i < pageCount; ++i)
    {
        widths.push_back(i + 1);
    }
    return createDocument(widths);
}

PDFOCRDocumentFacts OCRProjectTest::createFacts(bool canCopyContent, bool isEncrypted)
{
    PDFOCRDocumentFacts facts;
    facts.fileName = QStringLiteral("D:/Scans/Project_Report_2026.pdf");
    facts.canModify = true;
    facts.canCopyContent = canCopyContent;
    facts.isEncrypted = isEncrypted;
    return facts;
}

quint64 OCRProjectTest::setDocument(PDFOCRDocumentState& state, const PDFDocumentPointer& document, const PDFOCRDocumentFacts& facts)
{
    PDFOCRRevisionSettings settings;
    settings.document = document;
    return state.setRevision(PDFOCRRevisionEnvironment::create(settings), facts).revision;
}

PDFOCRPageResult OCRProjectTest::createResult(const PDFDocument* document, PDFInteger pageIndex)
{
    PDFOCRPageResult result;
    result.pageIndex = pageIndex;
    result.state = PDFOCRPageState::Done;
    result.pageFingerprint = document ? PDFOCRPagePreparer::computePageFingerprint(document, pageIndex) : QByteArray("fingerprint");
    result.provenance.engineId = QStringLiteral("tesseract");
    result.generation = 1;

    PDFOCRBlock block;
    block.id = result.allocateId();
    PDFOCRLine line;
    line.id = result.allocateId();
    for (int i = 0; i < 2; ++i)
    {
        PDFOCRWord word;
        word.id = result.allocateId();
        word.text = QStringLiteral("page%1word%2").arg(pageIndex + 1).arg(i + 1);
        word.originalText = word.text;
        word.quad = PDFOCRQuad::fromRect(QRectF(20 + 60 * i, 40, 40, 12));
        word.confidence = PDFOCRConfidence::fromRaw(95.0, 0.0, 100.0, PDFOCRConfidenceLevel::Word);
        line.words.push_back(std::move(word));
    }
    line.updateGeometryFromWords();
    block.lines.push_back(std::move(line));
    block.updateGeometryFromLines();
    result.blocks.push_back(std::move(block));
    result.originalBlocks = result.blocks;
    return result;
}

PDFOCRProject OCRProjectTest::createProject(const PDFDocument* document, const std::vector<PDFInteger>& pages)
{
    PDFOCRProject project;
    project.configuration.languages = { QStringLiteral("eng") };
    project.created = QDateTime(QDate(2026, 10, 4), QTime(16, 20), QTimeZone::UTC);
    project.modified = project.created;
    for (const PDFInteger pageIndex : pages)
    {
        project.pages[pageIndex] = createResult(document, pageIndex);
        project.selectedPages.push_back(pageIndex);
    }
    return project;
}

QString OCRProjectTest::writeFile(const QString& name, const QByteArray& data) const
{
    const QString fileName = m_directory->filePath(name);
    QFile file(fileName);
    if (!file.open(QFile::WriteOnly | QFile::Truncate) || file.write(data) != data.size())
    {
        return QString();
    }
    return fileName;
}

QString OCRProjectTest::writeProject(const QString& name, const QJsonObject& root) const
{
    return writeFile(name, QJsonDocument(root).toJson(QJsonDocument::Compact));
}

PDFOCRProjectMatch OCRProjectTest::openFile(PDFOCRProjectJob& job, const QString& fileName)
{
    QSignalSpy spy(&job, &PDFOCRProjectJob::opened);
    const PDFOCRPartOutcome outcome = job.open(fileName);
    if (!outcome.isDone())
    {
        PDFOCRProjectMatch match;
        match.outcome = outcome;
        return match;
    }
    if (!waitFor(spy))
    {
        PDFOCRProjectMatch match;
        match.outcome = PDFOCRPartOutcome::failed(QStringLiteral("timeout"));
        return match;
    }
    return job.getMatch();
}

QString OCRProjectTest::refusalOf(const QString& name, const QByteArray& data)
{
    const QString fileName = writeFile(name, data);
    if (fileName.isEmpty())
    {
        return QStringLiteral("not written");
    }
    PDFOCRProjectJob job(m_state.get(), nullptr);
    const PDFOCRProjectMatch match = openFile(job, fileName);
    if (match.outcome.isDone())
    {
        return job.hasMatch() ? QString() : QStringLiteral("done without a match");
    }
    return match.outcome.reason.isEmpty() ? QStringLiteral("refused without a reason") : match.outcome.reason;
}

QJsonObject OCRProjectTest::createValidRoot() const
{
    return PDFOCRProjectSerializer::projectToJson(createProject(m_document.data(), { 0 }));
}

void OCRProjectTest::patchPage(QJsonObject& root, const std::function<void(QJsonObject&)>& patch)
{
    QJsonArray pages = root.value(QStringLiteral("pages")).toArray();
    QJsonObject page = pages.at(0).toObject();
    patch(page);
    pages[0] = page;
    root[QStringLiteral("pages")] = pages;
}

void OCRProjectTest::patchWord(QJsonObject& root, const std::function<void(QJsonObject&)>& patch)
{
    patchPage(root, [&patch](QJsonObject& page)
    {
        QJsonArray blocks = page.value(QStringLiteral("blocks")).toArray();
        QJsonObject block = blocks.at(0).toObject();
        QJsonArray lines = block.value(QStringLiteral("lines")).toArray();
        QJsonObject line = lines.at(0).toObject();
        QJsonArray words = line.value(QStringLiteral("words")).toArray();
        QJsonObject word = words.at(0).toObject();
        patch(word);
        words[0] = word;
        line[QStringLiteral("words")] = words;
        lines[0] = line;
        block[QStringLiteral("lines")] = lines;
        blocks[0] = block;
        page[QStringLiteral("blocks")] = blocks;
    });
}

QByteArray OCRProjectTest::repeated(const QByteArray& item, qint64 count)
{
    // R12a-1: a file of the densest legal shape is refused by the budgets of the whole file (its size); an object or
    // a list is padded with white space to the bytes a unit of a file of the tool has at least
    // (PDFOCRProjectRules::MinimumBytesPerProjectUnit), so a row of a bound per page tests the bound it names
    const bool isContainer = item.contains('{') || item.contains('[');
    const QByteArray paddedItem = isContainer ? item + QByteArray(qMax<qsizetype>(0, PaddedItemBytes - item.size()), ' ') : item;

    QByteArray result;
    result.reserve(qsizetype(count * (paddedItem.size() + 1) + 2));
    result.append('[');
    for (qint64 i = 0; i < count; ++i)
    {
        if (i > 0)
        {
            result.append(',');
        }
        result.append(paddedItem);
    }
    result.append(']');
    return result;
}

QByteArray OCRProjectTest::createProjectText(const QByteArray& pageMembers, const QByteArray& rootMembers)
{
    QByteArray text = "{\"format\":\"pdf4qt-ocr-project\",\"version\":1,";
    if (!rootMembers.isEmpty())
    {
        text += rootMembers + ",";
    }
    text += "\"configuration\":{\"languages\":[\"eng\"]},\"pages\":[{\"pageIndex\":0,\"state\":\"done\"";
    if (!pageMembers.isEmpty())
    {
        text += "," + pageMembers;
    }
    text += "}]}";
    return text;
}

// -------------------------------------------------------------------------
// The save
// -------------------------------------------------------------------------

void OCRProjectTest::saveWritesTheProject()
{
    // Frame convert-ocr-menus-project: the file gets ".ocrproj", the report counts the pages with a
    // result and those with a manual correction, the work is saved (the one rule of the state)
    QVERIFY(m_state->setPageResult(m_state->getRevision(), createResult(m_document.data(), 0)));
    QVERIFY(m_state->setPageResult(m_state->getRevision(), createResult(m_document.data(), 2)));
    const int wordId = m_state->getSession()->getPage(2)->blocks.front().lines.front().words.front().id;
    QVERIFY(m_state->getSession()->setWordText(2, wordId, QStringLiteral("corrected")));
    m_state->setCheckedPages({ 0, 2 });
    QVERIFY(m_state->hasUnsavedWork());

    PDFOCRProjectJob job(m_state.get(), nullptr);
    QCOMPARE(job.getSaveReport().outcome.status, PDFOCRPartStatus::Refused);
    QVERIFY(job.getProjectFileName().isEmpty());

    QSignalSpy spy(&job, &PDFOCRProjectJob::saved);
    const QString target = m_directory->filePath(QStringLiteral("Project_Report_2026"));
    QVERIFY(job.save(target).isDone());
    QVERIFY(job.isRunning());
    QVERIFY(waitFor(spy));
    QCOMPARE(spy.count(), 1);
    QVERIFY(!job.isRunning());

    const PDFOCRProjectSaveReport report = job.getSaveReport();
    QVERIFY(report.outcome.isDone());
    QCOMPARE(report.fileName, target + QStringLiteral(".ocrproj"));
    QCOMPARE(report.pages, 2);
    QCOMPARE(report.correctedPages, 1);
    QCOMPARE(job.getProjectFileName(), target + QStringLiteral(".ocrproj"));
    QVERIFY(!m_state->hasUnsavedWork());

    // The format inside is the old one; the document's identity is of the held revision
    QFile file(report.fileName);
    QVERIFY(file.open(QFile::ReadOnly));
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    QCOMPARE(root.value(QStringLiteral("format")).toString(), QStringLiteral("pdf4qt-ocr-project"));
    QCOMPARE(root.value(QStringLiteral("version")).toInt(), 1);
    QCOMPARE(root.value(QStringLiteral("document")).toObject().value(QStringLiteral("pageCount")).toInt(), 3);
    QCOMPARE(root.value(QStringLiteral("document")).toObject().value(QStringLiteral("fileName")).toString(), QStringLiteral("Project_Report_2026.pdf"));
    QCOMPARE(root.value(QStringLiteral("document")).toObject().value(QStringLiteral("fingerprint")).toString(),
             QString::fromLatin1(PDFOCRPagePreparer::computeDocumentFingerprint(m_document.data()).toHex()));
    QCOMPARE(root.value(QStringLiteral("selectedPages")).toArray(), QJsonArray({ 0, 2 }));
    QCOMPARE(root.value(QStringLiteral("pages")).toArray().size(), 2);
}

void OCRProjectTest::saveKeepsAChangeDuringTheSaveUnsaved()
{
    // The token of the save: a record changed after the copy was made stays unsaved
    QVERIFY(m_state->setPageResult(m_state->getRevision(), createResult(m_document.data(), 0)));
    QVERIFY(m_state->setPageResult(m_state->getRevision(), createResult(m_document.data(), 1)));

    PDFOCRProjectJob job(m_state.get(), nullptr);
    QSignalSpy spy(&job, &PDFOCRProjectJob::saved);
    QVERIFY(job.save(m_directory->filePath(QStringLiteral("a.ocrproj"))).isDone());

    // The result of the work comes by a queued call: this edit is before its end
    const int wordId = m_state->getSession()->getPage(1)->blocks.front().lines.front().words.front().id;
    QVERIFY(m_state->getSession()->setWordText(1, wordId, QStringLiteral("later")));
    QVERIFY(waitFor(spy));
    QVERIFY(job.getSaveReport().outcome.isDone());
    QVERIFY(!m_state->isPageWorkUnsaved(0));
    QVERIFY(m_state->isPageWorkUnsaved(1));
    QVERIFY(m_state->hasUnsavedWork());
}

void OCRProjectTest::saveGatedByThePermission()
{
    // Coordinator's decision 5: no CopyContent, no project - the ONE gate, asked by the job too
    PDFOCRDocumentState state(nullptr);
    setDocument(state, m_document, createFacts(false));
    QVERIFY(state.setPageResult(state.getRevision(), createResult(m_document.data(), 0)));

    const PDFOCRPartOutcome gate = PDFOCRProjectRules::getSavePermissionGuard(&state);
    QCOMPARE(gate.status, PDFOCRPartStatus::Refused);
    QCOMPARE(gate.reason, PDFOCRReviewEdits::getCopyNotPermittedText());
    QCOMPARE(PDFOCRProjectRules::getSaveGuard(&state).reason, PDFOCRReviewEdits::getCopyNotPermittedText());

    PDFOCRProjectJob job(&state, nullptr);
    QSignalSpy spy(&job, &PDFOCRProjectJob::saved);
    const QString target = m_directory->filePath(QStringLiteral("refused.ocrproj"));
    const PDFOCRPartOutcome outcome = job.save(target);
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, PDFOCRReviewEdits::getCopyNotPermittedText());
    QVERIFY(!job.isRunning());
    QTest::qWait(50);
    QVERIFY(spy.isEmpty());
    QVERIFY(!QFile::exists(target));
    QVERIFY(state.hasUnsavedWork());

    // An encrypted document with the permission may be saved (the question of frame 109 is the GUI's)
    PDFOCRDocumentState encrypted(nullptr);
    setDocument(encrypted, m_document, createFacts(true, true));
    QVERIFY(PDFOCRProjectRules::getSavePermissionGuard(&encrypted).isDone());
    QVERIFY(PDFOCRProjectRules::getSaveGuard(&encrypted).isDone());

    // Opening needs no permission
    QVERIFY(PDFOCRProjectRules::getOpenGuard(&state).isDone());
}

void OCRProjectTest::saveRefusedWhileBusy()
{
    QVERIFY(m_state->setPageResult(m_state->getRevision(), createResult(m_document.data(), 0)));
    PDFOCRProjectJob job(m_state.get(), nullptr);

    // While a recognition is prepared (any activity)
    QVERIFY(m_state->setActivity(PDFOCRActivity::Preparing));
    QCOMPARE(job.save(m_directory->filePath(QStringLiteral("a"))).reason, PDFOCRProjectRules::getBusyText());
    QCOMPARE(job.open(m_directory->filePath(QStringLiteral("a.ocrproj"))).reason, PDFOCRProjectRules::getBusyText());
    QCOMPARE(PDFOCRProjectRules::getSaveGuard(m_state.get()).reason, PDFOCRProjectRules::getBusyText());
    QVERIFY(m_state->setActivity(PDFOCRActivity::None));

    // One request at a time; an empty name is no file
    QSignalSpy spy(&job, &PDFOCRProjectJob::saved);
    QCOMPARE(job.save(QString()).status, PDFOCRPartStatus::Refused);
    QVERIFY(job.save(m_directory->filePath(QStringLiteral("a"))).isDone());
    QCOMPARE(job.save(m_directory->filePath(QStringLiteral("b"))).reason, PDFOCRProjectRules::getBusyText());
    QCOMPARE(job.open(m_directory->filePath(QStringLiteral("a.ocrproj"))).reason, PDFOCRProjectRules::getBusyText());
    QVERIFY(waitFor(spy));
    QCOMPARE(spy.count(), 1);
    QVERIFY(!QFile::exists(m_directory->filePath(QStringLiteral("b.ocrproj"))));

    // Without a revision
    PDFOCRDocumentState empty(nullptr);
    PDFOCRProjectJob emptyJob(&empty, nullptr);
    QCOMPARE(emptyJob.save(m_directory->filePath(QStringLiteral("c"))).status, PDFOCRPartStatus::Refused);
    QCOMPARE(emptyJob.open(m_directory->filePath(QStringLiteral("a.ocrproj"))).status, PDFOCRPartStatus::Refused);
}

void OCRProjectTest::saveFailureIsShownAndKeepsTheWork()
{
    QVERIFY(m_state->setPageResult(m_state->getRevision(), createResult(m_document.data(), 0)));
    PDFOCRProjectJob job(m_state.get(), nullptr);

    // A folder that does not exist: Failed with the file named, no file, the work stays unsaved
    QSignalSpy spy(&job, &PDFOCRProjectJob::saved);
    const QString target = m_directory->filePath(QStringLiteral("missing/folder/project.ocrproj"));
    QVERIFY(job.save(target).isDone());
    QVERIFY(waitFor(spy));
    const PDFOCRProjectSaveReport report = job.getSaveReport();
    QCOMPARE(report.outcome.status, PDFOCRPartStatus::Failed);
    QVERIFY2(report.outcome.reason.contains(target), qPrintable(report.outcome.reason));
    QVERIFY(!QFile::exists(target));
    QVERIFY(m_state->hasUnsavedWork());
    QVERIFY(job.getProjectFileName().isEmpty());

    // A name which is a folder: the folder stays, nothing else is left in the temporary folder
    const QString folder = m_directory->filePath(QStringLiteral("taken.ocrproj"));
    QVERIFY(QDir().mkpath(folder));
    spy.clear();
    QVERIFY(job.save(folder).isDone());
    QVERIFY(waitFor(spy));
    QCOMPARE(job.getSaveReport().outcome.status, PDFOCRPartStatus::Failed);
    QVERIFY(QFileInfo(folder).isDir());
    QCOMPARE(QDir(m_directory->path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden), QStringList({ QStringLiteral("taken.ocrproj") }));
    QVERIFY(m_state->hasUnsavedWork());
}

void OCRProjectTest::saveCanceledByANewRevision()
{
    // A new revision cancels a running save: reported Canceled once, nothing is saved
    QVERIFY(m_state->setPageResult(m_state->getRevision(), createResult(m_document.data(), 0)));
    PDFOCRProjectJob job(m_state.get(), nullptr);
    QSignalSpy spy(&job, &PDFOCRProjectJob::saved);
    QVERIFY(job.save(m_directory->filePath(QStringLiteral("a"))).isDone());
    QVERIFY(setDocument(*m_state, createDocument(3)) != 0);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(job.getSaveReport().outcome.status, PDFOCRPartStatus::Canceled);
    QVERIFY(!job.isRunning());
    QTest::qWait(200);
    QCOMPARE(spy.count(), 1);
    QVERIFY(m_state->hasUnsavedWork());

    // cancel() of a running save: the same
    spy.clear();
    QVERIFY(job.save(m_directory->filePath(QStringLiteral("b"))).isDone());
    job.cancel();
    QCOMPARE(spy.count(), 1);
    QCOMPARE(job.getSaveReport().outcome.status, PDFOCRPartStatus::Canceled);
    QVERIFY(m_state->hasUnsavedWork());
}

void OCRProjectTest::savedFileReadByTheOldLoader()
{
    // A project saved by the job is read by the serializer
    QVERIFY(m_state->setPageResult(m_state->getRevision(), createResult(m_document.data(), 1)));
    PDFOCRRegion region;
    region.rect = QRectF(10, 10, 50, 30);
    region.name = QStringLiteral("Header");
    QVERIFY(PDFOCRRegionEdits(m_state.get()).addRegion(1, region, nullptr).isDone());

    // A page with regions only: its record gets the fingerprint of its page (computed by the work, the
    // page pass has delivered none)
    QVERIFY(PDFOCRRegionEdits(m_state.get()).addRegion(2, region, nullptr).isDone());
    QVERIFY(m_state->getPageFingerprint(2).isEmpty());

    PDFOCRProjectJob job(m_state.get(), nullptr);
    QSignalSpy spy(&job, &PDFOCRProjectJob::saved);
    QVERIFY(job.save(m_directory->filePath(QStringLiteral("old"))).isDone());
    QVERIFY(waitFor(spy));

    PDFOCRProject project;
    QString error;
    QVERIFY2(PDFOCRProjectSerializer::load(m_directory->filePath(QStringLiteral("old.ocrproj")), project, &error), qPrintable(error));
    QCOMPARE(project.pages.size(), size_t(2));
    QCOMPARE(project.pages.at(2).pageFingerprint, PDFOCRPagePreparer::computePageFingerprint(m_document.data(), 2));
    QVERIFY(!project.pages.at(2).hasResult());
    QCOMPARE(project.pages.at(1).getText(), m_state->getSession()->getPage(1)->getText());
    QCOMPARE(project.pages.at(1).regions.size(), size_t(1));
    QCOMPARE(project.pages.at(1).regions.front().name, QStringLiteral("Header"));
    QCOMPARE(project.pages.at(1).pageFingerprint, PDFOCRPagePreparer::computePageFingerprint(m_document.data(), 1));
}

void OCRProjectTest::oldFileOpenedByTheJob()
{
    // A project of the old Editor (".pdf4qt-ocr", written by its serializer) is opened and loaded
    const QString fileName = m_directory->filePath(QStringLiteral("editor.pdf4qt-ocr"));
    QString error;
    QVERIFY2(PDFOCRProjectSerializer::save(createProject(m_document.data(), { 0, 1 }), fileName, &error), qPrintable(error));

    PDFOCRProjectJob job(m_state.get(), nullptr);
    const PDFOCRProjectMatch match = openFile(job, fileName);
    QVERIFY2(match.outcome.isDone(), qPrintable(match.outcome.reason));
    QVERIFY(job.hasMatch());
    QCOMPARE(match.matchingPages, std::vector<PDFInteger>({ 0, 1 }));
    QVERIFY(!match.isMismatch());

    QSignalSpy spy(&job, &PDFOCRProjectJob::loaded);
    QVERIFY(job.load(PDFOCRProjectLoadChoice::MatchingPagesOnly).isDone());
    QCOMPARE(spy.count(), 1);
    QCOMPARE(m_state->getSession()->getPage(1)->getText(), createResult(m_document.data(), 1).getText());
    QCOMPARE(job.getProjectFileName(), fileName);
}

// -------------------------------------------------------------------------
// The bounds the old loader keeps
// -------------------------------------------------------------------------

void OCRProjectTest::fileTooLarge()
{
    // Above PDFOCRValidator::MaximumProjectFileSize the file is refused before it is read (a file of
    // that size, written as a hole - nothing of it is read or allocated)
    const QString fileName = m_directory->filePath(QStringLiteral("large.ocrproj"));
    {
        QFile file(fileName);
        QVERIFY(file.open(QFile::WriteOnly));
        QVERIFY(file.resize(PDFOCRValidator::MaximumProjectFileSize + 1));
    }
    PDFOCRProjectJob job(m_state.get(), nullptr);
    const PDFOCRProjectMatch match = openFile(job, fileName);
    QCOMPARE(match.outcome.status, PDFOCRPartStatus::Failed);
    QVERIFY2(match.outcome.reason.contains(QStringLiteral("512")), qPrintable(match.outcome.reason));
    QVERIFY(!job.hasMatch());
    QVERIFY(QFile::remove(fileName));

    // A missing file
    QCOMPARE(openFile(job, m_directory->filePath(QStringLiteral("missing.ocrproj"))).outcome.status, PDFOCRPartStatus::Failed);
}

void OCRProjectTest::formatAndVersion()
{
    // A project is recognized by its identifier, never by the name of its file
    QVERIFY(refusalOf(QStringLiteral("valid.json"), createValidRoot()).isEmpty());

    QJsonObject other = createValidRoot();
    other[QStringLiteral("format")] = QStringLiteral("pdf4qt-workspace");
    QCOMPARE(refusalOf(QStringLiteral("other.ocrproj"), other), QStringLiteral("The file is not an OCR project."));

    QJsonObject newer = createValidRoot();
    newer[QStringLiteral("version")] = 2;
    QVERIFY(refusalOf(QStringLiteral("newer.ocrproj"), newer).contains(QStringLiteral("version 2")));
    newer[QStringLiteral("version")] = 0;
    QVERIFY(!refusalOf(QStringLiteral("older.ocrproj"), newer).isEmpty());
}

void OCRProjectTest::pageCountBound()
{
    // PDFOCRValidator::MaximumPages records (empty objects, 300 kB)
    const QByteArray atBound = "{\"format\":\"pdf4qt-ocr-project\",\"version\":1,\"configuration\":{\"languages\":[\"eng\"]},\"pages\":" + repeated("{}", PDFOCRValidator::MaximumPages) + "}";
    QVERIFY(refusalOf(QStringLiteral("pages-at.ocrproj"), atBound).isEmpty());
    const QByteArray above = "{\"format\":\"pdf4qt-ocr-project\",\"version\":1,\"configuration\":{\"languages\":[\"eng\"]},\"pages\":" + repeated("{}", PDFOCRValidator::MaximumPages + 1) + "}";
    QVERIFY(refusalOf(QStringLiteral("pages-above.ocrproj"), above).contains(QStringLiteral("100000")));
}

void OCRProjectTest::regionCountBound()
{
    const QByteArray region = "{\"rect\":[10,10,20,20]}";
    QVERIFY(refusalOf(QStringLiteral("regions-at.ocrproj"), createProjectText("\"regions\":" + repeated(region, PDFOCRValidator::MaximumRegionsPerPage))).isEmpty());
    QVERIFY(!refusalOf(QStringLiteral("regions-above.ocrproj"), createProjectText("\"regions\":" + repeated(region, PDFOCRValidator::MaximumRegionsPerPage + 1))).isEmpty());
}

void OCRProjectTest::wordCountBound()
{
    // The words of a page, in the editable blocks and in the original recognition each
    const QByteArray atBound = "\"blocks\":[{\"lines\":[{\"words\":" + repeated("{}", PDFOCRValidator::MaximumWordsPerPage) + "}]}]";
    QVERIFY(refusalOf(QStringLiteral("words-at.ocrproj"), createProjectText(atBound)).isEmpty());
    const QByteArray above = "[{\"lines\":[{\"words\":" + repeated("{}", PDFOCRValidator::MaximumWordsPerPage / 2) + "},{\"words\":" + repeated("{}", PDFOCRValidator::MaximumWordsPerPage / 2 + 1) + "}]}]";
    QVERIFY(!refusalOf(QStringLiteral("words-above.ocrproj"), createProjectText("\"blocks\":" + above)).isEmpty());
    QVERIFY(!refusalOf(QStringLiteral("original-above.ocrproj"), createProjectText("\"originalBlocks\":" + above)).isEmpty());
}

void OCRProjectTest::wordTextBound()
{
    QJsonObject root = createValidRoot();
    patchWord(root, [](QJsonObject& word) { word[QStringLiteral("text")] = QString(PDFOCRValidator::MaximumTextLength, QChar('a')); });
    QVERIFY(refusalOf(QStringLiteral("text-at.ocrproj"), root).isEmpty());
    patchWord(root, [](QJsonObject& word) { word[QStringLiteral("text")] = QString(PDFOCRValidator::MaximumTextLength + 1, QChar('a')); });
    QVERIFY(!refusalOf(QStringLiteral("text-above.ocrproj"), root).isEmpty());
}

// -------------------------------------------------------------------------
// The bounds the job adds
// -------------------------------------------------------------------------

void OCRProjectTest::notJsonTruncatedTooDeep()
{
    QVERIFY(refusalOf(QStringLiteral("text.ocrproj"), QByteArrayLiteral("This is not a project.")).startsWith(QStringLiteral("The file is not an OCR project")));
    QVERIFY(refusalOf(QStringLiteral("array.ocrproj"), QByteArrayLiteral("[1, 2, 3]")).startsWith(QStringLiteral("The file is not an OCR project")));
    QVERIFY(refusalOf(QStringLiteral("empty.ocrproj"), QByteArray()).startsWith(QStringLiteral("The file is not an OCR project")));

    const QByteArray valid = QJsonDocument(createValidRoot()).toJson(QJsonDocument::Compact);
    QVERIFY(refusalOf(QStringLiteral("truncated.ocrproj"), valid.left(valid.size() / 2)).startsWith(QStringLiteral("The file is not an OCR project")));

    // Deeper than the parser of Qt allows (1024): refused by it, nothing is walked (white space after it keeps the
    // file within the budget of its objects and lists, R12a-1)
    const QByteArray deep = "{\"format\":\"pdf4qt-ocr-project\",\"version\":1,\"deep\":" + QByteArray(2000, '[') + QByteArray(2000, ']') + QByteArray(2000 * 16, ' ') + "}";
    QVERIFY(refusalOf(QStringLiteral("deep.ocrproj"), deep).startsWith(QStringLiteral("The file is not an OCR project")));
}

void OCRProjectTest::blockAndLineCountBound()
{
    // Blocks and lines without words cost memory too: each bounded by PDFOCRProjectRules
    QVERIFY(refusalOf(QStringLiteral("blocks-at.ocrproj"), createProjectText("\"blocks\":" + repeated("{}", PDFOCRProjectRules::MaximumBlocksPerPage))).isEmpty());
    QVERIFY(refusalOf(QStringLiteral("blocks-above.ocrproj"), createProjectText("\"blocks\":" + repeated("{}", PDFOCRProjectRules::MaximumBlocksPerPage + 1))).contains(QStringLiteral("blocks")));
    QVERIFY(refusalOf(QStringLiteral("original-blocks-above.ocrproj"), createProjectText("\"originalBlocks\":" + repeated("{}", PDFOCRProjectRules::MaximumBlocksPerPage + 1))).contains(QStringLiteral("blocks")));

    const QByteArray linesAt = "[{\"lines\":" + repeated("{}", PDFOCRProjectRules::MaximumLinesPerPage - 1) + "},{\"lines\":[{}]}]";
    QVERIFY(refusalOf(QStringLiteral("lines-at.ocrproj"), createProjectText("\"blocks\":" + linesAt)).isEmpty());
    const QByteArray linesAbove = "[{\"lines\":" + repeated("{}", PDFOCRProjectRules::MaximumLinesPerPage) + "},{\"lines\":[{}]}]";
    QVERIFY(refusalOf(QStringLiteral("lines-above.ocrproj"), createProjectText("\"blocks\":" + linesAbove)).contains(QStringLiteral("lines")));
}

void OCRProjectTest::predecessorBound()
{
    // The predecessors of all words of a page
    const QByteArray half = repeated("1", PDFOCRProjectRules::MaximumPredecessorsPerPage / 2);
    const QByteArray at = "\"blocks\":[{\"lines\":[{\"words\":[{\"predecessors\":" + half + "},{\"predecessors\":" + half + "}]}]}]";
    QVERIFY(refusalOf(QStringLiteral("predecessors-at.ocrproj"), createProjectText(at)).isEmpty());
    const QByteArray above = "\"blocks\":[{\"lines\":[{\"words\":[{\"predecessors\":" + half + "},{\"predecessors\":" + half + "},{\"predecessors\":[1]}]}]}]";
    QVERIFY(!refusalOf(QStringLiteral("predecessors-above.ocrproj"), createProjectText(above)).isEmpty());
}

void OCRProjectTest::analysisListBounds()
{
    const QByteArray rectangle = "[1,1,2,2]";
    for (const char* key : { "annotationRectangles", "redactionRectangles", "textRectangles" })
    {
        const QByteArray at = "\"analysis\":{\"" + QByteArray(key) + "\":" + repeated(rectangle, PDFOCRProjectRules::MaximumAnalysisRectangles) + "}";
        QVERIFY2(refusalOf(QStringLiteral("analysis-at.ocrproj"), createProjectText(at)).isEmpty(), key);
        const QByteArray above = "\"analysis\":{\"" + QByteArray(key) + "\":" + repeated(rectangle, PDFOCRProjectRules::MaximumAnalysisRectangles + 1) + "}";
        QVERIFY2(refusalOf(QStringLiteral("analysis-above.ocrproj"), createProjectText(above)).contains(QStringLiteral("longer than allowed")), key);
    }
    for (const char* key : { "notes", "ambiguityReasons" })
    {
        const QByteArray at = "\"analysis\":{\"" + QByteArray(key) + "\":" + repeated("\"note\"", PDFOCRProjectRules::MaximumListEntries) + "}";
        QVERIFY2(refusalOf(QStringLiteral("notes-at.ocrproj"), createProjectText(at)).isEmpty(), key);
        const QByteArray above = "\"analysis\":{\"" + QByteArray(key) + "\":" + repeated("\"note\"", PDFOCRProjectRules::MaximumListEntries + 1) + "}";
        QVERIFY2(refusalOf(QStringLiteral("notes-above.ocrproj"), createProjectText(above)).contains(QStringLiteral("longer than allowed")), key);
    }
    QVERIFY(refusalOf(QStringLiteral("pipeline-at.ocrproj"), createProjectText("\"geometry\":{\"pipeline\":" + repeated("\"step\"", PDFOCRProjectRules::MaximumListEntries) + "}")).isEmpty());
    QVERIFY(refusalOf(QStringLiteral("pipeline-above.ocrproj"), createProjectText("\"geometry\":{\"pipeline\":" + repeated("\"step\"", PDFOCRProjectRules::MaximumListEntries + 1) + "}")).contains(QStringLiteral("longer than allowed")));
}

void OCRProjectTest::provenanceBounds()
{
    QVERIFY(refusalOf(QStringLiteral("models-at.ocrproj"), createProjectText("\"provenance\":{\"modelIds\":" + repeated("\"m\"", PDFOCRProjectRules::MaximumListEntries) + "}")).isEmpty());
    QVERIFY(refusalOf(QStringLiteral("models-above.ocrproj"), createProjectText("\"provenance\":{\"modelIds\":" + repeated("\"m\"", PDFOCRProjectRules::MaximumListEntries + 1) + "}")).contains(QStringLiteral("longer than allowed")));

    QByteArray parameters;
    for (int i = 0; i <= PDFOCRProjectRules::MaximumListEntries; ++i)
    {
        parameters += (i > 0 ? "," : "") + QStringLiteral("\"p%1\":%1").arg(i).toLatin1();
    }
    QVERIFY(refusalOf(QStringLiteral("parameters-above.ocrproj"), createProjectText("\"provenance\":{\"parameters\":{" + parameters + "}}")).contains(QStringLiteral("longer than allowed")));
    QVERIFY(refusalOf(QStringLiteral("parameters-ok.ocrproj"), createProjectText("\"provenance\":{\"parameters\":{\"psm\":3,\"oem\":\"lstm\",\"dict\":true}}")).isEmpty());

    // What the recognition writes there (PDFOCRJobController): its whole configuration with lists and objects
    PDFOCRConfiguration configuration;
    configuration.languages = { QStringLiteral("eng"), QStringLiteral("ces") };
    for (int i = 0; i < 100; ++i)
    {
        configuration.userWords << QStringLiteral("word%1").arg(i);
    }
    configuration.preprocessing.perspective = PDFOCRQuad::fromRect(QRectF(0.1, 0.1, 0.8, 0.8));
    configuration.engineParameters.insert(QStringLiteral("textord_min_xheight"), 10);
    const QByteArray written = QJsonDocument(QJsonObject::fromVariantMap(configuration.toParameterMap())).toJson(QJsonDocument::Compact);
    QCOMPARE(refusalOf(QStringLiteral("parameters-configuration.ocrproj"), createProjectText("\"provenance\":{\"parameters\":" + written + "}")), QString());

    // The bounds hold inside of the lists and objects
    QVERIFY(refusalOf(QStringLiteral("parameters-list.ocrproj"), createProjectText("\"provenance\":{\"parameters\":{\"psm\":" + repeated("1", PDFOCRConfiguration::MaximumUserEntryCount + 1) + "}}")).contains(QStringLiteral("longer than allowed")));
    QVERIFY(refusalOf(QStringLiteral("parameters-object.ocrproj"), createProjectText("\"provenance\":{\"parameters\":{\"psm\":{" + parameters + "}}}")).contains(QStringLiteral("longer than allowed")));
    const auto nested = [](int depth) { return QByteArray("\"provenance\":{\"parameters\":{\"psm\":") + QByteArray(depth, '[') + QByteArray(depth, ']') + "}}"; };
    QCOMPARE(refusalOf(QStringLiteral("parameters-deep.ocrproj"), createProjectText(nested(PDFOCRProjectRules::MaximumParameterDepth))), QString());
    QVERIFY(refusalOf(QStringLiteral("parameters-deeper.ocrproj"), createProjectText(nested(PDFOCRProjectRules::MaximumParameterDepth + 1))).contains(QStringLiteral("invalid parameter")));
    const QByteArray longItem = "\"" + QByteArray(PDFOCRValidator::MaximumTextLength + 1, 'v') + "\"";
    QVERIFY(refusalOf(QStringLiteral("parameters-item.ocrproj"), createProjectText("\"provenance\":{\"parameters\":{\"psm\":[{\"a\":" + longItem + "}]}}")).contains(QStringLiteral("invalid parameter")));
    const QByteArray longValue = "\"" + QByteArray(PDFOCRValidator::MaximumTextLength + 1, 'v') + "\"";
    QVERIFY(refusalOf(QStringLiteral("parameters-long.ocrproj"), createProjectText("\"provenance\":{\"parameters\":{\"psm\":" + longValue + "}}")).contains(QStringLiteral("invalid parameter")));
    QVERIFY(!refusalOf(QStringLiteral("engine-long.ocrproj"), createProjectText("\"provenance\":{\"engineId\":" + longValue + "}")).isEmpty());
}

void OCRProjectTest::selectedPagesAndSettingsBound()
{
    // At most one selected page and one page setting per page of a project
    QVERIFY(refusalOf(QStringLiteral("selected-at.ocrproj"), createProjectText(QByteArray(), "\"selectedPages\":" + repeated("0", PDFOCRValidator::MaximumPages))).isEmpty());
    QVERIFY(refusalOf(QStringLiteral("selected-above.ocrproj"), createProjectText(QByteArray(), "\"selectedPages\":" + repeated("0", PDFOCRValidator::MaximumPages + 1))).contains(QStringLiteral("selected pages")));

    QByteArray overrides;
    for (int i = 0; i <= PDFOCRValidator::MaximumPages; ++i)
    {
        overrides += (i > 0 ? "," : "") + QStringLiteral("\"%1\":{}").arg(i).toLatin1() + QByteArray(PaddedItemBytes, ' ');
    }
    QVERIFY(refusalOf(QStringLiteral("overrides-above.ocrproj"), createProjectText(QByteArray(), "\"pageOverrides\":{" + overrides + "}")).contains(QStringLiteral("page settings")));
}

void OCRProjectTest::numbersConvertedToIntegers()
{
    // The old loader converts these numbers by PDFInteger(double): undefined above the range of the
    // type, so a magnitude above 2^53 is refused before it runs
    QVERIFY(!refusalOf(QStringLiteral("index.ocrproj"), createProjectText(QByteArray()).replace("\"pageIndex\":0", "\"pageIndex\":1e300")).isEmpty());
    QVERIFY(!refusalOf(QStringLiteral("elapsed.ocrproj"), createProjectText("\"elapsedMilliseconds\":-1e300")).isEmpty());
    QVERIFY(refusalOf(QStringLiteral("elapsed-ok.ocrproj"), createProjectText("\"elapsedMilliseconds\":9007199254740992")).isEmpty());
    QVERIFY(!refusalOf(QStringLiteral("count.ocrproj"), createProjectText(QByteArray(), "\"document\":{\"pageCount\":1e30}")).isEmpty());
    QVERIFY(!refusalOf(QStringLiteral("selected.ocrproj"), createProjectText(QByteArray(), "\"selectedPages\":[1, 9.3e18]")).isEmpty());
    QVERIFY(refusalOf(QStringLiteral("selected-ok.ocrproj"), createProjectText(QByteArray(), "\"selectedPages\":[1, -9007199254740992]")).isEmpty());
}

void OCRProjectTest::identifiersBound()
{
    // The identifiers are made again by assignIdentifiers, which counts above the largest one: the
    // largest identifier and the next free one stay within PDFOCRProjectRules::MaximumIdentifier
    QJsonObject root = createValidRoot();
    patchWord(root, [](QJsonObject& word) { word[QStringLiteral("id")] = PDFOCRProjectRules::MaximumIdentifier; });
    patchPage(root, [](QJsonObject& page) { page[QStringLiteral("nextId")] = PDFOCRProjectRules::MaximumIdentifier; });
    QVERIFY(refusalOf(QStringLiteral("id-at.ocrproj"), root).isEmpty());

    QJsonObject wordAbove = createValidRoot();
    patchWord(wordAbove, [](QJsonObject& word) { word[QStringLiteral("id")] = std::numeric_limits<int>::max(); });
    QVERIFY(refusalOf(QStringLiteral("word-id.ocrproj"), wordAbove).contains(QStringLiteral("identifier")));

    QJsonObject nextAbove = createValidRoot();
    patchPage(nextAbove, [](QJsonObject& page) { page[QStringLiteral("nextId")] = std::numeric_limits<int>::max(); });
    QVERIFY(refusalOf(QStringLiteral("next-id.ocrproj"), nextAbove).contains(QStringLiteral("identifier")));
    patchPage(nextAbove, [](QJsonObject& page) { page[QStringLiteral("nextId")] = 0; });
    QVERIFY(refusalOf(QStringLiteral("next-id-zero.ocrproj"), nextAbove).contains(QStringLiteral("identifier")));

    QVERIFY(refusalOf(QStringLiteral("region-id.ocrproj"), createProjectText("\"regions\":[{\"id\":2147483647,\"rect\":[1,1,9,9]}]")).contains(QStringLiteral("identifier")));
    QVERIFY(refusalOf(QStringLiteral("block-id.ocrproj"), createProjectText("\"blocks\":[{\"id\":2147483647}]")).contains(QStringLiteral("identifier")));
    QVERIFY(refusalOf(QStringLiteral("line-id.ocrproj"), createProjectText("\"originalBlocks\":[{\"lines\":[{\"id\":2147483647}]}]")).contains(QStringLiteral("identifier")));
}

void OCRProjectTest::stringsOfTheRecord()
{
    // Every string of a record: at most PDFOCRValidator::MaximumTextLength characters of valid text
    const QString atBound(PDFOCRValidator::MaximumTextLength, QChar('s'));
    const QString above(PDFOCRValidator::MaximumTextLength + 1, QChar('s'));
    const QString invalid = QStringLiteral("a") + QChar(QChar::Null) + QStringLiteral("b");

    for (const char* key : { "pageLabel", "skipReason" })
    {
        for (const QString& value : { atBound, above, invalid })
        {
            QJsonObject root = createValidRoot();
            patchPage(root, [key, &value](QJsonObject& page) { page[QLatin1String(key)] = value; });
            QCOMPARE(refusalOf(QStringLiteral("string.ocrproj"), root).isEmpty(), value == atBound);
        }
    }

    for (const char* key : { "message", "step", "detail" })
    {
        QJsonObject root = createValidRoot();
        patchPage(root, [key, &above](QJsonObject& page) { page[QStringLiteral("error")] = QJsonObject({ { QLatin1String(key), above } }); });
        QVERIFY2(!refusalOf(QStringLiteral("error.ocrproj"), root).isEmpty(), key);
    }

    for (const char* key : { "originalText", "language" })
    {
        QJsonObject root = createValidRoot();
        patchWord(root, [key, &above](QJsonObject& word) { word[QLatin1String(key)] = above; });
        QVERIFY2(!refusalOf(QStringLiteral("word.ocrproj"), root).isEmpty(), key);
        patchWord(root, [key, &invalid](QJsonObject& word) { word[QLatin1String(key)] = invalid; });
        QVERIFY2(!refusalOf(QStringLiteral("word.ocrproj"), root).isEmpty(), key);
    }

    // The text of a discarded word is valid text too (the validator skips discarded words)
    QJsonObject discarded = createValidRoot();
    patchWord(discarded, [&invalid](QJsonObject& word)
    {
        word[QStringLiteral("text")] = invalid;
        word[QStringLiteral("reviewState")] = QStringLiteral("discarded");
    });
    QVERIFY(!refusalOf(QStringLiteral("discarded.ocrproj"), discarded).isEmpty());

    // The name of a region above the length of a text refuses the file
    QJsonObject region = createValidRoot();
    patchPage(region, [&above](QJsonObject& page) { page[QStringLiteral("regions")] = QJsonArray({ QJsonObject({ { QStringLiteral("name"), above }, { QStringLiteral("rect"), QJsonArray({ 10, 10, 50, 50 }) } }) }); });
    QVERIFY(!refusalOf(QStringLiteral("region.ocrproj"), region).isEmpty());

    // The strings of the analysis, the geometry, the provenance and the orientation
    const QJsonValue longValue(above);
    const std::vector<std::pair<QString, QJsonObject>> members = {
        { QStringLiteral("analysis"), QJsonObject({ { QStringLiteral("ownLayerId"), longValue } }) },
        { QStringLiteral("analysis"), QJsonObject({ { QStringLiteral("notes"), QJsonArray({ longValue }) } }) },
        { QStringLiteral("analysis"), QJsonObject({ { QStringLiteral("ambiguityReasons"), QJsonArray({ invalid }) } }) },
        { QStringLiteral("geometry"), QJsonObject({ { QStringLiteral("pipeline"), QJsonArray({ longValue }) } }) },
        { QStringLiteral("provenance"), QJsonObject({ { QStringLiteral("engineVersion"), longValue } }) },
        { QStringLiteral("provenance"), QJsonObject({ { QStringLiteral("modelSetHash"), longValue } }) },
        { QStringLiteral("provenance"), QJsonObject({ { QStringLiteral("modelIds"), QJsonArray({ longValue }) } }) },
        { QStringLiteral("orientation"), QJsonObject({ { QStringLiteral("script"), longValue } }) }
    };
    for (const auto& [key, value] : members)
    {
        QJsonObject root = createValidRoot();
        patchPage(root, [&key, &value](QJsonObject& page) { page[key] = value; });
        QVERIFY2(!refusalOf(QStringLiteral("member.ocrproj"), root).isEmpty(), qPrintable(key));
    }
}

void OCRProjectTest::numbersNotFinite()
{
    // A number of JSON cannot be infinite (RFC 8259, section 6): its overflow 1e999 is refused by the parser of Qt
    // before the job sees it (R12a-14) - the reason is the parser's. The finite checks of the job (confidences,
    // transforms) cannot be reached from a file: they stay as a defense in depth for a project made in memory.
    QJsonObject root = createValidRoot();
    QByteArray text = QJsonDocument(root).toJson(QJsonDocument::Compact);
    QVERIFY(text.contains("\"rawMaximum\":100"));
    QVERIFY(refusalOf(QStringLiteral("overflow.ocrproj"), QByteArray(text).replace("\"rawMaximum\":100", "\"rawMaximum\":1e999")).startsWith(QStringLiteral("The file is not an OCR project: ")));

    // The geometry of the lines, blocks and words, the baseline, the boxes and the analysis within the
    // coordinate limit of the validator (1e6)
    QVERIFY(text.contains("\"baseline\":["));
    QVERIFY(!refusalOf(QStringLiteral("baseline.ocrproj"), QByteArray(text).replace("\"baseline\":[", "\"baseline\":[1e300,")).isEmpty());
    QVERIFY(!refusalOf(QStringLiteral("quad.ocrproj"), QByteArray(text).replace("\"quad\":{\"p\":[", "\"quad\":{\"p\":[1e7,")).isEmpty());

    for (const QString& key : { QStringLiteral("mediaBox"), QStringLiteral("cropBox") })
    {
        QJsonObject boxes = createValidRoot();
        patchPage(boxes, [&key](QJsonObject& page) { page[QStringLiteral("geometry")] = QJsonObject({ { key, QJsonArray({ 0, 0, 2e6, 10 }) } }); });
        QVERIFY2(!refusalOf(QStringLiteral("box.ocrproj"), boxes).isEmpty(), qPrintable(key));
    }
    QJsonObject analysis = createValidRoot();
    patchPage(analysis, [](QJsonObject& page)
    {
        QJsonArray rectangles;
        rectangles.append(QJsonArray({ 0, 0, 5e6, 1 }));
        page[QStringLiteral("analysis")] = QJsonObject({ { QStringLiteral("textRectangles"), rectangles } });
    });
    QVERIFY(!refusalOf(QStringLiteral("analysis.ocrproj"), analysis).isEmpty());
}

void OCRProjectTest::recordValidated()
{
    // PDFOCRValidator::validate of every record: a block of a region the record does not have
    QJsonObject root = createValidRoot();
    patchPage(root, [](QJsonObject& page)
    {
        QJsonArray blocks = page.value(QStringLiteral("blocks")).toArray();
        QJsonObject block = blocks.at(0).toObject();
        block[QStringLiteral("regionId")] = 77;
        blocks[0] = block;
        page[QStringLiteral("blocks")] = blocks;
    });
    QVERIFY(refusalOf(QStringLiteral("region-ref.ocrproj"), root).contains(QStringLiteral("unknown region 77")));
}

void OCRProjectTest::configurationValidated()
{
    // The load rules first (an engine that is not installed is replaced), then the validation: a
    // configuration it refuses refuses the file with the reason
    QJsonObject root = createValidRoot();
    QJsonObject configuration = root.value(QStringLiteral("configuration")).toObject();
    configuration[QStringLiteral("dpi")] = 5000;
    root[QStringLiteral("configuration")] = configuration;
    QVERIFY(refusalOf(QStringLiteral("dpi.ocrproj"), root).startsWith(QStringLiteral("The settings of the project are not valid")));

    configuration = createValidRoot().value(QStringLiteral("configuration")).toObject();
    configuration[QStringLiteral("languages")] = QJsonArray({ QStringLiteral("../../etc") });
    root[QStringLiteral("configuration")] = configuration;
    QVERIFY(refusalOf(QStringLiteral("language.ocrproj"), root).startsWith(QStringLiteral("The settings of the project are not valid")));

    // An engine that is not installed (the test engine is the only one): replaced, the file is read
    PDFOCREngineRegistry::getInstance()->registerFactory(std::make_shared<pdftest::TestOcrEngineFactory>());
    const QString fileName = writeProject(QStringLiteral("engine.ocrproj"), createValidRoot());
    PDFOCRProjectJob job(m_state.get(), nullptr);
    const PDFOCRProjectMatch match = openFile(job, fileName);
    QVERIFY2(match.outcome.isDone(), qPrintable(match.outcome.reason));
    QVERIFY(match.isEngineReplaced);
    QCOMPARE(match.projectEngineId, QStringLiteral("tesseract"));
    QVERIFY(job.load(PDFOCRProjectLoadChoice::AllPagesForReview).isDone());
    QCOMPARE(m_state->getSession()->getConfiguration().engineId, QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER));
}

// -------------------------------------------------------------------------
// Dropped, counted, made again
// -------------------------------------------------------------------------

void OCRProjectTest::regionsDroppedAndCounted()
{
    // A region PDFOCRRegionEdits::checkRegionOfPage refuses for the crop box of its page is dropped and
    // counted (a block of it belongs to the whole page then); an accepted one is clipped
    PDFOCRProject project = createProject(m_document.data(), { 0, 1 });
    PDFOCRRegion outside;
    outside.id = 1;
    outside.rect = QRectF(500, 500, 50, 50);
    PDFOCRRegion clipped;
    clipped.id = 2;
    clipped.rect = QRectF(150, 50, 100, 100);
    PDFOCRRegion longName;
    longName.id = 3;
    longName.rect = QRectF(10, 10, 20, 20);
    longName.name = QString(PDFOCRRegionEdits::MaximumRegionNameLength + 1, QChar('n'));
    project.pages[0].regions = { outside, clipped, longName };
    project.pages[0].nextId = 100;
    project.pages[0].blocks.front().regionId = 1;
    project.pages[0].originalBlocks.front().regionId = 3;

    const QString fileName = m_directory->filePath(QStringLiteral("regions.ocrproj"));
    QVERIFY(PDFOCRProjectSerializer::save(project, fileName, nullptr));
    PDFOCRProjectJob job(m_state.get(), nullptr);
    const PDFOCRProjectMatch match = openFile(job, fileName);
    QVERIFY2(match.outcome.isDone(), qPrintable(match.outcome.reason));
    QCOMPARE(match.droppedRegions, 2);
    QCOMPARE(match.droppedPageSettings, 0);

    QVERIFY(job.load(PDFOCRProjectLoadChoice::AllPagesForReview).isDone());
    const PDFOCRPageResult* record = m_state->getSession()->getPage(0);
    QVERIFY(record);
    QCOMPARE(record->regions.size(), size_t(1));
    QCOMPARE(record->regions.front().rect, QRectF(150, 50, 50, 50));
    QCOMPARE(record->blocks.front().regionId, -1);
    QCOMPARE(record->originalBlocks.front().regionId, -1);
}

void OCRProjectTest::regionOrderAtTheLargestInt()
{
    // An order out of 0 .. MaximumRegionOrder is 0 (after the last one); the region is kept
    PDFOCRProject project = createProject(m_document.data(), { 0 });
    PDFOCRRegion region;
    region.id = 50;
    region.rect = QRectF(10, 10, 40, 40);
    region.order = std::numeric_limits<int>::max();
    PDFOCRRegion negative = region;
    negative.id = 51;
    negative.rect = QRectF(60, 10, 40, 40);
    negative.order = -1;
    PDFOCRRegion kept = region;
    kept.id = 52;
    kept.rect = QRectF(110, 10, 40, 40);
    kept.order = PDFOCRRegionEdits::MaximumRegionOrder;
    project.pages[0].regions = { region, negative, kept };

    const QString fileName = m_directory->filePath(QStringLiteral("order.ocrproj"));
    QVERIFY(PDFOCRProjectSerializer::save(project, fileName, nullptr));
    PDFOCRProjectJob job(m_state.get(), nullptr);
    QVERIFY(openFile(job, fileName).outcome.isDone());
    QCOMPARE(job.getMatch().droppedRegions, 0);
    QVERIFY(job.load(PDFOCRProjectLoadChoice::AllPagesForReview).isDone());
    const std::vector<PDFOCRRegion>& regions = m_state->getSession()->getPage(0)->regions;
    QCOMPARE(regions.size(), size_t(3));
    QCOMPARE(regions[0].order, 0);
    QCOMPARE(regions[1].order, 0);
    QCOMPARE(regions[2].order, PDFOCRRegionEdits::MaximumRegionOrder);
}

void OCRProjectTest::pageSettingsDroppedAndCounted()
{
    // A page exception of a page the document does not have, or one checkPageOverride refuses, is
    // dropped and counted; a selected page outside of the document is left out
    PDFOCRProject project = createProject(m_document.data(), { 0 });
    PDFOCRPageOverride valid;
    valid.languages = QStringList({ QStringLiteral("deu") });
    PDFOCRPageOverride badDpi;
    badDpi.dpi = 5000.0;
    PDFOCRPageOverride outside;
    outside.perspective = PDFOCRQuad::fromRect(QRectF(-100, -100, 500, 500));
    project.pageOverrides[0] = valid;
    project.pageOverrides[1] = badDpi;
    project.pageOverrides[2] = outside;
    project.pageOverrides[7] = valid;
    project.selectedPages = { 0, 2, 9 };

    const QString fileName = m_directory->filePath(QStringLiteral("settings.ocrproj"));
    QVERIFY(PDFOCRProjectSerializer::save(project, fileName, nullptr));
    PDFOCRProjectJob job(m_state.get(), nullptr);
    const PDFOCRProjectMatch match = openFile(job, fileName);
    QVERIFY2(match.outcome.isDone(), qPrintable(match.outcome.reason));
    QCOMPARE(match.droppedPageSettings, 3);

    m_state->setCheckedPages({ 1 });
    QVERIFY(job.load(PDFOCRProjectLoadChoice::AllPagesForReview).isDone());
    const std::map<PDFInteger, PDFOCRPageOverride>& overrides = m_state->getSession()->getPageOverrides();
    QCOMPARE(overrides.size(), size_t(1));
    QCOMPARE(overrides.begin()->first, PDFInteger(0));
    QCOMPARE(m_state->getCheckedPages(), std::set<PDFInteger>({ 0, 2 }));
}

void OCRProjectTest::identifiersMadeAgain()
{
    // Identifiers that repeat or are not positive get new ones; the next free identifier is above
    // every identifier of the record (also of the original recognition); the generation is bounded
    QJsonObject root = createValidRoot();
    patchPage(root, [](QJsonObject& page)
    {
        page[QStringLiteral("nextId")] = 2;
        page[QStringLiteral("generation")] = -5;
        QJsonArray blocks = page.value(QStringLiteral("blocks")).toArray();
        QJsonObject block = blocks.at(0).toObject();
        QJsonArray lines = block.value(QStringLiteral("lines")).toArray();
        QJsonObject line = lines.at(0).toObject();
        QJsonArray words = line.value(QStringLiteral("words")).toArray();
        QJsonObject first = words.at(0).toObject();
        QJsonObject second = words.at(1).toObject();
        first[QStringLiteral("id")] = 5;
        second[QStringLiteral("id")] = 5;
        words[0] = first;
        words[1] = second;
        line[QStringLiteral("words")] = words;
        line[QStringLiteral("id")] = 0;
        lines[0] = line;
        block[QStringLiteral("lines")] = lines;
        blocks[0] = block;
        page[QStringLiteral("blocks")] = blocks;

        QJsonArray original = page.value(QStringLiteral("originalBlocks")).toArray();
        QJsonObject originalBlock = original.at(0).toObject();
        originalBlock[QStringLiteral("id")] = 900;
        original[0] = originalBlock;
        page[QStringLiteral("originalBlocks")] = original;
    });

    const QString fileName = writeProject(QStringLiteral("ids.ocrproj"), root);
    PDFOCRProjectJob job(m_state.get(), nullptr);
    QVERIFY2(openFile(job, fileName).outcome.isDone(), qPrintable(job.getMatch().outcome.reason));
    QVERIFY(job.load(PDFOCRProjectLoadChoice::AllPagesForReview).isDone());

    const PDFOCRPageResult* record = m_state->getSession()->getPage(0);
    QVERIFY(record);
    std::set<int> ids;
    for (const PDFOCRBlock& block : record->blocks)
    {
        ids.insert(block.id);
        for (const PDFOCRLine& line : block.lines)
        {
            ids.insert(line.id);
            for (const PDFOCRWord& word : line.words)
            {
                ids.insert(word.id);
            }
        }
    }
    QCOMPARE(ids.size(), size_t(4));
    QVERIFY(*ids.begin() > 0);
    QVERIFY(record->nextId > 900);
    QVERIFY(record->nextId > *ids.rbegin());
    QCOMPARE(record->generation, 0);
    QVERIFY(PDFOCRValidator::validate(*record).isEmpty());
}

void OCRProjectTest::pageIndicesTakenOnce()
{
    // A page index is taken once (the last of two equal ones, as the old loader keeps it) and only
    // when it is 0 or more
    QJsonObject root = createValidRoot();
    QJsonArray pages = root.value(QStringLiteral("pages")).toArray();
    QJsonObject second = pages.at(0).toObject();
    QJsonObject negative = pages.at(0).toObject();
    second[QStringLiteral("pageLabel")] = QStringLiteral("second");
    negative[QStringLiteral("pageIndex")] = -3;
    pages.append(second);
    pages.append(negative);
    root[QStringLiteral("pages")] = pages;

    const QString fileName = writeProject(QStringLiteral("indices.ocrproj"), root);
    PDFOCRProjectJob job(m_state.get(), nullptr);
    const PDFOCRProjectMatch match = openFile(job, fileName);
    QVERIFY2(match.outcome.isDone(), qPrintable(match.outcome.reason));
    QCOMPARE(match.matchingPages, std::vector<PDFInteger>({ 0 }));
    QVERIFY(match.changedPages.empty());
    QVERIFY(match.missingPages.empty());
    QVERIFY(job.load(PDFOCRProjectLoadChoice::AllPagesForReview).isDone());
    QCOMPARE(m_state->getSession()->getPage(0)->pageLabel, QStringLiteral("second"));
    QVERIFY(!m_state->getSession()->getPage(-3));
}

void OCRProjectTest::fileNameOfTheProjectNotUsed()
{
    // A file name stored in the project is never used: the name of the project is the file opened
    QJsonObject root = createValidRoot();
    QJsonObject document = root.value(QStringLiteral("document")).toObject();
    document[QStringLiteral("fileName")] = QStringLiteral("C:/Windows/System32/secret.pdf");
    root[QStringLiteral("document")] = document;
    const QString fileName = writeProject(QStringLiteral("named.ocrproj"), root);

    PDFOCRProjectJob job(m_state.get(), nullptr);
    const PDFOCRProjectMatch match = openFile(job, fileName);
    QVERIFY(match.outcome.isDone());
    QCOMPARE(match.fileName, fileName);
    QVERIFY(job.load(PDFOCRProjectLoadChoice::AllPagesForReview).isDone());
    QCOMPARE(job.getProjectFileName(), fileName);
    QVERIFY(m_state->getSession()->getDocumentIdentity().fileName != QStringLiteral("C:/Windows/System32/secret.pdf"));
}

// -------------------------------------------------------------------------
// The match and the load
// -------------------------------------------------------------------------

void OCRProjectTest::matchOfTheDocument()
{
    // Frame convert-ocr-project-mismatch: the project of document A (pages 0, 1, 2, 5) against
    // document B, whose page 1 has another content and which has 3 pages; the page pass has
    // delivered nothing - the job computes the fingerprints
    const PDFDocumentPointer documentA = createDocument({ 1, 2, 3, 4, 5, 6 });
    PDFOCRProject project = createProject(documentA.data(), { 0, 1, 2, 5 });
    const QString fileName = m_directory->filePath(QStringLiteral("Project_Report_2026.ocrproj"));
    QVERIFY(PDFOCRProjectSerializer::save(project, fileName, nullptr));

    QVERIFY(setDocument(*m_state, createDocument({ 1, 9, 3 })) != 0);
    QVERIFY(m_state->getPageFingerprints().empty());
    PDFOCRProjectJob job(m_state.get(), nullptr);
    const PDFOCRProjectMatch match = openFile(job, fileName);
    QVERIFY2(match.outcome.isDone(), qPrintable(match.outcome.reason));
    QCOMPARE(match.revision, m_state->getRevision());
    QCOMPARE(match.fileName, fileName);
    QCOMPARE(match.matchingPages, std::vector<PDFInteger>({ 0, 2 }));
    QCOMPARE(match.changedPages, std::vector<PDFInteger>({ 1 }));
    QCOMPARE(match.missingPages, std::vector<PDFInteger>({ 5 }));
    QVERIFY(match.isMismatch());
    QCOMPARE(match.savedTime, QDateTime(QDate(2026, 10, 4), QTime(16, 20), QTimeZone::UTC));
    QVERIFY(!match.isSameDocument);
    QVERIFY(!match.isEngineReplaced);

    // Nothing reached the state before the load
    QVERIFY(m_state->getSession()->getPages().empty());
    QVERIFY(m_state->getPageFingerprints().empty());
}

void OCRProjectTest::loadMatchingPagesOnly()
{
    // "Load Matching Pages Only": the matching pages (and a record without a result), saved work,
    // the checked pages of the file, the fingerprints of the open handed to the state
    const PDFDocumentPointer documentA = createDocument({ 1, 2, 3 });
    PDFOCRProject project = createProject(documentA.data(), { 0, 1 });
    PDFOCRPageResult regionsOnly;
    regionsOnly.pageIndex = 2;
    PDFOCRRegion region;
    region.id = 1;
    region.rect = QRectF(10, 10, 50, 50);
    regionsOnly.regions.push_back(region);
    project.pages[2] = regionsOnly;
    const QString fileName = m_directory->filePath(QStringLiteral("matching.ocrproj"));
    QVERIFY(PDFOCRProjectSerializer::save(project, fileName, nullptr));

    QVERIFY(setDocument(*m_state, createDocument({ 1, 9, 3 })) != 0);
    QVERIFY(m_state->setPageResult(m_state->getRevision(), createResult(m_state->getEnvironment()->getDocument(), 1)));
    PDFOCRProjectJob job(m_state.get(), nullptr);
    QVERIFY(openFile(job, fileName).outcome.isDone());
    QVERIFY(job.getMatch().isMismatch());

    QSignalSpy spy(&job, &PDFOCRProjectJob::loaded);
    QVERIFY(job.load(PDFOCRProjectLoadChoice::MatchingPagesOnly).isDone());
    QCOMPARE(spy.count(), 1);
    QVERIFY(!job.hasMatch());
    QCOMPARE(m_state->getSession()->getPages(), std::vector<PDFInteger>({ 0, 2 }));
    QCOMPARE(m_state->getResultPages(), std::set<PDFInteger>({ 0 }));
    QCOMPARE(m_state->getResultMatch(0), PDFOCRDocumentState::ResultMatch::Matching);
    QCOMPARE(m_state->getSession()->getPage(2)->regions.size(), size_t(1));
    QCOMPARE(m_state->getCheckedPages(), std::set<PDFInteger>({ 0, 1 }));
    QVERIFY(!m_state->hasUnsavedWork());
    QVERIFY(m_state->hasUnappliedResults());
    QCOMPARE(m_state->getPageFingerprint(0), PDFOCRPagePreparer::computePageFingerprint(documentA.data(), 0));

    // A second load needs a new open
    QCOMPARE(job.load(PDFOCRProjectLoadChoice::MatchingPagesOnly).status, PDFOCRPartStatus::Refused);
}

void OCRProjectTest::loadAllForReviewWritesNothingChanged()
{
    // "Load All for Review/Export" (frame convert-ocr-project-loaded): a page of another content is
    // outdated and for review and export only - the forecast of an apply never writes it; a page
    // the document does not have is parked
    const PDFDocumentPointer documentA = createDocument({ 1, 2, 3, 4, 5, 6 });
    const QString fileName = m_directory->filePath(QStringLiteral("all.ocrproj"));
    QVERIFY(PDFOCRProjectSerializer::save(createProject(documentA.data(), { 0, 1, 2, 5 }), fileName, nullptr));

    QVERIFY(setDocument(*m_state, createDocument({ 1, 9, 3 })) != 0);
    PDFOCRProjectJob job(m_state.get(), nullptr);
    QVERIFY(openFile(job, fileName).outcome.isDone());
    QVERIFY(job.load(PDFOCRProjectLoadChoice::AllPagesForReview).isDone());

    QCOMPARE(m_state->getResultPages(), std::set<PDFInteger>({ 0, 1, 2 }));
    QCOMPARE(m_state->getResultMatch(0), PDFOCRDocumentState::ResultMatch::Matching);
    QCOMPARE(m_state->getResultMatch(1), PDFOCRDocumentState::ResultMatch::Changed);
    QVERIFY(m_state->getSession()->getPage(1)->reviewOnly);
    QCOMPARE(m_state->getParkedResultCount(), 1);
    QVERIFY(!m_state->hasUnsavedWork());

    m_state->setCheckedPages({ 0, 1, 2 });
    PDFOCRApplyRequest request;
    const PDFOCRApplyForecast forecast = PDFOCRApplyPlanner::forecast(m_state.get(), request);
    QVERIFY(std::find(forecast.pagesToWrite.cbegin(), forecast.pagesToWrite.cend(), PDFInteger(1)) == forecast.pagesToWrite.cend());
    QVERIFY(std::find(forecast.pagesToWrite.cbegin(), forecast.pagesToWrite.cend(), PDFInteger(0)) != forecast.pagesToWrite.cend());
}

void OCRProjectTest::loadRefusals()
{
    const QString fileName = m_directory->filePath(QStringLiteral("refusals.ocrproj"));
    QVERIFY(PDFOCRProjectSerializer::save(createProject(m_document.data(), { 0 }), fileName, nullptr));
    PDFOCRProjectJob job(m_state.get(), nullptr);

    // No match yet
    QCOMPARE(job.load(PDFOCRProjectLoadChoice::AllPagesForReview).status, PDFOCRPartStatus::Refused);

    // While something runs: the match waits, the load is refused; afterwards it loads
    QVERIFY(openFile(job, fileName).outcome.isDone());
    QVERIFY(m_state->setActivity(PDFOCRActivity::Preparing));
    QCOMPARE(job.load(PDFOCRProjectLoadChoice::AllPagesForReview).reason, PDFOCRProjectRules::getBusyText());
    QVERIFY(m_state->getSession()->getPages().empty());
    QVERIFY(m_state->setActivity(PDFOCRActivity::None));
    QVERIFY(job.hasMatch());

    // The load replaces the work of the state (the question about it is the GUI's)
    QVERIFY(m_state->setPageResult(m_state->getRevision(), createResult(m_document.data(), 2)));
    QVERIFY(m_state->hasUnsavedWork());
    QVERIFY(job.load(PDFOCRProjectLoadChoice::AllPagesForReview).isDone());
    QCOMPARE(m_state->getSession()->getPages(), std::vector<PDFInteger>({ 0 }));
    QVERIFY(!m_state->hasUnsavedWork());

    // A failed open leaves no match to load
    QVERIFY(!openFile(job, writeFile(QStringLiteral("bad.ocrproj"), "{}")).outcome.isDone());
    QVERIFY(!job.hasMatch());
    QCOMPARE(job.load(PDFOCRProjectLoadChoice::AllPagesForReview).status, PDFOCRPartStatus::Refused);
}

void OCRProjectTest::documentName()
{
    // The name of the PDF of a project; a folder in a foreign file is never followed
    const auto createRoot = [this](const QString& documentFileName)
    {
        PDFOCRProject project = createProject(m_document.data(), { 0 });
        project.document.fileName = documentFileName;
        return PDFOCRProjectSerializer::projectToJson(project);
    };
    PDFOCRProjectDocumentName name = PDFOCRProjectJob::readDocumentName(writeProject(QStringLiteral("a.ocrproj"), createRoot(QStringLiteral("Report 2026.pdf"))));
    QVERIFY(name.outcome.isDone());
    QCOMPARE(name.fileName, QStringLiteral("Report 2026.pdf"));

    name = PDFOCRProjectJob::readDocumentName(writeProject(QStringLiteral("b.ocrproj"), createRoot(QStringLiteral("//server/share/../Report.pdf"))));
    QVERIFY(name.outcome.isDone());
    QCOMPARE(name.fileName, QStringLiteral("Report.pdf"));

    // A share is only text and a name, which no file has, is none (it is shown to the user)
    name = PDFOCRProjectJob::readDocumentName(writeProject(QStringLiteral("d.ocrproj"), createRoot(QStringLiteral("//server/share"))));
    QCOMPARE(name.fileName, QStringLiteral("share"));
    for (const QString& notName : { QStringLiteral(".."), QStringLiteral("a/.."), QStringLiteral("a/"), QString(256, QLatin1Char('a')), QStringLiteral("fdp.%1exe").arg(QChar(0x202E)), QStringLiteral("a\nb.pdf") })
    {
        name = PDFOCRProjectJob::readDocumentName(writeProject(QStringLiteral("e.ocrproj"), createRoot(notName)));
        QVERIFY(name.outcome.isDone());
        QVERIFY2(name.fileName.isEmpty(), qPrintable(name.fileName));
    }
#ifdef Q_OS_WIN
    for (const QString& notName : { QStringLiteral("D:Report.pdf"), QStringLiteral("Report.pdf:stream"), QStringLiteral("C:") })
    {
        name = PDFOCRProjectJob::readDocumentName(writeProject(QStringLiteral("f.ocrproj"), createRoot(notName)));
        QVERIFY2(name.fileName.isEmpty(), qPrintable(name.fileName));
    }
#endif

    name = PDFOCRProjectJob::readDocumentName(writeProject(QStringLiteral("c.ocrproj"), createRoot(QString())));
    QVERIFY(name.outcome.isDone());
    QVERIFY(name.fileName.isEmpty());

    // Not a project: missing, no JSON, a foreign JSON, more containers than the file may have (the bound before the parser)
    const QByteArray containers = QByteArrayLiteral("{\"format\":\"pdf4qt-ocr-project\",\"document\":{\"fileName\":\"a.pdf\"},\"x\":[") + QByteArray("[],").repeated(10 * 1000) + QByteArrayLiteral("0]}");
    for (const QString& fileName : { m_directory->filePath(QStringLiteral("missing.ocrproj")), writeFile(QStringLiteral("text.ocrproj"), "PDF"),
                                     writeFile(QStringLiteral("foreign.ocrproj"), "{\"document\": {\"fileName\": \"a.pdf\"}}"), writeFile(QStringLiteral("containers.ocrproj"), containers) })
    {
        name = PDFOCRProjectJob::readDocumentName(fileName);
        QCOMPARE(name.outcome.status, PDFOCRPartStatus::Failed);
        QVERIFY(!name.outcome.reason.isEmpty());
        QVERIFY(name.fileName.isEmpty());
    }
}

void OCRProjectTest::newRevisionDropsTheMatch()
{
    const QString fileName = m_directory->filePath(QStringLiteral("revision.ocrproj"));
    QVERIFY(PDFOCRProjectSerializer::save(createProject(m_document.data(), { 0 }), fileName, nullptr));
    PDFOCRProjectJob job(m_state.get(), nullptr);

    // An unanswered match is dropped by a new revision: nothing is loaded
    QVERIFY(openFile(job, fileName).outcome.isDone());
    QVERIFY(job.hasMatch());
    QVERIFY(setDocument(*m_state, m_document) != 0);
    QVERIFY(!job.hasMatch());
    QCOMPARE(job.load(PDFOCRProjectLoadChoice::AllPagesForReview).status, PDFOCRPartStatus::Refused);
    QVERIFY(m_state->getSession()->getPages().empty());

    // A running open is canceled by it: reported once, Canceled
    QSignalSpy spy(&job, &PDFOCRProjectJob::opened);
    QVERIFY(job.open(fileName).isDone());
    QVERIFY(setDocument(*m_state, m_document) != 0);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(job.getMatch().outcome.status, PDFOCRPartStatus::Canceled);
    QVERIFY(!job.hasMatch());
    QTest::qWait(200);
    QCOMPARE(spy.count(), 1);
    QVERIFY(!job.hasMatch());
}

void OCRProjectTest::cancelAndDeletion()
{
    const QString fileName = m_directory->filePath(QStringLiteral("cancel.ocrproj"));
    QVERIFY(PDFOCRProjectSerializer::save(createProject(m_document.data(), { 0 }), fileName, nullptr));

    // cancel() of a running open
    {
        PDFOCRProjectJob job(m_state.get(), nullptr);
        QSignalSpy spy(&job, &PDFOCRProjectJob::opened);
        QVERIFY(job.open(fileName).isDone());
        job.cancel();
        QCOMPARE(spy.count(), 1);
        QCOMPARE(job.getMatch().outcome.status, PDFOCRPartStatus::Canceled);
        QVERIFY(!job.isRunning());
    }

    // The job deleted while it opens and while it saves: its work ends by itself, nothing reaches the
    // state; the state deleted before its job (the order of the workspace)
    {
        std::unique_ptr<PDFOCRProjectJob> job = std::make_unique<PDFOCRProjectJob>(m_state.get(), nullptr);
        QVERIFY(job->open(fileName).isDone());
        job.reset();
        QVERIFY(m_state->setPageResult(m_state->getRevision(), createResult(m_document.data(), 1)));
        job = std::make_unique<PDFOCRProjectJob>(m_state.get(), nullptr);
        QVERIFY(job->save(m_directory->filePath(QStringLiteral("deleted"))).isDone());
        job.reset();
        QTest::qWait(200);
        QVERIFY(m_state->hasUnsavedWork());
        QCOMPARE(m_state->getSession()->getPages(), std::vector<PDFInteger>({ 1 }));
    }
    {
        std::unique_ptr<PDFOCRDocumentState> state = std::make_unique<PDFOCRDocumentState>(nullptr);
        setDocument(*state, m_document);
        QVERIFY(state->setPageResult(state->getRevision(), createResult(m_document.data(), 0)));
        PDFOCRProjectJob job(state.get(), nullptr);
        QSignalSpy spy(&job, &PDFOCRProjectJob::saved);
        QVERIFY(job.save(m_directory->filePath(QStringLiteral("orphan"))).isDone());
        state.reset();
        QVERIFY(waitFor(spy));
        QVERIFY(job.getProjectFileName().isEmpty());
        QCOMPARE(job.save(m_directory->filePath(QStringLiteral("orphan2"))).status, PDFOCRPartStatus::Refused);
    }
}

// -------------------------------------------------------------------------
// Stage O4, the fix wave
// -------------------------------------------------------------------------

/// A control of a cancel at its \p canceledFrom-th question (the first is 1)
class OCRProjectTestCountingControl : public PDFOperationControl
{
public:
    explicit OCRProjectTestCountingControl(int canceledFrom) : m_canceledFrom(canceledFrom) { }

    virtual bool isOperationCanceled() const override { return ++m_questions >= m_canceledFrom; }
    int getQuestions() const { return m_questions; }

private:
    int m_canceledFrom = 0;
    mutable int m_questions = 0;
};

void OCRProjectTest::wholeFileContainerBudget()
{
    // R12a-1: the objects and lists of a file within its size / MinimumBytesPerJsonContainer, counted before the
    // parser builds anything. Three pages of 10 000 regions of no known key, each with six lists (7 containers, 1 unit:
    // 7 x MinimumBytesPerJsonContainer is above MinimumBytesPerProjectUnit, so the budget of the units holds); white
    // space makes the size exactly MinimumBytesPerJsonContainer per container (accepted: the regions are dropped and
    // counted) or one byte less (refused by the budget)
    const QByteArray region = "{\"a\":[],\"b\":[],\"c\":[],\"d\":[],\"e\":[],\"f\":[]}";
    QByteArray text = "{\"format\":\"pdf4qt-ocr-project\",\"version\":1,\"configuration\":{\"languages\":[\"eng\"]},\"pages\":[";
    for (int page = 0; page < 3; ++page)
    {
        text += (page > 0 ? "," : "") + QByteArray("{\"pageIndex\":") + QByteArray::number(page) + ",\"state\":\"done\",\"regions\":[";
        for (int i = 0; i < PDFOCRValidator::MaximumRegionsPerPage; ++i)
        {
            text += (i > 0 ? "," : "") + region;
        }
        text += "]}";
    }
    text += "]";
    const qint64 containers = text.count('{') + text.count('[');
    const qint64 atBudget = containers * PDFOCRProjectRules::MinimumBytesPerJsonContainer;
    QVERIFY(atBudget > text.size() + 1);

    const QByteArray accepted = text + QByteArray(qsizetype(atBudget - text.size() - 1), ' ') + "}";
    QCOMPARE(qint64(accepted.size()), atBudget);
    QVERIFY(refusalOf(QStringLiteral("containers-at.ocrproj"), accepted).isEmpty());

    const QByteArray refused = text + QByteArray(qsizetype(atBudget - text.size() - 2), ' ') + "}";
    QCOMPARE(refusalOf(QStringLiteral("containers-above.ocrproj"), refused), QStringLiteral("The file holds more objects and lists than an OCR project of its size can hold."));

    // A string holds no container: braces inside of one (also after an escaped quote) are not counted
    const QByteArray inString = "{\"format\":\"pdf4qt-ocr-project\",\"version\":1,\"configuration\":{\"languages\":[\"eng\"]},\"note\":\"\\\"" + QByteArray(4000, '{') + "\",\"pages\":[]}";
    QVERIFY(refusalOf(QStringLiteral("containers-string.ocrproj"), inString).isEmpty());
}

void OCRProjectTest::wholeFileUnitBudget()
{
    // R12a-1: the blocks, lines, words and regions of all pages within the size / MinimumBytesPerProjectUnit. Three
    // pages of 10 000 empty regions (one unit each); white space makes the size exactly 64 bytes per unit (accepted)
    // or one byte less (refused by the budget)
    QByteArray text = "{\"format\":\"pdf4qt-ocr-project\",\"version\":1,\"configuration\":{\"languages\":[\"eng\"]},\"pages\":[";
    for (int page = 0; page < 3; ++page)
    {
        text += (page > 0 ? "," : "") + QByteArray("{\"pageIndex\":") + QByteArray::number(page) + ",\"state\":\"done\",\"regions\":[";
        for (int i = 0; i < PDFOCRValidator::MaximumRegionsPerPage; ++i)
        {
            text += (i > 0 ? ",{}" : "{}");
        }
        text += "]}";
    }
    text += "]";
    const qint64 units = 3 * qint64(PDFOCRValidator::MaximumRegionsPerPage);
    const qint64 atBudget = units * PDFOCRProjectRules::MinimumBytesPerProjectUnit;

    const QByteArray accepted = text + QByteArray(qsizetype(atBudget - text.size() - 1), ' ') + "}";
    QCOMPARE(qint64(accepted.size()), atBudget);
    QVERIFY(refusalOf(QStringLiteral("units-at.ocrproj"), accepted).isEmpty());

    const QByteArray refused = text + QByteArray(qsizetype(atBudget - text.size() - 2), ' ') + "}";
    QCOMPARE(refusalOf(QStringLiteral("units-above.ocrproj"), refused), QStringLiteral("The project holds more blocks, lines, words and regions than an OCR project of its size can hold."));

    // The budgets of a small file are never below their least values
    QCOMPARE(PDFOCRProjectRules::getJsonContainerBudget(0), PDFOCRProjectRules::MinimumJsonContainerBudget);
    QCOMPARE(PDFOCRProjectRules::getProjectUnitBudget(0), PDFOCRProjectRules::MinimumProjectUnitBudget);
}

void OCRProjectTest::densestFileOfTheToolAccepted()
{
    // R12a-1: a file the tool writes is never refused by the budgets of the whole file - its densest units, a block
    // without a line (4 containers in 78 bytes) and words of one character at zero coordinates, written by the
    // serializer of the tool. The blocks alone are the densest file of units the tool writes (78 bytes per unit), so
    // a budget of units tighter than that refuses the first file. The third file has many regions; every file is
    // opened also as indented JSON (the same project, written by QJsonDocument::Indented). The densest file of
    // containers is a file of rectangles (rectanglesOfTheToolOpen).
    for (int file = 0; file < 3; ++file)
    {
        PDFOCRProject project = createProject(m_document.data(), { 0, 1 });
        if (file == 0)
        {
            PDFOCRPageResult& blocks = project.pages[0];
            for (int i = 0; i < 20000; ++i)
            {
                PDFOCRBlock block;
                block.id = blocks.allocateId();
                blocks.blocks.push_back(block);
            }
        }
        else if (file == 2)
        {
            PDFOCRPageResult& regions = project.pages[0];
            for (int i = 0; i < PDFOCRValidator::MaximumRegionsPerPage; ++i)
            {
                PDFOCRRegion region;
                region.id = regions.allocateId();
                region.rect = QRectF(1, 1, 5, 5);
                regions.regions.push_back(region);
            }
        }
        else
        {
            PDFOCRPageResult& words = project.pages[1];
            PDFOCRLine line;
            line.id = words.allocateId();
            for (int i = 0; i < 20000; ++i)
            {
                PDFOCRWord word;
                word.id = words.allocateId();
                word.text = QStringLiteral("a");
                word.originalText = word.text;
                line.words.push_back(word);
            }
            words.blocks.front().lines.push_back(line);
        }

        const QString fileName = m_directory->filePath(QStringLiteral("dense%1.ocrproj").arg(file));
        QVERIFY(PDFOCRProjectSerializer::save(project, fileName, nullptr));
        QFile compactFile(fileName);
        QVERIFY(compactFile.open(QFile::ReadOnly));
        const QByteArray compact = compactFile.readAll();
        compactFile.close();
        const QByteArray indented = QJsonDocument::fromJson(compact).toJson(QJsonDocument::Indented);
        for (const QByteArray& text : { compact, indented })
        {
            const QString variant = m_directory->filePath(QStringLiteral("dense%1-%2.ocrproj").arg(file).arg(text.size()));
            QVERIFY(!writeFile(QFileInfo(variant).fileName(), text).isEmpty());
            PDFOCRProjectJob job(m_state.get(), nullptr);
            const PDFOCRProjectMatch match = openFile(job, variant);
            QVERIFY2(match.outcome.reason != QStringLiteral("The file holds more objects and lists than an OCR project of its size can hold."), qPrintable(variant));
            QVERIFY2(match.outcome.reason != QStringLiteral("The project holds more blocks, lines, words and regions than an OCR project of its size can hold."), qPrintable(variant));
        }
    }
}

void OCRProjectTest::geometryNumbersInTheirRanges_data()
{
    QTest::addColumn<QString>("member");
    QTest::addColumn<QString>("key");
    QTest::addColumn<QJsonValue>("value");
    QTest::addColumn<bool>("isRefused");

    // R12a-8: the ranges of the page preparer, one row per number (refused) and at its edge (accepted)
    QTest::newRow("rotation 37") << QStringLiteral("geometry") << QStringLiteral("rotation") << QJsonValue(37) << true;
    QTest::newRow("rotation 270") << QStringLiteral("geometry") << QStringLiteral("rotation") << QJsonValue(270) << false;
    QTest::newRow("dpi 1e300") << QStringLiteral("geometry") << QStringLiteral("dpi") << QJsonValue(1e300) << true;
    QTest::newRow("dpi -1") << QStringLiteral("geometry") << QStringLiteral("dpi") << QJsonValue(-1.0) << true;
    QTest::newRow("dpi 1200") << QStringLiteral("geometry") << QStringLiteral("dpi") << QJsonValue(1200.0) << false;
    QTest::newRow("requested dpi 1201") << QStringLiteral("geometry") << QStringLiteral("requestedDpi") << QJsonValue(1201.0) << true;
    // R12c-2: the user unit is what the preparer writes, the raw /UserUnit of the page (ISO 32000-2 Table 31: a
    // positive number) - positive and finite; it reaches no size of a loaded record (the header of isGeometryInRange)
    QTest::newRow("user unit 0") << QStringLiteral("geometry") << QStringLiteral("userUnit") << QJsonValue(0.0) << true;
    QTest::newRow("user unit -1") << QStringLiteral("geometry") << QStringLiteral("userUnit") << QJsonValue(-1.0) << true;
    QTest::newRow("user unit 0.05") << QStringLiteral("geometry") << QStringLiteral("userUnit") << QJsonValue(0.05) << false;
    QTest::newRow("user unit 75000") << QStringLiteral("geometry") << QStringLiteral("userUnit") << QJsonValue(75000.0) << false;
    QTest::newRow("user unit 1e300") << QStringLiteral("geometry") << QStringLiteral("userUnit") << QJsonValue(1e300) << false;
    QTest::newRow("raster -5 x 10") << QStringLiteral("geometry") << QStringLiteral("rasterSize") << QJsonValue(QJsonArray({ -5, 10 })) << true;
    QTest::newRow("raster none") << QStringLiteral("geometry") << QStringLiteral("rasterSize") << QJsonValue(QJsonArray({ -1, -1 })) << false;
    QTest::newRow("engine image 20000 x 20000") << QStringLiteral("geometry") << QStringLiteral("engineImageSize") << QJsonValue(QJsonArray({ 20000, 20000 })) << true;
    QTest::newRow("engine image 16000 x 10000") << QStringLiteral("geometry") << QStringLiteral("engineImageSize") << QJsonValue(QJsonArray({ 16000, 10000 })) << false;
    QTest::newRow("orientation 37") << QStringLiteral("orientation") << QStringLiteral("rotation") << QJsonValue(37) << true;
    QTest::newRow("orientation 90") << QStringLiteral("orientation") << QStringLiteral("rotation") << QJsonValue(90) << false;
    QTest::newRow("deskew 46") << QStringLiteral("orientation") << QStringLiteral("deskewAngle") << QJsonValue(46.0) << true;
    QTest::newRow("deskew -45") << QStringLiteral("orientation") << QStringLiteral("deskewAngle") << QJsonValue(-45.0) << false;
}

void OCRProjectTest::geometryNumbersInTheirRanges()
{
    QFETCH(QString, member);
    QFETCH(QString, key);
    QFETCH(QJsonValue, value);
    QFETCH(bool, isRefused);

    QJsonObject root = createValidRoot();
    patchPage(root, [&member, &key, &value](QJsonObject& page)
    {
        QJsonObject object = page.value(member).toObject();
        object[key] = value;
        page[member] = object;
    });
    const QString reason = refusalOf(QStringLiteral("range.ocrproj"), root);
    if (isRefused)
    {
        QCOMPARE(reason, QStringLiteral("The record of page 1 in the project is damaged: a number of the geometry or of the orientation is out of its range"));
    }
    else
    {
        QVERIFY2(reason.isEmpty(), qPrintable(reason));
    }
}

void OCRProjectTest::saveCanceledBeforeTheCommit()
{
    // R12a-10: a save no longer wanted leaves the file that was there - canceled at the start or right before the
    // rename (after the whole file was written beside it), no other file is left; a save that is wanted writes it
    const QString target = m_directory->filePath(QStringLiteral("kept.ocrproj"));
    QVERIFY(!writeFile(QStringLiteral("kept.ocrproj"), QByteArrayLiteral("old")).isEmpty());
    const PDFOCRProject project = createProject(m_document.data(), { 0 });

    for (const int canceledFrom : { 1, 2 })
    {
        OCRProjectTestCountingControl control(canceledFrom);
        QString error = QStringLiteral("not cleared");
        QVERIFY(!PDFOCRProjectSerializer::save(project, target, &control, &error));
        QVERIFY(error.isEmpty());
        QCOMPARE(control.getQuestions(), canceledFrom);
        QFile file(target);
        QVERIFY(file.open(QFile::ReadOnly));
        QCOMPARE(file.readAll(), QByteArrayLiteral("old"));
        QCOMPARE(QDir(m_directory->path()).entryList(QDir::Files | QDir::Hidden), QStringList({ QStringLiteral("kept.ocrproj") }));
    }

    OCRProjectTestCountingControl never(1000);
    QString error;
    QVERIFY(PDFOCRProjectSerializer::save(project, target, &never, &error));
    QCOMPARE(never.getQuestions(), 2);
    PDFOCRProject loaded;
    QVERIFY(PDFOCRProjectSerializer::load(target, loaded, &error));
    QCOMPARE(loaded.pages.size(), size_t(1));
}

void OCRProjectTest::saveTokenEndedByTheDestructor()
{
    // R12a-10: a job destroyed while it saves ends its token of the save: a late end of that save changes nothing
    // (the tokens of the state count up: the token of the job is the one after the probe)
    QVERIFY(m_state->setPageResult(m_state->getRevision(), createResult(m_document.data(), 0)));
    const quint64 probe = m_state->beginWorkSave();
    QVERIFY(m_state->endWorkSave(probe, false));
    {
        PDFOCRProjectJob job(m_state.get(), nullptr);
        QVERIFY(job.save(m_directory->filePath(QStringLiteral("destroyed"))).isDone());
    }
    QVERIFY(!m_state->endWorkSave(probe + 1, true));
    QVERIFY(m_state->hasUnsavedWork());
    QTest::qWait(200);
    QVERIFY(m_state->hasUnsavedWork());
}

void OCRProjectTest::identifiersKeptAsTheFileGivesThem()
{
    // R12a-12 (the header says what is kept, nothing is renumbered): ids of the file within the range are kept; of
    // two regions with the id 5 the second gets a new one and a block naming 5 belongs to the first; repeated ids of
    // the original recognition stay as they are
    PDFOCRProject project = createProject(m_document.data(), { 0 });
    PDFOCRPageResult& record = project.pages[0];
    PDFOCRRegion first;
    first.id = 5;
    first.rect = QRectF(10, 10, 50, 50);
    PDFOCRRegion second = first;
    second.rect = QRectF(100, 10, 50, 50);
    record.regions = { first, second };
    record.blocks.front().regionId = 5;
    record.blocks.front().lines.front().words.front().id = 123;
    record.originalBlocks.front().lines.front().words[0].id = 7;
    record.originalBlocks.front().lines.front().words[1].id = 7;

    const QString fileName = m_directory->filePath(QStringLiteral("kept-ids.ocrproj"));
    QVERIFY(PDFOCRProjectSerializer::save(project, fileName, nullptr));
    PDFOCRProjectJob job(m_state.get(), nullptr);
    QVERIFY2(openFile(job, fileName).outcome.isDone(), qPrintable(job.getMatch().outcome.reason));
    QVERIFY(job.load(PDFOCRProjectLoadChoice::AllPagesForReview).isDone());

    const PDFOCRPageResult* loaded = m_state->getSession()->getPage(0);
    QVERIFY(loaded);
    QCOMPARE(loaded->regions.size(), size_t(2));
    QCOMPARE(loaded->regions[0].id, 5);
    QVERIFY(loaded->regions[1].id != 5);
    QCOMPARE(loaded->regions[0].rect, QRectF(10, 10, 50, 50));
    QCOMPARE(loaded->blocks.front().regionId, 5);
    QCOMPARE(loaded->blocks.front().lines.front().words.front().id, 123);
    QCOMPARE(loaded->originalBlocks.front().lines.front().words[0].id, 7);
    QCOMPARE(loaded->originalBlocks.front().lines.front().words[1].id, 7);
}

void OCRProjectTest::blankSwitchSavedAndOpened()
{
    // R12a-13: "Recognize this page even if blank" of a page without a result survives a save and an open
    PDFOCRPageSettings settings;
    settings.recognizeIfBlank = true;
    QVERIFY(PDFOCRRegionEdits(m_state.get()).setPageSettings(1, settings).isDone());
    QVERIFY(m_state->setPageResult(m_state->getRevision(), createResult(m_document.data(), 0)));

    PDFOCRProjectJob job(m_state.get(), nullptr);
    QSignalSpy savedSpy(&job, &PDFOCRProjectJob::saved);
    QVERIFY(job.save(m_directory->filePath(QStringLiteral("blank"))).isDone());
    QVERIFY(waitFor(savedSpy));
    QVERIFY(job.getSaveReport().outcome.isDone());

    PDFOCRDocumentState opened(nullptr);
    setDocument(opened, m_document);
    QVERIFY(!PDFOCRRegionEdits(&opened).getPageSettings(1).recognizeIfBlank);
    PDFOCRProjectJob openJob(&opened, nullptr);
    QVERIFY2(openFile(openJob, m_directory->filePath(QStringLiteral("blank.ocrproj"))).outcome.isDone(), qPrintable(openJob.getMatch().outcome.reason));
    QVERIFY(openJob.load(PDFOCRProjectLoadChoice::MatchingPagesOnly).isDone());
    QVERIFY(PDFOCRRegionEdits(&opened).getPageSettings(1).recognizeIfBlank);
}

void OCRProjectTest::excludedRegionCostBound()
{
    // C-12: the load marks every word against every excluded rectangle in the GUI thread - a record above
    // MaximumExcludedRegionChecks pairs keeps none of its regions (dropped and counted), at the bound it keeps them;
    // redactions of the analysis alone above it drop the marks of the redactions (R12c-2, below)
    const int regionCount = 1000;
    const int wordsAtBound = int(PDFOCRProjectRules::MaximumExcludedRegionChecks / regionCount);
    const auto createRecord = [this](int wordCount, int regions, int redactions) -> QString
    {
        PDFOCRProject project = createProject(m_document.data(), { 0 });
        PDFOCRPageResult& record = project.pages[0];
        record.blocks.clear();
        record.originalBlocks.clear();
        PDFOCRBlock block;
        block.id = record.allocateId();
        for (int lineIndex = 0; lineIndex * 100 < wordCount; ++lineIndex)
        {
            PDFOCRLine line;
            line.id = record.allocateId();
            for (int i = lineIndex * 100; i < qMin(wordCount, (lineIndex + 1) * 100); ++i)
            {
                PDFOCRWord word;
                word.id = record.allocateId();
                word.text = QStringLiteral("w");
                word.originalText = word.text;
                word.quad = PDFOCRQuad::fromRect(QRectF(1 + (i % 100) * 1.9, 1 + lineIndex % 90, 1, 1));
                line.words.push_back(word);
            }
            line.updateGeometryFromWords();
            block.lines.push_back(line);
        }
        block.updateGeometryFromLines();
        record.blocks.push_back(block);
        for (int i = 0; i < regions; ++i)
        {
            PDFOCRRegion region;
            region.id = record.allocateId();
            region.type = PDFOCRRegionType::Exclude;
            region.rect = QRectF(10 + (i % 10) * 10, 10 + (i % 7) * 5, 20, 20);
            record.regions.push_back(region);
        }
        for (int i = 0; i < redactions; ++i)
        {
            record.analysis.redactionRectangles.push_back(QRectF(1, 1, 2, 2));
        }
        const QString fileName = m_directory->filePath(QStringLiteral("cost-%1-%2-%3.ocrproj").arg(wordCount).arg(regions).arg(redactions));
        return PDFOCRProjectSerializer::save(project, fileName, nullptr) ? fileName : QString();
    };

    {
        PDFOCRProjectJob job(m_state.get(), nullptr);
        const PDFOCRProjectMatch match = openFile(job, createRecord(wordsAtBound, regionCount, 0));
        QVERIFY2(match.outcome.isDone(), qPrintable(match.outcome.reason));
        QCOMPARE(match.droppedRegions, 0);
    }
    {
        PDFOCRProjectJob job(m_state.get(), nullptr);
        const PDFOCRProjectMatch match = openFile(job, createRecord(wordsAtBound + 1, regionCount, 0));
        QVERIFY2(match.outcome.isDone(), qPrintable(match.outcome.reason));
        QCOMPARE(match.droppedRegions, regionCount);
        QVERIFY(job.load(PDFOCRProjectLoadChoice::AllPagesForReview).isDone());
        QVERIFY(m_state->getSession()->getPage(0)->regions.empty());
    }
    // R12c-2: redactions alone above the budget do not refuse the file - the record loses the marks of its redactions
    // (dropped and counted), its words and its regions stay: 5 000 words x 4 001 redactions = 20 005 000 pairs; at
    // 5 000 x 4 000 = 20 000 000 (the budget) nothing is dropped
    {
        PDFOCRProjectJob job(m_state.get(), nullptr);
        const PDFOCRProjectMatch match = openFile(job, createRecord(5000, 0, 4000));
        QVERIFY2(match.outcome.isDone(), qPrintable(match.outcome.reason));
        QCOMPARE(match.droppedRedactionMarks, 0);
        QVERIFY(job.load(PDFOCRProjectLoadChoice::AllPagesForReview).isDone());
        QCOMPARE(m_state->getSession()->getPage(0)->analysis.redactionRectangles.size(), size_t(4000));
    }
    {
        PDFOCRProjectJob job(m_state.get(), nullptr);
        const PDFOCRProjectMatch match = openFile(job, createRecord(5000, 0, 4001));
        QVERIFY2(match.outcome.isDone(), qPrintable(match.outcome.reason));
        QCOMPARE(match.droppedRedactionMarks, 1);
        QCOMPARE(match.droppedRegions, 0);
        QVERIFY(job.load(PDFOCRProjectLoadChoice::AllPagesForReview).isDone());
        const PDFOCRPageResult* loaded = m_state->getSession()->getPage(0);
        QVERIFY(loaded);
        QCOMPARE(loaded->getWords().size(), size_t(5000));
        QVERIFY(loaded->analysis.redactionRectangles.empty());
    }
}

void OCRProjectTest::rectanglesOfTheToolOpen()
{
    // The owner's decision of 2026-12-20: a project the tool writes opens. The analysis of a page keeps the rectangles
    // of its annotations and of its text as [x,y,w,h] (PDFJsonHelper::rectToJson), and a PDF often writes the /Rect of
    // an annotation in whole points - a page of thousands of links and little recognized text is a file of rectangles
    // of small integers. Three pages of MaximumAnalysisRectangles annotation and text rectangles at 1 - 99 pt (a
    // rectangle is one list of four values: with its comma at most 13 bytes) and the two words of createResult, written
    // by the serializer of the tool: fewer than 15 bytes per rectangle, so fewer than 15 bytes per object or list and
    // fewer than 3 bytes per value - below the 16 bytes per container and the 3.2 bytes per value that FX12c's budgets
    // asked. The file opens, and the load keeps every rectangle and every word.
    PDFOCRProject project = createProject(m_document.data(), { 0, 1, 2 });
    qint64 rectangles = 0;
    for (auto& item : project.pages)
    {
        for (int i = 0; i < PDFOCRProjectRules::MaximumAnalysisRectangles; ++i)
        {
            const QRectF rect(1 + i % 99, 1 + (i / 99) % 99, 1 + i % 9, 1 + i % 7);
            item.second.analysis.annotationRectangles.push_back(rect);
            item.second.analysis.textRectangles.push_back(rect.translated(0, 1));
            rectangles += 2;
        }
    }
    const QString fileName = m_directory->filePath(QStringLiteral("rectangles.ocrproj"));
    QVERIFY(PDFOCRProjectSerializer::save(project, fileName, nullptr));
    const qint64 fileSize = QFileInfo(fileName).size();
    QVERIFY2(fileSize < 15 * rectangles, qPrintable(QStringLiteral("%1 bytes, %2 rectangles").arg(fileSize).arg(rectangles)));

    PDFOCRProjectJob job(m_state.get(), nullptr);
    const PDFOCRProjectMatch match = openFile(job, fileName);
    QVERIFY2(match.outcome.isDone(), qPrintable(match.outcome.reason));
    QVERIFY(job.load(PDFOCRProjectLoadChoice::MatchingPagesOnly).isDone());
    for (const auto& item : project.pages)
    {
        const PDFOCRPageResult* loaded = m_state->getSession()->getPage(item.first);
        QVERIFY(loaded);
        QVERIFY(loaded->analysis.annotationRectangles == item.second.analysis.annotationRectangles);
        QVERIFY(loaded->analysis.textRectangles == item.second.analysis.textRectangles);
        QCOMPARE(loaded->getWords().size(), size_t(2));
    }
}

void OCRProjectTest::parkedResultsRoundTrip()
{
    // R12c-8, J-1: page 3 with a result and an own language is removed (a revision of 2 pages parks the result with its
    // exception); Save Project writes it past the 2 pages. Open: frame 107 names it by its label "3" apart from the
    // pages the document does not have (none), and the primary choice "Load Matching Pages Only" keeps it parked;
    // saved again and opened again it is still there with its text; when its page comes back (the document of 3
    // pages) the result and its exception are on page 3
    PDFOCRPageResult result = createResult(m_document.data(), 2);
    result.pageLabel = QStringLiteral("3");
    result.geometry.cropBox = m_document->getCatalog()->getPage(2)->getCropBox();
    QVERIFY(m_state->setPageResult(m_state->getRevision(), result));
    PDFOCRPageSettings german;
    german.languages = QStringList({ QStringLiteral("deu") });
    QVERIFY(PDFOCRRegionEdits(m_state.get()).setPageSettings(2, german).isDone());

    const PDFDocumentPointer twoPages = createDocument(2);
    QVERIFY(setDocument(*m_state, twoPages) != 0);
    QCOMPARE(m_state->getParkedResultCount(), 1);

    const auto saveAndOpen = [this, &twoPages](PDFOCRDocumentState* from, const QString& name, PDFOCRProjectLoadChoice choice) -> std::unique_ptr<PDFOCRDocumentState>
    {
        {
            PDFOCRProjectJob job(from, nullptr);
            QSignalSpy savedSpy(&job, &PDFOCRProjectJob::saved);
            if (!job.save(m_directory->filePath(name)).isDone() || !waitFor(savedSpy) || !job.getSaveReport().outcome.isDone())
            {
                return nullptr;
            }
        }
        std::unique_ptr<PDFOCRDocumentState> opened = std::make_unique<PDFOCRDocumentState>(nullptr);
        setDocument(*opened, twoPages);
        PDFOCRProjectJob openJob(opened.get(), nullptr);
        const PDFOCRProjectMatch match = openFile(openJob, m_directory->filePath(name + QStringLiteral(".ocrproj")));
        const bool isNamedApart = match.outcome.isDone() && match.parkedPages.size() == 1 && match.parkedPageLabels == QStringList({ QStringLiteral("3") }) &&
                                  match.missingPages.empty() && match.changedPages.empty() && match.isMismatch();
        if (!isNamedApart || !openJob.load(choice).isDone())
        {
            return nullptr;
        }
        return opened;
    };
    const auto parkedText = [](const PDFOCRDocumentState& state) -> QString
    {
        for (const PDFInteger pageIndex : state.getSession()->getPages())
        {
            if (PDFOCRDocumentState::isParkingIndex(pageIndex))
            {
                return state.getSession()->getPage(pageIndex)->blocks.front().lines.front().getText();
            }
        }
        return QString();
    };

    std::unique_ptr<PDFOCRDocumentState> first = saveAndOpen(m_state.get(), QStringLiteral("parked"), PDFOCRProjectLoadChoice::MatchingPagesOnly);
    QVERIFY(first);
    QCOMPARE(first->getParkedResultCount(), 1);
    QCOMPARE(parkedText(*first), QStringLiteral("page3word1 page3word2"));

    std::unique_ptr<PDFOCRDocumentState> second = saveAndOpen(first.get(), QStringLiteral("parked"), PDFOCRProjectLoadChoice::AllPagesForReview);
    QVERIFY(second);
    QCOMPARE(second->getParkedResultCount(), 1);
    QCOMPARE(parkedText(*second), QStringLiteral("page3word1 page3word2"));

    // Its page comes back: the result and its exception are on page 3
    const quint64 revision = setDocument(*second, m_document);
    QVERIFY(second->setPageFingerprint(revision, 2, PDFOCRPagePreparer::computePageFingerprint(m_document.data(), 2)));
    QCOMPARE(second->getParkedResultCount(), 0);
    QVERIFY(second->getSession()->getPage(2));
    QCOMPARE(second->getSession()->getPage(2)->blocks.front().lines.front().getText(), QStringLiteral("page3word1 page3word2"));
    QCOMPARE(PDFOCRRegionEdits(second.get()).getPageSettings(2).languages, std::optional<QStringList>(QStringList({ QStringLiteral("deu") })));
}

void OCRProjectTest::userUnitOfThePageSavedAndOpened()
{
    // R12c-2: a page with /UserUnit 0.05 (ISO 32000-2 Table 31: a positive number, legal) - the preparer writes the raw
    // value into the geometry of the record; the project the tool saves from it opens with its words
    PDFOCRPageResult result = createResult(m_document.data(), 0);
    result.geometry.userUnit = 0.05;
    QVERIFY(m_state->setPageResult(m_state->getRevision(), result));
    PDFOCRProjectJob job(m_state.get(), nullptr);
    QSignalSpy savedSpy(&job, &PDFOCRProjectJob::saved);
    QVERIFY(job.save(m_directory->filePath(QStringLiteral("user-unit"))).isDone());
    QVERIFY(waitFor(savedSpy));
    QVERIFY(job.getSaveReport().outcome.isDone());

    PDFOCRDocumentState opened(nullptr);
    setDocument(opened, m_document);
    PDFOCRProjectJob openJob(&opened, nullptr);
    QVERIFY2(openFile(openJob, m_directory->filePath(QStringLiteral("user-unit.ocrproj"))).outcome.isDone(), qPrintable(openJob.getMatch().outcome.reason));
    QVERIFY(openJob.load(PDFOCRProjectLoadChoice::MatchingPagesOnly).isDone());
    const PDFOCRPageResult* loaded = opened.getSession()->getPage(0);
    QVERIFY(loaded);
    QCOMPARE(loaded->geometry.userUnit, 0.05);
    QCOMPARE(loaded->getWords().size(), result.getWords().size());
}

void OCRProjectTest::perspectiveOfTheSettingsOnEveryPage()
{
    // J-3 (REZ): corners in the settings of a project apply to every page without corners of its own, and the preparer
    // makes the corrected image of the size of their edges. Corners far outside of the pages (finite, convex, inside
    // of the coordinate limit of a word - accepted before) refuse the file with the reason of the rule of the corners
    // of a page; corners on every page (200 x 100) are kept by the load
    const auto saveWithPerspective = [this](const QString& name, const QRectF& corners) -> QString
    {
        PDFOCRProject project = createProject(m_document.data(), { 0 });
        project.configuration.preprocessing.perspective = PDFOCRQuad::fromRect(corners);
        const QString fileName = m_directory->filePath(name);
        return PDFOCRProjectSerializer::save(project, fileName, nullptr) ? fileName : QString();
    };

    const QString outside = saveWithPerspective(QStringLiteral("perspective-outside.ocrproj"), QRectF(-5000, -5000, 10000, 10000));
    QVERIFY(!outside.isEmpty());
    {
        PDFOCRProjectJob job(m_state.get(), nullptr);
        const PDFOCRProjectMatch match = openFile(job, outside);
        QCOMPARE(match.outcome.status, PDFOCRPartStatus::Failed);
        QCOMPARE(match.outcome.reason, QStringLiteral("The settings of the project are not valid: %1").arg(PDFOCRRegionEdits::getPerspectiveOutsideText()));
    }

    const QString inside = saveWithPerspective(QStringLiteral("perspective-inside.ocrproj"), QRectF(10, 10, 180, 80));
    QVERIFY(!inside.isEmpty());
    PDFOCRProjectJob job(m_state.get(), nullptr);
    const PDFOCRProjectMatch match = openFile(job, inside);
    QVERIFY2(match.outcome.isDone(), qPrintable(match.outcome.reason));
    QVERIFY(job.load(PDFOCRProjectLoadChoice::MatchingPagesOnly).isDone());
    QCOMPARE(m_state->getSession()->getConfiguration().preprocessing.perspective, std::optional<PDFOCRQuad>(PDFOCRQuad::fromRect(QRectF(10, 10, 180, 80))));
}

QTEST_MAIN(OCRProjectTest)

#include "tst_ocrprojecttest.moc"
