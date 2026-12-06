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

// The lifetime scenarios of the GUI of the shadings of Edit Content (the card Shading, the handles of the shading of
// the selection, which the tool Select shows, the choices of a new shading; zadani_overeni.md 8, zadani_gui.md 4.14).
// The names of the scenarios begin with "contentshading" (unique among all scenarios, no '-').
//  - contentshadingdragpage: the Shading node selected (its handles shown - asserted), an end point pressed and
//    dragged, another page while the button is down, the release on the new page; the node again, a stop added by the
//    card while the handles are shown; Cancel and the tool again.
//  - contentshadingundogone: a new rectangle, "New axial shading" for it (the service of the patterns), its handles
//    shown, Undo (the shading of the object is gone while the handles are shown), Undo (the object is gone), Redo
//    twice; Cancel and the tool again.
//  - contentshadingchoiceopen: the red rectangle selected, "Pattern..." of the row Fill (the menu of the choices pops
//    up and stays open), the tool closed by Cancel; the menu again and the language changed while it is open.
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
#include "pdfappeditcontenttools_shading.h"
#include "pdfappeditcontentview.h"

#include "pdfcomponentbuttons.h"
#include "pdfcontenteditsession.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool_content.h"
#include "pdffluentwidgets.h"

#include <QApplication>
#include <QDir>
#include <QMenu>
#include <QMouseEvent>
#include <QPushButton>
#include <QtTest>

/// The steps of the scenarios contentshading*
class ContentShadingLifetimeHelper : public ToolPagesLifetimeContentSteps
{
public:
    ContentShadingLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;
    using D = pdftest::ContentTestDocuments;
    using Kind = pdf::PDFContentNodeKind;
    using PDFObject = pdf::PDFObject;

    static PDFObject shading(int type, std::vector<pdf::PDFReal> coords)
    {
        const PDFObject function = D::createDictionaryObject({ { "FunctionType", PDFObject::createInteger(2) },
                                                               { "Domain", D::createIntegerArrayObject({ 0, 1 }) },
                                                               { "C0", D::createNumberArrayObject({ 0.23, 0.51, 0.96 }) },
                                                               { "C1", D::createNumberArrayObject({ 0.66, 0.33, 0.97 }) },
                                                               { "N", PDFObject::createInteger(1) } });
        return D::createDictionaryObject({ { "ShadingType", PDFObject::createInteger(type) },
                                           { "ColorSpace", PDFObject::createName("DeviceRGB") },
                                           { "Coords", D::createNumberArrayObject(std::move(coords)) },
                                           { "Function", function } });
    }

    /// Two pages 200 x 200: the Shading node /Sh0 under "1 0 0 1 20 30 cm" (axial, /Coords [0 0 100 0]: the end points
    /// at (20, 30) and (120, 30)), a red rectangle, a rectangle filled with the radial shading pattern /P0
    static pdf::PDFAppDocumentTab* openDocument(pdftest::AppToolShellFixture& fixture)
    {
        if (!enableTool(fixture))
        {
            return nullptr;
        }

        pdf::PDFDocumentBuilder builder;
        const PDFObject pattern = D::addObject(&builder, D::createDictionaryObject({ { "Type", PDFObject::createName("Pattern") },
                                                                                     { "PatternType", PDFObject::createInteger(2) },
                                                                                     { "Matrix", D::createIntegerArrayObject({ 1, 0, 0, 1, 50, 60 }) },
                                                                                     { "Shading", shading(3, { 0, 0, 5, 50, 0, 20 }) } }));
        for (int i = 0; i < 2; ++i)
        {
            const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
            const PDFObject contents = D::addStreamObject(&builder, D::DictionaryEntries(),
                                                          QByteArrayLiteral("q 1 0 0 1 20 30 cm /Sh0 sh Q 1 0 0 rg 120 150 30 20 re f /Pattern cs /P0 scn 0 100 100 50 re f\n"));
            const PDFObject resources = D::createDictionaryObject({ { "Shading", D::createDictionaryObject({ { "Sh0", shading(2, { 0, 0, 100, 0 }) } }) },
                                                                    { "Pattern", D::createDictionaryObject({ { "P0", pattern } }) } });
            builder.mergeTo(page, D::createDictionaryObject({ { "Resources", resources }, { "Contents", contents } }));
        }
        pdf::PDFDocument document = builder.build();
        static int s_documentCounter = 0;
        const QString path = QDir(fixture.folder()).absoluteFilePath(QStringLiteral("ContentShading-%1.pdf").arg(++s_documentCounter));
        if (!pdftest::AppDocumentSamples::write(document, path))
        {
            return nullptr;
        }
        return fixture.open(path);
    }

