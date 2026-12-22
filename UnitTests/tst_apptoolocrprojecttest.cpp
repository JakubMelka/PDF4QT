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

// Recognize Text, stage O4, package PROJECT: the application side of the project file (frames
// convert-ocr-menus-project 104, -project-open-unsaved 106, -project-mismatch 107, -project-loaded
// 108, -project-save-encrypted 109, -close-unsaved 111, -no-engine 116) - the texts, the items of
// the menu point Project, the flows of the save and of the open with their questions over the real
// job of the core, the save of the leave, the deletion order. The file dialogs are answered by the
// handlers of the test; every file is in the temporary folder of the test.

#include "appdocumentfixture.h"

#include "pdfappdocumentpanels_common.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrproject.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolgui_ocr.h"

#include "pdfcomponentpanels.h"
#include "pdfconstants.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrenvironment.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrproject.h"
#include "pdfocrprojectrules.h"
#include "pdfocrreviewedits.h"
#include "pdfocrsession.h"

#include <QtTest>
#include <QAction>
#include <QElapsedTimer>
#include <QMenu>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>
#include <QThreadPool>
#include <QVBoxLayout>

#include <atomic>
#include <memory>
#include <vector>

using namespace pdf;
using pdftest::AppDocumentFixture;

/// A workspace without a runtime, a document of three pages, a host of the dialogs and the project part
class OCRProjectFixture
{
public:
    explicit OCRProjectFixture(const QString& documentPath, const std::vector<int>& widths = { 1, 2, 3 })
    {
        workspace = std::make_unique<PDFAppOcrWorkspace>(nullptr, nullptr);
        document = createDocument(widths);
        workspace->setDocument(document, 1, documentPath, PDFDocumentToolRenderContext());
        host = std::make_unique<QWidget>();
        new QVBoxLayout(host.get());
        host->resize(800, 600);
        host->show();
        part = PDFAppOcrProjectPart::get(workspace.get());
        part->setDialogParent(host.get());
    }

    ~OCRProjectFixture()
    {
        host.reset();
        AppDocumentFixture::deleteNow(workspace.release());
        AppDocumentFixture::settle();
    }

    PDFOCRDocumentState* getState() const { return workspace->getState(); }
    PDFOCRSession* getSession() const { return workspace->getState()->getSession(); }

    /// Other facts of the held document (a new revision of the same document)
    void setFacts(bool canCopyContent, bool isEncrypted, const QString& fileName)
    {
        PDFOCRRevisionSettings settings;
        settings.document = document;
        PDFOCRDocumentFacts facts;
        facts.fileName = fileName;
        facts.canModify = true;
        facts.canCopyContent = canCopyContent;
        facts.isEncrypted = isEncrypted;
        getState()->setRevision(PDFOCRRevisionEnvironment::create(settings), facts);
    }

    static PDFDocumentPointer createDocument(const std::vector<int>& widths)
    {
        PDFDocumentBuilder builder;
        for (const int width : widths)
        {
            const PDFObjectReference pageReference = builder.appendPage(QRectF(0, 0, 300, 200));
            QByteArray content = QStringLiteral("%1 w 10 10 m 100 100 l S").arg(width).toLatin1();
            PDFDictionaryBuilder contentDictionary;
            contentDictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(content.size()));
            const PDFObjectReference contentReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(contentDictionary), std::move(content))));
            PDFDictionaryBuilder pageDictionary;
            pageDictionary.addEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createReference(contentReference));
            builder.mergeTo(pageReference, PDFObject::createDictionary(std::move(pageDictionary)));
        }
        return PDFDocumentPointer(new PDFDocument(builder.build()));
    }

    /// A result of two words with the fingerprint of the page of \p source
    static PDFOCRPageResult createResult(const PDFDocument* source, PDFInteger pageIndex)
    {
        PDFOCRPageResult result;
        result.pageIndex = pageIndex;
        result.state = PDFOCRPageState::Done;
        result.pageFingerprint = PDFOCRPagePreparer::computePageFingerprint(source, pageIndex);
        result.generation = 1;
        PDFOCRBlock block;
        block.id = result.allocateId();
        PDFOCRLine line;
        line.id = result.allocateId();
        for (int i = 0; i < 2; ++i)
        {
            PDFOCRWord word;
            word.id = result.allocateId();
            word.text = QStringLiteral("p%1w%2").arg(pageIndex + 1).arg(i + 1);
            word.originalText = word.text;
            word.quad = PDFOCRQuad::fromRect(QRectF(20 + 60 * i, 60, 40, 15));
            word.confidence = PDFOCRConfidence::fromRaw(90.0, 0.0, 100.0, PDFOCRConfidenceLevel::Word);
            line.words.push_back(std::move(word));
        }
        line.updateGeometryFromWords();
        block.lines.push_back(std::move(line));
        block.updateGeometryFromLines();
        result.blocks.push_back(std::move(block));
        return result;
    }

    bool setResult(PDFInteger pageIndex)
    {
        return getState()->setPageResult(getState()->getRevision(), createResult(document.data(), pageIndex));
    }

    /// A project of \p pages of \p source, written by the serializer
    static bool writeProject(const PDFDocument* source, const std::vector<PDFInteger>& pages, const QString& fileName, const std::vector<PDFOCRRegion>& regionsOfFirst = { })
    {
        PDFOCRProject project;
        project.configuration.languages = { QStringLiteral("eng") };
        project.modified = QDateTime(QDate(2026, 10, 4), QTime(16, 20), QTimeZone::UTC);
        for (const PDFInteger pageIndex : pages)
        {
            project.pages[pageIndex] = createResult(source, pageIndex);
            project.selectedPages.push_back(pageIndex);
        }
        if (!pages.empty())
        {
            project.pages[pages.front()].regions = regionsOfFirst;
        }
        return PDFOCRProjectSerializer::save(project, fileName, nullptr);
    }

    std::unique_ptr<PDFAppOcrWorkspace> workspace;
    PDFDocumentPointer document;
    std::unique_ptr<QWidget> host;
    QPointer<PDFAppOcrProjectPart> part;
};

class AppToolOcrProjectTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    // The texts of the frames
    void textsOfTheFrames();
    void mismatchDialogContent();
    void proposedFileNames();

    // The items of the menu point Project
    void menuItems();
    void menuItemsRefused();

    // The save
    void saveThroughTheMenu();
    void saveAddsTheExtension();
    void saveOfAnEncryptedDocument();
    void saveRefusedWithoutThePermission();
    void saveFailureIsShown();

    // The open
    void openAndLoad();
    void openAsksAboutUnsavedWork();
    void openSavesFirst();
    void openOfAMismatch();
    void openRefusedFileIsShown();
    void openWithoutAnEngineAndWhileBusy();
    void newRevisionClosesTheQuestions();

    // The save of the leave (frame 111)
    void leaveSaveWritten();
    void leaveSaveCanceledAndFailed();
    void leaveSaveOfAnEncryptedDocument();
    void leaveSaveRefused();

    // Lifetime
    void deletionOrder_data();
    void deletionOrder();

    // Stage O4, the fix wave
    void openAsksAgainWhenTheWorkChanged();
    void failureAnswerOfAnOldDialog();
    void fileChosenAfterANewRevision();

    // The control review R12c (FX12c)
    void factRowsOfRemovedPages();
    void statusWhileReadingAndWriting();

private:
    static int timeout(int milliseconds = 30000) { return milliseconds * AppDocumentFixture::getTimeoutFactor(); }

    QString path(const QString& name) const { return m_directory->filePath(name); }

    /// The file dialogs of the test: each request is answered by the next answer (empty = canceled)
    void setSaveAnswers(const QStringList& answers);
    void setOpenAnswers(const QStringList& answers);

    /// Clicks the button of the open question of the part
    static bool click(PDFAppOcrProjectPart* part, const char* objectName);

    /// Holds every thread of the global pool until \p release is set (the work of a job waits); \returns all are held
    static bool blockPool(std::atomic<bool>* release, std::atomic<int>* blocked);

    std::unique_ptr<QTemporaryDir> m_directory;
    QStringList m_saveAnswers;
    QStringList m_openAnswers;
    QStringList m_saveRequests;     ///< The proposed files of the requests
    QStringList m_saveFilters;
    QStringList m_openRequests;     ///< The folders of the requests
    QStringList m_openFilters;
};

