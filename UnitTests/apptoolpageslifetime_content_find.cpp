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

// The lifetime scenario of Edit Content, stage E2, package P23 (Find and Replace: its panel over the canvas and its
// controller; the clipboard; zadani_overeni.md 8, zadani_gui.md 4.14, 4.22): contentfind - the panel shown by the action
// Find, a query typed (the count of the worker starts), the options and the scope switched, Next / Previous / Enter,
// Replace and Replace All, a change of the language with the panel open (order (3): the panel is a part of the canvas,
// the controller a service of the context), Copy / Paste / Paste in Place / Cut of the selection, a new version of the
// document without work (the controller and the clipboard service follow the new session, the count is started again),
// the close button of the panel, then Cancel (order (1)) and the tool again. The victims of the sweep are deleted inside
// of any event of a step; a step, whose part is gone, ends without a failure.

#include "apptoolpageslifetime.h"

#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentfind.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfapptoolgui_content.h"
#include "pdfapptooltoolbar.h"
#include "pdfdocumenttoolshell.h"
#include "pdfsettingdefinitions.h"

#include "pdfcomponentbuttons.h"
#include "pdffluentwidgets.h"

#include "pdfcontenteditsession.h"
#include "pdfdocumenttool_content.h"

#include <QAbstractButton>
#include <QCoreApplication>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QTranslator>
#include <QtTest>

/// A translator, which is never empty: its installation and its removal send the change of the language
class ContentFindLifetimeTranslator : public QTranslator
{
public:
    virtual bool isEmpty() const override { return false; }
};

/// The steps of the scenario contentfind
class ContentFindLifetimeHelper
{
public:
    ContentFindLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;
    using GUI = pdf::PDFAppToolGUIContent;
    using Panel = pdf::PDFAppEditContentFindPanel;

    static GUI* gui(const ToolPagesLifetimeRun& run)
    {
        pdf::PDFDocumentToolShell* shell = Steps::shell(run);
        return shell ? qobject_cast<GUI*>(shell->getGUI()) : nullptr;
    }

    static pdf::PDFAppEditContentContext* context(const ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        return current ? current->getEditContext() : nullptr;
    }

    static Panel* panel(const ToolPagesLifetimeRun& run)
    {
        return run.window ? run.window->findChild<Panel*>() : nullptr;
    }

    /// The document of the scenario with the developer switch on (the tool is registered only then, zadani.md 11.2)
    static pdf::PDFAppDocumentTab* openDocument(pdftest::AppToolShellFixture& fixture)
    {
        if (fixture.context->getSettings().setValue(pdf::PDFSettingKeys::advancedDeveloperMode(), true).isError() ||
            !pdftest::AppToolShellFixture::waitFor([]() { return pdf::PDFAppToolGUIContent::isContentToolRegistered(); }))
        {
            return nullptr;
        }
        return fixture.openDocument(3);
    }

    /// The container of the shown page is loaded
    static bool waitForContainer(ToolPagesLifetimeRun& run)
    {
        Steps::wait(run, [&run]()
        {
            pdf::PDFAppEditContentContext* current = context(run);
            return !current || current->getContainer();
        });
        Steps::settle();
        return true;
    }

