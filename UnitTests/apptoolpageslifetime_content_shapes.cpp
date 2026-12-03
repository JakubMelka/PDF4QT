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

// The lifetime scenarios of Edit Content, stage E3, package P31 (the shape tools, the pen and the freehand tool, the
// node editing, the clipping, the cards of the nodes and of the clipping; zadani_overeni.md 8, zadani_gui.md 4.14,
// 4.16):
//  - contentshapes: the document of the layers, the tool Rectangle and a drag (AddPath, Select again), the pen: three
//    clicks (AddPath, EditPath), Backspace, a change of the language while the pen draws (order (3): the parts are
//    built again, the tool stays), Enter; the nodes of the first square (the card Node built), a drag of a node, Esc;
//    the two squares made a clipping group by the action, the card Clipping with its buttons, Release by its button;
//    the pen again and a new version of the document while it draws (the session replaced, Select again), the
//    freehand tool and a drag, then Cancel (order (1)) while the pen draws, and the tool again.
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
#include "pdfappeditcontentview.h"

#include "pdfcontenteditsession.h"
#include "pdfdocumenttool_content.h"

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPointer>
#include <QPushButton>
#include <QtTest>

/// The steps of the scenario contentshapes
class ContentShapesLifetimeHelper : public ToolPagesLifetimeContentSteps
{
public:
    ContentShapesLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;

    /// The document of the layers (the squares (10, 10) - (60, 60) and (70, 10) - (120, 60), a text)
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

    static void activate(ToolPagesLifetimeRun& run, const char* toolId, const pdf::PDFAppEditContentToolRequest& request = pdf::PDFAppEditContentToolRequest())
    {
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->getToolController()->activateTool(QString::fromLatin1(toolId), request);
        }
        Steps::settle();
    }

    /// A mouse event at a point of the page on the viewport of the canvas (nothing, when the view is gone)
    static void sendMouse(ToolPagesLifetimeRun& run, QEvent::Type type, const QPointF& pagePoint, Qt::MouseButton button, Qt::MouseButtons buttons)
    {
        pdf::PDFAppEditContentView* canvasView = view(run);
        if (!canvasView)
        {
            return;
        }
        QWidget* viewport = canvasView->viewport();
        const QPoint position = canvasView->mapFromScene(pagePoint);
        QMouseEvent event(type, QPointF(position), viewport->mapToGlobal(QPointF(position)), button, buttons, Qt::NoModifier);
        QApplication::sendEvent(viewport, &event);
    }

    static void click(ToolPagesLifetimeRun& run, const QPointF& pagePoint)
    {
        sendMouse(run, QEvent::MouseButtonPress, pagePoint, Qt::LeftButton, Qt::LeftButton);
        sendMouse(run, QEvent::MouseButtonRelease, pagePoint, Qt::LeftButton, Qt::NoButton);
        Steps::settle();
    }

    static void drag(ToolPagesLifetimeRun& run, const QPointF& from, const QPointF& to)
    {
        sendMouse(run, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        for (int i = 1; i <= 4; ++i)
        {
            sendMouse(run, QEvent::MouseMove, from + (to - from) * i / 4.0, Qt::NoButton, Qt::LeftButton);
        }
        sendMouse(run, QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
        Steps::settle();
    }

    static void key(ToolPagesLifetimeRun& run, Qt::Key key)
    {
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
            current->getToolController()->keyPress(&press);
        }
        Steps::settle();
    }

    /// The tool Rectangle and a drag on the page
    static bool drawRectangle(ToolPagesLifetimeRun& run)
    {
        activate(run, pdf::PDFAppEditContentToolIds::SHAPE_RECTANGLE);
        drag(run, QPointF(130, 150), QPointF(170, 120));
        return true;
    }

    /// The pen: three nodes (AddPath, EditPath) and Backspace
    static bool penNodes(ToolPagesLifetimeRun& run)
    {
        activate(run, pdf::PDFAppEditContentToolIds::PEN);
        click(run, QPointF(130, 80));
        click(run, QPointF(170, 80));
        click(run, QPointF(170, 100));
        key(run, Qt::Key_Backspace);
        return true;
    }

    /// A change of the language while a tool is active (order (3))
    static bool languageWhileActive(ToolPagesLifetimeRun& run)
    {
        switchLanguage();
        return run.window != nullptr;
    }

    static bool penFinish(ToolPagesLifetimeRun& run)
    {
        key(run, Qt::Key_Return);
        return true;
    }

    /// The nodes of the first square (the card Node), a drag of its corner, Esc
    static bool editNodes(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        const pdf::PDFContentContainerPointer container = current ? current->getContainer() : nullptr;
        const std::vector<pdf::PDFContentNodeReference> paths = container ? pdftest::ContentTestDocuments::findNodeReferences(container, pdf::PDFContentNodeKind::Path)
                                                                          : std::vector<pdf::PDFContentNodeReference>();
        if (paths.empty())
        {
            return true;
        }
        pdf::PDFAppEditContentToolRequest request;
        request.target = paths.front();
        activate(run, pdf::PDFAppEditContentToolIds::NODES, request);
        drag(run, QPointF(60, 60), QPointF(66, 64));
        if ((current = context(run)) != nullptr)
        {
            current->getToolController()->cancel();
        }
        Steps::settle();
        return true;
    }

    /// The two squares a clipping group (the second is the key object, the clip), its card, Release by its button
    static bool clipAndRelease(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        const pdf::PDFContentContainerPointer container = current ? current->getContainer() : nullptr;
        std::vector<pdf::PDFContentNodeReference> paths = container ? pdftest::ContentTestDocuments::findNodeReferences(container, pdf::PDFContentNodeKind::Path)
                                                                    : std::vector<pdf::PDFContentNodeReference>();
        if (paths.size() < 2)
        {
            return true;
        }
        paths.resize(2);
        current->getSelection()->setNodes(paths);
        current->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::MAKE_CLIPPING_GROUP));
        Steps::settle();

        // The group is selected (the first added node): the card Clipping with its buttons
        pdf::PDFAppEditContentCardStack* cards = stack(run);
        Steps::click(cards ? cards->findChild<QPushButton*>(QStringLiteral("editContentClippingRelease")) : nullptr);
        Steps::settle();
        return true;
    }

    /// A new version of the document while the pen draws (the session replaced, the controller returns to Select)
    static bool reloadWhilePen(ToolPagesLifetimeRun& run)
    {
        activate(run, pdf::PDFAppEditContentToolIds::PEN);
        click(run, QPointF(140, 160));
        click(run, QPointF(180, 160));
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

    /// The freehand tool and a drag
    static bool freehand(ToolPagesLifetimeRun& run)
    {
        activate(run, pdf::PDFAppEditContentToolIds::FREEHAND);
        drag(run, QPointF(130, 30), QPointF(180, 40));
        return true;
    }

    /// The pen draws: two nodes, the drawing goes on
    static bool penDrawing(ToolPagesLifetimeRun& run)
    {
        activate(run, pdf::PDFAppEditContentToolIds::PEN);
        click(run, QPointF(150, 170));
        click(run, QPointF(180, 170));
        return true;
    }
};

