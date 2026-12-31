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

// THE WORK OF THE USER IN THE TOOLS OF PAGES IS NOT LOST WHILE THE TOOL COMPUTES: Manage Pages (in the tab of a document
// and with its assembly in an own tab), Prepare Scanned Pages, Create Audio Book, Insert Pages, Sign by Hand, Measure and
// Redact Content x the close of the tab, another route, the quit, the end of the session of the system, an assistant,
// a changed file - during a run and while its result is decided. The run is held by the threads of the pool, which the
// test holds, never by a time.

#include "appasyncdialogs.h"
#ifndef PDF4QT_NO_MCP
#include "appmcpfixture.h"
#endif
#include "apptoolowntabfixture.h"
#include "testunsavedwork.h"

#include "pdfappautorefresh.h"
#include "pdfappcommand.h"
#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfappdocumentdialogs.h"
#include "pdfappdocumentsave.h"
#include "pdfappdocumentstatusbar.h"
#include "pdfappdocumenttab.h"
#include "pdfappleaveflow.h"
#include "pdfappmainwindow.h"
#include "pdfappnavigator.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfapproute.h"
#include "pdfappsessionend.h"
#include "pdfapptooldrawingpart.h"
#ifndef PDF4QT_NO_SPEECH
#include "pdfapptoolgui_audiobook.h"
#endif
#include "pdfapptoolgui_insert.h"
#include "pdfapptoolgui_manage.h"
#include "pdfapptoolgui_measure.h"
#include "pdfapptoolgui_pages.h"
#include "pdfapptoolgui_preparescans.h"
#include "pdfapptoolgui_redact.h"
#include "pdfapptoolpasswordcard.h"     // before pdfapptoolgui_signature.h: the inline getters of its list need the card
#include "pdfapptoolgui_signature.h"
#include "pdfapptoolgui_signbyhand.h"
#include "pdfapptoolinputlist.h"
#include "pdfapptoolparametermodel.h"
#include "pdfapptoolresultdialog.h"
#include "pdfapptooltab.h"
#include "pdfcomponentpanels.h"
#include "pdfdocumentbuilder.h"
#ifndef PDF4QT_NO_SPEECH
#include "pdfdocumenttool_audiobook.h"
#endif
#include "pdfdocumenttool_manage.h"
#include "pdfdocumenttool_measure.h"
#include "pdfdocumenttool_preparescans.h"
#include "pdfdocumenttool_signature.h"
#include "pdfdocumenttool_split.h"
#include "pdfdocumenttoolshell.h"
#include "pdfdocumentwriter.h"
#include "pdfpagedrawing.h"
#include "pdfscanpreparationsession.h"
#include "pdfsecurityhandler.h"
#include "pdfwidgetstyle.h"

#include <QApplication>
#include <QFileInfo>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSemaphore>
#include <QThreadPool>
#include <QtTest>

#include <atomic>
#include <functional>
#include <memory>

using Dialogs = pdftest::AppAsyncDialogs;
using Outcome = pdf::PDFAppSessionEnd::Outcome;
using ShellState = pdf::PDFDocumentToolShell::State;
using pdftest::AppDocumentSamples;

#ifndef PDF4QT_NO_SPEECH
/// The engine of Create Audio Book of the tests: 16 bit mono, 20 bytes per character. While it is held, it does not see
/// the cancellation (an engine of the system between two texts).
class WorkSynthesizer : public pdf::PDFSpeechSynthesizer
{
public:
    virtual bool setVoice(const QString&, QString*) override { return true; }
    virtual void setRate(double) override { }
    virtual void setVolume(double) override { }
    virtual bool synthesize(const QString& text, pdf::PDFAudioSink* sink, const pdf::PDFOperationControl*, QString*) override
    {
        if (s_isHeld.load())
        {
            s_started.release();
            s_released.tryAcquire(1, 60000);
        }
        const pdf::PDFAudioFormat format{ 16000, 1, pdf::PDFAudioFormat::SampleFormat::Int16 };
        return sink->writeAudio(format, QByteArray(int(text.size()) * 20, '\x10'));
    }

    static inline std::atomic_bool s_isHeld = false;
    static inline QSemaphore s_started{ 0 };
    static inline QSemaphore s_released{ 0 };
};

class WorkSynthesizerFactory : public pdf::PDFSpeechSynthesizerFactory
{
public:
    virtual bool isAvailable() const override { return true; }
    virtual std::vector<pdf::PDFSpeechVoice> getVoices() const override
    {
        return { { QStringLiteral("Microsoft Zira"), QStringLiteral("en-US"), pdf::PDFSpeechVoice::Gender::Female, pdf::PDFSpeechVoice::Age::Adult } };
    }
    virtual std::unique_ptr<pdf::PDFSpeechSynthesizer> createSynthesizer(QString*) const override { return std::make_unique<WorkSynthesizer>(); }
};
#endif

/// One open tool with the names of its question
class WorkTool
{
public:
    QString toolId;
    bool isOwnTab = false;
    QString questionName = QStringLiteral("toolCloseQuestion");
    QString keepName = QStringLiteral("toolCloseKeep");
    QString discardName = QStringLiteral("toolCloseDiscard");
    QString title;                  ///< The title of the question about the work of makeWork
    std::function<bool(WorkTool&, pdftest::AppToolOwnTabFixture&)> makeWork;
    std::function<QString(const WorkTool&)> readWork;   ///< The work of the tool now, as a text
    QString work;                   ///< What makeWork has made

    QPointer<pdf::PDFAppTab> tab;
    QPointer<pdf::PDFDocumentToolShell> shell;

    template<typename T>
    T* gui() const { return shell ? qobject_cast<T*>(shell->getGUI()) : nullptr; }

    QDialog* question() const { return Dialogs::findOpenDialog(questionName); }
    bool keep() const { return Dialogs::answer(questionName, keepName); }
    bool discard() const { return Dialogs::answer(questionName, discardName); }
    bool isWorkWhole() const { return shell && readWork(*this) == work; }

    bool asks() const
    {
        const QDialog* dialog = question();
        for (const QLabel* label : dialog ? dialog->findChildren<QLabel*>() : QList<QLabel*>())
        {
            if (label->text() == title)
            {
                return true;
            }
        }
        return false;
    }
};

class WorkFixture : public pdftest::AppToolOwnTabFixture
{
public:
    WorkFixture()
    {
#ifndef PDF4QT_NO_SPEECH
        context->setSpeechSynthesizerFactory(std::make_shared<WorkSynthesizerFactory>());
#endif
    }

    /// Pages with a text each
    QString writeDocument(const QString& name, int pageCount = 3, const QString& password = QString())
    {
        pdf::PDFDocumentBuilder builder;
        for (int i = 0; i < pageCount; ++i)
        {
            pdf::PDFPageContentStreamBuilder content(&builder);
            QPainter* painter = content.begin(builder.appendPage(QRectF(0, 0, 595, 842)));
            QFont font(QStringLiteral("Inter"));
            font.setPixelSize(14);
            painter->setFont(font);
            painter->drawText(QPointF(60, 100), QStringLiteral("Paragraph %1").arg(i + 1));
            content.end(painter);
        }
        if (!password.isEmpty())
        {
            pdf::PDFSecurityHandlerFactory::SecuritySettings settings;
            settings.algorithm = pdf::PDFSecurityHandlerFactory::AES_256;
            settings.userPassword = password;
            settings.ownerPassword = password;
            builder.setSecurityHandler(pdf::PDFSecurityHandlerFactory::createSecurityHandler(settings));
        }
        pdf::PDFDocument document = builder.build();
        const QString filePath = path(name);
        pdf::PDFDocumentWriter(nullptr).write(filePath, &document, false);
        return filePath;
    }

