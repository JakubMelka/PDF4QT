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

// A RUN HIDES NO WORK (the contract of PDFDocumentToolGUI::hasUnsavedWork): Edit Content with changes, which are not
// applied, and Recognize Text with results, which are in no project and in no document. Every way of leaving x a run of the
// shell, which stands at a gate of the test, its result dialog, the own run of the recognition: the run is stopped and the
// usual question of the tool comes, never a second one; Keep means all of the work and a run, which can start again. The
// numbers of objects and the texts come from documents made here and from the frames edit-content-v2-discard and
// convert-ocr-close-unsaved.

#include "appasyncdialogs.h"
#include "apptoolshellfixture.h"
#include "contenttestdocuments.h"
#include "testocrengine.h"
#include "testunsavedwork.h"

#include "pdfappcommand.h"
#include "pdfappdocument.h"
#include "pdfappdocumentdialogs.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfappdocumenttab.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappleaveflow.h"
#include "pdfappmainwindow.h"
#include "pdfappnavigator.h"
#include "pdfappocrworkspace.h"
#include "pdfapproute.h"
#include "pdfappsessionend.h"
#include "pdfapptoolgui_content.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfapptoolgui_pages.h"
#include "pdfapptoolresultdialog.h"
#include "pdfcomponentpanels.h"
#include "pdfcontentundostack.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool_ocr.h"
#include "pdfdocumenttoolshell.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrengine.h"
#include "pdfocrreviewcursor.h"
#include "pdfocrrun.h"
#include "pdfocrsession.h"
#include "pdfwidgetstyle.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QPainter>
#include <QPushButton>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QThread>
#include <QtTest>

#include <atomic>
#include <memory>

using Dialogs = pdftest::AppAsyncDialogs;
using Fixture = pdftest::AppToolShellFixture;
using H = pdftest::UnsavedWorkTestHelper;
using Outcome = pdf::PDFAppSessionEnd::Outcome;
using State = pdf::PDFDocumentToolShell::State;

/// The two tools of the program
enum class WorkTool
{
    Content,
    Ocr
};
Q_DECLARE_METATYPE(WorkTool)

/// The ways of leaving, which ask the question of the tool
enum class Way
{
    CloseTab,
    Quit,
    OtherTool,
    Lock
};
Q_DECLARE_METATYPE(Way)

/// One open tool with work
struct OpenedTool
{
    WorkTool tool = WorkTool::Content;
    QPointer<pdf::PDFAppDocumentTab> tab;
    QPointer<pdf::PDFDocumentToolShell> shell;

    pdf::PDFAppToolGUIContent* content() const { return shell ? qobject_cast<pdf::PDFAppToolGUIContent*>(shell->getGUI()) : nullptr; }
    pdf::PDFAppToolGUIOcr* ocr() const { return shell ? qobject_cast<pdf::PDFAppToolGUIOcr*>(shell->getGUI()) : nullptr; }
    pdf::PDFOCRDocumentState* ocrState() const { return ocr() && ocr()->getWorkspace() ? ocr()->getWorkspace()->getState() : nullptr; }
    pdf::PDFAppDocument* document() const { return tab ? tab->getDocument() : nullptr; }

    /// The tool, not only its deleted shell, is open
    bool isOpen() const { return tab && shell && shell->getState() != State::Closed; }

    QString title() const
    {
        return tool == WorkTool::Content ? QStringLiteral("Discard the changes to the page content?") : QStringLiteral("The OCR results and corrections are not saved");
    }

    /// All of the work is there: one of the two squares of the page deleted in the session; the corrected word
    bool hasWork() const
    {
        if (tool == WorkTool::Content)
        {
            const pdf::PDFAppEditContentContext* context = content() ? content()->getEditContext() : nullptr;
            const std::vector<pdf::PDFInteger> pages = context ? context->getSession()->getDirtyPages() : std::vector<pdf::PDFInteger>();
            return content() && content()->hasUnsavedWork() && pages == std::vector<pdf::PDFInteger>({ 0 });
        }
        const pdf::PDFOCRPageResult* page = ocrState() ? ocrState()->getSession()->getPage(0) : nullptr;
        return page && !page->getWords().empty() && page->getWords().front()->text == QLatin1String("corrected") && ocr()->hasUnsavedWork();
    }
};

class AppToolUnsavedWorkTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();

    // A run of the shell
    void leaveDuringRun_data();
    void leaveDuringRun();
    void sessionEndDuringRun_data();
    void sessionEndDuringRun();
    void quitOfTwoTools();
    void projectSavedFromRun();
    void rotationsDuringRun();
    void runWithoutWork_data();
    void runWithoutWork();

    // Its result
    void resultDialogDecidesFirst_data();
    void resultDialogDecidesFirst();

    // The own run of Recognize Text
    void leaveDuringRecognition_data();
    void leaveDuringRecognition();
    void sessionEndDuringRecognition();
    void recognitionEndsAfterAnswer();
    void questionFollowsRecognition();