void AppToolOcrProjectTest::init()
{
    m_directory = std::make_unique<QTemporaryDir>();
    QVERIFY(m_directory->isValid());
    m_saveAnswers.clear();
    m_openAnswers.clear();
    m_saveRequests.clear();
    m_saveFilters.clear();
    m_openRequests.clear();
    m_openFilters.clear();
    // The tools are registered before the registry is cleared: the context of a row adds no parts, a row has only its own
    pdf::PDFAppToolGUIOcr::registerOcrTools(true);
    PDFAppOcrContributions::clear();
    PDFAppOcrProjectPart::registerPart();
    setSaveAnswers({ });
    setOpenAnswers({ });
}

void AppToolOcrProjectTest::cleanup()
{
    PDFAppPanelFileDialogs::setSaveHandler(PDFAppPanelFileDialogs::FileHandler());
    PDFAppPanelFileDialogs::setOpenHandler(PDFAppPanelFileDialogs::FileHandler());
    PDFAppOcrContributions::clear();
    AppDocumentFixture::settle();
    m_directory.reset();
}

void AppToolOcrProjectTest::setSaveAnswers(const QStringList& answers)
{
    m_saveAnswers = answers;
    PDFAppPanelFileDialogs::setSaveHandler([this](QWidget*, const QString&, const QString& proposed, const QString& filter)
    {
        m_saveRequests << proposed;
        m_saveFilters << filter;
        return m_saveAnswers.isEmpty() ? QString() : m_saveAnswers.takeFirst();
    });
}

void AppToolOcrProjectTest::setOpenAnswers(const QStringList& answers)
{
    m_openAnswers = answers;
    PDFAppPanelFileDialogs::setOpenHandler([this](QWidget*, const QString&, const QString& folder, const QString& filter)
    {
        m_openRequests << folder;
        m_openFilters << filter;
        return m_openAnswers.isEmpty() ? QString() : m_openAnswers.takeFirst();
    });
}

bool AppToolOcrProjectTest::blockPool(std::atomic<bool>* release, std::atomic<int>* blocked)
{
    QThreadPool* pool = QThreadPool::globalInstance();
    const int threads = pool->maxThreadCount();
    for (int i = 0; i < threads; ++i)
    {
        pool->start([release, blocked]()
        {
            ++(*blocked);
            QElapsedTimer timer;
            timer.start();
            while (!release->load() && timer.elapsed() < timeout())
            {
                QThread::msleep(1);
            }
        });
    }

    QElapsedTimer timer;
    timer.start();
    while (blocked->load() < threads && timer.elapsed() < timeout())
    {
        QThread::msleep(1);
    }
    return blocked->load() == threads;
}

bool AppToolOcrProjectTest::click(PDFAppOcrProjectPart* part, const char* objectName)
{
    QDialog* dialog = part ? part->getDialog() : nullptr;
    QPushButton* button = dialog ? dialog->findChild<QPushButton*>(QLatin1String(objectName)) : nullptr;
    if (!button || !button->isEnabled() || !dialog->isVisible())
    {
        return false;
    }
    button->click();
    return true;
}

// -------------------------------------------------------------------------
// The texts of the frames
// -------------------------------------------------------------------------

void AppToolOcrProjectTest::textsOfTheFrames()
{
    // Frame 104
    QCOMPARE(PDFAppOcrProjectPart::getOpenText(), QStringLiteral("Open project…"));
    QCOMPARE(PDFAppOcrProjectPart::getOpenDescription(), QStringLiteral("Settings, results and corrections saved earlier"));
    QCOMPARE(PDFAppOcrProjectPart::getSaveText(), QStringLiteral("Save project…"));
    QCOMPARE(PDFAppOcrProjectPart::getSaveDescription(), QStringLiteral("Keeps the settings, results and corrections"));
    PDFOCRProjectSaveReport report;
    report.fileName = QStringLiteral("D:/Scans/Project_Report_2026.ocrproj");
    report.pages = 43;
    report.correctedPages = 3;
    QCOMPARE(PDFAppOcrProjectPart::getSavedStatus(report), QStringLiteral("Project saved: Project_Report_2026.ocrproj · 43 pages, 3 with corrections"));

    // Frame 106
    QCOMPARE(PDFAppOcrProjectPart::getUnsavedTitle(), QStringLiteral("The current results and corrections are not saved"));
    QCOMPARE(PDFAppOcrProjectPart::getUnsavedText(), QStringLiteral("They will be replaced by the project. Save them into a project first, or discard them and open the project."));

    // Frame 107
    QCOMPARE(PDFAppOcrProjectMismatchDialog::getTitle(), QStringLiteral("The project does not fully match the opened document"));
    QCOMPARE(PDFAppOcrProjectMismatchDialog::getNoteText(), QStringLiteral("Pages with different content can be loaded for review and export only; they cannot be written into this PDF."));

    // Frame 108 (the page list by the formatter of the tool)
    QCOMPARE(PDFAppOcrProjectPart::getLoadedStatus(48, { 2, 7, 11 }), QStringLiteral("Project loaded: 48 pages · pages 3, 8, 12 have different content and are for review and export only"));
    QCOMPARE(PDFAppOcrProjectPart::getLoadedStatus(48, { 2 }), QStringLiteral("Project loaded: 48 pages · page 3 has different content and is for review and export only"));
    QCOMPARE(PDFAppOcrProjectPart::getLoadedStatus(48, { }), QStringLiteral("Project loaded: 48 pages"));

    // Frame 109
    QCOMPARE(PDFAppOcrProjectPart::getEncryptedTitle(), QStringLiteral("The document is encrypted"));
    QCOMPARE(PDFAppOcrProjectPart::getEncryptedText(), QStringLiteral("The OCR project stores the recognized text in a readable, unencrypted form. Save it only where the text may be read."));

    // No frame: the dropped values
    QVERIFY(PDFAppOcrProjectPart::getDroppedText(0, 0).isEmpty());
    QCOMPARE(PDFAppOcrProjectPart::getDroppedText(3, 2), QStringLiteral("Left out as they do not fit this document: 3 regions, 2 page settings"));
    QCOMPARE(PDFAppOcrProjectPart::getDroppedText(0, 2), QStringLiteral("Left out as they do not fit this document: 2 page settings"));
}

void AppToolOcrProjectTest::factRowsOfRemovedPages()
{
    // R12c-8: frame 107 names the results of removed pages apart from the pages the document does not have, by the
    // labels their pages had (never an index of the file); at most MaximumParkedPageLabels labels, the rest counted
    PDFOCRProjectMatch match;
    match.matchingPages = { 0, 1 };
    match.missingPages = { 4 };
    match.parkedPages = { 43, 44 };
    match.parkedPageLabels = { QStringLiteral("iii"), QString() };
    std::vector<std::pair<QString, QString>> rows = PDFAppOcrProjectMismatchDialog::getFactRows(match);
    QCOMPARE(rows.size(), size_t(3));
    QCOMPARE(rows[1], std::make_pair(QStringLiteral("Not in the document"), QStringLiteral("5")));
    QCOMPARE(rows[2], std::make_pair(QStringLiteral("Results of removed pages: 2"), QStringLiteral("iii, a page without a label")));

    match.missingPages.clear();
    match.parkedPages.clear();
    match.parkedPageLabels.clear();
    for (int i = 0; i < 12; ++i)
    {
        match.parkedPages.push_back(43 + i);
        if (i < PDFOCRProjectMatch::MaximumParkedPageLabels)
        {
            match.parkedPageLabels << QString::number(i + 1);
        }
    }
    rows = PDFAppOcrProjectMismatchDialog::getFactRows(match);
    QCOMPARE(rows.size(), size_t(2));
    QCOMPARE(rows[1], std::make_pair(QStringLiteral("Results of removed pages: 12"), QStringLiteral("1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 2 more")));
    QVERIFY(match.isMismatch());
}

