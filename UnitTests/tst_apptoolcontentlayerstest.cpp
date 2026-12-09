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

// Edit Content, stage E4, package P42 (layers), the GUI: the tab Layers (the tree of the order, the eye of the editor,
// the counts, a new layer, the drop of an object onto a layer, Delete Layer with its dialog), the cards Layer and
// Layer and tag (pdfappeditcontentpanels_layers.*, pdfappeditcontentcards_layer.*), Move to Layer of the context menu
// (pdfappeditcontentmenus.cpp).

#include "appdocumentfixture.h"
#include "contenttestdocuments.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcards_layer.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentmenus.h"
#include "pdfappeditcontentpanels_layers.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontentview.h"
#include "pdfapplocale.h"
#include "pdfappworkspace.h"

#include "pdfcomponentdelegates.h"
#include "pdfcomponentsections.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfmessagebox.h"

#include "pdfcontentcommands_layers.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentundostack.h"
#include "pdfdocumentbuilder.h"

#include <QAction>
#include <QCheckBox>
#include <QGraphicsItem>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QPushButton>
#include <QSignalSpy>
#include <QStandardItemModel>
#include <QTranslator>
#include <QVBoxLayout>
#include <QtTest>

#include <memory>

using namespace pdf;
using Documents = pdftest::ContentTestDocuments;
using Tab = PDFAppEditContentLayersTab;

/// A row of another package in the card Layer and tag (the place of the row Tag of stage E5)
class ContentLayersOtherRowEntry : public PDFAppEditContentCardRowEntry
{
public:
    virtual QString getId() const override { return QStringLiteral("test.tag-row"); }
    virtual QString getCardId() const override { return QLatin1String(PDFAppEditContentCardIds::LAYER_AND_TAG); }
    virtual int getOrder() const override { return 100; }

    virtual QWidget* createRow(PDFAppEditContentContext*, QWidget* parent) const override
    {
        QLabel* label = new QLabel(QStringLiteral("Tag"), parent);
        label->setObjectName(QStringLiteral("testTagRow"));
        return label;
    }
};

/// A translator of a test: the texts of the service of the layers get the prefix "[T] " (a change of the language)
class ContentLayersTestTranslator : public QTranslator
{
public:
    virtual bool isEmpty() const override { return false; }

    virtual QString translate(const char* context, const char* sourceText, const char* disambiguation, int n) const override
    {
        Q_UNUSED(disambiguation);
        Q_UNUSED(n);
        return QByteArray(context) == "pdf::PDFAppEditContentLayersService" ? QStringLiteral("[T] ") + QString::fromUtf8(sourceText) : QString();
    }
};

/// A context over a page with the groups A, B, C (/Order [A [B] [(Label) C]]): the path of A, a bare path, the path of B
class ContentLayersGuiSetup
{
public:
    /// The content of the page of the default document
    static constexpr const char* DEFAULT_CONTENT = "/OC /MC0 BDC 10 10 20 20 re f EMC 50 50 20 20 re f /OC /MC1 BDC 90 90 20 20 re f EMC";

    /// \param hasOtherRow The row of another package in the card Layer and tag
    /// \param content The content of the page (/MC0 is A, /MC1 is B)
    /// \param hasCanvas A canvas (the scene with the overlay of the layers) in a window of its own
    explicit ContentLayersGuiSetup(bool hasOtherRow = false, const QByteArray& content = QByteArray(DEFAULT_CONTENT), bool hasCanvas = false)
    {
        document = createDocument(&groups, content);
        PDFAppEditContentCardStack::registerParts(&registry);
        PDFAppEditContentMenus::registerParts(&registry);
        PDFAppEditContentLayersPanel::registerParts(&registry);
        PDFAppEditContentLayerCards::registerParts(&registry);
        if (hasOtherRow)
        {
            registry.addCardRow(std::make_unique<ContentLayersOtherRowEntry>());
        }
        context = new PDFAppEditContentContext(document, PDFCMSPointer(), &registry, nullptr);
        if (hasCanvas)
        {
            canvasWindow = new QWidget();
            QVBoxLayout* layout = new QVBoxLayout(canvasWindow);
            canvas = new PDFAppEditContentCanvas(context, canvasWindow);
            layout->addWidget(canvas, 1);
            canvasWindow->resize(400, 400);
            canvasWindow->show();
        }
    }

    ~ContentLayersGuiSetup()
    {
        for (QWidget* widget : { static_cast<QWidget*>(host.data()), static_cast<QWidget*>(tab.data()), static_cast<QWidget*>(stack.data()), canvasWindow.data() })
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

    static PDFDocumentPointer createDocument(std::vector<PDFObjectReference>* groups, const QByteArray& content = QByteArray(DEFAULT_CONTENT))
    {
        PDFDocumentBuilder builder;
        std::vector<PDFObject> objects;
        for (const char* name : { "A", "B", "C" })
        {
            objects.push_back(Documents::addObject(&builder, Documents::createDictionaryObject({ { "Type", PDFObject::createName("OCG") }, { "Name", PDFObject::createString(name) } })));
            groups->push_back(objects.back().getReference());
        }
        const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
        const PDFObject contents = Documents::addStreamObject(&builder, Documents::DictionaryEntries(), content);
        builder.mergeTo(page, Documents::createDictionaryObject({ { "Contents", contents },
                                                                  { "Resources", Documents::createDictionaryObject({ { "Properties", Documents::createDictionaryObject({ { "MC0", objects[0] }, { "MC1", objects[1] } }) } }) } }));
        const PDFObject order = Documents::createArrayObject({ objects[0], Documents::createArrayObject({ objects[1] }), Documents::createArrayObject({ PDFObject::createString("Label"), objects[2] }) });
        builder.mergeTo(builder.getCatalogReference(), Documents::createDictionaryObject({ { "OCProperties", Documents::createDictionaryObject({ { "OCGs", Documents::createArrayObject(objects) },
                                                                                                                                                 { "D", Documents::createDictionaryObject({ { "Order", order } }) } }) } }));
        return PDFDocumentPointer(new PDFDocument(builder.build()));
    }

    /// Shows the page 0, waits for its container and for the layers model, creates the tab and the stack
    bool open()
    {
        QSignalSpy loaded(context.data(), &PDFAppEditContentContext::containerChanged);
        context->setPage(0);
        const int timeout = int(15000 * pdftest::AppDocumentFixture::getTimeoutFactor());
        if (!context->getContainer() && !loaded.wait(timeout))
        {
            return false;
        }
        if (!context->getSession()->getLayers())
        {
            QSignalSpy layers(context->getSession(), &PDFContentEditSession::layersLoaded);
            if (!layers.wait(timeout))
            {
                return false;
            }
        }
        tab = new Tab(context, nullptr);
        tab->resize(300, 500);
        tab->show();
        stack = new PDFAppEditContentCardStack(context, nullptr);
        stack->resize(320, 900);
        stack->show();
        settle();
        return context->getContainer() != nullptr;
    }

    void settle()
    {
        for (int i = 0; i < 20; ++i)
        {
            QCoreApplication::processEvents();
        }
    }

    PDFAppEditContentLayersService* service() const { return PDFAppEditContentLayersService::find(context.data()); }
    PDFContentEditSession* session() const { return context->getSession(); }

    /// The status text of the parts while the tool Select is idle
    QString status() const { return context->getPartStatusText(true); }

    /// Puts the tab into a window with the Esc action of the tool, as the shell has it (Qt::WidgetWithChildrenShortcut on
    /// the widget, which holds the panels; pdfdocumenttoolshell.cpp), and a field, which can take the focus; the window is
    /// activated (a shortcut needs it)
    bool hostTab()
    {
        host = new QWidget();
        QVBoxLayout* layout = new QVBoxLayout(host);
        other = new QLineEdit(host);
        other->setObjectName(QStringLiteral("testOtherField"));
        layout->addWidget(other);
        tab->setParent(host);
        layout->addWidget(tab);
        escape = new QAction(host);
        escape->setShortcut(QKeySequence(Qt::Key_Escape));
        escape->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        host->addAction(escape);
        host->resize(300, 600);
        host->show();
        host->activateWindow();
        return QTest::qWaitForWindowActive(host);
    }

    /// The marks of the overlay of the layers on the scene (nullptr without a canvas)
    QGraphicsItem* marks() const
    {
        PDFAppEditContentScene* scene = context->getScene();
        if (!scene)
        {
            return nullptr;
        }
        for (QGraphicsItem* item : scene->items())
        {
            if (item->data(0).toString() == QStringLiteral("editContentLayersMarks"))
            {
                return item;
            }
        }
        return nullptr;
    }

    std::vector<PDFContentNodeReference> paths() const
    {
        return Documents::findNodeReferences(context->getContainer(), PDFContentNodeKind::Path);
    }

    /// The text of the tree: the rows by their names, children in brackets
    QString treeText(const QModelIndex& parent = QModelIndex()) const
    {
        QStringList rows;
        const QAbstractItemModel* model = tab->getTree()->model();
        for (int row = 0; row < model->rowCount(parent); ++row)
        {
            const QModelIndex index = model->index(row, 0, parent);
            QString text = index.data(Qt::DisplayRole).toString();
            if (model->rowCount(index) > 0)
            {
                text += QStringLiteral(" [%1]").arg(treeText(index));
            }
            rows.append(text);
        }
        return rows.join(QStringLiteral(", "));
    }

    std::vector<PDFObjectReference> groups;
    PDFDocumentPointer document;
    PDFAppEditContentRegistry registry;
    QPointer<PDFAppEditContentContext> context;
    QPointer<Tab> tab;
    QPointer<PDFAppEditContentCardStack> stack;
    QPointer<QWidget> host;
    QPointer<QLineEdit> other;
    QPointer<QAction> escape;
    QPointer<QWidget> canvasWindow;
    QPointer<PDFAppEditContentCanvas> canvas;
};

class AppToolContentLayersTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void tabTreeFromOrder();
    void tabEyeHidesInEditor();
    void tabNewLayerRow();
    void tabNewLayerEscape();
    void tabDropAssigns();
    void cardLayerSetsProperties();
    void cardLayerAndTagAssigns();
    void cardLayerAndTagRowsOfOthers();
    void deleteDialogDeletesContent();
    void deleteDialogUnusedLayer();
    void moveToLayerChoices();
    void selectOnPage();
    void documentCount();

