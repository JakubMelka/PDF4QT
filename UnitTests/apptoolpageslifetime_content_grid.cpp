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

// The lifetime scenarios of Edit Content, stage E3, package P32 (the grid, the guides, the rulers, the snapping
// service and the snap lines, the card Grid and units; zadani_overeni.md 8, zadani_gui.md 4.14, 4.15, 4.26):
// contentgrid - the rulers and the grid shown by the rows of the menu View, a guide dragged out of the top ruler, a drag
// of an object, which snaps (its lines shown), left in progress and released, the guide dragged by the tool Select and
// put back by Esc, the card Grid and units with its units changed, a change of the language (the rulers stay, the card
// is built again), a new version of the document without work (the service follows the new session), then Cancel and
// the tool again. The victims of the sweep are deleted inside of any event of a step; a step, whose part is gone, ends
// without a failure.

#include "appdocumentfixture.h"
#include "apptoolpageslifetime.h"
#include "contenttestdocuments.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentgrid.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontentview.h"
#include "pdfapptoolgui_content.h"

#include "pdffluentwidgets.h"

#include "pdfcontenteditsession.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool_content.h"

#include <QApplication>
#include <QDir>
#include <QMouseEvent>
#include <QPointer>

/// The steps of the scenario contentgrid
class ContentGridLifetimeHelper : public ToolPagesLifetimeContentSteps
{
public:
    ContentGridLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;

    /// The document of the scenario with the developer switch on: three pages [0 0 200 200], each with A = 20 20 40 40
    /// and B = 100 20 40 40 (a drag of A by 41 to the right snaps its right edge to the left edge of B)
    static pdf::PDFAppDocumentTab* openDocument(pdftest::AppToolShellFixture& fixture)
    {
        if (!enableTool(fixture))
        {
            return nullptr;
        }

        using D = pdftest::ContentTestDocuments;
        pdf::PDFDocumentBuilder builder;
        for (int i = 0; i < 3; ++i)
        {
            const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
            const pdf::PDFObject contents = D::addStreamObject(&builder, D::DictionaryEntries(), QByteArrayLiteral("1 0 0 rg 20 20 40 40 re f 0 0 1 rg 100 20 40 40 re f\n"));
            builder.mergeTo(page, D::createDictionaryObject({ { "Resources", D::createDictionaryObject({ }) }, { "Contents", contents } }));
        }
        pdf::PDFDocument document = builder.build();
        static int s_documentCounter = 0;
        const QString path = QDir(fixture.folder()).absoluteFilePath(QStringLiteral("ContentGrid-%1.pdf").arg(++s_documentCounter));
        if (!pdftest::AppDocumentSamples::write(document, path))
        {
            return nullptr;
        }
        return fixture.open(path);
    }

    static pdf::PDFAppEditContentView* view(const ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        return current ? current->getView() : nullptr;
    }

    /// A mouse event at the point of the page on the viewport of the view (nothing, when the view is gone)
    static void sendMouse(const ToolPagesLifetimeRun& run, QEvent::Type type, const QPointF& pagePoint, Qt::MouseButton button, Qt::MouseButtons buttons)
    {
        QPointer<pdf::PDFAppEditContentView> current = view(run);
        if (!current)
        {
            return;
        }
        QWidget* viewport = current->viewport();
        const QPoint position = current->mapFromScene(pagePoint);
        QMouseEvent event(type, QPointF(position), viewport->mapToGlobal(QPointF(position)), button, buttons, Qt::NoModifier);
        QApplication::sendEvent(viewport, &event);
    }

    /// The rulers and the grid shown by the rows of the menu View (actions from the event loop)
    static bool showRulersAndGrid(ToolPagesLifetimeRun& run)
    {
        QPointer<pdf::PDFAppEditContentContext> current = context(run);
        if (current)
        {
            current->triggerAction(QLatin1String(pdf::PDFAppEditContentActionIds::VIEW_RULERS));
        }
        if (current)
        {
            current->triggerAction(QLatin1String(pdf::PDFAppEditContentActionIds::VIEW_GRID));
        }
        Steps::settle();
        return true;
    }

