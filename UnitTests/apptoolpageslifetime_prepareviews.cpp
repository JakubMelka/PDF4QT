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

// The lifetime scenario of the views of Prepare Scanned Pages (joint stage O5 + O6 + O8, package PREPVIEWS): the
// table view, the result view and the question of the text layer in a plain host of the test inside of the canvas zone
// of the page of the tool (the package WIRE puts them into the canvas host of the page later), over a scripted session
// (prepareviewstestsession.h, a child of the host): a cell edited and written, a cell edited when a new revision comes,
// a render answered, the signals of the session, the question opened and closed by a new revision, answered by its
// button, the views retired, the session deleted before the views (prepareviews). The test deletes the victims of
// every step from every signal, so each state is also left with the page, the shell, the tab or the window closed
// under it. The model folders of the runtime are folders of the fixture.

#include "apptoolpageslifetime.h"
#include "prepareviewstestsession.h"

#include "pdfappcontext.h"
#include "pdfappdocumentdialogs.h"
#include "pdfapppreparelayer.h"
#include "pdfappprepareresult.h"
#include "pdfapppreparetable.h"
#include "pdfapptoolgui_preparescans.h"
#include "pdfdocumenttoolshell.h"
#include "pdfsettingdefinitions.h"

#include "pdfdocumenttool_preparescans.h"
#include "pdfocrruntime.h"

#include <QtTest>
#include <QPushButton>
#include <QVBoxLayout>

/// Helpers of the scenario of the views of Prepare Scanned Pages
class PrepareViewsLifetimeHelper
{
public:
    PrepareViewsLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;
    using GUI = pdf::PDFAppToolGUIPrepareScans;

    static GUI* gui(const ToolPagesLifetimeRun& run)
    {
        pdf::PDFDocumentToolShell* shell = Steps::shell(run);
        return shell ? qobject_cast<GUI*>(shell->getGUI()) : nullptr;
    }

    static QWidget* host(const ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        QWidget* canvas = current ? current->getCanvasZone() : nullptr;
        return canvas ? canvas->findChild<QWidget*>(QStringLiteral("prepareViewsHost"), Qt::FindDirectChildrenOnly) : nullptr;
    }

    static PrepareViewsTestSession* session(const ToolPagesLifetimeRun& run)
    {
        QWidget* hostWidget = host(run);
        QObject* object = hostWidget ? hostWidget->findChild<QObject*>(QStringLiteral("prepareViewsSession"), Qt::FindDirectChildrenOnly) : nullptr;
        return dynamic_cast<PrepareViewsTestSession*>(object);
    }

    static pdf::PDFAppPrepareTableView* table(const ToolPagesLifetimeRun& run)
    {
        QWidget* hostWidget = host(run);
        return hostWidget ? hostWidget->findChild<pdf::PDFAppPrepareTableView*>() : nullptr;
    }

    static pdf::PDFAppPrepareResultView* result(const ToolPagesLifetimeRun& run)
    {
        QWidget* hostWidget = host(run);
        return hostWidget ? hostWidget->findChild<pdf::PDFAppPrepareResultView*>() : nullptr;
    }

    /// The developer setting (the registration of the tool follows it)
    static bool setDeveloperMode(ToolPagesLifetimeRun& run, bool isOn)
    {
        if (!run.fixture || !run.fixture->context || run.fixture->context->getSettings().setValue(pdf::PDFSettingKeys::advancedDeveloperMode(), isOn).isError())
        {
            return false;
        }
        return pdftest::AppToolShellFixture::waitFor([isOn]() { return GUI::isPrepareScansToolRegistered() == isOn; });
    }

    /// The model folders of the fixture, the developer setting, then the tool
    static bool openTool(ToolPagesLifetimeRun& run)
    {
        pdf::PDFOCRRuntime* runtime = run.fixture && run.fixture->context ? run.fixture->context->getOcrRuntime() : nullptr;
        if (!runtime || runtime->setModelDirectories(run.fixture->path(QStringLiteral("ocr-models-user")), run.fixture->path(QStringLiteral("ocr-models-built-in"))) != pdf::PDFOCRRuntimeRefusal::None)
        {
            return false;
        }

        if (!setDeveloperMode(run, true) || !Steps::openTool(run))
        {
            return false;
        }

        Steps::settle();
        return gui(run) && gui(run)->getCanvasZone();
    }

