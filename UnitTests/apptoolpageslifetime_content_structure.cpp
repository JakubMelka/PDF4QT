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

// The lifetime scenarios of Edit Content, stage E5, the tab Structure (the service of the structure and the tab;
// zadani_overeni.md 8, zadani_gui.md 4.14; the contract 8 in pdfappeditcontentpanels_structure.h names them). The
// names begin with "contentstructure":
//  - contentstructuretabretire: the tab shown with its tree, a tag selected, the model changed (New Tag, Undo) while the
//    tree is built again, a change of the language (the parts are built again), the tab hidden, the tool closed and
//    opened again;
//  - contentstructuredropretire: a drop of objects onto a tag recorded (its command waits for the event loop) and the
//    session replaced before it runs; a drop of a tag row recorded and the tool closed before it runs; each step checks
//    that the drop was only recorded (pending, no command inside of the drop event - contract 8);
//  - contentstructurejobretire: a tag selected, a change of the language, the job of the classification running (the
//    bound lowered by the seam of the service) while the tool closes, the tab of the tool opened again with a tag;
//  - contentstructurereloaddocument: a tag selected, the context menu of the tag row open while Undo runs, the session
//    replaced (a new version of the document), a tag of the new session selected, More Types... open while the tool
//    closes.
// The victims of the sweep are deleted inside of any event of a step; a step, whose part is gone, ends without a
// failure.

#include "apptoolpageslifetime.h"
#include "appdocumentfixture.h"
#include "apptoolshellfixture.h"
#include "contenttestdocuments.h"

#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentpanels_structure.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontentview.h"

#include "pdfcontenteditsession.h"
#include "pdfcontentundostack.h"
#include "pdfdocumentwriter.h"
#include "pdfdocumenttool_content.h"

#include <QDir>
#include <QMimeData>
#include <QPointer>
#include <QtTest>

#include <memory>

/// The steps of the scenarios of the tab Structure
class ContentStructureLifetimeHelper : public ToolPagesLifetimeContentSteps
{
public:
    ContentStructureLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;

    /// The tagged page of pdftest::ContentTestDocuments::createTaggedDocument (Document > P, Span, Figure, Link; an
    /// artifact) written into the folder of the fixture
    static pdf::PDFAppDocumentTab* openTaggedDocument(pdftest::AppToolShellFixture& fixture)
    {
        if (!enableTool(fixture))
        {
            return nullptr;
        }
        const pdf::PDFDocument document = pdftest::ContentTestDocuments::createTaggedDocument();
        const QString filePath = QDir(fixture.folder()).filePath(QStringLiteral("tagged.pdf"));
        if (!pdf::PDFDocumentWriter(nullptr).write(filePath, &document, false))
        {
            return nullptr;
        }
        return fixture.open(filePath);
    }

    static pdf::PDFAppEditContentStructureTabService* service(const ToolPagesLifetimeRun& run)
    {
        return pdf::PDFAppEditContentStructureTabService::find(context(run));
    }

    static pdf::PDFAppEditContentStructureItemModel* itemModel(const ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentStructureTabState* state = pdf::PDFAppEditContentStructureTabState::find(context(run));
        return state ? state->getItemModel() : nullptr;
    }

    /// The first element of the model under the root (Document), -1 = none
    static pdf::PDFContentStructureElementId firstElement(const ToolPagesLifetimeRun& run, int index)
    {
        pdf::PDFAppEditContentStructureTabService* structure = service(run);
        const pdf::PDFContentStructureModelPointer model = structure ? structure->getModel() : nullptr;
        if (!model)
        {
            return -1;
        }
        int count = 0;
        for (const pdf::PDFContentStructureElement& element : model->getElements())
        {
            if (element.id > 0 && !element.isRemoved && count++ == index)
            {
                return element.id;
            }
        }
        return -1;
    }

    /// The model is read and the rows are built over it (the request of the service answers from the event loop)
    static bool waitForTree(ToolPagesLifetimeRun& run)
    {
        for (int i = 0; i < 300; ++i)
        {
            pdf::PDFAppEditContentStructureTabService* structure = service(run);
            pdf::PDFAppEditContentStructureItemModel* model = itemModel(run);
            if (!structure || !model || (structure->getModel() && model->getSnapshot().model == structure->getModel()))
            {
                break;
            }
            QTest::qWait(10);
        }
        Steps::settle();
        return true;
    }

