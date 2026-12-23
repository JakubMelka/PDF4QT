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

// The lifetime scenarios of Batch Recognize Text (joint stage O5 + O6 + O8, GUI_overhaul/ocr_tool/o5_o6_o8_plan.md):
// the smallest one of the skeleton - the tab of its own opened, the tool unregistered and registered again
// while the tab is open (ocrbatch, the real job) - and the batch of the package BATCHTAB over the scripted job
// (ocrbatchrun): files added, a folder scanned, the plan of a start awaited, the question of existing outputs answered
// Overwrite, the run polled with its rows, the batch finished with its result dialog closed. A victim closed while the
// batch runs gets the question of frame convert-ocr-batch-close; the check answers Stop and Close and the scripted job
// ends from the event loop as the real one does. The model folders of the runtime are folders of the fixture. The
// variant of the package WIRE (ocrbatchreal) runs the REAL job on the test engine over two scanned files of the folder
// of the fixture: the batch is held while its first page is recognized (a victim then closes the tab during the
// recognition), then the pages are recognized and the outputs committed (a victim during the commit).

#include "apptoolpageslifetime.h"
#include "ocrbatchscriptedjob.h"

#include "pdfappcontext.h"
#include "pdfappmainwindow.h"
#include "pdfappocrbatchdialogs.h"
#include "pdfappocrbatchpanels.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfapptoolgui_ocrbatch.h"
#include "pdfapptooltab.h"
#include "pdfdocumenttoolshell.h"
#include "pdfsettingdefinitions.h"

#include "pdfocrrepository.h"

#include "pdfdocumenttool_ocrbatch.h"
#include "pdfocrengine.h"
#include "pdfocrruntime.h"
#include "pdfocrsettings.h"

#include <QtTest>
#include <QCheckBox>
#include <QDir>
#include <QElapsedTimer>
#include <QPushButton>
#include <QThread>

#include <atomic>
#include <memory>

/// Helpers of the scenario of Batch Recognize Text
class OcrBatchLifetimeHelper
{
public:
    OcrBatchLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;
    using GUI = pdf::PDFAppToolGUIOcrBatch;

    static QString toolId() { return QString::fromLatin1(pdf::PDFDocumentToolOcrBatch::TOOL_ID); }

    static GUI* gui(const ToolPagesLifetimeRun& run)
    {
        const pdf::PDFAppToolTab* tab = run.toolTab.data();
        pdf::PDFDocumentToolShell* shell = tab ? tab->getShell() : nullptr;
        return shell ? qobject_cast<GUI*>(shell->getGUI()) : nullptr;
    }

    /// The registration of the tools of the recognition (one call registers all three, stage O7)
    static bool setRegistered(bool isRegistered)
    {
        pdf::PDFAppToolGUIOcr::registerOcrTools(isRegistered);
        return GUI::isBatchToolRegistered() == isRegistered;
    }

    /// The model folders of the fixture (through the runtime, before anything reads them), then the tab of the tool
    static bool openTab(ToolPagesLifetimeRun& run)
    {
        pdf::PDFOCRRuntime* runtime = run.fixture && run.fixture->context ? run.fixture->context->getOcrRuntime() : nullptr;
        if (!runtime || !run.window ||
            runtime->setModelDirectories(run.fixture->path(QStringLiteral("ocr-models-user")), run.fixture->path(QStringLiteral("ocr-models-built-in"))) != pdf::PDFOCRRuntimeRefusal::None)
        {
            return false;
        }

        if (!setRegistered(true))
        {
            return false;
        }

        // The scenario of the package runs the scripted job (its stop ends the batch from the event loop); the
        // skeleton's the real one. The opener of the outputs is a test's: no tab and no program.
        if (run.scenario == QLatin1String(RUN_SCENARIO))
        {
            GUI::setJobFactory(&createScriptedJob);
            GUI::setResultOpener(&openNothing);
        }
        else if (run.scenario == QLatin1String(REAL_SCENARIO))
        {
            // WIRE: the real job on the test engine, the last settings of Recognize Text name it
            if (!prepareRealEngine(run))
            {
                return false;
            }
            GUI::setJobFactory(GUI::JobFactory());
            GUI::setResultOpener(&openNothing);
        }
        else
        {
            GUI::setJobFactory(GUI::JobFactory());
            GUI::setResultOpener(GUI::ResultOpener());
        }

        // The list of the models is read by a worker; its end (modelsRefreshed) makes the tab tell its state again:
        // confirmStateChanged, statusTextChanged and batchStateChanged came in this step or in the next one, as the
        // worker decided (O7, row 23: "the emission differs in the run"). The read started by the new folders ends before
        // the tab is made, the tab then hears a read of its own, and the step ends after it.
        if (!waitForModels(run))
        {
            return false;
        }
        run.toolTab = run.window->createToolTab(toolId(), nullptr);
        Steps::settle();
        if (!gui(run) || !gui(run)->getJob())
        {
            return false;
        }
        runtime->refreshModels();
        return waitForModels(run) && gui(run) && gui(run)->getJob();
    }

