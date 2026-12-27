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

// Edit Content, stage E5 (the tab Structure): the service of the structure, the tab, its item model, its loading job,
// drag and drop, the context menu, the empty state (pdfappeditcontentpanels_structure.*). The rows are the ones the
// head of pdfappeditcontentpanels_structure.h names (contract 8). The expected trees are the structure trees of the
// documents below as ISO 32000-2, 14.7.2 reads them: the children of an element in the order of /K, the type /S as
// written.

#include "appdocumentfixture.h"
#include "applocaleguard.h"
#include "contenttestdocuments.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcards_tag.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappcommand.h"
#include "pdfappeditcontentitems.h"
#include "pdfappeditcontentkeyboard.h"
#include "pdfappeditcontentmenus.h"
#include "pdfappeditcontentpanels_structure.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontentview.h"
#include "pdfappworkspace.h"

#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"

#include "pdfcontentcommands_structure.h"
#include "pdfcontenteditsession.h"
#include "pdfcontenttagging.h"
#include "pdfcontentundostack.h"
#include "pdfdocumentbuilder.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QMimeData>
#include <QPushButton>
#include <QScreen>
#include <QSignalSpy>
#include <QThreadPool>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtTest>

#include <algorithm>
#include <functional>
#include <limits>
#include <memory>

using namespace pdf;
using Documents = pdftest::ContentTestDocuments;
using Tab = PDFAppEditContentStructureTab;
using ItemModel = PDFAppEditContentStructureItemModel;

/// The documents of the rows (ISO 32000-2, 14.7.2 - 14.7.5; every element is an indirect object)
class ContentStructureGuiDocuments
{
public:
    ContentStructureGuiDocuments() = delete;

    /// The content of the page 0 of createTagged: H1 (MCID 0), P (MCID 1), an artifact, a bare square at 150 150, then
    /// \p extraUntagged bare squares of 1 x 1 at 10 100
    static QByteArray taggedPageContent(int extraUntagged)
    {
        QByteArray content("/H1 << /MCID 0 >> BDC 10 180 50 10 re f EMC\n"
                           "/P << /MCID 1 >> BDC 10 160 50 10 re f EMC\n"
                           "/Artifact BMC 0 0 200 5 re f EMC\n"
                           "150 150 20 20 re f\n");
        for (int i = 0; i < extraUntagged; ++i)
        {
            content.append("10 100 1 1 re f\n");
        }
        return content;
    }

    /// Two pages; the structure tree (Table 354, 355):
    ///   StructTreeRoot  /K [Document], /ParentTree << /Nums [0 [H1 P] 1 [P2]] >>, /ParentTreeNextKey 2
    ///     Document      /K [H1 P Part]
    ///       H1          /Pg page 0, /K 0, /T (Market Analysis)
    ///       P           /Pg page 0, /K 1
    ///       Part        /K [P2], /T (Chapter 2)
    ///         P2        /S /P, /Pg page 1, /K 0
    /// The page 0 has /StructParents 0 and taggedPageContent, the page 1 /StructParents 1 and one sequence MCID 0.
    static PDFDocumentPointer createTagged(int extraUntagged = 0)
    {
        PDFDocumentBuilder builder;
        const PDFObjectReference page0 = builder.appendPage(QRectF(0, 0, 200, 200));
        const PDFObjectReference page1 = builder.appendPage(QRectF(0, 0, 200, 200));
        builder.mergeTo(page0, Documents::createDictionaryObject({ { "Contents", Documents::addStreamObject(&builder, Documents::DictionaryEntries(), taggedPageContent(extraUntagged)) },
                                                                   { "StructParents", PDFObject::createInteger(0) } }));
        builder.mergeTo(page1, Documents::createDictionaryObject({ { "Contents", Documents::addStreamObject(&builder, Documents::DictionaryEntries(),
                                                                                                           QByteArray("/P << /MCID 0 >> BDC 10 10 20 20 re f EMC\n")) },
                                                                   { "StructParents", PDFObject::createInteger(1) } }));

        const PDFObject root = PDFObject::createReference(builder.addObject(PDFObject()));
        const PDFObject document = PDFObject::createReference(builder.addObject(PDFObject()));
        const PDFObject heading = PDFObject::createReference(builder.addObject(PDFObject()));
        const PDFObject paragraph = PDFObject::createReference(builder.addObject(PDFObject()));
        const PDFObject part = PDFObject::createReference(builder.addObject(PDFObject()));
        const PDFObject paragraph2 = PDFObject::createReference(builder.addObject(PDFObject()));

        const PDFObject parentTree = Documents::createDictionaryObject({ { "Nums", Documents::createArrayObject({ PDFObject::createInteger(0), Documents::createArrayObject({ heading, paragraph }),
                                                                                                                 PDFObject::createInteger(1), Documents::createArrayObject({ paragraph2 }) }) } });
        builder.setObject(root.getReference(), Documents::createDictionaryObject({ { "Type", PDFObject::createName("StructTreeRoot") },
                                                                                   { "K", Documents::createArrayObject({ document }) },
                                                                                   { "ParentTree", parentTree },
                                                                                   { "ParentTreeNextKey", PDFObject::createInteger(2) } }));
        builder.setObject(document.getReference(), element("Document", root, { { "K", Documents::createArrayObject({ heading, paragraph, part }) } }));
        builder.setObject(heading.getReference(), element("H1", document, { { "Pg", PDFObject::createReference(page0) }, { "K", PDFObject::createInteger(0) },
                                                                             { "T", PDFObject::createString(QByteArray("Market Analysis")) } }));
        builder.setObject(paragraph.getReference(), element("P", document, { { "Pg", PDFObject::createReference(page0) }, { "K", PDFObject::createInteger(1) } }));
        builder.setObject(part.getReference(), element("Part", document, { { "K", Documents::createArrayObject({ paragraph2 }) }, { "T", PDFObject::createString(QByteArray("Chapter 2")) } }));
        builder.setObject(paragraph2.getReference(), element("P", part, { { "Pg", PDFObject::createReference(page1) }, { "K", PDFObject::createInteger(0) } }));
        builder.mergeTo(builder.getCatalogReference(), Documents::createDictionaryObject({ { "StructTreeRoot", root },
                                                                                           { "MarkInfo", Documents::createDictionaryObject({ { "Marked", PDFObject::createBool(true) } }) } }));
        return PDFDocumentPointer(new PDFDocument(builder.build()));
    }

    /// One page with two bare squares and no /StructTreeRoot (a document without a structure)
    static PDFDocumentPointer createUntagged()
    {
        PDFDocumentBuilder builder;
        const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
        builder.mergeTo(page, Documents::createDictionaryObject({ { "Contents", Documents::addStreamObject(&builder, Documents::DictionaryEntries(),
                                                                                                          QByteArray("10 10 20 20 re f 50 50 20 20 re f\n")) } }));
        return PDFDocumentPointer(new PDFDocument(builder.build()));
    }

    /// One page with a bare square; the structure tree root > Document > \p count empty elements P (14.8.4.2:
    /// "Structure elements can be empty")
    static PDFDocumentPointer createWide(int count)
    {
        PDFDocumentBuilder builder;
        const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
        builder.mergeTo(page, Documents::createDictionaryObject({ { "Contents", Documents::addStreamObject(&builder, Documents::DictionaryEntries(), QByteArray("10 10 20 20 re f\n")) } }));

        const PDFObject root = PDFObject::createReference(builder.addObject(PDFObject()));
        const PDFObject document = PDFObject::createReference(builder.addObject(PDFObject()));
        std::vector<PDFObject> children;
        for (int i = 0; i < count; ++i)
        {
            children.push_back(PDFObject::createReference(builder.addObject(element("P", document, {}))));
        }
        builder.setObject(root.getReference(), Documents::createDictionaryObject({ { "Type", PDFObject::createName("StructTreeRoot") },
                                                                                   { "K", Documents::createArrayObject({ document }) },
                                                                                   { "ParentTree", Documents::createDictionaryObject({ { "Nums", Documents::createArrayObject({}) } }) },
                                                                                   { "ParentTreeNextKey", PDFObject::createInteger(0) } }));
        builder.setObject(document.getReference(), element("Document", root, { { "K", Documents::createArrayObject(children) } }));
        builder.mergeTo(builder.getCatalogReference(), Documents::createDictionaryObject({ { "StructTreeRoot", root } }));
        return PDFDocumentPointer(new PDFDocument(builder.build()));
    }

    /// One page with a bare square; the structure tree (ISO 32000-2, 14.8.4.8.3, Table 371, the row groups THead / TBody):
    ///   Document > [Table A > [THead > TR > [TH, TH, TH], TBody > TR > [TD, TD], TR > [TD]], Table B > TR > TD]
    /// A: 3 rows (one in THead, one in TBody, one directly), the most cells of a row 3; B: 1 row, 1 cell
    static PDFDocumentPointer createTables()
    {
        PDFDocumentBuilder builder;
        const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
        builder.mergeTo(page, Documents::createDictionaryObject({ { "Contents", Documents::addStreamObject(&builder, Documents::DictionaryEntries(), QByteArray("10 10 20 20 re f\n")) } }));

        auto add = [&builder]() { return PDFObject::createReference(builder.addObject(PDFObject())); };
        const PDFObject root = add();
        const PDFObject document = add();
        const PDFObject tableA = add();
        const PDFObject head = add();
        const PDFObject headRow = add();
        const PDFObject th1 = add();
        const PDFObject th2 = add();
        const PDFObject th3 = add();
        const PDFObject body = add();
        const PDFObject bodyRow = add();
        const PDFObject td1 = add();
        const PDFObject td2 = add();
        const PDFObject directRow = add();
        const PDFObject td3 = add();
        const PDFObject tableB = add();
        const PDFObject rowB = add();
        const PDFObject cellB = add();

        builder.setObject(root.getReference(), Documents::createDictionaryObject({ { "Type", PDFObject::createName("StructTreeRoot") },
                                                                                   { "K", Documents::createArrayObject({ document }) },
                                                                                   { "ParentTree", Documents::createDictionaryObject({ { "Nums", Documents::createArrayObject({}) } }) },
                                                                                   { "ParentTreeNextKey", PDFObject::createInteger(0) } }));
        builder.setObject(document.getReference(), element("Document", root, { { "K", Documents::createArrayObject({ tableA, tableB }) } }));
        builder.setObject(tableA.getReference(), element("Table", document, { { "K", Documents::createArrayObject({ head, body, directRow }) } }));
        builder.setObject(head.getReference(), element("THead", tableA, { { "K", Documents::createArrayObject({ headRow }) } }));
        builder.setObject(headRow.getReference(), element("TR", head, { { "K", Documents::createArrayObject({ th1, th2, th3 }) } }));
        for (const PDFObject& cell : { th1, th2, th3 })
        {
            builder.setObject(cell.getReference(), element("TH", headRow, {}));
        }
        builder.setObject(body.getReference(), element("TBody", tableA, { { "K", Documents::createArrayObject({ bodyRow }) } }));
        builder.setObject(bodyRow.getReference(), element("TR", body, { { "K", Documents::createArrayObject({ td1, td2 }) } }));
        builder.setObject(td1.getReference(), element("TD", bodyRow, {}));
        builder.setObject(td2.getReference(), element("TD", bodyRow, {}));
        builder.setObject(directRow.getReference(), element("TR", tableA, { { "K", Documents::createArrayObject({ td3 }) } }));
        builder.setObject(td3.getReference(), element("TD", directRow, {}));
        builder.setObject(tableB.getReference(), element("Table", document, { { "K", Documents::createArrayObject({ rowB }) } }));
        builder.setObject(rowB.getReference(), element("TR", tableB, { { "K", Documents::createArrayObject({ cellB }) } }));
        builder.setObject(cellB.getReference(), element("TD", rowB, {}));
        builder.mergeTo(builder.getCatalogReference(), Documents::createDictionaryObject({ { "StructTreeRoot", root } }));
        return PDFDocumentPointer(new PDFDocument(builder.build()));
    }

private:
    /// << /Type /StructElem /S type /P parent more... >> (Table 355)
    static PDFObject element(const char* type, const PDFObject& parent, Documents::DictionaryEntries more)
    {
        Documents::DictionaryEntries entries = { { "Type", PDFObject::createName("StructElem") }, { "S", PDFObject::createName(type) }, { "P", parent } };
        entries.insert(entries.end(), more.begin(), more.end());
        return Documents::createDictionaryObject(std::move(entries));
    }
};