void AppToolOcrProjectTest::mismatchDialogContent()
{
    // Frame 107: the subtitle names the file (never its folder) and the time; the facts; the choices
    PDFOCRProjectMatch match;
    match.fileName = QStringLiteral("D:/Scans/Project_Report_2026.ocrproj");
    match.savedTime = QDateTime(QDate(2026, 10, 4), QTime(16, 20), QTimeZone::UTC);
    for (PDFInteger page = 0; page < 45; ++page)
    {
        match.matchingPages.push_back(page);
    }
    match.changedPages = { 2, 7, 11 };
    match.missingPages = { 48 };

    QVERIFY(PDFAppOcrProjectMismatchDialog::getSubtitle(match).startsWith(QStringLiteral("Project_Report_2026.ocrproj · saved ")));
    QVERIFY(!PDFAppOcrProjectMismatchDialog::getSubtitle(match).contains(QStringLiteral("Scans")));
    PDFOCRProjectMatch noTime = match;
    noTime.savedTime = QDateTime();
    QCOMPARE(PDFAppOcrProjectMismatchDialog::getSubtitle(noTime), QStringLiteral("Project_Report_2026.ocrproj"));

    QWidget host;
    PDFAppOcrProjectMismatchDialog dialog(match, &host);
    QCOMPARE(dialog.getFacts()->getRowCount(), 3);
    QCOMPARE(dialog.getFacts()->getKey(0), QStringLiteral("Matching pages"));
    QCOMPARE(dialog.getFacts()->getValue(0), QStringLiteral("45"));
    QCOMPARE(dialog.getFacts()->getKey(1), QStringLiteral("Different content"));
    QCOMPARE(dialog.getFacts()->getValue(1), QStringLiteral("3, 8, 12"));
    QCOMPARE(dialog.getFacts()->getKey(2), QStringLiteral("Not in the document"));
    QCOMPARE(dialog.getFacts()->getValue(2), QStringLiteral("49"));
    QCOMPARE(dialog.getLoadAllButton()->text(), QStringLiteral("Load All for Review/Export"));
    QCOMPARE(dialog.getLoadMatchingButton()->text(), QStringLiteral("Load Matching Pages Only"));
    QVERIFY(dialog.getLoadMatchingButton()->isEnabled());

    // Without a matching page the choice is disabled with its reason
    PDFOCRProjectMatch none = match;
    none.matchingPages.clear();
    none.missingPages.clear();
    PDFAppOcrProjectMismatchDialog noneDialog(none, &host);
    QCOMPARE(noneDialog.getFacts()->getRowCount(), 2);
    QVERIFY(!noneDialog.getLoadMatchingButton()->isEnabled());
    QCOMPARE(noneDialog.getLoadMatchingButton()->toolTip(), PDFAppOcrProjectMismatchDialog::getNoMatchingPagesText());
}

void AppToolOcrProjectTest::proposedFileNames()
{
    QCOMPARE(PDFAppOcrProjectPart::getProposedFileName(QString(), QStringLiteral("D:/Scans/Project_Report_2026.pdf")), QStringLiteral("D:/Scans/Project_Report_2026.ocrproj"));
    QCOMPARE(PDFAppOcrProjectPart::getProposedFileName(QStringLiteral("E:/work/a.ocrproj"), QStringLiteral("D:/Scans/b.pdf")), QStringLiteral("E:/work/a.ocrproj"));
    QCOMPARE(PDFAppOcrProjectPart::getProposedFileName(QStringLiteral("E:/work/old.pdf4qt-ocr"), QString()), QStringLiteral("E:/work/old.ocrproj"));
    QCOMPARE(PDFAppOcrProjectPart::getProposedFileName(QString(), QString()), QStringLiteral("document.ocrproj"));
}

// -------------------------------------------------------------------------
// The items of the menu point Project
// -------------------------------------------------------------------------

void AppToolOcrProjectTest::menuItems()
{
    // Frame 104: two items, the second line of the frame is the tooltip
    OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")));
    QVERIFY(fixture.setResult(0));
    QMenu menu;
    QCOMPARE(PDFAppOcrContributions::populate(&menu, PDFAppOcrMenuPoint::Project, fixture.workspace.get(), PDFAppOcrMenuTarget()), 2);
    QAction* open = menu.findChild<QAction*>(QStringLiteral("ocrProjectOpenAction"));
    QAction* save = menu.findChild<QAction*>(QStringLiteral("ocrProjectSaveAction"));
    QVERIFY(open && save);
    QCOMPARE(open->text(), QStringLiteral("Open project…"));
    QCOMPARE(open->toolTip(), QStringLiteral("Settings, results and corrections saved earlier"));
    QCOMPARE(save->text(), QStringLiteral("Save project…"));
    QCOMPARE(save->toolTip(), QStringLiteral("Keeps the settings, results and corrections"));
    QVERIFY(open->isEnabled());
    QVERIFY(save->isEnabled());
    QCOMPARE(menu.actions().indexOf(open), 0);
    QCOMPARE(menu.actions().indexOf(save), 1);

    // The item starts the flow from the event loop (Qt reads the menu after triggered)
    setSaveAnswers({ path(QStringLiteral("menu.ocrproj")) });
    save->trigger();
    QVERIFY(m_saveRequests.isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(path(QStringLiteral("menu.ocrproj"))), timeout());
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.part->isBusy(), timeout());
}

void AppToolOcrProjectTest::menuItemsRefused()
{
    // A disabled item has the reason as its tooltip and status tip: without CopyContent the save, while a
    // recognition runs both
    OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")));
    fixture.setFacts(false, false, path(QStringLiteral("doc.pdf")));
    {
        QMenu menu;
        PDFAppOcrContributions::populate(&menu, PDFAppOcrMenuPoint::Project, fixture.workspace.get(), PDFAppOcrMenuTarget());
        QAction* save = menu.findChild<QAction*>(QStringLiteral("ocrProjectSaveAction"));
        QAction* open = menu.findChild<QAction*>(QStringLiteral("ocrProjectOpenAction"));
        QVERIFY(!save->isEnabled());
        QCOMPARE(save->toolTip(), PDFOCRReviewEdits::getCopyNotPermittedText());
        QCOMPARE(save->statusTip(), PDFOCRReviewEdits::getCopyNotPermittedText());
        QVERIFY(open->isEnabled());
    }

    fixture.setFacts(true, false, path(QStringLiteral("doc.pdf")));
    QVERIFY(fixture.getState()->setActivity(PDFOCRActivity::Preparing));
    {
        QMenu menu;
        PDFAppOcrContributions::populate(&menu, PDFAppOcrMenuPoint::Project, fixture.workspace.get(), PDFAppOcrMenuTarget());
        for (const char* name : { "ocrProjectSaveAction", "ocrProjectOpenAction" })
        {
            QAction* action = menu.findChild<QAction*>(QLatin1String(name));
            QVERIFY(!action->isEnabled());
            QCOMPARE(action->toolTip(), PDFOCRProjectRules::getBusyText());
        }
    }
    QVERIFY(fixture.getState()->setActivity(PDFOCRActivity::None));
}

// -------------------------------------------------------------------------
// The save
// -------------------------------------------------------------------------

void AppToolOcrProjectTest::saveThroughTheMenu()
{
    // The proposed file is the document's name with ".ocrproj" in its folder, the filter of a save; the
    // end is the status text of frame 104 and saved work
    OCRProjectFixture fixture(path(QStringLiteral("Project_Report_2026.pdf")));
    QVERIFY(fixture.setResult(0));
    QVERIFY(fixture.setResult(1));
    QVERIFY(fixture.getState()->hasUnsavedWork());
    QSignalSpy statusSpy(fixture.part.data(), &PDFAppOcrProjectPart::statusTextChanged);

    setSaveAnswers({ path(QStringLiteral("Project_Report_2026.ocrproj")) });
    QVERIFY(fixture.part->askSave().isDone());
    QVERIFY(fixture.part->isBusy());
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.part->isBusy(), timeout());
    QCOMPARE(m_saveRequests, QStringList({ path(QStringLiteral("Project_Report_2026.ocrproj")) }));
    QVERIFY(m_saveFilters.front().contains(QStringLiteral("*.ocrproj")));
    QVERIFY(!m_saveFilters.front().contains(QStringLiteral("pdf4qt")));
    QVERIFY(QFile::exists(path(QStringLiteral("Project_Report_2026.ocrproj"))));
    QCOMPARE(fixture.part->getStatusText(), QStringLiteral("Project saved: Project_Report_2026.ocrproj · 2 pages, 0 with corrections"));
    QCOMPARE(statusSpy.count(), 2);     // R12b-15: "Saving the OCR project…" while the job writes, then frame 104
    QVERIFY(!fixture.getState()->hasUnsavedWork());
    QVERIFY(!fixture.part->getDialog());

    // The next save proposes the project of the session
    setSaveAnswers({ QString() });
    QVERIFY(fixture.part->askSave().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.part->isBusy(), timeout());
    QCOMPARE(m_saveRequests.size(), 2);
    QCOMPARE(m_saveRequests.at(1), path(QStringLiteral("Project_Report_2026.ocrproj")));
}