    /// The tool with its work, the user edits it
    bool openTool(WorkTool& tool)
    {
        if (tool.isOwnTab)
        {
            pdf::PDFAppToolInputList* list = new pdf::PDFAppToolInputList(nullptr);
            list->addFiles({ AppDocumentSamples::simple(folder(), QStringLiteral("source%1.pdf").arg(++m_number), 2) });
            pdf::PDFAppToolTab* tab = createToolTab(tool.toolId, list);
            tool.tab = tab;
            tool.shell = getShell(tab);
        }
        else
        {
            pdf::PDFAppDocumentTab* tab = open(writeDocument(QStringLiteral("report%1.pdf").arg(++m_number)));
            if (!tab || !waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }))
            {
                return false;
            }
            settle();
            tool.tab = tab;
            tool.shell = AppToolShellFixture::openTool(tab, tool.toolId);
        }
        settle();
        if (!tool.shell || tool.shell->getState() != ShellState::Editing || !tool.makeWork(tool, *this))
        {
            return false;
        }
        settle();
        tool.work = tool.readWork(tool);
        return !tool.work.isEmpty();
    }

    /// The Primary button: the tool runs (behind the gate, it stays so)
    static bool run(const WorkTool& tool)
    {
        tool.shell->confirm();
        return waitForState(tool.shell, ShellState::Running);
    }

    /// The end of the session of the system and the question, which follows from the event loop
    static Outcome endSession(int* cancelCount = nullptr)
    {
        pdftest::TestSessionManager manager;
        const Outcome outcome = pdf::PDFAppSessionEnd::commitData(&manager);
        settle();
        if (cancelCount)
        {
            *cancelCount = manager.cancelCount;
        }
        return outcome;
    }

    static bool answerSessionList(pdf::PDFAppDocumentChoice choice)
    {
        pdf::PDFAppQuitUnsavedDialog* dialog = findDialog<pdf::PDFAppQuitUnsavedDialog>();
        QPushButton* button = dialog ? dialog->getChoiceButton(choice) : nullptr;
        if (!button)
        {
            return false;
        }
        button->click();
        settle();
        return true;
    }

private:
    int m_number = 0;
};

/// The tools and how their work is made
class WorkTools
{
public:
    WorkTools() = delete;

