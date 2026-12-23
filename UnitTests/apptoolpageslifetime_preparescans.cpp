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

// The lifetime scenario of Prepare Scanned Pages (joint stage O5 + O6 + O8, GUI_overhaul/ocr_tool/o5_o6_o8_plan.md),
// the smallest one of the skeleton: the page of the tool opened in the document tab, the tool
// unregistered and registered again while it is open (preparescans). The packages PREPPAGE and PREPVIEWS add their
// steps and scenarios to this file. The model folders of the runtime are folders of the fixture.
//
// PREPPAGE: the scenario preparescans gets the menus of the toolbar (the real session); the scenario preparescanspage
// runs the page over a scripted session (the session of the core is PREPCORE's): a row chosen, a drag of the crop with
// its release and one ended by Escape, the keys of the angle, an entry of the right panel, each menu opened and one
// item chosen, a detection with its poll and its end, the views of the canvas host, a new size of the page image, the
// registration of the tool switched under the open page.
//
// WIRE: the scenario preparescans (the real session) also uses the REAL views of PREPVIEWS in the real host (the table
// shown, a row of it chosen, the result view rendering the prepared page) and "Prepare Pages" with the question r1.7,
// the run of the shell and the result dialog r1.8 discarded.
//
// FX13c (R13c-4): the document of preparescans has a text layer from PDF4QT on its third page; after the steps of WIRE a
// detection of the REAL session runs into the next step, which changes the layer page and holds the REAL r1.7 open (its
// dialog in the canvas area of the tab, owned by the GUI), opens the close question of the tool on top of it, answers
// Keep Preparing, then Skip (the run queued after the answer) and discards r1.8 - the sweep closes the victims in each of
// these states.

#include "apptoolpageslifetime.h"

#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfappdocumentdialogs.h"
#include "pdfappocrpagedelegate.h"
#include "pdfapppreparecanvas.h"
#include "pdfapppreparelayer.h"
#include "pdfapppreparelist.h"
#include "pdfapppreparepage.h"
#include "pdfapppreparepanel.h"
#include "pdfappprepareresult.h"
#include "pdfapppreparetable.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfapptoolgui_preparescans.h"
#include "pdfapptoolresultdialog.h"
#include "pdfdocumenttoolshell.h"
#include "pdfmessagebox.h"
#include "pdffluentwidgets.h"
#include "pdfsettingdefinitions.h"

#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumenttool_preparescans.h"
#include "pdfocrmodel.h"
#include "pdfocrruntime.h"
#include "pdfocrtextlayerwriter.h"

#include <QtTest>
#include <QAction>
#include <QDir>
#include <QMenu>
#include <QPushButton>
#include <QToolButton>

/// A session of the scenario preparescanspage: the pages of the revision with their settings, the checked pages, a
/// detection that runs until the step ends it
class PrepareScansLifetimeSession : public pdf::PDFScanPreparationSession
{
public:
    explicit PrepareScansLifetimeSession(QObject* parent) : pdf::PDFScanPreparationSession(parent) { }

    using Settings = pdf::PDFScanPreparationPageSettings;

    virtual pdf::PDFOCRPartOutcome setRevision(pdf::PDFOCRRevisionEnvironmentPointer environment, const pdf::PDFOCRDocumentFacts& facts) override
    {
        Q_UNUSED(facts);
        ++m_revision;
        m_settings.assign(size_t(environment ? environment->getPageCount() : 0), Settings());
        Q_EMIT revisionChanged();
        return pdf::PDFOCRPartOutcome::done();
    }