    /// The tab Structure becomes the current tab of the left panel (it asks for the model when it is shown)
    static bool showTab(ToolPagesLifetimeRun& run)
    {
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->getOptions()->setValue(QString::fromLatin1(pdf::PDFAppEditContentOptions::LEFT_TAB), QLatin1String(pdf::PDFAppEditContentTabEntry::TAB_STRUCTURE));
        }
        Steps::settle();
        return waitForTree(run);
    }

    static bool hideTab(ToolPagesLifetimeRun& run)
    {
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->getOptions()->setValue(QString::fromLatin1(pdf::PDFAppEditContentOptions::LEFT_TAB), QLatin1String(pdf::PDFAppEditContentTabEntry::TAB_OBJECTS));
        }
        Steps::settle();
        return true;
    }

    /// A tag selected (the cards of the tag, the status text, the rows of the tree)
    static bool selectTag(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        const pdf::PDFContentStructureElementId element = firstElement(run, 1);
        if (current && element > 0)
        {
            current->setStructureSelection(pdf::PDFAppEditContentStructureSelection::createElements({ element }));
        }
        Steps::settle();
        return true;
    }

    /// New Tag under the selected tag, then Undo (the tree is built again twice; the context drops the new element)
    static bool newTagAndUndo(ToolPagesLifetimeRun& run)
    {
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->triggerAction(QLatin1String(pdf::PDFAppEditContentActionIds::TAG_NEW), QStringLiteral("type:P"));
        }
        Steps::settle();
        pdf::PDFAppEditContentContext* current = context(run);
        if (current && current->getSession())
        {
            current->getSession()->undo();
        }
        Steps::settle();
        return true;
    }

    static bool languageChange(ToolPagesLifetimeRun& run)
    {
        switchLanguage();
        return run.window != nullptr;
    }

    /// The bare paths of the page selected and dropped onto the first tag row: the drop is only recorded; the session is
    /// replaced before its command runs (the command must find the new session and do nothing)
    static bool dropObjectsAndReload(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        pdf::PDFAppEditContentStructureItemModel* model = itemModel(run);
        const pdf::PDFContentContainerPointer container = current ? current->getContainer() : nullptr;
        if (!current || !model || !container)
        {
            return true;
        }
        current->getSelection()->setNodes(pdftest::ContentTestDocuments::findNodeReferences(container, pdf::PDFContentNodeKind::Path));
        QMimeData data;
        data.setData(QString::fromLatin1(pdf::PDFAppEditContentView::NODES_MIME_TYPE), QByteArray("x"));
        const QPointer<pdf::PDFAppEditContentStructureItemModel> guard(model);
        const size_t undoCount = undoSteps(run);
        const QModelIndex target = model->findElement(firstElement(run, 1));
        const bool canDrop = model->canDropMimeData(&data, Qt::MoveAction, -1, 0, target);
        model->dropMimeData(&data, Qt::MoveAction, -1, 0, target);
        const bool isOnlyRecorded = isDropOnlyRecorded(run, guard, canDrop, undoCount);
        current = context(run);
        if (current && current->getSession() && current->getSession()->getDocument())
        {
            current->reloadDocument(pdf::PDFDocumentPointer(new pdf::PDFDocument(*current->getSession()->getDocument())));
        }
        Steps::settle();
        waitForContainer(run);
        return waitForTree(run) && isOnlyRecorded;
    }

    /// A tag row dropped onto another tag row (recorded only), then the tool closes before the command runs
    static bool dropTagAndClose(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentStructureItemModel* model = itemModel(run);
        bool isOnlyRecorded = true;
        if (model)
        {
            std::unique_ptr<QMimeData> data(model->mimeData({ model->findElement(firstElement(run, 2)) }));
            if (data)
            {
                const QPointer<pdf::PDFAppEditContentStructureItemModel> guard(model);
                const size_t undoCount = undoSteps(run);
                const QModelIndex target = model->findElement(firstElement(run, 1));
                const bool canDrop = model->canDropMimeData(data.get(), Qt::MoveAction, -1, 0, target);
                model->dropMimeData(data.get(), Qt::MoveAction, -1, 0, target);
                isOnlyRecorded = isDropOnlyRecorded(run, guard, canDrop, undoCount);
            }
        }
        return cancelAndReopen(run) && isOnlyRecorded;
    }

    /// The steps of the undo stack of the session of the tool (0 without a session)
    static size_t undoSteps(const ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        return (current && current->getSession()) ? current->getSession()->getUndoStack()->getCount() : 0;
    }

    /// Contract 8 (R30-7): dropMimeData of a drop it accepts (\p canDrop) only records it - it is pending afterwards and
    /// no command ran inside of the drop event (the item view reads its rows after it); the command comes from the
    /// event loop. True also, when the part is gone.
    static bool isDropOnlyRecorded(const ToolPagesLifetimeRun& run, const QPointer<pdf::PDFAppEditContentStructureItemModel>& model, bool canDrop, size_t undoCount)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        if (!canDrop || !model || !current || !current->getSession())
        {
            return true;
        }
        return model->isDropPending() && current->getSession()->getUndoStack()->getCount() == undoCount;
    }

    /// The job of the classification started (the seam of the service lowers its bound), then the tool closes while it
    /// runs (the job is canceled and never waited for; its late result is dropped with its watcher)
    static bool startJobAndClose(ToolPagesLifetimeRun& run)
    {
        if (pdf::PDFAppEditContentStructureTabService* structure = service(run))
        {
            structure->setDirectNodesBound(0);
            QCoreApplication::sendPostedEvents(structure, QEvent::MetaCall);
        }
        return cancelAndReopen(run);
    }

    /// The context menu of the selected tag row open while Undo runs (the menu belongs to the tool), then the menu goes
    static bool menuAtUndo(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        if (current)
        {
            current->triggerAction(QLatin1String(pdf::PDFAppEditContentActionIds::TAG_NEW), QStringLiteral("type:Span"));
        }
        Steps::settle();
        current = context(run);
        if (current && current->getStructureSelection().isElements())
        {
            current->requestContextMenu(QLatin1String(pdf::PDFAppEditContentMenuIds::TAG_ROW), QPoint(200, 200));
        }
        Steps::settle();
        current = context(run);
        if (current && current->getSession())
        {
            current->getSession()->undo();
        }
        Steps::settle();
        return true;
    }

    /// A new version of the document without work: the session replaced (the service asks for the model again)
    static bool reload(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        if (current && current->getSession() && current->getSession()->getDocument())
        {
            current->reloadDocument(pdf::PDFDocumentPointer(new pdf::PDFDocument(*current->getSession()->getDocument())));
        }
        Steps::settle();
        waitForContainer(run);
        return waitForTree(run);
    }

    /// More Types... of New Tag open (the popup of the service), then the tool closes with it
    static bool moreTypesAndClose(ToolPagesLifetimeRun& run)
    {
        if (pdf::PDFAppEditContentStructureTabService* structure = service(run))
        {
            structure->showMoreTypesMenu(QPoint(220, 220));
        }
        Steps::settle();
        return cancelAndReopen(run);
    }
};

