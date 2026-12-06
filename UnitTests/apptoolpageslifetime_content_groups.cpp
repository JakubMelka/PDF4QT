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

// The lifetime scenarios of Edit Content, stage E4, package P43 (the isolation, the cards of the forms, the groups,
// the shadings and the tiling patterns, the tool Shading; zadani_overeni.md 8, zadani_gui.md 4.14). The names of the
// scenarios begin with "contentisolation" or "contentgroups" (unique among all scenarios, no '-').
//  - contentisolationenterleave: a use of a form entered, a rectangle drawn inside, the form inside of it entered,
//    the language changed inside, one level left by the action, the nested form again and the first segment of the
//    bar, the clipping group and the button Leave, the cell of the tiling pattern (its container is loaded on the
//    request), another page while a level is entered, then Cancel (order (1)) and the tool again.
//  - contentisolationrootgone: a use made unique and entered, Undo (the container of the level is gone: the parts
//    get modelChanged before the controller cuts the path from the event loop), Redo; two paths made a clipping
//    group, the group entered, Undo (the root node is gone); Cancel and the tool again.
//  - contentisolationretireinside: a form entered, the cell of a pattern of its content asked (the container is
//    still loading, the request waits) and the tool closed at once; the form entered again, a new version of the
//    document inside of the level (the session replaced), the form entered and the tool closed inside.
// The background job of the owners (PDFAppEditContentPatternService) runs from the creation of the service and after
// every replaced session: it is retired while it runs by the closes of the scenarios. Still to write: the
// handles of a shading dragged while the tool is closed, the choice of the patterns open while the card is retired.
//  - contentgroupscardsinside: the cards of the package inside of a level - the use of a form made unique and entered,
//    the cards Shared content, Tiling pattern and Transparency of the objects inside, a value typed into a card and
//    not confirmed, Undo of the copy (the entered container gone while the cards are shown), Enter Group of the card,
//    the tool closed inside of a level with a field pending, the tool closed right after a copy (the owners job runs).
//  - contentgroupsformrows (P44): the read-only rows of a form in the tab Objects - the use row expanded, a click on a
//    row of the form, a double click on it (enters the form), the level left, Enter on a row of the form, the tool
//    closed inside of the level.
// The victims of the sweep are deleted inside of any event of a step; a step, whose part is gone, ends without a
// failure.

#include "apptoolpageslifetime.h"
#include "appdocumentfixture.h"
#include "contenttestdocuments.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentpanels_objects.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontentview.h"

#include "pdfcomponentsections.h"
#include "pdfcontentcommands_groups.h"
#include "pdfcontenteditsession.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool_content.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QDir>
#include <QMouseEvent>
#include <QPushButton>
#include <QTreeView>
#include <QtTest>

/// The steps of the scenarios contentisolation*
class ContentIsolationLifetimeHelper : public ToolPagesLifetimeContentSteps
{
public:
    ContentIsolationLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;
    using D = pdftest::ContentTestDocuments;
    using Kind = pdf::PDFContentNodeKind;

    static pdf::PDFObject addForm(pdf::PDFDocumentBuilder* builder, pdf::PDFInteger width, pdf::PDFInteger height, D::DictionaryEntries entries, const QByteArray& content)
    {
        entries.emplace_back("Type", pdf::PDFObject::createName("XObject"));
        entries.emplace_back("Subtype", pdf::PDFObject::createName("Form"));
        entries.emplace_back("BBox", D::createIntegerArrayObject({ 0, 0, width, height }));
        return D::addStreamObject(builder, std::move(entries), content);
    }

