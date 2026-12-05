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

// Edit Content, stage E4, package P42 (layers): the layers model (pdfcontentlayers.*), the writer of /OCProperties
// (pdfoptionalcontentwriter.*), the commands of the layers (pdfcontentcommands_layers.*). The rows are the ones the
// heads of those three headers name; the package writes them. The rows here are the hooks of the session and of the
// command engine, complete since the skeleton of the stage: the model in the session, a command, which changes it,
// and the layers of the editor (hidden, deleted with their content).

#include "contenttestdocuments.h"

#include "pdfcontentcommandengine.h"
#include "pdfcontentcommands.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentlayers.h"
#include "pdfcontentundostack.h"

#include <QSignalSpy>
#include <QtTest>

#include <memory>
#include <vector>

using namespace pdf;

/// A command, which sets a layers model through the engine (what a layer command of the package does)
class ContentLayersModelCommand : public PDFContentModelCommand
{
public:
    explicit ContentLayersModelCommand(PDFContentLayersModelPointer layers) : m_layers(std::move(layers)) { }

    virtual QString getText() const override { return QStringLiteral("Layers"); }
    virtual QByteArray getType() const override { return QByteArray("test_layers"); }
    virtual QJsonObject toJson() const override { return QJsonObject(); }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        seenLayers = work.getLayers();
        if (!work.setLayers(m_layers, errorText))
        {
            return false;
        }
        seenLayersAfterSet = work.getLayers();
        return true;
    }

private:
    PDFContentLayersModelPointer m_layers;

public:
    PDFContentLayersModelPointer seenLayers;            ///< getLayers before setLayers
    PDFContentLayersModelPointer seenLayersAfterSet;    ///< getLayers after setLayers
};

/// A command outside of the engine, which sets a layers model and is refused afterwards
class ContentLayersRefusedCommand : public PDFContentCommand
{
public:
    explicit ContentLayersRefusedCommand(PDFContentLayersModelPointer layers) : m_layers(std::move(layers)) { }

    virtual bool apply(PDFContentEditSession* session, QString* errorText) override
    {
        session->setLayers(m_layers);
        isSetInside = session->getLayers() == m_layers;
        *errorText = QStringLiteral("refused by the test");
        return false;
    }

    virtual void revert(PDFContentEditSession*) override { }
    virtual QString getText() const override { return QStringLiteral("Refused"); }
    virtual PDFInteger getPageIndex() const override { return -1; }
    virtual QByteArray getType() const override { return QByteArray("test_refused"); }
    virtual QJsonObject toJson() const override { return QJsonObject(); }

    bool isSetInside = false;

private:
    PDFContentLayersModelPointer m_layers;
};

/// Helpers of the test
class ContentLayersTestHelper
{
public:
    ContentLayersTestHelper() = delete;

    using Documents = pdftest::ContentTestDocuments;

    /// A page without optional content
    static PDFDocumentPointer createPlainDocument()
    {
        return PDFDocumentPointer(new PDFDocument(Documents::createDocument(QByteArray("0 0 10 10 re f"), &Documents::createNoResources)));
    }

    /// A page with two layers in its content: "/OC /L1 BDC <a path> q <a path> Q EMC <a path> /OC /L2 BDC <a path> EMC"
    /// - the children of the root are the wrapper of the first layer (a path and a group with a path inside), a bare
    /// path and the wrapper of the second layer (a path)
    static PDFDocumentPointer createLayersDocument(PDFObject* first, PDFObject* second)
    {
        const QByteArray content("/OC /L1 BDC 0 0 10 10 re f q 20 0 10 10 re f Q EMC 40 0 10 10 re f /OC /L2 BDC 60 0 10 10 re f EMC");
        return PDFDocumentPointer(new PDFDocument(Documents::createDocument(content, [first, second](PDFDocumentBuilder* builder)
        {
            *first = Documents::addObject(builder, Documents::createDictionaryObject({ { "Type", PDFObject::createName("OCG") }, { "Name", PDFObject::createString("First") } }));
            *second = Documents::addObject(builder, Documents::createDictionaryObject({ { "Type", PDFObject::createName("OCG") }, { "Name", PDFObject::createString("Second") } }));
            PDFDictionaryBuilder resources;
            resources.addEntry(PDFInplaceOrMemoryString("Properties"), Documents::createDictionaryObject({ { "L1", *first }, { "L2", *second } }));
            return resources;
        })));
    }

