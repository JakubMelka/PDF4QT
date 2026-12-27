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

// The lifetime scenarios of Recognize Text, stage O1: the page of the tool - a row of
// the page list chosen (its relay, the follow of the view), the tabs of the right panel (as
// stage O3 will have them: built, a result on a page), the menu of a page row (a contribution of the test: no stage of
// O1 has an item), the tool unregistered and registered again while it is open, and a job of the test engine started
// for the run of the tool. The test deletes the victims of every step from every signal, so each state is also left with
// the page, the shell, the tab or the window closed under it. No model is read: the model folders of the runtime are
// folders of the fixture.

#include "apptoolpageslifetime.h"
#include "testocrengine.h"

#include "appdocumentfixture.h"
#include "pdfappcommand.h"
#include "pdfappcontext.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfappocrcanvas.h"
#include "pdfappocrcompressionpreview.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrexport.h"
#include "pdfappocrexportdialog.h"
#include "pdfappocroutputsection.h"
#include "pdfappocrpagesettings.h"
#include "pdfappocrperspective.h"
#include "pdfappocrproject.h"
#include "pdfappocrregionpanel.h"
#include "pdfappocrregions.h"
#include "pdfappocrsettingsbinder.h"
#include "pdfocrcanvasimages.h"
#include "pdfocrregionedits.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrfind.h"
#include "pdfappocrpagedelegate.h"
#include "pdfappocrpagelist.h"
#include "pdfappocrpageselection.h"
#include "pdfappocrpanel.h"
#include "pdfappocrprofilemenu.h"
#include "pdfappocrremovelayer.h"
#include "pdfappocrrerun.h"
#include "pdfappocrresultcard.h"
#include "pdfappocrreviewcommands.h"
#include "pdfappocrreviewfield.h"
#include "pdfappocrreviewpart.h"
#include "pdfappocrtoolbar.h"
#include "pdfappocrviewmenu.h"
#include "pdfappocrwords.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolundotarget.h"
#include "pdfmessagebox.h"
#include "pdfocrrerun.h"
#include "pdfocrreviewcursor.h"
#include "pdfocrsession.h"
#include "pdfconstants.h"
#include "pdfdocumentbuilder.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrenvironment.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrproject.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfapptoolpanelpopup.h"
#include "pdfapptoolresultdialog.h"
#include "pdfapptooltoolbar.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttoolshell.h"
#include "pdfsettingdefinitions.h"
#include "pdfsidetabrow.h"

#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool_ocr.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrengine.h"
#include "pdfocrpagepass.h"
#include "pdfocrrun.h"
#include "pdfocrruntime.h"

#include "pdffluentwidgets.h"

#include <QAbstractButton>
#include <QAccessible>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QMenu>
#include <QScopeGuard>
#include <QPainter>
#include <QPushButton>
#include <QThread>
#include <QToolButton>
#include <QTranslator>
#include <QtTest>

#include <algorithm>
#include <atomic>
#include <iterator>

/// A group of the menu of a page row of the test: one item, connected to nothing
class OcrLifetimeMenu : public pdf::PDFAppOcrMenuContribution
{
public:
    virtual int getOrder() const override { return 100; }

    virtual int populate(QMenu* menu, pdf::PDFAppOcrWorkspace* workspace, const pdf::PDFAppOcrMenuTarget& target) const override
    {
        Q_UNUSED(workspace);
        menu->addAction(QStringLiteral("Lifetime item of page %1").arg(target.pageIndex + 1));
        return 1;
    }
};

/// A translator that is not empty and translates nothing: its installation is a change of the language (the shell builds
/// the right panel again), the texts stay English
class OcrLifetimeTranslator : public QTranslator
{
public:
    virtual bool isEmpty() const override { return false; }

    virtual QString translate(const char* context, const char* sourceText, const char* disambiguation, int n) const override
    {
        Q_UNUSED(context);
        Q_UNUSED(sourceText);
        Q_UNUSED(disambiguation);
        Q_UNUSED(n);
        return QString();
    }
};

/// Helpers of the scenarios of Recognize Text
class OcrLifetimeHelper
{
public:
    OcrLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;
    using GUI = pdf::PDFAppToolGUIOcr;

    static GUI* gui(const ToolPagesLifetimeRun& run)
    {
        pdf::PDFDocumentToolShell* shell = Steps::shell(run);
        return shell ? qobject_cast<GUI*>(shell->getGUI()) : nullptr;
    }

    /// The registration of the tools of the recognition (the application registers them once, stage O7; the listeners of
    /// the registry react to a change as to any other tool)
    static bool setRegistered(bool isRegistered)
    {
        pdf::PDFAppToolGUIOcr::registerOcrTools(isRegistered);
        return pdf::PDFAppToolGUIOcr::isOcrToolRegistered() == isRegistered;
    }

    /// The model folders of the fixture (through the runtime, before the tool reads them), the test engine, the
    /// contribution of the test, then the tool
    static bool openTool(ToolPagesLifetimeRun& run)
    {
        pdf::PDFOCRRuntime* runtime = run.fixture && run.fixture->context ? run.fixture->context->getOcrRuntime() : nullptr;
        if (!runtime || runtime->setModelDirectories(run.fixture->path(QStringLiteral("ocr-models-user")), run.fixture->path(QStringLiteral("ocr-models-built-in"))) != pdf::PDFOCRRuntimeRefusal::None)
        {
            return false;
        }

        static const std::shared_ptr<pdftest::TestOcrEngineFactory> engine = std::make_shared<pdftest::TestOcrEngineFactory>();
        pdf::PDFOCREngineRegistry::getInstance()->registerFactory(engine);

        if (!setRegistered(true))
        {
            return false;
        }

        // The parts fill the registry once per process: the item of the test is added once
        bool hasItem = false;
        for (const std::shared_ptr<const pdf::PDFAppOcrMenuContribution>& contribution : pdf::PDFAppOcrContributions::getMenu(pdf::PDFAppOcrMenuPoint::PageRow))
        {
            hasItem = hasItem || dynamic_cast<const OcrLifetimeMenu*>(contribution.get()) != nullptr;
        }
        if (!hasItem)
        {
            pdf::PDFAppOcrContributions::addMenu(pdf::PDFAppOcrMenuPoint::PageRow, std::make_shared<OcrLifetimeMenu>());
        }
        if (!Steps::openTool(run))
        {
            return false;
        }

        // The page pass of the tool (stage O2) ends inside of this step: its signals never mix with a later step
        GUI* current = gui(run);
        QPointer<pdf::PDFAppOcrWorkspace> workspace = current ? current->getWorkspace() : nullptr;
        Steps::wait(run, [workspace]() { return !workspace || workspace->isShutDown() || (workspace->getState()->getPageAnalyses().size() == size_t(workspace->getState()->getPageCount()) && !workspace->getPagePass()->isRunning()); });
        Steps::settle();
        return true;
    }

    /// The point of a row of the page list (the viewport of its view)
    static QPoint getRowPoint(GUI* current, int row)
    {
        pdf::PDFAppOcrPageListPart* list = current ? current->getPageListPart() : nullptr;
        return list ? list->getView()->visualRect(list->getModel()->index(row, 0)).center() : QPoint();
    }

    /// A click of the mouse, whose press may delete the widget (no release then)
    static bool clickAt(QWidget* widget, const QPoint& point)
    {
        if (!widget)
        {
            return false;
        }
        QPointer<QWidget> guard(widget);
        QTest::mousePress(widget, Qt::LeftButton, Qt::NoModifier, point);
        if (guard)
        {
            QTest::mouseRelease(widget, Qt::LeftButton, Qt::NoModifier, point);
        }
        Steps::settle();
        return true;
    }

    /// A row of the page list chosen by the mouse
    static bool chooseRow(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        pdf::PDFAppOcrPageListPart* list = current ? current->getPageListPart() : nullptr;
        return list && clickAt(list->getView()->viewport(), getRowPoint(current, 1));
    }

    /// The tabs of the right panel as stage O3 has them: built, and a result on the first page enables them; the
    /// result goes again after the clicks
    static bool chooseTabs(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        if (!current || !current->getWorkspace() || !current->getPanelPart())
        {
            return false;
        }

        pdf::PDFAppOcrFeatures::setBuilt(pdf::PDFAppOcrFeature::ReviewTab, true);
        pdf::PDFAppOcrFeatures::setBuilt(pdf::PDFAppOcrFeature::FindTab, true);
        pdf::PDFOCRDocumentState* state = current->getWorkspace()->getState();
        pdf::PDFOCRPageResult result;
        result.pageIndex = 0;
        result.state = pdf::PDFOCRPageState::Done;
        result.pageFingerprint = QByteArrayLiteral("lifetime");
        state->setPageResult(state->getRevision(), result);
        Steps::settle();

        for (const int tab : { int(pdf::PDFAppOcrPanelPart::TabReview), int(pdf::PDFAppOcrPanelPart::TabFind), int(pdf::PDFAppOcrPanelPart::TabSettings) })
        {
            current = gui(run);
            pdf::PDFSideTabRow* tabRow = current && current->getPanelPart() ? current->getPanelPart()->getTabRow() : nullptr;
            if (!tabRow)
            {
                return true;
            }
            Steps::click(tabRow->getTabButton(tab));
        }

        current = gui(run);
        if (current && current->getWorkspace())
        {
            current->getWorkspace()->getState()->getSession()->clearPageResult(0);
            Steps::settle();
        }
        return true;
    }

    /// The menu of a page row: opened by the view of the list, closed by Escape
    static bool openRowMenu(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        pdf::PDFAppOcrPageListPart* list = current ? current->getPageListPart() : nullptr;
        if (!list)
        {
            return false;
        }

        const QPoint point = getRowPoint(current, 0);
        Q_EMIT list->getView()->customContextMenuRequested(point);
        Steps::settle();

        current = gui(run);
        QMenu* menu = current && current->getWorkspace() ? current->getWorkspace()->getMenu() : nullptr;
        if (menu)
        {
            Steps::key(menu, Qt::Key_Escape);
        }
        return true;
    }

    /// The tool unregistered while it is open (it stays open), then registered again - always both
    static bool switchRegistration(ToolPagesLifetimeRun& run)
    {
        // The reactions of the application on each switch are queued: the step waits for them, so that every run of the
        // sweep records the same emissions inside of the step (as the scenarios ocrbatch and preparescans do)
        Q_UNUSED(run);
        const bool isOff = setRegistered(false);
        Steps::settle();
        const bool isOn = setRegistered(true);
        Steps::settle();
        return isOff && isOn;
    }

    /// A job of the test engine started for the run of the tool, as the run of stage O2 will; the step waits for its end
    static bool runJob(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        pdf::PDFAppOcrWorkspace* workspace = current ? current->getWorkspace() : nullptr;
        pdf::PDFOCRRuntime* runtime = workspace ? workspace->getRuntime() : nullptr;
        if (!runtime || !workspace->getState()->getEnvironment())
        {
            return false;
        }

        pdf::PDFOCRJobDescription description;
        description.configuration.engineId = QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER);
        description.configuration.languages = { QStringLiteral("eng") };
        description.configuration.workerCount = 1;
        description.configuration.detectBlankPages = false;
        description.models.dataPath = QStringLiteral("/none");
        description.models.languages = { QStringLiteral("eng") };
        for (const pdf::PDFInteger pageIndex : { pdf::PDFInteger(0), pdf::PDFInteger(1) })
        {
            pdf::PDFOCRPageTask task;
            task.pageIndex = pageIndex;
            task.configuration = description.configuration;
            task.generation = 1;
            description.pages.push_back(task);
        }