    /// The action Find of the toolbar (the context runs it from the event loop): the panel is shown with the focus
    static bool showPanel(ToolPagesLifetimeRun& run)
    {
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            pdf::PDFAppEditContentFindController* controller = pdf::PDFAppEditContentFind::getController(current);
            if (controller && !controller->isPanelVisible())
            {
                current->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::FIND));
            }
        }
        Steps::settle();
        return true;
    }

    /// A query typed key by key (each key a search from the event loop and a new count of the worker), the options and
    /// the scope switched
    static bool typeQuery(ToolPagesLifetimeRun& run)
    {
        if (Panel* current = panel(run))
        {
            if (QLineEdit* field = current->getFindField())
            {
                field->setFocus();
                QTest::keyClicks(field, QStringLiteral("re"));
            }
        }
        Steps::settle();
        for (const char* name : { "editContentFindMatchCase", "editContentFindWholeWords", "editContentFindMatchCase" })
        {
            Panel* current = panel(run);
            Steps::click(current ? current->findChild<QAbstractButton*>(QLatin1String(name)) : nullptr);
            Steps::settle();
        }
        if (Panel* current = panel(run))
        {
            if (pdf::PDFSegmentedControl* scope = current->getScopeControl())
            {
                scope->setCurrentIndex(1);
            }
        }
        Steps::settle();
        return true;
    }

    /// Next, Previous and Enter in the field (All pages: a move to another page, when the count has one)
    static bool moveThroughMatches(ToolPagesLifetimeRun& run)
    {
        Panel* current = panel(run);
        Steps::click(current ? current->getNextButton() : nullptr);
        Steps::settle();
        current = panel(run);
        Steps::click(current ? current->getPreviousButton() : nullptr);
        Steps::settle();
        current = panel(run);
        if (current && current->getFindField())
        {
            QTest::keyClick(current->getFindField(), Qt::Key_Return);
        }
        Steps::settle();
        return true;
    }

    /// A replacement typed, Replace and Replace All (All pages: the pages with matches are loaded first)
    static bool replace(ToolPagesLifetimeRun& run)
    {
        if (Panel* current = panel(run))
        {
            if (QLineEdit* field = current->getReplaceField())
            {
                field->setFocus();
                QTest::keyClicks(field, QStringLiteral("x"));
            }
        }
        Steps::settle();
        Panel* current = panel(run);
        Steps::click(current ? current->getReplaceButton() : nullptr);
        Steps::settle();
        current = panel(run);
        Steps::click(current ? current->getReplaceAllButton() : nullptr);
        Steps::settle();
        return true;
    }

    /// Order (3) with the panel open: the language changes, the parts of the shell are built again, the panel of the
    /// canvas retranslates itself
    static bool changeLanguage(ToolPagesLifetimeRun& run)
    {
        ContentFindLifetimeTranslator translator;
        QCoreApplication::installTranslator(&translator);
        Steps::settle();
        QCoreApplication::removeTranslator(&translator);
        Steps::settle();
        return run.window != nullptr;
    }

    /// The objects of the page selected, Copy, Paste, Paste in Place, Cut (each from the event loop)
    static bool useClipboard(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        const pdf::PDFContentContainerPointer container = current ? current->getContainer() : nullptr;
        if (!container)
        {
            return true;
        }

        std::vector<pdf::PDFContentNodeReference> nodes;
        for (const pdf::PDFContentNodePointer& child : container->getRoot()->getChildren())
        {
            if (child->getKind() != pdf::PDFContentNodeKind::StateRun && child->getKind() != pdf::PDFContentNodeKind::Opaque && nodes.size() < 2)
            {
                nodes.push_back(pdf::PDFContentNodeReference{ container->getKey(), child->getId() });
            }
        }
        current->getSelection()->setNodes(nodes);
        Steps::settle();

        for (const char* actionId : { pdf::PDFAppEditContentActionIds::COPY, pdf::PDFAppEditContentActionIds::PASTE,
                                      pdf::PDFAppEditContentActionIds::PASTE_IN_PLACE, pdf::PDFAppEditContentActionIds::CUT })
        {
            current = context(run);
            if (current)
            {
                current->triggerAction(QString::fromLatin1(actionId));
            }
            Steps::settle();
        }
        return true;
    }

    /// A new version of the document without work (PDFAppEditContentContext::reloadDocument): the services follow the new
    /// session (sessionReplaced; the count starts again over the new document)
    static bool reloadSession(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        if (current && current->getSession() && current->getSession()->getUndoStack()->isClean())
        {
            const pdf::PDFDocument* document = current->getSession()->getDocument();
            current->reloadDocument(pdf::PDFDocumentPointer(new pdf::PDFDocument(*document)));
        }
        Steps::settle();
        return waitForContainer(run);
    }

    /// The close button of the panel
    static bool closePanel(ToolPagesLifetimeRun& run)
    {
        Panel* current = panel(run);
        Steps::click(current ? current->getCloseButton() : nullptr);
        Steps::settle();
        return true;
    }

    /// Order (1): Cancel - the shell ends the parts, then the GUI with its context and its services; then the tool opens
    /// again
    static bool cancelAndReopen(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppToolToolbar* toolbar = Steps::toolbar(run);
        if (!toolbar)
        {
            return true;
        }

        // The replacements ask the question of the tool: its action (discard the changes)
        QPointer<QTimer> answer = Steps::answerToolQuestionLater(run, QStringLiteral("toolCloseAction"));
        const bool isClicked = Steps::click(toolbar->getCancelButton());
        Steps::wait(run, [&run]() { return gui(run) == nullptr; });
        Steps::settle();
        delete answer.data();
        if (!isClicked || !run.tab || gui(run))
        {
            return true;
        }
        Steps::openTool(run);
        return true;
    }
};

/// The scenario contentfind
class ContentFindLifetimeScenarios
{
public:
    ContentFindLifetimeScenarios() = delete;

    static void add(std::vector<ToolPagesLifetimeScenario>* scenarios)
    {
        using H = ContentFindLifetimeHelper;
        using Steps = ToolPagesLifetimeSteps;

        ToolPagesLifetimeScenario find;
        find.name = QStringLiteral("contentfind");
        find.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        find.openDocument = &H::openDocument;
        find.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::showPanel);
            steps->push_back(&H::typeQuery);
            steps->push_back(&H::moveThroughMatches);
            steps->push_back(&H::changeLanguage);
            steps->push_back(&H::replace);
            steps->push_back(&H::useClipboard);
            steps->push_back(&H::reloadSession);
            steps->push_back(&H::showPanel);
            steps->push_back(&H::typeQuery);
            steps->push_back(&H::closePanel);
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
        };
        scenarios->push_back(find);
    }
};

void ToolPagesLifetimePackages::registerContentFindScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    ContentFindLifetimeScenarios::add(scenarios);
}