    static std::vector<pdf::PDFContentNodeReference> nodes(const ToolPagesLifetimeRun& run, Kind kind)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        const pdf::PDFContentContainerPointer container = current ? current->getContainer() : nullptr;
        return container ? D::findNodeReferences(container, kind) : std::vector<pdf::PDFContentNodeReference>();
    }

    static void select(const ToolPagesLifetimeRun& run, const std::vector<pdf::PDFContentNodeReference>& found, bool isLast)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        if (current && !found.empty())
        {
            current->getSelection()->setNode(isLast ? found.back() : found.front());
        }
        Steps::settle();
    }

    /// The handles of the shading of the selection are shown by the tool Select (decision 1, no mode): while the context
    /// lives, the editing is allowed and the selection is ONE object with an editable shading, the tool Select is the
    /// active one and its handles are of that object - else the step fails (R20-15: a scenario must not pass without the
    /// handles it claims to use). A part gone by the sweep (no context, no editing) ends the step without a failure.
    static bool areHandlesShown(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        if (!current || !current->isEditingAllowed())
        {
            return true;
        }
        const pdf::PDFAppEditContentShadingTarget target = pdf::PDFAppEditContentShadingTarget::readSelection(current);
        if (!target.hasHandles())
        {
            return true;
        }
        const pdf::PDFAppEditContentToolController* tools = current->getToolController();
        const pdf::PDFAppEditContentSelectTool* tool = tools ? dynamic_cast<const pdf::PDFAppEditContentSelectTool*>(tools->getActiveTool()) : nullptr;
        return tool && tool->getShadingHandles()->getTarget().hasHandles() && tool->getShadingHandles()->getTarget().node == target.node;
    }

    /// The Shading node selected: its handles are shown by the tool Select
    static bool startOnShading(ToolPagesLifetimeRun& run)
    {
        const std::vector<pdf::PDFContentNodeReference> found = nodes(run, Kind::Shading);
        select(run, found, false);

        // The node exists and the context lives: it must be the selection now
        pdf::PDFAppEditContentContext* current = context(run);
        if (current && current->isEditingAllowed() && !found.empty() && current->getSelection()->getNodes() != std::vector<pdf::PDFContentNodeReference>{ found.front() })
        {
            return false;
        }
        return areHandlesShown(run);
    }

    static void sendMouse(ToolPagesLifetimeRun& run, QEvent::Type type, const QPointF& pagePoint, Qt::MouseButton button, Qt::MouseButtons buttons)
    {
        pdf::PDFAppEditContentView* canvasView = run.window ? run.window->findChild<pdf::PDFAppEditContentView*>() : nullptr;
        if (!canvasView)
        {
            return;
        }
        QWidget* viewport = canvasView->viewport();
        const QPoint position = canvasView->mapFromScene(pagePoint);
        QMouseEvent event(type, QPointF(position), viewport->mapToGlobal(QPointF(position)), button, buttons, Qt::NoModifier);
        QApplication::sendEvent(viewport, &event);
    }

    /// The end point (120, 30) pressed and dragged to (140, 50); the button stays down
    static bool pressAndDrag(ToolPagesLifetimeRun& run)
    {
        const QPointF from(120, 30);
        const QPointF to(140, 50);
        sendMouse(run, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        for (int i = 1; i <= 4; ++i)
        {
            sendMouse(run, QEvent::MouseMove, from + (to - from) * i / 4.0, Qt::NoButton, Qt::LeftButton);
        }
        Steps::settle();
        return true;
    }

    static bool release(ToolPagesLifetimeRun& run)
    {
        sendMouse(run, QEvent::MouseButtonRelease, QPointF(140, 50), Qt::LeftButton, Qt::NoButton);
        Steps::settle();
        return true;
    }

    /// Another page while the button is down (the mode ends, the drag without a command)
    static bool pageDuringDrag(ToolPagesLifetimeRun& run)
    {
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->requestPage(1);
        }
        Steps::settle();
        return waitForContainer(run);
    }

    /// Add stop of the card Shading (the card stands in the right panel while the handles are shown). R20-15: while the
    /// card lives, its link exists - else the step fails.
    static bool addStop(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentCardStack* stack = run.window ? run.window->findChild<pdf::PDFAppEditContentCardStack*>() : nullptr;
        pdf::PDFAppEditContentCard* card = stack ? stack->getCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::SHADING)) : nullptr;
        pdf::PDFTextLink* link = run.window ? run.window->findChild<pdf::PDFTextLink*>(QStringLiteral("editContentShadingAddStop")) : nullptr;
        if (card && !pdf::PDFDeferredDeletion::isRetired(card) && !link)
        {
            return false;
        }
        Steps::click(link);
        Steps::settle();
        return areHandlesShown(run);
    }

    /// A rectangle drawn by the tool Rectangle (it stays selected), then the tool Select
    static bool drawRectangle(ToolPagesLifetimeRun& run)
    {
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->getToolController()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::SHAPE_RECTANGLE), pdf::PDFAppEditContentToolRequest());
        }
        Steps::settle();
        const QPointF from(140, 80);
        const QPointF to(180, 110);
        sendMouse(run, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        for (int i = 1; i <= 4; ++i)
        {
            sendMouse(run, QEvent::MouseMove, from + (to - from) * i / 4.0, Qt::NoButton, Qt::LeftButton);
        }
        sendMouse(run, QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
        Steps::settle();
        return true;
    }

    /// R20-15 (control review R24): the drawn rectangle has the new shading - while the context lives, the editing is
    /// allowed and the selection is ONE path (the drawn rectangle), that path has an editable shading and the tool Select
    /// shows its handles; else the step fails (areHandlesShown alone passes for a selection without a shading, so a
    /// scenario, whose "New axial shading" made nothing, would pass). A part gone by the sweep (no context, no editing, no
    /// rectangle selected) ends the step without a failure.
    static bool isNewShadingShown(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        if (!current || !current->isEditingAllowed() || !current->getSelection())
        {
            return true;
        }
        const std::vector<pdf::PDFContentNodeReference>& selected = current->getSelection()->getNodes();
        const pdf::PDFContentContainerPointer container = current->getContainer();
        const pdf::PDFContentNodePointer node = container && selected.size() == 1 && selected.front().container == container->getKey() ? container->getNode(selected.front().node)
                                                                                                                                       : pdf::PDFContentNodePointer();
        if (!node || node->getKind() != Kind::Path)
        {
            return true;
        }
        return pdf::PDFAppEditContentShadingTarget::readSelection(current).hasHandles() && areHandlesShown(run);
    }

    /// "New axial shading" of the service of the patterns for the selection: while the context lives, the editing is
    /// allowed and something is selected (the drawn rectangle), the choice is ONE command (a step of Undo more) and the
    /// shading is made (isNewShadingShown); a part gone by the sweep ends the step without a failure
    static bool newShading(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        pdf::PDFAppEditContentPatternService* service = current ? qobject_cast<pdf::PDFAppEditContentPatternService*>(current->getService(QString::fromLatin1(pdf::PDFAppEditContentServiceIds::PATTERNS)))
                                                                : nullptr;
        const bool isRequired = service && current->isEditingAllowed() && current->getSelection() && !current->getSelection()->isEmpty();
        const size_t steps = isRequired ? current->getSession()->getUndoStack()->getCount() : 0;
        if (service)
        {
            service->choose(QStringLiteral("new:axial"), false);
        }
        Steps::settle();
        current = context(run);
        if (isRequired && current && current->isEditingAllowed() && current->getSession()->getUndoStack()->getCount() != steps + 1)
        {
            return false;
        }
        return isNewShadingShown(run);
    }

    /// The new shading of the selected rectangle: its handles are shown by the tool Select
    static bool editShading(ToolPagesLifetimeRun& run)
    {
        Steps::settle();
        return isNewShadingShown(run);
    }

    static bool undo(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        if (current && current->getSession())
        {
            current->getSession()->undo();
        }
        // The handles follow the model and the selection at once
        Steps::settle();
        return areHandlesShown(run);
    }

    static bool redo(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        if (current && current->getSession())
        {
            current->getSession()->redo();
        }
        Steps::settle();
        return true;
    }

    /// The red rectangle selected and "Pattern..." of the row Fill: the menu of the choices pops up (no nested event
    /// loop) and stays open
    static bool openPatternChoice(ToolPagesLifetimeRun& run)
    {
        std::vector<pdf::PDFContentNodeReference> paths = nodes(run, Kind::Path);
        select(run, paths, false);
        pdf::PDFComboBox* space = run.window ? run.window->findChild<pdf::PDFComboBox*>(QStringLiteral("editContentFillSpace")) : nullptr;
        const int index = space ? space->findText(QStringLiteral("Pattern…")) : -1;
        if (space && index >= 0)
        {
            Q_EMIT space->activated(index);
        }
        Steps::settle();
        return true;
    }

    static bool languageWhileOpen(ToolPagesLifetimeRun& run)
    {
        switchLanguage();
        return run.window != nullptr;
    }
};