/// A context of the test registry over a document, the tab Structure in a window of its own; a canvas with the tool
/// Select on request
class ContentStructureGuiSetup
{
public:
    explicit ContentStructureGuiSetup(PDFDocumentPointer document, bool hasTools = false, bool hasTagCards = false)
    {
        PDFAppEditContentCardStack::registerParts(&registry);
        PDFAppEditContentMenus::registerParts(&registry);
        if (hasTools)
        {
            PDFAppEditContentTools::registerParts(&registry);
            PDFAppEditContentItems::registerParts(&registry);
        }
        PDFAppEditContentStructurePanel::registerParts(&registry);
        if (hasTagCards)
        {
            // The actions of the tags (Remove Tag of the key Delete)
            PDFAppEditContentTagCards::registerParts(&registry);
        }
        context = new PDFAppEditContentContext(std::move(document), PDFCMSPointer(), &registry, nullptr);
    }

    ~ContentStructureGuiSetup()
    {
        // The parts first, then the context (order 2 of the destruction)
        for (QWidget* widget : { static_cast<QWidget*>(tab.data()), canvasWindow.data() })
        {
            if (widget)
            {
                PDFDeferredDeletion::retire(widget);
            }
        }
        if (context)
        {
            PDFDeferredDeletion::retire(context.data());
        }
        PDFDeferredDeletion::flush();
    }

    static int timeout(int milliseconds)
    {
        return int(milliseconds * pdftest::AppDocumentFixture::getTimeoutFactor());
    }

    /// Processes the events until the condition holds (the time limit scaled)
    static bool waitFor(const std::function<bool()>& condition)
    {
        QElapsedTimer timer;
        timer.start();
        while (!condition())
        {
            if (timer.elapsed() > timeout(15000))
            {
                return false;
            }
            QTest::qWait(5);
        }
        return true;
    }

    static void settle()
    {
        for (int i = 0; i < 20; ++i)
        {
            QCoreApplication::processEvents();
        }
    }

    /// A canvas of the context in a window at the left top of the screen (before open)
    void createCanvas()
    {
        canvasWindow = new QWidget();
        QVBoxLayout* layout = new QVBoxLayout(canvasWindow);
        canvas = new PDFAppEditContentCanvas(context, canvasWindow);
        layout->addWidget(canvas, 1);
        canvasWindow->resize(400, 500);
        canvasWindow->move(0, 0);
        canvasWindow->show();
        QVERIFY(QTest::qWaitForWindowExposed(canvasWindow));
    }

    /// Shows the page, waits for its container, shows the tab and waits for its rows over the structure model
    bool open(PDFInteger pageIndex = 0, bool isDocumentScope = false)
    {
        if (isDocumentScope)
        {
            context->getOptions()->setValue(QString::fromLatin1(PDFAppEditContentOptions::STRUCTURE_SCOPE), QStringLiteral("document"));
        }
        QSignalSpy loaded(context.data(), &PDFAppEditContentContext::containerChanged);
        context->setPage(pageIndex);
        if (!context->getContainer() && !loaded.wait(timeout(15000)))
        {
            return false;
        }
        tab = new Tab(context, state(), nullptr);
        tab->resize(300, 600);
        tab->show();
        if (!QTest::qWaitForWindowExposed(tab))
        {
            return false;
        }
        return waitForRows();
    }

    /// The rows are built over the model of the session and the content of the shown page
    bool waitForRows()
    {
        const bool isRead = waitFor([this]() { return service() && service()->getModel() && itemModel()->getSnapshot().model == service()->getModel() &&
                                                       (!context->getContainer() || itemModel()->getSnapshot().page) && !state()->isRowsBuildPending(); });
        settle();
        return isRead;
    }

    PDFAppEditContentStructureTabService* service() const { return PDFAppEditContentStructureTabService::find(context.data()); }
    PDFAppEditContentStructureTabState* state() const { return PDFAppEditContentStructureTabState::find(context.data()); }
    ItemModel* itemModel() const { return state()->getItemModel(); }
    PDFContentEditSession* session() const { return context->getSession(); }
    PDFTreeView* tree() const { return tab->getTree(); }

    /// The element of the type, whose parent has the type \p parentType (the first in the order of the model)
    PDFContentStructureElementId element(const QByteArray& type, const QByteArray& parentType) const
    {
        const PDFContentStructureModelPointer model = session()->getStructure();
        for (const PDFContentStructureElement& candidate : model ? model->getElements() : std::vector<PDFContentStructureElement>())
        {
            const PDFContentStructureElement* parent = model->getElement(candidate.parent);
            if (!candidate.isRemoved && candidate.type == type && parent && (parentType.isEmpty() ? candidate.parent == 0 : parent->type == parentType))
            {
                return candidate.id;
            }
        }
        return -1;
    }

    /// The text of the tree: the rows by their types, the child elements in brackets (the object rows of Artifacts and
    /// Not tagged are not listed)
    QString treeText(const QModelIndex& parent = QModelIndex()) const
    {
        QStringList rows;
        const ItemModel* model = itemModel();
        for (int row = 0; row < model->rowCount(parent); ++row)
        {
            const QModelIndex index = model->index(row, 0, parent);
            QString text = index.data(Qt::DisplayRole).toString();
            if (model->getKind(index) == ItemModel::ElementKind && model->rowCount(index) > 0)
            {
                text += QStringLiteral(" [%1]").arg(treeText(index));
            }
            rows.append(text);
        }
        return rows.join(QStringLiteral(", "));
    }

    /// Selects the rows in the view as a click does (the selection model), and lets the relay deliver
    void selectRows(const std::vector<QModelIndex>& indexes)
    {
        QItemSelection selection;
        for (const QModelIndex& index : indexes)
        {
            selection.select(index, index);
        }
        tree()->selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        if (!indexes.empty())
        {
            tree()->selectionModel()->setCurrentIndex(indexes.back(), QItemSelectionModel::NoUpdate);
        }
        settle();
    }

    std::vector<PDFContentNodeReference> paths() const
    {
        return Documents::findNodeReferences(context->getContainer(), PDFContentNodeKind::Path);
    }

    /// The structure commands of the core are there (P51; the factories of the skeleton return nullptr)
    static bool isCommandsReady()
    {
        return PDFContentStructureCommands::createAddTag(0, -1, QByteArray("P")) != nullptr;
    }

    PDFAppEditContentRegistry registry;
    QPointer<PDFAppEditContentContext> context;
    QPointer<Tab> tab;
    QPointer<QWidget> canvasWindow;
    PDFAppEditContentCanvas* canvas = nullptr;
};

class AppToolContentStructureTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void tabShowsTree();
    void tabPageScope();
    void tabDocumentScope();
    void tabArtifactsAndNotTaggedCounts();
    void tabObjectRowsBounded();
    void tabSelectionToContext();
    void tabContextToSelection();
    void tabSelectionNoLoop();
    void tabCanvasSelectionMarksRow();
    void tabKeepsExpandedAfterCommand();
    void tabKeepsExpandedAfterUndo();
    void tabDropTagsMovesFromEventLoop();
    void tabDropObjectsTags();
    void tabCanvasMoveBecomesDrag();
    void tabSelectionDropsRemovedElement();
    void tabDropOnArtifacts();
    void tabDropIntoDescendantRefused();
    void tabEmptyState();
    void tabNewTag();
    void tabServiceRequestsModelOnce();
    void tabJobForLargePage();
    void tabJobRestartsAfterChange();
    void tabLevelByLevel();
    void tabMovePlace();
    void tabDragStatusText();
    void servicePageContentOfRegistered();

    // After the reviews R26, R27 (FX32)
    void tabNewTagThisPage();
    void tabEmptyStateThisPage();
    void tabUndoRemovalThisPage();
    void tabJobKeepsRows();
    void tabNotTaggedHiddenAtZero();
    void tabTableSummary();
    void tabStatusTextWithoutContent();
    void tabKeysMoveTag();
    void tabKeysDeleteAndEnter();
    void tabKeyRowsListed();
    void tabSubtitleCountedOnce();

    // After the reviews R29, R30 (FX33)
    void tabPinsLeaveWithPage();
    void tabSessionReplacedDropsRows();
    void tabSelectedDocumentObjects();
    void tabKeyRefusalTexts();
};

void AppToolContentStructureTest::tabShowsTree()
{
    // Whole document: the children of the root (the root itself is no row) in the order of /K, then the rows Artifacts
    // and Not tagged; the type as written, the title as the description; the top level open at the first rows
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0, true));
    QCOMPARE(setup.treeText(), QStringLiteral("Document [H1, P, Part [P]], Artifacts, Not tagged"));
    QCOMPARE(setup.tab->getSubtitle()->text(), QStringLiteral("Tagged PDF · 5 tags · 2 on this page"));

    const QModelIndex document = setup.itemModel()->findElement(setup.element("Document", QByteArray()));
    QVERIFY(document.isValid());
    QVERIFY(setup.tree()->isExpanded(document));
    const QModelIndex heading = setup.itemModel()->findElement(setup.element("H1", "Document"));
    QCOMPARE(heading.data(ItemModel::DescriptionRole).toString(), QStringLiteral("Market Analysis"));
    QCOMPARE(heading.data(ItemModel::ElementRole).toLongLong(), qlonglong(setup.element("H1", "Document")));
    QCOMPARE(heading.internalId(), quintptr(setup.element("H1", "Document") + 1));
    QVERIFY(setup.tab->getNote()->isVisible());
    QVERIFY(!setup.tab->getEmptyText()->isVisible());
}

void AppToolContentStructureTest::tabPageScope()
{
    // This page: the elements with content on the page and their ancestors (Part has content only on the page 1);
    // on the page 1 Part and its P
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0));
    QCOMPARE(setup.treeText(), QStringLiteral("Document [H1, P], Artifacts, Not tagged"));
    QVERIFY(setup.tab->getPageChip()->isChecked());
    QVERIFY(!setup.tab->getDocumentChip()->isChecked());

    QSignalSpy loaded(setup.context.data(), &PDFAppEditContentContext::containerChanged);
    setup.context->setPage(1);
    QVERIFY(setup.context->getContainer() || loaded.wait(ContentStructureGuiSetup::timeout(15000)));
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup]() { return setup.itemModel()->getSnapshot().page &&
                                                                  setup.itemModel()->getSnapshot().page->container == setup.context->getContainerKey(); }));
    setup.settle();
    // The page 1 has no object, which is not tagged: no row Not tagged (R27-7, frames 3 - 5)
    QCOMPARE(setup.treeText(), QStringLiteral("Document [Part [P]], Artifacts"));
}