void AppToolOcrProjectTest::saveAddsTheExtension()
{
    // A name without the extension gets ".ocrproj"; when that file exists, only the file dialog may replace it:
    // the dialog is asked again with the extended name
    OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")));
    QVERIFY(fixture.setResult(0));

    setSaveAnswers({ path(QStringLiteral("plain")) });
    QVERIFY(fixture.part->askSave().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.part->isBusy(), timeout());
    QVERIFY(QFile::exists(path(QStringLiteral("plain.ocrproj"))));
    QCOMPARE(m_saveRequests.size(), 1);

    // other.ocrproj exists: the answer "other" asks again with "other.ocrproj", its second answer is canceled -
    // nothing is replaced (the first request proposes the project of the session)
    QFile file(path(QStringLiteral("other.ocrproj")));
    QVERIFY(file.open(QFile::WriteOnly | QFile::Truncate));
    file.write("old");
    file.close();
    QVERIFY(fixture.setResult(1));
    m_saveRequests.clear();
    setSaveAnswers({ path(QStringLiteral("other")), QString() });
    QVERIFY(fixture.part->askSave().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.part->isBusy(), timeout());
    QCOMPARE(m_saveRequests, QStringList({ path(QStringLiteral("plain.ocrproj")), path(QStringLiteral("other.ocrproj")) }));
    QVERIFY(file.open(QFile::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("old"));
    QVERIFY(fixture.getState()->hasUnsavedWork());
}

void AppToolOcrProjectTest::saveOfAnEncryptedDocument()
{
    // Frame 109 comes before the file dialog: Cancel saves nothing, "Save Project…" goes on
    OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")));
    fixture.setFacts(true, true, path(QStringLiteral("secret.pdf")));
    QVERIFY(fixture.setResult(0));

    setSaveAnswers({ path(QStringLiteral("secret.ocrproj")) });
    QVERIFY(fixture.part->askSave().isDone());
    QVERIFY(fixture.part->getDialog());
    QCOMPARE(fixture.part->getDialog()->objectName(), QStringLiteral("ocrProjectEncryptedQuestion"));
    AppDocumentFixture::settle();
    QVERIFY(m_saveRequests.isEmpty());
    QVERIFY(click(fixture.part.data(), "ocrProjectEncryptedCancel"));
    AppDocumentFixture::settle();
    QVERIFY(!fixture.part->isBusy());
    QVERIFY(m_saveRequests.isEmpty());
    QVERIFY(!QFile::exists(path(QStringLiteral("secret.ocrproj"))));

    QVERIFY(fixture.part->askSave().isDone());
    QVERIFY(click(fixture.part.data(), "ocrProjectEncryptedSave"));
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.part->isBusy(), timeout());
    QCOMPARE(m_saveRequests, QStringList({ path(QStringLiteral("secret.ocrproj")) }));
    QVERIFY(QFile::exists(path(QStringLiteral("secret.ocrproj"))));
}

void AppToolOcrProjectTest::saveRefusedWithoutThePermission()
{
    // Coordinator's decision 5: the refusal is returned (and shown), no question, no file dialog
    OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")));
    fixture.setFacts(false, true, path(QStringLiteral("doc.pdf")));
    QVERIFY(fixture.setResult(0));
    const PDFOCRPartOutcome outcome = fixture.part->askSave();
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, PDFOCRReviewEdits::getCopyNotPermittedText());
    QVERIFY(!fixture.part->getDialog());
    AppDocumentFixture::settle();
    QVERIFY(m_saveRequests.isEmpty());
    QVERIFY(!fixture.part->isBusy());
}

void AppToolOcrProjectTest::saveFailureIsShown()
{
    // A failed write: the dialog of the failure with the file and the reason, the status text, unsaved work
    OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")));
    QVERIFY(fixture.setResult(0));
    const QString target = path(QStringLiteral("missing/folder/a.ocrproj"));
    setSaveAnswers({ target });
    QVERIFY(fixture.part->askSave().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.part->isBusy(), timeout());
    QVERIFY(fixture.part->getDialog());
    QCOMPARE(fixture.part->getDialog()->objectName(), QStringLiteral("ocrProjectFailure"));
    QVERIFY(fixture.part->getDialog()->isVisible());
    QVERIFY(fixture.part->getStatusText().startsWith(PDFAppOcrProjectPart::getSaveFailedTitle()));
    QVERIFY(fixture.part->getStatusText().contains(target));
    QVERIFY(fixture.getState()->hasUnsavedWork());
    QVERIFY(click(fixture.part.data(), "ocrProjectFailureClose"));
    AppDocumentFixture::settle();
    QVERIFY(!fixture.part->getDialog());
}

// -------------------------------------------------------------------------
// The open
// -------------------------------------------------------------------------

void AppToolOcrProjectTest::openAndLoad()
{
    // A project of this document: no question, the folder of the document, both extensions; the status of 108
    OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")));
    const QString fileName = path(QStringLiteral("doc.pdf4qt-ocr"));
    QVERIFY(OCRProjectFixture::writeProject(fixture.document.data(), { 0, 2 }, fileName));

    setOpenAnswers({ fileName });
    QVERIFY(fixture.part->askOpen().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.part->isBusy(), timeout());
    QCOMPARE(m_openRequests, QStringList({ QFileInfo(path(QStringLiteral("doc.pdf"))).path() }));
    QVERIFY(m_openFilters.front().contains(QStringLiteral("*.ocrproj *.pdf4qt-ocr")));
    QCOMPARE(fixture.getState()->getResultPages(), std::set<PDFInteger>({ 0, 2 }));
    QCOMPARE(fixture.part->getStatusText(), QStringLiteral("Project loaded: 2 pages"));
    QVERIFY(!fixture.getState()->hasUnsavedWork());
    QVERIFY(!fixture.part->getDialog());
}

void AppToolOcrProjectTest::openAsksAboutUnsavedWork()
{
    // Frame 106 before the file dialog: Cancel keeps the work, "Discard and Open" opens
    OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")));
    const QString fileName = path(QStringLiteral("project.ocrproj"));
    QVERIFY(OCRProjectFixture::writeProject(fixture.document.data(), { 0 }, fileName));
    QVERIFY(fixture.setResult(1));
    QVERIFY(fixture.getState()->hasUnsavedWork());

    setOpenAnswers({ fileName });
    QVERIFY(fixture.part->askOpen().isDone());
    QVERIFY(fixture.part->getDialog());
    QCOMPARE(fixture.part->getDialog()->objectName(), QStringLiteral("ocrProjectUnsavedQuestion"));
    QVERIFY(click(fixture.part.data(), "ocrProjectUnsavedCancel"));
    AppDocumentFixture::settle();
    QVERIFY(m_openRequests.isEmpty());
    QVERIFY(!fixture.part->isBusy());
    QCOMPARE(fixture.getState()->getResultPages(), std::set<PDFInteger>({ 1 }));

    QVERIFY(fixture.part->askOpen().isDone());
    QVERIFY(click(fixture.part.data(), "ocrProjectUnsavedDiscard"));
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.part->isBusy(), timeout());
    QCOMPARE(m_openRequests.size(), 1);
    QCOMPARE(fixture.getState()->getResultPages(), std::set<PDFInteger>({ 0 }));
}

void AppToolOcrProjectTest::openSavesFirst()
{
    // "Save Project…" of frame 106: the open goes on after a written project, not after a canceled save; without
    // the permission the choice is disabled with its reason
    OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")));
    const QString fileName = path(QStringLiteral("project.ocrproj"));
    QVERIFY(OCRProjectFixture::writeProject(fixture.document.data(), { 0 }, fileName));
    QVERIFY(fixture.setResult(1));

    setSaveAnswers({ QString() });
    setOpenAnswers({ fileName });
    QVERIFY(fixture.part->askOpen().isDone());
    QVERIFY(click(fixture.part.data(), "ocrProjectUnsavedSave"));
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.part->isBusy(), timeout());
    QCOMPARE(m_saveRequests.size(), 1);
    QVERIFY(m_openRequests.isEmpty());
    QCOMPARE(fixture.getState()->getResultPages(), std::set<PDFInteger>({ 1 }));

    setSaveAnswers({ path(QStringLiteral("work.ocrproj")) });
    QVERIFY(fixture.part->askOpen().isDone());
    QVERIFY(click(fixture.part.data(), "ocrProjectUnsavedSave"));
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.part->isBusy(), timeout());
    QVERIFY(QFile::exists(path(QStringLiteral("work.ocrproj"))));
    QCOMPARE(m_openRequests.size(), 1);
    QCOMPARE(fixture.getState()->getResultPages(), std::set<PDFInteger>({ 0 }));

    // Without CopyContent "Save Project…" is disabled with the reason
    fixture.setFacts(false, false, path(QStringLiteral("doc.pdf")));
    QVERIFY(fixture.setResult(2));
    QVERIFY(fixture.part->askOpen().isDone());
    QDialog* question = fixture.part->getDialog();
    QVERIFY(question);
    QPushButton* save = question->findChild<QPushButton*>(QStringLiteral("ocrProjectUnsavedSave"));
    QVERIFY(!save->isEnabled());
    QCOMPARE(save->toolTip(), PDFOCRReviewEdits::getCopyNotPermittedText());
    QVERIFY(click(fixture.part.data(), "ocrProjectUnsavedCancel"));
    AppDocumentFixture::settle();
}