    virtual quint64 getRevision() const override { return m_revision; }
    virtual pdf::PDFInteger getPageCount() const override { return pdf::PDFInteger(m_settings.size()); }
    virtual pdf::PDFScanPreparationDefaults getDefaults() const override { return m_defaults; }
    virtual pdf::PDFOCRPartOutcome setDefaults(const pdf::PDFScanPreparationDefaults& defaults) override
    {
        m_defaults = defaults;
        Q_EMIT pagesChanged();
        return pdf::PDFOCRPartOutcome::done();
    }
    virtual std::set<pdf::PDFInteger> getCheckedPages() const override { return m_checked; }
    virtual bool isPageChecked(pdf::PDFInteger pageIndex) const override { return m_checked.count(pageIndex) > 0; }
    virtual pdf::PDFOCRPartOutcome setCheckedPages(const std::set<pdf::PDFInteger>& pages) override
    {
        m_checked = pages;
        Q_EMIT pagesChanged();
        return pdf::PDFOCRPartOutcome::done();
    }
    virtual Settings getPageSettings(pdf::PDFInteger pageIndex) const override
    {
        return pageIndex >= 0 && pageIndex < getPageCount() ? m_settings[size_t(pageIndex)] : Settings();
    }
    virtual pdf::PDFOCRPartOutcome checkPageSettings(pdf::PDFInteger pageIndex, const Settings& settings) const override
    {
        Q_UNUSED(settings);
        return pageIndex >= 0 && pageIndex < getPageCount() ? pdf::PDFOCRPartOutcome::done() : pdf::PDFOCRPartOutcome::refused(QStringLiteral("No such page."));
    }
    virtual pdf::PDFOCRPartOutcome setPageSettings(pdf::PDFInteger pageIndex, const Settings& settings) override
    {
        const pdf::PDFOCRPartOutcome outcome = checkPageSettings(pageIndex, settings);
        if (outcome.isDone())
        {
            m_settings[size_t(pageIndex)] = settings;
            Q_EMIT pageChanged(pageIndex);
        }
        return outcome;
    }
    virtual pdf::PDFOCRPartOutcome copyToCheckedPages(pdf::PDFInteger sourcePage, pdf::PDFScanPreparationCopy what, int* changedPages, int* refusedPages) override
    {
        Q_UNUSED(sourcePage);
        Q_UNUSED(what);
        *changedPages = int(m_checked.size());
        *refusedPages = 0;
        Q_EMIT pagesChanged();
        return pdf::PDFOCRPartOutcome::done();
    }
    virtual pdf::PDFOCRPartOutcome resetPages(const std::vector<pdf::PDFInteger>& pages) override
    {
        Q_UNUSED(pages);
        Q_EMIT pagesChanged();
        return pdf::PDFOCRPartOutcome::done();
    }
    virtual pdf::PDFScanPreparationPageFacts getPageFacts(pdf::PDFInteger pageIndex) const override
    {
        pdf::PDFScanPreparationPageFacts facts;
        facts.pageIndex = pageIndex;
        facts.visibleSize = QSizeF(595.0, 842.0);
        facts.outputRects[0] = QRectF(0.0, 0.0, 595.0, 842.0);
        return facts;
    }
    virtual pdf::PDFOCRPartOutcome startDetection(const std::vector<pdf::PDFInteger>& pages) override
    {
        m_progress = pdf::PDFScanPreparationDetectionProgress();
        m_progress.isRunning = true;
        m_progress.totalPages = int(pages.size());
        return pdf::PDFOCRPartOutcome::done();
    }
    virtual void stopDetection() override { m_progress.isStopping = m_progress.isRunning; }
    virtual bool isDetecting() const override { return m_progress.isRunning; }
    virtual pdf::PDFScanPreparationDetectionProgress getDetectionProgress() const override { return m_progress; }
    virtual void cancel() override { m_progress = pdf::PDFScanPreparationDetectionProgress(); }

    /// A page detected (the poll sees it)
    void advanceDetection() { m_progress.finishedPages = qMin(m_progress.finishedPages + 1, m_progress.totalPages); }

    /// The end of the detection, as the session tells it
    void finishDetection()
    {
        m_progress = pdf::PDFScanPreparationDetectionProgress();
        Q_EMIT detectionFinished();
    }

private:
    quint64 m_revision = 0;
    std::vector<Settings> m_settings;
    std::set<pdf::PDFInteger> m_checked = { 0, 1, 2 };
    pdf::PDFScanPreparationDefaults m_defaults;
    pdf::PDFScanPreparationDetectionProgress m_progress;
};

/// Helpers of the scenario of Prepare Scanned Pages
class PrepareScansLifetimeHelper
{
public:
    PrepareScansLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;
    using GUI = pdf::PDFAppToolGUIPrepareScans;

    static GUI* gui(const ToolPagesLifetimeRun& run)
    {
        pdf::PDFDocumentToolShell* shell = Steps::shell(run);
        return shell ? qobject_cast<GUI*>(shell->getGUI()) : nullptr;
    }

    /// The registration of the tools of the recognition (one call registers all three, stage O7)
    static bool setRegistered(bool isRegistered)
    {
        pdf::PDFAppToolGUIOcr::registerOcrTools(isRegistered);
        return GUI::isPrepareScansToolRegistered() == isRegistered;
    }