    /// The nodes of the layers document: the two wrappers, the path and the group of the first wrapper, the path
    /// inside of that group, the bare path, the path of the second wrapper
    struct Nodes
    {
        PDFContentNodeReference firstWrapper;
        PDFContentNodeReference firstPath;
        PDFContentNodeReference firstGroup;
        PDFContentNodeReference pathInGroup;
        PDFContentNodeReference barePath;
        PDFContentNodeReference secondWrapper;
        PDFContentNodeReference secondPath;

        bool isValid() const
        {
            return firstWrapper.isValid() && firstPath.isValid() && firstGroup.isValid() && pathInGroup.isValid() && barePath.isValid() &&
                   secondWrapper.isValid() && secondPath.isValid();
        }
    };

    static PDFContentNodeReference findChild(const PDFContentContainer& container, const PDFContentNode& parent, PDFContentNodeKind kind, size_t ordinal)
    {
        size_t found = 0;
        for (const PDFContentNodePointer& child : parent.getChildren())
        {
            if (child && child->getKind() == kind && found++ == ordinal)
            {
                return PDFContentNodeReference{ container.getKey(), child->getId() };
            }
        }
        return PDFContentNodeReference();
    }

    static Nodes findNodes(const PDFContentEditSession& session)
    {
        Nodes nodes;
        const PDFContentContainerPointer container = session.getContainer(session.getPageKey(0));
        if (!container)
        {
            return nodes;
        }

        const PDFContentNode& root = *container->getRoot();
        nodes.firstWrapper = findChild(*container, root, PDFContentNodeKind::MarkedContent, 0);
        nodes.secondWrapper = findChild(*container, root, PDFContentNodeKind::MarkedContent, 1);
        nodes.barePath = findChild(*container, root, PDFContentNodeKind::Path, 0);

        const PDFContentNodePointer firstWrapper = container->getNode(nodes.firstWrapper.node);
        const PDFContentNodePointer secondWrapper = container->getNode(nodes.secondWrapper.node);
        if (firstWrapper && secondWrapper)
        {
            nodes.firstPath = findChild(*container, *firstWrapper, PDFContentNodeKind::Path, 0);
            nodes.firstGroup = findChild(*container, *firstWrapper, PDFContentNodeKind::Group, 0);
            nodes.secondPath = findChild(*container, *secondWrapper, PDFContentNodeKind::Path, 0);

            const PDFContentNodePointer group = container->getNode(nodes.firstGroup.node);
            if (group)
            {
                nodes.pathInGroup = findChild(*container, *group, PDFContentNodeKind::Path, 0);
            }
        }
        return nodes;
    }

    static int timeout()
    {
        bool isOk = false;
        const double factor = qEnvironmentVariable("PDF4QT_TEST_TIMEOUT_FACTOR").toDouble(&isOk);
        return int(15000 * (isOk && factor >= 1.0 ? factor : 1.0));
    }
};

class ContentLayersTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void sessionLoadsLayers();
    void sessionRequestsLayers();
    void commandChangesLayers();
    void commandNeedsLoadedLayers();
    void refusedCommandLeavesLayers();
    void layerHiddenInEditor();
    void layerOfUnknownNodeHidesNothing();
};

void ContentLayersTest::sessionLoadsLayers()
{
    // The model is nullptr, until it was read; a document without /OCProperties has an EMPTY model (not nullptr); a
    // model, which is there, is never replaced by a second reading; a model, which equals the document, is no work
    // (the snapshot has none)
    using H = ContentLayersTestHelper;
    PDFContentEditSession session(H::createPlainDocument(), PDFCMSPointer(), nullptr);
    QVERIFY(!session.getLayers());

    QVERIFY(session.loadLayers(nullptr));
    const PDFContentLayersModelPointer model = session.getLayers();
    QVERIFY(model);
    QVERIFY(!model->hasProperties());
    QVERIFY(model->getLayers().empty());
    QVERIFY(model->getOrder().empty());
    QVERIFY(model->getDeletedLayers().empty());
    QVERIFY(model->isComplete());
    QVERIFY(!model->isModified());

    QVERIFY(session.loadLayers(nullptr));
    QCOMPARE(session.getLayers(), model);

    const PDFContentEditSnapshotPointer snapshot = session.createSnapshot();
    QVERIFY(snapshot);
    QVERIFY(!snapshot->layers);
    QVERIFY(snapshot->isEmpty());

    // The color management of the session is never nullptr (the generic one, when none was given)
    QVERIFY(session.getCms());
}

