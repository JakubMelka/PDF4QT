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

// The lifetime scenarios of Edit Content, stage E5, package P52b (the cards of the tags and the reading order on
// the canvas; zadani_overeni.md 8, zadani_gui.md 4.14; the contracts 9 and 10 in pdfappeditcontentcards_tag.h and
// pdfappeditcontentreadingorder.h name them). The names begin with "contenttag" or "contentreadingorder", are
// unique and have no "-":
//  - contenttagcardretire: an element selected (the card Tag alone), a change of the language (the cards are built
//    again), the row Artifacts selected (the card Artifact), the tool closed with the card shown (order (1));
//  - contenttagcardpendingretire: a text typed into the card Tag and not given, the element removed by a command and
//    by Undo while the field holds it (the card commits to an element the model has no more, then retires), a typed
//    text during a change of the language, the tool closed with a typed text;
//  - contenttagmenuretire: an object selected, the menu Tag as... open (owned by the service of the cards), the
//    session replaced while it is open, the list More Types... open, the tool closed with it open;
//  - contenttagreloaddocument: an element selected, the session replaced (the structure selection is forgotten), the
//    row Artifacts selected, the session replaced again;
//  - contentreadingorderretire: the reading order on (the overlay, its card), a change of the language, Preview on
//    and off, the tool closed and opened again with the option on (a stored parameter: the tool opens with it);
//  - contentreadingorderdragretire: a click on a number (its tag selected), a change of the language with the numbers
//    shown, a number pressed and dragged over another one, the tool closed in the middle of the gesture.
// The document is the tagged page of pdftest::ContentTestDocuments::createTaggedDocument. The victims of the sweep are
// deleted inside of any event of a step; a step, whose part is gone, ends without a failure.

#include "apptoolpageslifetime.h"
#include "appdocumentfixture.h"
#include "contenttestdocuments.h"

#include "pdfappeditcontentcards_tag.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentreadingorder.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontentview.h"

#include "pdfcontentcommands_structure.h"
#include "pdfcontenteditsession.h"
#include "pdfdocumenttool_content.h"

#include <QApplication>
#include <QDir>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPointer>
#include <QtTest>

/// The steps of the scenarios of the cards of the tags and of the reading order
class ContentTagLifetimeHelper : public ToolPagesLifetimeContentSteps
{
public:
    ContentTagLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;

    /// The tagged page (ContentTestDocuments::createTaggedDocument: Document > P, Span, Figure, Link) in a file
    static pdf::PDFAppDocumentTab* openTaggedDocument(pdftest::AppToolShellFixture& fixture)
    {
        if (!enableTool(fixture))
        {
            return nullptr;
        }
        pdf::PDFDocument document = pdftest::ContentTestDocuments::createTaggedDocument();
        static int s_documentCounter = 0;
        const QString path = QDir(fixture.folder()).absoluteFilePath(QStringLiteral("ContentTagged-%1.pdf").arg(++s_documentCounter));
        if (!pdftest::AppDocumentSamples::write(document, path))
        {
            return nullptr;
        }
        return fixture.open(path);
    }