    // The fix wave after the reviews R20 / R21
    void tabNameEscapeWithShortcut();
    void tabNameFocusLossCommits();
    void tabNamePendingCommit();
    void tabNameFollowsModel();
    void tabRowsOnlyWhenShown();
    void tabCountsOfLargePage();
    void tabContextMenuQueued();
    void tabTextsAndRows();
    void tabDropTarget();
    void statusTextFollowsLayer();
    void statusTextNewLanguage();
    void cardLayerNamePending();
    void cardLayerAndTagRefusal();
    void deleteDialogOpensAtOnce();
    void marksOfSelectedLayer();
    void marksOfHiddenLayer();

    // The last fixes of stage E4 (control review R24)
    void marksFromTheCountsOfLargePage();
    void marksOfTheCountedObjects();
    void tabNameKeepsSelection();
    void tabNameGivenBeforePreview();
};

void AppToolContentLayersTest::tabTreeFromOrder()
{
    // /Order [A [B] [(Label) C]]: A with its sublayer B, the label with C, then "Not in a layer"; the counts of the page
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    QCOMPARE(setup.treeText(), QStringLiteral("A [B], Label [C], Not in a layer"));
    QCOMPARE(setup.tab->getSubtitle()->text(), QStringLiteral("Document · 3 layers"));

    const QModelIndex a = setup.tab->findLayer(setup.groups[0]);
    const QModelIndex c = setup.tab->findLayer(setup.groups[2]);
    QCOMPARE(a.data(Tab::CountTextRole).toString(), QStringLiteral("1 object"));
    QCOMPARE(c.data(Tab::CountTextRole).toString(), QStringLiteral("not on this page"));
    QVERIFY(!(setup.tab->getTree()->model()->flags(a.parent().isValid() ? a.parent() : setup.tab->getTree()->model()->index(1, 0)) & Qt::ItemIsSelectable));
}

void AppToolContentLayersTest::tabEyeHidesInEditor()
{
    // The eye of a row: the layer hidden in the editor (no command, no undo step); the header counts it
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    const QModelIndex a = setup.tab->findLayer(setup.groups[0]);
    PDFRowDelegate* delegate = qobject_cast<PDFRowDelegate*>(setup.tab->getTree()->itemDelegate());
    QVERIFY(delegate);

    Q_EMIT delegate->actionTriggered(a, 1);
    setup.settle();
    QVERIFY(setup.session()->isLayerHidden(setup.groups[0]));
    QVERIFY(!setup.session()->getUndoStack()->canUndo());
    QCOMPARE(setup.tab->getSubtitle()->text(), QStringLiteral("Document · 3 layers · 1 hidden in the editor"));
    QVERIFY(setup.tab->findLayer(setup.groups[0]).data(Tab::IsHiddenRole).toBool());
}

void AppToolContentLayersTest::tabNewLayerRow()
{
    // LAYER_NEW: the row of the new layer before "Not in a layer" with the proposed name "Layer 1"; Enter creates it
    // (one step of undo)
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::LAYER_NEW)));
    setup.settle();

    PDFLineEdit* editor = setup.tab->getNameEditor();
    QVERIFY(editor);
    QCOMPARE(editor->text(), QStringLiteral("Layer 1"));
    const QAbstractItemModel* model = setup.tab->getTree()->model();
    QCOMPARE(model->index(model->rowCount() - 2, 0).data(Tab::KindRole).toInt(), int(Tab::NewLayerKind));

    editor->setText(QStringLiteral("Notes"));
    Q_EMIT editor->returnPressed();
    setup.settle();
    const PDFContentLayersModelPointer layers = setup.session()->getLayers();
    QCOMPARE(layers->getLayers().size(), size_t(4));
    QCOMPARE(layers->getLayers().back().name, QStringLiteral("Notes"));
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(1));
    QCOMPARE(setup.treeText(), QStringLiteral("A [B], Label [C], Notes, Not in a layer"));
}

void AppToolContentLayersTest::tabNewLayerEscape()
{
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::LAYER_NEW)));
    setup.settle();
    QVERIFY(setup.tab->getNameEditor());

    QTest::keyClick(setup.tab->getNameEditor(), Qt::Key_Escape);
    setup.settle();
    QVERIFY(!setup.tab->getNameEditor());
    QCOMPARE(setup.session()->getLayers()->getLayers().size(), size_t(3));
    QVERIFY(!setup.session()->getUndoStack()->canUndo());
    QCOMPARE(setup.treeText(), QStringLiteral("A [B], Label [C], Not in a layer"));
}