    /// Four detected pages: page 2 straightened, page 3 split side by side and cropped; page 4 with a text layer
    static void setPages(PrepareViewsTestSession* scripted)
    {
        scripted->setPages(4);
        for (size_t i = 0; i < 4; ++i)
        {
            scripted->facts[i].isDetected = true;
            scripted->facts[i].isScan = true;
            scripted->facts[i].detectedSkew = 0.25 * double(i);
        }
        scripted->settings[1].isDeskewOn = true;
        scripted->settings[1].deskewAngle = 0.25;
        scripted->facts[1].isChanged = true;
        scripted->facts[1].isStraightened = true;
        scripted->facts[2].isChanged = true;
        scripted->facts[2].isSplit = true;
        scripted->facts[2].isCropped = true;
        scripted->facts[2].outputPageCount = 2;
        scripted->facts[3].firstOutputPage = 4;
        scripted->settings[2].splitMode = pdf::PDFScanPreparationPageSettings::SplitMode::SideBySide;
        scripted->facts[3].isChanged = true;
        scripted->facts[3].warnings = quint32(pdf::PDFScanPreparationWarning::OwnTextLayer);
        scripted->forecast.outcome = pdf::PDFOCRPartOutcome::done();
        scripted->forecast.changedPages = 3;
    }

    /// The host in the canvas zone with the scripted session, the table view and the result view; the result view
    /// asks its render
    static bool openViews(ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        QWidget* canvas = current ? current->getCanvasZone() : nullptr;
        if (!canvas)
        {
            return false;
        }

        QWidget* hostWidget = new QWidget(canvas);
        hostWidget->setObjectName(QStringLiteral("prepareViewsHost"));
        PrepareViewsTestSession* scripted = new PrepareViewsTestSession(hostWidget);
        scripted->setObjectName(QStringLiteral("prepareViewsSession"));
        setPages(scripted);
        QVBoxLayout* layout = new QVBoxLayout(hostWidget);
        pdf::PDFAppPrepareTableView* tableView = new pdf::PDFAppPrepareTableView(scripted, hostWidget);
        pdf::PDFAppPrepareResultView* resultView = new pdf::PDFAppPrepareResultView(scripted, hostWidget);
        layout->addWidget(tableView);
        layout->addWidget(resultView);
        hostWidget->resize(900, 700);
        hostWidget->show();
        tableView->setCurrentPage(1);
        resultView->setCurrentPage(2);
        Steps::settle();
        return session(run) && !session(run)->previewRequests.empty();
    }