/// The scenario contentshapes
class ContentShapesLifetimeScenarios
{
public:
    ContentShapesLifetimeScenarios() = delete;

    static void addSteps(std::vector<ToolPagesLifetimeStep>* steps)
    {
        using H = ContentShapesLifetimeHelper;
        using Steps = ToolPagesLifetimeSteps;

        steps->push_back(&Steps::openTool);
        steps->push_back(&H::waitForContainer);
        steps->push_back(&H::drawRectangle);
        steps->push_back(&H::penNodes);
        steps->push_back(&H::languageWhileActive);
        steps->push_back(&H::penFinish);
        steps->push_back(&H::editNodes);
        steps->push_back(&H::clipAndRelease);
        steps->push_back(&H::reloadWhilePen);
        steps->push_back(&H::freehand);
        steps->push_back(&H::penDrawing);
        // Order (1) while the pen draws: the commands of the steps ask the question of the tool
        steps->push_back(&H::cancelAndReopen);
        steps->push_back(&H::waitForContainer);
    }

    static void add(std::vector<ToolPagesLifetimeScenario>* scenarios)
    {
        ToolPagesLifetimeScenario shapes;
        shapes.name = QStringLiteral("contentshapes");
        shapes.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        shapes.openDocument = &ContentShapesLifetimeHelper::openLayersDocument;
        shapes.addSteps = &ContentShapesLifetimeScenarios::addSteps;
        scenarios->push_back(shapes);
    }
};

void ToolPagesLifetimePackages::registerContentShapesScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    ContentShapesLifetimeScenarios::add(scenarios);
}