void AppToolContentLayersTest::tabDropAssigns()
{
    // A drop of objects onto a row of a layer: AssignLayer of the selection, from the event loop; the model of the
    // view takes nothing (false)
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    const PDFContentNodeReference bare = setup.paths()[1];
    setup.context->getSelection()->setNode(bare);

    QMimeData data;
    data.setData(QString::fromLatin1(PDFAppEditContentView::NODES_MIME_TYPE), QByteArray("x"));
    QAbstractItemModel* model = setup.tab->getTree()->model();
    const QModelIndex c = setup.tab->findLayer(setup.groups[2]);
    QVERIFY(model->canDropMimeData(&data, Qt::MoveAction, -1, 0, c));
    QVERIFY(!model->canDropMimeData(&data, Qt::MoveAction, -1, 0, model->index(model->rowCount() - 1, 0)));
    QVERIFY(!model->dropMimeData(&data, Qt::MoveAction, -1, 0, c));
    QVERIFY(!setup.session()->getUndoStack()->canUndo());
    setup.settle();
    QCOMPARE(PDFContentLayers::getLayerOfNode(setup.session(), bare.container, bare.node).reference, setup.groups[2]);
}

void AppToolContentLayersTest::cardLayerSetsProperties()
{
    // A layer selected in the tab: the card Layer; Initial state Off is one SetLayerProperties; Visible in the editor
    // is the eye of the editor
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    setup.tab->getTree()->setCurrentIndex(setup.tab->findLayer(setup.groups[0]));
    setup.settle();
    QCOMPARE(setup.service()->getSelectedLayer(), setup.groups[0]);
    QVERIFY(setup.stack->getCardIds().contains(QLatin1String(PDFAppEditContentCardIds::LAYER)));

    PDFComboBox* initialState = setup.stack->findChild<PDFComboBox*>(QStringLiteral("editContentLayerInitialState"));
    QVERIFY(initialState);
    QCOMPARE(initialState->currentText(), QStringLiteral("On"));
    Q_EMIT initialState->activated(initialState->findData(false));
    setup.settle();
    QVERIFY(!setup.session()->getLayers()->getLayer(setup.groups[0])->isOn);
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(1));

    QCheckBox* visible = setup.stack->findChild<QCheckBox*>(QStringLiteral("editContentLayerVisible"));
    QVERIFY(visible && visible->isChecked());
    visible->click();
    setup.settle();
    QVERIFY(setup.session()->isLayerHidden(setup.groups[0]));
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(1));

    QLabel* pageCount = setup.stack->findChild<QLabel*>(QStringLiteral("editContentLayerPageCount"));
    QVERIFY(pageCount);
    QCOMPARE(pageCount->text(), QStringLiteral("1 object"));
}

void AppToolContentLayersTest::cardLayerAndTagAssigns()
{
    // The card Layer and tag of a selected object: the layer of the object; another layer of the combo is AssignLayer;
    // two objects of two layers are Mixed
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    const std::vector<PDFContentNodeReference> paths = setup.paths();
    setup.context->getSelection()->setNode(paths[0]);
    setup.settle();
    QVERIFY(setup.stack->getCardIds().contains(QLatin1String(PDFAppEditContentCardIds::LAYER_AND_TAG)));

    PDFComboBox* combo = setup.stack->findChild<PDFComboBox*>(QStringLiteral("editContentLayerOfObjects"));
    QVERIFY(combo);
    QCOMPARE(combo->currentText(), QStringLiteral("A"));
    QVERIFY(!combo->isMixed());

    Q_EMIT combo->activated(combo->findData(QVariant::fromValue(setup.groups[2])));
    setup.settle();
    QCOMPARE(PDFContentLayers::getLayerOfNode(setup.session(), paths[0].container, paths[0].node).reference, setup.groups[2]);

    setup.context->getSelection()->setNodes(setup.paths());
    setup.settle();
    combo = setup.stack->findChild<PDFComboBox*>(QStringLiteral("editContentLayerOfObjects"));
    QVERIFY(combo && combo->isMixed());
}

void AppToolContentLayersTest::cardLayerAndTagRowsOfOthers()
{
    // The card offers its place to a row of another package (the row Tag of stage E5). The frames (edit-content-v2,
    // -layers-assign, -structure-tag-selection; R27-1 of stage E5) draw the card open, without a link: the rows Layer
    // and Tag are seen with a fresh context, the row Tag right after the row Layer; the note of the layers is drawn by
    // -layers-assign (the tab Layers) and by no frame of another tab
    ContentLayersGuiSetup setup(true);
    QVERIFY(setup.open());
    setup.context->getOptions()->setValue(QString::fromLatin1(PDFAppEditContentOptions::LEFT_TAB), QString::fromLatin1(PDFAppEditContentTabEntry::TAB_OBJECTS));
    setup.context->getSelection()->setNode(setup.paths()[0]);
    setup.settle();
    QWidget* row = setup.stack->findChild<QWidget*>(QStringLiteral("testTagRow"));
    QVERIFY(row);
    QVERIFY(row->isVisibleTo(setup.stack));
    PDFComboBox* layer = setup.stack->findChild<PDFComboBox*>(QStringLiteral("editContentLayerOfObjects"));
    QVERIFY(layer && layer->isVisibleTo(setup.stack));
    PDFAppEditContentCard* card = setup.stack->getCard(QLatin1String(PDFAppEditContentCardIds::LAYER_AND_TAG));
    QVERIFY(card);
    QVERIFY(!card->getSections().front()->isExpandable());
    QVERIFY(layer->mapTo(card, QPoint(0, 0)).y() < row->mapTo(card, QPoint(0, 0)).y());
    QWidget* note = setup.stack->findChild<QWidget*>(QStringLiteral("editContentLayerAndTagNote"));
    QVERIFY(note && !note->isVisibleTo(setup.stack));

    setup.context->getOptions()->setValue(QString::fromLatin1(PDFAppEditContentOptions::LEFT_TAB), QString::fromLatin1(PDFAppEditContentTabEntry::TAB_LAYERS));
    setup.settle();
    note = setup.stack->findChild<QWidget*>(QStringLiteral("editContentLayerAndTagNote"));
    QVERIFY(note && note->isVisibleTo(setup.stack));
}

void AppToolContentLayersTest::deleteDialogDeletesContent()
{
    // Delete Layer... of A: the uses are collected, the dialog asks with the number of the pages; Delete Content is one
    // DeleteLayer, which removes the path of A
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    setup.tab->getTree()->setCurrentIndex(setup.tab->findLayer(setup.groups[0]));
    setup.settle();
    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::LAYER_DELETE)));
    QTRY_VERIFY_WITH_TIMEOUT(setup.service()->getDeleteDialog() != nullptr, int(15000 * pdftest::AppDocumentFixture::getTimeoutFactor()));

    PDFMessageBox* dialog = setup.service()->getDeleteDialog();
    QVERIFY(dialog->findChild<QLabel*>() != nullptr);
    QPushButton* remove = dialog->findChild<QPushButton*>(QStringLiteral("editContentDeleteLayerContent"));
    QVERIFY(remove);
    // The dialog opens at once now (P42's rest); its button of the deletion waits for the uses of the worker
    QTRY_VERIFY_WITH_TIMEOUT(remove->isEnabled(), int(15000 * pdftest::AppDocumentFixture::getTimeoutFactor()));
    remove->click();
    setup.settle();

    QVERIFY(setup.session()->getLayers()->isDeleted(setup.groups[0]));
    QVERIFY(setup.session()->getLayers()->getDeletedLayers().at(setup.groups[0]) == PDFContentLayerContentMode::DeleteContent);
    QCOMPARE(setup.paths().size(), size_t(2));
    QCOMPARE(setup.treeText(), QStringLiteral("B, Label [C], Not in a layer"));
}

