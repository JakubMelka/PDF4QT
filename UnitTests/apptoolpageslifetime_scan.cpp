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

// The lifetime scenario of Scan to PDF (GUI_overhaul/newapp_tools_scan.md 9.2) over the fake scanner: the tool opened in
// its own tab, a scan held in the middle of its second page (a victim closes the tool while the driver works), the scan
// ended and its pages removed and brought back. The packages S4 - S6 add the steps of their parts.

#include "appasyncdialogs.h"
#include "apptoolpageslifetime.h"
#include "testscannerbackend.h"

#include "pdfappcontext.h"
#include "pdfappmainwindow.h"
#include "pdfappscancanvas.h"
#include "pdfappscanlist.h"
#include "pdfappscanmenu.h"
#include "pdfappscantoolbar.h"
#include "pdfappscanworkspace.h"
#include "pdfapptoolgui_scan.h"
#include "pdfapptoolresultdialog.h"
#include "pdfapptooltab.h"
#include "pdfapptooltoolbar.h"
#include "pdfcomponentpanels.h"
#include "pdfdocumenttool_scan.h"
#include "pdfdocumenttoolshell.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QMenu>
#include <QPushButton>
#include <QtTest>

#include <memory>

/// Steps of the scenario
class ScanLifetimeHelper
{
public:
    ScanLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;

    static QString toolId() { return QString::fromLatin1(pdf::PDFDocumentToolScan::TOOL_ID); }

    /// The fake scanner of the running row
    static std::shared_ptr<TestScannerBackend>& scanner()
    {
        static std::shared_ptr<TestScannerBackend> backend;
        return backend;
    }

    /// The shell in the own tab, or in the tab of the document (the scenario "scandocument")
    static pdf::PDFDocumentToolShell* toolShell(const ToolPagesLifetimeRun& run)
    {
        return run.toolTab ? run.toolTab->getShell() : (run.tab ? pdftest::AppToolShellFixture::getShell(run.tab.data()) : nullptr);
    }

    static pdf::PDFAppScanToolGUI* gui(const ToolPagesLifetimeRun& run)
    {
        const pdf::PDFDocumentToolShell* shell = toolShell(run);
        return shell ? qobject_cast<pdf::PDFAppScanToolGUI*>(shell->getGUI()) : nullptr;
    }

    static pdf::PDFAppScanWorkspace* workspace(const ToolPagesLifetimeRun& run)
    {
        return gui(run) ? gui(run)->getWorkspace() : nullptr;
    }

    static bool openTab(ToolPagesLifetimeRun& run)
    {
        if (!run.fixture || !run.fixture->context || !run.window)
        {
            return false;
        }
        scanner() = TestScannerBackend::createStandard();
        run.fixture->context->setScannerBackend(scanner());
        run.toolTab = run.window->createToolTab(toolId(), nullptr);
        Steps::settle();
        return prepare(run);
    }

    /// The tool in the tab of the document of the run
    static bool openInDocument(ToolPagesLifetimeRun& run)
    {
        if (!run.fixture || !run.fixture->context)
        {
            return false;
        }
        scanner() = TestScannerBackend::createStandard();
        run.fixture->context->setScannerBackend(scanner());
        return Steps::openTool(run) && prepare(run);
    }

    static bool prepare(ToolPagesLifetimeRun& run)
    {
        const bool isReady = Steps::wait(run, [&run]() { return workspace(run) && workspace(run)->getPhase() == pdf::PDFAppScanWorkspace::Phase::Ready; });
        if (!isReady || !workspace(run))
        {
            return false;
        }

        // Small pages (437 x 620 pixels)
        pdf::PDFAppScanSettings settings = workspace(run)->getSettings();
        settings.source = pdf::PDFScanSource::Feeder;
        settings.resolution = 75;
        settings.paper = pdf::PDFAppScanPaper::A5;
        workspace(run)->setSettings(settings);
        Steps::settle();
        return workspace(run) != nullptr;
    }

    static bool holdScan(ToolPagesLifetimeRun& run)
    {
        scanner()->holdPages();
        scanner()->letPages(1);
        if (!workspace(run) || !workspace(run)->startScan())
        {
            return false;
        }
        return Steps::wait(run, [&run]() { return workspace(run) && workspace(run)->getPages().size() == 1; });
    }