void AppToolContentStructureTest::tabDocumentScope()
{
    // The chips switch the scope (the option STRUCTURE_SCOPE); an expanded row stays expanded across the switch (the
    // expanded elements are kept by the state, not by the view)
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0));
    QVERIFY(setup.tab->getPageChip()->isChecked());

    setup.tab->getDocumentChip()->click();
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup]() { return !setup.itemModel()->getSnapshot().isPageScope; }));
    setup.settle();
    QCOMPARE(setup.context->getOptions()->getValue(QString::fromLatin1(PDFAppEditContentOptions::STRUCTURE_SCOPE)).toString(), QStringLiteral("document"));
    QVERIFY(setup.tab->getDocumentChip()->isChecked());
    QVERIFY(!setup.tab->getPageChip()->isChecked());
    QCOMPARE(setup.treeText(), QStringLiteral("Document [H1, P, Part [P]], Artifacts, Not tagged"));

    const PDFContentStructureElementId part = setup.element("Part", "Document");
    QVERIFY(!setup.tree()->isExpanded(setup.itemModel()->findElement(part)));
    setup.tree()->setExpanded(setup.itemModel()->findElement(part), true);
    QVERIFY(setup.state()->isElementExpanded(part));

    // Clicking the checked chip again changes nothing
    setup.tab->getDocumentChip()->click();
    setup.settle();
    QVERIFY(setup.tab->getDocumentChip()->isChecked());

    setup.tab->getPageChip()->click();
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup]() { return setup.itemModel()->getSnapshot().isPageScope; }));
    setup.tab->getDocumentChip()->click();
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup]() { return !setup.itemModel()->getSnapshot().isPageScope; }));
    setup.settle();
    QVERIFY(setup.tree()->isExpanded(setup.itemModel()->findElement(part)));
    QVERIFY(setup.tree()->isExpanded(setup.itemModel()->findElement(setup.element("Document", QByteArray()))));
}

void AppToolContentStructureTest::tabArtifactsAndNotTaggedCounts()
{
    // The page 0 has one artifact (/Artifact BMC, 14.8.2.2.2) and one bare square: "1 object" each; the rows expand
    // to read-only rows of their objects
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0));
    const QModelIndex artifacts = setup.itemModel()->getArtifactsIndex();
    const QModelIndex notTagged = setup.itemModel()->getNotTaggedIndex();
    QCOMPARE(artifacts.data(Qt::DisplayRole).toString(), QStringLiteral("Artifacts"));
    QCOMPARE(artifacts.data(ItemModel::DescriptionRole).toString(), QStringLiteral("1 object"));
    QCOMPARE(notTagged.data(Qt::DisplayRole).toString(), QStringLiteral("Not tagged"));
    QCOMPARE(notTagged.data(ItemModel::DescriptionRole).toString(), QStringLiteral("1 object"));
    QCOMPARE(setup.itemModel()->rowCount(artifacts), 1);
    QCOMPARE(setup.itemModel()->rowCount(notTagged), 1);

    const QModelIndex object = setup.itemModel()->index(0, 0, notTagged);
    QCOMPARE(setup.itemModel()->getKind(object), int(ItemModel::ObjectKind));
    QCOMPARE(object.data(Qt::DisplayRole).toString(), QStringLiteral("Path"));
    QCOMPARE(object.data(ItemModel::DescriptionRole).toString(), QStringLiteral("Rectangle"));
    QVERIFY(!(setup.itemModel()->flags(object) & Qt::ItemIsSelectable));
    QVERIFY(!(setup.itemModel()->flags(notTagged) & Qt::ItemIsSelectable));

    // A click on the row Not tagged selects its objects (from the event loop), the structure selection stays empty
    const PDFContentNodeReference bare = setup.paths()[3];
    Q_EMIT setup.tree()->clicked(notTagged);
    setup.settle();
    QCOMPARE(setup.context->getSelection()->getNodes(), std::vector<PDFContentNodeReference>({ bare }));
    QVERIFY(setup.context->getStructureSelection().isEmpty());
}

void AppToolContentStructureTest::tabObjectRowsBounded()
{
    // 1002 bare objects: 1000 object rows and one row "… and 2 more" (the bound of the form rows of the tab Objects);
    // the count in the locale of an English system (the frames: "1,592")
    pdftest::AppSystemLocaleGuard locale(QLocale(QLocale::English, QLocale::UnitedStates));
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged(1001));
    QVERIFY(setup.open(0));
    const QModelIndex notTagged = setup.itemModel()->getNotTaggedIndex();
    QCOMPARE(notTagged.data(ItemModel::DescriptionRole).toString(), QStringLiteral("1,002 objects"));
    QCOMPARE(setup.itemModel()->rowCount(notTagged), 1001);
    const QModelIndex more = setup.itemModel()->index(1000, 0, notTagged);
    QCOMPARE(setup.itemModel()->getKind(more), int(ItemModel::MoreKind));
    QCOMPARE(more.data(Qt::DisplayRole).toString(), QStringLiteral("… and 2 more"));
    QCOMPARE(setup.itemModel()->getKind(setup.itemModel()->index(999, 0, notTagged)), int(ItemModel::ObjectKind));
    QVERIFY(!setup.itemModel()->index(1001, 0, notTagged).isValid());
}

void AppToolContentStructureTest::tabSelectionToContext()
{
    // A row selected in the view is the structure selection of the context (from the event loop); the status text of the
    // frame -structure
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0, true));
    const PDFContentStructureElementId heading = setup.element("H1", "Document");
    const PDFContentStructureElementId paragraph = setup.element("P", "Document");

    setup.tree()->selectionModel()->select(setup.itemModel()->findElement(heading), QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    QVERIFY(setup.context->getStructureSelection().isEmpty());
    setup.settle();
    QCOMPARE(setup.context->getStructureSelection(), PDFAppEditContentStructureSelection::createElements({ heading }));
    QCOMPARE(setup.context->getPartStatusText(true), QStringLiteral("Tag “H1” · its content on the page is outlined · the order of the tree is the reading order"));

    // Two rows: the current one is the last; the row Artifacts alone is the selection of the artifacts
    setup.selectRows({ setup.itemModel()->findElement(heading), setup.itemModel()->findElement(paragraph) });
    QCOMPARE(setup.context->getStructureSelection(), PDFAppEditContentStructureSelection::createElements({ heading, paragraph }));
    QCOMPARE(setup.context->getPartStatusText(true), QStringLiteral("2 tags · their content on the page is outlined · the order of the tree is the reading order"));
    setup.selectRows({ setup.itemModel()->getArtifactsIndex() });
    QVERIFY(setup.context->getStructureSelection().isArtifacts());
    QCOMPARE(setup.context->getPartStatusText(true), QStringLiteral("Artifacts are outside the structure tree · a screen reader skips them"));
    setup.selectRows({});
    QVERIFY(setup.context->getStructureSelection().isEmpty());
    QCOMPARE(setup.context->getPartStatusText(true), QString());
}

void AppToolContentStructureTest::tabContextToSelection()
{
    // The structure selection set by another part (a card) selects the rows; a selection of objects clears it
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0, true));
    const PDFContentStructureElementId paragraph = setup.element("P", "Part");
    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ paragraph }));
    setup.settle();
    const QModelIndexList rows = setup.tree()->selectionModel()->selectedRows();
    QCOMPARE(rows.size(), 1);
    QCOMPARE(setup.itemModel()->getElement(rows.front()), paragraph);
    QCOMPARE(setup.itemModel()->getElement(setup.tree()->selectionModel()->currentIndex()), paragraph);
    QCOMPARE(setup.context->getStructureSelection(), PDFAppEditContentStructureSelection::createElements({ paragraph }));

    setup.context->getSelection()->setNode(setup.paths()[0]);
    setup.settle();
    QVERIFY(setup.context->getStructureSelection().isEmpty());
    QVERIFY(setup.tree()->selectionModel()->selectedRows().isEmpty());
}

void AppToolContentStructureTest::tabSelectionNoLoop()
{
    // One click, one change of the structure selection: the tab does not take its own echo for a click
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0, true));
    QSignalSpy changed(setup.context.data(), &PDFAppEditContentContext::structureSelectionChanged);
    setup.selectRows({ setup.itemModel()->findElement(setup.element("H1", "Document")) });
    setup.settle();
    QCOMPARE(changed.count(), 1);
    setup.selectRows({ setup.itemModel()->findElement(setup.element("P", "Document")) });
    setup.settle();
    QCOMPARE(changed.count(), 2);

    // The context sets it (a card): one change, the view follows without another one
    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ setup.element("Part", "Document") }));
    setup.settle();
    QCOMPARE(changed.count(), 3);
}

void AppToolContentStructureTest::tabCanvasSelectionMarksRow()
{
    // An object selected on the canvas: the row of its tag is marked as current, the structure selection stays empty
    // (contract 7: the nearest marked content with an MCID decides)
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0, true));
    const std::vector<PDFContentNodeReference> paths = setup.paths();
    setup.context->getSelection()->setNode(paths[0]);
    setup.settle();
    const QModelIndex heading = setup.itemModel()->findElement(setup.element("H1", "Document"));
    QVERIFY(setup.context->getStructureSelection().isEmpty());
    QVERIFY(heading.data(ItemModel::IsMarkedRole).toBool());
    QVERIFY(setup.tree()->selectionModel()->selectedRows().isEmpty());

    // The artifact marks Artifacts, the bare square Not tagged (one mark at a time)
    setup.context->getSelection()->setNode(paths[2]);
    setup.settle();
    QVERIFY(setup.itemModel()->getArtifactsIndex().data(ItemModel::IsMarkedRole).toBool());
    QVERIFY(!heading.data(ItemModel::IsMarkedRole).toBool());
    setup.context->getSelection()->setNode(paths[3]);
    setup.settle();
    QVERIFY(setup.itemModel()->getNotTaggedIndex().data(ItemModel::IsMarkedRole).toBool());
    QVERIFY(!setup.itemModel()->getArtifactsIndex().data(ItemModel::IsMarkedRole).toBool());

    // A selected tag: no mark
    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ setup.element("P", "Document") }));
    setup.settle();
    QCOMPARE(setup.itemModel()->getMark(), ItemModel::Mark::None);
}

void AppToolContentStructureTest::tabKeepsExpandedAfterCommand()
{
    // A command of the structure builds the rows again (a reset): the open branches and the selection come back
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0, true));
    if (!ContentStructureGuiSetup::isCommandsReady())
    {
        QFAIL("no command from PDFContentStructureCommands::createSetTagProperties");
    }
    const PDFContentStructureElementId part = setup.element("Part", "Document");
    const PDFContentStructureElementId heading = setup.element("H1", "Document");
    setup.tree()->setExpanded(setup.itemModel()->findElement(part), true);
    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ heading }));
    setup.settle();
    const int rebuilds = setup.state()->getRebuildCount();

    PDFContentStructureProperties properties;
    properties.title = QStringLiteral("Overview");
    QVERIFY(setup.context->execute(PDFContentStructureCommands::createSetTagProperties({ heading }, properties)));
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup, rebuilds]() { return setup.state()->getRebuildCount() > rebuilds; }));
    setup.settle();
    QCOMPARE(setup.itemModel()->findElement(heading).data(ItemModel::DescriptionRole).toString(), QStringLiteral("Overview"));
    QVERIFY(setup.tree()->isExpanded(setup.itemModel()->findElement(part)));
    QVERIFY(setup.tree()->isExpanded(setup.itemModel()->findElement(setup.element("Document", QByteArray()))));
    QCOMPARE(setup.itemModel()->getElement(setup.tree()->selectionModel()->selectedRows().value(0)), heading);
}