    /// The model folders of the fixture (through the runtime, before anything reads them), then the tool
    static bool openTool(ToolPagesLifetimeRun& run)
    {
        pdf::PDFOCRRuntime* runtime = run.fixture && run.fixture->context ? run.fixture->context->getOcrRuntime() : nullptr;
        if (!runtime || runtime->setModelDirectories(run.fixture->path(QStringLiteral("ocr-models-user")), run.fixture->path(QStringLiteral("ocr-models-built-in"))) != pdf::PDFOCRRuntimeRefusal::None)
        {
            return false;
        }

        if (!setRegistered(true) || !Steps::openTool(run))
        {
            return false;
        }

        Steps::settle();
        return gui(run) && gui(run)->getSession();
    }

    static bool switchRegistration(ToolPagesLifetimeRun& run)
    {
        // The reactions of the tab on each switch are queued: the step waits for them, so that every run of the
        // sweep records the same emissions inside of the step (the scenario is small - two emissions falling behind
        // the step are more than the sweep tolerates)
        Q_UNUSED(run);
        const bool isOff = setRegistered(false);
        Steps::settle();
        const bool isOn = setRegistered(true);
        Steps::settle();
        return isOff && isOn;
    }

    // ------------------------------------------------------------------ PREPPAGE

    /// The tool over the scripted session of the scenario (the factory is set only for the opening)
    static bool openScriptedTool(ToolPagesLifetimeRun& run)
    {
        GUI::setSessionFactory([](QObject* parent) -> pdf::PDFScanPreparationSession* { return new PrepareScansLifetimeSession(parent); });
        const bool isOpen = openTool(run);
        GUI::setSessionFactory(GUI::SessionFactory());
        return isOpen && session(run);
    }

    static PrepareScansLifetimeSession* session(const ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        return current ? dynamic_cast<PrepareScansLifetimeSession*>(current->getSession()) : nullptr;
    }

    /// Each menu of the toolbar opened and closed by Escape (the real session: those enabled)
    static bool openMenus(ToolPagesLifetimeRun& run)
    {
        using Button = pdf::PDFAppPreparePageToolbar::Button;
        for (const Button button : { Button::Detect, Button::Grid, Button::Copy, Button::Reset })
        {
            GUI* current = gui(run);
            pdf::PDFAppPreparePageToolbar* toolbar = current ? qobject_cast<pdf::PDFAppPreparePageToolbar*>(current->getToolbarZone()) : nullptr;
            if (!toolbar)
            {
                return true;
            }
            QPointer<QMenu> menu = toolbar->openMenu(button);
            Steps::settle();
            if (menu)
            {
                Steps::key(menu.data(), Qt::Key_Escape);
                Steps::settle();
            }
        }
        return true;
    }

    /// An item of Copy to checked chosen (its slot is queued after the menu)
    static bool chooseMenuItem(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        pdf::PDFAppPreparePageToolbar* toolbar = current ? qobject_cast<pdf::PDFAppPreparePageToolbar*>(current->getToolbarZone()) : nullptr;
        QPointer<QMenu> menu = toolbar ? toolbar->openMenu(pdf::PDFAppPreparePageToolbar::Button::Copy) : nullptr;
        if (!menu)
        {
            return false;
        }
        Steps::settle();
        if (menu && !menu->actions().isEmpty())
        {
            menu->actions().constFirst()->trigger();
        }
        if (menu)
        {
            menu->close();
        }
        Steps::settle();
        return true;
    }

    /// A row of the list chosen (the page follows from the event loop)
    static bool chooseRow(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        pdf::PDFAppPreparePagesPanel* pages = current ? qobject_cast<pdf::PDFAppPreparePagesPanel*>(current->getPagesZone()) : nullptr;
        if (!pages)
        {
            return false;
        }
        pages->getView()->setCurrentIndex(pages->getModel()->getIndex(1));
        Steps::settle();
        return true;
    }