    /// The applied skew of a row edited by the keyboard and written (F2, a value, Enter)
    static bool editCell(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppPrepareTableView* tableView = table(run);
        if (!tableView)
        {
            return false;
        }

        QPointer<pdf::PDFAppPrepareTableTree> tree = tableView->getTree();
        tree->setFocus();
        Steps::key(tree, Qt::Key_F2);
        QPointer<pdf::PDFDoubleSpinBox> editor = tree ? tree->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("prepareTableSkewEditor")) : nullptr;
        if (editor)
        {
            editor->setValue(0.5);
            Steps::key(editor, Qt::Key_Return);
        }
        Steps::settle();
        return true;
    }

    /// A cell edited when a new revision comes: the editor closes without its commit
    static bool revisionWhileEditing(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppPrepareTableView* tableView = table(run);
        if (!tableView)
        {
            return false;
        }

        QPointer<pdf::PDFAppPrepareTableTree> tree = tableView->getTree();
        tree->setFocus();
        Steps::key(tree, Qt::Key_F2);
        QPointer<pdf::PDFDoubleSpinBox> editor = tree ? tree->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("prepareTableSkewEditor")) : nullptr;
        if (editor)
        {
            editor->setValue(1.0);
        }
        if (PrepareViewsTestSession* scripted = session(run))
        {
            scripted->newRevision();
        }
        Steps::settle();
        return true;
    }

    /// The awaited render answered (two output pages), then the page asked again by a change of its settings
    static bool answerPreview(ToolPagesLifetimeRun& run)
    {
        PrepareViewsTestSession* scripted = session(run);
        if (!scripted || scripted->previewRequests.empty())
        {
            return false;
        }

        Q_EMIT scripted->previewFinished(scripted->createPreview(2));
        Steps::settle();
        if (PrepareViewsTestSession* again = session(run))
        {
            Q_EMIT again->pageChanged(2);
        }
        Steps::settle();
        return true;
    }

    /// The signals of the session: one page, more pages, a sort of the table
    static bool sessionSignals(ToolPagesLifetimeRun& run)
    {
        PrepareViewsTestSession* scripted = session(run);
        if (!scripted)
        {
            return false;
        }

        Q_EMIT scripted->pageChanged(1);
        Q_EMIT scripted->pagesChanged();
        if (pdf::PDFAppPrepareTableView* tableView = table(run))
        {
            tableView->getModel()->sort(pdf::PDFAppPrepareTableModel::DetectedSkewColumn, Qt::DescendingOrder);
        }
        Steps::settle();
        return true;
    }

    /// The question of the text layer opened (page 4 has the layer) and left open
    static bool askQuestion(ToolPagesLifetimeRun& run)
    {
        PrepareViewsTestSession* scripted = session(run);
        QWidget* hostWidget = host(run);
        if (!scripted || !hostWidget)
        {
            return false;
        }

        scripted->layerPages = { 3 };
        pdf::PDFOCRDocumentFacts facts;
        facts.hasSignatures = true;
        pdf::PDFAppPrepareLayerQuestion::ask(scripted, facts, hostWidget);
        Steps::settle();
        return true;
    }

    /// A new revision with the question open: the question closes with Cancel
    static bool revisionClosesQuestion(ToolPagesLifetimeRun& run)
    {
        PrepareViewsTestSession* scripted = session(run);
        if (!scripted)
        {
            return false;
        }

        scripted->newRevision();
        Steps::settle();
        return true;
    }

    /// The question asked again and answered by "Skip These Pages"
    static bool answerQuestion(ToolPagesLifetimeRun& run)
    {
        PrepareViewsTestSession* scripted = session(run);
        QWidget* hostWidget = host(run);
        if (!scripted || !hostWidget)
        {
            return false;
        }

        QPointer<pdf::PDFAppPrepareLayerQuestion> question = pdf::PDFAppPrepareLayerQuestion::ask(scripted, pdf::PDFOCRDocumentFacts(), hostWidget);
        Steps::settle();
        pdf::PDFAppDocumentChoiceDialog* dialog = question ? question->getDialog() : nullptr;
        QPushButton* skip = dialog ? dialog->findChild<QPushButton*>(QLatin1String(pdf::PDFAppPrepareLayerQuestion::SKIP_NAME)) : nullptr;
        if (skip)
        {
            Steps::click(skip);
        }
        Steps::settle();
        return true;
    }

    /// The table view retired while a cell is edited, the result view while a render is awaited
    static bool retireViews(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppPrepareTableView* tableView = table(run);
        pdf::PDFAppPrepareResultView* resultView = result(run);
        if (!tableView || !resultView)
        {
            return false;
        }

        QPointer<pdf::PDFAppPrepareTableTree> tree = tableView->getTree();
        tree->setFocus();
        Steps::key(tree, Qt::Key_F2);
        if (pdf::PDFAppPrepareResultView* current = result(run))
        {
            current->setCurrentPage(1);
        }
        Steps::settle();

        if (pdf::PDFAppPrepareTableView* current = table(run))
        {
            pdf::PDFDeferredDeletion::retire(current);
        }
        if (pdf::PDFAppPrepareResultView* current = result(run))
        {
            pdf::PDFDeferredDeletion::retire(current);
        }
        if (PrepareViewsTestSession* scripted = session(run))
        {
            Q_EMIT scripted->pageChanged(1);
            Q_EMIT scripted->previewFinished(scripted->createPreview(1));
        }
        Steps::settle();
        return true;
    }

    /// New views over the session, then the session deleted before them (its question open), then the host retired
    static bool sessionFirst(ToolPagesLifetimeRun& run)
    {
        QWidget* hostWidget = host(run);
        PrepareViewsTestSession* scripted = session(run);
        if (!hostWidget || !scripted)
        {
            return false;
        }

        QPointer<QWidget> hostGuard(hostWidget);
        pdf::PDFAppPrepareTableView* tableView = new pdf::PDFAppPrepareTableView(scripted, hostWidget);
        pdf::PDFAppPrepareResultView* resultView = new pdf::PDFAppPrepareResultView(scripted, hostWidget);
        hostWidget->layout()->addWidget(tableView);
        hostWidget->layout()->addWidget(resultView);
        tableView->show();
        resultView->show();
        resultView->setCurrentPage(0);

        // The victim may have closed inside the emissions of the view: the host is fetched again
        hostWidget = host(run);
        scripted = session(run);
        if (hostWidget && scripted)
        {
            pdf::PDFAppPrepareLayerQuestion::ask(scripted, pdf::PDFOCRDocumentFacts(), hostWidget);
        }
        Steps::settle();

        // The session is no retirable: a plain delete is its end
        if (PrepareViewsTestSession* current = session(run))
        {
            delete current;
        }
        Steps::settle();
        if (hostGuard)
        {
            pdf::PDFDeferredDeletion::retire(hostGuard.data());
        }
        Steps::settle();
        return true;
    }
};

void ToolPagesLifetimePackages::registerPrepareViewsScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    using H = PrepareViewsLifetimeHelper;

    ToolPagesLifetimeScenario views;
    views.name = QStringLiteral("prepareviews");
    views.toolId = QString::fromLatin1(pdf::PDFDocumentToolPrepareScans::TOOL_ID);
    views.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openTool);
        steps->push_back(&H::openViews);
        steps->push_back(&H::editCell);
        steps->push_back(&H::revisionWhileEditing);
        steps->push_back(&H::answerPreview);
        steps->push_back(&H::sessionSignals);
        steps->push_back(&H::askQuestion);
        steps->push_back(&H::revisionClosesQuestion);
        steps->push_back(&H::answerQuestion);
        steps->push_back(&H::retireViews);
        steps->push_back(&H::sessionFirst);
    };
    scenarios->push_back(views);
}