void AppToolContentLayersTest::moveToLayerChoices()
{
    // Move to Layer of the context menu: None and the layers, the layer of the selection checked; a choice assigns
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    const PDFContentNodeReference bare = setup.paths()[1];
    setup.context->getSelection()->setNode(bare);

    const PDFAppEditContentActionEntry* entry = setup.registry.findAction(QLatin1String(PDFAppEditContentActionIds::MOVE_TO_LAYER));
    QVERIFY(entry);
    const std::vector<PDFAppEditContentActionChoice> choices = entry->getChoices(setup.context);
    QCOMPARE(choices.size(), size_t(4));
    QCOMPARE(choices[0].title, QStringLiteral("None"));
    QVERIFY(choices[0].isChecked);
    QCOMPARE(choices[2].title, QStringLiteral("B"));
    QVERIFY(!choices[2].isChecked);

    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::MOVE_TO_LAYER), choices[2].id));
    setup.settle();
    QCOMPARE(PDFContentLayers::getLayerOfNode(setup.session(), bare.container, bare.node).reference, setup.groups[1]);
}

void AppToolContentLayersTest::selectOnPage()
{
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    setup.tab->getTree()->setCurrentIndex(setup.tab->findLayer(setup.groups[1]));
    setup.settle();
    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::LAYER_SELECT_ON_PAGE)));
    setup.settle();

    // The wrapper of B is the row of the root, which holds its path
    const std::vector<PDFContentNodeReference>& nodes = setup.context->getSelection()->getNodes();
    QCOMPARE(nodes.size(), size_t(1));
    const PDFContentNodePointer node = setup.context->getContainer()->getNode(nodes.front().node);
    QVERIFY(node->getKind() == PDFContentNodeKind::MarkedContent);
    QCOMPARE(node->getData().optionalContent, setup.groups[1]);
}

void AppToolContentLayersTest::documentCount()
{
    // The count of the document: the loaded page counted by the session, the job delivers; then the count is final
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    QTRY_VERIFY_WITH_TIMEOUT(!setup.service()->isCounting(), int(15000 * pdftest::AppDocumentFixture::getTimeoutFactor()));
    bool isFinal = false;
    QCOMPARE(setup.service()->getDocumentCount(setup.groups[0], &isFinal), PDFInteger(1));
    QVERIFY(isFinal);
    QCOMPARE(setup.service()->getDocumentCount(setup.groups[2], &isFinal), PDFInteger(0));
}

void AppToolContentLayersTest::tabNameEscapeWithShortcut()
{
    // R20-2 / R21-1: the Esc action of the tool (the shell: Qt::WidgetWithChildrenShortcut over the panels) must not take
    // Esc from the field of the name. The field takes Esc by ShortcutOverride; Esc cancels the new layer (nothing is
    // created) and the rename (the name stays); the action of the tool is not triggered
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    QVERIFY(setup.hostTab());
    QSignalSpy escapes(setup.escape.data(), &QAction::triggered);

    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::LAYER_NEW)));
    setup.settle();
    PDFLineEdit* editor = setup.tab->getNameEditor();
    QVERIFY(editor && editor->hasFocus());
    QKeyEvent shortcutOverride(QEvent::ShortcutOverride, Qt::Key_Escape, Qt::NoModifier);
    shortcutOverride.ignore();
    QCoreApplication::sendEvent(editor, &shortcutOverride);
    QVERIFY(shortcutOverride.isAccepted());
    QTest::keyClick(editor, Qt::Key_Escape);
    setup.settle();
    QCOMPARE(escapes.count(), 0);
    QVERIFY(!setup.tab->getNameEditor());
    QCOMPARE(setup.session()->getLayers()->getLayers().size(), size_t(3));
    QVERIFY(!setup.session()->getUndoStack()->canUndo());

    // The rename of A in its row (the menu row Rename): "Z" typed, Esc keeps the name A
    setup.tab->getTree()->setCurrentIndex(setup.tab->findLayer(setup.groups[0]));
    setup.settle();
    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::LAYER_RENAME)));
    setup.settle();
    editor = setup.tab->getNameEditor();
    QVERIFY(editor && editor->hasFocus());
    QCOMPARE(editor->text(), QStringLiteral("A"));
    QTest::keyClicks(editor, QStringLiteral("Z"));
    QTest::keyClick(editor, Qt::Key_Escape);
    setup.settle();
    QCOMPARE(escapes.count(), 0);
    QVERIFY(!setup.tab->getNameEditor());
    QCOMPARE(setup.session()->getLayers()->getLayer(setup.groups[0])->name, QStringLiteral("A"));
    QVERIFY(!setup.session()->getUndoStack()->canUndo());
}

void AppToolContentLayersTest::tabNameFocusLossCommits()
{
    // R20-3: the loss of the focus gives the name, as a field of a card (zadani_gui.md 4.19) - a new layer "Notes" is one
    // step of undo; a rename of B to "Beta" likewise
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    QVERIFY(setup.hostTab());

    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::LAYER_NEW)));
    setup.settle();
    PDFLineEdit* editor = setup.tab->getNameEditor();
    QVERIFY(editor && editor->hasFocus());
    QTest::keyClicks(editor, QStringLiteral("Notes"));
    setup.other->setFocus();
    setup.settle();
    QVERIFY(!setup.tab->getNameEditor());
    QCOMPARE(setup.session()->getLayers()->getLayers().size(), size_t(4));
    QCOMPARE(setup.session()->getLayers()->getLayers().back().name, QStringLiteral("Notes"));
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(1));

    setup.tab->getTree()->setCurrentIndex(setup.tab->findLayer(setup.groups[1]));
    setup.settle();
    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::LAYER_RENAME)));
    setup.settle();
    editor = setup.tab->getNameEditor();
    QVERIFY(editor && editor->hasFocus());
    QTest::keyClicks(editor, QStringLiteral("Beta"));
    setup.other->setFocus();
    setup.settle();
    QVERIFY(!setup.tab->getNameEditor());
    QCOMPARE(setup.session()->getLayers()->getLayer(setup.groups[1])->name, QStringLiteral("Beta"));
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(2));
}

void AppToolContentLayersTest::tabNamePendingCommit()
{
    // R20-3 / R20-4: a name typed in the row is given by commitPendingEdits (P14 calls it before Undo, Apply, a switch of
    // the page or of the tool) - now: the step is on the undo stack right after the call, the row is closed
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::LAYER_NEW)));
    setup.settle();
    QVERIFY(setup.tab->getNameEditor());
    setup.tab->getNameEditor()->setText(QStringLiteral("Notes"));

    setup.context->commitPendingEdits();
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(1));
    QCOMPARE(setup.session()->getLayers()->getLayers().back().name, QStringLiteral("Notes"));
    QVERIFY(!setup.tab->getNameEditor());
}

