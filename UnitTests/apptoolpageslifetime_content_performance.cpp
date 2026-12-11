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

// Edit Content, stage E6: the lifetime scenarios of the performance pass (contract 8 of pdfappeditcontentscene.h). The
// names begin with "contentperformance". What the pass changed is the rebuild of the items painted with a changed
// pattern cell (R20-12: only those items of the backdrop, of the forms and of the page are made again, each at its
// place, the old ones retired); the scenarios run that path while the sweep closes the tab, the tool and the window
// inside of every event of every step:
//  - contentperformancecellbackdrop: the cell of the pattern /P0 entered from the page, one object of the cell moved
//    (the users in the backdrop and in the two uses of the form /Fm made again), Undo and Redo inside of the cell,
//    another page while the cell is entered, the cell again, a move, the level left, Undo on the page (the cell
//    changed from outside: the users on the page made again), Cancel and the tool again.
//  - contentperformanceothercell: the cell of /P1 entered, a move, left; Undo and Redo on the page; the cell of /P0
//    entered and Undo there (the cell of /P1 changed from inside of another cell); Cancel and the tool again.
// The victims of the sweep are deleted inside of any event of a step; a step, whose part is gone, ends without a
// failure.

#include "apptoolpageslifetime.h"
#include "appdocumentfixture.h"
#include "contenttestdocuments.h"

#include "pdfappeditcontentcontext.h"
#include "pdfcontentcommands.h"
#include "pdfcontenteditsession.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool_content.h"

#include <QDir>

/// The steps of the scenarios contentperformance*
class ContentPerformanceLifetimeHelper : public ToolPagesLifetimeContentSteps
{
public:
    ContentPerformanceLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;
    using D = pdftest::ContentTestDocuments;
    using Kind = pdf::PDFContentNodeKind;