/// The scenarios of the tab Structure
class ContentStructureLifetimeScenarios
{
public:
    ContentStructureLifetimeScenarios() = delete;

    static void add(std::vector<ToolPagesLifetimeScenario>* scenarios)
    {
        using H = ContentStructureLifetimeHelper;
        using Steps = ToolPagesLifetimeSteps;

        ToolPagesLifetimeScenario tab;
        tab.name = QStringLiteral("contentstructuretabretire");
        tab.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        tab.openDocument = &H::openTaggedDocument;
        tab.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::showTab);
            steps->push_back(&H::selectTag);
            steps->push_back(&H::newTagAndUndo);
            steps->push_back(&H::languageChange);
            steps->push_back(&H::hideTab);
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
        };
        scenarios->push_back(tab);

        ToolPagesLifetimeScenario drop;
        drop.name = QStringLiteral("contentstructuredropretire");
        drop.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        drop.openDocument = &H::openTaggedDocument;
        drop.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::showTab);
            steps->push_back(&H::dropObjectsAndReload);
            steps->push_back(&H::dropTagAndClose);
            steps->push_back(&H::waitForContainer);
        };
        scenarios->push_back(drop);

        ToolPagesLifetimeScenario job;
        job.name = QStringLiteral("contentstructurejobretire");
        job.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        job.openDocument = &H::openTaggedDocument;
        job.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::showTab);
            steps->push_back(&H::selectTag);
            steps->push_back(&H::languageChange);
            steps->push_back(&H::startJobAndClose);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::showTab);
            steps->push_back(&H::selectTag);
        };
        scenarios->push_back(job);

        ToolPagesLifetimeScenario reload;
        reload.name = QStringLiteral("contentstructurereloaddocument");
        reload.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        reload.openDocument = &H::openTaggedDocument;
        reload.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::showTab);
            steps->push_back(&H::selectTag);
            steps->push_back(&H::menuAtUndo);
            steps->push_back(&H::reload);
            steps->push_back(&H::selectTag);
            steps->push_back(&H::moreTypesAndClose);
            steps->push_back(&H::waitForContainer);
        };
        scenarios->push_back(reload);
    }
};

void ToolPagesLifetimePackages::registerContentStructureScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    ContentStructureLifetimeScenarios::add(scenarios);
}