void AppToolContentStructureTest::tabKeepsExpandedAfterUndo()
{
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0, true));
    if (!ContentStructureGuiSetup::isCommandsReady())
    {
        QFAIL("no command from PDFContentStructureCommands::createSetTagProperties");
    }
    const PDFContentStructureElementId part = setup.element("Part", "Document");
    const PDFContentStructureElementId heading = setup.element("H1", "Document");
    setup.tree()->setExpanded(setup.itemModel()->findElement(part), true);
    PDFContentStructureProperties properties;
    properties.title = QStringLiteral("Overview");
    QVERIFY(setup.context->execute(PDFContentStructureCommands::createSetTagProperties({ heading }, properties)));
    setup.settle();
    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ heading }));
    setup.settle();

    const int rebuilds = setup.state()->getRebuildCount();
    QVERIFY(setup.session()->undo().has_value());
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup, rebuilds]() { return setup.state()->getRebuildCount() > rebuilds; }));
    setup.settle();
    QCOMPARE(setup.itemModel()->findElement(heading).data(ItemModel::DescriptionRole).toString(), QStringLiteral("Market Analysis"));
    QVERIFY(setup.tree()->isExpanded(setup.itemModel()->findElement(part)));
    QCOMPARE(setup.itemModel()->getElement(setup.tree()->selectionModel()->selectedRows().value(0)), heading);
}

void AppToolContentStructureTest::tabDropTagsMovesFromEventLoop()
{
    // A drop of a tag row onto Part: dropMimeData only records it and returns false; the model of the session is the
    // same object until the events are processed; then MoveTag has run (P is the last child of Part, 14.7.2 /K)
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0, true));
    const PDFContentStructureElementId paragraph = setup.element("P", "Document");
    const PDFContentStructureElementId part = setup.element("Part", "Document");
    std::unique_ptr<QMimeData> data(setup.itemModel()->mimeData({ setup.itemModel()->findElement(paragraph) }));
    QVERIFY(data);
    quint64 version = 0;
    std::vector<PDFContentStructureElementId> elements;
    QVERIFY(PDFAppEditContentStructurePanel::decodeTagsMimeData(data.get(), &version, &elements));
    QCOMPARE(version, setup.session()->getStructure()->getVersion());
    QCOMPARE(elements, std::vector<PDFContentStructureElementId>({ paragraph }));

    // Tags of another model (an older one, another window) are refused; tags are never dropped onto Artifacts
    std::unique_ptr<QMimeData> old(PDFAppEditContentStructurePanel::createTagsMimeData(version + 1, elements));
    const QModelIndex partIndex = setup.itemModel()->findElement(part);
    QVERIFY(!setup.itemModel()->canDropMimeData(old.get(), Qt::MoveAction, -1, 0, partIndex));
    QVERIFY(!setup.itemModel()->canDropMimeData(data.get(), Qt::MoveAction, -1, 0, setup.itemModel()->getArtifactsIndex()));
    QVERIFY(setup.itemModel()->canDropMimeData(data.get(), Qt::MoveAction, -1, 0, partIndex));

    const PDFContentStructureModelPointer before = setup.session()->getStructure();
    QVERIFY(!setup.itemModel()->dropMimeData(data.get(), Qt::MoveAction, -1, 0, partIndex));
    QVERIFY(setup.itemModel()->isDropPending());
    QCOMPARE(setup.session()->getStructure(), before);
    if (!ContentStructureGuiSetup::isCommandsReady())
    {
        QFAIL("no command from PDFContentStructureCommands::createMoveTag");
    }
    setup.settle();
    QVERIFY(!setup.itemModel()->isDropPending());
    const PDFContentStructureModelPointer after = setup.session()->getStructure();
    QVERIFY(after != before);
    QCOMPARE(after->getElement(paragraph)->parent, part);
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(1));
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup, after]() { return setup.itemModel()->getSnapshot().model == after; }));
    setup.settle();
    QCOMPARE(setup.treeText(), QStringLiteral("Document [H1, Part [P, P]], Artifacts, Not tagged"));
    QVERIFY(setup.tree()->isExpanded(setup.itemModel()->findElement(part)));
}

void AppToolContentStructureTest::tabDropObjectsTags()
{
    // The bare square selected and dropped onto H1: TagContent into H1 (contract 2) from the event loop; H1 has two
    // content items now
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0, true));
    const PDFContentNodeReference bare = setup.paths()[3];
    setup.context->getSelection()->setNode(bare);
    setup.settle();
    const PDFContentStructureElementId heading = setup.element("H1", "Document");

    QMimeData data;
    data.setData(QString::fromLatin1(PDFAppEditContentView::NODES_MIME_TYPE), QByteArray("x"));
    const QModelIndex headingIndex = setup.itemModel()->findElement(heading);
    QVERIFY(setup.itemModel()->canDropMimeData(&data, Qt::MoveAction, -1, 0, headingIndex));
    QVERIFY(!setup.itemModel()->canDropMimeData(&data, Qt::MoveAction, 0, 0, headingIndex));
    QVERIFY(!setup.itemModel()->dropMimeData(&data, Qt::MoveAction, -1, 0, headingIndex));
    QVERIFY(!setup.session()->getUndoStack()->canUndo());
    if (!ContentStructureGuiSetup::isCommandsReady())
    {
        QFAIL("no command from PDFContentStructureCommands::createTagContent");
    }
    setup.settle();
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(1));
    QCOMPARE(setup.session()->getStructure()->getElement(heading)->children.size(), size_t(2));
}

void AppToolContentStructureTest::tabCanvasMoveBecomesDrag()
{
    // The line of K5 in the tool Select: a move of the selection, whose pointer comes over the tree of the tab
    // Structure (PDFAppEditContentTabEntry::isNodesDropTargetAt), becomes a drag of its objects (QDrag; the offscreen
    // platform ends it at once without a drop) - the move ends without a command, the object is back
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged(), true);
    setup.createCanvas();
    QVERIFY(setup.open(0, true));
    PDFAppEditContentView* view = setup.canvas->getView();
    view->setZoom(72.0 / view->logicalDpiX());
    view->centerOn(QPointF(100.0, 100.0));
    setup.settle();

    // The tab to the right of the canvas, on the screen (QApplication::widgetAt finds only a window on a screen)
    setup.tab->resize(300, 400);
    setup.tab->move(setup.canvasWindow->frameGeometry().right() + 20, 0);
    QVERIFY(QTest::qWaitForWindowExposed(setup.tab));
    QVERIFY(QGuiApplication::primaryScreen()->geometry().contains(setup.tab->frameGeometry()));
    QWidget* treeViewport = setup.tree()->viewport();
    const QPoint overTree = treeViewport->mapToGlobal(treeViewport->rect().center());
    QCOMPARE(QApplication::widgetAt(overTree), treeViewport);
    QVERIFY(setup.context->isNodesDropTargetAt(overTree));
    QVERIFY(PDFAppEditContentStructureTab::isTreeAt(setup.context, overTree));
    QVERIFY(!setup.context->isNodesDropTargetAt(view->viewport()->mapToGlobal(QPoint(10, 10))));

    // The bare square at 150 150 (20 x 20)
    const PDFContentNodeReference bare = setup.paths()[3];
    const QRectF box = PDFAppEditContentGeometryHelper::getPageBoundingBox(setup.context, bare);
    QVERIFY(!box.isEmpty());
    QWidget* viewport = view->viewport();
    const QPoint from = view->mapFromScene(box.center());
    const QPoint inside = from + QPoint(4, 0);
    const QPoint overTreePixel = viewport->mapFromGlobal(overTree);
    PDFAppEditContentSelectTool* select = dynamic_cast<PDFAppEditContentSelectTool*>(setup.context->getToolController()->getActiveTool());
    QVERIFY(select);
    const auto send = [viewport](QEvent::Type type, const QPoint& position, Qt::MouseButton button, Qt::MouseButtons buttons)
    {
        QMouseEvent event(type, QPointF(position), viewport->mapToGlobal(QPointF(position)), button, buttons, Qt::NoModifier);
        QApplication::sendEvent(viewport, &event);
    };
    send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseMove, inside + QPoint(QApplication::startDragDistance() + 2, 0), Qt::NoButton, Qt::LeftButton);
    QCOMPARE(select->getGesture(), PDFAppEditContentSelectTool::Gesture::Move);
    send(QEvent::MouseMove, overTreePixel, Qt::NoButton, Qt::LeftButton);
    QCOMPARE(select->getGesture(), PDFAppEditContentSelectTool::Gesture::None);
    send(QEvent::MouseButtonRelease, overTreePixel, Qt::LeftButton, Qt::NoButton);
    setup.settle();
    QVERIFY(setup.session()->getUndoStack()->isClean());
    QCOMPARE(PDFAppEditContentGeometryHelper::getPageBoundingBox(setup.context, bare), box);
}

void AppToolContentStructureTest::tabSelectionDropsRemovedElement()
{
    // New Tag selects the new element; Undo of the AddTag removes it - the context drops it from the structure
    // selection (PDFAppEditContentContext::onSessionModelChanged)
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0, true));
    if (!ContentStructureGuiSetup::isCommandsReady())
    {
        QFAIL("no command from PDFContentStructureCommands::createAddTag");
    }
    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ setup.element("Part", "Document") }));
    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::TAG_NEW), QStringLiteral("type:Figure")));
    setup.settle();
    const PDFContentStructureElementId figure = setup.element("Figure", "Part");
    QVERIFY(figure > 0);
    QCOMPARE(setup.context->getStructureSelection(), PDFAppEditContentStructureSelection::createElements({ figure }));

    QSignalSpy changed(setup.context.data(), &PDFAppEditContentContext::structureSelectionChanged);
    QVERIFY(setup.session()->undo().has_value());
    setup.settle();
    QVERIFY(setup.context->getStructureSelection().isEmpty());
    QCOMPARE(changed.count(), 1);
}

void AppToolContentStructureTest::tabDropOnArtifacts()
{
    // Objects dropped onto Artifacts: MarkArtifact (generic, contract 3); onto Not tagged: Untag
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0, true));
    const PDFContentNodeReference bare = setup.paths()[3];
    setup.context->getSelection()->setNode(bare);
    setup.settle();

    QMimeData data;
    data.setData(QString::fromLatin1(PDFAppEditContentView::NODES_MIME_TYPE), QByteArray("x"));
    QVERIFY(!setup.itemModel()->dropMimeData(&data, Qt::MoveAction, -1, 0, setup.itemModel()->getArtifactsIndex()));
    if (!ContentStructureGuiSetup::isCommandsReady())
    {
        QFAIL("no command from PDFContentStructureCommands::createMarkArtifact");
    }
    setup.settle();
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(1));
    const std::vector<PDFContentNodeReference> selected = setup.context->getSelection()->getNodes();
    QVERIFY(!selected.empty());
    QCOMPARE(PDFContentTagging::getTagOfNode(setup.context->getContainer().get(), setup.session()->getStructure().get(), selected.front().node).kind,
             PDFContentNodeTag::Kind::Artifact);
}

void AppToolContentStructureTest::tabDropIntoDescendantRefused()
{
    // Document dropped onto its own descendant P: the core refuses (contract 4); the text of the refusal is the text
    // the tool shows, the model is the same
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0, true));
    if (!ContentStructureGuiSetup::isCommandsReady())
    {
        QFAIL("no command from PDFContentStructureCommands::createMoveTag");
    }
    const PDFContentStructureElementId document = setup.element("Document", QByteArray());
    std::unique_ptr<QMimeData> data(setup.itemModel()->mimeData({ setup.itemModel()->findElement(document) }));
    const PDFContentStructureModelPointer before = setup.session()->getStructure();
    QSignalSpy refused(setup.context.data(), &PDFAppEditContentContext::commandRefused);
    QVERIFY(!setup.itemModel()->dropMimeData(data.get(), Qt::MoveAction, -1, 0, setup.itemModel()->findElement(setup.element("P", "Document"))));
    setup.settle();
    QCOMPARE(refused.count(), 1);
    QCOMPARE(setup.context->getLastRefusalText(), QStringLiteral("A tag cannot be moved into itself."));
    QCOMPARE(setup.session()->getStructure(), before);
    QVERIFY(!setup.session()->getUndoStack()->canUndo());
}