    static WorkTool get(const QString& name)
    {
        WorkTool tool;
        if (name == QLatin1String("manage"))
        {
            tool.toolId = QString::fromLatin1(pdf::PDFDocumentToolManage::TOOL_ID);
            tool.title = QStringLiteral("Discard the changes to the pages?");
            tool.makeWork = [](WorkTool& self, pdftest::AppToolOwnTabFixture&)
            {
                pdf::PDFAppManageToolGUI* gui = self.gui<pdf::PDFAppManageToolGUI>();
                if (!gui || !gui->isDocumentHost())
                {
                    return false;
                }
                gui->selectAll();
                gui->rotateRight();
                return true;
            };
            tool.readWork = &WorkTools::readAssembly;
        }
        else if (name == QLatin1String("assembly"))
        {
            tool.toolId = QString::fromLatin1(pdf::PDFDocumentToolManage::TOOL_ID);
            tool.isOwnTab = true;
            tool.questionName = QStringLiteral("manageCloseDialog");
            tool.keepName = QStringLiteral("cancelButton");
            tool.discardName = QStringLiteral("closeTabButton");
            tool.title = QStringLiteral("Save the assembly New assembly?");
            tool.makeWork = [](WorkTool& self, pdftest::AppToolOwnTabFixture& fixture)
            {
                pdf::PDFAppManageToolGUI* gui = self.gui<pdf::PDFAppManageToolGUI>();
                return gui && fixture.waitFor([gui]() { return gui->getAssembly().getItems().size() == 2; }) && gui->isAssemblyModified();
            };
            tool.readWork = &WorkTools::readAssembly;
        }
        else if (name == QLatin1String("prepare"))
        {
            tool.toolId = QString::fromLatin1(pdf::PDFDocumentToolPrepareScans::TOOL_ID);
            tool.title = QStringLiteral("Discard the settings of 1 changed page?");
            tool.makeWork = [](WorkTool& self, pdftest::AppToolOwnTabFixture&)
            {
                pdf::PDFAppToolGUIPrepareScans* gui = self.gui<pdf::PDFAppToolGUIPrepareScans>();
                pdf::PDFScanPreparationSession* session = gui ? gui->getSession() : nullptr;
                if (!session)
                {
                    return false;
                }
                pdf::PDFScanPreparationPageSettings settings = session->getPageSettings(0);
                settings.isDeskewOn = true;
                settings.deskewAngle = 1.5;
                return session->setPageSettings(0, settings).isDone();
            };
            tool.readWork = [](const WorkTool& self)
            {
                const pdf::PDFAppToolGUIPrepareScans* gui = self.gui<pdf::PDFAppToolGUIPrepareScans>();
                return gui && gui->getSession()->hasChanges() ? QString::number(gui->getSession()->getPageSettings(0).deskewAngle) : QString();
            };
        }
#ifndef PDF4QT_NO_SPEECH
        else if (name == QLatin1String("audiobook"))
        {
            tool.toolId = QStringLiteral("convert.audiobook");
            tool.title = QStringLiteral("Discard your changes to the text stream?");
            tool.makeWork = [](WorkTool& self, pdftest::AppToolOwnTabFixture& fixture)
            {
                pdf::PDFAppToolGUIAudioBook* gui = self.gui<pdf::PDFAppToolGUIAudioBook>();
                if (!gui || !fixture.waitFor([gui]() { return !gui->isBuildingStream() && gui->getItemModel()->getItemCount() > 0 && !gui->isProbingVoices(); }))
                {
                    return false;
                }
                const size_t last = gui->getItemModel()->getItemCount() - 1;
                gui->selectItems({ last });
                gui->getTextEditor()->setPlainText(QStringLiteral("Read better"));
                gui->commitEditedText();
                return gui->hasUnsavedWork();
            };
            tool.readWork = [](const WorkTool& self)
            {
                const pdf::PDFAppToolGUIAudioBook* gui = self.gui<pdf::PDFAppToolGUIAudioBook>();
                const size_t count = gui ? gui->getItemModel()->getItemCount() : 0;
                return count > 0 ? gui->getItemModel()->getEditor().getText(count - 1) : QString();
            };
        }
#endif
        else if (name == QLatin1String("insert"))
        {
            tool.toolId = QStringLiteral("pages.insert");
            tool.title = QStringLiteral("Discard the 2 pages to insert?");
            tool.makeWork = [](WorkTool& self, pdftest::AppToolOwnTabFixture& fixture)
            {
                pdf::PDFAppInsertToolGUI* gui = self.gui<pdf::PDFAppInsertToolGUI>();
                if (!gui)
                {
                    return false;
                }
                gui->addFiles({ AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Annex.pdf"), 2) });
                return fixture.waitFor([gui]() { return gui->getInsertedPageCount() == 2; });
            };
            tool.readWork = [](const WorkTool& self)
            {
                const pdf::PDFAppInsertToolGUI* gui = self.gui<pdf::PDFAppInsertToolGUI>();
                return gui && gui->getInsertedPageCount() > 0 ? QStringLiteral("%1 pages of %2 sources").arg(gui->getInsertedPageCount()).arg(gui->getSourceList()->getCount()) : QString();
            };
        }
        else if (name == QLatin1String("signbyhand"))
        {
            tool.toolId = QStringLiteral("protect.sign-by-hand");
            tool.questionName = QStringLiteral("signByHandDiscardDialog");
            tool.keepName = QStringLiteral("signByHandDiscardKeep");
            tool.discardName = QStringLiteral("signByHandDiscard");
            tool.title = QStringLiteral("Discard the drawing?");
            tool.makeWork = [](WorkTool& self, pdftest::AppToolOwnTabFixture&) { return draw(self, 1); };
            tool.readWork = [](const WorkTool& self)
            {
                const pdf::PDFAppToolGUISignByHand* gui = self.gui<pdf::PDFAppToolGUISignByHand>();
                const int count = gui && gui->getDrawingPart() ? gui->getDrawingPart()->getElementCount() : 0;
                return count > 0 ? QString::number(count) : QString();
            };
        }
        else if (name == QLatin1String("measure"))
        {
            tool.toolId = QString::fromLatin1(pdf::PDFDocumentToolMeasure::TOOL_ID);
            tool.title = QStringLiteral("Discard the temporary measurement?");
            tool.makeWork = [](WorkTool& self, pdftest::AppToolOwnTabFixture& fixture)
            {
                pdf::PDFAppToolGUIMeasure* gui = self.gui<pdf::PDFAppToolGUIMeasure>();
                return gui && fixture.waitFor([gui]() { return !gui->isReadingAnnotations(); }) &&
                       gui->addMeasurement(0, pdf::PDFMeasureKind::Distance, { QPointF(100, 100), QPointF(172, 100) }, pdf::PDFAppMeasureDrawKind::Linear);
            };
            tool.readWork = [](const WorkTool& self)
            {
                const pdf::PDFAppToolGUIMeasure* gui = self.gui<pdf::PDFAppToolGUIMeasure>();
                return gui && !gui->getMeasurements().empty() ? QString::number(gui->getMeasurements().size()) : QString();
            };
        }
        else if (name == QLatin1String("redact"))
        {
            tool.toolId = QStringLiteral("protect.redact");
            tool.questionName = QStringLiteral("redactClosePrompt");
            tool.keepName = QStringLiteral("redactCloseBack");
            tool.discardName = QStringLiteral("redactCloseKeep");
            tool.title = QStringLiteral("Keep the new mark in the document?");
            tool.makeWork = [](WorkTool& self, pdftest::AppToolOwnTabFixture&)
            {
                pdf::PDFAppToolGUIRedact* gui = self.gui<pdf::PDFAppToolGUIRedact>();
                return gui && gui->markPages({ 1 });
            };
            tool.readWork = [](const WorkTool& self)
            {
                const pdf::PDFAppToolGUIRedact* gui = self.gui<pdf::PDFAppToolGUIRedact>();
                return gui && !gui->getNewMarks().empty() ? QString::number(gui->getNewMarks().size()) : QString();
            };
        }
        else if (name == QLatin1String("rotate"))
        {
            tool.toolId = QStringLiteral("pages.rotate");
            tool.title = QStringLiteral("Discard the rotation of the page?");
            tool.makeWork = [](WorkTool& self, pdftest::AppToolOwnTabFixture&)
            {
                pdf::PDFAppToolGUIRotatePages* gui = self.gui<pdf::PDFAppToolGUIRotatePages>();
                if (gui)
                {
                    gui->rotateRight();
                }
                return gui != nullptr;
            };
            tool.readWork = [](const WorkTool& self)
            {
                const pdf::PDFAppToolGUIRotatePages* gui = self.gui<pdf::PDFAppToolGUIRotatePages>();
                return gui && !gui->getTurns().empty() ? QStringLiteral("%1/%2").arg(gui->getTurns().begin()->first).arg(int(gui->getTurns().begin()->second)) : QString();
            };
        }
        else if (name == QLatin1String("split"))
        {
            tool.toolId = QString::fromLatin1(pdf::PDFDocumentToolSplit::TOOL_ID);
            tool.title = QStringLiteral("Discard the cut?");
            tool.makeWork = [](WorkTool& self, pdftest::AppToolOwnTabFixture&)
            {
                pdf::PDFAppToolParameterModel* model = self.shell->getModel();
                model->setValue(QString::fromLatin1(pdf::PDFDocumentToolSplit::PARAMETER_RULE), QString::fromLatin1(pdf::PDFDocumentToolSplit::RULE_AT_PAGES));
                model->setValue(QString::fromLatin1(pdf::PDFDocumentToolSplit::PARAMETER_CUTS), QStringLiteral("3"));
                return self.shell->getGUI()->hasUnsavedWork();
            };
            tool.readWork = [](const WorkTool& self)
            {
                return self.shell->getGUI()->hasUnsavedWork() ? self.shell->getModel()->getValue(QString::fromLatin1(pdf::PDFDocumentToolSplit::PARAMETER_CUTS)).toString() : QString();
            };
        }
        else if (name == QLatin1String("signature"))
        {
            tool.toolId = QString::fromLatin1(pdf::PDFDocumentToolSignature::TOOL_ID_SIGN);
            tool.title = QStringLiteral("Discard the drawing of the appearance?");
            tool.makeWork = [](WorkTool& self, pdftest::AppToolOwnTabFixture&) { return draw(self, 1); };
            tool.readWork = [](const WorkTool& self)
            {
                const pdf::PDFAppToolGUISignature* gui = self.gui<pdf::PDFAppToolGUISignature>();
                const int count = gui && gui->hasUnsavedWork() ? gui->getDrawingPart()->getElementCount() : 0;
                return count > 0 ? QString::number(count) : QString();
            };
        }
        return tool;
    }

    /// A drawing of \p count rectangles on the first page
    static bool draw(const WorkTool& tool, int count)
    {
        const pdf::PDFAppToolGUISignByHand* signByHand = tool.gui<pdf::PDFAppToolGUISignByHand>();
        const pdf::PDFAppToolGUISignature* signature = tool.gui<pdf::PDFAppToolGUISignature>();
        pdf::PDFAppToolDrawingPart* part = signByHand ? signByHand->getDrawingPart() : (signature ? signature->getDrawingPart() : nullptr);
        if (!part)
        {
            return false;
        }
        std::vector<pdf::PDFPageDrawing::Element> elements;
        for (int i = 0; i < count; ++i)
        {
            pdf::PDFPageDrawing::Element element;
            element.kind = pdf::PDFPageDrawing::Kind::Rectangle;
            element.pageIndex = 0;
            element.rectangle = QRectF(100, 100 + 50 * i, 80, 30);
            elements.push_back(element);
        }
        part->setDrawing(pdf::PDFPageDrawing(elements));
        WorkFixture::settle();
        return part->getElementCount() == count;
    }

    /// The pages in their order with their turns
    static QString readAssembly(const WorkTool& tool)
    {
        const pdf::PDFAppManageToolGUI* gui = tool.gui<pdf::PDFAppManageToolGUI>();
        QStringList pages;
        if (gui && (gui->hasUnsavedWork() || gui->isAssemblyModified()))
        {
            for (const pdf::PDFDocumentAssembly::Item& item : gui->getAssembly().getItems())
            {
                for (const pdf::PDFDocumentAssembly::Page& page : item.pages)
                {
                    pages << QStringLiteral("%1/%2").arg(page.plan.pageIndex).arg(int(page.plan.turn));
                }
            }
        }
        return pages.join(QLatin1Char(' '));
    }

    /// The tools, whose work a leave during a run would lose
    static QStringList names()
    {
#ifndef PDF4QT_NO_SPEECH
        return { QStringLiteral("manage"), QStringLiteral("assembly"), QStringLiteral("prepare"), QStringLiteral("audiobook"), QStringLiteral("insert"), QStringLiteral("signbyhand") };
#else
        return { QStringLiteral("manage"), QStringLiteral("assembly"), QStringLiteral("prepare"), QStringLiteral("insert"), QStringLiteral("signbyhand") };
#endif
    }

    static void addRows(const QStringList& names)
    {
        QTest::addColumn<QString>("name");
        for (const QString& name : names)
        {
            QTest::newRow(qPrintable(name)) << name;
        }
    }
};

class AppToolUnsavedWorkPagesTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanup();

    // The tool runs
    void closeWhileRunning_data();
    void closeWhileRunning();
    void otherRouteWhileRunning_data();
    void otherRouteWhileRunning();
    void quitWhileRunning_data();
    void quitWhileRunning();
    void sessionEndWhileRunning_data();
    void sessionEndWhileRunning();
    void lockWhileRunning_data();
    void lockWhileRunning();
    void saveAllIsNoAnswer_data();
    void saveAllIsNoAnswer();
#ifndef PDF4QT_NO_MCP
    void assistantWhileRunning();
#endif
#ifndef PDF4QT_NO_SPEECH
    void keepWhileWorkerComputes();
#endif
    void assemblySavedByAnswer();
    void assemblyAtSessionEnd();
    void assemblySaveDialogIsOpen();
    void drawingAfterAnswer();

    // Another program changes the file of the document
    void fileChangedByOtherProgram_data();
    void fileChangedByOtherProgram();
    void fileChangedWhileDetecting();
    void changedFileLoadedAfterUndo();
    void changedFileIsNotReplaced_data();
    void changedFileIsNotReplaced();

    // Its result is decided
    void closeWhileResultWaits_data();
    void closeWhileResultWaits();
    void measureExportWaits();

    // Without unsaved work
    void noWorkNoNewQuestion_data();
    void noWorkNoNewQuestion();
    void measureNeverRuns();

    // The detection of Prepare Scanned Pages is a run of its own
    void closeWhileDetecting();
    void detectionWithoutWork();
    void sessionEndWhileDetecting();
    void questionFollowsPages();
    void pagesDetectedAfterAnswer();
    void detectedValuesAreNotAskedAgain();

    // What the tab says
    void dotOfTab_data();
    void dotOfTab();
};

void AppToolUnsavedWorkPagesTest::initTestCase()
{
    QApplication::setStyle(new pdf::PDFWidgetStyle());
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
}

void AppToolUnsavedWorkPagesTest::cleanup()
{
#ifndef PDF4QT_NO_SPEECH
    WorkSynthesizer::s_isHeld.store(false);
    WorkSynthesizer::s_released.release(16);
#endif
    QTRY_VERIFY(!QApplication::activeModalWidget());
    QTRY_COMPARE_WITH_TIMEOUT(QThreadPool::globalInstance()->activeThreadCount(), 0, 60000);
#ifndef PDF4QT_NO_SPEECH
    WorkSynthesizer::s_released.tryAcquire(WorkSynthesizer::s_released.available());
    WorkSynthesizer::s_started.tryAcquire(WorkSynthesizer::s_started.available());
#endif
}

// ------------------------------------------------------------------ the tool runs

void AppToolUnsavedWorkPagesTest::closeWhileRunning_data()
{
    WorkTools::addRows(WorkTools::names() << QStringLiteral("redact"));
}

void AppToolUnsavedWorkPagesTest::closeWhileRunning()
{
    // The run can be made again, the work cannot: the run is stopped and the question names the work. Keep goes back to it
    // and the tool runs again, Discard closes the tab.
    QFETCH(QString, name);
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(name);
    QVERIFY(fixture.openTool(tool));
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    pdftest::NestedEventLoopGuard loopGuard;
    QVERIFY(WorkFixture::run(tool));
    QCOMPARE(fixture.window->requestCloseTab(tool.tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY2(tool.asks(), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
    QVERIFY(tool.keep());
    QVERIFY2(Dialogs::isNothingOpen(), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
    QVERIFY(tool.tab && tool.shell);
    QCOMPARE(tool.shell->getState(), ShellState::Editing);
    QVERIFY(tool.isWorkWhole());
    QVERIFY(tool.shell->getGUI()->isConfirmEnabled());

    // The user, who stays, is told, that the run has not gone on
    const pdf::PDFAppDocumentTab* documentTab = qobject_cast<const pdf::PDFAppDocumentTab*>(tool.tab.data());
    const pdf::PDFAppDocumentStatusBar* statusBar = documentTab ? documentTab->getView()->getStatusBar() : tool.tab->findChild<pdf::PDFAppDocumentStatusBar*>();
    QVERIFY(statusBar);
    QCOMPARE(statusBar->getMessage(), QStringLiteral("The job was stopped. You can start it again."));

    // The second run, its question answered by Discard: no other question about the run or the tool
    QVERIFY(WorkFixture::run(tool));
    QCOMPARE(fixture.window->requestCloseTab(tool.tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(tool.asks());
    QVERIFY(tool.discard());
    if (name == QLatin1String("redact"))
    {
        // The marks are in the document, which is not saved: its own question
        pdf::PDFAppCloseUnsavedDialog* unsaved = WorkFixture::findDialog<pdf::PDFAppCloseUnsavedDialog>();
        QVERIFY(unsaved);
        unsaved->getChoiceButton(pdf::PDFAppDocumentChoice::Discard)->click();
        WorkFixture::settle();
    }
    QVERIFY2(Dialogs::isNothingOpen(), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
    QTRY_VERIFY(!tool.tab);
}

void AppToolUnsavedWorkPagesTest::otherRouteWhileRunning_data()
{
    QStringList names = WorkTools::names() << QStringLiteral("redact");
    names.removeOne(QStringLiteral("assembly"));
    WorkTools::addRows(names);
}

void AppToolUnsavedWorkPagesTest::otherRouteWhileRunning()
{
    // Back to the document, another tool: the same question, Discard ends only the tool
    QFETCH(QString, name);
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(name);
    QVERIFY(fixture.openTool(tool));
    pdf::PDFAppDocumentTab* tab = qobject_cast<pdf::PDFAppDocumentTab*>(tool.tab.data());
    QVERIFY(tab);
    const pdf::PDFAppRoute route = pdf::PDFAppRoutes::document(tab->getDocumentId());
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    QVERIFY(WorkFixture::run(tool));
    fixture.window->getNavigator()->navigate(route, pdf::PDFAppNavigationMode::Push, tab);
    WorkFixture::settle();
    QVERIFY2(tool.asks(), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
    QVERIFY(tool.keep());
    QVERIFY(Dialogs::isNothingOpen());
    QVERIFY(tool.shell);
    QCOMPARE(tool.shell->getState(), ShellState::Editing);
    QVERIFY(tool.isWorkWhole());

    QVERIFY(WorkFixture::run(tool));
    fixture.window->getNavigator()->navigate(route, pdf::PDFAppNavigationMode::Push, tab);
    WorkFixture::settle();
    QVERIFY(tool.asks());
    QVERIFY(tool.discard());
    QVERIFY(Dialogs::isNothingOpen());
    QTRY_VERIFY(!tool.shell);
    QVERIFY(tool.tab);
}

void AppToolUnsavedWorkPagesTest::quitWhileRunning_data()
{
    WorkTools::addRows(WorkTools::names());
}

void AppToolUnsavedWorkPagesTest::quitWhileRunning()
{
    QFETCH(QString, name);
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(name);
    QVERIFY(fixture.openTool(tool));
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    pdftest::NestedEventLoopGuard loopGuard;
    QVERIFY(WorkFixture::run(tool));
    QVERIFY(!fixture.window->close());
    QVERIFY2(tool.asks(), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
    QVERIFY(tool.keep());
    QVERIFY(Dialogs::isNothingOpen());
    QVERIFY(fixture.window->isVisible());
    QVERIFY(tool.shell);
    QCOMPARE(tool.shell->getState(), ShellState::Editing);
    QVERIFY(tool.isWorkWhole());

    QVERIFY(WorkFixture::run(tool));
    QVERIFY(!fixture.window->close());
    QVERIFY(tool.asks());
    QVERIFY(tool.discard());
    QVERIFY(Dialogs::isNothingOpen());
    QTRY_VERIFY(!fixture.window || !fixture.window->isVisible());
}

void AppToolUnsavedWorkPagesTest::sessionEndWhileRunning_data()
{
    WorkTools::addRows(WorkTools::names() << QStringLiteral("redact"));
}

void AppToolUnsavedWorkPagesTest::sessionEndWhileRunning()
{
    // The log off is canceled and the user is asked: a document with the work of its tool stands in the list, an assembly
    // has its own question
    QFETCH(QString, name);
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(name);
    QVERIFY(fixture.openTool(tool));
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    pdftest::NestedEventLoopGuard loopGuard;
    QVERIFY(WorkFixture::run(tool));
    int cancelCount = 0;
    QCOMPARE(WorkFixture::endSession(&cancelCount), Outcome::Canceled);
    QCOMPARE(cancelCount, 1);
    if (tool.isOwnTab)
    {
        QVERIFY2(tool.asks(), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
        QVERIFY(tool.keep());
        QCOMPARE(tool.shell->getState(), ShellState::Editing);
    }
    else
    {
        const pdf::PDFAppQuitUnsavedDialog* list = WorkFixture::findDialog<pdf::PDFAppQuitUnsavedDialog>();
        QVERIFY(list);
        QCOMPARE(list->getList()->getItemCount(), 1);
        QVERIFY(WorkFixture::answerSessionList(pdf::PDFAppDocumentChoice::Cancel));
    }
    QVERIFY2(Dialogs::isNothingOpen(), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
    QVERIFY(tool.isWorkWhole());

    // Asked again, until it is answered; Quit Without Saving is the answer: the next log off goes through
    QCOMPARE(WorkFixture::endSession(), Outcome::Canceled);
    if (tool.isOwnTab)
    {
        QVERIFY(tool.asks());
        QVERIFY(tool.discard());
        QTRY_VERIFY(!tool.tab);
    }
    else
    {
        QVERIFY(WorkFixture::answerSessionList(pdf::PDFAppDocumentChoice::Discard));
    }
    QVERIFY(Dialogs::isNothingOpen());
    QCOMPARE(WorkFixture::endSession(&cancelCount), Outcome::NoChanges);
    QCOMPARE(cancelCount, 0);
}

void AppToolUnsavedWorkPagesTest::lockWhileRunning_data()
{
    // Manage Pages stays open over a locked document (its output This document is Disabled)
    WorkTools::addRows({ QStringLiteral("prepare"), QStringLiteral("insert"), QStringLiteral("signbyhand"), QStringLiteral("redact") });
}

void AppToolUnsavedWorkPagesTest::lockWhileRunning()
{
    // Lock document ends a tool, which changes the pages: its question first, Keep cancels the lock
    QFETCH(QString, name);
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(name);
    QVERIFY(fixture.openTool(tool));
    pdf::PDFAppDocumentTab* tab = qobject_cast<pdf::PDFAppDocumentTab*>(tool.tab.data());
    QVERIFY(tab);
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    QVERIFY(WorkFixture::run(tool));
    tab->executeCommand(pdf::PDFAppCommands::lockDocument());
    WorkFixture::settle();
    QVERIFY2(tool.asks(), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
    QVERIFY(tool.keep());
    QVERIFY(!tab->getDocument()->isLocked());
    QVERIFY(tool.shell);
    QCOMPARE(tool.shell->getState(), ShellState::Editing);
    QVERIFY(tool.isWorkWhole());

    tab->executeCommand(pdf::PDFAppCommands::lockDocument());
    WorkFixture::settle();
    QVERIFY(tool.discard());
    QVERIFY(Dialogs::isNothingOpen());
    QVERIFY(tab->getDocument()->isLocked());
}

void AppToolUnsavedWorkPagesTest::saveAllIsNoAnswer_data()
{
#ifndef PDF4QT_NO_SPEECH
    WorkTools::addRows({ QStringLiteral("manage"), QStringLiteral("prepare"), QStringLiteral("audiobook"), QStringLiteral("signbyhand"), QStringLiteral("rotate"), QStringLiteral("split") });
#else
    WorkTools::addRows({ QStringLiteral("manage"), QStringLiteral("prepare"), QStringLiteral("signbyhand"), QStringLiteral("rotate"), QStringLiteral("split") });
#endif
}

void AppToolUnsavedWorkPagesTest::saveAllIsNoAnswer()
{
    // Save All of the list saves documents, never a drawing, an order of pages, cuts or an edited text: their tool asks then
    QFETCH(QString, name);
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(name);
    QVERIFY(fixture.openTool(tool));
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    QVERIFY(WorkFixture::run(tool));
    QCOMPARE(WorkFixture::endSession(), Outcome::Canceled);
    QVERIFY(WorkFixture::answerSessionList(pdf::PDFAppDocumentChoice::Save));
    QVERIFY2(tool.asks(), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
    QVERIFY(tool.keep());
    QVERIFY(Dialogs::isNothingOpen());
    QCOMPARE(tool.shell->getState(), ShellState::Editing);
    QVERIFY(tool.isWorkWhole());
    QCOMPARE(WorkFixture::endSession(), Outcome::Canceled);
    QVERIFY(WorkFixture::answerSessionList(pdf::PDFAppDocumentChoice::Cancel));
}

#ifndef PDF4QT_NO_MCP
void AppToolUnsavedWorkPagesTest::assistantWhileRunning()
{
    // An assistant never ends a run over the work of the user
    pdftest::AppMcpFixture fixture;
    QVERIFY(fixture.setPermissions(pdf::PDFAppMcpPermission::Allow));
    WorkTool tool = WorkTools::get(QStringLiteral("signbyhand"));
    pdf::PDFAppDocumentTab* tab = fixture.open(AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Plan.pdf"), 2));
    QVERIFY(tab);
    QTRY_VERIFY(tab->getDocument()->isReady());
    fixture.window->getNavigator()->navigate(pdf::PDFAppRoutes::documentTool(tab->getDocumentId(), tool.toolId), pdf::PDFAppNavigationMode::Push, tab);
    WorkFixture::settle();
    tool.tab = tab;
    tool.shell = WorkFixture::getShell(tab);
    QVERIFY(tool.shell && WorkTools::draw(tool, 1));
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    QVERIFY(WorkFixture::run(tool));
    const QJsonObject close({ { QStringLiteral("action"), QStringLiteral("close") }, { QStringLiteral("documentId"), tab->getDocument()->getId() } });
    const QJsonObject navigate({ { QStringLiteral("action"), QStringLiteral("navigate") },
                                 { QStringLiteral("navigate"), QJsonObject({ { QStringLiteral("route"), pdf::PDFAppRoutes::document(tab->getDocumentId()).toString() } }) } });
    for (const auto& [call, reason] : { std::pair(close, QStringLiteral("PDF4QT is working with the document")), std::pair(navigate, QStringLiteral("The user has unsaved work in a tool")) })
    {
        const std::optional<pdf::PDFMcpCallResult> result = fixture.callTool(QStringLiteral("view"), call);
        QVERIFY(result && result->isError);
        QVERIFY2(result->getFirstText().contains(reason), qPrintable(result->getFirstText()));
        QVERIFY(Dialogs::isNothingOpen());
        QVERIFY(tool.shell);
        QCOMPARE(tool.shell->getState(), ShellState::Running);
    }
}
#endif

#ifndef PDF4QT_NO_SPEECH
void AppToolUnsavedWorkPagesTest::keepWhileWorkerComputes()
{
    // The engine of the speech does not see the cancellation yet: the question comes at once, the user goes on editing and
    // the next run ends with its result
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(QStringLiteral("audiobook"));
    QVERIFY(fixture.openTool(tool));
    WorkSynthesizer::s_isHeld.store(true);
    QVERIFY(WorkFixture::run(tool));
    QVERIFY(WorkSynthesizer::s_started.tryAcquire(1, 60000));
    QCOMPARE(fixture.window->requestCloseTab(tool.tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(tool.asks());
    QVERIFY(tool.keep());
    QCOMPARE(tool.shell->getState(), ShellState::Editing);
    QVERIFY(tool.isWorkWhole());
    WorkSynthesizer::s_isHeld.store(false);
    QVERIFY(WorkFixture::run(tool));
    QVERIFY(WorkFixture::waitForState(tool.shell, ShellState::Deciding));
    WorkSynthesizer::s_released.release();
    QVERIFY(tool.shell->getResultDialog());
    QVERIFY(tool.isWorkWhole());
    tool.shell->getResultDialog()->reject();
    WorkFixture::settle();
    QVERIFY(tool.keep());
}
#endif

void AppToolUnsavedWorkPagesTest::assemblySavedByAnswer()
{
    // Save Assembly of the question during a run: the assembly is in its file, the tab closes
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(QStringLiteral("assembly"));
    QVERIFY(fixture.openTool(tool));
    const QString file = fixture.path(QStringLiteral("Saved.pdfasm"));
    pdf::PDFAppPanelFileDialogs::setSaveHandler([file](QWidget*, const QString&, const QString&, const QString&) { return file; });
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    QVERIFY(WorkFixture::run(tool));
    QCOMPARE(fixture.window->requestCloseTab(tool.tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(tool.asks());
    QVERIFY(Dialogs::answer(tool.questionName, QStringLiteral("manageCloseSave")));
    QTRY_VERIFY(!tool.tab);
    pdf::PDFAppPanelFileDialogs::setSaveHandler(pdf::PDFAppPanelFileDialogs::FileHandler());
    QVERIFY(QFileInfo::exists(file));
}

void AppToolUnsavedWorkPagesTest::assemblyAtSessionEnd()
{
    // The assembly is in no file: the log off waits for its question while the user edits it too; saved, it holds nothing
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(QStringLiteral("assembly"));
    QVERIFY(fixture.openTool(tool));
    QCOMPARE(WorkFixture::endSession(), Outcome::Canceled);
    QVERIFY2(tool.asks(), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
    QVERIFY(tool.keep());
    QVERIFY(tool.isWorkWhole());

    pdf::PDFAppManageToolGUI* gui = tool.gui<pdf::PDFAppManageToolGUI>();
    QString error;
    QVERIFY2(gui->saveAssemblyTo(fixture.path(QStringLiteral("Tender.pdfasm")), &error), qPrintable(error));
    WorkFixture::settle();
    QCOMPARE(WorkFixture::endSession(), Outcome::NoChanges);
    QVERIFY(Dialogs::isNothingOpen());
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    QVERIFY(WorkFixture::run(tool));
    QCOMPARE(WorkFixture::endSession(), Outcome::NoChanges);
    QVERIFY(Dialogs::isNothingOpen());
}

void AppToolUnsavedWorkPagesTest::assemblySaveDialogIsOpen()
{
    // Save Assembly As… waits for its file: the close and the quit are refused, the log off is canceled, no second dialog
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(QStringLiteral("assembly"));
    QVERIFY(fixture.openTool(tool));
    tool.gui<pdf::PDFAppManageToolGUI>()->saveAssemblyAs();
    QVERIFY(Dialogs::findFileRequest());
    const QStringList open = Dialogs::describeOpen();
    QCOMPARE(fixture.window->requestCloseTab(tool.tab), pdf::PDFAppLeaveResult::Refused);
    QVERIFY(!fixture.window->close());
    int cancelCount = 0;
    QCOMPARE(WorkFixture::endSession(&cancelCount), Outcome::Canceled);
    QCOMPARE(cancelCount, 1);
    QCOMPARE(Dialogs::describeOpen(), open);
    QVERIFY(Dialogs::cancelFile());
    QVERIFY(Dialogs::isNothingOpen());
    QVERIFY(tool.isWorkWhole());
}

void AppToolUnsavedWorkPagesTest::drawingAfterAnswer()
{
    // The quit: Discard Drawing, then the question of another document; more is drawn meanwhile and the quit is canceled.
    // The answer has not seen the new drawing: the tool stays with it.
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(QStringLiteral("signbyhand"));
    QVERIFY(fixture.openTool(tool));
    WorkTool marks = WorkTools::get(QStringLiteral("redact"));
    QVERIFY(fixture.openTool(marks));
    marks.shell->cancel();
    WorkFixture::settle();
    QVERIFY(marks.discard());
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    QVERIFY(WorkFixture::run(tool));
    QVERIFY(!fixture.window->close());
    QVERIFY(tool.discard());
    QVERIFY(WorkFixture::findDialog<pdf::PDFAppQuitUnsavedDialog>());
    QVERIFY(WorkTools::draw(tool, 2));
    QVERIFY(WorkFixture::answerSessionList(pdf::PDFAppDocumentChoice::Cancel));
    QVERIFY(fixture.window->isVisible());
    QVERIFY(tool.shell);
    QCOMPARE(tool.shell->getState(), ShellState::Editing);
    QCOMPARE(tool.gui<pdf::PDFAppToolGUISignByHand>()->getDrawingPart()->getElementCount(), 2);
}

// ------------------------------------------------------------------ another program changes the file

void AppToolUnsavedWorkPagesTest::fileChangedByOtherProgram_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<bool>("isPasswordNeeded");
#ifndef PDF4QT_NO_SPEECH
    for (const char* name : { "manage", "prepare", "audiobook", "insert", "signbyhand", "measure", "rotate", "split", "signature" })
#else
    for (const char* name : { "manage", "prepare", "insert", "signbyhand", "measure", "rotate", "split", "signature" })
#endif
    {
        QTest::addRow("%s", name) << QString::fromLatin1(name) << false;
        QTest::addRow("%s, password", name) << QString::fromLatin1(name) << true;
    }
}

void AppToolUnsavedWorkPagesTest::fileChangedByOtherProgram()
{
    // The order and the settings of pages belong to the pages they were made on, and a new file with a password closes the
    // tool: the changed file is loaded after the tool is left
    QFETCH(QString, name);
    QFETCH(bool, isPasswordNeeded);
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(name);
    QVERIFY(fixture.openTool(tool));
    const pdf::PDFAppDocumentTab* tab = qobject_cast<pdf::PDFAppDocumentTab*>(tool.tab.data());
    QVERIFY(tab);
    const auto isReloaded = [tab, isPasswordNeeded]()
    {
        const pdf::PDFAppDocument* document = tab->getDocument();
        return isPasswordNeeded ? document->getState() == pdf::PDFAppDocumentState::PasswordRequired
                                : document->isReady() && document->getDocument()->getCatalog()->getPageCount() == 2;
    };
    QVERIFY(tab->getPage()->isDocumentReloadDeferred());
    fixture.writeDocument(QFileInfo(tab->getDocument()->getFilePath()).fileName(), 2, isPasswordNeeded ? QStringLiteral("secret") : QString());
    tool.shell->cancel();
    WorkFixture::settle();
    QVERIFY(tool.isWorkWhole());
    QVERIFY(!isReloaded());
    QVERIFY(tool.discard());
    QTRY_VERIFY_WITH_TIMEOUT(isReloaded(), 30000);
}

void AppToolUnsavedWorkPagesTest::fileChangedWhileDetecting()
{
    // A new version would end the detection
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(QStringLiteral("prepare"));
    tool.makeWork = [](WorkTool&, pdftest::AppToolOwnTabFixture&) { return true; };
    tool.readWork = [](const WorkTool&) { return QStringLiteral("none"); };
    QVERIFY(fixture.openTool(tool));
    QVERIFY(!tool.tab->getPage()->isDocumentReloadDeferred());
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    pdf::PDFAppToolGUIPrepareScans* gui = tool.gui<pdf::PDFAppToolGUIPrepareScans>();
    QVERIFY(gui->startDetection({ 0, 1, 2 }).isDone());
    QVERIFY(tool.tab->getPage()->isDocumentReloadDeferred());
}

void AppToolUnsavedWorkPagesTest::changedFileLoadedAfterUndo()
{
    // The work is taken back in the tool: the waiting file is loaded, the tool stays open over it
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(QStringLiteral("manage"));
    QVERIFY(fixture.openTool(tool));
    const pdf::PDFAppDocumentTab* tab = qobject_cast<pdf::PDFAppDocumentTab*>(tool.tab.data());
    pdf::PDFAppAutoRefresh* refresh = pdf::PDFAppDocumentFileCommandHandler::find(tab)->getAutoRefresh();
    fixture.writeDocument(QFileInfo(tab->getDocument()->getFilePath()).fileName(), 2);
    refresh->checkNow();
    QVERIFY(!refresh->isChecking());
    QCOMPARE(tab->getDocument()->getPageCount(), pdf::PDFInteger(3));
    tool.shell->getModel()->undo();
    WorkFixture::settle();
    QVERIFY(!tool.shell->getGUI()->hasUnsavedWork());
    QTRY_COMPARE_WITH_TIMEOUT(tab->getDocument()->getPageCount(), pdf::PDFInteger(2), 30000 * WorkFixture::getTimeoutFactor());
    QVERIFY(tool.shell);
    QCOMPARE(tool.shell->getState(), ShellState::Editing);
    QVERIFY(!tool.shell->getGUI()->hasUnsavedWork());
    QVERIFY(Dialogs::isNothingOpen());
}

void AppToolUnsavedWorkPagesTest::changedFileIsNotReplaced_data()
{
    QTest::addColumn<QString>("way");
    for (const char* way : { "keep", "save", "overwrite" })
    {
        QTest::newRow(way) << QString::fromLatin1(way);
    }
}

void AppToolUnsavedWorkPagesTest::changedFileIsNotReplaced()
{
    // Another program has written the file, while the arrangement of the pages waits in the tool: neither Save of the
    // document, which has another change, nor Overwrite of the result replaces the newer file without the question about
    // it; the result kept in the tab brings the question too
    QFETCH(QString, way);
    using Choice = pdf::PDFAppToolResultDialog::Choice;
    const int timeout = 30000 * WorkFixture::getTimeoutFactor();
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(QStringLiteral("manage"));
    QVERIFY(fixture.openTool(tool));
    pdf::PDFAppDocumentTab* tab = qobject_cast<pdf::PDFAppDocumentTab*>(tool.tab.data());
    if (way == QLatin1String("save"))
    {
        // An assistant changes the document under the open tool (the user cannot)
        pdf::PDFAppDocument* document = tab->getDocument();
        pdf::PDFDocumentBuilder builder(document->getDocument().data());
        builder.setDocumentTitle(QStringLiteral("Changed"));
        const pdf::PDFDocumentPointer changed(new pdf::PDFDocument(builder.build()));
        QVERIFY(document->commit(pdf::PDFModifiedDocument(changed, nullptr, pdf::PDFModifiedDocument::None), QStringLiteral("Title"), document->getVersion(), pdf::PDFAppChangeSource::Mcp));
        WorkFixture::settle();
        QVERIFY(document->isModified());
        QVERIFY(tool.isWorkWhole());
    }
    const QString filePath = tab->getDocument()->getFilePath();
    const auto readFile = [filePath]()
    {
        QFile file(filePath);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    fixture.writeDocument(QFileInfo(filePath).fileName(), 2);
    const QByteArray newerFile = readFile();
    QVERIFY(!newerFile.isEmpty());
    pdf::PDFAppDocumentFileCommandHandler* handler = pdf::PDFAppDocumentFileCommandHandler::find(tab);
    pdf::PDFAppAutoRefresh* refresh = handler->getAutoRefresh();
    refresh->checkNow();
    QVERIFY(!refresh->isChecking() && !refresh->getDialog());

    if (way == QLatin1String("save"))
    {
        QSignalSpy saveSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
        tab->executeCommand(pdf::PDFAppCommands::save());
        QTRY_COMPARE_WITH_TIMEOUT(saveSpy.count(), 1, timeout);
        QVERIFY(readFile() == newerFile);
        QVERIFY(!saveSpy.at(0).at(0).toBool());
    }
    else
    {
        tool.shell->confirm();
        QVERIFY(WorkFixture::waitForState(tool.shell, ShellState::Deciding));
        QPointer<pdf::PDFAppToolResultDialog> dialog = tool.shell->getResultDialog();
        QVERIFY(dialog);
        if (way == QLatin1String("overwrite"))
        {
            dialog->selectChoice(Choice::Overwrite);
            QCOMPARE(dialog->getSelectedChoice(), Choice::Overwrite);
            dialog->confirm();
            QTRY_VERIFY_WITH_TIMEOUT(!dialog || !dialog->isWriting(), timeout);
            WorkFixture::settle();
            QVERIFY(readFile() == newerFile);
            QVERIFY(dialog && dialog->isVisible());
            QVERIFY(tool.isWorkWhole());
        }
        dialog->selectChoice(Choice::Keep);
        dialog->confirm();
        QTRY_VERIFY_WITH_TIMEOUT(!tool.shell, timeout);
    }

    // The usual question of a changed file; after Keep My Version the next Save replaces it
    QTRY_VERIFY_WITH_TIMEOUT(refresh->getDialog(), timeout);
    QVERIFY(readFile() == newerFile);
    refresh->getDialog()->findChild<QPushButton*>(QStringLiteral("keepButton"))->click();
    WorkFixture::settle();
    QCOMPARE(tool.isWorkWhole(), way == QLatin1String("save"));

    // Also while another check of the same file waits
    refresh->checkNow();
    QVERIFY(refresh->isCheckWaiting());
    QSignalSpy saveSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    tab->executeCommand(pdf::PDFAppCommands::save());
    QTRY_COMPARE_WITH_TIMEOUT(saveSpy.count(), 1, timeout);
    QVERIFY(saveSpy.at(0).at(0).toBool());
    QVERIFY(readFile() != newerFile);
}

// ------------------------------------------------------------------ the result is decided

void AppToolUnsavedWorkPagesTest::closeWhileResultWaits_data()
{
    WorkTools::addRows(WorkTools::names() << QStringLiteral("redact"));
}

void AppToolUnsavedWorkPagesTest::closeWhileResultWaits()
{
    // The result is in no file yet: nothing closes under its dialog, the log off is canceled
    QFETCH(QString, name);
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(name);
    QVERIFY(fixture.openTool(tool));
    tool.shell->confirm();
    QVERIFY(WorkFixture::waitForState(tool.shell, ShellState::Deciding));
    QPointer<pdf::PDFAppToolResultDialog> result = tool.shell->getResultDialog();
    QVERIFY(result);
    QCOMPARE(fixture.window->requestCloseTab(tool.tab), pdf::PDFAppLeaveResult::Refused);
    QVERIFY(!fixture.window->close());
    int cancelCount = 0;
    QCOMPARE(WorkFixture::endSession(&cancelCount), Outcome::Canceled);
    QCOMPARE(cancelCount, 1);
    if (!tool.isOwnTab)
    {
        QVERIFY(WorkFixture::answerSessionList(pdf::PDFAppDocumentChoice::Cancel));
    }
    QVERIFY(fixture.window->isVisible());
    QVERIFY(tool.tab && tool.shell && result);
    QVERIFY(result->isVisible());
    QCOMPARE(tool.shell->getState(), ShellState::Deciding);
    QVERIFY(tool.isWorkWhole());
}

void AppToolUnsavedWorkPagesTest::measureExportWaits()
{
    // The dialog of Export CSV is open over the temporary measurements
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(QStringLiteral("measure"));
    QVERIFY(fixture.openTool(tool));
    QVERIFY(tool.gui<pdf::PDFAppToolGUIMeasure>()->exportCsv());
    QCOMPARE(tool.shell->getState(), ShellState::Deciding);
    QCOMPARE(fixture.window->requestCloseTab(tool.tab), pdf::PDFAppLeaveResult::Refused);
    QVERIFY(!fixture.window->close());
    QCOMPARE(WorkFixture::endSession(), Outcome::Canceled);
    QVERIFY(WorkFixture::answerSessionList(pdf::PDFAppDocumentChoice::Cancel));
    QVERIFY(tool.shell->getResultDialog());
    QVERIFY(tool.isWorkWhole());
}

// ------------------------------------------------------------------ without unsaved work

void AppToolUnsavedWorkPagesTest::noWorkNoNewQuestion_data()
{
#ifndef PDF4QT_NO_SPEECH
    WorkTools::addRows({ QStringLiteral("assembly"), QStringLiteral("audiobook") });
#else
    WorkTools::addRows({ QStringLiteral("assembly") });
#endif
}

void AppToolUnsavedWorkPagesTest::noWorkNoNewQuestion()
{
    // A run without unsaved work of the user (a saved assembly, a text stream as it was read): the question of the run as
    // before, nothing at the log off
    QFETCH(QString, name);
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(name);
    QVERIFY(fixture.openTool(tool));
    if (tool.isOwnTab)
    {
        QString error;
        QVERIFY2(tool.gui<pdf::PDFAppManageToolGUI>()->saveAssemblyTo(fixture.path(QStringLiteral("Tender.pdfasm")), &error), qPrintable(error));
    }
    else
    {
        tool.shell->getModel()->undo();
    }
    WorkFixture::settle();
    QVERIFY(!tool.shell->getGUI()->hasUnsavedWork());
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    QVERIFY(WorkFixture::run(tool));
    QCOMPARE(WorkFixture::endSession(), Outcome::NoChanges);
    QVERIFY(Dialogs::isNothingOpen());
    QCOMPARE(tool.shell->getState(), ShellState::Running);
    QCOMPARE(fixture.window->requestCloseTab(tool.tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(!tool.question());
    QDialog* running = Dialogs::findOpenDialog();
    QVERIFY(running);
    running->reject();
    WorkFixture::settle();
    QVERIFY(tool.shell);
    QCOMPARE(tool.shell->getState(), ShellState::Running);
}

void AppToolUnsavedWorkPagesTest::measureNeverRuns()
{
    // Save as Annotations is a change of the document, never a run: no leave comes during one
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(QStringLiteral("measure"));
    QVERIFY(fixture.openTool(tool));
    QSignalSpy stateSpy(tool.shell.data(), &pdf::PDFDocumentToolShell::stateChanged);
    tool.shell->confirm();
    WorkFixture::settle();
    QCOMPARE(stateSpy.count(), 0);
    QCOMPARE(tool.shell->getState(), ShellState::Editing);
    QVERIFY(tool.gui<pdf::PDFAppToolGUIMeasure>()->getMeasurements().empty());
    QVERIFY(qobject_cast<pdf::PDFAppDocumentTab*>(tool.tab.data())->getDocument()->isModified());
}

// ------------------------------------------------------------------ the detection of Prepare Scanned Pages

void AppToolUnsavedWorkPagesTest::closeWhileDetecting()
{
    // The question about the settings; Keep lets the detection go on, Discard ends it with the tool
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(QStringLiteral("prepare"));
    QVERIFY(fixture.openTool(tool));
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    QPointer<pdf::PDFAppToolGUIPrepareScans> gui = tool.gui<pdf::PDFAppToolGUIPrepareScans>();
    QVERIFY(gui->startDetection({ 1, 2 }).isDone());
    QVERIFY(gui->isOwnRunActive());
    QCOMPARE(fixture.window->requestCloseTab(tool.tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(tool.asks());
    QVERIFY(tool.keep());
    QVERIFY(gui && gui->isOwnRunActive());
    QVERIFY(tool.isWorkWhole());
    QCOMPARE(WorkFixture::endSession(), Outcome::Canceled);
    QVERIFY(WorkFixture::answerSessionList(pdf::PDFAppDocumentChoice::Cancel));
    QVERIFY(gui && gui->isOwnRunActive());
    QCOMPARE(fixture.window->requestCloseTab(tool.tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(tool.discard());
    QVERIFY2(Dialogs::isNothingOpen(), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
    QTRY_VERIFY(!tool.tab);
}

void AppToolUnsavedWorkPagesTest::detectionWithoutWork()
{
    // Nothing is detected and set yet: nothing is asked
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(QStringLiteral("prepare"));
    tool.makeWork = [](WorkTool&, pdftest::AppToolOwnTabFixture&) { return true; };
    tool.readWork = [](const WorkTool&) { return QStringLiteral("none"); };
    QVERIFY(fixture.openTool(tool));
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    pdf::PDFAppToolGUIPrepareScans* gui = tool.gui<pdf::PDFAppToolGUIPrepareScans>();
    QVERIFY(gui->startDetection({ 0, 1, 2 }).isDone());
    QVERIFY(gui->isOwnRunActive());
    QCOMPARE(WorkFixture::endSession(), Outcome::NoChanges);
    fixture.window->requestCloseTab(tool.tab);
    QVERIFY2(Dialogs::isNothingOpen(), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
    QTRY_VERIFY(!tool.tab);
}

void AppToolUnsavedWorkPagesTest::sessionEndWhileDetecting()
{
    // Quit Without Saving gives up the detection too: its end is no new work, the next log off goes through
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(QStringLiteral("prepare"));
    QVERIFY(fixture.openTool(tool));
    QPointer<pdf::PDFAppToolGUIPrepareScans> gui = tool.gui<pdf::PDFAppToolGUIPrepareScans>();
    {
        pdftest::TestRunGate gate;
        QVERIFY(gate.isClosed());
        QVERIFY(gui->startDetection({ 1, 2 }).isDone());
        QCOMPARE(WorkFixture::endSession(), Outcome::Canceled);
        QVERIFY(WorkFixture::answerSessionList(pdf::PDFAppDocumentChoice::Discard));
        QCOMPARE(WorkFixture::endSession(), Outcome::NoChanges);
    }
    QTRY_VERIFY_WITH_TIMEOUT(gui && !gui->isOwnRunActive(), 30000 * WorkFixture::getTimeoutFactor());
    WorkFixture::settle();
    QVERIFY(gui && gui->hasUnsavedWork());
    QCOMPARE(WorkFixture::endSession(), Outcome::NoChanges);

    // The settings changed later are asked about
    pdf::PDFScanPreparationSession* session = gui->getSession();
    QVERIFY(session->setPageSettings(1, session->getPageSettings(0)).isDone());
    WorkFixture::settle();
    QCOMPARE(WorkFixture::endSession(), Outcome::Canceled);
    QVERIFY(WorkFixture::answerSessionList(pdf::PDFAppDocumentChoice::Cancel));
}

void AppToolUnsavedWorkPagesTest::questionFollowsPages()
{
    // The detection changes a further page while the question is open: the question says the number of now
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(QStringLiteral("prepare"));
    QVERIFY(fixture.openTool(tool));
    QCOMPARE(fixture.window->requestCloseTab(tool.tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(tool.asks());
    pdf::PDFScanPreparationSession* session = tool.gui<pdf::PDFAppToolGUIPrepareScans>()->getSession();
    QVERIFY(session->setPageSettings(1, session->getPageSettings(0)).isDone());
    WorkFixture::settle();
    tool.title = QStringLiteral("Discard the settings of 2 changed pages?");
    QVERIFY(tool.asks());
    QVERIFY(tool.keep());
}

void AppToolUnsavedWorkPagesTest::pagesDetectedAfterAnswer()
{
    // The quit: the settings of one page are discarded; the settings of a second page are made by hand, while the question
    // of another tool is open. The end of the quit stops the detection and asks about what no answer has seen.
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(QStringLiteral("prepare"));
    QVERIFY(fixture.openTool(tool));
    WorkTool drawing = WorkTools::get(QStringLiteral("signbyhand"));
    QVERIFY(fixture.openTool(drawing));
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    QPointer<pdf::PDFAppToolGUIPrepareScans> gui = tool.gui<pdf::PDFAppToolGUIPrepareScans>();
    QVERIFY(gui->startDetection({ 1, 2 }).isDone());
    QVERIFY(!fixture.window->close());
    QVERIFY(tool.asks());
    QVERIFY(tool.discard());
    QVERIFY(drawing.asks());
    QVERIFY(gui && gui->isOwnRunActive());
    pdf::PDFScanPreparationSession* session = gui->getSession();
    QVERIFY(session->setPageSettings(1, session->getPageSettings(0)).isDone());
    QVERIFY(drawing.discard());
    tool.title = QStringLiteral("Discard the settings of 2 changed pages?");
    QVERIFY2(tool.asks(), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
    QVERIFY(tool.keep());
    QVERIFY(Dialogs::isNothingOpen());
    QVERIFY(fixture.window->isVisible());
    QVERIFY(gui && gui->hasUnsavedWork());
    QVERIFY(tool.shell);
    QCOMPARE(tool.shell->getState(), ShellState::Editing);
}

void AppToolUnsavedWorkPagesTest::detectedValuesAreNotAskedAgain()
{
    // Owner 2026-12-26: the settings are discarded and the detection changes further pages, while the question of another
    // tool is open: its values are no work of the user, the answer holds and the window closes
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(QStringLiteral("prepare"));
    QVERIFY(fixture.openTool(tool));
    WorkTool drawing = WorkTools::get(QStringLiteral("signbyhand"));
    QVERIFY(fixture.openTool(drawing));
    pdftest::TestRunGate gate;
    QVERIFY(gate.isClosed());
    QPointer<pdf::PDFAppToolGUIPrepareScans> gui = tool.gui<pdf::PDFAppToolGUIPrepareScans>();
    pdf::PDFScanPreparationSession* session = gui->getSession();
    pdf::PDFScanPreparationDefaults defaults = session->getDefaults();
    defaults.cropMode = pdf::PDFScanPreparationPageSettings::CropMode::Automatic;
    QVERIFY(session->setDefaults(defaults).isDone());
    QCOMPARE(session->getForecast().changedPages, 1);
    QVERIFY(gui->startDetection({ 1, 2 }).isDone());
    QVERIFY(!fixture.window->close());
    QVERIFY(tool.asks());
    QVERIFY(tool.discard());
    QVERIFY(drawing.asks());

    // The detection finds the content of the pages: the automatic crop changes them
    gate.open();
    QVERIFY(WorkFixture::waitFor([session]() { return session->getForecast().changedPages > 1; }));
    QVERIFY(gui && gui->hasUnsavedWork());

    QPointer<pdf::PDFAppMainWindow> window = fixture.window;
    QVERIFY(drawing.discard());
    QVERIFY2(Dialogs::isNothingOpen(), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
    QTRY_VERIFY(!window || !window->isVisible());
}

// ------------------------------------------------------------------ what the tab says

void AppToolUnsavedWorkPagesTest::dotOfTab_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<bool>("isDot");
#ifndef PDF4QT_NO_SPEECH
    for (const char* name : { "manage", "prepare", "audiobook", "signbyhand", "redact", "rotate", "split", "signature" })
#else
    for (const char* name : { "manage", "prepare", "signbyhand", "redact", "rotate", "split", "signature" })
#endif
    {
        QTest::newRow(name) << QString::fromLatin1(name) << true;
    }

    // The files of the sources are on the disk; the measurements are temporary by their name (owner 2026-11-20)
    for (const char* name : { "insert", "measure" })
    {
        QTest::newRow(name) << QString::fromLatin1(name) << false;
    }
}

void AppToolUnsavedWorkPagesTest::dotOfTab()
{
    // The dot of unsaved work comes with the work, stays during the run and after it is stopped, and goes with the tool
    QFETCH(QString, name);
    QFETCH(bool, isDot);
    WorkFixture fixture;
    WorkTool tool = WorkTools::get(name);
    pdf::PDFDocumentTabBar* tabBar = fixture.window->getTabBar();
    const auto makeWork = tool.makeWork;
    bool isDotBefore = true;
    tool.makeWork = [&](WorkTool& self, pdftest::AppToolOwnTabFixture& ownFixture)
    {
        isDotBefore = tabBar->isTabUnsaved(tabBar->currentIndex());
        return makeWork(self, ownFixture);
    };
    QVERIFY(fixture.openTool(tool));
    const int index = tabBar->currentIndex();
    QVERIFY(!isDotBefore);
    QCOMPARE(tabBar->isTabUnsaved(index), isDot);
    if (name != QLatin1String("measure") && name != QLatin1String("signature"))
    {
        // Measure never runs, a signature needs a certificate
        pdftest::TestRunGate gate;
        QVERIFY(gate.isClosed());
        QVERIFY(WorkFixture::run(tool));
        QCOMPARE(tabBar->isTabUnsaved(index), isDot);
        tool.shell->stop();
        WorkFixture::settle();
        QCOMPARE(tabBar->isTabUnsaved(index), isDot);
    }
    tool.shell->cancel();
    WorkFixture::settle();
    QVERIFY(tool.discard());
    QTRY_VERIFY(!tool.shell);

    // The marks stay in the document, which is not saved
    QCOMPARE(tabBar->isTabUnsaved(index), name == QLatin1String("redact"));
}

QTEST_MAIN(AppToolUnsavedWorkPagesTest)

#include "tst_apptoolunsavedworkpagestest.moc"