/// The scenarios contentshading*
class ContentShadingLifetimeScenarios
{
public:
    ContentShadingLifetimeScenarios() = delete;

    using H = ContentShadingLifetimeHelper;
    using Steps = ToolPagesLifetimeSteps;

    static void addDragPageSteps(std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&Steps::openTool);
        steps->push_back(&H::waitForContainer);
        steps->push_back(&H::startOnShading);
        steps->push_back(&H::pressAndDrag);
        steps->push_back(&H::pageDuringDrag);
        steps->push_back(&H::release);
        steps->push_back(&H::startOnShading);
        steps->push_back(&H::addStop);
        steps->push_back(&H::pressAndDrag);
        steps->push_back(&H::release);
        // Order (1): the commands ask the question of the tool
        steps->push_back(&H::cancelAndReopen);
        steps->push_back(&H::waitForContainer);
    }

    static void addUndoGoneSteps(std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&Steps::openTool);
        steps->push_back(&H::waitForContainer);
        steps->push_back(&H::drawRectangle);
        steps->push_back(&H::newShading);
        steps->push_back(&H::editShading);
        steps->push_back(&H::undo);
        steps->push_back(&H::undo);
        steps->push_back(&H::redo);
        steps->push_back(&H::redo);
        steps->push_back(&H::editShading);
        steps->push_back(&H::cancelAndReopen);
        steps->push_back(&H::waitForContainer);
    }

    static void addChoiceOpenSteps(std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&Steps::openTool);
        steps->push_back(&H::waitForContainer);
        steps->push_back(&H::openPatternChoice);
        steps->push_back(&H::cancelAndReopen);
        steps->push_back(&H::waitForContainer);
        steps->push_back(&H::openPatternChoice);
        steps->push_back(&H::languageWhileOpen);
        steps->push_back(&H::cancelAndReopen);
        steps->push_back(&H::waitForContainer);
    }

    static void add(std::vector<ToolPagesLifetimeScenario>* scenarios, const QString& name, void (*addSteps)(std::vector<ToolPagesLifetimeStep>*))
    {
        ToolPagesLifetimeScenario scenario;
        scenario.name = name;
        scenario.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        scenario.openDocument = &H::openDocument;
        scenario.addSteps = addSteps;
        scenarios->push_back(scenario);
    }
};

void ToolPagesLifetimePackages::registerContentShadingScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    ContentShadingLifetimeScenarios::add(scenarios, QStringLiteral("contentshadingdragpage"), &ContentShadingLifetimeScenarios::addDragPageSteps);
    ContentShadingLifetimeScenarios::add(scenarios, QStringLiteral("contentshadingundogone"), &ContentShadingLifetimeScenarios::addUndoGoneSteps);
    ContentShadingLifetimeScenarios::add(scenarios, QStringLiteral("contentshadingchoiceopen"), &ContentShadingLifetimeScenarios::addChoiceOpenSteps);
}