void AppToolContentStructureTest::tabEmptyState()
{
    // A document without a structure: the text and one button, no note, the rows Artifacts and Not tagged; the button
    // adds the first tag Document (AddTag under the root, which creates the root) and selects it
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createUntagged());
    QVERIFY(setup.open(0));
    QVERIFY(setup.session()->getStructure()->isEmpty());
    QVERIFY(setup.tab->getEmptyText()->isVisible());
    QCOMPARE(qobject_cast<PDFAppParagraph*>(setup.tab->getEmptyText())->text(),
             QStringLiteral("The document has no tags, so a screen reader has to guess its reading order. Start the tags with a Document tag, or tag objects of the "
                            "page with Tag as in their menu."));
    QVERIFY(setup.tab->getEmptyButton()->isVisible());
    QVERIFY(setup.tab->getEmptyButton()->isEnabled());
    QCOMPARE(setup.tab->getEmptyButton()->text(), QStringLiteral("Add a Document Tag"));
    QVERIFY(!setup.tab->getNote()->isVisible());
    QCOMPARE(setup.tab->getSubtitle()->text(), QStringLiteral("No tags"));
    QCOMPARE(setup.treeText(), QStringLiteral("Artifacts, Not tagged"));
    if (!ContentStructureGuiSetup::isCommandsReady())
    {
        QFAIL("no command from PDFContentStructureCommands::createAddTag");
    }

    setup.tab->getEmptyButton()->click();
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup]() { return !setup.session()->getStructure()->isEmpty() && !setup.tab->getEmptyText()->isVisible(); }));
    setup.settle();
    const PDFContentStructureElementId document = setup.element("Document", QByteArray());
    QVERIFY(document > 0);
    QCOMPARE(setup.context->getStructureSelection(), PDFAppEditContentStructureSelection::createElements({ document }));
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(1));
    QVERIFY(!setup.tab->getEmptyButton()->isVisible());
}

void AppToolContentStructureTest::tabNewTag()
{
    // New Tag of the menu of a tag row: the short list of the menu Tag as, then More Types… after a separator; a type is
    // one AddTag of a new empty child of the selected element - selected, its parent expanded
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0, true));
    const PDFAppEditContentActionEntry* entry = setup.registry.findAction(QLatin1String(PDFAppEditContentActionIds::TAG_NEW));
    QVERIFY(entry);
    QCOMPARE(entry->getTitle(setup.context), QStringLiteral("New Tag"));
    const std::vector<PDFAppEditContentActionChoice> choices = entry->getChoices(setup.context);
    QStringList ids;
    QStringList titles;
    for (const PDFAppEditContentActionChoice& choice : choices)
    {
        ids << choice.id;
        titles << choice.title;
    }
    QCOMPARE(ids, QStringList({ "type:P", "type:H1", "type:H2", "type:H3", "type:L", "type:Table", "type:Figure", "type:Span", "more" }));
    QCOMPARE(titles, QStringList({ "P · paragraph", "H1 · heading 1", "H2 · heading 2", "H3 · heading 3", "L · list", "Table", "Figure", "Span", "More Types…" }));
    QVERIFY(choices.back().isSeparatorBefore);
    QVERIFY(!choices[7].isSeparatorBefore);
    const std::optional<PDFAppEditContentActionEntry::Placement> placement = PDFAppEditContentRegistry::findPlacement(entry->getPlacements(), QLatin1String(PDFAppEditContentMenuIds::TAG_ROW));
    QVERIFY(placement.has_value());
    if (!ContentStructureGuiSetup::isCommandsReady())
    {
        QFAIL("no command from PDFContentStructureCommands::createAddTag");
    }

    const PDFContentStructureElementId heading = setup.element("H1", "Document");
    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ heading }));
    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::TAG_NEW), QStringLiteral("type:Span")));
    setup.settle();
    const PDFContentStructureElementId span = setup.element("Span", "H1");
    QVERIFY(span > 0);
    QCOMPARE(setup.session()->getStructure()->getElement(span)->parent, heading);
    QCOMPARE(setup.context->getStructureSelection(), PDFAppEditContentStructureSelection::createElements({ span }));
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(1));
    QVERIFY(setup.state()->isElementExpanded(heading));
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup, span]() { return setup.itemModel()->findElement(span).isValid(); }));
    setup.settle();
    QVERIFY(setup.tree()->isExpanded(setup.itemModel()->findElement(heading)));
    QCOMPARE(setup.itemModel()->getElement(setup.tree()->selectionModel()->selectedRows().value(0)), span);
}

void AppToolContentStructureTest::tabServiceRequestsModelOnce()
{
    // The service is the one caller of requestStructure: once at the first show, not again for the second show, the
    // reading order or another part; again for a new session (sessionReplaced), because it was asked before
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QCOMPARE(setup.service()->getModelRequestCount(), 0);
    QVERIFY(!setup.session()->getStructure());

    // Two parts ask while the model is read (the answer comes from the event loop): one request
    setup.service()->ensureModel();
    setup.service()->ensureModel();
    QVERIFY(!setup.session()->getStructure());
    QCOMPARE(setup.service()->getModelRequestCount(), 1);
    QVERIFY(setup.open(0));
    QCOMPARE(setup.service()->getModelRequestCount(), 1);

    setup.tab->hide();
    setup.tab->show();
    setup.context->getOptions()->setValue(QString::fromLatin1(PDFAppEditContentOptions::SHOW_READING_ORDER), true);
    setup.service()->ensureModel();
    setup.settle();
    QCOMPARE(setup.service()->getModelRequestCount(), 1);

    setup.context->reloadDocument(PDFDocumentPointer(new PDFDocument(*setup.session()->getDocument())));
    QVERIFY(setup.waitForRows());
    QCOMPARE(setup.service()->getModelRequestCount(), 2);
    QCOMPARE(setup.service()->getModel(), setup.session()->getStructure());
}

void AppToolContentStructureTest::tabJobForLargePage()
{
    // A container above the bound (a seam lowers it to 0 nodes) is classified by ONE job: no content until it
    // delivers, then the content of the container and the model of now
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0));
    QCOMPARE(setup.service()->getJobCount(), 0);

    setup.service()->setDirectNodesBound(0);
    QVERIFY(!setup.service()->getPageContent());
    QCoreApplication::sendPostedEvents(setup.service(), QEvent::MetaCall);
    QCOMPARE(setup.service()->getJobCount(), 1);
    QVERIFY(setup.service()->isClassifying());
    QVERIFY(!setup.service()->getPageContent());

    QVERIFY(ContentStructureGuiSetup::waitFor([&setup]() { return setup.service()->getPageContent() != nullptr; }));
    const PDFContentTaggedPagePointer page = setup.service()->getPageContent();
    QCOMPARE(page->container, setup.context->getContainerKey());
    QCOMPARE(page->containerVersion, setup.context->getContainer()->getVersion());
    QCOMPARE(page->structureVersion, setup.session()->getStructure()->getVersion());
    QCOMPARE(setup.service()->getJobCount(), 1);
    QVERIFY(!setup.service()->isClassifying());
    QVERIFY(setup.waitForRows());
    QCOMPARE(setup.itemModel()->getSnapshot().page, page);
}

void AppToolContentStructureTest::tabJobRestartsAfterChange()
{
    // The page changes, when the job of the page 0 has ended and before its result reaches the service: its result is
    // dropped (no content of the page 0 is announced), the job of the page 1 delivers
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0));
    setup.service()->setDirectNodesBound(0);
    QCoreApplication::sendPostedEvents(setup.service(), QEvent::MetaCall);
    QCOMPARE(setup.service()->getJobCount(), 1);
    QSignalSpy announced(setup.service(), &PDFAppEditContentStructureService::pageContentChanged);
    QVERIFY(QThreadPool::globalInstance()->waitForDone(ContentStructureGuiSetup::timeout(15000)));

    setup.context->setPage(1);
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup]() { const PDFContentTaggedPagePointer page = setup.service()->getPageContent();
                                                           return page && page->container == setup.context->getContainerKey(); }));
    QCOMPARE(setup.service()->getPageContent()->container.pageIndex, PDFInteger(1));
    QCOMPARE(setup.service()->getJobCount(), 2);
    QCOMPARE(announced.count(), 1);
}

void AppToolContentStructureTest::tabLevelByLevel()
{
    // Above the bound of elements (a seam lowers 500 000 to 10) Whole document loads the tree level by level: the
    // children of a parent in blocks of 1000 rows; This page does not
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createWide(2500));
    setup.state()->setLevelByLevelBound(10);
    QVERIFY(setup.open(0, true));
    ItemModel* model = setup.itemModel();
    QVERIFY(model->isLevelByLevel());
    const QModelIndex document = model->findElement(setup.element("Document", QByteArray()));
    QVERIFY(document.isValid());
    QVERIFY(model->hasChildren(document));
    QCOMPARE(model->rowCount(document), 1000);       // the expanded Document fetched its first block
    QVERIFY(model->canFetchMore(document));
    model->fetchMore(document);
    QCOMPARE(model->rowCount(document), 2000);
    model->fetchMore(document);
    QCOMPARE(model->rowCount(document), 2500);
    QVERIFY(!model->canFetchMore(document));

    setup.tab->getPageChip()->click();
    QVERIFY(ContentStructureGuiSetup::waitFor([model]() { return model->getSnapshot().isPageScope; }));
    QVERIFY(!model->isLevelByLevel());
}

void AppToolContentStructureTest::tabMovePlace()
{
    // The place of a drop of tags between rows: the position among the children of the parent WITHOUT the moved
    // elements (MoveElement of pdfcontentstructure.h); /K of Document is [H1 P Part]
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0, true));
    ItemModel* model = setup.itemModel();
    const PDFContentStructureElementId document = setup.element("Document", QByteArray());
    const PDFContentStructureElementId heading = setup.element("H1", "Document");
    const QModelIndex documentIndex = model->findElement(document);
    PDFContentStructureElementId parent = -1;
    PDFInteger position = -2;

    // H1 into the gap before Part (row 2): [P Part] without H1 -> 1
    QVERIFY(model->getMovePlace(documentIndex, 2, { heading }, &parent, &position));
    QCOMPARE(parent, document);
    QCOMPARE(position, PDFInteger(1));

    // Into the gap after the last row: behind Part -> 2 of [P Part]
    QVERIFY(model->getMovePlace(documentIndex, 3, { heading }, &parent, &position));
    QCOMPARE(position, PDFInteger(2));

    // H1 to the gap before itself: before P -> 0
    QVERIFY(model->getMovePlace(documentIndex, 0, { heading }, &parent, &position));
    QCOMPARE(position, PDFInteger(0));

    // The top level: the children of the root; never under Artifacts
    QVERIFY(model->getMovePlace(QModelIndex(), 0, { heading }, &parent, &position));
    QCOMPARE(parent, PDFContentStructureElementId(0));
    QCOMPARE(position, PDFInteger(0));
    QVERIFY(!model->getMovePlace(model->getArtifactsIndex(), 0, { heading }, &parent, &position));
}