        QPointer<pdf::PDFOCRRuntimeJob> job = runtime->startJob(workspace->getState()->getEnvironment(), description, workspace->getRun(), nullptr);
        if (!job)
        {
            return false;
        }
        return Steps::wait(run, [job]() { return job.isNull(); });
    }

    // ------------------------------------------------------------------ stage O2: the whole path

    /// The gate of the engine of the scenarios of the path: a page stays in the engine while it is closed and the
    /// job is not stopped (bounded: 10 s)
    static std::atomic<bool>& gate()
    {
        static std::atomic<bool> isOpen = { true };
        return isOpen;
    }

    static std::atomic<int>& entered()
    {
        static std::atomic<int> count = { 0 };
        return count;
    }

    /// A scanned document of three pages (one image each, no text): the pages the planner recognizes
    static pdf::PDFAppDocumentTab* openScan(pdftest::AppToolShellFixture& fixture)
    {
        pdf::PDFDocumentBuilder builder;
        for (int i = 0; i < 3; ++i)
        {
            const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 400));
            pdf::PDFPageContentStreamBuilder content(&builder);
            QPainter* painter = content.begin(page);
            if (!painter)
            {
                return nullptr;
            }
            QImage image(150, 200, QImage::Format_RGB32);
            image.fill(QColor(240, 240, 240));
            for (int y = 30 + 10 * i; y < 50 + 10 * i; ++y)
            {
                for (int x = 20; x < 120; ++x)
                {
                    image.setPixel(x, y, qRgb(20, 20, 20));
                }
            }
            painter->drawImage(QRectF(0, 0, 300, 400), image);
            content.end(painter);
        }
        pdf::PDFDocument document = builder.build();
        const QString filePath = QDir(fixture.folder()).absoluteFilePath(QStringLiteral("LifetimeScan.pdf"));
        if (!pdftest::AppDocumentSamples::write(document, filePath))
        {
            return nullptr;
        }
        pdf::PDFAppDocumentTab* tab = fixture.open(filePath);
        if (!tab || !pdftest::AppToolShellFixture::waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }))
        {
            return nullptr;
        }
        return tab;
    }

    /// The tool, its session on the test engine (no model) with the gated handler
    static bool openRunTool(ToolPagesLifetimeRun& run)
    {
        if (!openTool(run))
        {
            return false;
        }

        static const std::shared_ptr<pdftest::TestOcrEngineFactory> engine = std::make_shared<pdftest::TestOcrEngineFactory>();
        engine->setRecognitionDelay(0);
        engine->setHandler([](const pdf::PDFOCRRecognitionInput& input, const pdf::PDFOperationControl* control)
        {
            ++entered();
            QElapsedTimer timer;
            timer.start();
            while (!gate().load() && !pdf::PDFOperationControl::isOperationCanceled(control) && timer.elapsed() < 10000)
            {
                QThread::msleep(2);
            }
            // Two blocks (R11b-8): Move line to block… has a target, so its dialog opens in the scenario
            pdf::PDFOCRRecognitionOutput output;
            output.imageSize = input.image.size();
            pdf::PDFOCRRawBlock block;
            block.rect = QRectF(0, 0, 100, 20);
            pdf::PDFOCRRawLine line;
            line.rect = QRectF(0, 0, 100, 20);
            line.text = QStringLiteral("lifetime line");
            block.lines.push_back(line);
            output.blocks.push_back(block);
            pdf::PDFOCRRawBlock secondBlock;
            secondBlock.rect = QRectF(0, 40, 100, 20);
            pdf::PDFOCRRawLine secondLine;
            secondLine.rect = QRectF(0, 40, 100, 20);
            secondLine.text = QStringLiteral("second block");
            secondBlock.lines.push_back(secondLine);
            output.blocks.push_back(secondBlock);
            return output;
        });
        pdf::PDFOCREngineRegistry::getInstance()->registerFactory(engine);

        GUI* current = gui(run);
        pdf::PDFAppOcrWorkspace* workspace = current ? current->getWorkspace() : nullptr;
        if (!workspace)
        {
            return false;
        }
        pdf::PDFOCRConfiguration configuration = workspace->getState()->getSession()->getConfiguration();
        configuration.engineId = QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER);
        configuration.languages = { QStringLiteral("eng") };
        configuration.workerCount = 1;
        configuration.detectBlankPages = false;
        workspace->getState()->getSession()->setConfiguration(configuration);
        gate() = true;
        entered() = 0;
        Steps::settle();
        return true;
    }

    /// The page pass of the tool over its pages (the victims die while it delivers)
    static bool waitForPass(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        QPointer<pdf::PDFAppOcrWorkspace> workspace = current ? current->getWorkspace() : nullptr;
        if (!workspace)
        {
            return true;
        }
        Steps::wait(run, [workspace]() { return !workspace || workspace->isShutDown() || (workspace->getState()->getPageAnalyses().size() == 3 && !workspace->getPagePass()->isRunning()); });
        return true;
    }

    /// Recognize: the preparation, then the job with a page in the engine (the gate closed)
    static bool startRecognition(ToolPagesLifetimeRun& run)
    {
        QPointer<pdf::PDFAppToolToolbar> bar = Steps::toolbar(run);
        Steps::wait(run, [bar]() { return !bar || bar->getConfirmButton()->isEnabled(); });
        if (!bar || !bar->getConfirmButton()->isEnabled())
        {
            return true;
        }
        gate() = false;
        entered() = 0;
        Steps::click(bar->getConfirmButton());
        GUI* current = gui(run);
        QPointer<pdf::PDFAppOcrWorkspace> workspace = current ? current->getWorkspace() : nullptr;
        Steps::wait(run, [workspace]() { return !workspace || workspace->isShutDown() || entered().load() > 0 || !workspace->getRun()->isRunning(); });
        return true;
    }

    /// The shell's Stop: Stopping, the page in the engine notices it, the run ends
    static bool stopRecognition(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppToolToolbar* bar = Steps::toolbar(run);
        GUI* current = gui(run);
        QPointer<pdf::PDFAppOcrWorkspace> workspace = current ? current->getWorkspace() : nullptr;
        if (bar && bar->getStopButton()->isVisible())
        {
            Steps::click(bar->getStopButton());
        }
        Steps::wait(run, [workspace]() { return !workspace || workspace->isShutDown() || !workspace->getRun()->isRunning(); });
        gate() = true;
        return true;
    }

    /// A whole recognition (the gate open) to the result
    static bool recognizeAll(ToolPagesLifetimeRun& run)
    {
        gate() = true;
        GUI* current = gui(run);
        QPointer<pdf::PDFAppOcrWorkspace> workspace = current ? current->getWorkspace() : nullptr;
        if (!workspace || workspace->isShutDown())
        {
            return true;
        }
        workspace->startRecognition();
        Steps::wait(run, [workspace]() { return !workspace || workspace->isShutDown() || (!workspace->getRun()->isRunning() && workspace->getState()->getActivity() == pdf::PDFOCRActivity::None); });

        // The frame follows the result inside of the step: "Apply to PDF" enabled (the queued change of the workspace)
        QPointer<pdf::PDFAppToolToolbar> bar = Steps::toolbar(run);
        Steps::wait(run, [bar, workspace]() { return !bar || !workspace || workspace->isShutDown() || bar->getConfirmButton()->isEnabled(); });
        Steps::settle();
        return true;
    }

    /// Apply to PDF: the shell's run of the write, its result dialog, Keep in this tab; the tool stays
    static bool applyAndKeep(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppToolToolbar* bar = Steps::toolbar(run);
        if (!bar || !bar->getConfirmButton()->isEnabled())
        {
            return true;
        }
        QPointer<pdf::PDFAppToolResultDialog> dialog = Steps::confirmToDialog(run);
        if (dialog)
        {
            Steps::click(dialog->getConfirmButton());
            QPointer<pdf::PDFDocumentToolShell> toolShell = Steps::shell(run);
            Steps::wait(run, [toolShell]() { return !toolShell || toolShell->getState() != pdf::PDFDocumentToolShell::State::Deciding; });

            // The applied revision: its page pass ends inside of the step (its signals belong to it)
            GUI* current = gui(run);
            QPointer<pdf::PDFAppOcrWorkspace> workspace = current ? current->getWorkspace() : nullptr;
            Steps::wait(run, [workspace]() { return !workspace || workspace->isShutDown() || (workspace->getState()->getPageAnalyses().size() == 3 && !workspace->getPagePass()->isRunning()); });
        }
        return true;
    }

    // ------------------------------------------------------------------ stage O2: the parts

    static pdf::PDFAppOcrPageListPart* pageList(const ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        return current ? current->getPageListPart() : nullptr;
    }

    /// A click on the check box of a row (LIST)
    static bool clickCheckBox(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppOcrPageListPart* list = pageList(run);
        if (!list)
        {
            return true;
        }
        const QRect rowRect = list->getView()->visualRect(list->getModel()->index(1, 0));
        const QPoint point = pdf::PDFAppOcrPageDelegate::getCheckBoxRect(rowRect, list->getView()->layoutDirection()).center().toPoint();
        return clickAt(list->getView()->viewport(), point);
    }

    /// Space on the selected rows (LIST)
    static bool spaceOnRows(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppOcrPageListPart* list = pageList(run);
        if (!list)
        {
            return true;
        }
        list->getView()->setFocus();
        list->getView()->selectAll();
        Steps::settle();
        list = pageList(run);
        if (list)
        {
            Steps::key(list->getView(), Qt::Key_Space);
        }
        return true;
    }

    /// Check Pages and its first choice (LIST)
    static bool checkPagesChoice(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppOcrPageListPart* list = pageList(run);
        pdf::PDFAppOcrPageSelection* selection = list ? list->getSelection() : nullptr;
        if (!selection || !selection->getCheckPagesButton()->isEnabled())
        {
            return true;
        }
        Steps::click(selection->getCheckPagesButton());
        list = pageList(run);
        selection = list ? list->getSelection() : nullptr;
        pdf::PDFAppToolPanelPopup* panel = selection ? selection->getCheckPagesPanel() : nullptr;
        if (panel)
        {
            const QList<pdf::PDFTileRow*> rows = panel->findChildren<pdf::PDFTileRow*>();
            if (!rows.isEmpty())
            {
                Steps::click(rows.front());
            }
        }
        return true;
    }

    /// A chip of the list (LIST): a page without text needs attention, the chip "Attention" resets the model to its
    /// row under the open view (the current row, the relay, the delegate), "All" back; the result goes again
    static bool clickChip(ToolPagesLifetimeRun& run)
    {
        using Filter = pdf::PDFAppOcrPageSelectionData::ListFilter;

        GUI* current = gui(run);
        if (!current || !current->getWorkspace() || current->getWorkspace()->isShutDown())
        {
            return true;
        }
        pdf::PDFOCRDocumentState* state = current->getWorkspace()->getState();
        pdf::PDFOCRPageResult result;
        result.pageIndex = 1;
        result.state = pdf::PDFOCRPageState::NoText;
        result.pageFingerprint = QByteArrayLiteral("lifetime");
        state->setPageResult(state->getRevision(), result);
        Steps::settle();

        for (const Filter filter : { Filter::Attention, Filter::All })
        {
            pdf::PDFAppOcrPageListPart* list = pageList(run);
            pdf::PDFAppOcrPageSelection* selection = list ? list->getSelection() : nullptr;
            QPushButton* chip = selection ? selection->getChip(filter) : nullptr;
            if (chip && chip->isVisible())
            {
                Steps::click(chip);
            }
        }

        current = gui(run);
        if (current && current->getWorkspace() && !current->getWorkspace()->isShutDown())
        {
            current->getWorkspace()->getState()->getSession()->clearPageResult(1);
            Steps::settle();
        }
        return true;
    }

    /// The question of Remove Layer (frame 112) open, then Cancel (APPLY): the first page has a text layer from
    /// PDF4QT by its analysis, the section Output shown, its button clicked
    static bool askRemoval(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        pdf::PDFAppOcrPanelPart* panel = current ? current->getPanelPart() : nullptr;
        if (!panel || !current->getWorkspace() || current->getWorkspace()->isShutDown())
        {
            return true;
        }

        // The analysis of the page says a layer of PDF4QT; a change of the checks makes the block read its forecast
        pdf::PDFOCRDocumentState* state = current->getWorkspace()->getState();
        pdf::PDFOCRPageAnalysis analysis;
        analysis.contentClass = pdf::PDFOCRPageContentClass::InvisibleText;
        analysis.hasOwnOCRLayer = true;
        state->setPageAnalysis(state->getRevision(), 0, analysis);
        state->setCheckedPages({ 0 });
        Steps::settle();

        current = gui(run);
        panel = current ? current->getPanelPart() : nullptr;
        if (!panel)
        {
            return true;
        }
        const std::vector<pdf::PDFAppOcrSectionSlot>& sections = panel->getSections();
        const auto output = std::find(sections.cbegin(), sections.cend(), pdf::PDFAppOcrSectionSlot::Output);
        if (output != sections.cend())
        {
            panel->getSectionControl()->setCurrentIndex(int(std::distance(sections.cbegin(), output)));
            Steps::settle();
        }

        current = gui(run);
        pdf::PDFAppOcrRemoveLayerBlock* block = current && current->getPanelPart() ? current->getPanelPart()->findChild<pdf::PDFAppOcrRemoveLayerBlock*>() : nullptr;
        if (!block || !block->getButton()->isEnabled())
        {
            return true;
        }
        Steps::click(block->getButton());

        // The question is open; Cancel by its button
        current = gui(run);
        block = current && current->getPanelPart() ? current->getPanelPart()->findChild<pdf::PDFAppOcrRemoveLayerBlock*>() : nullptr;
        QDialog* question = block ? block->getQuestion() : nullptr;
        if (QPushButton* cancel = question ? question->findChild<QPushButton*>(QStringLiteral("ocrRemoveLayerCancel")) : nullptr)
        {
            Steps::click(cancel);
        }
        return true;
    }

    /// The dialog "Save current as…" of the profiles open, then Escape (PANEL)
    static bool profileDialog(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        pdf::PDFAppOcrProfileField* field = current && current->getPanelPart() ? current->getPanelPart()->findChild<pdf::PDFAppOcrProfileField*>() : nullptr;
        if (!field)
        {
            return true;
        }
        field->requestSave();
        Steps::settle();

        current = gui(run);
        field = current && current->getPanelPart() ? current->getPanelPart()->findChild<pdf::PDFAppOcrProfileField*>() : nullptr;
        if (QDialog* dialog = field ? field->getDialog() : nullptr)
        {
            Steps::key(dialog, Qt::Key_Escape);
        }
        return true;
    }

    /// The "…" of a row, its menu, "Check only this page" (LIST)
    static bool moreMenuCheckOnly(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppOcrPageListPart* list = pageList(run);
        if (!list)
        {
            return true;
        }
        const QRect rowRect = list->getView()->visualRect(list->getModel()->index(2, 0));
        const QPoint point = pdf::PDFAppOcrPageDelegate::getMoreButtonRect(rowRect, list->getView()->layoutDirection()).center().toPoint();
        QTest::mouseMove(list->getView()->viewport(), point);
        clickAt(list->getView()->viewport(), point);

        GUI* current = gui(run);
        QMenu* menu = current && current->getWorkspace() ? current->getWorkspace()->getMenu() : nullptr;
        if (QAction* action = menu ? menu->findChild<QAction*>(QStringLiteral("ocrPageCheckOnly")) : nullptr)
        {
            action->trigger();
            Steps::settle();
        }
        return true;
    }

    /// The View panel open, Side by side chosen: the images of both kinds computed (CANVAS)
    static bool viewSideBySide(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        QPointer<QToolButton> button = current && current->getToolbarPart() ? current->getToolbarPart()->getButton(pdf::PDFAppOcrFeature::ViewMenu) : nullptr;
        pdf::PDFAppToolToolbar* bar = Steps::toolbar(run);
        if (!button || !bar)
        {
            return true;
        }
        bar->openPanel(button);
        Steps::settle();

        // The victim may have gone with the panel: everything is read again
        pdf::PDFAppOcrViewPanel* panel = button ? pdf::PDFAppOcrViewMenuContribution::getPanel(button.data()) : nullptr;
        if (panel)
        {
            Steps::click(panel->getViewRow(pdf::PDFAppOcrPageView::SideBySide));
        }
        current = gui(run);
        QPointer<pdf::PDFAppOcrCanvasPart> canvas = current ? current->getCanvasPart() : nullptr;
        Steps::wait(run, [canvas]() { return !canvas || !canvas->isBusy(); });
        return true;
    }

    /// The languages panel of the toolbar open (PANEL), closed by Escape
    static bool languagesPanel(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        QToolButton* button = current && current->getToolbarPart() ? current->getToolbarPart()->getButton(pdf::PDFAppOcrFeature::LanguagesMenu) : nullptr;
        pdf::PDFAppToolToolbar* bar = Steps::toolbar(run);
        if (!button || !bar)
        {
            return true;
        }
        QPointer<pdf::PDFAppToolPanelPopup> panel = bar->openPanel(button);
        if (panel)
        {
            Steps::settle();
            if (panel)
            {
                Steps::key(panel.data(), Qt::Key_Escape);
            }
        }
        return true;
    }

    // ------------------------------------------------------------------ stage O3: the review

    static pdf::PDFAppOcrWorkspace* workspace(const ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        pdf::PDFAppOcrWorkspace* result = current ? current->getWorkspace() : nullptr;
        return result && !result->isShutDown() ? result : nullptr;
    }

    /// The current word of the cursor; the first word to review becomes it when there is none
    static pdf::PDFOCRReviewWord currentWord(const ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppOcrWorkspace* current = workspace(run);
        pdf::PDFOCRReviewCursor* cursor = current ? current->getReviewCursor() : nullptr;
        if (!cursor)
        {
            return pdf::PDFOCRReviewWord();
        }
        if (!cursor->hasCurrentWord())
        {
            const pdf::PDFOCRReviewWord word = cursor->findWordToReview(pdf::PDFOCRReviewWord{ 0, 0 }, true);
            if (word.isValid())
            {
                cursor->setCurrentWord(word.pageIndex, word.wordId);
                Steps::settle();
            }
        }
        current = workspace(run);
        cursor = current ? current->getReviewCursor() : nullptr;
        return cursor ? cursor->getCurrentWord() : pdf::PDFOCRReviewWord();
    }

    static pdf::PDFAppOcrReviewPart* reviewPart(const ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        QWidget* page = current && current->getPanelPart() ? current->getPanelPart()->getTabPage(pdf::PDFAppOcrPanelPart::TabReview) : nullptr;
        return page ? page->findChild<pdf::PDFAppOcrReviewPart*>(QLatin1String(pdf::PDFAppOcrReviewPart::PART_NAME)) : nullptr;
    }

    static pdf::PDFAppOcrCanvasWords* words(const ToolPagesLifetimeRun& run)
    {
        return pdf::PDFAppOcrCanvasWords::get(workspace(run));
    }

    /// The line of the current word (0 = none)
    static int currentLine(const ToolPagesLifetimeRun& run, const pdf::PDFOCRReviewWord& word)
    {
        pdf::PDFAppOcrWorkspace* current = workspace(run);
        const pdf::PDFOCRPageResult* result = current ? current->getState()->getSession()->getPage(word.pageIndex) : nullptr;
        for (const pdf::PDFOCRBlock& block : result ? result->blocks : std::vector<pdf::PDFOCRBlock>())
        {
            for (const pdf::PDFOCRLine& line : block.lines)
            {
                for (const pdf::PDFOCRWord& lineWord : line.words)
                {
                    if (lineWord.id == word.wordId)
                    {
                        return line.id;
                    }
                }
            }
        }
        return 0;
    }

    /// "Review N Words" of the result card (WIRE): the tab Review and the first word to review
    static bool reviewWords(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        pdf::PDFAppOcrResultCard* card = current && current->getPanelPart() ? current->getPanelPart()->getPhaseCard() : nullptr;
        if (card && card->getReviewButton() && card->getReviewButton()->isVisible())
        {
            Steps::click(card->getReviewButton());
        }
        else if (current && current->getPanelPart())
        {
            current->getPanelPart()->setCurrentTab(pdf::PDFAppOcrPanelPart::TabReview);
            Steps::settle();
        }
        return true;
    }

    /// The field Line emptied and Enter: the question of frame 76 open, then Escape (TREE)
    static bool deleteLineQuestion(ToolPagesLifetimeRun& run)
    {
        currentWord(run);
        pdf::PDFAppOcrReviewPart* part = reviewPart(run);
        if (!part || !part->getLineField())
        {
            return true;
        }
        part->getLineField()->clear();
        part->commitLine();
        Steps::settle();

        part = reviewPart(run);
        if (QDialog* question = part ? part->getDeleteLineQuestion() : nullptr)
        {
            Steps::key(question, Qt::Key_Escape);
        }
        return true;
    }

    /// Confirm all on page… and Move line to block… of the commands of the workspace (frames 81, 75), each closed by
    /// Escape (TREE). The discovery run fails when a dialog did not open (R11b-8: the state was not reached).
    static bool reviewCommandDialogs(ToolPagesLifetimeRun& run)
    {
        using Command = pdf::PDFAppOcrReviewCommands::Command;
        int openedDialogs = 0;
        for (const Command command : { Command::ConfirmAllOnPage, Command::MoveLineToBlock })
        {
            const pdf::PDFOCRReviewWord word = currentWord(run);
            pdf::PDFAppOcrWorkspace* current = workspace(run);
            pdf::PDFAppOcrReviewCommands* commands = current ? pdf::PDFAppOcrReviewCommands::get(current) : nullptr;
            pdf::PDFAppOcrReviewPart* part = reviewPart(run);
            if (!commands || !word.isValid())
            {
                return false;
            }
            commands->run(command, pdf::PDFAppOcrMenuTarget{ word.pageIndex, word.wordId, currentLine(run, word) }, part);
            Steps::settle();

            current = workspace(run);
            commands = current ? pdf::PDFAppOcrReviewCommands::get(current) : nullptr;
            if (QDialog* dialog = commands ? commands->getDialog() : nullptr)
            {
                ++openedDialogs;
                Steps::key(dialog, Qt::Key_Escape);
            }
        }
        return openedDialogs == 2;
    }

    /// More of the tab Review (Alt+M) opened, then closed by Escape: the menu of the part (TREE)
    static bool reviewMore(ToolPagesLifetimeRun& run)
    {
        currentWord(run);
        pdf::PDFAppOcrReviewPart* part = reviewPart(run);
        QPointer<QMenu> menu = part ? part->openMore() : nullptr;
        Steps::settle();
        if (menu)
        {
            Steps::key(menu.data(), Qt::Key_Escape);
        }
        return true;
    }

    /// The commands of the tool (WIRE): Undo and Redo of the session, Ctrl+F, the next page, Go to page with its
    /// question closed by Escape
    static bool toolCommands(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        if (pdf::PDFAppToolUndoTarget* target = current ? current->getUndoTarget() : nullptr)
        {
            QPointer<pdf::PDFAppToolUndoTarget> guard(target);
            target->undo();
            Steps::settle();
            if (guard)
            {
                guard->redo();
                Steps::settle();
            }
        }

        for (const QString& commandId : { pdf::PDFAppCommands::find(), pdf::PDFAppCommands::nextPage(), pdf::PDFAppCommands::goToPage() })
        {
            pdf::PDFDocumentToolShell* toolShell = Steps::shell(run);
            if (!toolShell)
            {
                return true;
            }
            toolShell->handleDocumentCommand(commandId);
            Steps::settle();
        }

        current = gui(run);
        if (pdf::PDFMessageBox* question = current ? current->getGoToPageQuestion() : nullptr)
        {
            Steps::key(question, Qt::Key_Escape);
        }
        return true;
    }

    /// The popup at the current word and its "More in Panel", which closes the popup inside of its own click (WORDS)
    static bool popupMoreInPanel(ToolPagesLifetimeRun& run)
    {
        currentWord(run);
        pdf::PDFAppOcrCanvasWords* part = words(run);
        if (!part || !part->openPopup())
        {
            return true;
        }
        Steps::settle();
        part = words(run);
        pdf::PDFAppOcrWordPopup* popup = part ? part->getPopup() : nullptr;
        if (popup && popup->getMoreInPanelLink())
        {
            Steps::click(popup->getMoreInPanelLink());
        }
        return true;
    }

    /// The popup again and its Confirm, which moves or closes it inside of its own click (WORDS)
    static bool popupConfirm(ToolPagesLifetimeRun& run)
    {
        currentWord(run);
        pdf::PDFAppOcrCanvasWords* part = words(run);
        if (!part || !part->openPopup())
        {
            return true;
        }
        Steps::settle();
        part = words(run);
        pdf::PDFAppOcrWordPopup* popup = part ? part->getPopup() : nullptr;
        if (popup && popup->getConfirmButton())
        {
            Steps::click(popup->getConfirmButton());
        }
        part = words(run);
        if (part)
        {
            part->closePopup();
            Steps::settle();
        }
        return true;
    }

    /// Edit box of the current word: a drag of the box started and not released, then Escape (WORDS)
    static bool editBoxDrag(ToolPagesLifetimeRun& run)
    {
        const pdf::PDFOCRReviewWord word = currentWord(run);
        pdf::PDFAppOcrCanvasWords* part = words(run);
        if (!part || !word.isValid() || !part->startEditBox(word.pageIndex, word.wordId).isDone())
        {
            return true;
        }
        Steps::settle();

        GUI* current = gui(run);
        pdf::PDFAppOcrCanvasPart* canvas = current ? current->getCanvasPart() : nullptr;
        QPointer<QWidget> view = canvas ? canvas->getCanvasView() : nullptr;
        if (!view)
        {
            return true;
        }
        const QPoint point = canvas->getCurrentWordRect().center().toPoint();
        QTest::mousePress(view.data(), Qt::LeftButton, Qt::NoModifier, point);
        if (view)
        {
            QTest::mouseMove(view.data(), point + QPoint(12, 6));
        }
        Steps::settle();
        if (view)
        {
            Steps::key(view.data(), Qt::Key_Escape);
        }
        if (view)
        {
            QTest::mouseRelease(view.data(), Qt::LeftButton, Qt::NoModifier, point + QPoint(12, 6));
            Steps::settle();
        }
        return true;
    }

    /// The dialogs of Insert word after… and of Add text line… (a drawn rectangle), each closed by Escape (WORDS)
    static bool wordDialogs(ToolPagesLifetimeRun& run)
    {
        const pdf::PDFOCRReviewWord word = currentWord(run);
        pdf::PDFAppOcrCanvasWords* part = words(run);
        if (!part || !word.isValid())
        {
            return true;
        }
        part->startInsertWord(word.pageIndex, word.wordId);
        Steps::settle();
        part = words(run);
        if (QDialog* dialog = part ? part->getDialog() : nullptr)
        {
            Steps::key(dialog, Qt::Key_Escape);
        }

        part = words(run);
        if (!part)
        {
            return true;
        }
        part->requestTextLine(word.pageIndex, pdf::PDFOCRQuad::fromRect(QRectF(10, 10, 190, 20)));
        Steps::settle();
        part = words(run);
        if (QDialog* dialog = part ? part->getDialog() : nullptr)
        {
            Steps::key(dialog, Qt::Key_Escape);
        }
        return true;
    }

    /// More of the canvas with an item triggered, whose start is queued (the tool may close before it), then the mode
    /// ended by Escape (WORDS)
    static bool moreItemQueued(ToolPagesLifetimeRun& run)
    {
        const pdf::PDFOCRReviewWord word = currentWord(run);
        pdf::PDFAppOcrWorkspace* current = workspace(run);
        GUI* toolGui = gui(run);
        QWidget* view = toolGui && toolGui->getCanvasPart() ? toolGui->getCanvasPart()->getCanvasView() : nullptr;
        if (!current || !view || !word.isValid())
        {
            return true;
        }
        QMenu* menu = current->openMenu(pdf::PDFAppOcrMenuPoint::More, pdf::PDFAppOcrMenuTarget{ word.pageIndex, word.wordId, currentLine(run, word) },
                                        view->mapToGlobal(QPoint(10, 10)), view);
        QAction* first = nullptr;
        for (QAction* action : menu ? menu->actions() : QList<QAction*>())
        {
            if (!first && action->isEnabled() && !action->isSeparator())
            {
                first = action;
            }
        }
        if (first)
        {
            first->trigger();
        }
        Steps::settle();

        current = workspace(run);
        if (current)
        {
            current->closeMenu();
            current->getArbiter()->handleEscape();
            Steps::settle();
        }
        return true;
    }

    /// The part of the tab Find of the tool open now (nullptr when the tool is gone)
    static pdf::PDFAppOcrFindPart* findPart(const ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        pdf::PDFAppOcrPanelPart* panel = current ? current->getPanelPart() : nullptr;
        return panel ? pdf::PDFAppOcrFindContribution::getPart(panel->getTabPage(pdf::PDFAppOcrPanelPart::TabFind)) : nullptr;
    }

    /// The scope "All results" chosen the user's way (the keys of the list Scope), then Enter in the field Find (Find
    /// Next by its key, no turn of the event loop): \returns the counter has its pass queued then (the three pages of the
    /// review are counted from the event loop)
    static bool queueSearchPass(ToolPagesLifetimeRun& run)
    {
        for (int i = 0; i < 3; ++i)
        {
            pdf::PDFAppOcrFindPart* part = findPart(run);
            pdf::PDFAppOcrFindScopeBox* box = part ? part->getScopeBox() : nullptr;
            if (!box || box->getValue(-1) == int(pdf::PDFAppOcrFindScope::AllResults))
            {
                break;
            }
            box->setFocus();
            QTest::keyClick(box, Qt::Key_Down);
        }
        pdf::PDFAppOcrFindPart* part = findPart(run);
        if (!part || part->getScopeBox()->getValue(-1) != int(pdf::PDFAppOcrFindScope::AllResults))
        {
            return false;
        }
        QTest::keyClick(part->getFindField(), Qt::Key_Return);
        part = findPart(run);
        return part && part->getCounter()->isRunning();
    }

    /// Find and Replace All by their keys and buttons (the input of the user, which the gate of a closed tool drops):
    /// the scope All results with its search pass queued, the confirmation open, then Escape (FIND). The discovery run
    /// fails when the pass or the confirmation was not there (R11b-8).
    static bool findReplaceAll(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        pdf::PDFAppOcrPanelPart* panel = current ? current->getPanelPart() : nullptr;
        if (!panel || !panel->setCurrentTab(pdf::PDFAppOcrPanelPart::TabFind))
        {
            return false;
        }
        Steps::settle();

        if (pdf::PDFAppOcrFindPart* part = findPart(run))
        {
            QTest::keyClicks(part->getFindField(), QStringLiteral("line"));
        }
        if (pdf::PDFAppOcrFindPart* part = findPart(run))
        {
            QTest::keyClicks(part->getReplaceField(), QStringLiteral("lane"));
        }
        const bool wasPassQueued = queueSearchPass(run);
        Steps::settle();
        if (pdf::PDFAppOcrFindPart* part = findPart(run))
        {
            Steps::click(part->getFindNextButton());
        }
        if (pdf::PDFAppOcrFindPart* part = findPart(run))
        {
            Steps::click(part->getReplaceAllButton());
        }

        pdf::PDFAppOcrFindPart* part = findPart(run);
        QDialog* dialog = part ? part->getReplaceDialog() : nullptr;
        const bool wasDialogOpen = dialog != nullptr;
        if (dialog)
        {
            Steps::key(dialog, Qt::Key_Escape);
        }
        return wasPassQueued && wasDialogOpen;
    }

    /// Stage O7 (PERF): the texts typed over the ones of the last search, Replace All over all results and its
    /// confirmation answered by its button. \returns the replacement runs outside of the thread now (no turn of the event
    /// loop since the answer)
    static bool confirmReplaceAll(ToolPagesLifetimeRun& run, const QString& text, const QString& replacement)
    {
        GUI* current = gui(run);
        pdf::PDFAppOcrPanelPart* panel = current ? current->getPanelPart() : nullptr;
        if (!panel || !panel->setCurrentTab(pdf::PDFAppOcrPanelPart::TabFind))
        {
            return false;
        }
        Steps::settle();
        if (pdf::PDFAppOcrFindPart* part = findPart(run))
        {
            part->getFindField()->selectAll();
            QTest::keyClicks(part->getFindField(), text);
        }
        if (pdf::PDFAppOcrFindPart* part = findPart(run))
        {
            part->getReplaceField()->selectAll();
            QTest::keyClicks(part->getReplaceField(), replacement);
        }
        queueSearchPass(run);
        Steps::settle();
        if (pdf::PDFAppOcrFindPart* part = findPart(run))
        {
            Steps::click(part->getReplaceAllButton());
        }
        pdf::PDFAppOcrFindPart* part = findPart(run);
        pdf::PDFAppDocumentChoiceDialog* dialog = part ? part->getReplaceDialog() : nullptr;
        QPushButton* button = dialog ? dialog->getChoiceButton(pdf::PDFAppDocumentChoice::Save) : nullptr;
        if (!button)
        {
            return false;
        }
        QTest::mouseClick(button, Qt::LeftButton);
        part = findPart(run);
        return part && part->isReplacing();
    }

    /// Stage O7 (PERF): Replace All stopped by its button while its work runs, then one that ends (its take-over sends
    /// pageChanged of every page) and its undo. The discovery run fails when no replacement ran.
    static bool replaceAllRunning(ToolPagesLifetimeRun& run)
    {
        const bool wasFirstRunning = confirmReplaceAll(run, QStringLiteral("line"), QStringLiteral("lane"));
        if (pdf::PDFAppOcrFindPart* part = findPart(run))
        {
            // The button appears after 300 ms; its signal is the way of the user, whatever the speed of the machine
            part->getStopButton()->click();
        }
        Steps::settle();

        const bool wasSecondRunning = confirmReplaceAll(run, QStringLiteral("line"), QStringLiteral("lane"));
        QElapsedTimer elapsed;
        elapsed.start();
        while (findPart(run) && findPart(run)->isReplacing() && elapsed.elapsed() < 10000)
        {
            Steps::settle();
        }

        pdf::PDFAppOcrWorkspace* current = workspace(run);
        const bool wasReplaced = current && current->getState()->getSession()->canUndo();
        if (wasReplaced)
        {
            current->getState()->getSession()->undo();
            Steps::settle();
        }
        return wasFirstRunning && wasSecondRunning && wasReplaced;
    }

    /// Stage O7 (PERF): the panel built again while a Replace All runs
    static bool rebuildDuringReplace(ToolPagesLifetimeRun& run)
    {
        const bool wasRunning = confirmReplaceAll(run, QStringLiteral("line"), QStringLiteral("lane"));
        return switchLanguage(run) && wasRunning;
    }

    /// A change of the language: the shell builds the right panel again (attachPanel of every contribution).
    /// \returns the panel was built again - the old panel is gone (or retired) and the GUI has a new one (R11c-9: a
    /// step whose state was not reached fails the discovery run)
    static bool switchLanguage(const ToolPagesLifetimeRun& run)
    {
        GUI* before = gui(run);
        QPointer<pdf::PDFAppOcrPanelPart> oldPanel = before ? before->getPanelPart() : nullptr;
        const bool hadPanel = oldPanel != nullptr;

        OcrLifetimeTranslator translator;
        QCoreApplication::installTranslator(&translator);
        Steps::settle();
        QCoreApplication::removeTranslator(&translator);
        Steps::settle();

        GUI* after = gui(run);
        const pdf::PDFAppOcrPanelPart* newPanel = after ? after->getPanelPart() : nullptr;
        const bool isOldGone = !oldPanel || pdf::PDFDeferredDeletion::isRetired(oldPanel.data());
        return hadPanel && isOldGone && newPanel && newPanel != oldPanel.data() && !pdf::PDFDeferredDeletion::isRetired(newPanel);
    }

    /// K2: the panel built again while the More menu of the tab Review is open; the discovery run fails without it
    static bool rebuildWithReviewMenu(ToolPagesLifetimeRun& run)
    {
        currentWord(run);
        pdf::PDFAppOcrReviewPart* part = reviewPart(run);
        QPointer<QMenu> menu = part ? part->openMore() : nullptr;
        const bool wasOpen = menu != nullptr;
        const bool isRebuilt = switchLanguage(run);
        if (menu)
        {
            Steps::key(menu.data(), Qt::Key_Escape);
        }
        return wasOpen && isRebuilt;
    }

    /// K2: the panel built again while the popup at the word is open (the popup is a child of the canvas)
    static bool rebuildWithPopup(ToolPagesLifetimeRun& run)
    {
        currentWord(run);
        pdf::PDFAppOcrCanvasWords* part = words(run);
        const bool wasOpen = part && part->openPopup();
        const bool isRebuilt = switchLanguage(run);
        part = words(run);
        if (part)
        {
            part->closePopup();
            Steps::settle();
        }
        return wasOpen && isRebuilt;
    }

    /// K2: the panel built again with a search pass queued, then with the confirmation of Replace All open
    static bool rebuildWithFind(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        pdf::PDFAppOcrPanelPart* panel = current ? current->getPanelPart() : nullptr;
        if (!panel || !panel->setCurrentTab(pdf::PDFAppOcrPanelPart::TabFind))
        {
            return false;
        }
        Steps::settle();
        if (pdf::PDFAppOcrFindPart* part = findPart(run))
        {
            QTest::keyClicks(part->getFindField(), QStringLiteral("line"));
        }
        const bool wasPassQueued = queueSearchPass(run);
        const bool isFirstRebuilt = switchLanguage(run);

        current = gui(run);
        panel = current ? current->getPanelPart() : nullptr;
        if (!panel || !panel->setCurrentTab(pdf::PDFAppOcrPanelPart::TabFind))
        {
            return false;
        }
        Steps::settle();
        // The fields of the panel built again may keep the texts of the search: typed over
        if (pdf::PDFAppOcrFindPart* part = findPart(run))
        {
            part->getFindField()->selectAll();
            QTest::keyClicks(part->getFindField(), QStringLiteral("lifetime"));
        }
        if (pdf::PDFAppOcrFindPart* part = findPart(run))
        {
            part->getReplaceField()->selectAll();
            QTest::keyClicks(part->getReplaceField(), QStringLiteral("x"));
        }
        if (pdf::PDFAppOcrFindPart* part = findPart(run))
        {
            Steps::click(part->getReplaceAllButton());
        }
        pdf::PDFAppOcrFindPart* part = findPart(run);
        const bool wasDialogOpen = part && part->getReplaceDialog();
        const bool isSecondRebuilt = switchLanguage(run);
        part = findPart(run);
        if (QDialog* dialog = part ? part->getReplaceDialog() : nullptr)
        {
            Steps::key(dialog, Qt::Key_Escape);
        }
        return wasPassQueued && wasDialogOpen && isFirstRebuilt && isSecondRebuilt;
    }

    /// K2: the panel built again while a rerun of a word runs (its running card in the review slot), then the
    /// comparison kept
    static bool rebuildDuringRerun(ToolPagesLifetimeRun& run)
    {
        const pdf::PDFOCRReviewWord word = currentWord(run);
        pdf::PDFAppOcrWorkspace* current = workspace(run);
        pdf::PDFAppOcrRerunPart* part = current ? pdf::PDFAppOcrRerunPart::get(current) : nullptr;
        if (!part || !word.isValid())
        {
            return false;
        }
        pdf::PDFAppOcrRerunWhatDialog* question = qobject_cast<pdf::PDFAppOcrRerunWhatDialog*>(part->askRerun(word.pageIndex, word.wordId));
        Steps::settle();
        if (!question || !question->getWordButton())
        {
            return false;
        }
        gate() = false;
        Steps::click(question->getWordButton());
        current = workspace(run);
        QPointer<pdf::PDFOCRRerun> rerun = current ? current->getRerun() : nullptr;
        const bool wasRunning = rerun && rerun->isRunning();
        const bool isRebuilt = switchLanguage(run);
        gate() = true;
        Steps::wait(run, [rerun]() { return !rerun || !rerun->isRunning(); });
        current = workspace(run);
        part = current ? pdf::PDFAppOcrRerunPart::get(current) : nullptr;
        if (pdf::PDFAppOcrRerunCompareDialog* dialog = qobject_cast<pdf::PDFAppOcrRerunCompareDialog*>(part ? part->getDialog() : nullptr))
        {
            Steps::click(dialog->getKeepButton());
        }
        return wasRunning && isRebuilt;
    }

    /// B6: a client of the canvas reads every word of the shown page (name, rectangle, state) and keeps their Ids; the
    /// next page and a turn: the old Ids give nothing or a valid interface, never a dangling one (ASan finds it)
    static bool accessibleWords(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        pdf::PDFAppOcrCanvasPart* canvas = current ? current->getCanvasPart() : nullptr;
        QAccessibleInterface* canvasInterface = canvas ? QAccessible::queryAccessibleInterface(canvas->getCanvasView()) : nullptr;
        if (!canvasInterface)
        {
            return false;
        }
        std::vector<QAccessible::Id> ids;
        const int count = qMin(canvasInterface->childCount(), 8);
        for (int i = 0; i < count; ++i)
        {
            QAccessibleInterface* child = canvasInterface->child(i);
            if (child && child->role() == QAccessible::StaticText)
            {
                child->text(QAccessible::Name);
                child->rect();
                child->state();
                ids.push_back(QAccessible::uniqueId(child));
            }
        }
        const bool hadWords = !ids.empty();
        if (pdf::PDFDocumentToolShell* toolShell = Steps::shell(run))
        {
            toolShell->handleDocumentCommand(pdf::PDFAppCommands::nextPage());
        }
        Steps::settle();
        for (const QAccessible::Id id : ids)
        {
            if (QAccessibleInterface* child = QAccessible::accessibleInterface(id))
            {
                child->isValid();
                child->text(QAccessible::Name);
            }
        }
        return hadWords;
    }

    /// Recognize again… (frame 77) of the current word: Selected Word, the running card, the comparison (frame 78)
    /// kept (RERUN)
    static bool rerunWord(ToolPagesLifetimeRun& run)
    {
        const pdf::PDFOCRReviewWord word = currentWord(run);
        pdf::PDFAppOcrWorkspace* current = workspace(run);
        pdf::PDFAppOcrRerunPart* part = current ? pdf::PDFAppOcrRerunPart::get(current) : nullptr;
        if (!part || !word.isValid())
        {
            return true;
        }
        pdf::PDFAppOcrRerunWhatDialog* question = qobject_cast<pdf::PDFAppOcrRerunWhatDialog*>(part->askRerun(word.pageIndex, word.wordId));
        Steps::settle();
        if (question && question->getWordButton())
        {
            gate() = true;
            Steps::click(question->getWordButton());
        }

        // The rerun ends (its job of the test engine), its comparison asks
        current = workspace(run);
        QPointer<pdf::PDFOCRRerun> rerun = current ? current->getRerun() : nullptr;
        Steps::wait(run, [rerun]() { return !rerun || !rerun->isRunning(); });
        current = workspace(run);
        part = current ? pdf::PDFAppOcrRerunPart::get(current) : nullptr;
        if (pdf::PDFAppOcrRerunCompareDialog* dialog = qobject_cast<pdf::PDFAppOcrRerunCompareDialog*>(part ? part->getDialog() : nullptr))
        {
            Steps::click(dialog->getKeepButton());
        }
        return true;
    }

    /// A corrected word, Recognize Again with frame 47 answered Recognize and Compare, the run, the comparison of the
    /// pages (frame 80) one after another, each kept (WIRE, RERUN)
    static bool compareCorrectedPages(ToolPagesLifetimeRun& run)
    {
        currentWord(run);
        pdf::PDFAppOcrWorkspace* current = workspace(run);
        if (!current)
        {
            return true;
        }
        current->getReviewCursor()->execute(pdf::PDFOCRReviewCommand::ConfirmAndNext, QStringLiteral("corrected"));
        Steps::settle();

        GUI* toolGui = gui(run);
        pdf::PDFAppOcrPanelPart* panel = toolGui ? toolGui->getPanelPart() : nullptr;
        if (!panel || !panel->getAgainButton() || !panel->getAgainButton()->isEnabled())
        {
            return true;
        }
        gate() = true;
        Steps::click(panel->getAgainButton());
        toolGui = gui(run);
        panel = toolGui ? toolGui->getPanelPart() : nullptr;
        pdf::PDFAppOcrCorrectionsDialog* question = panel ? qobject_cast<pdf::PDFAppOcrCorrectionsDialog*>(panel->getCorrectionsDialog()) : nullptr;
        if (!question)
        {
            return true;
        }
        Steps::click(question->getCompareButton());

        // The run with the policy Compare, then the comparisons (bounded by the pages of the document)
        current = workspace(run);
        QPointer<pdf::PDFAppOcrWorkspace> guard(current);
        Steps::wait(run, [guard]() { return !guard || guard->isShutDown() || (!guard->getRun()->isRunning() && guard->getState()->getActivity() == pdf::PDFOCRActivity::None); });
        for (int page = 0; page < 3; ++page)
        {
            current = workspace(run);
            QPointer<pdf::PDFAppOcrRerunPart> part = current ? pdf::PDFAppOcrRerunPart::get(current) : nullptr;
            Steps::wait(run, [part]() { return !part || part->getDialog() || !part->isComparing(); });
            pdf::PDFAppOcrRerunCompareDialog* dialog = part ? qobject_cast<pdf::PDFAppOcrRerunCompareDialog*>(part->getDialog()) : nullptr;
            if (!dialog)
            {
                return true;
            }
            Steps::click(dialog->getKeepButton());
        }
        return true;
    }

    // ------------------------------------------------------------------ stage O4

    /// The point of the view of the canvas at a point of the page (the Original pane)
    static QPoint toView(pdf::PDFAppOcrCanvasPart* canvas, const QPointF& pagePoint)
    {
        const std::optional<QTransform> pageToView = canvas ? canvas->getPageToView(pdf::PDFOCRCanvasImageRequest::Kind::Original) : std::nullopt;
        return pageToView ? pageToView->map(pagePoint).toPoint() : QPoint();
    }

    static void sendMouse(QWidget* view, QEvent::Type type, const QPoint& point)
    {
        if (!view)
        {
            return;
        }
        const Qt::MouseButton button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
        const Qt::MouseButtons buttons = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
        QMouseEvent event(type, QPointF(point), view->mapToGlobal(QPointF(point)), button, buttons, Qt::NoModifier);
        QCoreApplication::sendEvent(view, &event);
        Steps::settle();
    }

    /// A region of the first page (a page with a result of the run), its id (0 = none)
    static int addRegion(ToolPagesLifetimeRun& run, const QString& name)
    {
        pdf::PDFAppOcrWorkspace* current = workspace(run);
        if (!current || current->isShutDown())
        {
            return 0;
        }
        pdf::PDFOCRRegion region;
        region.name = name;
        region.rect = QRectF(20, 250, 200, 100);
        int regionId = 0;
        pdf::PDFOCRRegionEdits(current->getState()).addRegion(0, region, &regionId);
        current = workspace(run);
        if (current && !current->isShutDown())
        {
            current->setCurrentPage(0);
        }
        Steps::settle();
        return regionId;
    }

    /// REGIONS: the dialog of a region open (Properties), closed by Escape
    static bool regionDialog(ToolPagesLifetimeRun& run)
    {
        const int regionId = addRegion(run, QStringLiteral("Lifetime region"));
        pdf::PDFAppOcrWorkspace* current = workspace(run);
        pdf::PDFAppOcrCanvasRegions* regions = current ? pdf::PDFAppOcrCanvasRegions::get(current) : nullptr;
        if (!regions || regionId <= 0)
        {
            return true;
        }
        regions->executeCommand(pdf::PDFAppOcrCanvasRegions::Command::Properties, pdf::PDFAppOcrMenuTarget{ 0, 0, 0, regionId });
        Steps::settle();
        current = workspace(run);
        regions = current ? pdf::PDFAppOcrCanvasRegions::get(current) : nullptr;
        if (QDialog* dialog = regions ? regions->getDialog() : nullptr)
        {
            Steps::key(dialog, Qt::Key_Escape);
        }
        return true;
    }

    /// REGIONS: a drag of the selected region (press, moves, release), then the band of Add region drawn and canceled
    static bool regionDragAndBand(ToolPagesLifetimeRun& run)
    {
        const int regionId = addRegion(run, QStringLiteral("Dragged"));
        GUI* current = gui(run);
        pdf::PDFAppOcrCanvasPart* canvas = current ? current->getCanvasPart() : nullptr;
        pdf::PDFAppOcrCanvasRegions* regions = current && current->getWorkspace() ? pdf::PDFAppOcrCanvasRegions::get(current->getWorkspace()) : nullptr;
        if (!canvas || !regions || regionId <= 0 || !regions->selectRegion(0, regionId))
        {
            return true;
        }
        QPointer<QWidget> view = canvas->getCanvasView();
        const QPoint center = toView(canvas, QPointF(120, 300));
        sendMouse(view, QEvent::MouseButtonPress, center);
        sendMouse(view, QEvent::MouseMove, center + QPoint(10, 5));
        sendMouse(view, QEvent::MouseMove, center + QPoint(20, 10));
        sendMouse(view, QEvent::MouseButtonRelease, center + QPoint(20, 10));

        // The band of Add region: pressed, dragged, then Escape (nothing is written)
        current = gui(run);
        canvas = current ? current->getCanvasPart() : nullptr;
        regions = current && current->getWorkspace() ? pdf::PDFAppOcrCanvasRegions::get(current->getWorkspace()) : nullptr;
        if (!canvas || !regions || !regions->startDrawing(pdf::PDFOCRRegionType::Recognize).isDone())
        {
            return true;
        }
        // A sent event may delete the tool (the sweep): the canvas is read again through its QPointer
        view = canvas->getCanvasView();
        QPointer<pdf::PDFAppOcrCanvasPart> bandCanvas = canvas;
        sendMouse(view, QEvent::MouseButtonPress, toView(bandCanvas.data(), QPointF(30, 60)));
        sendMouse(view, QEvent::MouseMove, toView(bandCanvas.data(), QPointF(90, 120)));
        if (view)
        {
            Steps::key(view, Qt::Key_Escape);
        }

        // Stage O7: a region by the keyboard - the first corner, the opposite corner, the write; every key may delete
        // the tool
        current = gui(run);
        regions = current && current->getWorkspace() ? pdf::PDFAppOcrCanvasRegions::get(current->getWorkspace()) : nullptr;
        if (!regions || !regions->startDrawing(pdf::PDFOCRRegionType::Exclude).isDone())
        {
            return true;
        }
        for (const Qt::Key key : { Qt::Key_Right, Qt::Key_Return, Qt::Key_Right, Qt::Key_Down })
        {
            for (int i = 0; view && i < (key == Qt::Key_Return ? 1 : 20); ++i)
            {
                Steps::key(view, key);
            }
        }
        if (view)
        {
            Steps::key(view, Qt::Key_Return);
        }
        return true;
    }

    /// REGIONS: the panel of the button Regions open, closed by Escape
    static bool regionsPanel(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        QToolButton* button = current && current->getToolbarPart() ? current->getToolbarPart()->getButton(pdf::PDFAppOcrFeature::RegionsMenu) : nullptr;
        if (!button || button->isHidden())
        {
            return true;
        }
        QPointer<QToolButton> guard(button);
        Steps::click(button);
        if (pdf::PDFAppOcrRegionsPanel* panel = guard ? pdf::PDFAppOcrRegionsToolbarContribution::getPanel(guard.data()) : nullptr)
        {
            Steps::key(panel, Qt::Key_Escape);
        }
        return true;
    }

    /// WIRE (B2): "Recognize the region again" - the running card, the comparison kept
    static bool regionRerun(ToolPagesLifetimeRun& run)
    {
        const int regionId = addRegion(run, QStringLiteral("Rerun region"));
        pdf::PDFAppOcrWorkspace* current = workspace(run);
        pdf::PDFAppOcrRerunPart* part = current ? pdf::PDFAppOcrRerunPart::get(current) : nullptr;
        if (!part || regionId <= 0)
        {
            return true;
        }
        gate() = false;
        part->startRerun(pdf::PDFOCRRerunTarget{ pdf::PDFOCRRerunTarget::Kind::Region, 0, regionId });
        Steps::settle();
        gate() = true;
        current = workspace(run);
        QPointer<pdf::PDFOCRRerun> rerun = current ? current->getRerun() : nullptr;
        Steps::wait(run, [rerun]() { return !rerun || !rerun->isRunning(); });
        current = workspace(run);
        part = current ? pdf::PDFAppOcrRerunPart::get(current) : nullptr;
        if (pdf::PDFAppOcrRerunCompareDialog* dialog = qobject_cast<pdf::PDFAppOcrRerunCompareDialog*>(part ? part->getDialog() : nullptr))
        {
            Steps::click(dialog->getKeepButton());
        }
        return true;
    }

    /// PAGESET: the dialog "Page N settings" with its languages panel and then its layout list open, canceled
    static bool pageSettingsDialog(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        pdf::PDFAppOcrPageSettingsPart* part = current && current->getWorkspace() ? pdf::PDFAppOcrPageSettingsPart::get(current->getWorkspace()) : nullptr;
        if (!part)
        {
            return true;
        }
        part->openDialog(1, current->getCanvasPart());
        Steps::settle();
        current = gui(run);
        part = current && current->getWorkspace() ? pdf::PDFAppOcrPageSettingsPart::get(current->getWorkspace()) : nullptr;
        QPointer<pdf::PDFAppOcrPageSettingsDialog> dialog = part ? part->getDialog() : nullptr;
        if (!dialog)
        {
            return true;
        }
        dialog->getLanguagesBox()->showPopup();
        Steps::settle();
        if (dialog && dialog->getLanguagesPanel())
        {
            Steps::key(dialog->getLanguagesPanel(), Qt::Key_Escape);
        }
        if (dialog && dialog->getLayoutBox())
        {
            dialog->getLayoutBox()->showPopup();
            Steps::settle();
        }
        if (dialog && dialog->getLayoutBox() && dialog->getLayoutBox()->view())
        {
            Steps::key(dialog->getLayoutBox()->view(), Qt::Key_Escape);
        }
        if (dialog)
        {
            Steps::key(dialog, Qt::Key_Escape);
        }
        return true;
    }

    /// PAGESET: Set Corners and a drag of a corner, then Escape
    static bool cornerDrag(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        pdf::PDFAppOcrWorkspace* workspaceOfTool = current ? current->getWorkspace() : nullptr;
        pdf::PDFAppOcrPerspectiveCorners* corners = workspaceOfTool ? pdf::PDFAppOcrPerspectiveCorners::get(workspaceOfTool) : nullptr;
        pdf::PDFAppOcrCanvasPart* canvas = current ? current->getCanvasPart() : nullptr;
        if (!corners || !canvas)
        {
            return true;
        }
        workspaceOfTool->setCurrentPage(0);
        Steps::settle();
        current = gui(run);
        workspaceOfTool = current ? current->getWorkspace() : nullptr;
        corners = workspaceOfTool ? pdf::PDFAppOcrPerspectiveCorners::get(workspaceOfTool) : nullptr;
        canvas = current ? current->getCanvasPart() : nullptr;
        if (!corners || !canvas || !corners->startCorners(0).isDone())
        {
            return true;
        }
        // A sent event may delete the tool (the sweep): the canvas is read again through its QPointer
        QPointer<QWidget> view = canvas->getCanvasView();
        QPointer<pdf::PDFAppOcrCanvasPart> cornerCanvas = canvas;
        sendMouse(view, QEvent::MouseButtonPress, toView(cornerCanvas.data(), QPointF(300, 400)));
        sendMouse(view, QEvent::MouseMove, toView(cornerCanvas.data(), QPointF(280, 380)));
        sendMouse(view, QEvent::MouseButtonRelease, toView(cornerCanvas.data(), QPointF(280, 380)));
        for (const Qt::Key key : { Qt::Key_Tab, Qt::Key_Left })
        {
            // Stage O7: the next corner, its place told after a delay (the timer waits when the tool is closed)
            if (view)
            {
                Steps::key(view, key);
            }
        }
        if (view)
        {
            Steps::key(view, Qt::Key_Escape);
        }
        return true;
    }

    /// OUTPUT: a lossy compression, the preview computing, its page list open, the divider dragged, the preview closed
    static bool compressionPreview(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        pdf::PDFAppOcrWorkspace* workspaceOfTool = current ? current->getWorkspace() : nullptr;
        pdf::PDFAppOcrPanelPart* panel = current ? current->getPanelPart() : nullptr;
        QWidget* section = panel ? panel->getSection(pdf::PDFAppOcrSectionSlot::Output) : nullptr;
        pdf::PDFAppOcrOutputBlock* block = section ? section->findChild<pdf::PDFAppOcrOutputBlock*>() : nullptr;
        if (!workspaceOfTool || !block)
        {
            return true;
        }
        pdf::PDFOCRConfiguration configuration = workspaceOfTool->getState()->getSession()->getConfiguration();
        configuration.compression.mode = pdf::PDFOCRCompressionMode::BitonalTextScans;
        pdf::PDFAppOcrSettingsBinder::setConfiguration(workspaceOfTool, configuration, nullptr);
        Steps::settle();

        current = gui(run);
        panel = current ? current->getPanelPart() : nullptr;
        section = panel ? panel->getSection(pdf::PDFAppOcrSectionSlot::Output) : nullptr;
        QPointer<pdf::PDFAppOcrOutputBlock> outputBlock = section ? section->findChild<pdf::PDFAppOcrOutputBlock*>() : nullptr;
        if (outputBlock && !outputBlock->getPreviewDialog())
        {
            outputBlock->requestPreview();
            Steps::settle();
        }
        QPointer<pdf::PDFAppOcrCompressionPreviewDialog> dialog = outputBlock ? outputBlock->getPreviewDialog() : nullptr;
        if (dialog && dialog->getPageBox())
        {
            dialog->getPageBox()->showPopup();
            Steps::settle();
            if (dialog && dialog->getPageBox() && dialog->getPageBox()->view())
            {
                Steps::key(dialog->getPageBox()->view(), Qt::Key_Escape);
            }
        }
        if (dialog && dialog->getComparison())
        {
            QPointer<QWidget> comparison = dialog->getComparison();
            const QPoint middle = comparison->rect().center();
            sendMouse(comparison, QEvent::MouseButtonPress, middle);
            sendMouse(comparison, QEvent::MouseMove, middle + QPoint(20, 0));
            sendMouse(comparison, QEvent::MouseButtonRelease, middle + QPoint(20, 0));
        }
        if (dialog)
        {
            Steps::key(dialog, Qt::Key_Escape);
        }

        // The mode back, so the later steps write without the gate of the preview
        current = gui(run);
        workspaceOfTool = current ? current->getWorkspace() : nullptr;
        if (workspaceOfTool && !workspaceOfTool->isShutDown())
        {
            configuration.compression.mode = pdf::PDFOCRCompressionMode::Off;
            pdf::PDFAppOcrSettingsBinder::setConfiguration(workspaceOfTool, configuration, nullptr);
            Steps::settle();
        }
        return true;
    }

    /// EXPORT: the dialog of Text with its separator list open, Browse waiting (canceled), the replace question of an
    /// existing file (Cancel), then the export written with its done dialog closed
    static bool exportDialogs(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppOcrWorkspace* current = workspace(run);
        pdf::PDFAppOcrExportCommands* commands = current ? pdf::PDFAppOcrExportCommands::get(current) : nullptr;
        GUI* toolGui = gui(run);
        if (!commands || !toolGui)
        {
            return true;
        }
        QPointer<pdf::PDFAppOcrExportDialog> dialog = commands->openDialog(pdf::PDFOCRExportOptions::Format::Text, toolGui->getCanvasPart());
        Steps::settle();
        if (dialog && dialog->getSeparatorBox())
        {
            dialog->getSeparatorBox()->showPopup();
            Steps::settle();
            if (dialog && dialog->getSeparatorBox() && dialog->getSeparatorBox()->view())
            {
                Steps::key(dialog->getSeparatorBox()->view(), Qt::Key_Escape);
            }
        }
        if (dialog && dialog->getBrowseButton())
        {
            Steps::click(dialog->getBrowseButton());
            if (dialog && dialog->getFolderRequest())
            {
                dialog->getFolderRequest()->answer({ });
                Steps::settle();
            }
        }

        // The file of the export exists: the question of frame 100, canceled
        if (dialog)
        {
            const QString path = QDir(QDir::fromNativeSeparators(dialog->getFolderField()->text())).filePath(dialog->getFileNameField()->text());
            QFile file(path);
            if (!dialog->getFolderField()->text().isEmpty() && file.open(QIODevice::WriteOnly))
            {
                file.close();
                dialog->requestExport();
                Steps::settle();
                if (dialog && dialog->getQuestion())
                {
                    Steps::key(dialog->getQuestion(), Qt::Key_Escape);
                }
                QFile::remove(path);
            }
        }

        // The export written while the dialog is open, its done dialog closed
        if (dialog)
        {
            dialog->requestExport();
            Steps::settle();
        }
        current = workspace(run);
        QPointer<pdf::PDFAppOcrExportCommands> guard = current ? pdf::PDFAppOcrExportCommands::get(current) : nullptr;
        Steps::wait(run, [guard]() { return !guard || guard->getDoneDialog() || !guard->getDialog(); });
        if (guard && guard->getDoneDialog())
        {
            Steps::key(guard->getDoneDialog(), Qt::Key_Escape);
        }
        if (guard && guard->getDialog())
        {
            Steps::key(guard->getDialog(), Qt::Key_Escape);
        }
        return true;
    }

    /// PROJECT: Save project… (the file dialog answered, the job writes), Open project… of it (the job parses and
    /// loads), the question of frame 106 after a change (Cancel)
    static bool projectSaveAndOpen(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppOcrWorkspace* current = workspace(run);
        QPointer<pdf::PDFAppOcrProjectPart> part = current ? pdf::PDFAppOcrProjectPart::get(current) : nullptr;
        if (!part || !run.fixture)
        {
            return true;
        }
        const QString path = run.fixture->path(QStringLiteral("lifetime.ocrproj"));
        pdf::PDFAppPanelFileDialogs::setSaveHandler([path](QWidget*, const QString&, const QString&, const QString&) { return path; });
        pdf::PDFAppPanelFileDialogs::setOpenHandler([path](QWidget*, const QString&, const QString&, const QString&) { return path; });
        auto resetHandlers = qScopeGuard([]()
        {
            pdf::PDFAppPanelFileDialogs::setSaveHandler(pdf::PDFAppPanelFileDialogs::FileHandler());
            pdf::PDFAppPanelFileDialogs::setOpenHandler(pdf::PDFAppPanelFileDialogs::FileHandler());
        });

        part->askSave();
        Steps::settle();
        Steps::wait(run, [part]() { return !part || !part->isBusy(); });
        if (part && part->getDialog())
        {
            Steps::key(part->getDialog(), Qt::Key_Escape);
        }

        if (part)
        {
            part->askOpen();
            Steps::settle();
        }
        Steps::wait(run, [part]() { return !part || !part->isBusy() || part->getDialog(); });
        if (part && part->getDialog())
        {
            Steps::key(part->getDialog(), Qt::Key_Escape);
        }
        Steps::wait(run, [part]() { return !part || !part->isBusy(); });

        // A change of a record: the open asks frame 106
        current = workspace(run);
        if (current && !current->isShutDown() && part)
        {
            const pdf::PDFOCRPageResult* page = current->getState()->getSession()->getPage(0);
            const std::vector<const pdf::PDFOCRWord*> words = page ? page->getWords() : std::vector<const pdf::PDFOCRWord*>();
            if (!words.empty())
            {
                current->getState()->getSession()->setWordReviewState(0, words.front()->id, pdf::PDFOCRReviewState::Confirmed);
                Steps::settle();
            }
            if (part)
            {
                part->askOpen();
                Steps::settle();
            }
            if (part && part->getDialog())
            {
                Steps::key(part->getDialog(), Qt::Key_Escape);
            }
        }
        return true;
    }

    /// PROJECT and WIRE (A3): the Project menu open and closed; the leave of frame 111 with Save Project… - the "saving"
    /// dialog of the leave, the project written, the tool closed
    static bool projectMenuAndLeave(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        QToolButton* button = current && current->getToolbarPart() ? current->getToolbarPart()->getButton(pdf::PDFAppOcrFeature::ProjectMenu) : nullptr;
        if (button && !button->isHidden())
        {
            Steps::click(button);
            current = gui(run);
            if (QMenu* menu = current && current->getWorkspace() ? current->getWorkspace()->getMenu() : nullptr)
            {
                Steps::key(menu, Qt::Key_Escape);
            }
        }

        current = gui(run);
        if (!current || !run.fixture || !current->hasUnsavedWork())
        {
            return true;
        }
        const QString path = run.fixture->path(QStringLiteral("leave.ocrproj"));
        pdf::PDFAppPanelFileDialogs::setSaveHandler([path](QWidget*, const QString&, const QString&, const QString&) { return path; });
        auto resetHandler = qScopeGuard([]() { pdf::PDFAppPanelFileDialogs::setSaveHandler(pdf::PDFAppPanelFileDialogs::FileHandler()); });
        QPointer<QDialog> question = current->askClose();
        Steps::settle();
        QPushButton* action = question ? question->findChild<QPushButton*>(QStringLiteral("toolCloseAction")) : nullptr;
        if (!action)
        {
            if (question)
            {
                Steps::key(question, Qt::Key_Escape);
            }
            return true;
        }
        QPointer<pdf::PDFDocumentToolShell> toolShell = Steps::shell(run);
        Steps::click(action);
        Steps::wait(run, [toolShell]() { return !toolShell || pdf::PDFDeferredDeletion::isRetired(toolShell.data()); });
        return true;
    }

    // ------------------------------------------------------------------ B-1: the states of the project part (FX12b)

    /// The project part of the open tool (nullptr when gone)
    static pdf::PDFAppOcrProjectPart* projectPart(const ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppOcrWorkspace* current = workspace(run);
        return current && !current->isShutDown() ? pdf::PDFAppOcrProjectPart::get(current) : nullptr;
    }

    /// Clicks the button of the open dialog of the part. \returns the button was there
    static bool clickPartButton(QPointer<pdf::PDFAppOcrProjectPart> part, const char* objectName)
    {
        QDialog* dialog = part ? part->getDialog() : nullptr;
        QPushButton* button = dialog ? dialog->findChild<QPushButton*>(QLatin1String(objectName)) : nullptr;
        if (!button)
        {
            return false;
        }
        Steps::click(button);
        return true;
    }

    /// Closes what the part has open (Esc) and waits for its end
    static void endPart(ToolPagesLifetimeRun& run, QPointer<pdf::PDFAppOcrProjectPart> part)
    {
        for (int i = 0; i < 4 && part && part->getDialog(); ++i)
        {
            Steps::key(part->getDialog(), Qt::Key_Escape);
        }
        Steps::wait(run, [part]() { return !part || !part->isBusy(); });
    }

    /// A project of another document (one page with other content): the open of it asks frame 107
    static bool writeForeignProject(const QString& fileName)
    {
        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 200));
        QByteArray content("4 w 10 10 m 200 150 l S");
        pdf::PDFDictionaryBuilder contentDictionary;
        contentDictionary.addEntry(pdf::PDFInplaceOrMemoryString(pdf::PDF_STREAM_DICT_LENGTH), pdf::PDFObject::createInteger(content.size()));
        const pdf::PDFObjectReference contents = builder.addObject(pdf::PDFObject::createStream(pdf::PDFStream(std::move(contentDictionary), std::move(content))));
        pdf::PDFDictionaryBuilder pageUpdate;
        pageUpdate.addEntry(pdf::PDFInplaceOrMemoryString("Contents"), pdf::PDFObject::createReference(contents));
        builder.mergeTo(page, pdf::PDFObject::createDictionary(std::move(pageUpdate)));
        const pdf::PDFDocument document = builder.build();

        pdf::PDFOCRPageResult result;
        result.pageIndex = 0;
        result.state = pdf::PDFOCRPageState::Done;
        result.pageFingerprint = pdf::PDFOCRPagePreparer::computePageFingerprint(&document, 0);
        result.generation = 1;
        pdf::PDFOCRBlock block;
        block.id = result.allocateId();
        pdf::PDFOCRLine line;
        line.id = result.allocateId();
        pdf::PDFOCRWord word;
        word.id = result.allocateId();
        word.text = QStringLiteral("other");
        word.originalText = word.text;
        word.quad = pdf::PDFOCRQuad::fromRect(QRectF(20, 60, 40, 15));
        word.confidence = pdf::PDFOCRConfidence::fromRaw(90.0, 0.0, 100.0, pdf::PDFOCRConfidenceLevel::Word);
        line.words.push_back(std::move(word));
        line.updateGeometryFromWords();
        block.lines.push_back(std::move(line));
        block.updateGeometryFromLines();
        result.blocks.push_back(std::move(block));

        pdf::PDFOCRProject project;
        project.configuration.languages = { QStringLiteral("eng") };
        project.pages[0] = std::move(result);
        project.selectedPages.push_back(0);
        return pdf::PDFOCRProjectSerializer::save(project, fileName, nullptr);
    }

    /// Frame 107 (a project of another document, Discard and Open of 106 first), then the failure dialog of a file that
    /// is no project
    static bool projectMismatchAndFailure(ToolPagesLifetimeRun& run)
    {
        QPointer<pdf::PDFAppOcrProjectPart> part = projectPart(run);
        if (!part || !run.fixture)
        {
            return true;
        }
        const QString foreign = run.fixture->path(QStringLiteral("foreign.ocrproj"));
        const QString broken = run.fixture->path(QStringLiteral("broken.ocrproj"));
        if (!writeForeignProject(foreign))
        {
            return false;
        }
        QFile file(broken);
        if (!file.open(QIODevice::WriteOnly) || file.write("{ \"no project\": [") <= 0)
        {
            return false;
        }
        file.close();

        QStringList answers{ foreign, broken };
        pdf::PDFAppPanelFileDialogs::setOpenHandler([&answers](QWidget*, const QString&, const QString&, const QString&) { return answers.isEmpty() ? QString() : answers.takeFirst(); });
        auto resetHandler = qScopeGuard([]() { pdf::PDFAppPanelFileDialogs::setOpenHandler(pdf::PDFAppPanelFileDialogs::FileHandler()); });

        for (const char* expected : { "ocrProjectMismatchDialog", "ocrProjectFailure" })
        {
            if (!part)
            {
                return true;
            }
            part->askOpen();
            Steps::settle();
            if (part && part->getDialog() && part->getDialog()->objectName() == QStringLiteral("ocrProjectUnsavedQuestion"))
            {
                clickPartButton(part, "ocrProjectUnsavedDiscard");
                Steps::settle();
            }
            Steps::wait(run, [part]() { return !part || !part->isBusy() || (part->getDialog() && part->getDialog()->isVisible()); });
            if (!part)
            {
                return true;
            }
            const bool isReached = part->getDialog() && part->getDialog()->objectName() == QLatin1String(expected);
            endPart(run, part);
            if (!isReached && part)
            {
                return false;
            }
        }
        return true;
    }

    /// A project file dialog that waits (the handler answers only after more passes of the event loop), then
    /// "Save Project…" of frame 106 before an open, then frame 109 of an encrypted document
    static bool projectWaitingSaveAndEncrypted(ToolPagesLifetimeRun& run)
    {
        QPointer<pdf::PDFAppOcrProjectPart> part = projectPart(run);
        if (!part || !run.fixture)
        {
            return true;
        }
        const QString path = run.fixture->path(QStringLiteral("waiting.ocrproj"));
        pdf::PDFAppPanelFileDialogs::setSaveHandler([path](QWidget*, const QString&, const QString&, const QString&)
        {
            // The dialog is open while the application goes on (the sweep may close the tool meanwhile)
            for (int i = 0; i < 3; ++i)
            {
                QCoreApplication::processEvents();
            }
            return path;
        });
        pdf::PDFAppPanelFileDialogs::setOpenHandler([path](QWidget*, const QString&, const QString&, const QString&) { return path; });
        auto resetHandlers = qScopeGuard([]()
        {
            pdf::PDFAppPanelFileDialogs::setSaveHandler(pdf::PDFAppPanelFileDialogs::FileHandler());
            pdf::PDFAppPanelFileDialogs::setOpenHandler(pdf::PDFAppPanelFileDialogs::FileHandler());
        });

        // The waiting save
        part->askSave();
        if (part && !part->isBusy())
        {
            return false;
        }
        Steps::settle();
        endPart(run, part);

        // A change of the work, then Open with "Save Project…" of 106: the save, then the open
        pdf::PDFAppOcrWorkspace* current = workspace(run);
        if (!part || !current || current->isShutDown())
        {
            return true;
        }
        const pdf::PDFOCRPageResult* page = current->getState()->getSession()->getPage(0);
        const std::vector<const pdf::PDFOCRWord*> words = page ? page->getWords() : std::vector<const pdf::PDFOCRWord*>();
        if (words.empty())
        {
            return false;
        }
        current->getState()->getSession()->setWordReviewState(0, words.front()->id, pdf::PDFOCRReviewState::Discarded);
        Steps::settle();
        if (!part)
        {
            return true;
        }
        part->askOpen();
        if (part && !clickPartButton(part, "ocrProjectUnsavedSave"))
        {
            return !part;
        }
        Steps::wait(run, [part]() { return !part || !part->isBusy(); });
        endPart(run, part);

        // Frame 109: the document is encrypted (a new revision of the same document with other facts)
        current = workspace(run);
        if (!part || !current || current->isShutDown())
        {
            return true;
        }
        pdf::PDFOCRDocumentFacts facts = current->getState()->getFacts();
        facts.isEncrypted = true;
        pdf::PDFOCRRevisionSettings settings;
        settings.document = current->getState()->getEnvironment()->getDocumentPointer();
        current->getState()->setRevision(pdf::PDFOCRRevisionEnvironment::create(settings), facts);
        Steps::settle();
        if (!part)
        {
            return true;
        }
        part->askSave();
        Steps::settle();
        const bool isReached = part && part->getDialog() && part->getDialog()->objectName() == QStringLiteral("ocrProjectEncryptedQuestion");
        endPart(run, part);
        return isReached || !part;
    }

    /// Holds every thread of the global pool until \p release is set (a job started meanwhile waits); a time limit
    /// scaled by PDF4QT_TEST_TIMEOUT_FACTOR ends the hold in any case
    static void holdPool(std::atomic<bool>* release, std::atomic<int>* held)
    {
        QThreadPool* pool = QThreadPool::globalInstance();
        const int threads = pool->maxThreadCount();
        const qint64 limit = 30000 * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
        for (int i = 0; i < threads; ++i)
        {
            pool->start([release, held, limit]()
            {
                ++(*held);
                QElapsedTimer timer;
                timer.start();
                while (!release->load() && timer.elapsed() < limit)
                {
                    QThread::msleep(1);
                }
            });
        }

        QElapsedTimer timer;
        timer.start();
        while (held->load() < threads && timer.elapsed() < limit)
        {
            QThread::msleep(1);
        }
    }

    /// The leave of frame 111: the "saving" dialog canceled while the job writes; a failed save of the leave (a folder
    /// that does not exist); a change of the work while the leave save writes
    static bool projectLeaveSaves(ToolPagesLifetimeRun& run)
    {
        for (int round = 0; round < 3; ++round)
        {
            GUI* current = gui(run);
            QPointer<pdf::PDFAppOcrProjectPart> part = projectPart(run);
            if (!current || !part || !run.fixture)
            {
                return true;
            }
            if (!current->hasUnsavedWork())
            {
                // The first round must reach its state; a later one finds the work saved when the job of the canceled
                // save had already committed its file (a slow machine, a sweep) - nothing is left to leave with
                return round > 0;
            }

            const QString path = round == 1 ? run.fixture->path(QStringLiteral("missing/leave.ocrproj")) : run.fixture->path(QStringLiteral("leave%1.ocrproj").arg(round));
            pdf::PDFAppPanelFileDialogs::setSaveHandler([path](QWidget*, const QString&, const QString&, const QString&) { return path; });
            auto resetHandler = qScopeGuard([]() { pdf::PDFAppPanelFileDialogs::setSaveHandler(pdf::PDFAppPanelFileDialogs::FileHandler()); });
            QPointer<QDialog> question = current->askClose();
            Steps::settle();
            QPushButton* action = question ? question->findChild<QPushButton*>(QStringLiteral("toolCloseAction")) : nullptr;
            if (!action)
            {
                if (question)
                {
                    Steps::key(question, Qt::Key_Escape);
                }
                return !question;
            }
            // Rounds 0 and 2 (R12c-9): every thread of the global pool is held, so the save job cannot end before its
            // "saving" dialog is canceled / before the work is changed (independent of the speed of the machine);
            // released on every way out of the round
            const bool isHeld = round != 1;
            std::atomic<bool> release = !isHeld;
            std::atomic<int> held = 0;
            auto releasePool = qScopeGuard([&release]() { release = true; QThreadPool::globalInstance()->waitForDone(); });
            if (isHeld)
            {
                holdPool(&release, &held);
            }

            QPointer<pdf::PDFDocumentToolShell> toolShell = Steps::shell(run);
            Steps::click(action);

            // The "saving" dialog of the leave is open while the job writes
            Steps::wait(run, [part]() { return !part || part->getLeaveSaveDialog(); });
            if (!part)
            {
                return true;
            }
            if (round == 0 && !part->getLeaveSaveDialog() && part->isBusy() && toolShell && !pdf::PDFDeferredDeletion::isRetired(toolShell.data()))
            {
                return false;
            }
            if (round == 0)
            {
                if (QDialog* saving = part->getLeaveSaveDialog())
                {
                    if (QPushButton* cancel = saving->findChild<QPushButton*>(QStringLiteral("ocrProjectSavingCancel")))
                    {
                        Steps::click(cancel);
                    }
                }
                release = true;
            }
            else if (round == 2)
            {
                // R12c-9: the change is made while the save writes - the round fails when the save is not running then
                Steps::wait(run, [part]() { return !part || part->getJob()->isRunning(); });
                if (!part)
                {
                    return true;
                }
                if (!part->getJob()->isRunning() && toolShell && !pdf::PDFDeferredDeletion::isRetired(toolShell.data()))
                {
                    return false;
                }
                pdf::PDFAppOcrWorkspace* work = workspace(run);
                const pdf::PDFOCRPageResult* page = work && !work->isShutDown() ? work->getState()->getSession()->getPage(0) : nullptr;
                const std::vector<const pdf::PDFOCRWord*> words = page ? page->getWords() : std::vector<const pdf::PDFOCRWord*>();
                if (!words.empty())
                {
                    work->getState()->getSession()->setWordReviewState(0, words.front()->id, pdf::PDFOCRReviewState::Confirmed);
                }
                release = true;
            }
            Steps::wait(run, [part, toolShell]() { return !part || !toolShell || pdf::PDFDeferredDeletion::isRetired(toolShell.data()) || (!part->isBusy() && !part->getLeaveSaveDialog()); });
            endPart(run, part);
            if (!toolShell || pdf::PDFDeferredDeletion::isRetired(toolShell.data()))
            {
                return true;
            }
        }
        return true;
    }

    /// J-2 (the missing step of B-1): a second leave while the save of the first one writes (the threads of the pool
    /// held): frame 111 again, without "Save Project…", its text names the save; round 0 answers Keep (the tool stays;
    /// then the "saving" dialog is canceled, the work stays unsaved), round 1 Discard (the tool closes while the save
    /// writes; the job ends its token of the save)
    static bool projectSecondLeaveWhileSaving(ToolPagesLifetimeRun& run)
    {
        for (int round = 0; round < 2; ++round)
        {
            GUI* current = gui(run);
            QPointer<pdf::PDFAppOcrProjectPart> part = projectPart(run);
            if (!current || !part || !run.fixture)
            {
                return true;
            }
            if (!current->hasUnsavedWork())
            {
                return false;
            }

            const QString path = run.fixture->path(QStringLiteral("second%1.ocrproj").arg(round));
            pdf::PDFAppPanelFileDialogs::setSaveHandler([path](QWidget*, const QString&, const QString&, const QString&) { return path; });
            auto resetHandler = qScopeGuard([]() { pdf::PDFAppPanelFileDialogs::setSaveHandler(pdf::PDFAppPanelFileDialogs::FileHandler()); });
            QPointer<QDialog> question = current->askClose();
            Steps::settle();
            QPushButton* action = question ? question->findChild<QPushButton*>(QStringLiteral("toolCloseAction")) : nullptr;
            if (!action)
            {
                if (question)
                {
                    Steps::key(question, Qt::Key_Escape);
                }
                return !question;
            }

            std::atomic<bool> release = false;
            std::atomic<int> held = 0;
            auto releasePool = qScopeGuard([&release]() { release = true; QThreadPool::globalInstance()->waitForDone(); });
            holdPool(&release, &held);
            QPointer<pdf::PDFDocumentToolShell> toolShell = Steps::shell(run);
            Steps::click(action);
            Steps::wait(run, [part]() { return !part || (part->getLeaveSaveDialog() && part->getJob()->isRunning()); });
            const auto isGone = [&part, &toolShell]() { return !part || !toolShell || pdf::PDFDeferredDeletion::isRetired(toolShell.data()); };
            if (isGone())
            {
                return true;
            }
            if (!part->getJob()->isRunning())
            {
                return false;
            }

            // The second leave: no "Save Project…", the reason names the save that writes
            current = gui(run);
            if (!current)
            {
                return true;
            }
            const bool isReasonOfTheSave = current->getCloseQuestion().text.contains(pdf::PDFAppOcrProjectPart::getSavingBusyText());
            QPointer<QDialog> second = current->askClose();
            Steps::settle();
            if (isGone())
            {
                return true;
            }
            if (!second || second->findChild<QPushButton*>(QStringLiteral("toolCloseAction")) || !isReasonOfTheSave)
            {
                return false;
            }
            QPushButton* answer = second->findChild<QPushButton*>(round == 0 ? QStringLiteral("toolCloseKeep") : QStringLiteral("toolCloseDiscard"));
            if (!answer)
            {
                return false;
            }
            Steps::click(answer);
            if (isGone())
            {
                return true;
            }
            if (round == 0)
            {
                // Keep: the tool and its save are there; the save is canceled by its "saving" dialog before it writes
                QDialog* saving = part->getLeaveSaveDialog();
                QPushButton* cancel = saving ? saving->findChild<QPushButton*>(QStringLiteral("ocrProjectSavingCancel")) : nullptr;
                if (!cancel || !part->getJob()->isRunning())
                {
                    return false;
                }
                Steps::click(cancel);
            }
            release = true;
            Steps::wait(run, [isGone, part]() { return isGone() || (!part->isBusy() && !part->getLeaveSaveDialog()); });
            endPart(run, part);
            if (isGone())
            {
                return true;
            }
        }
        return true;
    }

    /// The Project menu open while the tool closes (Discard of the leave question with the menu open)
    static bool projectMenuWhileClosing(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        if (!current)
        {
            return true;
        }
        QToolButton* button = current->getToolbarPart() ? current->getToolbarPart()->getButton(pdf::PDFAppOcrFeature::ProjectMenu) : nullptr;
        if (!button || button->isHidden())
        {
            return false;
        }
        Steps::click(button);
        current = gui(run);
        QPointer<QMenu> menu = current && current->getWorkspace() ? current->getWorkspace()->getMenu() : nullptr;
        if (!current || !menu)
        {
            return !current;
        }

        QPointer<pdf::PDFDocumentToolShell> toolShell = Steps::shell(run);
        QPointer<QDialog> question = current->askClose();
        Steps::settle();
        QPushButton* discard = question ? question->findChild<QPushButton*>(QStringLiteral("toolCloseDiscard")) : nullptr;
        if (discard)
        {
            Steps::click(discard);
        }
        else if (toolShell && gui(run))
        {
            // No question (nothing unsaved): the tool closes at once
            gui(run)->askClose();
        }
        Steps::wait(run, [toolShell]() { return !toolShell || pdf::PDFDeferredDeletion::isRetired(toolShell.data()); });
        if (menu)
        {
            menu->close();
        }
        return true;
    }
};