void AppToolContentLayersTest::tabNameFollowsModel()
{
    // R20-3: while the field of a new layer is open, the rows follow the model (the eye of A switched in the session
    // shows at once) and the field keeps its text; a renamed layer, which is gone (its creation undone), cancels the
    // field; a replaced session (Apply) cancels it and gives nothing
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::LAYER_NEW)));
    setup.settle();
    QVERIFY(setup.tab->getNameEditor());
    setup.tab->getNameEditor()->setText(QStringLiteral("Notes"));

    setup.session()->setLayerHidden(setup.groups[0], true);
    setup.settle();
    QVERIFY(setup.tab->findLayer(setup.groups[0]).data(Tab::IsHiddenRole).toBool());
    QVERIFY(setup.tab->getNameEditor());
    QCOMPARE(setup.tab->getNameEditor()->text(), QStringLiteral("Notes"));
    setup.session()->setLayerHidden(setup.groups[0], false);
    setup.settle();

    // The session replaced: the field is closed, nothing is created in the new session
    QSignalSpy loaded(setup.context.data(), &PDFAppEditContentContext::containerChanged);
    setup.context->reloadDocument(PDFDocumentPointer(new PDFDocument(*setup.session()->getDocument())));
    QVERIFY(setup.context->getContainer() || loaded.wait(int(15000 * pdftest::AppDocumentFixture::getTimeoutFactor())));
    setup.settle();
    QVERIFY(!setup.tab->getNameEditor());
    QVERIFY(!setup.session()->getUndoStack()->canUndo());
    QTRY_VERIFY_WITH_TIMEOUT(setup.session()->getLayers() != nullptr, int(15000 * pdftest::AppDocumentFixture::getTimeoutFactor()));
    setup.settle();
    QCOMPARE(setup.session()->getLayers()->getLayers().size(), size_t(3));

    // A layer X renamed in its row; its creation undone: the field is canceled
    QVERIFY(setup.context->execute(PDFContentLayerCommands::createAddLayer(QStringLiteral("X"))));
    setup.settle();
    const PDFObjectReference x = setup.session()->getLayers()->getLayers().back().reference;
    setup.tab->getTree()->setCurrentIndex(setup.tab->findLayer(x));
    setup.settle();
    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::LAYER_RENAME)));
    setup.settle();
    QVERIFY(setup.tab->getNameEditor());
    setup.session()->undo();
    setup.settle();
    QVERIFY(!setup.tab->getNameEditor());
    QVERIFY(!setup.session()->getUndoStack()->canUndo());
}

void AppToolContentLayersTest::tabRowsOnlyWhenShown()
{
    // R20-1: the counts of the rows come from one walk of the page, kept for the version of its container; a hidden tab
    // builds no rows at a change (no walk per command) - shown again, it shows the model
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    const PDFContentLayerContainerCountsPointer counts = setup.service()->getPageCounts();
    QVERIFY(counts);
    QCOMPARE(setup.service()->getPageCounts().get(), counts.get());
    QCOMPARE(counts->getCount(setup.groups[0]), PDFInteger(1));
    QCOMPARE(counts->getCount(setup.groups[1]), PDFInteger(1));
    QCOMPARE(counts->getCount(PDFObjectReference()), PDFInteger(1));
    QCOMPARE(setup.tab->findLayer(setup.groups[0]).data(Tab::CountTextRole).toString(), QStringLiteral("1 object"));

    setup.tab->hide();
    const PDFContentNodeReference bare = setup.paths()[1];
    QVERIFY(setup.context->execute(PDFContentLayerCommands::createAssignLayer({ bare }, setup.groups[0])));
    setup.settle();
    QVERIFY(setup.tab->isRowsBuildPending());
    QCOMPARE(setup.tab->findLayer(setup.groups[0]).data(Tab::CountTextRole).toString(), QStringLiteral("1 object"));

    // A new version of the container: counted again (another answer), A has the two paths now
    const PDFContentLayerContainerCountsPointer after = setup.service()->getPageCounts();
    QVERIFY(after && after.get() != counts.get());
    QCOMPARE(after->getCount(setup.groups[0]), PDFInteger(2));

    setup.tab->show();
    setup.settle();
    QVERIFY(!setup.tab->isRowsBuildPending());
    QCOMPARE(setup.tab->findLayer(setup.groups[0]).data(Tab::CountTextRole).toString(), QStringLiteral("2 objects"));
}

void AppToolContentLayersTest::tabCountsOfLargePage()
{
    // R20-1, zadani_gui.md 4.24: a page above PDFContentLayers::MAXIMUM_DIRECT_COUNT_NODES is never counted in the GUI
    // thread - the getter answers nothing at once and the job delivers: MAXIMUM_DIRECT_COUNT_NODES + 1 paths of A
    const int count = int(PDFContentLayers::MAXIMUM_DIRECT_COUNT_NODES) + 1;
    QByteArray content("/OC /MC0 BDC\n");
    for (int i = 0; i < count; ++i)
    {
        content += "0 0 1 1 re f\n";
    }
    content += "EMC\n";
    ContentLayersGuiSetup setup(false, content);
    QSignalSpy loaded(setup.context.data(), &PDFAppEditContentContext::containerChanged);
    setup.context->setPage(0);
    QVERIFY(setup.context->getContainer() || loaded.wait(int(30000 * pdftest::AppDocumentFixture::getTimeoutFactor())));
    QVERIFY(setup.context->getContainer()->getNodeCount() > PDFContentLayers::MAXIMUM_DIRECT_COUNT_NODES);

    QVERIFY(!setup.service()->getPageCounts());
    QTRY_VERIFY_WITH_TIMEOUT(setup.service()->getPageCounts() != nullptr, int(30000 * pdftest::AppDocumentFixture::getTimeoutFactor()));
    QCOMPARE(setup.service()->getPageCount(setup.groups[0]), PDFInteger(count));
    QCOMPARE(setup.service()->getPageCount(PDFObjectReference()), PDFInteger(0));
}

void AppToolContentLayersTest::tabContextMenuQueued()
{
    // R20-19: the context menu of a row changes the state of the tool from the event loop (a signal of an item view) -
    // the layer is selected and the menu LAYER_ROW requested after the event, not inside of it
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    QSignalSpy menus(setup.context.data(), &PDFAppEditContentContext::contextMenuRequested);
    const QRect rect = setup.tab->getTree()->visualRect(setup.tab->findLayer(setup.groups[1]));
    QVERIFY(rect.isValid());
    Q_EMIT setup.tab->getTree()->customContextMenuRequested(rect.center());
    QVERIFY(!setup.service()->getSelectedLayer().isValid());
    QCOMPARE(menus.count(), 0);

    setup.settle();
    QCOMPARE(setup.service()->getSelectedLayer(), setup.groups[1]);
    QCOMPARE(menus.count(), 1);
    QCOMPARE(menus.at(0).at(0).toString(), QLatin1String(PDFAppEditContentMenuIds::LAYER_ROW));
}

void AppToolContentLayersTest::tabTextsAndRows()
{
    // Frame 0.2: the note under the list; a sublayer is one level deeper (the delegate moves its icon by 18, the eye
    // stays); R21-17: a row says its state to a screen reader (hidden, locked, the count); frame 18: the card Layer has
    // the tag "Optional content"
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    QLabel* note = setup.tab->findChild<QLabel*>(QStringLiteral("editContentLayersNote"));
    QVERIFY(note && !note->isHidden());
    QCOMPARE(note->text(), QStringLiteral("The eye shows or hides a layer in the editor only. What a reader sees first is the Initial state in the layer properties. "
                                          "Drag objects from the page onto a layer, or use Move to Layer in the menu of an object."));
    QCOMPARE(setup.tab->findLayer(setup.groups[0]).data(Tab::DepthRole).toInt(), 0);
    QCOMPARE(setup.tab->findLayer(setup.groups[1]).data(Tab::DepthRole).toInt(), 1);
    QCOMPARE(setup.tab->findLayer(setup.groups[2]).data(Tab::DepthRole).toInt(), 1);
    QVERIFY(setup.tab->getTree()->indentation() == 0);

    setup.session()->setLayerHidden(setup.groups[0], true);
    PDFContentLayerProperties locked;
    locked.isLocked = true;
    QVERIFY(setup.context->execute(PDFContentLayerCommands::createSetLayerProperties(setup.groups[1], locked)));
    setup.settle();
    QCOMPARE(setup.tab->findLayer(setup.groups[0]).data(Qt::AccessibleDescriptionRole).toString(), QStringLiteral("Hidden in the editor, 1 object"));
    QCOMPARE(setup.tab->findLayer(setup.groups[1]).data(Qt::AccessibleDescriptionRole).toString(), QStringLiteral("Locked, 1 object"));
    QCOMPARE(setup.tab->findLayer(setup.groups[2]).data(Qt::AccessibleDescriptionRole).toString(), QStringLiteral("not on this page"));

    setup.tab->getTree()->setCurrentIndex(setup.tab->findLayer(setup.groups[2]));
    setup.settle();
    PDFAppEditContentCard* card = setup.stack->getCard(QLatin1String(PDFAppEditContentCardIds::LAYER));
    QVERIFY(card);
    QCOMPARE(card->getSections().front()->getBadgeText(), QStringLiteral("Optional content"));
}

