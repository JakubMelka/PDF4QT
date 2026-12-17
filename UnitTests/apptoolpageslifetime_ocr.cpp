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

#include "pdfappcontext.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrpagelist.h"
#include "pdfappocrpanel.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfdocumenttoolshell.h"
#include "pdfsettingdefinitions.h"
#include "pdfsidetabrow.h"

#include "pdfdocumenttool_ocr.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrengine.h"
#include "pdfocrrun.h"
#include "pdfocrruntime.h"

#include <QAbstractButton>
#include <QMenu>
#include <QtTest>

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
        return Steps::openTool(run);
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
}
