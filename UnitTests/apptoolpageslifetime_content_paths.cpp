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

// The lifetime scenarios of Edit Content, stage E3, package P34 (the eyedropper, the row of the operations with
// paths of the card Arrange; zadani_overeni.md 8, zadani_gui.md 4.14, 4.16):
//  - contentpaths: the two squares of the document of the layers selected, Unite by the button of the card Arrange
//    (a command from the event loop, the stack built again), Undo by the session, the eyedropper started for the fill,
//    the pointer over a square, a click and a Shift+click (SetAppearance), a change of the language while the
//    eyedropper is active (order (3): the parts are built again, the tool stays), Esc, the eyedropper again for the
//    stroke and a new version of the document (reloadDocument while the eyedropper is active: the session is
//    replaced, the controller returns to Select), then the eyedropper again and Cancel (order (1)) while it is
//    active, and the tool again.
// The victims of the sweep are deleted inside of any event of a step; a step, whose part is gone, ends without a
// failure.

#include "apptoolpageslifetime.h"
#include "appdocumentfixture.h"
#include "contenttestdocuments.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontenttools_eyedropper.h"
#include "pdfappeditcontentview.h"

#include "pdfcontenteditsession.h"
#include "pdfdocumenttool_content.h"

#include <QApplication>
#include <QMouseEvent>
#include <QPointer>
#include <QToolButton>
#include <QtTest>

/// The steps of the scenario contentpaths
class ContentPathsLifetimeHelper : public ToolPagesLifetimeContentSteps
{
public:
    ContentPathsLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;

    /// The document of the layers (pdftest::AppDocumentSamples::layers: the squares (10, 10) - (60, 60) and
    /// (70, 10) - (120, 60) in the layers A and B, a text) with the developer switch on
    static pdf::PDFAppDocumentTab* openLayersDocument(pdftest::AppToolShellFixture& fixture)
    {
        if (!enableTool(fixture))
        {
            return nullptr;
        }
        return fixture.open(pdftest::AppDocumentSamples::layers(fixture.folder()));
    }

    static pdf::PDFAppEditContentCardStack* stack(const ToolPagesLifetimeRun& run)
    {
        return run.window ? run.window->findChild<pdf::PDFAppEditContentCardStack*>() : nullptr;
    }

    static pdf::PDFAppEditContentView* view(const ToolPagesLifetimeRun& run)
    {
        return run.window ? run.window->findChild<pdf::PDFAppEditContentView*>() : nullptr;
    }

    /// The paths of the shown page selected (the stack builds the cards from the event loop)
    static bool selectPaths(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        const pdf::PDFContentContainerPointer container = current ? current->getContainer() : nullptr;
        if (!container)
        {
            return true;
        }

        current->getSelection()->setNodes(pdftest::ContentTestDocuments::findNodeReferences(container, pdf::PDFContentNodeKind::Path));
        Steps::settle();
        return true;
    }

    /// Unite by the button of the card Arrange (the action runs from the event loop), then Undo
    static bool clickUnite(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentCardStack* cards = stack(run);
        Steps::click(cards ? cards->findChild<QToolButton*>(QStringLiteral("editContentArrange_path-union")) : nullptr);
        Steps::settle();

        pdf::PDFAppEditContentContext* current = context(run);
        if (current && current->getSession())
        {
            current->getSession()->undo();
        }
        Steps::settle();
        return true;
    }