void AppToolContentLayersTest::tabDropTarget()
{
    // Decision 8, frame -layers-assign: a drag of this tool over the row of C draws the row as the drop target and the
    // status bar says "Dragging 1 object onto the layer “C” · release to move it there" (over the tools); the end of the
    // drag takes both away. R20-17: a drag of another document or application (a synthetic drag has no source in this
    // application) is refused - no target, the event ignored
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    setup.context->getSelection()->setNode(setup.paths()[1]);
    setup.settle();

    setup.tab->setDropTarget(setup.groups[2], 1);
    QVERIFY(setup.tab->findLayer(setup.groups[2]).data(Tab::IsDropTargetRole).toBool());
    QCOMPARE(setup.context->getPartStatusText(false), QStringLiteral("Dragging 1 object onto the layer “C” · release to move it there"));
    setup.tab->setDropTarget(PDFObjectReference(), 0);
    QVERIFY(!setup.tab->findLayer(setup.groups[2]).data(Tab::IsDropTargetRole).toBool());
    QVERIFY(setup.context->getPartStatusText(false).isEmpty());

    QMimeData data;
    data.setData(QString::fromLatin1(PDFAppEditContentView::NODES_MIME_TYPE), QByteArray("x"));
    const QPoint position = setup.tab->getTree()->visualRect(setup.tab->findLayer(setup.groups[2])).center();
    QCOMPARE(setup.tab->getTree()->indexAt(position), setup.tab->findLayer(setup.groups[2]));
    QDragEnterEvent enter(position, Qt::MoveAction, &data, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(setup.tab->getTree()->viewport(), &enter);
    QVERIFY(!enter.isAccepted());
    QVERIFY(!setup.tab->findLayer(setup.groups[2]).data(Tab::IsDropTargetRole).toBool());
    QVERIFY(setup.context->getPartStatusText(false).isEmpty());
    QDragMoveEvent move(position, Qt::MoveAction, &data, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(setup.tab->getTree()->viewport(), &move);
    QVERIFY(!move.isAccepted());
    QVERIFY(!setup.tab->findLayer(setup.groups[2]).data(Tab::IsDropTargetRole).toBool());
    QDropEvent drop(QPointF(position), Qt::MoveAction, &data, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(setup.tab->getTree()->viewport(), &drop);
    setup.settle();
    QVERIFY(!setup.session()->getUndoStack()->canUndo());
}

void AppToolContentLayersTest::statusTextFollowsLayer()
{
    // R20-8 / R21-2 / R21-10: the status text of a selected layer follows the model, the page, the selection - frame
    // -layers "Layer “A” · its 1 object on this page is outlined"; a selection of objects says its own state (no layer
    // text); a rename, a move of an object into the layer and the eye of the editor (frame -layers-hidden) are shown at
    // once; a layer, which is gone, takes its text away; the name of a new layer edited: frame -layers-new
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    setup.tab->getTree()->setCurrentIndex(setup.tab->findLayer(setup.groups[0]));
    setup.settle();
    QCOMPARE(setup.status(), QStringLiteral("Layer “A” · its 1 object on this page is outlined"));

    const std::vector<PDFContentNodeReference> paths = setup.paths();
    setup.context->getSelection()->setNode(paths[1]);
    setup.settle();
    QCOMPARE(setup.status(), QString());
    setup.context->getSelection()->setNodes({ });
    setup.settle();
    QCOMPARE(setup.status(), QStringLiteral("Layer “A” · its 1 object on this page is outlined"));

    QVERIFY(setup.context->execute(PDFContentLayerCommands::createRenameLayer(setup.groups[0], QStringLiteral("Alpha"))));
    setup.settle();
    QCOMPARE(setup.status(), QStringLiteral("Layer “Alpha” · its 1 object on this page is outlined"));
    QVERIFY(setup.context->execute(PDFContentLayerCommands::createAssignLayer({ paths[1] }, setup.groups[0])));
    setup.settle();
    QCOMPARE(setup.status(), QStringLiteral("Layer “Alpha” · its 2 objects on this page are outlined"));
    setup.session()->setLayerHidden(setup.groups[0], true);
    setup.settle();
    QCOMPARE(setup.status(), QStringLiteral("Layer “Alpha” is hidden in the editor only · its objects are outlined with dashes · the document still shows it"));
    setup.session()->setLayerHidden(setup.groups[0], false);
    setup.settle();

    // A new layer X selected, its creation undone: no text
    QVERIFY(setup.context->execute(PDFContentLayerCommands::createAddLayer(QStringLiteral("X"))));
    setup.settle();
    setup.tab->getTree()->setCurrentIndex(setup.tab->findLayer(setup.session()->getLayers()->getLayers().back().reference));
    setup.settle();
    QCOMPARE(setup.status(), QStringLiteral("Layer “X” · it has no objects on this page"));
    setup.session()->undo();
    setup.settle();
    QCOMPARE(setup.status(), QString());

    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::LAYER_NEW)));
    setup.settle();
    QCOMPARE(setup.status(), QStringLiteral("New layer · type its name and press Enter · Esc cancels"));
    QTest::keyClick(setup.tab->getNameEditor(), Qt::Key_Escape);
    setup.settle();
    QCOMPARE(setup.status(), QString());
}

void AppToolContentLayersTest::statusTextNewLanguage()
{
    // R20-16: the service outlives the parts; at a change of the language the shell builds the tab again, and the status
    // text of the selected layer is computed in the new language
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    setup.tab->getTree()->setCurrentIndex(setup.tab->findLayer(setup.groups[0]));
    setup.settle();
    QCOMPARE(setup.status(), QStringLiteral("Layer “A” · its 1 object on this page is outlined"));

    ContentLayersTestTranslator translator;
    QCoreApplication::installTranslator(&translator);
    PDFDeferredDeletion::retire(setup.tab.data());
    setup.tab = new Tab(setup.context, nullptr);
    setup.tab->show();
    setup.settle();
    const QString status = setup.status();
    QCoreApplication::removeTranslator(&translator);
    setup.settle();
    QCOMPARE(status, QStringLiteral("[T] Layer “A” · its 1 object on this page is outlined"));
}