    /// Two pages 200 x 200: the form /FmA (100 x 50, moved by (20, 30); inside of it two rectangles, the form /FmB
    /// and a rectangle filled with the tiling pattern /PT1) used twice, a clipping group with a square, two squares
    /// and a rectangle filled with /PT1
    static pdf::PDFAppDocumentTab* openDocument(pdftest::AppToolShellFixture& fixture)
    {
        if (!enableTool(fixture))
        {
            return nullptr;
        }

        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObject pattern = D::addStreamObject(&builder, { { "Type", pdf::PDFObject::createName("Pattern") },
                                                                      { "PatternType", pdf::PDFObject::createInteger(1) },
                                                                      { "PaintType", pdf::PDFObject::createInteger(1) },
                                                                      { "TilingType", pdf::PDFObject::createInteger(1) },
                                                                      { "BBox", D::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                                      { "XStep", pdf::PDFObject::createInteger(10) },
                                                                      { "YStep", pdf::PDFObject::createInteger(10) },
                                                                      { "Resources", D::createDictionaryObject({ }) } }, QByteArrayLiteral("1 0 0 rg 0 0 5 5 re f"));
        const pdf::PDFObject patterns = D::createDictionaryObject({ { "PT1", pattern } });
        const pdf::PDFObject formB = addForm(&builder, 20, 20, { { "Resources", D::createDictionaryObject({ }) } }, QByteArrayLiteral("q 0 1 1 rg 2 2 10 10 re f Q"));
        const pdf::PDFObject formA = addForm(&builder, 100, 50, { { "Matrix", D::createIntegerArrayObject({ 1, 0, 0, 1, 20, 30 }) },
                                                                  { "Resources", D::createDictionaryObject({ { "XObject", D::createDictionaryObject({ { "FmB", formB } }) },
                                                                                                             { "Pattern", patterns } }) } },
                                             QByteArrayLiteral("q 1 0 0 rg 25 5 20 10 re f Q 0 0 1 rg 50 5 20 10 re f /FmB Do /Pattern cs /PT1 scn 75 5 20 10 re f"));
        for (int i = 0; i < 2; ++i)
        {
            const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
            const pdf::PDFObject contents = D::addStreamObject(&builder, D::DictionaryEntries(),
                                                               QByteArrayLiteral("/FmA Do q 1 0 0 1 0 100 cm /FmA Do Q q 130 0 60 30 re W n 0 1 0 rg 140 5 20 20 re f Q "
                                                                                 "1 0 1 rg 130 40 20 20 re f 0 1 1 rg 160 40 20 20 re f /Pattern cs /PT1 scn 130 70 30 30 re f\n"));
            const pdf::PDFObject resources = D::createDictionaryObject({ { "XObject", D::createDictionaryObject({ { "FmA", formA } }) }, { "Pattern", patterns } });
            builder.mergeTo(page, D::createDictionaryObject({ { "Resources", resources }, { "Contents", contents } }));
        }
        pdf::PDFDocument document = builder.build();
        static int s_documentCounter = 0;
        const QString path = QDir(fixture.folder()).absoluteFilePath(QStringLiteral("ContentIsolation-%1.pdf").arg(++s_documentCounter));
        if (!pdftest::AppDocumentSamples::write(document, path))
        {
            return nullptr;
        }
        return fixture.open(path);
    }

    static size_t depth(const ToolPagesLifetimeRun& run)
    {
        const pdf::PDFAppEditContentContext* current = context(run);
        return current ? current->getIsolationPath().size() : 0;
    }

    /// The nodes of a kind of the edited container, in the order of the content
    static std::vector<pdf::PDFContentNodeReference> nodes(const ToolPagesLifetimeRun& run, Kind kind)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        const pdf::PDFContentContainerPointer container = current ? current->getContainer() : nullptr;
        return container ? D::findNodeReferences(container, kind) : std::vector<pdf::PDFContentNodeReference>();
    }

    /// The containers of the forms the edited container uses are loaded (the session loads them with the page; the
    /// wait asks the session only, never a part a victim may take)
    static bool waitForForms(ToolPagesLifetimeRun& run)
    {
        Steps::wait(run, [&run]()
        {
            pdf::PDFAppEditContentContext* current = context(run);
            const pdf::PDFContentContainerPointer container = current ? current->getContainer() : nullptr;
            if (!container || !current->getSession())
            {
                return !current;
            }
            for (const pdf::PDFContentNodeReference& use : D::findNodeReferences(container, Kind::FormUse))
            {
                const pdf::PDFContentNodePointer node = container->getNode(use.node);
                if (node && !current->getSession()->getContainer(pdf::PDFContentContainerKey::createForm(node->getData().xobject)))
                {
                    return false;
                }
            }
            return true;
        });
        Steps::settle();
        return true;
    }