    static bool endScan(ToolPagesLifetimeRun& run)
    {
        scanner()->releasePages();
        return Steps::wait(run, [&run]() { return workspace(run) && !workspace(run)->isScanning() && workspace(run)->getPages().size() == 3; });
    }

    static bool changePages(ToolPagesLifetimeRun& run)
    {
        if (!workspace(run) || !workspace(run)->commitPages({ }, QStringLiteral("Remove")))
        {
            return false;
        }
        Steps::settle();
        if (workspace(run))
        {
            workspace(run)->undo();
        }
        Steps::settle();
        return workspace(run) && workspace(run)->getPages().size() == 3;
    }

    // ------------------------------------------------------------------ S4: the list of the pages

    static pdf::PDFAppScanPageView* pageView(const ToolPagesLifetimeRun& run)
    {
        const pdf::PDFAppScanPageList* list = run.toolTab ? run.toolTab->findChild<pdf::PDFAppScanPageList*>() : nullptr;
        return list ? list->getView() : nullptr;
    }

    /// The first page is dragged behind the last one, then the drag of another page is still in progress
    static bool dragPages(ToolPagesLifetimeRun& run)
    {
        for (const bool isDropped : { true, false })
        {
            QPointer<pdf::PDFAppScanPageView> view = pageView(run);
            if (!view)
            {
                return false;
            }
            const quint64 firstPageId = workspace(run)->getPages().front().id;
            const QPoint start = view->visualRect(view->model()->index(0, 0)).center();
            const QPoint target = view->visualRect(view->model()->index(2, 0)).center() + QPoint(40, 0);
            QTest::mousePress(view->viewport(), Qt::LeftButton, Qt::NoModifier, start);
            if (view)
            {
                QMouseEvent event(QEvent::MouseMove, QPointF(target), QPointF(view->viewport()->mapToGlobal(target)), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
                QCoreApplication::sendEvent(view->viewport(), &event);
            }
            if (!view || !view->isToolDragActive())
            {
                return false;
            }
            if (isDropped)
            {
                QTest::mouseRelease(view->viewport(), Qt::LeftButton, Qt::NoModifier, target);
                Steps::settle();
                if (!workspace(run) || workspace(run)->getPages().back().id != firstPageId)
                {
                    return false;
                }
            }
        }
        return true;
    }

    /// The drag is canceled; the keys turn, remove and select the pages, the menu of the pages is open at the end
    static bool openPageMenu(ToolPagesLifetimeRun& run)
    {
        if (!pageView(run))
        {
            return false;
        }
        pageView(run)->cancelToolDrag();
        for (const QKeyCombination& key : { QKeyCombination(Qt::Key_F4), QKeyCombination(Qt::Key_Delete), QKeyCombination(Qt::ControlModifier, Qt::Key_A) })
        {
            if (!Steps::key(pageView(run), key.key(), key.keyboardModifiers()))
            {
                return false;
            }
            Steps::settle();
        }
        if (!workspace(run) || workspace(run)->getPages().size() != 2 || workspace(run)->getSelectedPageIds().size() != 2 || !pageView(run))
        {
            return false;
        }
        QContextMenuEvent event(QContextMenuEvent::Keyboard, QPoint(0, 0), QPoint(0, 0));
        QCoreApplication::sendEvent(pageView(run), &event);
        Steps::settle();
        return qobject_cast<QMenu*>(QApplication::activePopupWidget()) != nullptr;
    }

    /// Remove of the menu, then Undo
    static bool choosePageMenu(ToolPagesLifetimeRun& run)
    {
        QPointer<QMenu> menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        QAction* action = menu ? menu->findChild<QAction*>(QStringLiteral("scanPagesRemove")) : nullptr;
        if (!action)
        {
            return false;
        }
        QTest::mouseClick(menu.data(), Qt::LeftButton, Qt::NoModifier, menu->actionGeometry(action).center());
        Steps::settle();
        if (!workspace(run) || !workspace(run)->getPages().empty())
        {
            return false;
        }
        workspace(run)->undo();
        Steps::settle();
        if (workspace(run))
        {
            workspace(run)->undo();
        }
        Steps::settle();
        return workspace(run) && workspace(run)->getPages().size() == 3;
    }

    // ------------------------------------------------------------------ S5: the canvas

    static pdf::PDFAppScanCanvas* canvas(const ToolPagesLifetimeRun& run)
    {
        return gui(run) ? gui(run)->getCanvas() : nullptr;
    }

    static bool setSource(const ToolPagesLifetimeRun& run, pdf::PDFScanSource source)
    {
        if (workspace(run))
        {
            pdf::PDFAppScanSettings settings = workspace(run)->getSettings();
            settings.source = source;
            workspace(run)->setSettings(settings);
        }
        Steps::settle();
        return workspace(run) != nullptr;
    }

    /// The preview of the glass and a drag of the frame, which is still in progress at the end of the step
    static bool startDrag(ToolPagesLifetimeRun& run)
    {
        if (!setSource(run, pdf::PDFScanSource::Flatbed) || !workspace(run)->startPreview())
        {
            return false;
        }
        if (!Steps::wait(run, [&run]() { return canvas(run) && canvas(run)->getView() == pdf::PDFAppScanView::Preview; }))
        {
            return false;
        }
        Steps::settle();
        QPointer<pdf::PDFAppScanAreaFrame> frame = canvas(run) ? canvas(run)->getAreaFrame() : nullptr;
        if (!frame)
        {
            return false;
        }
        const QPoint center = frame->getFrameRect().center().toPoint();
        QTest::mousePress(frame.data(), Qt::LeftButton, Qt::NoModifier, center);
        if (frame)
        {
            const QPointF position(center + QPoint(20, 20));
            QMouseEvent event(QEvent::MouseMove, position, QPointF(frame->mapToGlobal(position.toPoint())), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(frame.data(), &event);
        }
        return frame && frame->isDragging();
    }

    /// The end of the drag writes the area; the preview is hidden by Esc of the canvas
    static bool endDrag(ToolPagesLifetimeRun& run)
    {
        QPointer<pdf::PDFAppScanAreaFrame> frame = canvas(run) ? canvas(run)->getAreaFrame() : nullptr;
        if (!frame)
        {
            return false;
        }
        QTest::mouseRelease(frame.data(), Qt::LeftButton, Qt::NoModifier, frame->getFrameRect().center().toPoint());
        Steps::settle();
        if (!workspace(run) || workspace(run)->getSettings().paper != pdf::PDFAppScanPaper::Custom || !canvas(run) || !canvas(run)->handleEscape())
        {
            return false;
        }
        Steps::settle();
        if (!setSource(run, pdf::PDFScanSource::Feeder))
        {
            return false;
        }
        pdf::PDFAppScanSettings settings = workspace(run)->getSettings();
        settings.paper = pdf::PDFAppScanPaper::A5;
        workspace(run)->setSettings(settings);
        Steps::settle();
        return workspace(run) != nullptr;
    }

    /// An empty feeder: the message over the page, closed by its button; then another page, whose picture is decoded
    static bool answerMessage(ToolPagesLifetimeRun& run)
    {
        if (!workspace(run) || !workspace(run)->startScan())
        {
            return false;
        }
        if (!Steps::wait(run, [&run]() { return canvas(run) && canvas(run)->getMessageView()->isVisible(); }))
        {
            return false;
        }
        Steps::settle();
        if (canvas(run))
        {
            canvas(run)->getMessageView()->getSecondaryButton()->click();
        }
        Steps::settle();
        if (!workspace(run) || workspace(run)->getScanError().isError())
        {
            return false;
        }
        const quint64 pageId = workspace(run)->getPages().back().id;
        workspace(run)->setSelection(pageId, { pageId });
        if (!canvas(run) || canvas(run)->getView() != pdf::PDFAppScanView::Page)
        {
            return false;
        }

        // The picture comes inside of this step: a victim closed by its signal in the last pass of the final settle()
        // would not be deleted any more
        return Steps::wait(run, [&run]() { return canvas(run) && !canvas(run)->getStage()->getLoader()->isLoading(); });
    }

    // ------------------------------------------------------------------ S6: the menus and Save as PDF…

    /// A click on the glass in the menu Source: the menus Resolution and Paper are made again; the menu Paper is open at
    /// the end
    static bool chooseSource(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppScanMenu* menu = gui(run) ? gui(run)->getScanToolbar()->getSourceMenu() : nullptr;
        if (!menu || !gui(run)->getToolbar()->openPanel(menu->getButton()) || !Steps::click(menu->findRow(int(pdf::PDFScanSource::Flatbed))))
        {
            return false;
        }
        Steps::settle();
        if (!workspace(run) || workspace(run)->getSettings().source != pdf::PDFScanSource::Flatbed || !gui(run))
        {
            return false;
        }
        pdf::PDFAppScanMenu* paperMenu = gui(run)->getScanToolbar()->getPaperMenu();
        return gui(run)->getToolbar()->openPanel(paperMenu->getButton()) && paperMenu->isVisible();
    }

    /// The close of the tab, "Save as PDF…" of its question: the file dialog waits over the dialog of the save
    static bool startSave(ToolPagesLifetimeRun& run)
    {
        if (QWidget* popup = QApplication::activePopupWidget())
        {
            popup->close();
        }
        Steps::settle();
        if (!run.toolTab || run.window->requestCloseTab(run.toolTab.data()) != pdf::PDFAppLeaveResult::Pending)
        {
            return false;
        }
        return pdftest::AppAsyncDialogs::answer(QStringLiteral("toolTabCloseDialog"), QStringLiteral("toolTabActionButton")) && pdftest::AppAsyncDialogs::findFileRequest();
    }

    /// The folder does not exist: the reason stands in the dialog of the save
    static bool failSave(ToolPagesLifetimeRun& run)
    {
        pdftest::AppAsyncDialogs::answerFile(run.fixture->folder() + QStringLiteral("/missing/saved.pdf"));
        return Steps::wait(run, [&run]()
        {
            const QDialog* dialog = gui(run) ? gui(run)->askIncompleteClose() : nullptr;
            const QPushButton* button = dialog ? dialog->findChild<QPushButton*>(QStringLiteral("scanSaveAnotherFile")) : nullptr;
            return button && button->isVisible();
        });
    }

    /// Keep Scanning: the leave ends, the pages stay
    static bool keepScanning(ToolPagesLifetimeRun& run)
    {
        return pdftest::AppAsyncDialogs::answer(QStringLiteral("scanSaveDialog"), QStringLiteral("scanSaveCancel")) && workspace(run) && !workspace(run)->getPages().empty();
    }

    /// One step: the window cannot be closed under the dialog of the save, so no step ends with it open (the tab deleted
    /// under it is tested by AppToolScanPanelTest::saveTabDeleted)
    static bool saveAndKeepScanning(ToolPagesLifetimeRun& run) { return startSave(run) && failSave(run) && keepScanning(run); }

    // ------------------------------------------------------------------ the run, its result and the question about the pages

    static pdf::PDFAppTab* scanTab(const ToolPagesLifetimeRun& run) { return run.toolTab ? static_cast<pdf::PDFAppTab*>(run.toolTab.data()) : run.tab.data(); }

    /// The close of the tab and Keep Scanning of its question
    static bool closeAndKeep(ToolPagesLifetimeRun& run)
    {
        const bool isOwnTab = !run.toolTab.isNull();
        if (!scanTab(run) || run.window->requestCloseTab(scanTab(run)) != pdf::PDFAppLeaveResult::Pending)
        {
            return false;
        }
        const bool isAnswered = isOwnTab ? pdftest::AppAsyncDialogs::answer(QStringLiteral("toolTabCloseDialog"), QStringLiteral("cancelButton"))
                                         : pdftest::AppAsyncDialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseKeep"));
        return isAnswered && workspace(run) && !workspace(run)->getPages().empty();
    }

    /// The close of the tab while the PDF is made: the run is stopped, the pages stay
    static bool closeWhileRunning(ToolPagesLifetimeRun& run)
    {
        if (!toolShell(run))
        {
            return false;
        }
        toolShell(run)->confirm();
        if (!toolShell(run) || toolShell(run)->getState() != pdf::PDFDocumentToolShell::State::Running || !closeAndKeep(run))
        {
            return false;
        }
        Steps::settle();
        return toolShell(run) && toolShell(run)->getState() == pdf::PDFDocumentToolShell::State::Editing;
    }

    static pdf::PDFAppToolResultDialog* runToDialog(ToolPagesLifetimeRun& run)
    {
        if (toolShell(run))
        {
            toolShell(run)->confirm();
        }
        Steps::wait(run, [&run]() { return !toolShell(run) || (toolShell(run)->getResultDialog() && toolShell(run)->getResultDialog()->isVisible()); });
        Steps::settle();
        return toolShell(run) ? toolShell(run)->getResultDialog() : nullptr;
    }

    /// Discard result: the tool with its pages, in the tab of a document after its question
    static bool discardResult(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppToolResultDialog* dialog = runToDialog(run);
        if (!dialog || !Steps::click(dialog->getDiscardButton()))
        {
            return false;
        }
        Steps::settle();
        if (pdftest::AppAsyncDialogs::findOpenDialog(QStringLiteral("toolCloseQuestion")))
        {
            pdftest::AppAsyncDialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseKeep"));
        }
        if (pdftest::AppAsyncDialogs::findOpenDialog(QStringLiteral("toolTabCloseDialog")))
        {
            pdftest::AppAsyncDialogs::answer(QStringLiteral("toolTabCloseDialog"), QStringLiteral("cancelButton"));
        }
        return workspace(run) && workspace(run)->getPages().size() == 3;
    }

    /// The accepted result: the pages are added to the document, or the new document takes the place of the own tab
    static bool acceptResult(ToolPagesLifetimeRun& run)
    {
        if (gui(run) && run.toolTab.isNull())
        {
            gui(run)->setAddedToDocument(true);
        }
        pdf::PDFAppToolResultDialog* dialog = runToDialog(run);
        if (!dialog || !Steps::click(dialog->getConfirmButton()))
        {
            return false;
        }
        const bool isClosed = Steps::wait(run, [&run]() { return !toolShell(run); });
        Steps::settle();
        return isClosed;
    }
};

void ToolPagesLifetimePackages::registerScanScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    using H = ScanLifetimeHelper;

    ToolPagesLifetimeScenario scan;
    scan.name = QStringLiteral("scan");
    scan.toolId = H::toolId();
    scan.isOwnTab = true;
    scan.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openTab);
        steps->push_back(&H::startDrag);
        steps->push_back(&H::endDrag);
        steps->push_back(&H::holdScan);
        steps->push_back(&H::endScan);
        steps->push_back(&H::changePages);
        steps->push_back(&H::dragPages);
        steps->push_back(&H::openPageMenu);
        steps->push_back(&H::choosePageMenu);
        steps->push_back(&H::answerMessage);
        steps->push_back(&H::chooseSource);
        steps->push_back(&H::saveAndKeepScanning);
    };
    scenarios->push_back(scan);

    // The run, its result and the question about the pages, in both kinds of tabs
    ToolPagesLifetimeScenario result;
    result.name = QStringLiteral("scanresult");
    result.toolId = H::toolId();
    result.isOwnTab = true;
    result.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openTab);
        steps->push_back(&H::holdScan);
        steps->push_back(&H::closeAndKeep);
        steps->push_back(&H::endScan);
        steps->push_back(&H::closeWhileRunning);
        steps->push_back(&H::discardResult);
        steps->push_back(&H::acceptResult);
    };
    scenarios->push_back(result);

    ToolPagesLifetimeScenario document;
    document.name = QStringLiteral("scandocument");
    document.toolId = H::toolId();
    document.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openInDocument);
        steps->push_back(&H::holdScan);
        steps->push_back(&H::closeAndKeep);
        steps->push_back(&H::endScan);
        steps->push_back(&H::changePages);
        steps->push_back(&H::closeWhileRunning);
        steps->push_back(&H::discardResult);
        steps->push_back(&H::acceptResult);
    };
    scenarios->push_back(document);
}