void AppToolContentLayersTest::cardLayerNamePending()
{
    // R20-4: the field Name of the card Layer is in the protocol of pending values - commitPendingEdits gives the typed
    // name now (one RenameLayer), discardPendingEdits shows the name of the layer again; a later loss of the focus gives
    // nothing more
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    setup.tab->getTree()->setCurrentIndex(setup.tab->findLayer(setup.groups[0]));
    setup.settle();
    PDFLineEdit* name = setup.stack->findChild<PDFLineEdit*>(QStringLiteral("editContentLayerName"));
    QVERIFY(name);
    QCOMPARE(name->text(), QStringLiteral("A"));

    name->setText(QStringLiteral("Alpha"));
    setup.context->commitPendingEdits();
    QCOMPARE(setup.session()->getLayers()->getLayer(setup.groups[0])->name, QStringLiteral("Alpha"));
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(1));
    setup.settle();

    name = setup.stack->findChild<PDFLineEdit*>(QStringLiteral("editContentLayerName"));
    QVERIFY(name);
    name->setText(QStringLiteral("Beta"));
    setup.context->discardPendingEdits();
    QCOMPARE(name->text(), QStringLiteral("Alpha"));
    Q_EMIT name->editingFinished();
    setup.settle();
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(1));
    QCOMPARE(setup.session()->getLayers()->getLayer(setup.groups[0])->name, QStringLiteral("Alpha"));
}

void AppToolContentLayersTest::cardLayerAndTagRefusal()
{
    // R20-5 (2): a refused AssignLayer leaves the combo Layer showing the layer of the objects - a change of the graphics
    // state alone ("2 w", a state run) cannot be moved to a layer (contract 5): the combo shows None again
    ContentLayersGuiSetup setup(false, QByteArray("2 w ") + ContentLayersGuiSetup::DEFAULT_CONTENT);
    QVERIFY(setup.open());
    const std::vector<PDFContentNodeReference> runs = Documents::findNodeReferences(setup.context->getContainer(), PDFContentNodeKind::StateRun);
    QVERIFY(!runs.empty());
    setup.context->getSelection()->setNode(runs.front());
    setup.settle();
    PDFComboBox* combo = setup.stack->findChild<PDFComboBox*>(QStringLiteral("editContentLayerOfObjects"));
    QVERIFY(combo);
    QCOMPARE(combo->currentText(), QStringLiteral("None"));

    QSignalSpy refused(setup.context.data(), &PDFAppEditContentContext::commandRefused);
    const int index = combo->findData(QVariant::fromValue(setup.groups[0]));
    combo->setCurrentIndex(index);
    Q_EMIT combo->activated(index);
    QCOMPARE(refused.count(), 1);
    QCOMPARE(combo->currentText(), QStringLiteral("None"));
    QVERIFY(!setup.session()->getUndoStack()->canUndo());
}

void AppToolContentLayersTest::deleteDialogOpensAtOnce()
{
    // P42's rest (zadani.md QE.5, 12.2): Delete Layer... opens its dialog at once; the buttons of the deletion wait for the
    // uses (the worker) and the number of the pages is shown, when it delivers. Keep Content: one DeleteLayer, the path
    // of A stays (three paths)
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    setup.service()->requestDelete(setup.groups[0]);
    PDFMessageBox* dialog = setup.service()->getDeleteDialog();
    QVERIFY(dialog);
    QPushButton* keep = dialog->findChild<QPushButton*>(QStringLiteral("editContentDeleteLayerKeep"));
    QPushButton* remove = dialog->findChild<QPushButton*>(QStringLiteral("editContentDeleteLayerContent"));
    QVERIFY(keep && remove);
    QVERIFY(!keep->isEnabled() && !remove->isEnabled());
    QTRY_VERIFY_WITH_TIMEOUT(remove->isEnabled() && keep->isEnabled(), int(15000 * pdftest::AppDocumentFixture::getTimeoutFactor()));

    // The title in the quotes of the frames (R21-10), the number of the pages of the worker
    bool hasPages = false;
    bool hasTitle = false;
    for (const QLabel* label : dialog->findChildren<QLabel*>())
    {
        hasPages = hasPages || label->text().startsWith(QStringLiteral("The layer is used on 1 page of the document."));
        hasTitle = hasTitle || label->text() == QStringLiteral("Delete layer “A”?");
    }
    QVERIFY(hasPages);
    QVERIFY(hasTitle);

    keep->click();
    setup.settle();
    QVERIFY(setup.session()->getLayers()->isDeleted(setup.groups[0]));
    QVERIFY(setup.session()->getLayers()->getDeletedLayers().at(setup.groups[0]) == PDFContentLayerContentMode::KeepContent);
    QCOMPARE(setup.paths().size(), size_t(3));
}

void AppToolContentLayersTest::deleteDialogUnusedLayer()
{
    // FX28 (L4): a layer no page uses (C: no /Properties of the page names it, contract 6 - pageCount 0) - the dialog says
    // so instead of "used on 0 pages"
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    setup.service()->requestDelete(setup.groups[2]);
    PDFMessageBox* dialog = setup.service()->getDeleteDialog();
    QVERIFY(dialog);
    QPushButton* keep = dialog->findChild<QPushButton*>(QStringLiteral("editContentDeleteLayerKeep"));
    QVERIFY(keep);
    QTRY_VERIFY_WITH_TIMEOUT(keep->isEnabled(), int(15000 * pdftest::AppDocumentFixture::getTimeoutFactor()));

    QStringList texts;
    for (const QLabel* label : dialog->findChildren<QLabel*>())
    {
        texts.append(label->text());
    }
    const QString all = texts.join(QLatin1Char('\n'));
    QVERIFY2(all.contains(QStringLiteral("The layer is not used on any page of the document. Keep Content")), qPrintable(all));
    QVERIFY2(!all.contains(QStringLiteral("used on 0")), qPrintable(all));
    dialog->reject();
}

void AppToolContentLayersTest::marksOfSelectedLayer()
{
    // R20-11 / R21-3, frame -layers: the selected layer outlines its objects on the page while no object is selected -
    // the wrapper of A around "10 10 20 20 re": the box (10, 10, 20, 20) of the page; an object selected or the layer
    // hidden in the editor: no outline
    ContentLayersGuiSetup setup(false, QByteArray(ContentLayersGuiSetup::DEFAULT_CONTENT), true);
    QVERIFY(setup.open());
    setup.settle();
    QGraphicsItem* marks = setup.marks();
    QVERIFY(marks);
    QVERIFY(marks->data(1).toList().isEmpty());

    setup.tab->getTree()->setCurrentIndex(setup.tab->findLayer(setup.groups[0]));
    setup.settle();
    QVariantList boxes = marks->data(1).toList();
    QCOMPARE(boxes.size(), 1);
    QCOMPARE(boxes.front().toRectF(), QRectF(10, 10, 20, 20));

    setup.context->getSelection()->setNode(setup.paths()[1]);
    setup.settle();
    QVERIFY(marks->data(1).toList().isEmpty());
    setup.context->getSelection()->setNodes({ });
    setup.settle();
    QCOMPARE(marks->data(1).toList().size(), 1);
    setup.session()->setLayerHidden(setup.groups[0], true);
    setup.settle();
    QVERIFY(marks->data(1).toList().isEmpty());
}

void AppToolContentLayersTest::marksOfHiddenLayer()
{
    // R21-9, frame -layers-hidden: a layer hidden in the editor gets the label "Hidden layer · <name>" above its first
    // object on the page; a hidden layer without an object on the page (C) gets none
    ContentLayersGuiSetup setup(false, QByteArray(ContentLayersGuiSetup::DEFAULT_CONTENT), true);
    QVERIFY(setup.open());
    setup.settle();
    QGraphicsItem* marks = setup.marks();
    QVERIFY(marks);
    QVERIFY(marks->data(2).toStringList().isEmpty());

    setup.session()->setLayerHidden(setup.groups[0], true);
    setup.session()->setLayerHidden(setup.groups[2], true);
    setup.settle();
    QCOMPARE(marks->data(2).toStringList(), QStringList({ QStringLiteral("Hidden layer · A") }));
    setup.session()->setLayerHidden(setup.groups[1], true);
    setup.settle();
    QCOMPARE(marks->data(2).toStringList(), QStringList({ QStringLiteral("Hidden layer · A"), QStringLiteral("Hidden layer · B") }));
}