    /// The structure model of the session is read (asked for here; the answer comes from the event loop)
    static bool waitForStructure(ToolPagesLifetimeRun& run)
    {
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            if (current->getSession())
            {
                current->getSession()->requestStructure();
            }
        }
        Steps::wait(run, [&run]()
        {
            pdf::PDFAppEditContentContext* current = context(run);
            return !current || !current->getSession() || current->getSession()->getStructure();
        });
        Steps::settle();
        return true;
    }

    /// The first element of the model, which is no root (the Document); -1 = none
    static pdf::PDFContentStructureElementId firstElement(const ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        const pdf::PDFContentStructureModelPointer model = current && current->getSession() ? current->getSession()->getStructure() : nullptr;
        for (const pdf::PDFContentStructureElement& element : model ? model->getElements() : std::vector<pdf::PDFContentStructureElement>())
        {
            if (element.id > 0 && !element.isRemoved)
            {
                return element.id;
            }
        }
        return -1;
    }

    /// The element P of the tagged page (the second element, the first child of the Document); -1 = none
    static pdf::PDFContentStructureElementId paragraph(const ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        const pdf::PDFContentStructureModelPointer model = current && current->getSession() ? current->getSession()->getStructure() : nullptr;
        for (const pdf::PDFContentStructureElement& element : model ? model->getElements() : std::vector<pdf::PDFContentStructureElement>())
        {
            if (element.type == "P" && !element.isRemoved)
            {
                return element.id;
            }
        }
        return firstElement(run);
    }

    static bool selectParagraph(ToolPagesLifetimeRun& run)
    {
        waitForStructure(run);
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->setStructureSelection(pdf::PDFAppEditContentStructureSelection::createElements({ paragraph(run) }));
        }
        Steps::settle();
        return true;
    }

    static bool selectArtifacts(ToolPagesLifetimeRun& run)
    {
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->setStructureSelection(pdf::PDFAppEditContentStructureSelection::createArtifacts());
        }
        Steps::settle();
        return true;
    }

    static bool languageChange(ToolPagesLifetimeRun& run)
    {
        switchLanguage();
        return run.window != nullptr;
    }

    /// A new version of the document without work replaces the session
    static bool reload(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        if (current && current->getSession() && current->getSession()->getDocument())
        {
            current->reloadDocument(pdf::PDFDocumentPointer(new pdf::PDFDocument(*current->getSession()->getDocument())));
        }
        Steps::settle();
        return waitForContainer(run);
    }

    /// A text typed into the field Alternate text of the card Tag (not given)
    static void typePending(ToolPagesLifetimeRun& run)
    {
        if (QPointer<QLineEdit> field = run.window ? run.window->findChild<QLineEdit*>(QStringLiteral("editContentTagAlternateText")) : nullptr)
        {
            field->setFocus();
            QTest::keyClicks(field, QStringLiteral("Typed"));
        }
    }

    /// A new tag (AddTag) selected, a text typed into its card, the tag removed by Undo while the field holds the text;
    /// then a text typed for P, P removed by Remove Tag, Undo
    static bool pendingAndUndo(ToolPagesLifetimeRun& run)
    {
        waitForStructure(run);
        pdf::PDFAppEditContentContext* current = context(run);
        if (!current)
        {
            return true;
        }
        const pdf::PDFContentCommandPointer addTag = pdf::PDFContentStructureCommands::createAddTag(firstElement(run), -1, QByteArrayLiteral("P"));
        if (addTag && current->execute(addTag) && (current = context(run)) != nullptr)
        {
            current->setStructureSelection(pdf::PDFAppEditContentStructureSelection::createElements({ pdf::PDFContentStructureCommands::getAddedTag(addTag) }));
            Steps::settle();
            typePending(run);
            if ((current = context(run)) != nullptr && current->getSession())
            {
                current->getSession()->undo();
            }
            Steps::settle();
        }

        selectParagraph(run);
        typePending(run);
        if ((current = context(run)) != nullptr)
        {
            current->triggerAction(QLatin1String(pdf::PDFAppEditContentActionIds::TAG_REMOVE));
        }
        Steps::settle();
        if ((current = context(run)) != nullptr && current->getSession())
        {
            current->getSession()->undo();
        }
        Steps::settle();

        // A text typed again, which the end of the tool forgets
        selectParagraph(run);
        typePending(run);
        return true;
    }

    /// The paths of the page selected, the menu Tag as... open; the session replaced while it is open; the list More
    /// Types... open
    static bool openMenus(ToolPagesLifetimeRun& run)
    {
        waitForContainer(run);
        pdf::PDFAppEditContentContext* current = context(run);
        const pdf::PDFContentContainerPointer container = current ? current->getContainer() : nullptr;
        if (!container)
        {
            return true;
        }
        current->getSelection()->setNodes(pdftest::ContentTestDocuments::findNodeReferences(container, pdf::PDFContentNodeKind::Path));
        Steps::settle();
        if (pdf::PDFAppEditContentTagService* service = pdf::PDFAppEditContentTagService::find(context(run)))
        {
            service->openTagAsMenu(QPoint(100, 100));
        }
        Steps::settle();
        reload(run);
        if (pdf::PDFAppEditContentTagService* service = pdf::PDFAppEditContentTagService::find(context(run)))
        {
            service->openTagAsMenu(QPoint(100, 100));
            Steps::settle();
            if ((current = context(run)) != nullptr)
            {
                current->triggerAction(QLatin1String(pdf::PDFAppEditContentActionIds::TAG_AS), QString::fromLatin1(pdf::PDFAppEditContentTagCards::CHOICE_MORE));
            }
        }
        Steps::settle();
        return true;
    }

    static bool setReadingOrder(ToolPagesLifetimeRun& run, bool isOn)
    {
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->getOptions()->setValue(QString::fromLatin1(pdf::PDFAppEditContentOptions::SHOW_READING_ORDER), isOn);
        }
        Steps::settle();
        return true;
    }

    static bool readingOrderOn(ToolPagesLifetimeRun& run)
    {
        setReadingOrder(run, true);
        Steps::wait(run, [&run]()
        {
            pdf::PDFAppEditContentReadingOrderService* order = pdf::PDFAppEditContentReadingOrderService::find(context(run));
            return !order || order->isContentKnown();
        });
        Steps::settle();
        return true;
    }

    static bool readingOrderOff(ToolPagesLifetimeRun& run)
    {
        return setReadingOrder(run, false);
    }

    static bool previewOnAndOff(ToolPagesLifetimeRun& run)
    {
        for (const bool isActive : { true, false })
        {
            if (pdf::PDFAppEditContentContext* current = context(run))
            {
                current->setPreviewActive(isActive);
            }
            Steps::settle();
        }
        return true;
    }

    /// A mouse event to the viewport of the canvas view
    static void sendMouse(ToolPagesLifetimeRun& run, QEvent::Type type, const QPoint& position, Qt::MouseButton button, Qt::MouseButtons buttons)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        pdf::PDFAppEditContentView* view = current ? current->getView() : nullptr;
        if (view)
        {
            QWidget* viewport = view->viewport();
            QMouseEvent event(type, QPointF(position), viewport->mapToGlobal(QPointF(position)), button, buttons, Qt::NoModifier);
            QApplication::sendEvent(viewport, &event);
        }
    }

    /// A click on the badge of the first number (its tag becomes the structure selection, the card Tag stands alone),
    /// then the structure selection cleared (the card of the reading order again)
    static bool clickNumber(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        pdf::PDFAppEditContentReadingOrderService* order = pdf::PDFAppEditContentReadingOrderService::find(current);
        pdf::PDFAppEditContentView* view = current ? current->getView() : nullptr;
        if (!order || !view || order->getItems().empty())
        {
            return true;
        }
        const QPoint badge = order->getBadgeRectangle(0, view->viewportTransform()).center().toPoint();
        sendMouse(run, QEvent::MouseButtonPress, badge, Qt::LeftButton, Qt::LeftButton);
        sendMouse(run, QEvent::MouseButtonRelease, badge, Qt::LeftButton, Qt::NoButton);
        Steps::settle();
        if ((current = context(run)) != nullptr)
        {
            current->setStructureSelection(pdf::PDFAppEditContentStructureSelection());
        }
        Steps::settle();
        return true;
    }

    /// A text typed into the card Tag of P, then a change of the language (the parts are built again: the typed text is
    /// committed before)
    static bool pendingAndLanguageChange(ToolPagesLifetimeRun& run)
    {
        selectParagraph(run);
        typePending(run);
        switchLanguage();
        return run.window != nullptr;
    }

    /// The badge of the last number pressed and dragged over the badge of the first one (the button held)
    static bool dragNumber(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        pdf::PDFAppEditContentReadingOrderService* order = pdf::PDFAppEditContentReadingOrderService::find(current);
        pdf::PDFAppEditContentView* view = current ? current->getView() : nullptr;
        if (!order || !view || order->getItems().size() < 2)
        {
            return true;
        }
        const QTransform pageToView = view->viewportTransform();
        const QPoint from = order->getBadgeRectangle(order->getItems().size() - 1, pageToView).center().toPoint();
        const QPoint to = order->getBadgeRectangle(0, pageToView).center().toPoint();
        sendMouse(run, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        for (int i = 1; i <= 5; ++i)
        {
            sendMouse(run, QEvent::MouseMove, from + (to - from) * i / 5, Qt::NoButton, Qt::LeftButton);
        }
        Steps::settle();
        return true;
    }
};