    /// A drag of the crop with its release, then one ended by Escape
    static bool dragCrop(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        QPointer<pdf::PDFAppPreparePageCanvas> canvas = current ? current->getPageCanvas() : nullptr;
        if (!canvas || canvas->getPageRect().isEmpty())
        {
            return false;
        }

        const QPoint start = canvas->getPageToWidget().map(QPointF(595.0, 842.0)).toPoint();
        QTest::mousePress(canvas.data(), Qt::LeftButton, Qt::NoModifier, start);
        if (canvas)
        {
            QTest::mouseMove(canvas.data(), start - QPoint(30, 30));
        }
        if (canvas)
        {
            QTest::mouseRelease(canvas.data(), Qt::LeftButton, Qt::NoModifier, start - QPoint(30, 30));
        }
        Steps::settle();
        if (canvas)
        {
            QTest::mousePress(canvas.data(), Qt::LeftButton, Qt::NoModifier, start - QPoint(30, 30));
        }
        if (canvas)
        {
            QTest::mouseMove(canvas.data(), start - QPoint(50, 50));
        }
        if (canvas)
        {
            Steps::key(canvas.data(), Qt::Key_Escape);
        }
        if (canvas)
        {
            QTest::mouseRelease(canvas.data(), Qt::LeftButton, Qt::NoModifier, start - QPoint(50, 50));
        }
        Steps::settle();
        return true;
    }

    /// The keys of the angle on the canvas
    static bool rotateByKeys(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        QPointer<pdf::PDFAppPreparePageCanvas> canvas = current ? current->getPageCanvas() : nullptr;
        if (!canvas)
        {
            return false;
        }
        Steps::key(canvas.data(), Qt::Key_BracketRight);
        if (canvas)
        {
            Steps::key(canvas.data(), Qt::Key_BracketLeft, Qt::ShiftModifier);
        }
        Steps::settle();
        return true;
    }

    /// An entry of the angle in the right panel
    static bool enterAngle(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        pdf::PDFAppPrepareSettingsPanel* panel = current ? qobject_cast<pdf::PDFAppPrepareSettingsPanel*>(current->getPanelZone()) : nullptr;
        QPointer<pdf::PDFDoubleSpinBox> angle = panel ? panel->getAngleSpin() : nullptr;
        if (!angle)
        {
            return false;
        }
        angle->setFocus();
        angle->selectAll();
        QTest::keyClicks(angle.data(), QStringLiteral("1.5"));
        if (angle)
        {
            Steps::key(angle.data(), Qt::Key_Return);
        }
        Steps::settle();
        return true;
    }

    /// A detection: started, a page polled, ended by the session
    static bool detect(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        if (!current || !current->startDetection().isDone())
        {
            return false;
        }
        Steps::settle();
        if (PrepareScansLifetimeSession* scripted = session(run))
        {
            scripted->advanceDetection();
        }
        Steps::wait(run, [&run]() { GUI* now = gui(run); return !now || now->getDetectionProgress().finishedPages > 0; });
        if (PrepareScansLifetimeSession* scripted = session(run))
        {
            scripted->finishDetection();
        }
        Steps::settle();
        return true;
    }

    /// A view of the table given to the host, shown and hidden by its button
    static bool switchViews(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        pdf::PDFAppPrepareCanvasHost* host = current ? current->getCanvasHost() : nullptr;
        pdf::PDFAppPreparePageToolbar* toolbar = current ? qobject_cast<pdf::PDFAppPreparePageToolbar*>(current->getToolbarZone()) : nullptr;
        if (!host || !toolbar)
        {
            return false;
        }
        host->setView(pdf::PDFAppPrepareViewKind::Table, new QWidget());
        QPointer<QToolButton> button = toolbar->getButton(pdf::PDFAppPreparePageToolbar::Button::TableView);
        Steps::settle();
        if (button)
        {
            Steps::click(button.data());
        }
        if (button)
        {
            Steps::click(button.data());
        }
        Steps::settle();
        return true;
    }

    // ------------------------------------------------------------------ WIRE