void AppToolOcrProjectTest::openOfAMismatch()
{
    // Frame 107 for a project of another content: Cancel loads nothing, "Load All for Review/Export" loads the
    // changed page for review only (status 108), "Load Matching Pages Only" the matching ones
    OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")), { 1, 9, 3 });
    const PDFDocumentPointer source = OCRProjectFixture::createDocument({ 1, 2, 3, 4, 5 });
    const QString fileName = path(QStringLiteral("other.ocrproj"));
    PDFOCRRegion outside;
    outside.id = 50;
    outside.rect = QRectF(900, 900, 10, 10);
    PDFOCRRegion outside2 = outside;
    outside2.id = 51;
    QVERIFY(OCRProjectFixture::writeProject(source.data(), { 0, 1, 2, 4 }, fileName, { outside, outside2 }));

    setOpenAnswers({ fileName, fileName, fileName });
    QVERIFY(fixture.part->askOpen().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(fixture.part->getDialog() && fixture.part->getDialog()->isVisible(), timeout());
    PDFAppOcrProjectMismatchDialog* dialog = qobject_cast<PDFAppOcrProjectMismatchDialog*>(fixture.part->getDialog());
    QVERIFY(dialog);
    QCOMPARE(dialog->getFacts()->getValue(0), QStringLiteral("2"));
    QCOMPARE(dialog->getFacts()->getValue(1), QStringLiteral("2"));
    QCOMPARE(dialog->getFacts()->getValue(2), QStringLiteral("5"));
    dialog->getCancelButton()->click();
    AppDocumentFixture::settle();
    QVERIFY(!fixture.part->isBusy());
    QVERIFY(fixture.getSession()->getPages().empty());
    QVERIFY(!fixture.part->getJob()->hasMatch());

    QVERIFY(fixture.part->askOpen().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(fixture.part->getDialog() && fixture.part->getDialog()->isVisible(), timeout());
    qobject_cast<PDFAppOcrProjectMismatchDialog*>(fixture.part->getDialog())->getLoadAllButton()->click();
    AppDocumentFixture::settle();
    QCOMPARE(fixture.getState()->getResultPages(), std::set<PDFInteger>({ 0, 1, 2 }));
    QCOMPARE(fixture.getState()->getResultMatch(1), PDFOCRDocumentState::ResultMatch::Changed);
    QVERIFY(fixture.getSession()->getPage(1)->reviewOnly);
    QCOMPARE(fixture.part->getStatusText(), QStringLiteral("Project loaded: 3 pages · page 2 has different content and is for review and export only · Left out as they do not fit this document: 2 regions"));

    QVERIFY(fixture.part->askOpen().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(fixture.part->getDialog() && fixture.part->getDialog()->isVisible(), timeout());
    qobject_cast<PDFAppOcrProjectMismatchDialog*>(fixture.part->getDialog())->getLoadMatchingButton()->click();
    AppDocumentFixture::settle();
    QCOMPARE(fixture.getState()->getResultPages(), std::set<PDFInteger>({ 0, 2 }));
    QCOMPARE(fixture.getState()->getParkedResultCount(), 0);
}

void AppToolOcrProjectTest::openRefusedFileIsShown()
{
    // A refused file: the failure with its reason (the dialog and the status), nothing loaded
    OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")));
    const QString fileName = path(QStringLiteral("bad.ocrproj"));
    QFile file(fileName);
    QVERIFY(file.open(QFile::WriteOnly));
    file.write("{\"format\":\"something else\"}");
    file.close();

    setOpenAnswers({ fileName });
    QVERIFY(fixture.part->askOpen().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.part->isBusy(), timeout());
    QVERIFY(fixture.part->getDialog());
    QCOMPARE(fixture.part->getDialog()->objectName(), QStringLiteral("ocrProjectFailure"));
    QCOMPARE(fixture.part->getStatusText(), PDFAppOcrProjectPart::getOpenFailedTitle() + QStringLiteral(": The file is not an OCR project."));
    QVERIFY(fixture.getSession()->getPages().empty());
}

void AppToolOcrProjectTest::openWithoutAnEngineAndWhileBusy()
{
    // Frame 116: no engine is registered in this test - the open and the load need none. While something runs
    // the open is refused with the reason.
    OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")));
    QVERIFY(!fixture.workspace->isEngineAvailable());
    const QString fileName = path(QStringLiteral("doc.ocrproj"));
    QVERIFY(OCRProjectFixture::writeProject(fixture.document.data(), { 1 }, fileName));
    setOpenAnswers({ fileName });
    QVERIFY(fixture.part->askOpen().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.part->isBusy(), timeout());
    QCOMPARE(fixture.getState()->getResultPages(), std::set<PDFInteger>({ 1 }));

    QVERIFY(fixture.getState()->setActivity(PDFOCRActivity::Preparing));
    QCOMPARE(fixture.part->askOpen().reason, PDFOCRProjectRules::getBusyText());
    QCOMPARE(fixture.part->askSave().reason, PDFOCRProjectRules::getBusyText());
    QVERIFY(!fixture.part->isBusy());
    QVERIFY(fixture.getState()->setActivity(PDFOCRActivity::None));

    // A flow of the part refuses a second one
    QVERIFY(fixture.setResult(2));
    QVERIFY(fixture.part->askOpen().isDone());
    QCOMPARE(fixture.part->askSave().reason, PDFOCRProjectRules::getBusyText());
    QVERIFY(click(fixture.part.data(), "ocrProjectUnsavedCancel"));
    AppDocumentFixture::settle();
}

void AppToolOcrProjectTest::newRevisionClosesTheQuestions()
{
    // A new revision while a question is open closes it unanswered: nothing is loaded or saved
    OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")), { 1, 9, 3 });
    const PDFDocumentPointer source = OCRProjectFixture::createDocument({ 1, 2, 3 });
    const QString fileName = path(QStringLiteral("other.ocrproj"));
    QVERIFY(OCRProjectFixture::writeProject(source.data(), { 0, 1 }, fileName));

    // 107
    setOpenAnswers({ fileName });
    QVERIFY(fixture.part->askOpen().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(fixture.part->getDialog() && fixture.part->getDialog()->isVisible(), timeout());
    QPointer<QDialog> mismatch(fixture.part->getDialog());
    fixture.setFacts(true, true, path(QStringLiteral("doc.pdf")));
    AppDocumentFixture::settle();
    QVERIFY(!mismatch);
    QVERIFY(!fixture.part->isBusy());
    QVERIFY(fixture.getSession()->getPages().empty());

    // 106
    QVERIFY(fixture.setResult(2));
    QVERIFY(fixture.part->askOpen().isDone());
    QPointer<QDialog> unsaved(fixture.part->getDialog());
    QVERIFY(unsaved);
    fixture.setFacts(true, true, path(QStringLiteral("doc.pdf")));
    AppDocumentFixture::settle();
    QVERIFY(!unsaved);
    QVERIFY(!fixture.part->isBusy());
    QVERIFY(m_openRequests.size() == 1);

    // 109
    QVERIFY(fixture.part->askSave().isDone());
    QPointer<QDialog> encrypted(fixture.part->getDialog());
    QVERIFY(encrypted);
    fixture.setFacts(true, true, path(QStringLiteral("doc.pdf")));
    AppDocumentFixture::settle();
    QVERIFY(!encrypted);
    QVERIFY(!fixture.part->isBusy());
    QVERIFY(m_saveRequests.isEmpty());
}

// -------------------------------------------------------------------------
// The save of the leave
// -------------------------------------------------------------------------

void AppToolOcrProjectTest::leaveSaveWritten()
{
    // Frame 111: the "saving" dialog is shown at once (the shell waits for it), the file dialog on top of it; a
    // written project accepts the dialog and reports Saved once
    OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")));
    QVERIFY(fixture.setResult(0));
    QVERIFY(PDFAppOcrProjectPart::getLeaveSaveGuard(fixture.workspace.get()).isDone());
    QSignalSpy spy(fixture.part.data(), &PDFAppOcrProjectPart::leaveSaveFinished);

    setSaveAnswers({ path(QStringLiteral("leave.ocrproj")) });
    QVERIFY(fixture.part->startLeaveSave(fixture.host.get()).isDone());
    QPointer<QDialog> dialog(fixture.part->getLeaveSaveDialog());
    QVERIFY(dialog);
    QVERIFY(dialog->isVisible());
    QCOMPARE(dialog->objectName(), QStringLiteral("ocrProjectSavingDialog"));
    QSignalSpy finished(dialog.data(), &QDialog::finished);
    QVERIFY(m_saveRequests.isEmpty());

    QTRY_VERIFY_WITH_TIMEOUT(!spy.isEmpty(), timeout());
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).value<PDFAppOcrProjectPart::LeaveSaveResult>(), PDFAppOcrProjectPart::LeaveSaveResult::Saved);
    QCOMPARE(finished.count(), 1);
    QCOMPARE(finished.at(0).at(0).toInt(), int(QDialog::Accepted));
    QVERIFY(QFile::exists(path(QStringLiteral("leave.ocrproj"))));
    QVERIFY(!fixture.getState()->hasUnsavedWork());
    QVERIFY(!fixture.part->getLeaveSaveDialog());
    QVERIFY(!fixture.part->isBusy());
}

void AppToolOcrProjectTest::leaveSaveCanceledAndFailed()
{
    OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")));
    QVERIFY(fixture.setResult(0));
    QSignalSpy spy(fixture.part.data(), &PDFAppOcrProjectPart::leaveSaveFinished);

    // The file dialog canceled: the dialog is rejected, Canceled
    setSaveAnswers({ QString() });
    QVERIFY(fixture.part->startLeaveSave(nullptr).isDone());
    QPointer<QDialog> dialog(fixture.part->getLeaveSaveDialog());
    QSignalSpy finished(dialog.data(), &QDialog::finished);
    QTRY_VERIFY_WITH_TIMEOUT(!spy.isEmpty(), timeout());
    QCOMPARE(spy.takeFirst().at(0).value<PDFAppOcrProjectPart::LeaveSaveResult>(), PDFAppOcrProjectPart::LeaveSaveResult::Canceled);
    QCOMPARE(finished.count(), 1);
    QCOMPARE(finished.at(0).at(0).toInt(), int(QDialog::Rejected));
    QVERIFY(fixture.getState()->hasUnsavedWork());

    // Cancel of the "saving" dialog while the file dialog waits (R12b-7: the user cancels, then the file dialog
    // answers late with a file): Canceled once, the late answer writes nothing
    bool isAnswered = false;
    PDFAppPanelFileDialogs::setSaveHandler([&fixture, &isAnswered, this](QWidget*, const QString&, const QString& proposed, const QString&)
    {
        m_saveRequests << proposed;
        if (QDialog* saving = fixture.part ? fixture.part->getLeaveSaveDialog() : nullptr)
        {
            if (QPushButton* cancel = saving->findChild<QPushButton*>(QStringLiteral("ocrProjectSavingCancel")))
            {
                cancel->click();
            }
        }
        isAnswered = true;
        return path(QStringLiteral("late.ocrproj"));
    });
    m_saveRequests.clear();
    QVERIFY(fixture.part->startLeaveSave(nullptr).isDone());
    QTRY_VERIFY_WITH_TIMEOUT(isAnswered, timeout());
    AppDocumentFixture::settle();
    QCOMPARE(m_saveRequests.size(), 1);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.takeFirst().at(0).value<PDFAppOcrProjectPart::LeaveSaveResult>(), PDFAppOcrProjectPart::LeaveSaveResult::Canceled);
    QVERIFY(QThreadPool::globalInstance()->waitForDone(timeout()));
    AppDocumentFixture::settle();
    QVERIFY(!QFile::exists(path(QStringLiteral("late.ocrproj"))));
    QVERIFY(spy.isEmpty());
    QVERIFY(!fixture.part->isBusy());
    QVERIFY(fixture.getState()->hasUnsavedWork());
    setSaveAnswers({ });

    // A failed write: rejected, Failed, the failure is shown
    setSaveAnswers({ path(QStringLiteral("missing/a.ocrproj")) });
    QVERIFY(fixture.part->startLeaveSave(nullptr).isDone());
    QTRY_VERIFY_WITH_TIMEOUT(!spy.isEmpty(), timeout());
    QCOMPARE(spy.takeFirst().at(0).value<PDFAppOcrProjectPart::LeaveSaveResult>(), PDFAppOcrProjectPart::LeaveSaveResult::Failed);
    QVERIFY(fixture.part->getDialog());
    QCOMPARE(fixture.part->getDialog()->objectName(), QStringLiteral("ocrProjectFailure"));
    QVERIFY(!fixture.part->getLeaveSaveDialog());
    QVERIFY(fixture.getState()->hasUnsavedWork());
}

void AppToolOcrProjectTest::leaveSaveOfAnEncryptedDocument()
{
    // Frame 109 on top of the "saving" dialog; its Cancel cancels the save of the leave
    OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")));
    fixture.setFacts(true, true, path(QStringLiteral("doc.pdf")));
    QVERIFY(fixture.setResult(0));
    QSignalSpy spy(fixture.part.data(), &PDFAppOcrProjectPart::leaveSaveFinished);

    QVERIFY(fixture.part->startLeaveSave(nullptr).isDone());
    QPointer<QDialog> saving(fixture.part->getLeaveSaveDialog());
    QTRY_VERIFY_WITH_TIMEOUT(fixture.part->getDialog() && fixture.part->getDialog()->objectName() == QStringLiteral("ocrProjectEncryptedQuestion"), timeout());
    QVERIFY(saving && saving->isVisible());
    QVERIFY(click(fixture.part.data(), "ocrProjectEncryptedCancel"));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).value<PDFAppOcrProjectPart::LeaveSaveResult>(), PDFAppOcrProjectPart::LeaveSaveResult::Canceled);
    AppDocumentFixture::settle();
    QVERIFY(!saving || !saving->isVisible());
    QVERIFY(m_saveRequests.isEmpty());
}