    /// The runtime has read its list of the models and every tab has heard of it
    static bool waitForModels(ToolPagesLifetimeRun& run)
    {
        QPointer<pdf::PDFOCRRuntime> runtime = run.fixture->context->getOcrRuntime();
        const bool isRead = Steps::wait(run, [runtime]() { return !runtime || (runtime->isModelListReady() && !runtime->isModelRefreshRunning()); }) && runtime;
        Steps::settle();
        return isRead;
    }

    static constexpr const char* RUN_SCENARIO = "ocrbatchrun";
    static constexpr const char* REAL_SCENARIO = "ocrbatchreal";

    // ---- WIRE: the variant with the REAL job (a small batch of the folder of the fixture, the test engine)

    /// The pages wait while the gate is closed (the batch is held while a file is recognized)
    static std::atomic<bool>& gate()
    {
        static std::atomic<bool> value = true;
        return value;
    }

    static std::atomic<int>& entered()
    {
        static std::atomic<int> value = 0;
        return value;
    }

    /// The test engine with the gated handler (two words a page) and the last settings of Recognize Text naming it
    static bool prepareRealEngine(ToolPagesLifetimeRun& run)
    {
        static const std::shared_ptr<pdf::PDFOCRTestEngineFactory> engine = std::make_shared<pdf::PDFOCRTestEngineFactory>();
        engine->setRecognitionDelay(0);

        // The gate scales as every time limit (R13b-12); read here, in the thread of the test
        const qint64 gateLimit = qint64(10000) * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
        engine->setHandler([gateLimit](const pdf::PDFOCRRecognitionInput& input, const pdf::PDFOperationControl* control)
        {
            ++entered();
            QElapsedTimer timer;
            timer.start();
            while (!gate().load() && !pdf::PDFOperationControl::isOperationCanceled(control) && timer.elapsed() < gateLimit)
            {
                QThread::msleep(2);
            }
            pdf::PDFOCRRecognitionOutput output;
            output.imageSize = input.image.size();
            if (pdf::PDFOperationControl::isOperationCanceled(control))
            {
                output.canceled = true;
                return output;
            }
            pdf::PDFOCRRawBlock block;
            block.rect = QRectF(10, 10, 150, 20);
            pdf::PDFOCRRawLine line;
            line.rect = QRectF(10, 10, 150, 20);
            line.text = QStringLiteral("lifetime line");
            block.lines.push_back(line);
            output.blocks.push_back(block);
            return output;
        });
        pdf::PDFOCREngineRegistry::getInstance()->registerFactory(engine);
        gate() = true;
        entered() = 0;

        pdf::PDFOcrRepository repository(run.fixture->context->getDatabase());
        pdf::PDFOCRSettings settings(&repository);
        pdf::PDFOCRConfiguration configuration;
        configuration.engineId = QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER);
        configuration.languages = { QStringLiteral("eng") };
        configuration.workerCount = 1;
        configuration.detectBlankPages = false;
        configuration.dpi = pdf::PDFOCRConfiguration::MinimumDpi;
        return settings.saveConfiguration(configuration);
    }

    /// Two scanned files of the folder of the fixture added; the plan of the real job is awaited
    static bool addRealFiles(ToolPagesLifetimeRun& run)
    {
        GUI* batch = gui(run);
        if (!batch)
        {
            return false;
        }
        const QString folder = run.fixture->path(QStringLiteral("real"));
        QDir().mkpath(folder);
        if (!pdftest::OcrBatchTestFiles::write(*pdftest::OcrBatchTestFiles::createDocument(2), folder + QStringLiteral("/A.pdf")) ||
            !pdftest::OcrBatchTestFiles::write(*pdftest::OcrBatchTestFiles::createDocument(1), folder + QStringLiteral("/B.pdf")))
        {
            return false;
        }
        batch->addFiles({ folder + QStringLiteral("/A.pdf"), folder + QStringLiteral("/B.pdf") });
        return Steps::wait(run, [&run]() { return !gui(run) || gui(run)->isConfirmEnabled(); }) && gui(run);
    }

    /// "Start Batch" with the gate closed: the step ends while the first page of a file is recognized
    static bool startRealAndHold(ToolPagesLifetimeRun& run)
    {
        GUI* batch = gui(run);
        if (!batch)
        {
            return false;
        }
        gate() = false;
        entered() = 0;
        if (!batch->confirmWithoutRun())
        {
            gate() = true;
            return false;
        }
        const bool isHeld = Steps::wait(run, [&run]() { return !gui(run) || (gui(run)->isRunning() && entered().load() >= 1); }) && gui(run);
        if (!isHeld)
        {
            gate() = true;
        }
        return isHeld;
    }

    /// The gate opens: the files are recognized and their outputs committed; the result dialog closed
    static bool releaseAndFinish(ToolPagesLifetimeRun& run)
    {
        gate() = true;
        if (!Steps::wait(run, [&run]() { return !gui(run) || (gui(run)->hasSummary() && !gui(run)->isRunning()); }) || !gui(run))
        {
            return false;
        }
        Steps::settle();
        pdf::PDFAppOcrBatchResultDialog* dialog = gui(run) ? gui(run)->getResultDialog() : nullptr;
        if (dialog && dialog->getCloseButton())
        {
            dialog->getCloseButton()->click();
        }
        Steps::settle();
        return gui(run) && gui(run)->getSummary().succeededFiles == 2;
    }

    static pdf::PDFOCRBatchJob* createScriptedJob(pdf::PDFOCRRuntime* runtime, QObject* parent)
    {
        pdftest::OcrBatchScriptedJob* job = new pdftest::OcrBatchScriptedJob(runtime, parent);
        job->isStopFinishing = true;
        return job;
    }

    static bool openNothing(GUI::ResultTarget target, const QString& path)
    {
        Q_UNUSED(target);
        Q_UNUSED(path);
        return true;
    }

    static pdftest::OcrBatchScriptedJob* job(const ToolPagesLifetimeRun& run)
    {
        GUI* batch = gui(run);
        return batch ? dynamic_cast<pdftest::OcrBatchScriptedJob*>(batch->getJob()) : nullptr;
    }

    static QStringList names(const ToolPagesLifetimeRun& run, int count)
    {
        QStringList result;
        for (int i = 0; i < count; ++i)
        {
            result << run.fixture->path(QStringLiteral("batch_%1.pdf").arg(i + 1));
        }
        return result;
    }

    /// Files added and a folder scanned (the table, the status bar, a queued plan)
    static bool addFiles(ToolPagesLifetimeRun& run)
    {
        GUI* batch = gui(run);
        if (!batch || !job(run))
        {
            return false;
        }
        batch->addFiles(names(run, 3));
        Steps::settle();
        if (!gui(run) || !job(run))
        {
            return false;
        }
        gui(run)->addFolder(run.fixture->path(QStringLiteral("folder")));
        pdf::PDFOCRBatchFolderScan scan;
        scan.outcome = pdf::PDFOCRPartOutcome::done();
        scan.files = names(run, 4).mid(3);
        scan.skippedLinks = 1;
        job(run)->scanFolder(scan);
        Steps::settle();
        return gui(run) && job(run) && job(run)->getFileCount() == 4;
    }

    /// Start: the plan awaited, the question of the existing outputs, Overwrite, the run
    static bool startWithQuestion(ToolPagesLifetimeRun& run)
    {
        GUI* batch = gui(run);
        if (!batch || !job(run))
        {
            return false;
        }
        QCheckBox* skip = batch->getOutputPanel() ? batch->getOutputPanel()->getSkipExistingBox() : nullptr;
        if (skip && skip->isChecked())
        {
            skip->click();
        }
        Steps::settle();
        if (!gui(run) || !job(run) || !gui(run)->confirmWithoutRun() || !job(run))
        {
            return false;
        }
        pdf::PDFOCRBatchPlan plan = job(run)->createPlan();
        plan.filesWithExistingOutputs = 1;
        plan.existingOutputNames = QStringList({ run.fixture->path(QStringLiteral("batch_1_ocr.pdf")) });
        job(run)->deliverPlan(plan);
        QDialog* question = gui(run) ? gui(run)->getOverwriteQuestion() : nullptr;
        QPushButton* overwrite = question ? question->findChild<QPushButton*>(QStringLiteral("ocrBatchOverwrite")) : nullptr;
        if (!overwrite)
        {
            return false;
        }
        overwrite->click();
        Steps::settle();
        return gui(run) && gui(run)->isOwnRunActive();
    }

    /// The run: the polled progress, rows that change
    static bool runAndPoll(ToolPagesLifetimeRun& run)
    {
        pdftest::OcrBatchScriptedJob* scripted = job(run);
        if (!scripted)
        {
            return false;
        }
        scripted->progress.fileCount = 4;
        scripted->progress.finishedFiles = 1;
        scripted->progress.currentFile = 1;
        scripted->progress.file.phase = pdf::PDFOCRHeadlessProgress::Phase::Recognizing;
        scripted->progress.file.run.totalPages = 3;
        scripted->progress.file.run.finishedPages = 1;
        pdf::PDFOCRBatchFileRecord record = scripted->files[0];
        record.status = pdf::PDFOCRBatchFileStatus::Done;
        record.writtenFiles = QStringList({ run.fixture->path(QStringLiteral("batch_1_ocr.pdf")) });
        scripted->setRecord(0, record);
        return Steps::wait(run, [&run]() { return gui(run) && gui(run)->getLastProgress().currentFile == 1; });
    }

    /// The end: the result dialog, closed
    static bool finish(ToolPagesLifetimeRun& run)
    {
        pdftest::OcrBatchScriptedJob* scripted = job(run);
        if (!scripted)
        {
            return false;
        }
        pdf::PDFOCRBatchSummary summary;
        summary.outcome = pdf::PDFOCRPartOutcome::done();
        summary.succeededFiles = 4;
        summary.pages = 12;
        summary.firstWrittenFile = run.fixture->path(QStringLiteral("batch_1_ocr.pdf"));
        scripted->finish(summary);
        pdf::PDFAppOcrBatchResultDialog* dialog = gui(run) ? gui(run)->getResultDialog() : nullptr;
        if (!dialog || !dialog->getCloseButton())
        {
            return false;
        }
        dialog->getCloseButton()->click();
        Steps::settle();
        return gui(run) && !gui(run)->getResultDialog() && gui(run)->hasSummary();
    }

    static bool switchRegistration(ToolPagesLifetimeRun& run)
    {
        Q_UNUSED(run);

        // The reactions of the application on each switch are queued: the step waits for them, so that every run of
        // the sweep records the same emissions inside of the step (the scenario is small - two emissions falling
        // behind the step are more than the sweep tolerates)
        const bool isOff = setRegistered(false);
        Steps::settle();
        const bool isOn = setRegistered(true);
        Steps::settle();
        return isOff && isOn;
    }
};