    /// The REAL views of PREPVIEWS in the host over the real session: the table shown by its button, a row of it chosen
    /// (the page of the tool follows from the event loop), the result view shown while it renders the prepared page,
    /// then the page view again
    static bool useRealViews(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        pdf::PDFAppPreparePageToolbar* toolbar = current ? qobject_cast<pdf::PDFAppPreparePageToolbar*>(current->getToolbarZone()) : nullptr;
        if (!toolbar || !current->getTableView() || !current->getResultView())
        {
            return false;
        }

        QPointer<QToolButton> tableButton = toolbar->getButton(pdf::PDFAppPreparePageToolbar::Button::TableView);
        if (tableButton)
        {
            Steps::click(tableButton.data());
        }
        Steps::settle();
        current = gui(run);
        QPointer<pdf::PDFAppPrepareTableView> table = current ? current->getTableView() : nullptr;
        if (table && table->getModel()->rowCount() > 1)
        {
            table->getTree()->setCurrentIndex(table->getModel()->index(1, 0));
        }
        Steps::settle();

        current = gui(run);
        toolbar = current ? qobject_cast<pdf::PDFAppPreparePageToolbar*>(current->getToolbarZone()) : nullptr;
        QPointer<QToolButton> resultButton = toolbar ? toolbar->getButton(pdf::PDFAppPreparePageToolbar::Button::ResultView) : nullptr;
        if (resultButton)
        {
            Steps::click(resultButton.data());
        }
        Steps::wait(run, [&run]()
        {
            GUI* now = gui(run);
            const pdf::PDFAppPrepareResultView* result = now ? now->getResultView() : nullptr;
            return !result || result->getState() == pdf::PDFAppPrepareResultView::State::Shown || result->getState() == pdf::PDFAppPrepareResultView::State::Refused;
        });
        current = gui(run);
        if (current && current->getResultView() && current->getCanvasHost() && current->getCanvasHost()->getCurrentKind() == pdf::PDFAppPrepareViewKind::Result &&
            current->getResultView()->getState() != pdf::PDFAppPrepareResultView::State::Shown)
        {
            // The discovery run (no victim) shows the rendered output page
            return false;
        }
        if (resultButton)
        {
            Steps::click(resultButton.data());
        }
        Steps::settle();
        return true;
    }

    // ------------------------------------------------------------------ FX13c (R13c-4)

    /// The document of the scenario preparescans: the three pages of the fixture, the third one with a text layer from
    /// PDF4QT (written by PDFOCRTextLayerWriter, its marker), so that "Prepare Pages" with a change of that page opens
    /// the REAL question r1.7
    static pdf::PDFAppDocumentTab* openLayerDocument(pdftest::AppToolShellFixture& fixture)
    {
        const QString samplePath = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("LifetimeSample.pdf"), 3);
        pdf::PDFDocumentReader reader(nullptr, nullptr, false, false);
        const pdf::PDFDocument sample = reader.readFromFile(samplePath);
        if (reader.getReadingResult() != pdf::PDFDocumentReader::Result::OK)
        {
            return nullptr;
        }

        pdf::PDFOCRPageResult result;
        result.pageIndex = 2;
        result.state = pdf::PDFOCRPageState::Done;
        result.provenance.engineId = QStringLiteral("test");
        pdf::PDFOCRBlock block;
        block.id = result.allocateId();
        pdf::PDFOCRLine line;
        line.id = result.allocateId();
        pdf::PDFOCRWord word;
        word.id = result.allocateId();
        word.text = QStringLiteral("Layer");
        word.originalText = word.text;
        word.quad = pdf::PDFOCRQuad::fromRect(QRectF(40, 40, 60, 20));
        line.words.push_back(word);
        line.updateGeometryFromWords();
        block.lines.push_back(line);
        block.updateGeometryFromLines();
        result.blocks.push_back(block);

        pdf::PDFDocumentModifier modifier(&sample);
        pdf::PDFOCRTextLayerWriter::PageRequest request;
        request.pageIndex = 2;
        request.result = result;
        pdf::PDFOCRTextLayerWriter::apply(modifier.getBuilder(), &sample, { request }, pdf::PDFOCRTextLayerWriter::Options());
        modifier.finalize();
        pdf::PDFDocument layered = *modifier.getDocument();
        const QString path = QDir(fixture.folder()).filePath(QStringLiteral("LifetimeLayer.pdf"));
        if (!pdftest::AppDocumentSamples::write(layered, path))
        {
            return nullptr;
        }

