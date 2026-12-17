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

// The lifetime scenarios of Recognize Text, stage O1 (GUI_overhaul/ocr_tool/plan.md): the page of the tool behind the
// developer setting - a row of the page list chosen (its relay, the follow of the view), the tabs of the right panel (as
// stage O3 will have them: built, a result on a page), the menu of a page row (a contribution of the test: no stage of
// O1 has an item), the setting switched off and on again while the tool is open, and a job of the test engine started
// for the run of the tool. The test deletes the victims of every step from every signal, so each state is also left with
// the page, the shell, the tab or the window closed under it. No model is read: the model folders of the runtime are
// folders of the fixture.

#include "apptoolpageslifetime.h"

#include "appdocumentfixture.h"
#include "pdfappcontext.h"
#include "pdfappocrcanvas.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrpagedelegate.h"
#include "pdfappocrpagelist.h"
#include "pdfappocrpageselection.h"
#include "pdfappocrpanel.h"
#include "pdfappocrprofilemenu.h"
#include "pdfappocrremovelayer.h"
#include "pdfappocrtoolbar.h"
#include "pdfappocrviewmenu.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfapptoolpanelpopup.h"
#include "pdfapptoolresultdialog.h"
#include "pdfapptooltoolbar.h"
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
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QThread>
#include <QToolButton>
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

    static bool setDeveloperMode(ToolPagesLifetimeRun& run, bool isOn)
    {
        if (!run.fixture || !run.fixture->context || run.fixture->context->getSettings().setValue(pdf::PDFSettingKeys::advancedDeveloperMode(), isOn).isError())
        {
            return false;
        }

        // Not bound to the tab: the registration follows the setting also when a victim died in the switch (the sweep
        // opens the tool again then)
        return pdftest::AppToolShellFixture::waitFor([isOn]() { return pdf::PDFAppToolGUIOcr::isOcrToolRegistered() == isOn; });
    }

    /// The model folders of the fixture (through the runtime, before the tool reads them), the test engine, the
    /// developer setting, the contribution of the test, then the tool
    static bool openTool(ToolPagesLifetimeRun& run)
    {
        pdf::PDFOCRRuntime* runtime = run.fixture && run.fixture->context ? run.fixture->context->getOcrRuntime() : nullptr;
        if (!runtime || runtime->setModelDirectories(run.fixture->path(QStringLiteral("ocr-models-user")), run.fixture->path(QStringLiteral("ocr-models-built-in"))) != pdf::PDFOCRRuntimeRefusal::None)
        {
            return false;
        }

        static const std::shared_ptr<pdf::PDFOCRTestEngineFactory> engine = std::make_shared<pdf::PDFOCRTestEngineFactory>();
        pdf::PDFOCREngineRegistry::getInstance()->registerFactory(engine);

        if (!setDeveloperMode(run, true))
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

    /// The developer setting off with the tool open (it stays open), then on again - always both
    static bool switchDeveloperMode(ToolPagesLifetimeRun& run)
    {
        const bool isOff = setDeveloperMode(run, false);
        const bool isOn = setDeveloperMode(run, true);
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
        description.configuration.engineId = QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER);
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

        static const std::shared_ptr<pdf::PDFOCRTestEngineFactory> engine = std::make_shared<pdf::PDFOCRTestEngineFactory>();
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
            pdf::PDFOCRRecognitionOutput output;
            output.imageSize = input.image.size();
            pdf::PDFOCRRawBlock block;
            block.rect = QRectF(0, 0, 100, 20);
            pdf::PDFOCRRawLine line;
            line.rect = QRectF(0, 0, 100, 20);
            line.text = QStringLiteral("lifetime line");
            block.lines.push_back(line);
            output.blocks.push_back(block);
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
        configuration.engineId = QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER);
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
};

void ToolPagesLifetimePackages::registerOcrScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    using H = OcrLifetimeHelper;

    // Recognize Text: a row of the list, the tabs, the menu of a row, the developer setting off and on while open
    ToolPagesLifetimeScenario ocr;
    ocr.name = QStringLiteral("ocr");
    ocr.toolId = QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID);
    ocr.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openTool);
        steps->push_back(&H::chooseRow);
        steps->push_back(&H::chooseTabs);
        steps->push_back(&H::openRowMenu);
        steps->push_back(&H::switchDeveloperMode);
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
}