void ContentLayersTest::sessionRequestsLayers()
{
    // requestLayers answers from the event loop by layersLoaded: two requests, while the first one runs, share one
    // answer; a request for a model, which is there, answers again and keeps the model
    using H = ContentLayersTestHelper;
    PDFContentEditSession session(H::createPlainDocument(), PDFCMSPointer(), nullptr);
    QSignalSpy loaded(&session, &PDFContentEditSession::layersLoaded);

    session.requestLayers();
    session.requestLayers();
    QVERIFY(!session.getLayers());
    QCOMPARE(loaded.count(), 0);
    QVERIFY(loaded.wait(H::timeout()));
    QCoreApplication::processEvents();
    QCOMPARE(loaded.count(), 1);
    const PDFContentLayersModelPointer model = session.getLayers();
    QVERIFY(model);

    session.requestLayers();
    QCOMPARE(loaded.count(), 1);
    QVERIFY(loaded.wait(H::timeout()));
    QCOMPARE(loaded.count(), 2);
    QCOMPARE(session.getLayers(), model);

    // A model read in this thread, while a request runs, stays (it may hold work): the answer of the request does
    // not replace it and layersLoaded still follows
    PDFContentEditSession second(H::createPlainDocument(), PDFCMSPointer(), nullptr);
    QSignalSpy loadedSecond(&second, &PDFContentEditSession::layersLoaded);
    second.requestLayers();
    QVERIFY(second.loadLayers(nullptr));
    const PDFContentLayersModelPointer own = second.getLayers();
    QVERIFY(own);
    QVERIFY(loadedSecond.wait(H::timeout()));
    QCOMPARE(loadedSecond.count(), 1);
    QCOMPARE(second.getLayers(), own);
}

void ContentLayersTest::commandChangesLayers()
{
    // A command of the engine, which sets a layers model (PDFContentCommandWork::setLayers): the session has the new
    // model after execute and says isLayersChanged; undo gives the model before, redo the new one - the same objects;
    // the command has no page; inside of its computation getLayers gives the model of the session, then its own
    using H = ContentLayersTestHelper;
    PDFContentEditSession session(H::createPlainDocument(), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));
    const PDFContentLayersModelPointer before = session.getLayers();
    const PDFContentLayersModelPointer after = std::make_shared<const PDFContentLayersModel>();
    QVERIFY(before != after);

    std::vector<PDFContentChange> changes;
    connect(&session, &PDFContentEditSession::modelChanged, this, [&changes](const PDFContentChange& change) { changes.push_back(change); });

    const std::shared_ptr<ContentLayersModelCommand> command = std::make_shared<ContentLayersModelCommand>(after);
    QString errorText;
    QVERIFY2(session.execute(command, &errorText), qPrintable(errorText));
    QCOMPARE(command->seenLayers, before);
    QCOMPARE(command->seenLayersAfterSet, after);
    QCOMPARE(session.getLayers(), after);
    QCOMPARE(command->getPageIndex(), PDFInteger(-1));
    QCOMPARE(changes.size(), size_t(1));
    QVERIFY(changes.back().isLayersChanged);
    QVERIFY(changes.back().containers.empty());
    QVERIFY(!changes.back().isStructureChanged);

    QVERIFY(session.undo().has_value());
    QCOMPARE(session.getLayers(), before);
    QCOMPARE(changes.size(), size_t(2));
    QVERIFY(changes.back().isLayersChanged);

    QVERIFY(session.redo().has_value());
    QCOMPARE(session.getLayers(), after);
    QCOMPARE(changes.size(), size_t(3));
    QVERIFY(changes.back().isLayersChanged);

    // A second command over the first: two steps of undo return to the model read from the document
    const PDFContentLayersModelPointer third = std::make_shared<const PDFContentLayersModel>();
    QVERIFY(session.execute(std::make_shared<ContentLayersModelCommand>(third), &errorText));
    QCOMPARE(session.getLayers(), third);
    QVERIFY(session.undo().has_value());
    QCOMPARE(session.getLayers(), after);
    QVERIFY(session.undo().has_value());
    QCOMPARE(session.getLayers(), before);

    // A command, which sets the model the session has, changes nothing: refused as unchanged
    const std::shared_ptr<ContentLayersModelCommand> unchanged = std::make_shared<ContentLayersModelCommand>(before);
    QVERIFY(!session.execute(unchanged, &errorText));
    QVERIFY(unchanged->isRefusedAsUnchanged());
    QCOMPARE(session.getLayers(), before);
}