        pdf::PDFAppDocumentTab* tab = fixture.open(path);
        if (!tab || !pdftest::AppToolShellFixture::waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }))
        {
            return nullptr;
        }
        return tab;
    }

    /// A detection of the REAL session (its worker, the task runner of the session): two checked pages; the step ends
    /// while the work runs - its end comes in the next step
    static bool detectReal(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        pdf::PDFScanPreparationSession* session = current ? current->getSession() : nullptr;
        if (!session || session->getPageCount() < 2 || !session->setCheckedPages({ 0, 1 }).isDone())
        {
            return false;
        }
        current = gui(run);
        if (!current || !current->startDetection().isDone())
        {
            // The discovery run (no victim) starts the detection
            return !current;
        }

        // THE STEP ENDS WHILE THE WORK RUNS: the end of the detection comes by the event loop, which has not run since
        // the start - the step after this one (and the end of the application of the victim "end") meets a running
        // detection. Without the victim the tool must still be there.
        current = gui(run);
        return !current || (current->isOwnRunActive() && current->getSession() && current->getSession()->isDetecting());
    }

    /// "Prepare Pages" with the REAL question r1.7 open: the page with the text layer changed (a manual crop), the
    /// detection of the step before waited for, the question shown; Cancel of the shell opens its close question on top
    /// of r1.7 (two dialogs), answered Keep Preparing; then Skip These Pages - the run is queued after the answer (the
    /// gap the sweep closes too), the result dialog r1.8 discarded, the question of the settings answered Keep Preparing
    static bool confirmWithLayerQuestion(ToolPagesLifetimeRun& run)
    {
        Steps::wait(run, [&run]() { GUI* now = gui(run); return !now || !now->isOwnRunActive(); });
        GUI* current = gui(run);
        pdf::PDFScanPreparationSession* session = current ? current->getSession() : nullptr;
        if (!session || !Steps::shell(run))
        {
            return !current;
        }
        if (session->getPageCount() < 3)
        {
            return false;
        }
        pdf::PDFScanPreparationPageSettings settings = session->getPageSettings(2);
        const QSizeF size = session->getPageFacts(2).visibleSize;
        settings.cropMode = pdf::PDFScanPreparationPageSettings::CropMode::Manual;
        settings.manualCrop = QRectF(size.width() * 0.1, size.height() * 0.1, size.width() * 0.6, size.height() * 0.6);
        settings.isCropEdited = true;
        if (!session->setPageSettings(2, settings).isDone())
        {
            return false;
        }
        Steps::settle();

        current = gui(run);
        pdf::PDFDocumentToolShell* shell = Steps::shell(run);
        if (!current || !shell)
        {
            return true;
        }
        if (!current->isConfirmEnabled())
        {
            return false;
        }
        shell->confirm();
        Steps::wait(run, [&run]()
        {
            GUI* now = gui(run);
            const pdf::PDFAppPrepareLayerQuestion* question = now ? now->getLayerQuestion() : nullptr;
            return !now || (question && question->getDialog() && question->getDialog()->isVisible());
        });
        current = gui(run);
        QPointer<pdf::PDFAppPrepareLayerQuestion> question = current ? current->getLayerQuestion() : nullptr;
        if (current && (!question || !question->getDialog()))
        {
            // The discovery run (no victim) must reach the open r1.7
            return false;
        }
        Steps::settle();

        // The close question of the tool on top of the open r1.7
        shell = Steps::shell(run);
        if (shell && gui(run))
        {
            shell->cancel();
        }
        Steps::wait(run, [&run]() { GUI* now = gui(run); return !now || (now->getGenericCloseQuestion() && now->getGenericCloseQuestion()->isVisible()); });
        current = gui(run);
        if (current && !current->getGenericCloseQuestion())
        {
            return false;
        }
        if (current && current->getGenericCloseQuestion())
        {
            current->getGenericCloseQuestion()->reject();
        }
        Steps::settle();

        // Skip These Pages: the answer, then the queued run of the shell
        current = gui(run);
        question = current ? current->getLayerQuestion() : nullptr;
        pdf::PDFAppDocumentChoiceDialog* dialog = question ? question->getDialog() : nullptr;
        QPushButton* skip = dialog ? dialog->findChild<QPushButton*>(QLatin1String(pdf::PDFAppPrepareLayerQuestion::SKIP_NAME)) : nullptr;
        if (current && !skip)
        {
            // Keep Preparing left the question open
            return false;
        }
        if (skip)
        {
            skip->click();
        }
        Steps::wait(run, [&run]()
        {
            pdf::PDFDocumentToolShell* now = Steps::shell(run);
            return !now || now->getResultDialog();
        });
        shell = Steps::shell(run);
        if (shell && gui(run) && !shell->getResultDialog())
        {
            return false;
        }
        if (shell && shell->getResultDialog())
        {
            shell->getResultDialog()->reject();
        }
        Steps::wait(run, [&run]() { GUI* now = gui(run); return !now || now->getGenericCloseQuestion(); });
        current = gui(run);
        if (current && current->getGenericCloseQuestion())
        {
            current->getGenericCloseQuestion()->reject();
        }
        Steps::settle();
        return true;
    }

    /// "Prepare Pages" over the real session: a page straightened, the question of r1.7 (no page with a text layer: it
    /// answers Skip from the event loop), the run of the shell, the result dialog r1.8 discarded and the question of the
    /// settings answered Keep Preparing
    static bool confirmAndDiscard(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        pdf::PDFScanPreparationSession* session = current ? current->getSession() : nullptr;
        pdf::PDFDocumentToolShell* shell = Steps::shell(run);
        if (!session || !shell || session->getPageCount() <= 0)
        {
            return false;
        }
        pdf::PDFScanPreparationPageSettings settings = session->getPageSettings(0);
        settings.isDeskewOn = true;
        settings.deskewAngle = 1.0;
        if (!session->setPageSettings(0, settings).isDone())
        {
            return false;
        }
        Steps::settle();

        shell = Steps::shell(run);
        if (!shell || !gui(run))
        {
            return true;
        }
        if (!gui(run)->isConfirmEnabled())
        {
            return false;
        }
        shell->confirm();
        Steps::wait(run, [&run]()
        {
            pdf::PDFDocumentToolShell* now = Steps::shell(run);
            return !now || now->getResultDialog();
        });
        shell = Steps::shell(run);
        if (shell && gui(run) && !shell->getResultDialog())
        {
            // The discovery run (no victim) must reach the result dialog
            return false;
        }
        if (shell && shell->getResultDialog())
        {
            shell->getResultDialog()->reject();
        }
        Steps::wait(run, [&run]() { GUI* now = gui(run); return !now || now->getGenericCloseQuestion(); });
        current = gui(run);
        if (current && current->getGenericCloseQuestion())
        {
            current->getGenericCloseQuestion()->reject();
        }
        Steps::settle();
        return true;
    }

    /// A new size of the canvas asks for a new image of the page
    static bool resizeCanvas(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        QPointer<pdf::PDFAppPreparePageCanvas> canvas = current ? current->getPageCanvas() : nullptr;
        if (!canvas)
        {
            return false;
        }
        canvas->resize(canvas->size() - QSize(17, 11));
        Steps::settle();
        return true;
    }
};