// Save All, the dot
    void saveAllIsNoAnswer_data();
    void saveAllIsNoAnswer();
    void dotOfTab_data();
    void dotOfTab();

private:
    /// The tool on a document with its work on the first page: a square deleted, a word corrected (the scan has a second
    /// page, which is not recognized); without \p hasWork the tool is as it was opened
    static OpenedTool open(Fixture& fixture, WorkTool tool, const QString& name = QStringLiteral("Report.pdf"), bool hasWork = true);
    static bool recognize(const OpenedTool& opened, pdf::PDFInteger pageIndex);
    static bool correctWord(const OpenedTool& opened);

    /// The run of the shell (Apply Changes, Apply to PDF) has started and stands at the gate
    static bool startRun(const OpenedTool& opened);

    /// Leaves by \p way. \returns the leave waits for an answer (or the dialog of the end of the session is open)
    static bool leave(Fixture& fixture, const OpenedTool& opened, Way way);

    /// The number of the squares on the page of the document of the tab
    static int countSquares(const OpenedTool& opened);

    static void addTools();
    static int timeout() { return 30000 * Fixture::getTimeoutFactor(); }

    std::shared_ptr<pdftest::TestOcrEngineFactory> m_engine;
    QTemporaryDir m_folder;
    static inline std::atomic<int> s_recognizedPages = 0;
    static inline std::atomic<bool> s_isRecognitionHeld = false;
};

void AppToolUnsavedWorkTest::initTestCase()
{
    QVERIFY(m_folder.isValid());
    qputenv("PDF4QT_OCR_USER_DIRECTORY", m_folder.filePath(QStringLiteral("models-user")).toUtf8());
    qputenv("PDF4QT_OCR_DATA_DIRECTORY", m_folder.filePath(QStringLiteral("models-built-in")).toUtf8());
    QApplication::setStyle(new pdf::PDFWidgetStyle());

    // One line of two words on each page; a held recognition waits for the test, or for its stop
    m_engine = std::make_shared<pdftest::TestOcrEngineFactory>();
    m_engine->setRecognitionDelay(0);
    m_engine->setHandler([](const pdf::PDFOCRRecognitionInput& input, const pdf::PDFOperationControl* control)
    {
        QElapsedTimer timer;
        timer.start();
        ++s_recognizedPages;
        while (s_isRecognitionHeld.load() && !pdf::PDFOperationControl::isOperationCanceled(control) && timer.elapsed() < timeout())
        {
            QThread::msleep(2);
        }
        pdf::PDFOCRRawLine line;
        line.rect = QRectF(0, 0, 100, 20);
        line.text = QStringLiteral("recognized line");
        pdf::PDFOCRRawBlock block;
        block.rect = line.rect;
        block.lines.push_back(line);
        pdf::PDFOCRRecognitionOutput output;
        output.imageSize = input.image.size();
        output.blocks.push_back(block);
        return output;
    });
    pdf::PDFOCREngineRegistry::getInstance()->registerFactory(m_engine);
}

void AppToolUnsavedWorkTest::init()
{
    s_recognizedPages = 0;
    s_isRecognitionHeld = false;
}

void AppToolUnsavedWorkTest::cleanup()
{
    s_isRecognitionHeld = false;
    pdf::PDFAppPanelFileDialogs::setSaveHandler(pdf::PDFAppPanelFileDialogs::FileHandler());
    QTRY_VERIFY(!QApplication::activeModalWidget());
}

void AppToolUnsavedWorkTest::addTools()
{
    QTest::addColumn<WorkTool>("tool");
    QTest::newRow("content") << WorkTool::Content;
    QTest::newRow("ocr") << WorkTool::Ocr;
}

bool AppToolUnsavedWorkTest::recognize(const OpenedTool& opened, pdf::PDFInteger pageIndex)
{
    opened.ocrState()->setCheckedPages({ pageIndex });
    pdf::PDFOCRSession* session = opened.ocrState()->getSession();
    pdf::PDFOCRConfiguration configuration = session->getConfiguration();
    configuration.engineId = QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER);
    configuration.languages = { QStringLiteral("eng") };
    configuration.workerCount = 1;
    configuration.detectBlankPages = false;
    session->setConfiguration(configuration);
    QPointer<pdf::PDFAppOcrWorkspace> workspace = opened.ocr()->getWorkspace();
    return Fixture::waitFor([&workspace]() { return workspace && workspace->startRecognition().isDone(); });
}

bool AppToolUnsavedWorkTest::correctWord(const OpenedTool& opened)
{
    const pdf::PDFOCRPageResult* page = opened.ocrState()->getSession()->getPage(0);
    pdf::PDFOCRReviewCursor* cursor = opened.ocr()->getWorkspace()->getReviewCursor();
    return page && !page->getWords().empty() && cursor->setCurrentWord(0, page->getWords().front()->id) &&
           cursor->execute(pdf::PDFOCRReviewCommand::ConfirmAndNext, QStringLiteral("corrected")).outcome.isDone();
}