void AppToolContentStructureTest::tabDragStatusText()
{
    // The status text of a drag over the tree (frame -structure-move; shown over the tools), the drop target of objects
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0, true));
    const QModelIndex part = setup.itemModel()->findElement(setup.element("Part", "Document"));
    const QRect rect = setup.tree()->visualRect(part);
    std::unique_ptr<QMimeData> data(setup.itemModel()->mimeData({ setup.itemModel()->findElement(setup.element("H1", "Document")) }));

    setup.tab->updateDragStatus(data.get(), QPoint(rect.center().x(), rect.top() + 1));
    QCOMPARE(setup.context->getPartStatusText(false), QStringLiteral("Moving the tag H1 before the part · release to drop it · the reading order changes, the page does not"));
    setup.tab->updateDragStatus(data.get(), rect.center());
    QCOMPARE(setup.context->getPartStatusText(false), QStringLiteral("Moving the tag H1 into the part · release to drop it · the reading order changes, the page does not"));

    setup.context->getSelection()->setNode(setup.paths()[3]);
    setup.settle();
    QMimeData nodes;
    nodes.setData(QString::fromLatin1(PDFAppEditContentView::NODES_MIME_TYPE), QByteArray("x"));
    const QModelIndex artifacts = setup.itemModel()->getArtifactsIndex();
    setup.tab->updateDragStatus(&nodes, setup.tree()->visualRect(artifacts).center());
    QCOMPARE(setup.context->getPartStatusText(false), QStringLiteral("Dragging 1 object onto Artifacts · release to mark it as an artifact"));
    QVERIFY(artifacts.data(ItemModel::IsDropTargetRole).toBool());

    setup.tab->updateDragStatus(nullptr, QPoint());
    QCOMPARE(setup.context->getPartStatusText(false), QString());
    QVERIFY(!artifacts.data(ItemModel::IsDropTargetRole).toBool());
}

void AppToolContentStructureTest::servicePageContentOfRegistered()
{
    // With the service registered, getPageContentOf gives its content (the same object, kept per version); before the
    // service classifies (nobody asked ensureModel), the direct classification of the container
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QSignalSpy loaded(setup.context.data(), &PDFAppEditContentContext::containerChanged);
    setup.context->setPage(0);
    QVERIFY(setup.context->getContainer() || loaded.wait(ContentStructureGuiSetup::timeout(15000)));
    setup.settle();
    QVERIFY(!setup.service()->getPageContent());
    const PDFContentTaggedPagePointer direct = PDFAppEditContentStructureService::getPageContentOf(setup.context);
    QVERIFY(direct);
    QCOMPARE(direct->container, setup.context->getContainerKey());
    QVERIFY(PDFAppEditContentStructureService::getPageContentOf(setup.context) != direct);

    setup.service()->ensureModel();
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup]() { return setup.service()->getModel() && setup.service()->getPageContent(); }));
    const PDFContentTaggedPagePointer kept = setup.service()->getPageContent();
    QCOMPARE(PDFAppEditContentStructureService::getPageContentOf(setup.context), kept);
    QCOMPARE(PDFAppEditContentStructureService::getPageContentOf(setup.context), kept);
    QCOMPARE(kept->structureVersion, setup.session()->getStructure()->getVersion());
}

void AppToolContentStructureTest::tabNewTagThisPage()
{
    // R26-2, scope This page: New Tag makes an EMPTY child of H1 - it is a row (with its ancestors), selected, until the
    // selection moves to another row; then it has no content on the page and goes
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0));
    const PDFContentStructureElementId heading = setup.element("H1", "Document");
    const PDFContentStructureElementId paragraph = setup.element("P", "Document");
    setup.selectRows({ setup.itemModel()->findElement(heading) });
    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::TAG_NEW), QStringLiteral("type:Span")));
    setup.settle();
    const PDFContentStructureElementId span = setup.element("Span", "H1");
    QVERIFY(span > 0);
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup, span]() { return setup.itemModel()->findElement(span).isValid(); }));
    setup.settle();
    QCOMPARE(setup.treeText(), QStringLiteral("Document [H1 [Span], P], Artifacts, Not tagged"));
    QCOMPARE(setup.itemModel()->getElement(setup.tree()->selectionModel()->selectedRows().value(0)), span);

    setup.selectRows({ setup.itemModel()->findElement(paragraph) });
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup, span]() { return !setup.itemModel()->findElement(span).isValid(); }));
    setup.settle();
    QCOMPARE(setup.treeText(), QStringLiteral("Document [H1, P], Artifacts, Not tagged"));
}

void AppToolContentStructureTest::tabEmptyStateThisPage()
{
    // R26-2, scope This page: Add a Document Tag gives the tree the row Document (no content yet); a selection of objects
    // on the canvas clears the structure selection and the row stays - the objects are dropped onto it (TagContent)
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createUntagged());
    QVERIFY(setup.open(0));
    setup.tab->getEmptyButton()->click();
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup]() { const PDFContentStructureElementId document = setup.element("Document", QByteArray());
                                                           return document > 0 && setup.itemModel()->findElement(document).isValid(); }));
    setup.settle();
    const PDFContentStructureElementId document = setup.element("Document", QByteArray());
    QCOMPARE(setup.treeText(), QStringLiteral("Document, Artifacts, Not tagged"));

    const std::vector<PDFContentNodeReference> paths = setup.paths();
    setup.context->getSelection()->setNode(paths[0]);
    setup.settle();
    QVERIFY(setup.context->getStructureSelection().isEmpty());
    QCOMPARE(setup.treeText(), QStringLiteral("Document, Artifacts, Not tagged"));

    QMimeData data;
    data.setData(QString::fromLatin1(PDFAppEditContentView::NODES_MIME_TYPE), QByteArray("x"));
    QVERIFY(!setup.itemModel()->dropMimeData(&data, Qt::MoveAction, -1, 0, setup.itemModel()->findElement(document)));
    setup.settle();
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(2));
    const PDFContentNodeTag tag = PDFContentTagging::getTagOfNode(setup.context->getContainer().get(), setup.session()->getStructure().get(), setup.paths()[0].node);
    QCOMPARE(tag.kind, PDFContentNodeTag::Kind::Tagged);
    QCOMPARE(tag.element, document);
}

void AppToolContentStructureTest::tabUndoRemovalThisPage()
{
    // R26-2, scope This page: an empty Figure, which is not shown (the selection moved away), removed and brought back by
    // Undo - the element, which appeared again, is a row until the selection moves
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0));
    const PDFContentStructureElementId heading = setup.element("H1", "Document");
    const PDFContentStructureElementId paragraph = setup.element("P", "Document");
    setup.selectRows({ setup.itemModel()->findElement(heading) });
    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::TAG_NEW), QStringLiteral("type:Figure")));
    setup.settle();
    const PDFContentStructureElementId figure = setup.element("Figure", "H1");
    QVERIFY(figure > 0);
    setup.selectRows({ setup.itemModel()->findElement(paragraph) });
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup, figure]() { return !setup.itemModel()->findElement(figure).isValid(); }));

    QVERIFY(setup.context->execute(PDFContentStructureCommands::createDeleteTag({ figure }, PDFContentStructureChange::Removal::DetachContent)));
    setup.settle();
    QVERIFY(setup.session()->getStructure()->getElement(figure)->isRemoved);
    QVERIFY(setup.session()->undo().has_value());
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup, figure]() { return setup.itemModel()->findElement(figure).isValid(); }));
    setup.settle();
    QCOMPARE(setup.treeText(), QStringLiteral("Document [H1 [Figure], P], Artifacts, Not tagged"));
}

void AppToolContentStructureTest::tabPinsLeaveWithPage()
{
    // R30-1, scope This page: a tag made by Tag as… has its content on the page - no pin; on the page 1 it is no row (its
    // content is on the page 0). A tag made while the tab is hidden is not pinned. A tag made without content is pinned
    // on its page only and goes with it; 50 times New Tag and Undo leave no pin (an element the model no longer has)
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged(), false, true);
    QVERIFY(setup.open(0));
    const std::vector<PDFContentNodeReference> paths = setup.paths();
    QCOMPARE(paths.size(), size_t(4));
    setup.context->getSelection()->setNode(paths[3]);
    setup.settle();
    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::TAG_AS), QStringLiteral("type:Figure")));
    setup.settle();
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(1));
    const PDFContentStructureElementId figure = setup.element("Figure", "Document");
    QVERIFY(figure > 0);
    QVERIFY(setup.waitForRows());
    QVERIFY(setup.itemModel()->findElement(figure).isValid());
    QVERIFY(setup.state()->getPinnedElements().empty());

    QSignalSpy loaded(setup.context.data(), &PDFAppEditContentContext::containerChanged);
    setup.context->setPage(1);
    QVERIFY(setup.context->getContainer() || loaded.wait(ContentStructureGuiSetup::timeout(15000)));
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup]() { return setup.itemModel()->getSnapshot().page &&
                                                                  setup.itemModel()->getSnapshot().page->container == setup.context->getContainerKey(); }));
    setup.settle();
    QCOMPARE(setup.treeText(), QStringLiteral("Document [Part [P]], Artifacts"));
    QVERIFY(setup.state()->getPinnedElements().empty());

    // A tag made while the tab is hidden: the tab, shown again, pins nothing
    const PDFContentStructureElementId document = setup.element("Document", QByteArray());
    setup.tab->hide();
    setup.settle();
    QVERIFY(setup.context->execute(PDFContentStructureCommands::createAddTag(document, -1, QByteArray("Sect"))));
    setup.settle();
    setup.tab->show();
    QVERIFY(setup.waitForRows());
    QVERIFY(setup.element("Sect", "Document") > 0);
    QVERIFY(setup.state()->getPinnedElements().empty());
    QCOMPARE(setup.treeText(), QStringLiteral("Document [Part [P]], Artifacts"));

    // New Tag and Undo: one pin while the tag is there, none after Undo - 100 steps, the set does not grow
    size_t largest = 0;
    for (int i = 0; i < 50; ++i)
    {
        QVERIFY(setup.context->execute(PDFContentStructureCommands::createAddTag(document, -1, QByteArray("Div"))));
        QVERIFY(setup.waitForRows());
        largest = qMax(largest, setup.state()->getPinnedElements().size());
        QVERIFY(setup.session()->undo().has_value());
        QVERIFY(setup.waitForRows());
    }
    QCOMPARE(largest, size_t(1));
    QVERIFY(setup.state()->getPinnedElements().empty());

    // A tag made without content on the page 1 is a row there; the page 0 clears its pin
    QVERIFY(setup.context->execute(PDFContentStructureCommands::createAddTag(document, -1, QByteArray("Div"))));
    QVERIFY(setup.waitForRows());
    QCOMPARE(setup.treeText(), QStringLiteral("Document [Part [P], Div], Artifacts"));
    setup.context->setPage(0);
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup]() { return setup.itemModel()->getSnapshot().page &&
                                                                  setup.itemModel()->getSnapshot().page->container == setup.context->getContainerKey(); }));
    setup.settle();
    QVERIFY(setup.state()->getPinnedElements().empty());
    QCOMPARE(setup.treeText(), QStringLiteral("Document [H1, P, Figure], Artifacts"));
}