    /// The request of the isolation of a node, as the tool Select and the tab Objects send it. A step of the run
    /// without a victim, which has its context, its controller and its node and enters nothing, fails.
    static bool enter(ToolPagesLifetimeRun& run, const std::vector<pdf::PDFContentNodeReference>& found, bool isLast)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        if (!current || found.empty())
        {
            return true;
        }
        const size_t before = depth(run);
        current->requestIsolation(isLast ? found.back() : found.front());
        Steps::settle();
        current = context(run);
        return !current || !current->getService(QString::fromLatin1(pdf::PDFAppEditContentServiceIds::ISOLATION)) || !current->getContainer() || depth(run) > before;
    }

    static bool enterForm(ToolPagesLifetimeRun& run)
    {
        waitForForms(run);
        return enter(run, nodes(run, Kind::FormUse), false);
    }

    static bool enterGroup(ToolPagesLifetimeRun& run)
    {
        return enter(run, nodes(run, Kind::Group), false);
    }

    /// The cell of the tiling pattern of the last path of the edited container: its container is loaded on the
    /// request, the level comes at containerLoaded
    static bool enterCell(ToolPagesLifetimeRun& run)
    {
        const std::vector<pdf::PDFContentNodeReference> paths = nodes(run, Kind::Path);
        pdf::PDFAppEditContentContext* current = context(run);
        if (!current || paths.empty())
        {
            return true;
        }
        const size_t before = depth(run);
        current->requestIsolation(paths.back());
        Steps::wait(run, [&run, before]()
        {
            const pdf::PDFAppEditContentContext* waiting = context(run);
            return !waiting || !waiting->getService(QString::fromLatin1(pdf::PDFAppEditContentServiceIds::ISOLATION)) || depth(run) != before;
        });
        Steps::settle();
        return true;
    }

    /// The same request without a wait: the next step closes the tool, while the container of the cell loads
    static bool askCell(ToolPagesLifetimeRun& run)
    {
        const std::vector<pdf::PDFContentNodeReference> paths = nodes(run, Kind::Path);
        pdf::PDFAppEditContentContext* current = context(run);
        if (current && !paths.empty())
        {
            current->requestIsolation(paths.back());
        }
        return true;
    }

    static bool action(ToolPagesLifetimeRun& run, const char* actionId)
    {
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->triggerAction(QString::fromLatin1(actionId));
        }
        Steps::settle();
        return true;
    }

    static bool leaveByAction(ToolPagesLifetimeRun& run)
    {
        return action(run, pdf::PDFAppEditContentActionIds::LEAVE_GROUP);
    }

    /// A click on the first segment of the bar ("Page 1"): every level is left
    static bool leaveBySegment(ToolPagesLifetimeRun& run)
    {
        pdf::PDFPathBar* path = run.window ? run.window->findChild<pdf::PDFPathBar*>(QStringLiteral("editContentIsolationPath")) : nullptr;
        if (path && path->getSegmentWidget(0))
        {
            QTest::mouseClick(path->getSegmentWidget(0), Qt::LeftButton);
        }
        Steps::settle();
        return true;
    }

    static bool leaveByButton(ToolPagesLifetimeRun& run)
    {
        Steps::click(run.window ? run.window->findChild<QPushButton*>(QStringLiteral("editContentIsolationLeave")) : nullptr);
        Steps::settle();
        return true;
    }

    /// A mouse event at a point of the page on the viewport of the canvas (nothing, when the view is gone)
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

    /// The tool Rectangle and a drag inside of the entered form (the command goes into the container of the level),
    /// then the tool Select again
    static bool drawInside(ToolPagesLifetimeRun& run)
    {
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->getToolController()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::SHAPE_RECTANGLE), pdf::PDFAppEditContentToolRequest());
        }
        Steps::settle();
        const QPointF from(24, 62);
        const QPointF to(38, 74);
        sendMouse(run, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        for (int i = 1; i <= 4; ++i)
        {
            sendMouse(run, QEvent::MouseMove, from + (to - from) * i / 4.0, Qt::NoButton, Qt::LeftButton);
        }
        sendMouse(run, QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
        Steps::settle();
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->getToolController()->activateSelectTool();
        }
        Steps::settle();
        return true;
    }

    static bool languageInside(ToolPagesLifetimeRun& run)
    {
        switchLanguage();
        return run.window != nullptr;
    }

    /// Another page while a level is entered: every level is left
    static bool pageInside(ToolPagesLifetimeRun& run)
    {
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->requestPage(1);
        }
        Steps::settle();
        return waitForContainer(run);
    }

    /// The first use of the form gets its own copy (a new object of the session), its container is loaded
    static bool makeUnique(ToolPagesLifetimeRun& run)
    {
        waitForForms(run);
        const std::vector<pdf::PDFContentNodeReference> uses = nodes(run, Kind::FormUse);
        pdf::PDFAppEditContentContext* current = context(run);
        if (!current || uses.empty())
        {
            return true;
        }
        current->execute(pdf::PDFContentGroupCommands::createMakeFormUnique(uses.front()));
        Steps::settle();
        return waitForForms(run);
    }

    static bool undo(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        if (current && current->getSession())
        {
            current->getSession()->undo();
        }
        // The path is cut from the event loop
        Steps::settle();
        return true;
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

    /// The two squares of the page a clipping group (the group is selected), entered by the action Enter Group
    static bool clipAndEnter(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        const pdf::PDFContentContainerPointer container = current ? current->getContainer() : nullptr;
        std::vector<pdf::PDFContentNodeReference> squares;
        if (container)
        {
            // The paths, which lie directly in the page (the square of the clipping group of the document does not)
            for (const pdf::PDFContentNodePointer& child : container->getRoot()->getChildren())
            {
                if (child->getKind() == Kind::Path && squares.size() < 2)
                {
                    squares.push_back(pdf::PDFContentNodeReference{ container->getKey(), child->getId() });
                }
            }
        }
        if (squares.size() < 2)
        {
            return true;
        }
        current->getSelection()->setNodes(squares);
        action(run, pdf::PDFAppEditContentActionIds::MAKE_CLIPPING_GROUP);
        return action(run, pdf::PDFAppEditContentActionIds::ENTER_GROUP);
    }

    /// The node of a kind inside of the edited container becomes the selection (the cards of it are shown: Shared
    /// content for a use of a form, Tiling pattern for the rectangle with /PT1, Transparency for both)
    static bool selectInside(ToolPagesLifetimeRun& run, Kind kind, bool isLast)
    {
        const std::vector<pdf::PDFContentNodeReference> found = nodes(run, kind);
        pdf::PDFAppEditContentContext* current = context(run);
        if (current && !found.empty())
        {
            current->getSelection()->setNode(isLast ? found.back() : found.front());
        }
        Steps::settle();
        return true;
    }

    static bool selectUseInside(ToolPagesLifetimeRun& run) { return selectInside(run, Kind::FormUse, false); }
    static bool selectPatternPathInside(ToolPagesLifetimeRun& run) { return selectInside(run, Kind::Path, true); }

    /// A value typed into the first numeric field of the card Transparency and not confirmed (a pending field of a card)
    static bool typePendingInCard(ToolPagesLifetimeRun& run)
    {
        if (!run.window)
        {
            return true;
        }
        for (pdf::PDFAppEditContentCard* card : run.window->findChildren<pdf::PDFAppEditContentCard*>())
        {
            if (card->getCardId() != QLatin1String(pdf::PDFAppEditContentCardIds::TRANSPARENCY))
            {
                continue;
            }
            const QList<QAbstractSpinBox*> fields = card->findChildren<QAbstractSpinBox*>();
            if (!fields.isEmpty() && fields.front()->isEnabled())
            {
                fields.front()->setFocus();
                QTest::keyClicks(fields.front(), QStringLiteral("5"));
            }
            break;
        }
        return true;
    }

    /// The cards of the package are triggered by their buttons: Enter Group of Shared content (from the event loop)
    static bool clickEnterOfCard(ToolPagesLifetimeRun& run)
    {
        Steps::click(run.window ? run.window->findChild<QPushButton*>(QStringLiteral("editContentSharedEnter")) : nullptr);
        Steps::settle();
        return true;
    }

    /// A new version of the document while a level is entered (the session replaced: every level is left)
    static bool reloadInside(ToolPagesLifetimeRun& run)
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

    /// The tree of the tab Objects, nullptr when the tab or the tree is gone
    static QTreeView* objectsTree(const ToolPagesLifetimeRun& run)
    {
        return run.window ? run.window->findChild<QTreeView*>(QStringLiteral("editContentObjectsTree")) : nullptr;
    }

    /// P44: the row of the first use of a form in the tab Objects expanded by the tree (the rows of the form come from
    /// the event loop)
    static bool expandUseRow(ToolPagesLifetimeRun& run)
    {
        waitForForms(run);
        QPointer<QTreeView> tree = objectsTree(run);
        pdf::PDFAppEditContentObjectsModel* model = tree ? qobject_cast<pdf::PDFAppEditContentObjectsModel*>(tree->model()) : nullptr;
        pdf::PDFAppEditContentContext* current = context(run);
        const pdf::PDFContentContainerPointer container = current ? current->getContainer() : nullptr;
        for (int row = 0; model && container && row < model->rowCount(); ++row)
        {
            const QModelIndex index = model->index(row, 0);
            const pdf::PDFContentNodePointer node = container->getNode(model->getNode(index).node);
            if (node && node->getKind() == Kind::FormUse)
            {
                tree->expand(index);
                break;
            }
        }
        Steps::settle();
        return true;
    }

    /// The first row of the content of a form under an expanded use row (an invalid index when there is none)
    static QModelIndex firstFormRow(QTreeView* tree)
    {
        const pdf::PDFAppEditContentObjectsModel* model = tree ? qobject_cast<const pdf::PDFAppEditContentObjectsModel*>(tree->model()) : nullptr;
        for (int row = 0; model && row < model->rowCount(); ++row)
        {
            const QModelIndex child = model->index(0, 0, model->index(row, 0));
            if (model->isFormContent(child))
            {
                return child;
            }
        }
        return QModelIndex();
    }

    /// A click on the first row of the form: the use row becomes the selection (from the event loop)
    static bool clickFormRow(ToolPagesLifetimeRun& run)
    {
        QPointer<QTreeView> tree = objectsTree(run);
        const QModelIndex child = firstFormRow(tree);
        if (child.isValid() && tree->visualRect(child).isValid())
        {
            QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, tree->visualRect(child).center());
        }
        Steps::settle();
        return true;
    }

    /// A double click on the first row of the form enters the form of its use (the relayed activation)
    static bool enterByFormRow(ToolPagesLifetimeRun& run)
    {
        QPointer<QTreeView> tree = objectsTree(run);
        const QModelIndex child = firstFormRow(tree);
        if (child.isValid() && tree->visualRect(child).isValid())
        {
            const QPoint point = tree->visualRect(child).center();
            QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, point);
            if (tree)
            {
                QTest::mouseDClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, point);
            }
        }
        Steps::settle();
        return true;
    }

    /// Enter on the first row of the form (the current row) enters the form of its use
    static bool enterByFormRowKey(ToolPagesLifetimeRun& run)
    {
        QPointer<QTreeView> tree = objectsTree(run);
        const QModelIndex child = firstFormRow(tree);
        if (child.isValid())
        {
            tree->setCurrentIndex(child);
            if (tree)
            {
                Steps::key(tree, Qt::Key_Return);
            }
        }
        Steps::settle();
        return true;
    }
};