void AppToolOcrProjectTest::leaveSaveRefused()
{
    // Without CopyContent the leave question has no "Save Project…" (the gate says why); the entry refuses
    OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")));
    fixture.setFacts(false, false, path(QStringLiteral("doc.pdf")));
    QVERIFY(fixture.setResult(0));
    QCOMPARE(PDFAppOcrProjectPart::getLeaveSaveGuard(fixture.workspace.get()).reason, PDFOCRReviewEdits::getCopyNotPermittedText());
    QCOMPARE(fixture.part->startLeaveSave(nullptr).reason, PDFOCRReviewEdits::getCopyNotPermittedText());
    QVERIFY(!fixture.part->getLeaveSaveDialog());
    QVERIFY(!fixture.part->isBusy());
    QCOMPARE(PDFAppOcrProjectPart::getLeaveSaveGuard(nullptr).status, PDFOCRPartStatus::Refused);
}

// -------------------------------------------------------------------------
// Lifetime
// -------------------------------------------------------------------------

void AppToolOcrProjectTest::deletionOrder_data()
{
    QTest::addColumn<int>("moment");
    QTest::addColumn<int>("order");

    const char* moments[] = { "saving", "opening", "question 106", "question 107", "question 109", "leave dialog" };
    const char* orders[] = { "part retired", "workspace deleted", "workspace shut down" };
    for (int moment = 0; moment < 6; ++moment)
    {
        for (int order = 0; order < 3; ++order)
        {
            QTest::newRow(qPrintable(QStringLiteral("%1, %2").arg(QLatin1String(moments[moment]), QLatin1String(orders[order])))) << moment << order;
        }
    }
}