void ToolPagesLifetimePackages::registerOcrScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    using H = OcrLifetimeHelper;

    // Recognize Text: a row of the list, the tabs, the menu of a row, the tool unregistered and registered while open
    ToolPagesLifetimeScenario ocr;
    ocr.name = QStringLiteral("ocr");
    ocr.toolId = QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID);
    ocr.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openTool);
        steps->push_back(&H::chooseRow);
        steps->push_back(&H::chooseTabs);
        steps->push_back(&H::openRowMenu);
        steps->push_back(&H::switchRegistration);
    };
    scenarios->push_back(ocr);

    // A job of the test engine running for the tool (its results come back by queued calls, the victims die while the
    // worker is in the engine or after it)
    ToolPagesLifetimeScenario job;
    job.name = QStringLiteral("ocrjob");
    job.toolId = QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID);
    job.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openTool);
        steps->push_back(&H::runJob);
        steps->push_back(&H::chooseRow);
    };
    scenarios->push_back(job);

    // Stage O2, the whole path on a scan: the page pass, the preparation and the job of a run, Stopping, a run to the
    // result, the shell's write with its result dialog and Keep in this tab
    ToolPagesLifetimeScenario path;
    path.name = QStringLiteral("ocrpath");
    path.toolId = QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID);
    path.openDocument = &H::openScan;
    path.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openRunTool);
        steps->push_back(&H::waitForPass);
        steps->push_back(&H::startRecognition);
        steps->push_back(&H::stopRecognition);
        steps->push_back(&H::recognizeAll);
        steps->push_back(&H::applyAndKeep);
    };
    scenarios->push_back(path);

    // Stage O2, the parts: the check box of a row, Space on the selected rows, Check Pages and a choice, the chips
    // Attention and All (a reset of the model), the "…" menu of a row with "Check only this page" (LIST); the View
    // panel with Side by side (CANVAS); the languages panel, the dialog of a profile (PANEL); the question of Remove
    // Layer
    ToolPagesLifetimeScenario parts;
    parts.name = QStringLiteral("ocrparts");
    parts.toolId = QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID);
    parts.openDocument = &H::openScan;
    parts.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openRunTool);
        steps->push_back(&H::clickCheckBox);
        steps->push_back(&H::spaceOnRows);
        steps->push_back(&H::checkPagesChoice);
        steps->push_back(&H::clickChip);
        steps->push_back(&H::moreMenuCheckOnly);
        steps->push_back(&H::viewSideBySide);
        steps->push_back(&H::languagesPanel);
        steps->push_back(&H::profileDialog);
        steps->push_back(&H::askRemoval);
    };
    scenarios->push_back(parts);

    // Stage O3, the tab Review (TREE) and the commands of the tool (WIRE) on a result: Review N Words, the question of
    // an emptied line, Confirm all on page… and Move line to block…, More of the tab, Undo / Redo, Ctrl+F, the next
    // page and Go to page
    ToolPagesLifetimeScenario review;
    review.name = QStringLiteral("ocrreview");
    review.toolId = QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID);
    review.openDocument = &H::openScan;
    review.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openRunTool);
        steps->push_back(&H::waitForPass);
        steps->push_back(&H::recognizeAll);
        steps->push_back(&H::reviewWords);
        steps->push_back(&H::deleteLineQuestion);
        steps->push_back(&H::reviewCommandDialogs);
        steps->push_back(&H::reviewMore);
        steps->push_back(&H::toolCommands);
    };
    scenarios->push_back(review);

    // Stage O3, the words on the canvas (WORDS): the popup with More in Panel and Confirm (each closing it inside of its
    // own click), a drag of Edit box, the dialogs of Insert word after… and Add text line…, an item of More whose start
    // is queued
    ToolPagesLifetimeScenario words;
    words.name = QStringLiteral("ocrwords");
    words.toolId = QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID);
    words.openDocument = &H::openScan;
    words.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openRunTool);
        steps->push_back(&H::waitForPass);
        steps->push_back(&H::recognizeAll);
        steps->push_back(&H::reviewWords);
        steps->push_back(&H::popupMoreInPanel);
        steps->push_back(&H::popupConfirm);
        steps->push_back(&H::editBoxDrag);
        steps->push_back(&H::wordDialogs);
        steps->push_back(&H::moreItemQueued);
        steps->push_back(&H::accessibleWords);
    };
    scenarios->push_back(words);

    // Stage O3, the fixes (K2): the right panel built again (a change of the language) while the More menu of the tab
    // Review is open, while the popup at the word is open, with a search pass queued and with the confirmation of
    // Replace All open, and while a rerun of a word runs
    ToolPagesLifetimeScenario rebuild;
    rebuild.name = QStringLiteral("ocrrebuild");
    rebuild.toolId = QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID);
    rebuild.openDocument = &H::openScan;
    rebuild.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openRunTool);
        steps->push_back(&H::waitForPass);
        steps->push_back(&H::recognizeAll);
        steps->push_back(&H::reviewWords);
        steps->push_back(&H::rebuildWithReviewMenu);
        steps->push_back(&H::rebuildWithPopup);
        steps->push_back(&H::rebuildWithFind);
        steps->push_back(&H::rebuildDuringReplace);
        steps->push_back(&H::rebuildDuringRerun);
    };
    scenarios->push_back(rebuild);

    // Stage O3, Find and the rerun (FIND, RERUN, WIRE): Replace All with its confirmation and a queued search pass,
    // Recognize again… of a word with its running card and comparison, the comparison of the corrected pages after a
    // run with the policy Compare (frames 47, 80)
    ToolPagesLifetimeScenario findRerun;
    findRerun.name = QStringLiteral("ocrfindrerun");
    findRerun.toolId = QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID);
    findRerun.openDocument = &H::openScan;
    findRerun.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openRunTool);
        steps->push_back(&H::waitForPass);
        steps->push_back(&H::recognizeAll);
        steps->push_back(&H::findReplaceAll);
        steps->push_back(&H::replaceAllRunning);
        steps->push_back(&H::rerunWord);
        steps->push_back(&H::compareCorrectedPages);
    };
    scenarios->push_back(findRerun);

    // Stage O4, the regions (REGIONS, WIRE): the dialog of a region, a drag of a region and the band of Add region, the
    // panel of the button Regions, "Recognize the region again" with its running card and its comparison
    ToolPagesLifetimeScenario regions;
    regions.name = QStringLiteral("ocrregions");
    regions.toolId = QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID);
    regions.openDocument = &H::openScan;
    regions.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openRunTool);
        steps->push_back(&H::waitForPass);
        steps->push_back(&H::recognizeAll);
        steps->push_back(&H::regionDialog);
        steps->push_back(&H::regionDragAndBand);
        steps->push_back(&H::regionsPanel);
        steps->push_back(&H::regionRerun);
    };
    scenarios->push_back(regions);

    // Stage O4, the page settings and the perspective (PAGESET) and the compression preview (OUTPUT)
    ToolPagesLifetimeScenario pageSettings;
    pageSettings.name = QStringLiteral("ocrpagesettings");
    pageSettings.toolId = QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID);
    pageSettings.openDocument = &H::openScan;
    pageSettings.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openRunTool);
        steps->push_back(&H::waitForPass);
        steps->push_back(&H::pageSettingsDialog);
        steps->push_back(&H::cornerDrag);
        steps->push_back(&H::recognizeAll);
        steps->push_back(&H::compressionPreview);
    };
    scenarios->push_back(pageSettings);

    // Stage O4, the outputs (EXPORT, PROJECT, WIRE): the export dialog with its lists, Browse, the replace question and a
    // write with its done dialog; a project saved and opened with the question of frame 106; the Project menu; the
    // leave of frame 111 with the save of the project
    ToolPagesLifetimeScenario outputs;
    outputs.name = QStringLiteral("ocroutputs");
    outputs.toolId = QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID);
    outputs.openDocument = &H::openScan;
    outputs.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openRunTool);
        steps->push_back(&H::waitForPass);
        steps->push_back(&H::recognizeAll);
        steps->push_back(&H::exportDialogs);
        steps->push_back(&H::projectSaveAndOpen);
        steps->push_back(&H::projectMenuAndLeave);
    };
    scenarios->push_back(outputs);

    // The fix wave of stage O4 (FX12b, B-1): the states of the project part no other scenario reaches - frame 107, the
    // failure dialog, a waiting file dialog, "Save Project…" of 106 before the open, frame 109; the leave saves of frame
    // 111 (canceled while the job writes, failed, the work changed while it writes); the Project menu open while the
    // tool closes
    ToolPagesLifetimeScenario project;
    project.name = QStringLiteral("ocrproject");
    project.toolId = QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID);
    project.openDocument = &H::openScan;
    project.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openRunTool);
        steps->push_back(&H::waitForPass);
        steps->push_back(&H::recognizeAll);
        steps->push_back(&H::projectMismatchAndFailure);
        steps->push_back(&H::projectWaitingSaveAndEncrypted);
        steps->push_back(&H::projectMenuWhileClosing);
    };
    scenarios->push_back(project);

    ToolPagesLifetimeScenario projectLeave;
    projectLeave.name = QStringLiteral("ocrprojectleave");
    projectLeave.toolId = QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID);
    projectLeave.openDocument = &H::openScan;
    projectLeave.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openRunTool);
        steps->push_back(&H::waitForPass);
        steps->push_back(&H::recognizeAll);
        steps->push_back(&H::projectLeaveSaves);
    };
    scenarios->push_back(projectLeave);

    // The last fixes of stage O4 (FX12c, J-2): a second leave while the save of the first one writes
    ToolPagesLifetimeScenario secondLeave;
    secondLeave.name = QStringLiteral("ocrprojectsecondleave");
    secondLeave.toolId = QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID);
    secondLeave.openDocument = &H::openScan;
    secondLeave.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openRunTool);
        steps->push_back(&H::waitForPass);
        steps->push_back(&H::recognizeAll);
        steps->push_back(&H::projectSecondLeaveWhileSaving);
    };
    scenarios->push_back(secondLeave);
}