/// The scenarios of the cards of the tags and of the reading order
class ContentTagLifetimeScenarios
{
public:
    ContentTagLifetimeScenarios() = delete;

    static ToolPagesLifetimeScenario create(const char* name)
    {
        ToolPagesLifetimeScenario scenario;
        scenario.name = QString::fromLatin1(name);
        scenario.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        scenario.openDocument = &ContentTagLifetimeHelper::openTaggedDocument;
        return scenario;
    }

    static void add(std::vector<ToolPagesLifetimeScenario>* scenarios)
    {
        using H = ContentTagLifetimeHelper;
        using Steps = ToolPagesLifetimeSteps;

        ToolPagesLifetimeScenario card = create("contenttagcardretire");
        card.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::selectParagraph);
            steps->push_back(&H::languageChange);
            steps->push_back(&H::selectArtifacts);
            steps->push_back(&H::selectParagraph);
            // Order (1) with the card Tag shown
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
        };
        scenarios->push_back(card);

        ToolPagesLifetimeScenario pending = create("contenttagcardpendingretire");
        pending.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::pendingAndUndo);
            steps->push_back(&H::pendingAndLanguageChange);
            steps->push_back(&H::selectParagraph);
            steps->push_back(&H::pendingAndUndo);
            // Order (1) with a typed text in the field
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
        };
        scenarios->push_back(pending);

        ToolPagesLifetimeScenario menu = create("contenttagmenuretire");
        menu.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::openMenus);
            // Order (1) with the list More Types... open
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
        };
        scenarios->push_back(menu);

        ToolPagesLifetimeScenario reload = create("contenttagreloaddocument");
        reload.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::selectParagraph);
            steps->push_back(&H::reload);
            steps->push_back(&H::selectArtifacts);
            steps->push_back(&H::reload);
            steps->push_back(&H::selectParagraph);
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
        };
        scenarios->push_back(reload);

        ToolPagesLifetimeScenario order = create("contentreadingorderretire");
        order.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::readingOrderOn);
            steps->push_back(&H::languageChange);
            steps->push_back(&H::previewOnAndOff);
            // Order (1) with the numbers shown; the tool opens again with the option on
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::readingOrderOn);
            steps->push_back(&H::readingOrderOff);
        };
        scenarios->push_back(order);

        ToolPagesLifetimeScenario drag = create("contentreadingorderdragretire");
        drag.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::readingOrderOn);
            steps->push_back(&H::clickNumber);
            steps->push_back(&H::languageChange);
            steps->push_back(&H::dragNumber);
            // Order (1) in the middle of the gesture
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::readingOrderOff);
        };
        scenarios->push_back(drag);
    }
};

void ToolPagesLifetimePackages::registerContentTagScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    ContentTagLifetimeScenarios::add(scenarios);
}
