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

// The lifetime scenarios of Edit Content, stage E4, package P42 (the service and the tab Layers, the cards Layer and
// Layer and tag, Move to Layer; zadani_overeni.md 8, zadani_gui.md 4.14). The names begin with "contentlayers":
//  - contentlayersdelete: the job of the counts started and the session replaced while it runs (reloadDocument: the
//    job is canceled, never waited for), the first layer selected, Delete Layer... (the uses collected in a worker,
//    the dialog opened), the tool closed with the dialog open (order (1)), the tool again;
//  - contentlayersassign: the paths selected, Move to Layer of the first layer (from the event loop), Undo, the layer
//    hidden in the editor while the scene is built again, a change of the language (the parts are built again), the
//    first layer renamed in its row and the session replaced while the field is open (the field is canceled, the layer
//    of the new session selected: its status text and its marks on the canvas), a new layer row requested and the tool
//    closed while its name is edited.
// The victims of the sweep are deleted inside of any event of a step; a step, whose part is gone, ends without a
// failure.

#include "apptoolpageslifetime.h"
#include "appdocumentfixture.h"
#include "contenttestdocuments.h"

#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentpanels_layers.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"

#include "pdfcontenteditsession.h"
#include "pdfcontentlayers.h"
#include "pdfdocumenttool_content.h"

#include <QLineEdit>
#include <QPointer>
#include <QtTest>

/// The steps of the scenarios of the layers
class ContentLayersLifetimeHelper : public ToolPagesLifetimeContentSteps
{
public:
    ContentLayersLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;

    /// The document of the layers (pdftest::AppDocumentSamples::layers: two squares in the layers A and B, a text)
    static pdf::PDFAppDocumentTab* openLayersDocument(pdftest::AppToolShellFixture& fixture)
    {
        if (!enableTool(fixture))
        {
            return nullptr;
        }
        return fixture.open(pdftest::AppDocumentSamples::layers(fixture.folder()));
    }

    static pdf::PDFAppEditContentLayersService* service(const ToolPagesLifetimeRun& run)
    {
        return pdf::PDFAppEditContentLayersService::find(context(run));
    }

    /// The first layer of the model (not valid: none, the model is not read yet)
    static pdf::PDFObjectReference firstLayer(const ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentLayersService* layers = service(run);
        const pdf::PDFContentLayersModelPointer model = layers ? layers->getModel() : nullptr;
        return model && !model->getLayers().empty() ? model->getLayers().front().reference : pdf::PDFObjectReference();
    }

    /// The model of the layers is read (the request of the service answers from the event loop)
    static bool waitForLayers(ToolPagesLifetimeRun& run)
    {
        for (int i = 0; i < 200 && service(run) && !service(run)->getModel(); ++i)
        {
            QTest::qWait(10);
        }
        return true;
    }

    /// The job of the counts runs, while the session is replaced (a new version of the document without work)
    static bool countAndReload(ToolPagesLifetimeRun& run)
    {
        if (pdf::PDFAppEditContentLayersService* layers = service(run))
        {
            layers->startCounts();
        }
        pdf::PDFAppEditContentContext* current = context(run);
        if (current && current->getSession() && current->getSession()->getDocument())
        {
            current->reloadDocument(pdf::PDFDocumentPointer(new pdf::PDFDocument(*current->getSession()->getDocument())));
        }
        Steps::settle();
        return waitForContainer(run);
    }

    /// The first layer selected, Delete Layer... (the dialog opens, when the worker has collected the uses)
    static bool deleteFirstLayer(ToolPagesLifetimeRun& run)
    {
        waitForLayers(run);
        pdf::PDFAppEditContentLayersService* layers = service(run);
        pdf::PDFAppEditContentContext* current = context(run);
        if (layers && current)
        {
            layers->setSelectedLayer(firstLayer(run));
            current->triggerAction(QLatin1String(pdf::PDFAppEditContentActionIds::LAYER_DELETE));
        }
        for (int i = 0; i < 50 && service(run) && !service(run)->getDeleteDialog(); ++i)
        {
            QTest::qWait(10);
        }
        Steps::settle();
        return true;
    }