    /// The eyedropper of a row is the active tool
    static void startEyedropper(ToolPagesLifetimeRun& run, const char* row)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        if (current)
        {
            pdf::PDFAppEditContentToolRequest request;
            request.argument = QString::fromLatin1(row);
            current->getToolController()->activateTool(QLatin1String(pdf::PDFAppEditContentToolIds::EYEDROPPER), request);
        }
        Steps::settle();
    }

    static bool startFillEyedropper(ToolPagesLifetimeRun& run)
    {
        startEyedropper(run, pdf::PDFAppEditContentEyedropperTool::ROW_FILL);
        return true;
    }

    static bool startStrokeEyedropper(ToolPagesLifetimeRun& run)
    {
        startEyedropper(run, pdf::PDFAppEditContentEyedropperTool::ROW_STROKE);
        return true;
    }

    /// A mouse event at a point of the page on the viewport of the canvas (nothing, when the view is gone)
    static void sendMouse(ToolPagesLifetimeRun& run, QEvent::Type type, const QPointF& pagePoint, Qt::MouseButton button, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers)
    {
        pdf::PDFAppEditContentView* canvasView = view(run);
        if (!canvasView)
        {
            return;
        }
        QWidget* viewport = canvasView->viewport();
        const QPoint position = canvasView->mapFromScene(pagePoint);
        QMouseEvent event(type, QPointF(position), viewport->mapToGlobal(QPointF(position)), button, buttons, modifiers);
        QApplication::sendEvent(viewport, &event);
    }

    /// The pointer over the first square, a click (its fill into the selection), a Shift+click (its stroke: none, a
    /// notice), the pointer away
    static bool hoverAndPick(ToolPagesLifetimeRun& run)
    {
        for (const Qt::KeyboardModifiers modifiers : { Qt::KeyboardModifiers(Qt::NoModifier), Qt::KeyboardModifiers(Qt::ShiftModifier) })
        {
            sendMouse(run, QEvent::MouseMove, QPointF(35, 35), Qt::NoButton, Qt::NoButton, modifiers);
            sendMouse(run, QEvent::MouseButtonPress, QPointF(35, 35), Qt::LeftButton, Qt::LeftButton, modifiers);
            sendMouse(run, QEvent::MouseButtonRelease, QPointF(35, 35), Qt::LeftButton, Qt::NoButton, modifiers);
            Steps::settle();
        }

        pdf::PDFAppEditContentContext* current = context(run);
        if (current)
        {
            current->getToolController()->modifiersChanged(Qt::NoModifier);
        }
        sendMouse(run, QEvent::MouseMove, QPointF(250, 300), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        Steps::settle();
        return true;
    }

    /// A change of the language while the eyedropper is active (order (3))
    static bool languageWhileActive(ToolPagesLifetimeRun& run)
    {
        sendMouse(run, QEvent::MouseMove, QPointF(35, 35), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        switchLanguage();
        return run.window != nullptr;
    }

    /// Esc of the tool (the controller: back to Select)
    static bool escape(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        if (current)
        {
            current->getToolController()->cancel();
        }
        Steps::settle();
        return true;
    }

    /// A new version of the document while the eyedropper is active (the controller returns to Select)
    static bool reloadSession(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        if (current && current->getSession())
        {
            const pdf::PDFDocument* document = current->getSession()->getDocument();
            if (document)
            {
                current->reloadDocument(pdf::PDFDocumentPointer(new pdf::PDFDocument(*document)));
            }
        }
        Steps::settle();
        return waitForContainer(run);
    }
};

/// The scenario contentpaths
class ContentPathsLifetimeScenarios
{
public:
    ContentPathsLifetimeScenarios() = delete;

    static void add(std::vector<ToolPagesLifetimeScenario>* scenarios)
    {
        using H = ContentPathsLifetimeHelper;
        using Steps = ToolPagesLifetimeSteps;

        ToolPagesLifetimeScenario paths;
        paths.name = QStringLiteral("contentpaths");
        paths.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        paths.openDocument = &H::openLayersDocument;
        paths.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::selectPaths);
            steps->push_back(&H::clickUnite);
            steps->push_back(&H::selectPaths);
            steps->push_back(&H::startFillEyedropper);
            steps->push_back(&H::hoverAndPick);
            steps->push_back(&H::languageWhileActive);
            steps->push_back(&H::escape);
            steps->push_back(&H::startStrokeEyedropper);
            steps->push_back(&H::reloadSession);
            steps->push_back(&H::selectPaths);
            steps->push_back(&H::startFillEyedropper);
            steps->push_back(&H::hoverAndPick);
            // Order (1) while the eyedropper is active: the commands of the steps ask the question of the tool
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
        };
        scenarios->push_back(paths);
    }
};

void ToolPagesLifetimePackages::registerContentPathsScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    ContentPathsLifetimeScenarios::add(scenarios);
}