void ToolPagesLifetimePackages::registerPrepareScansScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    using H = PrepareScansLifetimeHelper;

    ToolPagesLifetimeScenario prepare;
    prepare.name = QStringLiteral("preparescans");
    prepare.toolId = QString::fromLatin1(pdf::PDFDocumentToolPrepareScans::TOOL_ID);

    // FX13c (R13c-4): the third page has a text layer from PDF4QT, so the confirm flow opens the REAL r1.7
    prepare.openDocument = &H::openLayerDocument;
    prepare.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openTool);
        steps->push_back(&H::switchRegistration);
        steps->push_back(&H::openMenus);

        // WIRE: the real views in the real host and the confirm flow with the real session
        steps->push_back(&H::useRealViews);
        steps->push_back(&H::confirmAndDiscard);

        // FX13c (R13c-4): a detection of the real session that ends in the next step, then r1.7 open with the close
        // question of the tool on top of it, the answer and its queued run
        steps->push_back(&H::detectReal);
        steps->push_back(&H::confirmWithLayerQuestion);
    };
    scenarios->push_back(prepare);

    // PREPPAGE: the page over a scripted session
    ToolPagesLifetimeScenario page;
    page.name = QStringLiteral("preparescanspage");
    page.toolId = QString::fromLatin1(pdf::PDFDocumentToolPrepareScans::TOOL_ID);
    page.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openScriptedTool);
        steps->push_back(&H::chooseRow);
        steps->push_back(&H::dragCrop);
        steps->push_back(&H::rotateByKeys);
        steps->push_back(&H::enterAngle);
        steps->push_back(&H::openMenus);
        steps->push_back(&H::chooseMenuItem);
        steps->push_back(&H::detect);
        steps->push_back(&H::switchViews);
        steps->push_back(&H::resizeCanvas);
        steps->push_back(&H::switchRegistration);
    };
    scenarios->push_back(page);
}