    /// The paths of the shown page selected, Move to Layer of the first layer, Undo
    static bool moveToFirstLayer(ToolPagesLifetimeRun& run)
    {
        waitForLayers(run);
        pdf::PDFAppEditContentContext* current = context(run);
        const pdf::PDFContentContainerPointer container = current ? current->getContainer() : nullptr;
        if (!container)
        {
            return true;
        }
        current->getSelection()->setNodes(pdftest::ContentTestDocuments::findNodeReferences(container, pdf::PDFContentNodeKind::Path));
        Steps::settle();

        const pdf::PDFContentLayersModelPointer model = service(run) ? service(run)->getModel() : nullptr;
        if (context(run) && model && !model->getLayers().empty())
        {
            context(run)->triggerAction(QLatin1String(pdf::PDFAppEditContentActionIds::MOVE_TO_LAYER), model->getLayerText(model->getLayers().front().reference));
        }
        Steps::settle();
        if (context(run) && context(run)->getSession())
        {
            context(run)->getSession()->undo();
        }
        Steps::settle();
        return true;
    }

    /// The first layer hidden in the editor, then shown (the scene builds its items again)
    static bool hideFirstLayer(ToolPagesLifetimeRun& run)
    {
        const pdf::PDFObjectReference layer = firstLayer(run);
        for (const bool isHidden : { true, false })
        {
            pdf::PDFAppEditContentContext* current = context(run);
            if (current && current->getSession() && layer.isValid())
            {
                current->getSession()->setLayerHidden(layer, isHidden);
            }
            Steps::settle();
        }
        return true;
    }

    static bool languageChange(ToolPagesLifetimeRun& run)
    {
        switchLanguage();
        return run.window != nullptr;
    }

    /// The first layer selected and renamed in its row (a name typed, not given), then the session replaced while the
    /// field is open (the field is canceled; nothing is renamed in the new session), and the first layer of the new
    /// session selected (the status text, the marks of the overlay)
    static bool renameAndReload(ToolPagesLifetimeRun& run)
    {
        waitForLayers(run);
        if (pdf::PDFAppEditContentLayersService* layers = service(run))
        {
            layers->setSelectedLayer(firstLayer(run));
        }
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->triggerAction(QLatin1String(pdf::PDFAppEditContentActionIds::LAYER_RENAME));
        }
        Steps::settle();
        if (QPointer<QLineEdit> field = run.window ? run.window->findChild<QLineEdit*>(QStringLiteral("editContentLayersName")) : nullptr)
        {
            field->setText(QStringLiteral("Renamed"));
        }

        pdf::PDFAppEditContentContext* current = context(run);
        if (current && current->getSession() && current->getSession()->getDocument())
        {
            current->reloadDocument(pdf::PDFDocumentPointer(new pdf::PDFDocument(*current->getSession()->getDocument())));
        }
        Steps::settle();
        waitForContainer(run);
        waitForLayers(run);
        if (pdf::PDFAppEditContentLayersService* layers = service(run))
        {
            layers->setSelectedLayer(firstLayer(run));
        }
        Steps::settle();
        return true;
    }

    /// The row of a new layer requested (its name is edited in the row of the tab, when the tab is shown)
    static bool requestNewLayer(ToolPagesLifetimeRun& run)
    {
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->triggerAction(QLatin1String(pdf::PDFAppEditContentActionIds::LAYER_NEW));
        }
        Steps::settle();
        return true;
    }
};

/// The scenarios of the layers
class ContentLayersLifetimeScenarios
{
public:
    ContentLayersLifetimeScenarios() = delete;

    static void add(std::vector<ToolPagesLifetimeScenario>* scenarios)
    {
        using H = ContentLayersLifetimeHelper;
        using Steps = ToolPagesLifetimeSteps;

        ToolPagesLifetimeScenario remove;
        remove.name = QStringLiteral("contentlayersdelete");
        remove.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        remove.openDocument = &H::openLayersDocument;
        remove.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::waitForLayers);
            steps->push_back(&H::countAndReload);
            steps->push_back(&H::deleteFirstLayer);
            // Order (1) with the dialog open: the tool closes, the dialog goes with its owner
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
        };
        scenarios->push_back(remove);

        ToolPagesLifetimeScenario assign;
        assign.name = QStringLiteral("contentlayersassign");
        assign.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        assign.openDocument = &H::openLayersDocument;
        assign.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::moveToFirstLayer);
            steps->push_back(&H::hideFirstLayer);
            steps->push_back(&H::languageChange);
            steps->push_back(&H::renameAndReload);
            steps->push_back(&H::requestNewLayer);
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
        };
        scenarios->push_back(assign);
    }
};

void ToolPagesLifetimePackages::registerContentLayersScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    ContentLayersLifetimeScenarios::add(scenarios);
}