OpenedTool AppToolUnsavedWorkTest::open(Fixture& fixture, WorkTool tool, const QString& name, bool hasWork)
{
    using D = pdftest::ContentTestDocuments;
    const bool isContent = tool == WorkTool::Content;
    pdf::PDFDocumentBuilder builder;
    const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
    if (isContent)
    {
        const pdf::PDFObject contents = D::addStreamObject(&builder, D::DictionaryEntries(), QByteArrayLiteral("10 10 50 50 re f 100 100 20 20 re f"));
        builder.mergeTo(page, D::createDictionaryObject({ { "Resources", D::createDictionaryObject({ }) }, { "Contents", contents } }));
    }
    else
    {
        // A scan: one picture over the whole page
        QImage image(100, 100, QImage::Format_RGB32);
        image.fill(QColor(230, 230, 230));
        pdf::PDFPageContentStreamBuilder content(&builder);
        QPainter* painter = content.begin(page);
        painter->fillRect(QRectF(0, 0, 200, 200), Qt::white);
        painter->drawImage(QRectF(0, 0, 200, 200), image);
        content.end(painter);
        builder.appendPage(QRectF(0, 0, 200, 200));
    }

    OpenedTool opened;
    opened.tool = tool;
    const QString path = QDir(fixture.folder()).absoluteFilePath(name);
    pdf::PDFDocument document = builder.build();
    if (!pdftest::AppDocumentSamples::write(document, path))
    {
        return OpenedTool();
    }
    opened.tab = fixture.open(path);
    if (!Fixture::waitFor([&opened]() { return opened.document() && opened.document()->isReady(); }))
    {
        return OpenedTool();
    }
    Fixture::settle();
    opened.shell = fixture.openTool(opened.tab, isContent ? QStringLiteral("edit.content") : QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID));
    Fixture::settle();
    if (!hasWork)
    {
        return opened;
    }
    if (isContent)
    {
        pdf::PDFAppEditContentContext* context = opened.content() ? opened.content()->getEditContext() : nullptr;
        if (!context || !Fixture::waitFor([context]() { return context->getContainer() != nullptr; }))
        {
            return OpenedTool();
        }
        const std::vector<pdf::PDFContentNodeReference> squares = D::findNodeReferences(context->getContainer(), pdf::PDFContentNodeKind::Path);
        if (squares.size() != 2 || !context->execute(pdf::PDFContentCommandFactory::createDelete({ squares.front() })))
        {
            return OpenedTool();
        }
    }
    else if (!opened.ocr() || !recognize(opened, 0) ||
             !Fixture::waitFor([&opened]() { return opened.ocrState() && opened.ocrState()->getPhase() == pdf::PDFOCRPhase::Result && opened.ocrState()->getActivity() == pdf::PDFOCRActivity::None; }) ||
             !correctWord(opened))
    {
        return OpenedTool();
    }
    Fixture::settle();
    return opened;
}

bool AppToolUnsavedWorkTest::startRun(const OpenedTool& opened)
{
    QPointer<pdf::PDFDocumentToolShell> shell = opened.shell;
    if (!Fixture::waitFor([&shell]() { return shell && shell->getGUI()->isConfirmEnabled(); }))
    {
        return false;
    }
    shell->confirm();
    return shell && shell->getState() == State::Running;
}

bool AppToolUnsavedWorkTest::leave(Fixture& fixture, const OpenedTool& opened, Way way)
{
    switch (way)
    {
        case Way::CloseTab:
            return fixture.window->requestCloseTab(opened.tab) == pdf::PDFAppLeaveResult::Pending;

        case Way::Quit:
            return !fixture.window->close();

        case Way::OtherTool:
            fixture.window->getNavigator()->navigate(pdf::PDFAppRoutes::documentTool(opened.tab->getDocumentId(), QStringLiteral("pages.rotate")), pdf::PDFAppNavigationMode::Push, opened.tab);
            return opened.tab && opened.tab->isLeaving();

        case Way::Lock:
            opened.tab->executeCommand(pdf::PDFAppCommands::lockDocument());
            return opened.tab && opened.tab->isLeaving() && !opened.document()->isLocked();
    }
    return false;
}

int AppToolUnsavedWorkTest::countSquares(const OpenedTool& opened)
{
    pdf::PDFContentEditSession session(opened.document()->getDocument(), nullptr, nullptr);
    QString errorText;
    if (!session.loadContainer(session.getPageKey(0), nullptr, &errorText))
    {
        return -1;
    }
    return int(pdftest::ContentTestDocuments::findNodeReferences(session.getContainer(session.getPageKey(0)), pdf::PDFContentNodeKind::Path).size());
}

// ------------------------------------------------------------------ a run of the shell