void AppToolContentStructureTest::tabSessionReplacedDropsRows()
{
    // R30-5: the rows of the old session are gone at sessionReplaced - the content the rows keep while a job runs (R26-6)
    // is never the old session's (its node ids may name other objects in the new container of the same page)
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0));
    setup.service()->setDirectNodesBound(0);
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup]() { return setup.service()->getPageContent() != nullptr; }));
    QVERIFY(setup.waitForRows());
    const PDFContentTaggedPagePointer oldPage = setup.itemModel()->getSnapshot().page;
    QVERIFY(oldPage);

    // The tab hidden (no rebuild), the document reloaded: the snapshot of the old session is dropped at once
    setup.tab->hide();
    setup.settle();
    setup.context->reloadDocument(PDFDocumentPointer(new PDFDocument(*setup.session()->getDocument())));
    QVERIFY(!setup.itemModel()->getSnapshot().page);
    QVERIFY(!setup.itemModel()->getSnapshot().container);

    // The new session classifies its page; then a command starts a job for its new model while the tab is shown again:
    // the rows built meanwhile keep nothing of the old session
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup]() { return setup.service()->getModel() && setup.service()->getPageContent() && !setup.service()->isClassifying(); }));
    PDFContentStructureProperties properties;
    properties.title = QStringLiteral("Overview");
    QVERIFY(setup.context->execute(PDFContentStructureCommands::createSetTagProperties({ setup.element("H1", "Document") }, properties)));
    QCoreApplication::sendPostedEvents(setup.service(), QEvent::MetaCall);
    QVERIFY(setup.service()->isClassifying());
    setup.tab->show();
    QCoreApplication::sendPostedEvents(setup.state(), QEvent::MetaCall);
    QVERIFY(setup.service()->isClassifying());
    QCOMPARE(setup.itemModel()->getSnapshot().model, setup.session()->getStructure());
    QVERIFY(setup.itemModel()->getSnapshot().page != oldPage);
    QVERIFY(!setup.itemModel()->getSnapshot().page);
    QVERIFY(setup.itemModel()->getNotTaggedObjects().empty());

    QVERIFY(ContentStructureGuiSetup::waitFor([&setup]() { return setup.service()->getPageContent() && setup.itemModel()->getSnapshot().page == setup.service()->getPageContent(); }));
    QCOMPARE(setup.treeText(), QStringLiteral("Document [H1, P], Artifacts, Not tagged"));
}

void AppToolContentStructureTest::tabKeyRefusalTexts()
{
    // R30-8: a refused key move names the tag the check is about, or the selection as a whole for more tags. Document /K
    // is [H1 P Part]: Alt+Down of [H1, Part] (Part is the last child) and Alt+Up of [Part, H1] (H1 is the first one) speak
    // of the selection; one tag is named - Part for Alt+Down, H1 for Alt+Up and Alt+Shift+Right (no tag above it),
    // Document for Alt+Shift+Left (a child of the root)
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0));
    const PDFContentStructureModelPointer model = setup.session()->getStructure();
    const PDFContentStructureElementId document = setup.element("Document", QByteArray());
    const PDFContentStructureElementId heading = setup.element("H1", "Document");
    const PDFContentStructureElementId part = setup.element("Part", "Document");

    struct Case
    {
        std::vector<PDFContentStructureElementId> elements;
        Tab::KeyMove move;
        QString text;
    };
    const std::vector<Case> cases = { { { heading, part }, Tab::KeyMove::Down, QStringLiteral("The selected tags are at the end of their parent") },
                                      { { part }, Tab::KeyMove::Down, QStringLiteral("The tag “Part” is the last tag of its parent") },
                                      { { part, heading }, Tab::KeyMove::Up, QStringLiteral("The selected tags are at the beginning of their parent") },
                                      { { heading }, Tab::KeyMove::Up, QStringLiteral("The tag “H1” is the first tag of its parent") },
                                      { { part, heading }, Tab::KeyMove::In, QStringLiteral("The selected tags have no tag above them to go into") },
                                      { { heading }, Tab::KeyMove::In, QStringLiteral("The tag “H1” has no tag above it to go into") },
                                      { { document }, Tab::KeyMove::Out, QStringLiteral("The tag “Document” is at the top level") } };
    for (const Case& item : cases)
    {
        std::vector<PDFContentStructureElementId> ordered;
        PDFContentStructureElementId parent = -1;
        PDFInteger position = -1;
        QString errorText;
        QVERIFY(!Tab::getKeyMove(*model, item.elements, item.move, &ordered, &parent, &position, &errorText));
        QCOMPARE(errorText, item.text);
    }
}

void AppToolContentStructureTest::tabSelectedDocumentObjects()
{
    // R30-6: the path of the application - the service of the tab keeps the classified page; Document selected on the
    // page 0: the objects of its descendants with content there, H1 (MCID 0, the square at 10 180) and P (MCID 1, at 10
    // 160), in the reading order (createTagged; Part has its content on the page 1) - from the kept content by a climb,
    // no walk of the container. Select on Page selects the same objects.
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged(), false, true);
    QVERIFY(setup.open(0));
    const std::vector<PDFContentNodeReference> paths = setup.paths();
    QCOMPARE(paths.size(), size_t(4));
    QVERIFY(setup.service()->getPageContent());

    const quint64 walks = PDFContentTagging::getContainerWalkCount();
    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ setup.element("Document", QByteArray()) }));
    setup.settle();
    const std::vector<PDFContentNodeReference> nodes = PDFAppEditContentTagCards::getElementNodes(setup.context, std::numeric_limits<size_t>::max());
    QCOMPARE(nodes.size(), size_t(2));
    QCOMPARE(nodes[0].node, paths[0].node);
    QCOMPARE(nodes[1].node, paths[1].node);
    QCOMPARE(PDFContentTagging::getContainerWalkCount(), walks);

    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::TAG_SELECT_ON_PAGE)));
    setup.settle();
    const std::vector<PDFContentNodeReference> selected = setup.context->getSelection()->getNodes();
    QCOMPARE(selected.size(), size_t(2));
    QVERIFY(std::find(selected.cbegin(), selected.cend(), paths[0]) != selected.cend());
    QVERIFY(std::find(selected.cbegin(), selected.cend(), paths[1]) != selected.cend());
    QCOMPARE(PDFContentTagging::getContainerWalkCount(), walks);
}

void AppToolContentStructureTest::tabJobKeepsRows()
{
    // R26-6: a container above the bound (a seam lowers it to 0 nodes); a command makes a new model, the job runs again -
    // the rows built meanwhile keep the classified content of the page (This page shows Document [H1, P]), then the
    // result of the job is taken
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0));
    setup.service()->setDirectNodesBound(0);
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup]() { return setup.service()->getPageContent() != nullptr; }));
    QVERIFY(setup.waitForRows());
    QCOMPARE(setup.treeText(), QStringLiteral("Document [H1, P], Artifacts, Not tagged"));

    PDFContentStructureProperties properties;
    properties.title = QStringLiteral("Overview");
    QVERIFY(setup.context->execute(PDFContentStructureCommands::createSetTagProperties({ setup.element("H1", "Document") }, properties)));
    QCoreApplication::sendPostedEvents(setup.service(), QEvent::MetaCall);
    QVERIFY(setup.service()->isClassifying());
    QCoreApplication::sendPostedEvents(setup.state(), QEvent::MetaCall);
    QCOMPARE(setup.itemModel()->getSnapshot().model, setup.session()->getStructure());
    QVERIFY(setup.service()->isClassifying());
    QCOMPARE(setup.treeText(), QStringLiteral("Document [H1, P], Artifacts, Not tagged"));

    QVERIFY(ContentStructureGuiSetup::waitFor([&setup]() { return setup.service()->getPageContent() && setup.itemModel()->getSnapshot().page == setup.service()->getPageContent(); }));
    QCOMPARE(setup.treeText(), QStringLiteral("Document [H1, P], Artifacts, Not tagged"));
}

void AppToolContentStructureTest::tabNotTaggedHiddenAtZero()
{
    // R27-7 (the decision of the coordinator): the page 1 has no object, which is not tagged - no row Not tagged
    // (frames -structure-reading-order, -structure-move, -structure-artifact); the page 0 has one - the row is there
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(1));
    QCOMPARE(setup.treeText(), QStringLiteral("Document [Part [P]], Artifacts"));
    QVERIFY(!setup.itemModel()->isNotTaggedShown());
    QVERIFY(!setup.itemModel()->getNotTaggedIndex().isValid());
    QCOMPARE(setup.itemModel()->rowCount(QModelIndex()), 2);
    QVERIFY(!setup.itemModel()->index(2, 0, QModelIndex()).isValid());

    QSignalSpy loaded(setup.context.data(), &PDFAppEditContentContext::containerChanged);
    setup.context->setPage(0);
    QVERIFY(setup.context->getContainer() || loaded.wait(ContentStructureGuiSetup::timeout(15000)));
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup]() { return setup.itemModel()->getSnapshot().page &&
                                                                  setup.itemModel()->getSnapshot().page->container == setup.context->getContainerKey(); }));
    setup.settle();
    QCOMPARE(setup.treeText(), QStringLiteral("Document [H1, P], Artifacts, Not tagged"));
}

void AppToolContentStructureTest::tabTableSummary()
{
    // R27-7: a Table without a title shows its rows and columns (frame -structure: "4 rows · 3 columns") - TR of the table
    // and of its row groups (Table 371), the most cells of a row: A 3 rows · 3 columns, B 1 row · 1 column
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTables());
    QVERIFY(setup.open(0, true));
    const QModelIndex document = setup.itemModel()->findElement(setup.element("Document", QByteArray()));
    QCOMPARE(setup.itemModel()->rowCount(document), 2);
    const QModelIndex tableA = setup.itemModel()->index(0, 0, document);
    const QModelIndex tableB = setup.itemModel()->index(1, 0, document);
    QCOMPARE(tableA.data(Qt::DisplayRole).toString(), QStringLiteral("Table"));
    QCOMPARE(tableA.data(ItemModel::DescriptionRole).toString(), QStringLiteral("3 rows · 3 columns"));
    QCOMPARE(tableB.data(ItemModel::DescriptionRole).toString(), QStringLiteral("1 row · 1 column"));
}

void AppToolContentStructureTest::tabStatusTextWithoutContent()
{
    // R27-5: the text of the frame (its content is outlined) only, when the canvas outlines something; a tag without
    // content on the shown page says so; Preview outlines nothing and the text says nothing about the outline
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0, true));
    const PDFContentStructureElementId heading = setup.element("H1", "Document");
    const PDFContentStructureElementId part = setup.element("Part", "Document");
    const PDFContentStructureElementId paragraph2 = setup.element("P", "Part");

    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ heading }));
    setup.settle();
    QCOMPARE(setup.context->getPartStatusText(true), QStringLiteral("Tag “H1” · its content on the page is outlined · the order of the tree is the reading order"));
    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ part }));
    setup.settle();
    QCOMPARE(setup.context->getPartStatusText(true), QStringLiteral("Tag “Part” · it has no content on this page · the order of the tree is the reading order"));
    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ part, paragraph2 }));
    setup.settle();
    QCOMPARE(setup.context->getPartStatusText(true), QStringLiteral("2 tags · they have no content on this page · the order of the tree is the reading order"));

    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ heading }));
    setup.context->setPreviewActive(true);
    setup.settle();
    QCOMPARE(setup.context->getPartStatusText(true), QStringLiteral("Tag “H1” · the order of the tree is the reading order"));
}

/// The keys of the tree: ShortcutOverride (taken = the tree keeps the key; no shortcut of the tool or of the window
/// gets it), then the key press as a key goes to the focus widget
class ContentStructureKeys
{
public:
    ContentStructureKeys() = delete;

    static bool isTaken(QWidget* widget, int key, Qt::KeyboardModifiers modifiers)
    {
        QKeyEvent event(QEvent::ShortcutOverride, key, modifiers);
        event.ignore();
        QApplication::sendEvent(widget, &event);
        return event.isAccepted();
    }

    static bool press(QWidget* widget, int key, Qt::KeyboardModifiers modifiers)
    {
        const bool isKeyTaken = isTaken(widget, key, modifiers);
        QKeyEvent event(QEvent::KeyPress, key, modifiers);
        QApplication::sendEvent(widget, &event);
        return isKeyTaken;
    }