void AppToolOcrProjectTest::deletionOrder()
{
    // Each moment of a flow and each end of the tool: nothing of the flow reaches the state afterwards, the
    // dialogs of the part go with it
    QFETCH(int, moment);
    QFETCH(int, order);

    std::unique_ptr<OCRProjectFixture> fixture = std::make_unique<OCRProjectFixture>(path(QStringLiteral("doc.pdf")), std::vector<int>({ 1, 9, 3 }));
    const PDFDocumentPointer source = OCRProjectFixture::createDocument({ 1, 2, 3 });
    const QString fileName = path(QStringLiteral("project.ocrproj"));
    QVERIFY(OCRProjectFixture::writeProject(source.data(), { 0, 1 }, fileName));
    QVERIFY(fixture->setResult(2));
    if (moment == 4)
    {
        fixture->setFacts(true, true, path(QStringLiteral("doc.pdf")));
        QVERIFY(fixture->setResult(2));
    }

    QPointer<PDFAppOcrProjectPart> part(fixture->part);
    QPointer<QDialog> dialog;

    // R12b-7: "saving" and "opening" are reached by the flow of the part (askSave / askOpen and the answer of the
    // file dialog); the threads of the pool are held, so the work of the job waits while the order is applied
    std::atomic<bool> release = false;
    std::atomic<int> blocked = 0;
    const auto releasePool = qScopeGuard([&release]() { release = true; QThreadPool::globalInstance()->waitForDone(); });
    switch (moment)
    {
        case 0:
            QVERIFY(blockPool(&release, &blocked));
            setSaveAnswers({ path(QStringLiteral("saving.ocrproj")) });
            QVERIFY(part->askSave().isDone());
            QTRY_VERIFY_WITH_TIMEOUT(part->getJob()->isRunning(), timeout());
            QVERIFY(part->isBusy());
            break;
        case 1:
        {
            QPointer<PDFOCRDocumentState> state(fixture->getState());
            QVERIFY(state->endWorkSave(state->beginWorkSave(), true));
            QVERIFY(blockPool(&release, &blocked));
            setOpenAnswers({ fileName });
            QVERIFY(part->askOpen().isDone());
            QTRY_VERIFY_WITH_TIMEOUT(part->getJob()->isRunning(), timeout());
            QVERIFY(part->isBusy());
            break;
        }
        case 2:
            QVERIFY(part->askOpen().isDone());
            dialog = part->getDialog();
            break;
        case 3:
        {
            QPointer<PDFOCRDocumentState> state(fixture->getState());
            QVERIFY(state->endWorkSave(state->beginWorkSave(), true));
            setOpenAnswers({ fileName });
            QVERIFY(part->askOpen().isDone());
            QTRY_VERIFY_WITH_TIMEOUT(part->getDialog() && part->getDialog()->isVisible(), timeout());
            dialog = part->getDialog();
            break;
        }
        case 4:
            QVERIFY(part->askSave().isDone());
            dialog = part->getDialog();
            break;
        case 5:
            QVERIFY(part->startLeaveSave(fixture->host.get()).isDone());
            dialog = part->getLeaveSaveDialog();
            break;
        default:
            break;
    }
    if (moment >= 2)
    {
        QVERIFY(dialog && dialog->isVisible());
    }

    const std::vector<PDFInteger> pagesBefore = fixture->getSession()->getPages();
    switch (order)
    {
        case 0:
            PDFDeferredDeletion::retire(part.data());
            break;
        case 1:
            AppDocumentFixture::deleteNow(fixture->workspace.release());
            break;
        case 2:
            fixture->workspace->shutDown();
            break;
        default:
            break;
    }
    AppDocumentFixture::settle();
    release = true;
    QVERIFY(QThreadPool::globalInstance()->waitForDone(timeout()));
    AppDocumentFixture::settle();

    if (order != 2)
    {
        // The dialogs belong to the part: they go with it, unanswered
        QVERIFY(!part);
        QVERIFY(!dialog || !dialog->isVisible());
    }
    else
    {
        // After the end of the workspace an answer that would go on changes nothing
        const char* goOn[] = { nullptr, nullptr, "ocrProjectUnsavedDiscard", "ocrProjectMismatchLoadAll", "ocrProjectEncryptedSave", "ocrProjectSavingCancel" };
        QPushButton* button = dialog && goOn[moment] ? dialog->findChild<QPushButton*>(QLatin1String(goOn[moment])) : nullptr;
        if (button && dialog->isVisible())
        {
            button->click();
            AppDocumentFixture::settle();
            QVERIFY(QThreadPool::globalInstance()->waitForDone(timeout()));
            AppDocumentFixture::settle();
        }
        QCOMPARE(fixture->getSession()->getPages(), pagesBefore);
        QVERIFY(!part->isBusy());
        QVERIFY(m_openRequests.size() <= ((moment == 1 || moment == 3) ? 1 : 0));
        QVERIFY(m_saveRequests.size() <= (moment == 0 ? 1 : 0));
    }
    fixture.reset();
    AppDocumentFixture::settle();
    QVERIFY(!part);
    QVERIFY(!dialog);
}

// -------------------------------------------------------------------------
// Stage O4, the fix wave
// -------------------------------------------------------------------------

void AppToolOcrProjectTest::openAsksAgainWhenTheWorkChanged()
{
    // R12a-2: the open was asked about when the work was saved (no question); while the file is read (the threads of
    // the pool held: the tool stays usable) the user corrects a word - right before the load frame 106 is asked
    // AGAIN: Cancel ends the open and keeps the correction, "Discard and Open" loads, "Save Project…" saves and loads
    for (const char* answer : { "ocrProjectUnsavedCancel", "ocrProjectUnsavedDiscard", "ocrProjectUnsavedSave" })
    {
        OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")));
        const QString fileName = path(QStringLiteral("project.ocrproj"));
        QVERIFY(OCRProjectFixture::writeProject(fixture.document.data(), { 0 }, fileName));
        QVERIFY(fixture.setResult(1));
        QVERIFY(fixture.getState()->endWorkSave(fixture.getState()->beginWorkSave(), true));
        QVERIFY(!fixture.getState()->hasUnsavedWork());

        std::atomic<bool> release = false;
        std::atomic<int> blocked = 0;
        const auto releasePool = qScopeGuard([&release]() { release = true; QThreadPool::globalInstance()->waitForDone(); });
        QVERIFY(blockPool(&release, &blocked));
        setOpenAnswers({ fileName });
        setSaveAnswers({ path(QStringLiteral("work.ocrproj")) });
        QVERIFY(fixture.part->askOpen().isDone());
        QTRY_VERIFY_WITH_TIMEOUT(fixture.part->getJob()->isRunning(), timeout());
        QVERIFY(!fixture.part->getDialog());

        const int wordId = fixture.getSession()->getPage(1)->blocks.front().lines.front().words.front().id;
        QVERIFY(fixture.getSession()->setWordText(1, wordId, QStringLiteral("corrected")));
        QVERIFY(fixture.getState()->hasUnsavedWork());

        release = true;
        QTRY_VERIFY_WITH_TIMEOUT(fixture.part->getDialog() && fixture.part->getDialog()->isVisible(), timeout());
        QCOMPARE(fixture.part->getDialog()->objectName(), QStringLiteral("ocrProjectUnsavedQuestion"));
        QVERIFY(click(fixture.part.data(), answer));
        QTRY_VERIFY_WITH_TIMEOUT(!fixture.part->isBusy(), timeout());
        AppDocumentFixture::settle();

        if (QByteArray(answer) == "ocrProjectUnsavedCancel")
        {
            QCOMPARE(fixture.getState()->getResultPages(), std::set<PDFInteger>({ 1 }));
            QCOMPARE(fixture.getSession()->getPage(1)->getWords().front()->text, QStringLiteral("corrected"));
            QVERIFY(!fixture.part->getJob()->hasMatch());
        }
        else
        {
            QCOMPARE(fixture.getState()->getResultPages(), std::set<PDFInteger>({ 0 }));
        }
        QCOMPARE(QFile::exists(path(QStringLiteral("work.ocrproj"))), QByteArray(answer) == "ocrProjectUnsavedSave");
        QFile::remove(path(QStringLiteral("work.ocrproj")));
    }

    // R12c-6: "Save Project…" of the second question saved INTO the file being opened - the file holds the work with
    // the correction W now, so the earlier parse of it is not loaded over the work: W stays in the state and is in the
    // file, the work is saved, one sentence tells it
    {
        OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")));
        const QString fileName = path(QStringLiteral("opened.ocrproj"));
        QVERIFY(OCRProjectFixture::writeProject(fixture.document.data(), { 0 }, fileName));
        QVERIFY(fixture.setResult(1));
        QVERIFY(fixture.getState()->endWorkSave(fixture.getState()->beginWorkSave(), true));

        std::atomic<bool> release = false;
        std::atomic<int> blocked = 0;
        const auto releasePool = qScopeGuard([&release]() { release = true; QThreadPool::globalInstance()->waitForDone(); });
        QVERIFY(blockPool(&release, &blocked));
        setOpenAnswers({ fileName });
        setSaveAnswers({ fileName });
        QVERIFY(fixture.part->askOpen().isDone());
        QTRY_VERIFY_WITH_TIMEOUT(fixture.part->getJob()->isRunning(), timeout());
        const int wordId = fixture.getSession()->getPage(1)->blocks.front().lines.front().words.front().id;
        QVERIFY(fixture.getSession()->setWordText(1, wordId, QStringLiteral("corrected")));

        release = true;
        QTRY_VERIFY_WITH_TIMEOUT(fixture.part->getDialog() && fixture.part->getDialog()->isVisible(), timeout());
        QVERIFY(click(fixture.part.data(), "ocrProjectUnsavedSave"));
        QTRY_VERIFY_WITH_TIMEOUT(!fixture.part->isBusy(), timeout());
        AppDocumentFixture::settle();

        QCOMPARE(fixture.getState()->getResultPages(), std::set<PDFInteger>({ 1 }));
        QCOMPARE(fixture.getSession()->getPage(1)->getWords().front()->text, QStringLiteral("corrected"));
        QVERIFY(!fixture.getState()->hasUnsavedWork());
        QVERIFY(!fixture.part->getJob()->hasMatch());
        QVERIFY(fixture.part->getStatusText().endsWith(PDFAppOcrProjectPart::getSavedIntoOpenedFileText()));
        PDFOCRProject saved;
        QString error;
        QVERIFY2(PDFOCRProjectSerializer::load(fileName, saved, &error), qPrintable(error));
        QCOMPARE(saved.pages.size(), size_t(1));
        QCOMPARE(saved.pages.at(1).getWords().front()->text, QStringLiteral("corrected"));
    }

    // Without a change while the file is read: no second question
    OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")));
    const QString fileName = path(QStringLiteral("project.ocrproj"));
    QVERIFY(fixture.setResult(1));
    QVERIFY(fixture.part->askOpen().isDone());
    QVERIFY(click(fixture.part.data(), "ocrProjectUnsavedDiscard"));
    setOpenAnswers({ fileName });
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.part->isBusy(), timeout());
    QCOMPARE(fixture.getState()->getResultPages(), std::set<PDFInteger>({ 0 }));
}