    /// A guide dragged out of the top ruler into the middle of the view
    static bool guideFromRuler(ToolPagesLifetimeRun& run)
    {
        QPointer<pdf::PDFAppEditContentView> current = view(run);
        QPointer<QWidget> ruler = run.window ? run.window->findChild<QWidget*>(QStringLiteral("editContentRulerTop")) : nullptr;
        if (!current || !ruler || ruler->isHidden())
        {
            return true;
        }

        const QPointF center = QRectF(ruler->rect()).center();
        QMouseEvent press(QEvent::MouseButtonPress, center, ruler->mapToGlobal(center), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(ruler, &press);
        if (!ruler || !current)
        {
            return true;
        }
        const QPoint target = current->viewport()->rect().center();
        const QPointF position = ruler->mapFromGlobal(current->viewport()->mapToGlobal(QPointF(target)));
        QMouseEvent move(QEvent::MouseMove, position, ruler->mapToGlobal(position), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(ruler, &move);
        if (!ruler)
        {
            return true;
        }
        QMouseEvent release(QEvent::MouseButtonRelease, position, ruler->mapToGlobal(position), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(ruler, &release);
        Steps::settle();
        return true;
    }

    /// The first object selected by a click and dragged past the edge of the other one (a snap with its lines), left in
    /// progress
    static bool startSnappedDrag(ToolPagesLifetimeRun& run)
    {
        const QPointF from(30, 30);
        sendMouse(run, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        sendMouse(run, QEvent::MouseButtonRelease, from, Qt::LeftButton, Qt::NoButton);
        Steps::settle();
        sendMouse(run, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        sendMouse(run, QEvent::MouseMove, from + QPointF(20, 0), Qt::NoButton, Qt::LeftButton);
        sendMouse(run, QEvent::MouseMove, from + QPointF(41, 0), Qt::NoButton, Qt::LeftButton);
        Steps::settle();
        return true;
    }

    /// The release of the drag: its command runs
    static bool finishDrag(ToolPagesLifetimeRun& run)
    {
        sendMouse(run, QEvent::MouseButtonRelease, QPointF(71, 30), Qt::LeftButton, Qt::NoButton);
        Steps::settle();
        return true;
    }

    /// The guide of the page dragged by the tool Select and put back by Esc
    static bool moveGuideAndCancel(ToolPagesLifetimeRun& run)
    {
        QPointer<pdf::PDFAppEditContentContext> current = context(run);
        pdf::PDFAppEditContentSnapping* snapping = pdf::PDFAppEditContentSnapping::getInstance(current);
        if (!snapping)
        {
            return true;
        }
        const std::vector<pdf::PDFReal> guides = snapping->getGuides(Qt::Horizontal);
        if (guides.empty())
        {
            snapping->addGuide(Qt::Horizontal, 190.0);
        }
        const qreal y = snapping->getGuides(Qt::Horizontal).front();
        sendMouse(run, QEvent::MouseButtonPress, QPointF(195, y), Qt::LeftButton, Qt::LeftButton);
        sendMouse(run, QEvent::MouseMove, QPointF(195, y + 20), Qt::NoButton, Qt::LeftButton);
        if (current)
        {
            current->getToolController()->cancel();
        }
        sendMouse(run, QEvent::MouseButtonRelease, QPointF(195, y + 20), Qt::LeftButton, Qt::NoButton);
        Steps::settle();
        return true;
    }

    /// Grid and Units... of the menu View; the units of the card changed; then a change of the language (the card is
    /// built again, the rulers stay)
    static bool gridCardOverLanguage(ToolPagesLifetimeRun& run)
    {
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->triggerAction(QLatin1String(pdf::PDFAppEditContentActionIds::VIEW_GRID_AND_UNITS));
        }
        Steps::settle();

        QPointer<pdf::PDFComboBox> units = run.window ? run.window->findChild<pdf::PDFComboBox*>(QStringLiteral("editContentGridUnits")) : nullptr;
        if (units)
        {
            units->setCurrentIndex(1);
        }
        if (units)
        {
            Q_EMIT units->activated(1);
        }
        Steps::settle();

        switchLanguage();
        Steps::settle();
        return run.window != nullptr;
    }

    /// A new version of the document without work (PDFAppEditContentContext::reloadDocument): the service follows the
    /// new session; a query of the snap afterwards builds the index of the new session
    static bool reloadSession(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        const pdf::PDFDocument* document = current && current->getSession() ? current->getSession()->getDocument() : nullptr;
        if (!document)
        {
            return true;
        }
        current->reloadDocument(pdf::PDFDocumentPointer(new pdf::PDFDocument(*document)));
        Steps::settle();
        if (!waitForContainer(run))
        {
            return false;
        }
        if (pdf::PDFAppEditContentSnapping* snapping = pdf::PDFAppEditContentSnapping::getInstance(context(run)))
        {
            snapping->snapPoint(QPointF(21, 21), { });
            snapping->endSnap();
        }
        return true;
    }
};

/// The scenario contentgrid
class ContentGridLifetimeScenarios
{
public:
    ContentGridLifetimeScenarios() = delete;

    static void add(std::vector<ToolPagesLifetimeScenario>* scenarios)
    {
        using H = ContentGridLifetimeHelper;
        using Steps = ToolPagesLifetimeSteps;

        ToolPagesLifetimeScenario grid;
        grid.name = QStringLiteral("contentgrid");
        grid.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        grid.openDocument = &H::openDocument;
        grid.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::showRulersAndGrid);
            steps->push_back(&H::guideFromRuler);
            steps->push_back(&H::startSnappedDrag);
            steps->push_back(&H::finishDrag);
            steps->push_back(&H::moveGuideAndCancel);
            steps->push_back(&H::gridCardOverLanguage);
            steps->push_back(&H::reloadSession);
            // Order (1): the commands of the steps ask the question of the tool
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
        };
        scenarios->push_back(grid);
    }
};

void ToolPagesLifetimePackages::registerContentGridScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    ContentGridLifetimeScenarios::add(scenarios);
}
