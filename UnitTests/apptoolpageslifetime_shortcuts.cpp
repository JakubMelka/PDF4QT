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

// The lifetime scenario of the dialog Keyboard shortcuts (shortcuts): over Optimize Structure the dialog is opened by
// the button of the toolbar, searched, walked by the keyboard, a shortcut of the user is stored while it is open (the
// refresh from the event loop) and it is closed by Esc; then it is opened by Ctrl+/ and the tool is closed under it -
// the dialog stays with the tab and shows the document - and "Change shortcuts..." leaves to Settings.

#include "apptoolpageslifetime.h"

#include "pdfappcommand.h"
#include "pdfappcontext.h"
#include "pdfappdocumenttab.h"
#include "pdfappmainwindow.h"
#include "pdfappshortcutsdialog.h"
#include "pdfapptooltoolbar.h"
#include "pdfcomponentbuttons.h"
#include "pdfdocumenttoolshell.h"
#include "pdffluentwidgets.h"
#include "pdfshortcutrepository.h"

#include <QtTest>
#include <QPushButton>
#include <QToolButton>

/// Helpers of the scenario of the dialog Keyboard shortcuts
class ShortcutsLifetimeHelper
{
public:
    ShortcutsLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;
    using Dialog = pdf::PDFAppShortcutsDialog;

    /// The dialog of the window of the run, nullptr = none
    static Dialog* dialog(const ToolPagesLifetimeRun& run)
    {
        return run.window ? run.window->findChild<Dialog*>(QString(), Qt::FindDirectChildrenOnly) : nullptr;
    }

    /// The button with the keyboard of the toolbar of the tool
    static bool openByButton(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppToolToolbar* toolbar = Steps::toolbar(run);
        const bool isClicked = toolbar && Steps::click(toolbar->getShortcutsButton());
        Steps::settle();
        return isClicked && dialog(run);
    }

    /// The search writes the rows again, Down walks them, a cleared search brings all of them back
    static bool searchAndWalk(ToolPagesLifetimeRun& run)
    {
        QPointer<Dialog> current = dialog(run);
        if (!current)
        {
            return false;
        }
        current->getSearchField()->setText(QStringLiteral("ctrl s"));
        Steps::settle();
        if (current && current->getSearchField())
        {
            Steps::key(current->getSearchField(), Qt::Key_Down);
        }
        Steps::settle();
        if (current && current->getSearchField())
        {
            current->getSearchField()->clear();
        }
        Steps::settle();
        return current;
    }

    /// Settings of another window: the shortcut of a command changes under the dialog, then it is the default again
    static bool changeShortcut(ToolPagesLifetimeRun& run)
    {
        for (const QString& keys : { QStringLiteral("Ctrl+Shift+J"), QString() })
        {
            if (!run.fixture || !run.fixture->context || run.fixture->context->getShortcuts().setShortcut(pdf::PDFAppCommands::saveAs(), keys).isError())
            {
                return false;
            }
            Steps::settle();
        }
        return !run.fixture->context->getShortcuts().resetShortcut(pdf::PDFAppCommands::saveAs()).isError() && dialog(run);
    }

    static bool closeByEscape(ToolPagesLifetimeRun& run)
    {
        QPointer<Dialog> current = dialog(run);
        const bool isPressed = current && Steps::key(current, Qt::Key_Escape);
        Steps::settle();
        return isPressed && !current;
    }

    /// The command (Ctrl+/) of the window
    static bool openByCommand(ToolPagesLifetimeRun& run)
    {
        QAction* action = run.window ? run.window->getCommandAction(pdf::PDFAppCommands::shortcuts()) : nullptr;
        if (!action || !action->isEnabled())
        {
            return false;
        }
        action->trigger();
        Steps::settle();
        return dialog(run);
    }

    /// The tool is closed (its Cancel) under the open dialog, which shows the document then
    static bool closeTool(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppToolToolbar* toolbar = Steps::toolbar(run);
        const bool isClicked = toolbar && Steps::click(toolbar->getCancelButton());
        Steps::wait(run, [&run]() { return !Steps::shell(run); });
        Steps::settle();
        QPointer<Dialog> current = dialog(run);
        return isClicked && current && Steps::wait(run, [&current]() { return !current || !current->getList().isTool; });
    }

    /// "Change shortcuts..." closes the dialog, then the tab goes to Settings
    static bool changeInSettings(ToolPagesLifetimeRun& run)
    {
        QPointer<Dialog> current = dialog(run);
        const bool isClicked = current && Steps::click(current->getChangeLink());
        Steps::settle();
        return isClicked && !current;
    }
};

void ToolPagesLifetimePackages::registerShortcutsScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    using H = ShortcutsLifetimeHelper;

    ToolPagesLifetimeScenario shortcuts;
    shortcuts.name = QStringLiteral("shortcuts");
    shortcuts.toolId = QStringLiteral("optimize.structure");
    shortcuts.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&ToolPagesLifetimeSteps::openTool);
        steps->push_back(&H::openByButton);
        steps->push_back(&H::searchAndWalk);
        steps->push_back(&H::changeShortcut);
        steps->push_back(&H::closeByEscape);
        steps->push_back(&H::openByCommand);
        steps->push_back(&H::closeTool);
        steps->push_back(&H::changeInSettings);
    };
    scenarios->push_back(shortcuts);
}