    static pdf::PDFObject addTiling(pdf::PDFDocumentBuilder* builder, const QByteArray& cell)
    {
        return D::addStreamObject(builder, { { "Type", pdf::PDFObject::createName("Pattern") },
                                             { "PatternType", pdf::PDFObject::createInteger(1) },
                                             { "PaintType", pdf::PDFObject::createInteger(1) },
                                             { "TilingType", pdf::PDFObject::createInteger(1) },
                                             { "BBox", D::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                             { "XStep", pdf::PDFObject::createInteger(10) },
                                             { "YStep", pdf::PDFObject::createInteger(10) },
                                             { "Resources", D::createDictionaryObject({ }) } }, cell);
    }

    /// Two pages 200 x 200: the rectangle filled with /P0 (the first path of the page), three squares filled with /P1,
    /// a blue square, and two uses of the form /Fm, which fills its box with /P0
    static pdf::PDFAppDocumentTab* openDocument(pdftest::AppToolShellFixture& fixture)
    {
        if (!enableTool(fixture))
        {
            return nullptr;
        }

        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObject patterns = D::createDictionaryObject({ { "P0", addTiling(&builder, QByteArrayLiteral("1 0 0 rg 0 0 4 4 re f 5 5 4 4 re f")) },
                                                                    { "P1", addTiling(&builder, QByteArrayLiteral("0 1 0 rg 0 0 5 5 re f")) } });
        const pdf::PDFObject form = D::addStreamObject(&builder, { { "Type", pdf::PDFObject::createName("XObject") },
                                                                   { "Subtype", pdf::PDFObject::createName("Form") },
                                                                   { "BBox", D::createIntegerArrayObject({ 0, 0, 20, 20 }) },
                                                                   { "Resources", D::createDictionaryObject({ { "Pattern", patterns } }) } },
                                                       QByteArrayLiteral("/Pattern cs /P0 scn 0 0 20 20 re f"));
        for (int i = 0; i < 2; ++i)
        {
            const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
            const pdf::PDFObject contents = D::addStreamObject(&builder, D::DictionaryEntries(),
                                                               QByteArrayLiteral("/Pattern cs /P0 scn 10 10 40 40 re f /P1 scn 60 10 10 10 re f 80 10 10 10 re f 100 10 10 10 re f "
                                                                                 "0 0 1 rg 130 10 10 10 re f /Fm Do q 1 0 0 1 50 100 cm /Fm Do Q\n"));
            builder.mergeTo(page, D::createDictionaryObject({ { "Resources", D::createDictionaryObject({ { "XObject", D::createDictionaryObject({ { "Fm", form } }) },
                                                                                                       { "Pattern", patterns } }) },
                                                              { "Contents", contents } }));
        }
        pdf::PDFDocument document = builder.build();
        static int s_documentCounter = 0;
        const QString path = QDir(fixture.folder()).absoluteFilePath(QStringLiteral("ContentPerformance-%1.pdf").arg(++s_documentCounter));
        if (!pdftest::AppDocumentSamples::write(document, path))
        {
            return nullptr;
        }
        return fixture.open(path);
    }

    /// The paths of the edited container in the order of the content
    static std::vector<pdf::PDFContentNodeReference> paths(const ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        const pdf::PDFContentContainerPointer container = current ? current->getContainer() : nullptr;
        return container ? D::findNodeReferences(container, Kind::Path) : std::vector<pdf::PDFContentNodeReference>();
    }

    static bool isInCell(const ToolPagesLifetimeRun& run)
    {
        const pdf::PDFAppEditContentContext* current = context(run);
        return current && current->getContainerKey().kind == pdf::PDFContentContainerKey::Kind::PatternCell;
    }

    /// The cell of the fill pattern of the path \p index of the page entered (its container is loaded on the request, the
    /// level comes at containerLoaded)
    static bool enterCell(ToolPagesLifetimeRun& run, size_t index)
    {
        const std::vector<pdf::PDFContentNodeReference> found = paths(run);
        pdf::PDFAppEditContentContext* current = context(run);
        if (!current || found.size() <= index || isInCell(run))
        {
            return true;
        }
        current->requestIsolation(found[index]);
        Steps::wait(run, [&run]()
        {
            const pdf::PDFAppEditContentContext* waiting = context(run);
            return !waiting || isInCell(run);
        });
        Steps::settle();
        return true;
    }

    static bool enterFirstCell(ToolPagesLifetimeRun& run) { return enterCell(run, 0); }
    static bool enterSecondCell(ToolPagesLifetimeRun& run) { return enterCell(run, 1); }

    /// The first object of the entered cell moved by one point (one command; nothing outside of a cell)
    static bool moveInCell(ToolPagesLifetimeRun& run)
    {
        const std::vector<pdf::PDFContentNodeReference> found = paths(run);
        pdf::PDFAppEditContentContext* current = context(run);
        if (current && !found.empty() && isInCell(run))
        {
            current->execute(pdf::PDFContentCommandFactory::createTransform({ found.front() }, QTransform::fromTranslate(1, 0)));
        }
        Steps::settle();
        return true;
    }

    static bool undo(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        if (current && current->getSession())
        {
            current->getSession()->undo();
        }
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

    /// Every level left
    static bool leave(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        if (current && !current->getIsolationPath().empty())
        {
            current->requestLeaveIsolation(int(current->getIsolationPath().size()));
        }
        Steps::settle();
        return true;
    }

    /// Another page (every level is left), then its container
    static bool otherPage(ToolPagesLifetimeRun& run)
    {
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->requestPage(current->getPageIndex() == 0 ? 1 : 0);
        }
        Steps::settle();
        return waitForContainer(run);
    }
};

/// The scenarios contentperformance*
class ContentPerformanceLifetimeScenarios
{
public:
    ContentPerformanceLifetimeScenarios() = delete;

    using H = ContentPerformanceLifetimeHelper;
    using Steps = ToolPagesLifetimeSteps;

    static void addCellBackdropSteps(std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&Steps::openTool);
        steps->push_back(&H::waitForContainer);
        steps->push_back(&H::enterFirstCell);
        steps->push_back(&H::moveInCell);
        steps->push_back(&H::undo);
        steps->push_back(&H::redo);
        steps->push_back(&H::otherPage);
        steps->push_back(&H::enterFirstCell);
        steps->push_back(&H::moveInCell);
        steps->push_back(&H::leave);
        steps->push_back(&H::undo);
        // The commands of the cells ask the question of the tool
        steps->push_back(&H::cancelAndReopen);
        steps->push_back(&H::waitForContainer);
    }

    static void addOtherCellSteps(std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&Steps::openTool);
        steps->push_back(&H::waitForContainer);
        steps->push_back(&H::enterSecondCell);
        steps->push_back(&H::moveInCell);
        steps->push_back(&H::leave);
        steps->push_back(&H::undo);
        steps->push_back(&H::redo);
        steps->push_back(&H::enterFirstCell);
        steps->push_back(&H::undo);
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

void ToolPagesLifetimePackages::registerContentPerformanceScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    ContentPerformanceLifetimeScenarios::add(scenarios, QStringLiteral("contentperformancecellbackdrop"), &ContentPerformanceLifetimeScenarios::addCellBackdropSteps);
    ContentPerformanceLifetimeScenarios::add(scenarios, QStringLiteral("contentperformanceothercell"), &ContentPerformanceLifetimeScenarios::addOtherCellSteps);
}