void ContentLayersTest::commandNeedsLoadedLayers()
{
    // A layer command is refused with a text, while the session has no model (it was not read yet), and for no model
    using H = ContentLayersTestHelper;
    PDFContentEditSession session(H::createPlainDocument(), PDFCMSPointer(), nullptr);
    const std::shared_ptr<ContentLayersModelCommand> command = std::make_shared<ContentLayersModelCommand>(std::make_shared<const PDFContentLayersModel>());
    QString errorText;
    QVERIFY(!session.execute(command, &errorText));
    QCOMPARE(errorText, QStringLiteral("The layers of the document are still being read."));
    QVERIFY(!command->isRefusedAsUnchanged());
    QVERIFY(!session.getLayers());
    QVERIFY(!session.getUndoStack()->canUndo());

    QVERIFY(session.loadLayers(nullptr));
    const PDFContentLayersModelPointer before = session.getLayers();
    errorText.clear();
    QVERIFY(!session.execute(std::make_shared<ContentLayersModelCommand>(PDFContentLayersModelPointer()), &errorText));
    QCOMPARE(errorText, QStringLiteral("The layers of the document are still being read."));
    QCOMPARE(session.getLayers(), before);
}

void ContentLayersTest::refusedCommandLeavesLayers()
{
    // The model a refused command has set is put back by the session (as a container and the structure model)
    using H = ContentLayersTestHelper;
    PDFContentEditSession session(H::createPlainDocument(), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));
    const PDFContentLayersModelPointer before = session.getLayers();

    const std::shared_ptr<ContentLayersRefusedCommand> command = std::make_shared<ContentLayersRefusedCommand>(std::make_shared<const PDFContentLayersModel>());
    QString errorText;
    QVERIFY(!session.execute(command, &errorText));
    QCOMPARE(errorText, QStringLiteral("refused by the test"));
    QVERIFY(command->isSetInside);
    QCOMPARE(session.getLayers(), before);
}