void AppToolOcrProjectTest::failureAnswerOfAnOldDialog()
{
    // R12b-8: a second failure over an open one retires the first; its late answer (from the event loop) does not
    // clear the tracking of the second one
    OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")));
    const QString fileName = path(QStringLiteral("bad.ocrproj"));
    QFile file(fileName);
    QVERIFY(file.open(QFile::WriteOnly));
    file.write("{\"format\":\"something else\"}");
    file.close();

    setOpenAnswers({ fileName, fileName });
    QVERIFY(fixture.part->askOpen().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.part->isBusy() && fixture.part->getDialog(), timeout());
    QPointer<QDialog> first(fixture.part->getDialog());
    QVERIFY(fixture.part->askOpen().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.part->isBusy() && fixture.part->getDialog() != first.data(), timeout());
    QPointer<QDialog> second(fixture.part->getDialog());
    QVERIFY(second);

    // The retired first one is deleted and answers from the event loop (plain events: QTRY_* would hide the order)
    for (int i = 0; i < 5; ++i)
    {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::processEvents();
    }
    QVERIFY(!first || !first->isVisible());
    QCOMPARE(fixture.part->getDialog(), second.data());
    QVERIFY(second->isVisible());
    QVERIFY(click(fixture.part.data(), "ocrProjectFailureClose"));
    AppDocumentFixture::settle();
    QVERIFY(!fixture.part->getDialog());
}

void AppToolOcrProjectTest::fileChosenAfterANewRevision()
{
    // R12b-9: a new revision while the file dialog of the open waits ends the flow; the file chosen afterwards is not
    // used (nothing is read or loaded; the reason goes to the transient message of the host)
    OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")));
    const QString fileName = path(QStringLiteral("project.ocrproj"));
    QVERIFY(OCRProjectFixture::writeProject(fixture.document.data(), { 0 }, fileName));
    PDFAppPanelFileDialogs::setOpenHandler([&fixture, &fileName, this](QWidget*, const QString&, const QString& folder, const QString&)
    {
        m_openRequests << folder;
        fixture.setFacts(true, false, path(QStringLiteral("doc.pdf")));
        return fileName;
    });
    QVERIFY(fixture.part->askOpen().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(m_openRequests.size() == 1, timeout());
    AppDocumentFixture::settle();
    QVERIFY(!fixture.part->isBusy());
    QVERIFY(!fixture.part->getJob()->isRunning());
    QVERIFY(!fixture.part->getJob()->hasMatch());
    QVERIFY(fixture.getSession()->getPages().empty());
    QVERIFY(!PDFAppOcrProjectPart::getFileNotUsedText().isEmpty());
}

void AppToolOcrProjectTest::statusWhileReadingAndWriting()
{
    // R12b-15: while the job writes the status says "Saving the OCR project…", while it reads "Opening the OCR
    // project…" (no percentage); the end replaces it
    OCRProjectFixture fixture(path(QStringLiteral("doc.pdf")));
    QVERIFY(fixture.setResult(0));
    {
        std::atomic<bool> release = false;
        std::atomic<int> blocked = 0;
        const auto releasePool = qScopeGuard([&release]() { release = true; QThreadPool::globalInstance()->waitForDone(); });
        QVERIFY(blockPool(&release, &blocked));
        setSaveAnswers({ path(QStringLiteral("status.ocrproj")) });
        QVERIFY(fixture.part->askSave().isDone());
        QTRY_VERIFY_WITH_TIMEOUT(fixture.part->getJob()->isRunning(), timeout());
        QCOMPARE(fixture.part->getStatusText(), QStringLiteral("Saving the OCR project…"));

        // J-2: the reason a second save or leave gets now names the save that writes
        QCOMPARE(fixture.part->getSaveGuard().reason, QStringLiteral("Not available while the OCR project is being saved"));
        QCOMPARE(PDFAppOcrProjectPart::getLeaveSaveGuard(fixture.workspace.get()).reason, PDFAppOcrProjectPart::getSavingBusyText());
        release = true;
        QTRY_VERIFY_WITH_TIMEOUT(!fixture.part->isBusy(), timeout());
        QVERIFY(fixture.part->getStatusText().startsWith(QStringLiteral("Project saved: status.ocrproj")));
    }
    {
        std::atomic<bool> release = false;
        std::atomic<int> blocked = 0;
        const auto releasePool = qScopeGuard([&release]() { release = true; QThreadPool::globalInstance()->waitForDone(); });
        QVERIFY(blockPool(&release, &blocked));
        setOpenAnswers({ path(QStringLiteral("status.ocrproj")) });
        QVERIFY(fixture.part->askOpen().isDone());
        QTRY_VERIFY_WITH_TIMEOUT(fixture.part->getJob()->isRunning(), timeout());
        QCOMPARE(fixture.part->getStatusText(), QStringLiteral("Opening the OCR project…"));
        release = true;
        QTRY_VERIFY_WITH_TIMEOUT(!fixture.part->isBusy(), timeout());
        QCOMPARE(fixture.part->getStatusText(), PDFAppOcrProjectPart::getLoadedStatus(1, std::vector<PDFInteger>()));
    }

    // A canceled save clears its status
    {
        std::atomic<bool> release = false;
        std::atomic<int> blocked = 0;
        const auto releasePool = qScopeGuard([&release]() { release = true; QThreadPool::globalInstance()->waitForDone(); });
        QVERIFY(blockPool(&release, &blocked));
        QVERIFY(fixture.getSession()->setWordText(0, fixture.getSession()->getPage(0)->getWords().front()->id, QStringLiteral("changed")));
        setSaveAnswers({ path(QStringLiteral("canceled.ocrproj")) });
        QVERIFY(fixture.part->askSave().isDone());
        QTRY_VERIFY_WITH_TIMEOUT(fixture.part->getJob()->isRunning(), timeout());
        fixture.part->getJob()->cancel();
        QVERIFY(fixture.part->getStatusText().isEmpty());
        QVERIFY(!fixture.part->isBusy());
    }
}

QTEST_MAIN(AppToolOcrProjectTest)

#include "tst_apptoolocrprojecttest.moc"