    /// The types of the children elements of an element in the order of /K
    static QStringList childTypes(const PDFContentStructureModel& model, PDFContentStructureElementId parent)
    {
        QStringList types;
        for (const PDFContentStructureChild& child : model.getElement(parent)->children)
        {
            const PDFContentStructureElement* element = child.kind == PDFContentStructureChild::Kind::Element ? model.getElement(child.element) : nullptr;
            types << (element ? QString::fromLatin1(element->type) : QStringLiteral("#"));
        }
        return types;
    }
};

void AppToolContentStructureTest::tabKeysMoveTag()
{
    // R27-3 (the keys decided by the coordinator): Alt+Up / Alt+Down one place among the siblings, Alt+Shift+Right into
    // the tag above as its last child, Alt+Shift+Left out of the parent to the place after it - each one MoveTag, one step
    // of undo; Document /K is [H1 P Part], H1 /K is [MCID 0] ("#" is a content item)
    using K = ContentStructureKeys;
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0, true));
    const PDFContentStructureElementId document = setup.element("Document", QByteArray());
    const PDFContentStructureElementId heading = setup.element("H1", "Document");
    const PDFContentStructureElementId paragraph = setup.element("P", "Document");
    const auto children = [&setup](PDFContentStructureElementId parent) { return K::childTypes(*setup.session()->getStructure(), parent); };

    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ paragraph }));
    setup.settle();
    QVERIFY(K::press(setup.tree(), Qt::Key_Up, Qt::AltModifier));
    QVERIFY(!setup.session()->getUndoStack()->canUndo());   // from the event loop
    setup.settle();
    QCOMPARE(children(document), QStringList({ "P", "H1", "Part" }));
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(1));

    QVERIFY(K::press(setup.tree(), Qt::Key_Down, Qt::AltModifier));
    setup.settle();
    QCOMPARE(children(document), QStringList({ "H1", "P", "Part" }));
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(2));

    QVERIFY(K::press(setup.tree(), Qt::Key_Right, Qt::AltModifier | Qt::ShiftModifier));
    setup.settle();
    QCOMPARE(children(document), QStringList({ "H1", "Part" }));
    QCOMPARE(children(heading), QStringList({ "#", "P" }));
    QVERIFY(setup.state()->isElementExpanded(heading));
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(3));

    QVERIFY(K::press(setup.tree(), Qt::Key_Left, Qt::AltModifier | Qt::ShiftModifier));
    setup.settle();
    QCOMPARE(children(document), QStringList({ "H1", "P", "Part" }));
    QCOMPARE(children(heading), QStringList({ "#" }));
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(4));
    QCOMPARE(setup.context->getStructureSelection(), PDFAppEditContentStructureSelection::createElements({ paragraph }));

    // Not possible: the first tag up, the top level out, two parents - the reason in the status bar, no command
    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ heading }));
    setup.settle();
    QVERIFY(K::press(setup.tree(), Qt::Key_Up, Qt::AltModifier));
    setup.settle();
    QCOMPARE(setup.context->getPartStatusText(true), QStringLiteral("The tag “H1” is the first tag of its parent"));
    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ document }));
    setup.settle();
    QVERIFY(K::press(setup.tree(), Qt::Key_Left, Qt::AltModifier | Qt::ShiftModifier));
    setup.settle();
    QCOMPARE(setup.context->getPartStatusText(true), QStringLiteral("The tag “Document” is at the top level"));
    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ heading, setup.element("P", "Part") }));
    setup.settle();
    QVERIFY(K::press(setup.tree(), Qt::Key_Down, Qt::AltModifier));
    setup.settle();
    QCOMPARE(setup.context->getPartStatusText(true), QStringLiteral("The selected tags have different parents; move them one by one"));
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(4));

    // Alt+Left / Alt+Right stay Back / Forward of the application: the tree does not take them
    QVERIFY(!K::isTaken(setup.tree(), Qt::Key_Left, Qt::AltModifier));
    QVERIFY(!K::isTaken(setup.tree(), Qt::Key_Right, Qt::AltModifier));
}

void AppToolContentStructureTest::tabKeysDeleteAndEnter()
{
    // R27-3: Delete in the tree is Remove Tag of the selected tags (and nothing else: no object is deleted from the
    // tree); Enter on the row Not tagged does what a click does - its objects are selected (from the event loop)
    using K = ContentStructureKeys;
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged(), false, true);
    QVERIFY(setup.open(0, true));
    const PDFContentStructureElementId paragraph = setup.element("P", "Document");

    const QModelIndex notTagged = setup.itemModel()->getNotTaggedIndex();
    setup.tree()->setCurrentIndex(notTagged);
    setup.settle();
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(setup.tree(), &enter);
    QVERIFY(setup.context->getSelection()->isEmpty());
    setup.settle();
    QCOMPARE(setup.context->getSelection()->getNodes(), std::vector<PDFContentNodeReference>({ setup.paths()[3] }));

    // Objects selected, no tag: Delete is taken by the tree and deletes nothing
    QVERIFY(K::press(setup.tree(), Qt::Key_Delete, Qt::NoModifier));
    setup.settle();
    QVERIFY(!setup.session()->getUndoStack()->canUndo());
    QCOMPARE(setup.paths().size(), size_t(4));

    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ paragraph }));
    setup.settle();
    QVERIFY(K::press(setup.tree(), Qt::Key_Delete, Qt::NoModifier));
    setup.settle();
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(1));
    QVERIFY(setup.session()->getStructure()->getElement(paragraph)->isRemoved);
    QCOMPARE(setup.paths().size(), size_t(4));
}

void AppToolContentStructureTest::tabKeyRowsListed()
{
    // R27-3: the keys of the tree are a group of their own in the dialog Keyboard shortcuts (frame
    // shortcuts-dialog-tool-many); Alt+Left / Alt+Right are Back / Forward, so the moves across the levels take Shift
    // too. These two are also Outdent / Indent of the outline (the same meaning): the tree with the focus takes them
    const PDFAppToolKeyGroup group = PDFAppEditContentStructureTab::getKeyGroup();
    QCOMPARE(group.title, QStringLiteral("In the Structure tab"));
    QCOMPARE(group.place, PDFAppToolKeyGroup::Place::Part);
    const std::vector<std::pair<QKeySequence, QString>> keys = {
        { QKeySequence(Qt::Key_Delete), QStringLiteral("Remove the selected tags") },
        { QKeySequence(Qt::ALT | Qt::Key_Up), QStringLiteral("Move the tag up") },
        { QKeySequence(Qt::ALT | Qt::Key_Down), QStringLiteral("Move the tag down") },
        { QKeySequence(Qt::ALT | Qt::SHIFT | Qt::Key_Left), QStringLiteral("Move the tag out of its parent") },
        { QKeySequence(Qt::ALT | Qt::SHIFT | Qt::Key_Right), QStringLiteral("Move the tag into the tag above it") } };
    QCOMPARE(group.keys.size(), keys.size());
    for (size_t i = 0; i < keys.size(); ++i)
    {
        QCOMPARE(group.keys[i].sequences, QList<QKeySequence>({ keys[i].first }));
        QCOMPARE(group.keys[i].title, keys[i].second);
    }

    // The reasons of the frame: another tab is open, no tag is selected; with a selected tag the keys work
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0, true));
    const PDFAppEditContentTabEntry* tab = setup.registry.findTab(QLatin1String(PDFAppEditContentTabEntry::TAB_STRUCTURE));
    QVERIFY(tab);
    const QString option = QString::fromLatin1(PDFAppEditContentOptions::LEFT_TAB);
    setup.context->getOptions()->setValue(option, QStringLiteral("objects"));
    QCOMPARE(tab->getKeyGroup(setup.context)->keys.front().reason, QStringLiteral("Open the tab first"));
    setup.context->getOptions()->setValue(option, tab->getId());
    setup.context->setStructureSelection(PDFAppEditContentStructureSelection());
    QCOMPARE(tab->getKeyGroup(setup.context)->keys.front().reason, QStringLiteral("Select a tag first"));
    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ setup.element("P", "Document") }));
    QVERIFY(tab->getKeyGroup(setup.context)->keys.front().isAvailable);
    setup.settle();

    std::vector<QKeySequence> shortcuts;
    PDFAppCommandRegistry commands;
    PDFAppCommands::registerBuiltinCommands(&commands);
    for (const PDFAppCommand* command : commands.getCommands())
    {
        shortcuts.push_back(command->defaultShortcut);
        shortcuts.insert(shortcuts.end(), command->alternateShortcuts.cbegin(), command->alternateShortcuts.cend());
    }
    for (const PDFAppEditContentKeyRow& row : PDFAppEditContentKeyTable::getRows(PDFAppEditContentRegistry::getInstance()))
    {
        shortcuts.push_back(row.sequence);
    }
    QVERIFY(std::find(shortcuts.cbegin(), shortcuts.cend(), QKeySequence(Qt::ALT | Qt::Key_Left)) != shortcuts.cend());
    QVERIFY(std::find(shortcuts.cbegin(), shortcuts.cend(), QKeySequence(Qt::ALT | Qt::Key_Right)) != shortcuts.cend());
    for (size_t i = 1; i < keys.size(); ++i)
    {
        const QKeyCombination combination = keys[i].first[0];
        const bool isKeyOfOutline = combination.keyboardModifiers() == (Qt::ALT | Qt::SHIFT);
        QCOMPARE(std::find(shortcuts.cbegin(), shortcuts.cend(), keys[i].first) != shortcuts.cend(), isKeyOfOutline);

        QKeyEvent overrideEvent(QEvent::ShortcutOverride, combination.key(), combination.keyboardModifiers());
        overrideEvent.ignore();
        QCoreApplication::sendEvent(setup.tree(), &overrideEvent);
        QVERIFY2(overrideEvent.isAccepted(), qPrintable(keys[i].first.toString()));
    }
}

void AppToolContentStructureTest::tabSubtitleCountedOnce()
{
    // The leftover of P52a: the tags of the subtitle are counted once per model, not at every update of the texts
    ContentStructureGuiSetup setup(ContentStructureGuiDocuments::createTagged());
    QVERIFY(setup.open(0, true));
    const int passes = setup.state()->getTagCountPasses();
    QVERIFY(passes >= 1);
    for (int i = 0; i < 3; ++i)
    {
        setup.context->getOptions()->setValue(QString::fromLatin1(PDFAppEditContentOptions::SHOW_READING_ORDER), i % 2 == 0);
        setup.settle();
    }
    QCOMPARE(setup.state()->getTagCountPasses(), passes);
    QCOMPARE(setup.tab->getSubtitle()->text(), QStringLiteral("Tagged PDF · 5 tags · 2 on this page"));

    // A new model: counted once more (the tag added by New Tag is counted)
    const int rebuilds = setup.state()->getRebuildCount();
    setup.context->setStructureSelection(PDFAppEditContentStructureSelection::createElements({ setup.element("Part", "Document") }));
    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::TAG_NEW), QStringLiteral("type:Figure")));
    QVERIFY(ContentStructureGuiSetup::waitFor([&setup, rebuilds]() { return setup.state()->getRebuildCount() > rebuilds && setup.itemModel()->getSnapshot().model == setup.session()->getStructure(); }));
    setup.settle();
    QCOMPARE(setup.state()->getTagCountPasses(), passes + 1);
    QCOMPARE(setup.tab->getSubtitle()->text(), QStringLiteral("Tagged PDF · 6 tags · 2 on this page"));
}

QTEST_MAIN(AppToolContentStructureTest)

#include "tst_apptoolcontentstructuretest.moc"