void AppToolContentLayersTest::marksFromTheCountsOfLargePage()
{
    // R24-1 (decision 4 of the last fixes): the overlay never walks the container itself - it outlines the objects the
    // ONE walk of the service lists. A page above PDFContentLayers::MAXIMUM_DIRECT_COUNT_NODES (that many + 1 paths of
    // A in one wrapper) is counted by the job: the layer A selected, nothing is outlined until the job delivers (no
    // walk in the GUI thread), then the objects of A - each path 0 0 1 1, at most MAXIMUM_OUTLINES (4096) of them; the
    // layer hidden: its label from the same counts.
    const int count = int(PDFContentLayers::MAXIMUM_DIRECT_COUNT_NODES) + 1;
    QByteArray content("/OC /MC0 BDC\n");
    for (int i = 0; i < count; ++i)
    {
        content += "0 0 1 1 re f\n";
    }
    content += "EMC\n";
    ContentLayersGuiSetup setup(false, content, true);
    const int timeout = int(60000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QSignalSpy loaded(setup.context.data(), &PDFAppEditContentContext::containerChanged);
    setup.context->setPage(0);
    QVERIFY(setup.context->getContainer() || loaded.wait(timeout));
    QVERIFY(setup.context->getContainer()->getNodeCount() > PDFContentLayers::MAXIMUM_DIRECT_COUNT_NODES);
    QTRY_VERIFY_WITH_TIMEOUT(setup.session()->getLayers() != nullptr, timeout);
    QGraphicsItem* marks = setup.marks();
    QVERIFY(marks);

    setup.service()->setSelectedLayer(setup.groups[0]);
    QVERIFY(marks->data(1).toList().isEmpty());
    QVERIFY(!setup.service()->getPageCounts());
    QTRY_VERIFY_WITH_TIMEOUT(setup.service()->getPageCounts() != nullptr, timeout);
    QTRY_COMPARE_WITH_TIMEOUT(marks->data(1).toList().size(), 4096, timeout);
    QCOMPARE(marks->data(1).toList().front().toRectF(), QRectF(0, 0, 1, 1));
    QCOMPARE(setup.service()->getPageCount(setup.groups[0]), PDFInteger(count));
    // The status text does not claim more outlines than are drawn (coordinator's item 3 after FX27a)
    QVERIFY2(setup.status().endsWith(QStringLiteral(" objects on this page · the first %1 of them are outlined").arg(PDFAppLocale::formatNumber(4096))), qPrintable(setup.status()));

    setup.session()->setLayerHidden(setup.groups[0], true);
    QCOMPARE(marks->data(2).toStringList(), QStringList({ QStringLiteral("Hidden layer · A") }));
}

void AppToolContentLayersTest::marksOfTheCountedObjects()
{
    // R24-5 (decision 3 of the last fixes): the status text counts what the overlay outlines - the objects of the layer
    // inside ANY of its wrappers (ISO 32000-2 8.11.2.1), not the rows that hold them. A written as ONE wrapper around
    // three paths: "Layer “A” · its 3 objects on this page are outlined" over three outlines, (10, 10, 20, 20),
    // (40, 10, 20, 20), (70, 10, 20, 20); the bare path and B are no objects of A.
    ContentLayersGuiSetup setup(false, QByteArray("/OC /MC0 BDC 10 10 20 20 re f 40 10 20 20 re f 70 10 20 20 re f EMC 50 50 20 20 re f /OC /MC1 BDC 90 90 20 20 re f EMC"), true);
    QVERIFY(setup.open());
    QGraphicsItem* marks = setup.marks();
    QVERIFY(marks);
    setup.tab->getTree()->setCurrentIndex(setup.tab->findLayer(setup.groups[0]));
    setup.settle();
    QCOMPARE(setup.status(), QStringLiteral("Layer “A” · its 3 objects on this page are outlined"));
    QVariantList boxes = marks->data(1).toList();
    QCOMPARE(boxes.size(), 3);
    QCOMPARE(boxes[0].toRectF(), QRectF(10, 10, 20, 20));
    QCOMPARE(boxes[1].toRectF(), QRectF(40, 10, 20, 20));
    QCOMPARE(boxes[2].toRectF(), QRectF(70, 10, 20, 20));
    QCOMPARE(setup.tab->findLayer(setup.groups[0]).data(Tab::CountTextRole).toString(), QStringLiteral("3 objects"));
}

void AppToolContentLayersTest::tabNameKeepsSelection()
{
    // R24-6: New Layer opens the field with the proposed name "Layer 1" selected; a rebuild of the rows before the first
    // key (the eye of A switched) keeps it selected - the typed "Notes" replaces it: the new layer is "Notes", not
    // "Layer 1Notes"
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    QVERIFY(setup.hostTab());
    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::LAYER_NEW)));
    setup.settle();
    QVERIFY(setup.tab->getNameEditor());
    QCOMPARE(setup.tab->getNameEditor()->text(), QStringLiteral("Layer 1"));
    QCOMPARE(setup.tab->getNameEditor()->selectedText(), QStringLiteral("Layer 1"));

    setup.session()->setLayerHidden(setup.groups[0], true);
    setup.settle();
    QVERIFY(setup.tab->findLayer(setup.groups[0]).data(Tab::IsHiddenRole).toBool());
    PDFLineEdit* editor = setup.tab->getNameEditor();
    QVERIFY(editor);
    QCOMPARE(editor->selectedText(), QStringLiteral("Layer 1"));
    QTest::keyClicks(editor, QStringLiteral("Notes"));
    QTest::keyClick(editor, Qt::Key_Return);
    setup.settle();
    QCOMPARE(setup.session()->getLayers()->getLayers().size(), size_t(4));
    QCOMPARE(setup.session()->getLayers()->getLayers().back().name, QStringLiteral("Notes"));
}

void AppToolContentLayersTest::tabNameGivenBeforePreview()
{
    // R24-7: the field of a new layer open, Preview switched on (a button of the toolbar takes no focus): the typed
    // name is given while the editing is still allowed - one AddLayer "Notes" -, the field is closed; nothing is dropped
    // without a word
    ContentLayersGuiSetup setup;
    QVERIFY(setup.open());
    QVERIFY(setup.context->triggerAction(QLatin1String(PDFAppEditContentActionIds::LAYER_NEW)));
    setup.settle();
    QVERIFY(setup.tab->getNameEditor());
    setup.tab->getNameEditor()->setText(QStringLiteral("Notes"));

    setup.context->setPreviewActive(true);
    setup.settle();
    QVERIFY(!setup.context->isEditingAllowed());
    QVERIFY(!setup.tab->getNameEditor());
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(1));
    QCOMPARE(setup.session()->getLayers()->getLayers().back().name, QStringLiteral("Notes"));
    setup.context->setPreviewActive(false);
    setup.settle();
    QCOMPARE(setup.session()->getUndoStack()->getCount(), size_t(1));
}

QTEST_MAIN(AppToolContentLayersTest)

#include "tst_apptoolcontentlayerstest.moc"