/// The scenarios contentisolation*
class ContentIsolationLifetimeScenarios
{
public:
    ContentIsolationLifetimeScenarios() = delete;

    using H = ContentIsolationLifetimeHelper;
    using Steps = ToolPagesLifetimeSteps;

    static void addEnterLeaveSteps(std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&Steps::openTool);
        steps->push_back(&H::waitForContainer);
        steps->push_back(&H::enterForm);
        steps->push_back(&H::drawInside);
        steps->push_back(&H::enterForm);
        steps->push_back(&H::languageInside);
        steps->push_back(&H::leaveByAction);
        steps->push_back(&H::enterForm);
        steps->push_back(&H::leaveBySegment);
        steps->push_back(&H::enterGroup);
        steps->push_back(&H::leaveByButton);
        steps->push_back(&H::enterCell);
        steps->push_back(&H::leaveByAction);
        steps->push_back(&H::enterForm);
        steps->push_back(&H::pageInside);
        // Order (1): the command of the rectangle asks the question of the tool
        steps->push_back(&H::cancelAndReopen);
        steps->push_back(&H::waitForContainer);
    }

    static void addRootGoneSteps(std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&Steps::openTool);
        steps->push_back(&H::waitForContainer);
        steps->push_back(&H::makeUnique);
        steps->push_back(&H::enterForm);
        steps->push_back(&H::undo);
        steps->push_back(&H::redo);
        steps->push_back(&H::clipAndEnter);
        steps->push_back(&H::undo);
        steps->push_back(&H::cancelAndReopen);
        steps->push_back(&H::waitForContainer);
    }

    static void addRetireInsideSteps(std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&Steps::openTool);
        steps->push_back(&H::waitForContainer);
        steps->push_back(&H::enterForm);
        // The container of the cell is still loading and the request waits: the tool is closed (no command was made)
        steps->push_back(&H::askCell);
        steps->push_back(&H::cancelAndReopen);
        steps->push_back(&H::waitForContainer);
        steps->push_back(&H::enterForm);
        steps->push_back(&H::reloadInside);
        steps->push_back(&H::enterForm);
        steps->push_back(&H::cancelAndReopen);
        steps->push_back(&H::waitForContainer);
    }

    /// The cards of the package inside of a level (P43b): a use made unique (the owners job runs again), entered; the use
    /// of /FmB inside selected (the card Shared content), the rectangle with /PT1 (the card Tiling pattern), a value
    /// typed into the card Transparency and not confirmed, Undo of the copy (the entered container is gone while the
    /// cards are shown), the card button Enter Group, the tool closed inside of a level with a field pending, and closed
    /// once more right after a new copy (the owners job running at the close)
    static void addCardsInsideSteps(std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&Steps::openTool);
        steps->push_back(&H::waitForContainer);
        steps->push_back(&H::makeUnique);
        steps->push_back(&H::enterForm);
        steps->push_back(&H::selectUseInside);
        steps->push_back(&H::selectPatternPathInside);
        steps->push_back(&H::typePendingInCard);
        steps->push_back(&H::undo);
        steps->push_back(&H::selectUseInside);
        steps->push_back(&H::clickEnterOfCard);
        steps->push_back(&H::selectPatternPathInside);
        steps->push_back(&H::typePendingInCard);
        steps->push_back(&H::cancelAndReopen);
        steps->push_back(&H::waitForContainer);
        steps->push_back(&H::makeUnique);
        steps->push_back(&H::cancelAndReopen);
        steps->push_back(&H::waitForContainer);
    }

    /// The read-only rows of a form in the tab Objects (P44): the use row expanded, a click on a row of the form, a double
    /// click on it enters the form, the level left, the use row (still expanded) entered by Enter on a row of its form, the
    /// tool closed inside of the level, the tool again
    static void addFormRowsSteps(std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&Steps::openTool);
        steps->push_back(&H::waitForContainer);
        steps->push_back(&H::expandUseRow);
        steps->push_back(&H::clickFormRow);
        steps->push_back(&H::enterByFormRow);
        steps->push_back(&H::leaveByAction);
        steps->push_back(&H::expandUseRow);
        steps->push_back(&H::enterByFormRowKey);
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

void ToolPagesLifetimePackages::registerContentGroupsScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    ContentIsolationLifetimeScenarios::add(scenarios, QStringLiteral("contentisolationenterleave"), &ContentIsolationLifetimeScenarios::addEnterLeaveSteps);
    ContentIsolationLifetimeScenarios::add(scenarios, QStringLiteral("contentisolationrootgone"), &ContentIsolationLifetimeScenarios::addRootGoneSteps);
    ContentIsolationLifetimeScenarios::add(scenarios, QStringLiteral("contentisolationretireinside"), &ContentIsolationLifetimeScenarios::addRetireInsideSteps);
    ContentIsolationLifetimeScenarios::add(scenarios, QStringLiteral("contentgroupscardsinside"), &ContentIsolationLifetimeScenarios::addCardsInsideSteps);
    ContentIsolationLifetimeScenarios::add(scenarios, QStringLiteral("contentgroupsformrows"), &ContentIsolationLifetimeScenarios::addFormRowsSteps);
}