void AppToolUnsavedWorkTest::leaveDuringRun_data()
{
    QTest::addColumn<WorkTool>("tool");
    QTest::addColumn<Way>("way");
    QTest::addColumn<bool>("isKept");
    for (const WorkTool tool : { WorkTool::Content, WorkTool::Ocr })
    {
        const char* toolName = tool == WorkTool::Content ? "content" : "ocr";
        for (const bool isKept : { true, false })
        {
            const char* answer = isKept ? "keep" : "discard";
            QTest::addRow("%s, close, %s", toolName, answer) << tool << Way::CloseTab << isKept;
            QTest::addRow("%s, quit, %s", toolName, answer) << tool << Way::Quit << isKept;
            QTest::addRow("%s, other tool, %s", toolName, answer) << tool << Way::OtherTool << isKept;
            QTest::addRow("%s, lock, %s", toolName, answer) << tool << Way::Lock << isKept;
        }
    }
}

void AppToolUnsavedWorkTest::leaveDuringRun()
{
    QFETCH(WorkTool, tool);
    QFETCH(Way, way);
    QFETCH(bool, isKept);
    Fixture fixture;
    OpenedTool opened = open(fixture, tool);
    QVERIFY(opened.isOpen());
    QVERIFY(opened.hasWork());
    pdf::PDFAppDocument* document = opened.document();
    const quint64 version = document->getVersion();
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    QVERIFY(startRun(opened));
    pdftest::NestedEventLoopGuard loopGuard;

    // An assistant is refused by it, a quit asks this tab
    QVERIFY(opened.tab->getPage()->hasUnsavedWork());

    // The run is stopped before the question: the tool edits, nothing holds the document, the question is the one of the work
    QVERIFY(leave(fixture, opened, way));
    QCOMPARE(H::getOpen(), QStringLiteral("dialog:toolCloseQuestion"));
    QVERIFY(H::getTexts(opened.shell->getCloseQuestion()).contains(opened.title()));
    QCOMPARE(opened.shell->getState(), State::Editing);
    QVERIFY(!document->isBlockedByOperation());

    if (isKept)
    {
        QVERIFY(Dialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseKeep")));
        QCOMPARE(H::getOpen(), QString());
        QVERIFY(opened.isOpen());
        QVERIFY(fixture.window && fixture.window->isVisible());
        QVERIFY(!opened.tab->isLeaving());
        QVERIFY(!document->isLocked());
        QVERIFY(opened.hasWork());
        QCOMPARE(document->getVersion(), version);

        // The tool does not wait for the worker of the stopped run: a new run starts at once; the old worker, which works
        // now too, brings nothing
        QVERIFY(startRun(opened));
        gate.open();
        QVERIFY(Fixture::waitForState(opened.shell, State::Deciding));
        opened.shell->getResultDialog()->confirm();
        QTRY_VERIFY_WITH_TIMEOUT(document->getVersion() > version, timeout());
        if (tool == WorkTool::Content)
        {
            QCOMPARE(countSquares(opened), 1);
        }
        else
        {
            QTRY_VERIFY_WITH_TIMEOUT(opened.shell && opened.shell->getState() == State::Editing && !opened.ocr()->hasUnsavedWork(), timeout());
        }
        return;
    }

    QVERIFY(Dialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseDiscard")));
    QCOMPARE(H::getOpen(), QString());
    gate.open();
    switch (way)
    {
        case Way::CloseTab:
            QTRY_VERIFY(!opened.tab);
            QVERIFY(fixture.window && fixture.window->isVisible());
            break;

        case Way::Quit:
            QTRY_VERIFY(!fixture.window || !fixture.window->isVisible());
            break;

        case Way::OtherTool:
            QTRY_VERIFY(Fixture::getShell(opened.tab) && qobject_cast<pdf::PDFAppToolGUIRotatePages*>(Fixture::getShell(opened.tab)->getGUI()));
            QCOMPARE(opened.document()->getVersion(), version);
            break;

        case Way::Lock:
            QTRY_VERIFY(!opened.isOpen());
            QVERIFY(opened.document()->isLocked());
            QCOMPARE(opened.document()->getVersion(), version);
            break;
    }
}

void AppToolUnsavedWorkTest::sessionEndDuringRun_data()
{
    addTools();
}

void AppToolUnsavedWorkTest::sessionEndDuringRun()
{
    // The end of the session is canceled and the document named; Cancel leaves the run alone; after Quit Without Saving the
    // next end of the session goes through and the window, which closes then, asks nothing
    QFETCH(WorkTool, tool);
    Fixture fixture;
    OpenedTool opened = open(fixture, tool);
    QVERIFY(opened.isOpen());
    QVERIFY(!opened.document()->isModified());
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    QVERIFY(startRun(opened));
    pdftest::NestedEventLoopGuard loopGuard;

    QCOMPARE(H::endSession(), Outcome::Canceled);
    QCOMPARE(H::getOpen(), QStringLiteral("dialog:quitUnsavedDialog"));
    QVERIFY(H::getTexts(Dialogs::findOpenDialog()).contains(QStringLiteral("Unsaved work in a tool")));
    QVERIFY(Dialogs::answer(QStringLiteral("quitUnsavedDialog"), QStringLiteral("cancelButton")));
    QCOMPARE(opened.shell->getState(), State::Running);
    QVERIFY(opened.hasWork());

    QCOMPARE(H::endSession(), Outcome::Canceled);
    QVERIFY(Dialogs::answer(QStringLiteral("quitUnsavedDialog"), QStringLiteral("quitWithoutSavingButton")));
    QCOMPARE(H::getOpen(), QString());
    QVERIFY(opened.isOpen());

    // The progress of the run refreshes the buttons, the answer about the work holds
    opened.shell->getGUI()->updateConfirmState();
    QCOMPARE(H::endSession(), Outcome::NoChanges);
    QVERIFY(fixture.window->close());
    QCOMPARE(H::getOpen(), QString());
}

void AppToolUnsavedWorkTest::quitOfTwoTools()
{
    // Both tools run: each is asked once; the first answer holds, though the second one cancels the quit
    Fixture fixture;
    OpenedTool first = open(fixture, WorkTool::Content);
    OpenedTool second = open(fixture, WorkTool::Ocr, QStringLiteral("Scan.pdf"));
    QVERIFY(first.isOpen() && second.isOpen());
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    QVERIFY(startRun(first) && startRun(second));
    pdftest::NestedEventLoopGuard loopGuard;
    QVERIFY(!fixture.window->close());
    QCOMPARE(H::getOpen(), QStringLiteral("dialog:toolCloseQuestion"));
    QVERIFY(H::getTexts(Dialogs::findOpenDialog()).contains(first.title()));
    QCOMPARE(second.shell->getState(), State::Running);
    QVERIFY(Dialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseDiscard")));
    QCOMPARE(H::getOpen(), QStringLiteral("dialog:toolCloseQuestion"));
    QVERIFY(H::getTexts(Dialogs::findOpenDialog()).contains(second.title()));
    QVERIFY(Dialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseKeep")));
    QCOMPARE(H::getOpen(), QString());
    QTRY_VERIFY(!first.isOpen());
    QVERIFY(first.tab);
    QVERIFY(second.isOpen() && second.hasWork());
    QCOMPARE(second.shell->getState(), State::Editing);
    QVERIFY(fixture.window->isVisible());
    QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window));
}

void AppToolUnsavedWorkTest::projectSavedFromRun()
{
    // Save Project… of the question, which has stopped the write of the text layer: the project is written with the
    // correction, then the tab closes
    Fixture fixture;
    OpenedTool opened = open(fixture, WorkTool::Ocr);
    QVERIFY(opened.isOpen());
    const QString projectPath = QDir(fixture.folder()).filePath(QStringLiteral("saved.ocrproj"));
    pdf::PDFAppPanelFileDialogs::setSaveHandler([projectPath](QWidget*, const QString&, const QString&, const QString&) { return projectPath; });
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    QVERIFY(startRun(opened));
    QVERIFY(leave(fixture, opened, Way::CloseTab));
    gate.open();
    QVERIFY(Dialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseAction")));
    QTRY_VERIFY_WITH_TIMEOUT(!opened.tab, timeout());
    QFile file(projectPath);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QVERIFY(file.readAll().contains("corrected"));
    QCOMPARE(H::getOpen(), QString());
}

void AppToolUnsavedWorkTest::rotationsDuringRun()
{
    // Every tool with unsaved work is asked, without a switch of its own: Rotate Pages with a turned page
    Fixture fixture;
    QPointer<pdf::PDFAppDocumentTab> tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Turned.pdf"), 2));
    QVERIFY(Fixture::waitFor([&tab]() { return tab && tab->getDocument() && tab->getDocument()->isReady(); }));
    Fixture::settle();
    QPointer<pdf::PDFDocumentToolShell> shell = fixture.openTool(tab, QStringLiteral("pages.rotate"));
    pdf::PDFAppToolGUIRotatePages* gui = shell ? qobject_cast<pdf::PDFAppToolGUIRotatePages*>(shell->getGUI()) : nullptr;
    QVERIFY(gui);
    gui->rotateRight();
    Fixture::settle();
    const auto turns = gui->getTurns();
    QCOMPARE(turns.size(), size_t(1));
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    shell->confirm();
    QCOMPARE(shell->getState(), State::Running);
    QVERIFY(!fixture.window->close());
    QCOMPARE(H::getOpen(), QStringLiteral("dialog:toolCloseQuestion"));
    QVERIFY(H::getTexts(Dialogs::findOpenDialog()).contains(QStringLiteral("Discard the rotation of the page?")));
    QVERIFY(Dialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseKeep")));
    QCOMPARE(shell->getState(), State::Editing);
    QVERIFY(gui->getTurns() == turns);
}

void AppToolUnsavedWorkTest::runWithoutWork_data()
{
    QTest::addColumn<Way>("way");
    QTest::newRow("close") << Way::CloseTab;
    QTest::newRow("other tool") << Way::OtherTool;
    QTest::newRow("quit") << Way::Quit;
}

void AppToolUnsavedWorkTest::runWithoutWork()
{
    // The results are in a project file: the write of the text layer is only a run, which can be made again. Nothing new
    // is asked - the close and another tool ask about the run as before, the quit and the end of the session go through.
    QFETCH(Way, way);
    Fixture fixture;
    OpenedTool opened = open(fixture, WorkTool::Ocr);
    QVERIFY(opened.isOpen());
    pdf::PDFOCRDocumentState* state = opened.ocrState();
    QVERIFY(state->endWorkSave(state->beginWorkSave(), true));
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    QVERIFY(startRun(opened));
    QVERIFY(!opened.tab->getPage()->hasUnsavedWork());
    QCOMPARE(H::endSession(), Outcome::NoChanges);
    if (way == Way::Quit)
    {
        QVERIFY(fixture.window->close());
        QCOMPARE(H::getOpen(), QString());
        return;
    }
    QVERIFY(leave(fixture, opened, way));
    QCOMPARE(Dialogs::getOpenDialogs().size(), 1);
    QCOMPARE(opened.shell->getState(), State::Running);
    pdf::PDFAppDocumentChoiceDialog* dialog = qobject_cast<pdf::PDFAppDocumentChoiceDialog*>(Dialogs::findOpenDialog());
    QVERIFY(dialog);
    QVERIFY(dialog->getChoiceButton(pdf::PDFAppDocumentChoice::Stop));
    dialog->getChoiceButton(pdf::PDFAppDocumentChoice::Keep)->click();
    Fixture::settle();
    QCOMPARE(H::getOpen(), QString());
    QCOMPARE(opened.shell->getState(), State::Running);
}

// ------------------------------------------------------------------ the result of a run

void AppToolUnsavedWorkTest::resultDialogDecidesFirst_data()
{
    addTools();
}

void AppToolUnsavedWorkTest::resultDialogDecidesFirst()
{
    // Nothing goes around the open result dialog, neither a quit nor the end of the session; its Discard result keeps the
    // work (Edit Content asks its question then)
    QFETCH(WorkTool, tool);
    Fixture fixture;
    OpenedTool opened = open(fixture, tool);
    QVERIFY(opened.isOpen());
    QVERIFY(startRun(opened));
    QVERIFY(Fixture::waitForState(opened.shell, State::Deciding));
    Fixture::settle();
    QPointer<pdf::PDFAppToolResultDialog> dialog = opened.shell->getResultDialog();
    QVERIFY(dialog);
    const QString open = H::getOpen();

    QCOMPARE(fixture.window->requestCloseTab(opened.tab), pdf::PDFAppLeaveResult::Refused);
    Fixture::settle();
    QVERIFY(opened.isOpen());
    QVERIFY(!fixture.window->close());
    Fixture::settle();
    QVERIFY(fixture.window && fixture.window->isVisible());
    QVERIFY(opened.isOpen() && opened.hasWork());
    QCOMPARE(H::getOpen(), open);
    QCOMPARE(H::endSession(), Outcome::Canceled);
    QVERIFY(Dialogs::answer(QStringLiteral("quitUnsavedDialog"), QStringLiteral("cancelButton")));
    QCOMPARE(H::getOpen(), open);
    QVERIFY(dialog && dialog->isVisible());
    QCOMPARE(opened.shell->getState(), State::Deciding);

    dialog->reject();
    Fixture::settle();
    QCOMPARE(opened.shell->getState(), State::Editing);
    QVERIFY(opened.hasWork());
    if (tool == WorkTool::Content)
    {
        QVERIFY(Dialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseKeep")));
    }
    QCOMPARE(H::getOpen(), QString());
    QVERIFY(opened.isOpen());
}

// ------------------------------------------------------------------ the own run of Recognize Text

void AppToolUnsavedWorkTest::leaveDuringRecognition_data()
{
    QTest::addColumn<Way>("way");
    QTest::newRow("close") << Way::CloseTab;
    QTest::newRow("quit") << Way::Quit;
    QTest::newRow("other tool") << Way::OtherTool;
    QTest::newRow("lock") << Way::Lock;
}

void AppToolUnsavedWorkTest::leaveDuringRecognition()
{
    // The second page is recognized, while the first one has its corrected result: the question names the results, not only
    // the recognition; Continue Working lets the recognition go on, Discard ends it with the tool
    QFETCH(Way, way);
    Fixture fixture;
    OpenedTool opened = open(fixture, WorkTool::Ocr);
    QVERIFY(opened.isOpen());
    s_isRecognitionHeld = true;
    s_recognizedPages = 0;
    QVERIFY(recognize(opened, 1));
    QTRY_COMPARE_WITH_TIMEOUT(s_recognizedPages.load(), 1, timeout());
    pdftest::NestedEventLoopGuard loopGuard;
    QVERIFY(leave(fixture, opened, way));
    QCOMPARE(H::getOpen(), QStringLiteral("dialog:toolCloseQuestion"));
    QVERIFY(H::getTexts(opened.shell->getCloseQuestion()).contains(opened.title()));
    QVERIFY(Dialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseKeep")));
    QCOMPARE(H::getOpen(), QString());
    QVERIFY(opened.isOpen() && opened.hasWork());
    QVERIFY(opened.ocr()->isOwnRunActive());

    QVERIFY(leave(fixture, opened, way));
    QVERIFY(Dialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseDiscard")));
    QCOMPARE(H::getOpen(), QString());
    if (way == Way::Quit)
    {
        // The tab goes with the window, the recognition has been stopped before
        QVERIFY(!fixture.window->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(!opened.isOpen() || !opened.ocr()->isOwnRunActive(), timeout());
        return;
    }
    QTRY_VERIFY(!opened.isOpen());
}

void AppToolUnsavedWorkTest::sessionEndDuringRecognition()
{
    // The end of the session is canceled while a page is recognized; Cancel of its question leaves the recognition alone
    Fixture fixture;
    OpenedTool opened = open(fixture, WorkTool::Ocr);
    QVERIFY(opened.isOpen());
    s_isRecognitionHeld = true;
    s_recognizedPages = 0;
    QVERIFY(recognize(opened, 1));
    QTRY_COMPARE_WITH_TIMEOUT(s_recognizedPages.load(), 1, timeout());
    QCOMPARE(H::endSession(), Outcome::Canceled);
    QCOMPARE(H::getOpen(), QStringLiteral("dialog:quitUnsavedDialog"));
    QVERIFY(Dialogs::answer(QStringLiteral("quitUnsavedDialog"), QStringLiteral("cancelButton")));
    QVERIFY(opened.ocr()->isOwnRunActive());
    QVERIFY(opened.hasWork());

    // Quit Without Saving gives up the recognition too: its end is no new work, the next end of the session goes through
    QCOMPARE(H::endSession(), Outcome::Canceled);
    QVERIFY(Dialogs::answer(QStringLiteral("quitUnsavedDialog"), QStringLiteral("quitWithoutSavingButton")));
    QCOMPARE(H::endSession(), Outcome::NoChanges);
    s_isRecognitionHeld = false;
    QTRY_VERIFY_WITH_TIMEOUT(!opened.ocr()->isOwnRunActive(), timeout());
    Fixture::settle();
    QVERIFY(opened.isOpen() && opened.hasWork());
    QCOMPARE(H::endSession(), Outcome::NoChanges);

    // A correction made after the answer is work, which no answer has seen
    pdf::PDFOCRReviewCursor* cursor = opened.ocr()->getWorkspace()->getReviewCursor();
    QVERIFY(cursor->setCurrentWord(0, opened.ocrState()->getSession()->getPage(0)->getWords().front()->id));
    QVERIFY(cursor->execute(pdf::PDFOCRReviewCommand::ConfirmAndNext, QStringLiteral("again")).outcome.isDone());
    Fixture::settle();
    QCOMPARE(H::endSession(), Outcome::Canceled);
    QVERIFY(Dialogs::answer(QStringLiteral("quitUnsavedDialog"), QStringLiteral("cancelButton")));
}

void AppToolUnsavedWorkTest::recognitionEndsAfterAnswer()
{
    // The quit: the results are discarded, the recognition ends by itself, while the question of another tool is open. The
    // answer has given up the results: it is not asked again (only the reason, why the project cannot be saved now, is gone)
    Fixture fixture;
    OpenedTool first = open(fixture, WorkTool::Ocr, QStringLiteral("Scan.pdf"));
    OpenedTool second = open(fixture, WorkTool::Content);
    QVERIFY(first.isOpen() && second.isOpen());
    s_isRecognitionHeld = true;
    s_recognizedPages = 0;
    QVERIFY(recognize(first, 1));
    QTRY_COMPARE_WITH_TIMEOUT(s_recognizedPages.load(), 1, timeout());
    QVERIFY(!fixture.window->close());
    QVERIFY(H::getTexts(Dialogs::findOpenDialog()).contains(first.title()));
    QVERIFY(Dialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseDiscard")));
    QVERIFY(H::getTexts(Dialogs::findOpenDialog()).contains(second.title()));
    s_isRecognitionHeld = false;
    QTRY_VERIFY_WITH_TIMEOUT(!first.ocr()->isOwnRunActive(), timeout());
    QVERIFY(Dialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseDiscard")));
    QCOMPARE(H::getOpen(), QString());
    QTRY_VERIFY(!fixture.window || !fixture.window->isVisible());
}

void AppToolUnsavedWorkTest::questionFollowsRecognition()
{
    // "No page has been recognized yet, so no result is lost" is true only until the first page is recognized: the open
    // question names the results then, its answer is about them
    Fixture fixture;
    OpenedTool opened = open(fixture, WorkTool::Ocr, QStringLiteral("Fresh.pdf"), false);
    QVERIFY(opened.isOpen() && opened.ocr());
    s_isRecognitionHeld = true;
    QVERIFY(recognize(opened, 0));
    QTRY_COMPARE_WITH_TIMEOUT(s_recognizedPages.load(), 1, timeout());
    QVERIFY(leave(fixture, opened, Way::CloseTab));
    QPointer<QDialog> question = opened.shell->getCloseQuestion();
    QVERIFY(H::getTexts(question).contains(QStringLiteral("Stop the recognition?")));
    s_isRecognitionHeld = false;
    QTRY_VERIFY_WITH_TIMEOUT(opened.ocrState()->hasUnsavedWork() && !opened.ocr()->isOwnRunActive(), timeout());
    Fixture::settle();
    QCOMPARE(H::getOpen(), QStringLiteral("dialog:toolCloseQuestion"));
    QVERIFY2(!H::getTexts(question).contains(QStringLiteral("no result is lost")), qPrintable(H::getTexts(question)));
    QVERIFY(H::getTexts(question).contains(opened.title()));
    QCOMPARE(question->findChild<QPushButton*>(QStringLiteral("toolCloseKeep"))->text(), QStringLiteral("Continue Working"));
    QCOMPARE(question->findChild<QPushButton*>(QStringLiteral("toolCloseDiscard"))->text(), QStringLiteral("Discard"));
    QVERIFY(Dialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseKeep")));
    QCOMPARE(H::getOpen(), QString());
    QVERIFY(opened.isOpen() && opened.ocr()->hasUnsavedWork());
}

// ------------------------------------------------------------------ Save All, the dot

void AppToolUnsavedWorkTest::saveAllIsNoAnswer_data()
{
    addTools();
}

void AppToolUnsavedWorkTest::saveAllIsNoAnswer()
{
    // Save All of the end of the session writes the documents, the changes of the tool are in none of them: the tool asks
    // its own question (the run is stopped); Keep keeps the work and the next end of the session is canceled again, Discard
    // closes the tool and the end of the session goes through
    QFETCH(WorkTool, tool);
    Fixture fixture;
    OpenedTool opened = open(fixture, tool);
    QVERIFY(opened.isOpen());
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    QVERIFY(startRun(opened));
    pdftest::NestedEventLoopGuard loopGuard;
    QCOMPARE(H::endSession(), Outcome::Canceled);
    QVERIFY(Dialogs::answer(QStringLiteral("quitUnsavedDialog"), QStringLiteral("saveAllButton")));
    QCOMPARE(H::getOpen(), QStringLiteral("dialog:toolCloseQuestion"));
    QVERIFY(H::getTexts(Dialogs::findOpenDialog()).contains(opened.title()));
    QVERIFY(Dialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseKeep")));
    QCOMPARE(H::getOpen(), QString());
    QVERIFY(opened.isOpen() && opened.hasWork());
    QCOMPARE(opened.shell->getState(), State::Editing);

    QCOMPARE(H::endSession(), Outcome::Canceled);
    QVERIFY(Dialogs::answer(QStringLiteral("quitUnsavedDialog"), QStringLiteral("saveAllButton")));
    QVERIFY(Dialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseDiscard")));
    QTRY_VERIFY(!opened.isOpen());
    QVERIFY(opened.tab);
    QCOMPARE(H::endSession(), Outcome::NoChanges);
}

void AppToolUnsavedWorkTest::dotOfTab_data()
{
    addTools();
}

void AppToolUnsavedWorkTest::dotOfTab()
{
    // The dot of the tab says the work of the tool, which is in no file, also while it runs; it goes with the work
    QFETCH(WorkTool, tool);
    Fixture fixture;
    OpenedTool opened = open(fixture, tool);
    QVERIFY(opened.isOpen());
    QVERIFY(!opened.document()->isModified());
    const pdf::PDFDocumentTabBar* tabBar = fixture.window->getTabBar();
    const int index = tabBar->currentIndex();
    QVERIFY(tabBar->isTabUnsaved(index));
    {
        pdftest::TestRunGate gate;
        QVERIFY(startRun(opened));
        QVERIFY(tabBar->isTabUnsaved(index));
        opened.shell->stop();
    }
    if (tool == WorkTool::Content)
    {
        opened.content()->getEditContext()->getSession()->undo();
    }
    else
    {
        QVERIFY(opened.ocrState()->endWorkSave(opened.ocrState()->beginWorkSave(), true));
        opened.ocr()->getWorkspace()->invalidate();
    }
    Fixture::settle();
    QVERIFY(!opened.shell->getGUI()->hasUnsavedWork());
    QVERIFY(!tabBar->isTabUnsaved(index));
}

QTEST_MAIN(AppToolUnsavedWorkTest)

#include "tst_apptoolunsavedworktest.moc"