void ToolPagesLifetimePackages::registerOcrBatchScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    using H = OcrBatchLifetimeHelper;

    ToolPagesLifetimeScenario batch;
    batch.name = QStringLiteral("ocrbatch");
    batch.toolId = H::toolId();
    batch.isOwnTab = true;
    batch.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openTab);
        steps->push_back(&H::switchRegistration);
    };
    scenarios->push_back(batch);

    // Package BATCHTAB: the batch over the scripted job
    ToolPagesLifetimeScenario run;
    run.name = QLatin1String(H::RUN_SCENARIO);
    run.toolId = H::toolId();
    run.isOwnTab = true;
    run.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openTab);
        steps->push_back(&H::addFiles);
        steps->push_back(&H::startWithQuestion);
        steps->push_back(&H::runAndPoll);
        steps->push_back(&H::finish);
    };
    scenarios->push_back(run);

    // Package WIRE: the batch over the REAL job (the tab closed while a file is recognized and while a commit is
    // written)
    ToolPagesLifetimeScenario real;
    real.name = QLatin1String(H::REAL_SCENARIO);
    real.toolId = H::toolId();
    real.isOwnTab = true;
    real.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openTab);
        steps->push_back(&H::addRealFiles);
        steps->push_back(&H::startRealAndHold);
        steps->push_back(&H::releaseAndFinish);
    };
    scenarios->push_back(real);
}