void ContentLayersTest::layerHiddenInEditor()
{
    // A layer hidden in the editor (setLayerHidden; no work, never written): isNodeHidden answers for its marked
    // content and for everything inside of it - also inside of a group -, not for a neighbor and not for the content
    // of another layer; getHidingLayer names the layer; isNodeLocked is not touched; one signal per change
    using H = ContentLayersTestHelper;
    PDFObject first;
    PDFObject second;
    PDFContentEditSession session(H::createLayersDocument(&first, &second), PDFCMSPointer(), nullptr);
    QString errorText;
    QVERIFY2(session.loadContainer(session.getPageKey(0), nullptr, &errorText), qPrintable(errorText));
    const H::Nodes nodes = H::findNodes(session);
    QVERIFY(nodes.isValid());
    const PDFObjectReference firstLayer = first.getReference();
    const PDFObjectReference secondLayer = second.getReference();

    const std::vector<PDFContentNodeReference> all = { nodes.firstWrapper, nodes.firstPath, nodes.firstGroup, nodes.pathInGroup, nodes.barePath,
                                                       nodes.secondWrapper, nodes.secondPath };
    for (const PDFContentNodeReference& node : all)
    {
        QVERIFY(!session.isNodeHidden(node));
        QVERIFY(!session.isNodeLocked(node));
        QVERIFY(!session.getHidingLayer(node).isValid());
    }

    QSignalSpy visibility(&session, &PDFContentEditSession::layerVisibilityChanged);
    QSignalSpy editorState(&session, &PDFContentEditSession::editorStateChanged);
    session.setLayerHidden(PDFObjectReference(), true);
    QCOMPARE(visibility.count(), 0);
    session.setLayerHidden(firstLayer, true);
    session.setLayerHidden(firstLayer, true);
    QCOMPARE(visibility.count(), 1);
    QCOMPARE(visibility.front().front().value<PDFObjectReference>(), firstLayer);
    QVERIFY(session.isLayerHidden(firstLayer));
    QVERIFY(!session.isLayerHidden(secondLayer));
    QCOMPARE(session.getHiddenLayers(), std::set<PDFObjectReference>({ firstLayer }));

    for (const PDFContentNodeReference& node : { nodes.firstWrapper, nodes.firstPath, nodes.firstGroup, nodes.pathInGroup })
    {
        QVERIFY(session.isNodeHidden(node));
        QCOMPARE(session.getHidingLayer(node), firstLayer);
        QVERIFY(!session.isNodeLocked(node));
    }
    for (const PDFContentNodeReference& node : { nodes.barePath, nodes.secondWrapper, nodes.secondPath })
    {
        QVERIFY(!session.isNodeHidden(node));
        QVERIFY(!session.getHidingLayer(node).isValid());
    }

    // A node hidden by its layer is not shown by setNodeHidden(false), and hiding it itself changes nothing of the layer
    session.setNodeHidden(nodes.firstPath, false);
    QVERIFY(session.isNodeHidden(nodes.firstPath));
    QCOMPARE(editorState.count(), 0);

    // No work: nothing to write
    QVERIFY(session.createSnapshot()->isEmpty());
    QVERIFY(session.getDirtyPages().empty());

    session.setLayerHidden(secondLayer, true);
    QVERIFY(session.isNodeHidden(nodes.secondPath));
    QCOMPARE(session.getHidingLayer(nodes.secondPath), secondLayer);
    QVERIFY(!session.isNodeHidden(nodes.barePath));

    session.setLayerHidden(firstLayer, false);
    session.setLayerHidden(firstLayer, false);
    QCOMPARE(visibility.count(), 3);
    for (const PDFContentNodeReference& node : { nodes.firstWrapper, nodes.firstPath, nodes.firstGroup, nodes.pathInGroup, nodes.barePath })
    {
        QVERIFY(!session.isNodeHidden(node));
    }
    QVERIFY(session.isNodeHidden(nodes.secondWrapper));

    // The state of a node itself and the state by its layer are two states: a node hidden itself stays hidden, when
    // its layer is shown again
    session.setNodeHidden(nodes.secondPath, true);
    session.setLayerHidden(secondLayer, false);
    QVERIFY(session.isNodeHidden(nodes.secondPath));
    QVERIFY(!session.getHidingLayer(nodes.secondPath).isValid());
    QVERIFY(!session.isNodeHidden(nodes.secondWrapper));
}

void ContentLayersTest::layerOfUnknownNodeHidesNothing()
{
    // A node, which does not exist, a container, which is not loaded, and a reference, which is not valid, are not
    // hidden by a layer (no crash, no walk)
    using H = ContentLayersTestHelper;
    PDFObject first;
    PDFObject second;
    PDFContentEditSession session(H::createLayersDocument(&first, &second), PDFCMSPointer(), nullptr);
    session.setLayerHidden(first.getReference(), true);

    const PDFContentContainerKey pageKey = session.getPageKey(0);
    QVERIFY(!session.isNodeHidden(PDFContentNodeReference()));
    QVERIFY(!session.isNodeHidden(PDFContentNodeReference{ pageKey, PDFContentNodeId{ 1 } }));

    QString errorText;
    QVERIFY2(session.loadContainer(pageKey, nullptr, &errorText), qPrintable(errorText));
    QVERIFY(!session.isNodeHidden(PDFContentNodeReference{ pageKey, PDFContentNodeId{ PDFContentEditSession::FIRST_SESSION_NODE_ID + 5 } }));
    QVERIFY(!session.getHidingLayer(PDFContentNodeReference{ pageKey, PDFContentNodeId{ PDFContentEditSession::FIRST_SESSION_NODE_ID + 5 } }).isValid());
    QVERIFY(session.isNodeHidden(H::findNodes(session).firstPath));
}

QTEST_MAIN(ContentLayersTest)

#include "tst_contentlayerstest.moc"
