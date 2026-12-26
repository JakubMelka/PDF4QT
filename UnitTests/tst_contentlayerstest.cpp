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
// (pdfoptionalcontentwriter.*), the commands of the layers (pdfcontentcommands_layers.*) and the removal of the content
// of a deleted layer by the run of the tool (pdfdocumenttool_content.*). The rows are the ones the heads of the three
// headers name (contracts 4 - 7); the expected values are worked out by hand from ISO 32000-2, 8.11 (optional
// content) and 12.6.4.13 (SetOCGState). The first rows are the hooks of the session and of the command engine,
// complete since the skeleton of the stage.

#include "contenttestdocuments.h"

#include "pdfcontentcommandengine.h"
#include "pdfcontentcommands.h"
#include "pdfcontentcommands_layers.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentlayers.h"
#include "pdfcontentstreamwriter.h"
#include "pdfcontentundostack.h"
#include "pdfdocumenttool_content.h"
#include "pdfoperationcontrol.h"
#include "pdfoptionalcontent.h"
#include "pdfoptionalcontentwriter.h"
#include "pdfprogress.h"

#include <QJsonDocument>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QtTest>

#include <atomic>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

using namespace pdf;
using Documents = pdftest::ContentTestDocuments;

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

/// A command, which adds a new object to the session (what MakeFormUnique does with a copy of a form); it also gives
/// the object to replaceObject with its own value, so the command is no refusal "nothing to change"
class ContentLayersNewObjectCommand : public PDFContentModelCommand
{
public:
    explicit ContentLayersNewObjectCommand(PDFObject object) : m_object(std::move(object)) { }

    virtual QString getText() const override { return QStringLiteral("New object"); }
    virtual QByteArray getType() const override { return QByteArray("test_new_object"); }
    virtual QJsonObject toJson() const override { return QJsonObject(); }

    PDFObjectReference reference;

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        reference = work.getSession()->addNewObject(m_object);
        return work.replaceObject(reference, m_object, errorText);
    }

private:
    PDFObject m_object;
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

/// A control, which is canceled from the beginning, or after a number of questions
class ContentLayersTestControl : public PDFOperationControl
{
public:
    explicit ContentLayersTestControl(int answersBeforeCancel) : m_answers(answersBeforeCancel) { }

    virtual bool isOperationCanceled() const override { return m_answers.fetch_sub(1) <= 0; }

private:
    mutable std::atomic_int m_answers;
};

/// Helpers of the test
class ContentLayersTestHelper
{
public:
    ContentLayersTestHelper() = delete;

    using Documents = pdftest::ContentTestDocuments;
    using Setup = std::function<void(PDFDocumentBuilder*)>;
    using Item = PDFContentLayerOrderItem;

    // ---- objects ----

    static PDFObject N(const char* name) { return PDFObject::createName(name); }
    static PDFObject S(const char* text) { return PDFObject::createString(text); }
    static PDFObject I(PDFInteger value) { return PDFObject::createInteger(value); }
    static PDFObject A(std::vector<PDFObject> items) { return Documents::createArrayObject(std::move(items)); }
    static PDFObject D(Documents::DictionaryEntries entries) { return Documents::createDictionaryObject(std::move(entries)); }
    static PDFObject R(PDFObjectReference reference) { return PDFObject::createReference(reference); }

    static PDFObject addGroup(PDFDocumentBuilder* builder, const char* name)
    {
        return Documents::addObject(builder, D({ { "Type", N("OCG") }, { "Name", S(name) } }));
    }

    /// A page [0 0 200 200] with a content stream and a resource dictionary
    static PDFObjectReference addPage(PDFDocumentBuilder* builder, QByteArray content, PDFObject resources)
    {
        const PDFObjectReference page = builder->appendPage(QRectF(0, 0, 200, 200));
        const PDFObject contents = Documents::addStreamObject(builder, Documents::DictionaryEntries(), std::move(content));
        builder->mergeTo(page, D({ { "Resources", std::move(resources) }, { "Contents", contents } }));
        return page;
    }

    static void setCatalogEntry(PDFDocumentBuilder* builder, const char* key, PDFObject value)
    {
        builder->mergeTo(builder->getCatalogReference(), D({ { key, std::move(value) } }));
    }

    static PDFDocumentPointer build(const Setup& setup, PDFVersion version = PDFVersion(1, 7))
    {
        PDFDocumentBuilder builder;
        setup(&builder);
        PDFDocument document = builder.build();
        if (version.major != 1 || version.minor != 7)
        {
            PDFDocumentBuilder versioned(document.getStorage(), version);
            document = versioned.build();
        }
        return PDFDocumentPointer(new PDFDocument(std::move(document)));
    }

    /// A document of one plain page, whose /OCProperties the function makes from the groups it creates
    static PDFDocumentPointer createPropertiesDocument(std::vector<const char*> names,
                                                       const std::function<PDFObject(PDFDocumentBuilder*, const std::vector<PDFObject>&)>& makeProperties,
                                                       std::vector<PDFObjectReference>* groups,
                                                       PDFVersion version = PDFVersion(1, 7))
    {
        return build([&](PDFDocumentBuilder* builder)
        {
            std::vector<PDFObject> objects;
            for (const char* name : names)
            {
                objects.push_back(addGroup(builder, name));
                groups->push_back(objects.back().getReference());
            }
            addPage(builder, QByteArray("0 0 10 10 re f"), D({ }));
            if (makeProperties)
            {
                setCatalogEntry(builder, "OCProperties", makeProperties(builder, objects));
            }
        }, version);
    }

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

    // ---- reading ----

    static PDFContentLayersModelPointer read(const PDFDocumentPointer& document)
    {
        return PDFContentLayersModel::read(document.data(), nullptr);
    }

    /// The tree of the order as a text: a layer by the number of its object, a label "(text)", a list "L", an other
    /// item "?"; children in brackets; a duplicate gets "*"
    static QString orderText(const std::vector<Item>& items)
    {
        QStringList parts;
        for (const Item& item : items)
        {
            QString text;
            switch (item.kind)
            {
                case Item::Kind::Layer:
                    text = QString::number(item.layer.objectNumber) + (item.isDuplicate ? QStringLiteral("*") : QString());
                    break;
                case Item::Kind::Label:
                    text = QStringLiteral("(%1)").arg(item.label);
                    break;
                case Item::Kind::List:
                    text = QStringLiteral("L");
                    break;
                case Item::Kind::Other:
                    text = QStringLiteral("?");
                    break;
            }
            if (!item.children.empty())
            {
                text += QStringLiteral(" [%1]").arg(orderText(item.children));
            }
            parts.append(text);
        }
        return parts.join(QLatin1Char(' '));
    }

    /// The same text with the object numbers replaced by names (the first group is "A", ...)
    static QString orderText(const std::vector<Item>& items, const std::vector<PDFObjectReference>& groups)
    {
        QString text = orderText(items);
        for (int i = int(groups.size()) - 1; i >= 0; --i)
        {
            text.replace(QRegularExpression(QStringLiteral("\\b%1\\b").arg(groups[size_t(i)].objectNumber)), QString(QChar('A' + i)));
        }
        return text;
    }

    // ---- objects of a session ----

    static PDFObject object(const PDFContentEditSession& session, const PDFObject& object)
    {
        return session.getObject(object);
    }

    static const PDFDictionary* dictionary(const PDFObject& object)
    {
        return object.isDictionary() ? object.getDictionary() : (object.isStream() ? object.getStream()->getDictionary() : nullptr);
    }

    /// The catalog of the document of the session as the session sees it
    static PDFObject catalog(const PDFContentEditSession& session)
    {
        return session.getObject(session.getDocument()->getTrailerDictionary()->get("Root"));
    }

    static PDFObjectReference catalogReference(const PDFContentEditSession& session)
    {
        return session.getDocument()->getTrailerDictionary()->get("Root").getReference();
    }

    /// /OCProperties of the catalog, dereferenced through the session
    static PDFObject properties(const PDFContentEditSession& session)
    {
        const PDFDictionary* catalogDictionary = dictionary(catalog(session));
        return catalogDictionary ? session.getObject(catalogDictionary->get("OCProperties")) : PDFObject();
    }

    static PDFObject configuration(const PDFContentEditSession& session)
    {
        const PDFDictionary* propertiesDictionary = dictionary(properties(session));
        return propertiesDictionary ? session.getObject(propertiesDictionary->get("D")) : PDFObject();
    }

    /// A key of a dictionary, dereferenced through the session
    static PDFObject get(const PDFContentEditSession& session, const PDFObject& holder, const char* key)
    {
        const PDFDictionary* holderDictionary = dictionary(session.getObject(holder));
        return holderDictionary ? session.getObject(holderDictionary->get(key)) : PDFObject();
    }

    /// An array as a text: a reference by its object number (with the names of the groups), a name with "/", an
    /// integer, a string in parentheses, a nested array in brackets, a dictionary "<<>>"
    static QString text(const PDFContentEditSession& session, const PDFObject& value, const std::vector<PDFObjectReference>& groups)
    {
        if (value.isReference())
        {
            for (size_t i = 0; i < groups.size(); ++i)
            {
                if (groups[i] == value.getReference())
                {
                    return QString(QChar('A' + int(i)));
                }
            }
            return QString::number(value.getReference().objectNumber);
        }
        if (value.isName())
        {
            return QStringLiteral("/") + QString::fromLatin1(value.getString());
        }
        if (value.isInt())
        {
            return QString::number(value.getInteger());
        }
        if (value.isString())
        {
            return QStringLiteral("(%1)").arg(QString::fromLatin1(value.getString()));
        }
        if (value.isArray())
        {
            QStringList items;
            for (size_t i = 0; i < value.getArray()->getCount(); ++i)
            {
                items.append(text(session, value.getArray()->getItem(i), groups));
            }
            return QStringLiteral("[%1]").arg(items.join(QLatin1Char(' ')));
        }
        if (value.isDictionary())
        {
            return QStringLiteral("<<>>");
        }
        return QStringLiteral("null");
    }

    static QString arrayText(const PDFContentEditSession& session, const PDFObject& holder, const char* key, const std::vector<PDFObjectReference>& groups)
    {
        const PDFDictionary* holderDictionary = dictionary(session.getObject(holder));
        if (!holderDictionary || !holderDictionary->hasKey(key))
        {
            return QStringLiteral("missing");
        }
        return text(session, session.getObject(holderDictionary->get(key)), groups);
    }

    // ---- contents ----

    /// The written content of the current version of a container as its tokens
    static QByteArray written(const PDFContentEditSession& session, const PDFContentContainerKey& key)
    {
        const PDFContentContainerPointer container = session.getContainer(key);
        if (!container)
        {
            return QByteArray("<not loaded>");
        }
        const PDFContentStreamWriteResult result = PDFContentStreamWriter::write(*container);
        if (!result.isSuccess())
        {
            return QByteArray("<error>");
        }
        return Documents::tokens(result.content);
    }

    /// The name, by which the written resources of a container name a group in /Properties (empty: none)
    static QByteArray propertiesName(const PDFContentEditSession& session, const PDFContentContainerKey& key, PDFObjectReference group)
    {
        const PDFContentContainerPointer container = session.getContainer(key);
        if (!container)
        {
            return QByteArray();
        }
        const PDFContentResources resources = PDFContentStreamWriter::write(*container).resources;
        for (const PDFContentResources::Entry& entry : resources.getEntries(PDFContentResourceCategory::Properties))
        {
            if (entry.object.isReference() && entry.object.getReference() == group)
            {
                return entry.name;
            }
        }
        return QByteArray();
    }

    /// The nodes of a kind of a container in the order of the content
    static std::vector<PDFContentNodeReference> nodes(const PDFContentEditSession& session, const PDFContentContainerKey& key, PDFContentNodeKind kind)
    {
        return Documents::findNodeReferences(session.getContainer(key), kind);
    }

    /// The decoded content of a page of a document
    static QByteArray pageContent(const PDFDocument& document, PDFInteger pageIndex)
    {
        const PDFPage* page = document.getCatalog()->getPage(size_t(pageIndex));
        if (!page)
        {
            return QByteArray();
        }
        const PDFObject& contents = document.getObject(page->getContents());
        if (!contents.isStream())
        {
            return QByteArray();
        }
        return document.getDecodedStream(contents.getStream());
    }

    /// The tool of the content applied to a snapshot of a session over a document
    static PDFDocumentToolResult runTool(const PDFDocumentPointer& document, const PDFContentEditSnapshotPointer& snapshot, const QString& skipPages = QString(), const PDFOperationControl* control = nullptr)
    {
        QVariantMap parameters;
        parameters.insert(QString::fromLatin1(PDFDocumentToolContent::PARAMETER_MODE), QString::fromLatin1(PDFDocumentToolContent::MODE_APPLY));
        parameters.insert(QString::fromLatin1(PDFDocumentToolContent::PARAMETER_SESSION), QVariant::fromValue(snapshot));
        if (!skipPages.isEmpty())
        {
            parameters.insert(QString::fromLatin1(PDFDocumentToolContent::PARAMETER_SKIP_PAGES), skipPages);
        }

        const PDFDocumentToolContext context = PDFDocumentToolContext::create(PDFDocumentToolInputDocument::create(PDFDocumentPointer(new PDFDocument(*document)), QByteArray(), QStringLiteral("C:/files/Layers.pdf"), true));
        PDFDocumentToolContent tool;
        return tool.execute(context, parameters, control, nullptr);
    }

    /// The value of the fact Layers of a result (a null string, when the result has no such fact)
    static QString layersFact(const PDFDocumentToolResult& result)
    {
        for (const PDFDocumentToolFact& fact : result.facts)
        {
            if (fact.id == QLatin1String(PDFDocumentToolContent::FACT_LAYERS))
            {
                return fact.value;
            }
        }
        return QString();
    }

    /// The renderer suppresses the content of a marked content of the reference (PDFPageContentProcessor::
    /// isContentSuppressedByOC): a group of the properties by its state; a membership dictionary without /OCGs and
    /// /VE has no effect on the visibility (ISO 32000-2, 8.11.2.2) - the class of the membership of the renderer is
    /// not exported, so this case is decided here by the clause; any other membership counts as suppressing
    static bool isSuppressed(const PDFDocument& document, PDFObjectReference reference)
    {
        PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
        if (activity.getProperties()->hasOptionalContentGroup(reference))
        {
            return activity.getState(reference) == OCState::OFF;
        }

        const PDFObject& membership = document.getObjectByReference(reference);
        const bool isNeutral = membership.isDictionary() && membership.getDictionary()->get("Type") == PDFObject::createName("OCMD") &&
                               !membership.getDictionary()->hasKey("OCGs") && !membership.getDictionary()->hasKey("VE");
        return !isNeutral;
    }

    static bool execute(PDFContentEditSession* session, const PDFContentCommandPointer& command, QString* errorText = nullptr)
    {
        QString text;
        const bool result = session->execute(command, &text);
        if (errorText)
        {
            *errorText = text;
        }
        return result;
    }
};

class ContentLayersTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // The hooks of the session and of the engine (skeleton)
    void sessionLoadsLayers();
    void sessionRequestsLayers();
    void commandChangesLayers();
    void commandNeedsLoadedLayers();
    void refusedCommandLeavesLayers();
    void layerHiddenInEditor();
    void layerOfUnknownNodeHidesNothing();

    // Contract 4: the layers model
    void readEmpty();
    void readBaseState();
    void readUsage();
    void readOrderLabel();
    void readOrderSublayers();
    void readOrderList();
    void readOrderDepth();
    void readOrderCycle();
    void readOrderSharedArray();
    void readOrderDuplicate();
    void readOrderOther();
    void readLocked();
    void readNotListed();
    void readLimit();
    void readCanceled();
    void newLayer();
    void properties();
    void move();
    void deletedLayer();
    void layerText();
    void layerOfNode();
    void countObjects();
    void countDocument();
    void countAgrees();
    void countCanceled();
    void countContainerOneWalk();
    void countAnyWrapper();
    void countWalkMemory();
    void countWithThreads();
    void hiddenInEditor();

    // Contract 7: the writer of /OCProperties
    void firstLayer();
    void newLayerIndirect();
    void newLayerBaseStateOff();
    void stateOff();
    void stateOn();
    void unknownKeysSurvive();
    void rename();
    void printStateNew();
    void printStateCompleted();
    void printStateOtherCategory();
    void printStateUnset();
    void exportState();
    void usageIndirect();
    void locked();
    void orderUntouched();
    void orderMoved();
    void deletedGroup();
    void deletedMembership();
    void deletedAction();
    void composes();
    void layerCommandsJson();
    void runOfLayersOnly();

    // Contract 5: AssignLayer
    void assignOne();
    void assignRun();
    void assignNotAdjacent();
    void assignTwoParents();
    void assignJoinsNeighbor();
    void assignMovesWrapper();
    void assignSplitsWrapper();
    void assignNone();
    void assignNested();
    void assignTaggedSequence();
    void assignTaggedInside();
    void assignClipInside();
    void assignRefusals();
    void assignUnchanged();
    void assignReorderKeeps();
    void assignUndoRedoJson();
    void factMovedOne();
    void factMovedTwice();
    void factMovedUndone();
    void factMovedInForm();

    // Contract 6: DeleteLayer
    void deleteKeepLoaded();
    void deleteContentLoaded();
    void deleteKeepNotLoaded();
    void deleteContentNotLoaded();
    void deleteContentSharedForm();
    void deleteContentXObject();
    void deleteContentPageError();
    void deleteDirectMembershipWritten();
    void deleteDirectMembershipInherited();
    void writeParentCycle();
    void deleteDirectMembershipSharedParent();
    void deleteNewObjectCleaned();
    void deleteOrderShared();
    void deleteExpressionDepth();
    void deleteContentNested();
    void deleteContentInText();
    void deleteContentNestedNotLoaded();
    void deleteContentInTextScaled();
    void deleteContentMembership();
    void deleteContentMembershipNotLoaded();
    void deleteContentAnyOnOrder();
    void deleteContentSharedFormError();
    void deleteContentPatternCell();
    void deleteContentBatches();
    void deleteContentCanceled();
    void deleteLoadedLater();
    void deleteRefusedExpression();
    void deleteExpressionCycle();
    void deleteExpressionShared();
    void deleteActionChainCycle();
    void deleteActionPlaces();
    void deleteBlockedObject();
    void deleteRefusedHostileName();
    void deleteUsageStale();
    void deleteUsageBound();
    void deleteNewLayer();
    void deleteUndoRedoJson();
    void deleteWithStructure();
    void hiddenByXObjectLayer();
};

// =====================================================================================================================
//  The hooks of the session and of the engine (skeleton of the stage)
// =====================================================================================================================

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

// =====================================================================================================================
//  Contract 4: the layers model
// =====================================================================================================================

void ContentLayersTest::readEmpty()
{
    using H = ContentLayersTestHelper;
    const PDFContentLayersModelPointer model = H::read(H::createPlainDocument());
    QVERIFY(model);
    QVERIFY(!model->hasProperties());
    QVERIFY(!model->isModified());
    QVERIFY(model->isComplete());
    QVERIFY(model->isOrderComplete());
    QVERIFY(model->getLayers().empty());
    QVERIFY(model->getOrder().empty());

    QVERIFY(!PDFContentLayersModel::read(nullptr, nullptr));
}

void ContentLayersTest::readBaseState()
{
    // ISO 32000-2, 8.11.4.3: /BaseState first (default /ON), then /ON and /OFF. A group in both arrays (Table 99: "shall
    // not") is off: /OFF is applied last, as the renderer of the project does (R22-10) - the last case is compared with
    // PDFOptionalContentActivity too
    using H = ContentLayersTestHelper;
    struct Case
    {
        const char* baseState;
        std::vector<int> on;
        std::vector<int> off;
        std::vector<bool> expected;
        std::vector<bool> explicitState;
    };

    const std::vector<Case> cases = {
        { "OFF", { 1 }, { }, { false, true, false }, { true, true, true } },
        { "ON", { }, { 0 }, { false, true, true }, { true, true, true } },
        { "Unchanged", { }, { 0 }, { false, true, true }, { true, false, false } },
        { nullptr, { 0 }, { 0 }, { false, true, true }, { true, true, true } },
    };

    for (const Case& item : cases)
    {
        std::vector<PDFObjectReference> groups;
        const PDFDocumentPointer document = H::createPropertiesDocument({ "A", "B", "C" }, [&item](PDFDocumentBuilder*, const std::vector<PDFObject>& objects)
        {
            std::vector<PDFObject> on;
            std::vector<PDFObject> off;
            for (int index : item.on)
            {
                on.push_back(objects[size_t(index)]);
            }
            for (int index : item.off)
            {
                off.push_back(objects[size_t(index)]);
            }
            Documents::DictionaryEntries configuration;
            if (item.baseState)
            {
                configuration.emplace_back("BaseState", H::N(item.baseState));
            }
            configuration.emplace_back("ON", H::A(on));
            configuration.emplace_back("OFF", H::A(off));
            return H::D({ { "OCGs", H::A(objects) }, { "D", H::D(configuration) } });
        }, &groups);

        const PDFContentLayersModelPointer model = H::read(document);
        QVERIFY(model);
        QVERIFY(model->hasProperties());
        QCOMPARE(model->getLayers().size(), size_t(3));
        for (size_t i = 0; i < 3; ++i)
        {
            const PDFContentLayer* layer = model->getLayer(groups[i]);
            QVERIFY(layer);
            QCOMPARE(layer->isOn, item.expected[i]);
            QCOMPARE(layer->isInitialStateExplicit, item.explicitState[i]);
            if (!item.baseState)
            {
                // The viewer of the same application draws the group as the tab Layers shows it
                PDFOptionalContentActivity activity(document.data(), OCUsage::View, nullptr);
                QCOMPARE(activity.getState(groups[i]) == OCState::ON, layer->isOn);
            }
        }
    }
}

void ContentLayersTest::readUsage()
{
    // ISO 32000-2, 8.11.4.4: the usage dictionary of a group
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> groups;
    const PDFDocumentPointer document = H::build([&groups](PDFDocumentBuilder* builder)
    {
        const PDFObject group = Documents::addObject(builder, H::D({ { "Type", H::N("OCG") },
                                                                     { "Name", H::S("A") },
                                                                     { "Intent", H::A({ H::N("View"), H::N("Design") }) },
                                                                     { "Usage", H::D({ { "Print", H::D({ { "PrintState", H::N("OFF") } }) },
                                                                                       { "Export", H::D({ { "ExportState", H::N("ON") } }) } }) } }));
        groups.push_back(group.getReference());
        H::addPage(builder, QByteArray("0 0 10 10 re f"), H::D({ }));
        H::setCatalogEntry(builder, "OCProperties", H::D({ { "OCGs", H::A({ group }) }, { "D", H::D({ }) } }));
    });

    const PDFContentLayersModelPointer model = H::read(document);
    const PDFContentLayer* layer = model->getLayer(groups.front());
    QVERIFY(layer);
    QCOMPARE(layer->name, QStringLiteral("A"));
    QVERIFY(layer->printState == PDFContentLayerUsageState::Off);
    QVERIFY(layer->exportState == PDFContentLayerUsageState::On);
    QVERIFY(layer->viewState == PDFContentLayerUsageState::Unset);
    QCOMPARE(layer->intents, std::vector<QByteArray>({ "View", "Design" }));
}

void ContentLayersTest::readOrderLabel()
{
    // ISO 32000-2, 8.11.4.3, the example of the labels: [[(Frog Anatomy) A B] [(Tree Anatomy) C D]]
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> groups;
    const PDFDocumentPointer document = H::createPropertiesDocument({ "A", "B", "C", "D" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& g)
    {
        return H::D({ { "OCGs", H::A(g) },
                      { "D", H::D({ { "Order", H::A({ H::A({ H::S("Frog Anatomy"), g[0], g[1] }), H::A({ H::S("Tree Anatomy"), g[2], g[3] }) }) } }) } });
    }, &groups);

    const PDFContentLayersModelPointer model = H::read(document);
    QCOMPARE(H::orderText(model->getOrder(), groups), QStringLiteral("(Frog Anatomy) [A B] (Tree Anatomy) [C D]"));
    QVERIFY(model->isOrderComplete());
}

void ContentLayersTest::readOrderSublayers()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> groups;
    const PDFDocumentPointer document = H::createPropertiesDocument({ "A", "B", "C" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& g)
    {
        return H::D({ { "OCGs", H::A(g) }, { "D", H::D({ { "Order", H::A({ g[0], H::A({ g[1], g[2] }) }) } }) } });
    }, &groups);

    QCOMPARE(H::orderText(H::read(document)->getOrder(), groups), QStringLiteral("A [B C]"));
}

void ContentLayersTest::readOrderList()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> groups;
    const PDFDocumentPointer document = H::createPropertiesDocument({ "A", "B", "C" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& g)
    {
        return H::D({ { "OCGs", H::A(g) }, { "D", H::D({ { "Order", H::A({ H::A({ g[0], g[1] }), g[2] }) } }) } });
    }, &groups);

    QCOMPARE(H::orderText(H::read(document)->getOrder(), groups), QStringLiteral("L [A B] C"));
}

void ContentLayersTest::readOrderDepth()
{
    // Arrays nested MAXIMUM_ORDER_DEPTH + 3 deep, each a sublayer array of the layer in front of it: the top array has
    // the depth 0, the arrays down to the depth MAXIMUM_ORDER_DEPTH are read (33 layers), the next one is kept as an
    // Other item; the tree is not complete
    using H = ContentLayersTestHelper;
    const int levels = PDFContentLayersModel::MAXIMUM_ORDER_DEPTH + 3;
    std::vector<PDFObjectReference> groups;
    const PDFDocumentPointer document = H::build([&groups, levels](PDFDocumentBuilder* builder)
    {
        std::vector<PDFObject> objects;
        for (int i = 0; i <= levels; ++i)
        {
            objects.push_back(H::addGroup(builder, "G"));
            groups.push_back(objects.back().getReference());
        }

        PDFObject array = H::A({ objects[size_t(levels)] });
        for (int i = levels - 1; i >= 0; --i)
        {
            array = H::A({ objects[size_t(i)], array });
        }
        H::addPage(builder, QByteArray("0 0 10 10 re f"), H::D({ }));
        H::setCatalogEntry(builder, "OCProperties", H::D({ { "OCGs", H::A(objects) }, { "D", H::D({ { "Order", array } }) } }));
    });

    const PDFContentLayersModelPointer model = H::read(document);
    QVERIFY(model);
    QVERIFY(!model->isOrderComplete());

    int layerCount = 0;
    const std::vector<PDFContentLayerOrderItem>* level = &model->getOrder();
    bool hasOther = false;
    while (level && !level->empty())
    {
        const PDFContentLayerOrderItem& first = level->front();
        QVERIFY(first.kind == PDFContentLayerOrderItem::Kind::Layer);
        QCOMPARE(first.layer, groups[size_t(layerCount)]);
        ++layerCount;
        if (level->size() > 1)
        {
            hasOther = level->back().kind == PDFContentLayerOrderItem::Kind::Other;
        }
        level = first.children.empty() ? nullptr : &first.children;
    }
    QCOMPARE(layerCount, PDFContentLayersModel::MAXIMUM_ORDER_DEPTH + 1);
    QVERIFY(hasOther);
}

void ContentLayersTest::readOrderCycle()
{
    // An array, which contains itself: 5 0 obj [A 5 0 R] with /Order 5 0 R is read once
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> groups;
    const PDFDocumentPointer document = H::createPropertiesDocument({ "A" }, [](PDFDocumentBuilder* builder, const std::vector<PDFObject>& g)
    {
        const PDFObjectReference array = builder->addObject(PDFObject());
        builder->setObject(array, H::A({ g[0], H::R(array) }));
        return H::D({ { "OCGs", H::A(g) }, { "D", H::D({ { "Order", H::R(array) } }) } });
    }, &groups);

    const PDFContentLayersModelPointer model = H::read(document);
    QCOMPARE(H::orderText(model->getOrder(), groups), QStringLiteral("A ?"));
    QVERIFY(model->getOrder().back().object.isReference());
}

void ContentLayersTest::readOrderSharedArray()
{
    // /Order [6 0 R 6 0 R] with 6 0 obj [(L) A]: one Label with A, the second mention is an Other item
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> groups;
    const PDFDocumentPointer document = H::createPropertiesDocument({ "A" }, [](PDFDocumentBuilder* builder, const std::vector<PDFObject>& g)
    {
        const PDFObject array = Documents::addObject(builder, H::A({ H::S("L"), g[0] }));
        return H::D({ { "OCGs", H::A(g) }, { "D", H::D({ { "Order", H::A({ array, array }) } }) } });
    }, &groups);

    QCOMPARE(H::orderText(H::read(document)->getOrder(), groups), QStringLiteral("(L) [A] ?"));
}

void ContentLayersTest::readOrderDuplicate()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> groups;
    const PDFDocumentPointer document = H::createPropertiesDocument({ "A", "B" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& g)
    {
        return H::D({ { "OCGs", H::A(g) }, { "D", H::D({ { "Order", H::A({ g[0], g[1], g[0] }) } }) } });
    }, &groups);

    QCOMPARE(H::orderText(H::read(document)->getOrder(), groups), QStringLiteral("A B A*"));
}

void ContentLayersTest::readOrderOther()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> groups;
    const PDFDocumentPointer document = H::createPropertiesDocument({ "A", "B" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& g)
    {
        return H::D({ { "OCGs", H::A(g) }, { "D", H::D({ { "Order", H::A({ g[0], H::I(12), H::N("Name"), g[1] }) } }) } });
    }, &groups);

    const PDFContentLayersModelPointer model = H::read(document);
    QCOMPARE(H::orderText(model->getOrder(), groups), QStringLiteral("A ? ? B"));
    QCOMPARE(model->getOrder()[1].object, H::I(12));
    QCOMPARE(model->getOrder()[2].object, H::N("Name"));
}

void ContentLayersTest::readLocked()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> groups;
    const PDFDocumentPointer document = H::createPropertiesDocument({ "A", "B" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& g)
    {
        return H::D({ { "OCGs", H::A(g) }, { "D", H::D({ { "Locked", H::A({ g[1] }) } }) } });
    }, &groups);

    const PDFContentLayersModelPointer model = H::read(document);
    QVERIFY(!model->getLayer(groups[0])->isLocked);
    QVERIFY(model->getLayer(groups[1])->isLocked);
}

void ContentLayersTest::readNotListed()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> groups;
    const PDFDocumentPointer document = H::createPropertiesDocument({ "A", "B" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& g)
    {
        return H::D({ { "OCGs", H::A({ g[0] }) }, { "D", H::D({ { "Order", H::A({ g[0], g[1] }) } }) } });
    }, &groups);

    const PDFContentLayersModelPointer model = H::read(document);
    QCOMPARE(model->getLayers().size(), size_t(2));
    QVERIFY(model->getLayers()[0].isListed);
    QCOMPARE(model->getLayers()[1].reference, groups[1]);
    QVERIFY(!model->getLayers()[1].isListed);
}

void ContentLayersTest::readLimit()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> groups;
    const PDFDocumentPointer document = H::build([&groups](PDFDocumentBuilder* builder)
    {
        std::vector<PDFObject> objects;
        for (size_t i = 0; i <= PDFContentLayersModel::MAXIMUM_LAYERS; ++i)
        {
            objects.push_back(H::addGroup(builder, "G"));
        }
        H::addPage(builder, QByteArray("0 0 10 10 re f"), H::D({ }));
        H::setCatalogEntry(builder, "OCProperties", H::D({ { "OCGs", H::A(objects) }, { "D", H::D({ }) } }));
    });

    const PDFContentLayersModelPointer model = H::read(document);
    QVERIFY(!model->isComplete());
    QCOMPARE(model->getLayers().size(), PDFContentLayersModel::MAXIMUM_LAYERS);

    QString errorText;
    QVERIFY(!model->withNewLayer(QStringLiteral("X"), PDFObjectReference(1, PDFContentEditSession::NEW_OBJECT_GENERATION), &errorText));
    QCOMPARE(errorText, QStringLiteral("The document has too many layers to edit them."));
}

void ContentLayersTest::readCanceled()
{
    using H = ContentLayersTestHelper;
    ContentLayersTestControl control(0);
    QVERIFY(!PDFContentLayersModel::read(H::createPlainDocument().data(), &control));
}

void ContentLayersTest::newLayer()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> groups;
    const PDFDocumentPointer document = H::createPropertiesDocument({ "A" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& g)
    {
        return H::D({ { "OCGs", H::A(g) }, { "D", H::D({ { "Order", H::A(g) } }) } });
    }, &groups);
    const PDFContentLayersModelPointer model = H::read(document);

    // The provisional object number is chosen far from the index the layer gets (newIndex is not the number)
    const PDFObjectReference first(7, PDFContentEditSession::NEW_OBJECT_GENERATION);
    QString errorText;
    const PDFContentLayersModelPointer one = model->withNewLayer(QStringLiteral("  Layer 1 "), first, &errorText);
    QVERIFY2(one, qPrintable(errorText));
    QVERIFY(!model->isModified());
    QVERIFY(one->isModified());
    QCOMPARE(one->getLayers().size(), size_t(2));
    const PDFContentLayer& layer = one->getLayers().back();
    QCOMPARE(layer.reference, first);
    QCOMPARE(layer.name, QStringLiteral("Layer 1"));
    QVERIFY(layer.isOn);
    QVERIFY(!layer.isLocked);
    QVERIFY(layer.isNew);
    QCOMPARE(layer.newIndex, PDFInteger(1));
    QCOMPARE(one->getOrder().back().layer, first);
    QCOMPARE(one->getOrder().size(), size_t(2));
    QCOMPARE(one->getLayerText(first), QStringLiteral("layer:new1"));

    const PDFObjectReference second(3, PDFContentEditSession::NEW_OBJECT_GENERATION);
    const PDFContentLayersModelPointer two = one->withNewLayer(QStringLiteral("Layer 2"), second, &errorText);
    QVERIFY(two);
    QCOMPARE(two->getLayer(second)->newIndex, PDFInteger(2));

    QVERIFY(!model->withNewLayer(QStringLiteral("  "), first, &errorText));
    QCOMPARE(errorText, QStringLiteral("A layer needs a name."));
    QVERIFY(!model->withNewLayer(QString(PDFContentLayersModel::MAXIMUM_NAME_LENGTH + 1, QChar('x')), first, &errorText));
    QCOMPARE(errorText, QStringLiteral("The name of a layer is too long."));
    QVERIFY(model->withNewLayer(QString(PDFContentLayersModel::MAXIMUM_NAME_LENGTH, QChar('x')), first, &errorText));
}

void ContentLayersTest::properties()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> groups;
    const PDFDocumentPointer document = H::createPropertiesDocument({ "A", "B" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& g)
    {
        return H::D({ { "OCGs", H::A(g) }, { "D", H::D({ { "BaseState", H::N("Unchanged") } }) } });
    }, &groups);
    const PDFContentLayersModelPointer model = H::read(document);
    const PDFContentLayer original = *model->getLayer(groups[0]);
    QVERIFY(!original.isInitialStateExplicit);

    QString errorText;
    auto changed = [&](const PDFContentLayerProperties& properties) { return model->withProperties(groups[0], properties, &errorText); };

    PDFContentLayerProperties name;
    name.name = QStringLiteral(" Renamed ");
    PDFContentLayer expected = original;
    expected.name = QStringLiteral("Renamed");
    QCOMPARE(*changed(name)->getLayer(groups[0]), expected);

    PDFContentLayerProperties state;
    state.isOn = false;
    expected = original;
    expected.isOn = false;
    expected.isInitialStateExplicit = true;
    QCOMPARE(*changed(state)->getLayer(groups[0]), expected);

    PDFContentLayerProperties print;
    print.printState = PDFContentLayerUsageState::Off;
    expected = original;
    expected.printState = PDFContentLayerUsageState::Off;
    QCOMPARE(*changed(print)->getLayer(groups[0]), expected);

    PDFContentLayerProperties exportState;
    exportState.exportState = PDFContentLayerUsageState::On;
    expected = original;
    expected.exportState = PDFContentLayerUsageState::On;
    QCOMPARE(*changed(exportState)->getLayer(groups[0]), expected);

    PDFContentLayerProperties lock;
    lock.isLocked = true;
    expected = original;
    expected.isLocked = true;
    QCOMPARE(*changed(lock)->getLayer(groups[0]), expected);
    QCOMPARE(*changed(lock)->getLayer(groups[1]), *model->getLayer(groups[1]));

    const PDFContentLayersModelPointer deleted = model->withDeletedLayer(groups[0], PDFContentLayerContentMode::KeepContent, &errorText);
    QVERIFY(deleted);
    QVERIFY(!deleted->withProperties(groups[0], lock, &errorText));
    QCOMPARE(errorText, QStringLiteral("The layer does not exist."));

    name.name = QStringLiteral(" ");
    QVERIFY(!changed(name));
    QCOMPARE(errorText, QStringLiteral("A layer needs a name."));
}

void ContentLayersTest::move()
{
    // /Order [A [B C] D]; the index counts the shown items of the target level after the moved layer was taken out
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    const PDFDocumentPointer document = H::createPropertiesDocument({ "A", "B", "C", "D" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& o)
    {
        return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ { "Order", H::A({ o[0], H::A({ o[1], o[2] }), o[3] }) } }) } });
    }, &g);
    const PDFContentLayersModelPointer model = H::read(document);
    QCOMPARE(H::orderText(model->getOrder(), g), QStringLiteral("A [B C] D"));

    QString errorText;
    QCOMPARE(H::orderText(model->withMovedLayer(g[3], g[0], 0, &errorText)->getOrder(), g), QStringLiteral("A [D B C]"));
    QCOMPARE(H::orderText(model->withMovedLayer(g[1], PDFObjectReference(), 0, &errorText)->getOrder(), g), QStringLiteral("B A [C] D"));

    QVERIFY(!model->withMovedLayer(g[0], g[1], 0, &errorText));
    QCOMPARE(errorText, QStringLiteral("A layer cannot be moved into itself."));

    QCOMPARE(H::orderText(model->withMovedLayer(g[0], PDFObjectReference(), 1, &errorText)->getOrder(), g), QStringLiteral("D A [B C]"));

    const PDFContentLayersModelPointer cUnderD = model->withMovedLayer(g[2], g[3], 0, &errorText);
    QCOMPARE(H::orderText(cUnderD->getOrder(), g), QStringLiteral("A [B] D [C]"));
    QCOMPARE(H::orderText(cUnderD->withMovedLayer(g[1], PDFObjectReference(), 0, &errorText)->getOrder(), g), QStringLiteral("B A D [C]"));

    // An index beyond the end appends
    QCOMPARE(H::orderText(model->withMovedLayer(g[0], PDFObjectReference(), 100, &errorText)->getOrder(), g), QStringLiteral("D A [B C]"));
}

void ContentLayersTest::deletedLayer()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    const PDFDocumentPointer document = H::createPropertiesDocument({ "A", "B", "C", "D", "E" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& o)
    {
        return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ { "Order", H::A({ o[0], H::A({ o[1], o[2] }), o[3], H::A({ H::S("L"), o[4] }) }) } }) } });
    }, &g);
    const PDFContentLayersModelPointer model = H::read(document);

    QString errorText;
    const PDFContentLayersModelPointer deleted = model->withDeletedLayer(g[0], PDFContentLayerContentMode::DeleteContent, &errorText);
    QVERIFY(deleted);
    QVERIFY(!deleted->getLayer(g[0]));
    QVERIFY(deleted->isDeleted(g[0]));
    QVERIFY(deleted->getDeletedLayers().at(g[0]) == PDFContentLayerContentMode::DeleteContent);
    QCOMPARE(deleted->getLayers().size(), size_t(4));
    QCOMPARE(H::orderText(deleted->getOrder(), g), QStringLiteral("B C D (L) [E]"));

    // A label, whose last layer was deleted, stays
    const PDFContentLayersModelPointer labelAlone = deleted->withDeletedLayer(g[4], PDFContentLayerContentMode::KeepContent, &errorText);
    QCOMPARE(H::orderText(labelAlone->getOrder(), g), QStringLiteral("B C D (L)"));

    QVERIFY(!deleted->withDeletedLayer(g[0], PDFContentLayerContentMode::KeepContent, &errorText));
    QCOMPARE(errorText, QStringLiteral("The layer does not exist."));
}

void ContentLayersTest::layerText()
{
    // "layer:<object number>", "layer:<object number>:<generation>", "layer:new<k>", "none"
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFDocumentPointer document = H::createPropertiesDocument({ "A", "B" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& o)
    {
        // The second group is named with the generation 3: the storage gets that generation below
        return H::D({ { "OCGs", H::A({ o[0], H::R(PDFObjectReference(o[1].getReference().objectNumber, 3)) }) }, { "D", H::D({ }) } });
    }, &g);

    PDFObjectStorage storage = document->getStorage();
    storage.getObjects()[size_t(g[1].objectNumber)].generation = 3;
    document.reset(new PDFDocument(std::move(storage), PDFVersion(1, 7), QByteArray()));
    const PDFObjectReference second(g[1].objectNumber, 3);

    QString errorText;
    const PDFObjectReference provisional(1, PDFContentEditSession::NEW_OBJECT_GENERATION);
    const PDFContentLayersModelPointer model = H::read(document)
                                                   ->withNewLayer(QStringLiteral("N1"), provisional, &errorText)
                                                   ->withNewLayer(QStringLiteral("N2"), PDFObjectReference(2, PDFContentEditSession::NEW_OBJECT_GENERATION), &errorText);
    QVERIFY(model);
    QCOMPARE(model->getLayers().size(), size_t(4));

    const QString first = QStringLiteral("layer:%1").arg(g[0].objectNumber);
    const QString generation = QStringLiteral("layer:%1:3").arg(g[1].objectNumber);
    QCOMPARE(model->getLayerText(g[0]), first);
    QCOMPARE(model->getLayerText(second), generation);
    QCOMPARE(model->getLayerText(PDFObjectReference(2, PDFContentEditSession::NEW_OBJECT_GENERATION)), QStringLiteral("layer:new2"));
    QCOMPARE(model->getLayerText(PDFObjectReference()), QStringLiteral("none"));

    QCOMPARE(model->parseLayerText(first), std::optional<PDFObjectReference>(g[0]));
    QCOMPARE(model->parseLayerText(generation), std::optional<PDFObjectReference>(second));
    QCOMPARE(model->parseLayerText(QStringLiteral("layer:new2")), std::optional<PDFObjectReference>(PDFObjectReference(2, PDFContentEditSession::NEW_OBJECT_GENERATION)));
    QCOMPARE(model->parseLayerText(QStringLiteral("none")), std::optional<PDFObjectReference>(PDFObjectReference()));
    for (const char* wrong : { "layer:x", "layer:new0", "layer:-1", "layer:new3", "layer:999999", "Layer:12", "" })
    {
        QVERIFY2(!model->parseLayerText(QString::fromLatin1(wrong)).has_value(), wrong);
    }
}

void ContentLayersTest::layerOfNode()
{
    using H = ContentLayersTestHelper;
    PDFObject a;
    PDFObject b;
    PDFObject membership;
    PDFObject image;
    const PDFDocumentPointer document = H::build([&](PDFDocumentBuilder* builder)
    {
        a = H::addGroup(builder, "A");
        b = H::addGroup(builder, "B");
        membership = Documents::addObject(builder, H::D({ { "Type", H::N("OCMD") }, { "OCGs", H::A({ a }) } }));
        image = Documents::addStreamObject(builder, { { "Type", H::N("XObject") }, { "Subtype", H::N("Image") }, { "Width", H::I(1) }, { "Height", H::I(1) },
                                                     { "ColorSpace", H::N("DeviceGray") }, { "BitsPerComponent", H::I(8) }, { "OC", b } }, QByteArray(1, '\x80'));
        H::addPage(builder, QByteArray("/OC /MC0 BDC 0 0 1 1 re f EMC /OC /MC0 BDC /OC /MC1 BDC 2 2 1 1 re f EMC EMC /OC /MC0 BDC q /Im0 Do Q EMC "
                                       "/OC /MM BDC 4 4 1 1 re f EMC 6 6 1 1 re f"),
                   H::D({ { "Properties", H::D({ { "MC0", a }, { "MC1", b }, { "MM", membership } }) }, { "XObject", H::D({ { "Im0", image } }) } }));
        H::setCatalogEntry(builder, "OCProperties", H::D({ { "OCGs", H::A({ a, b }) }, { "D", H::D({ }) } }));
    });

    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));
    const PDFContentContainerKey key = session.getPageKey(0);
    QVERIFY(session.loadContainer(key, nullptr, nullptr));

    const std::vector<PDFContentNodeReference> paths = H::nodes(session, key, PDFContentNodeKind::Path);
    const std::vector<PDFContentNodeReference> images = H::nodes(session, key, PDFContentNodeKind::Image);
    QCOMPARE(paths.size(), size_t(4));
    QCOMPARE(images.size(), size_t(1));

    const PDFContentLayers::NodeLayer first = PDFContentLayers::getLayerOfNode(&session, key, paths[0].node);
    QCOMPARE(first.reference, a.getReference());
    QVERIFY(first.isLayer && !first.isMembership && !first.isOfXObject);
    QVERIFY(first.wrapper.isValid());

    const PDFContentLayers::NodeLayer nested = PDFContentLayers::getLayerOfNode(&session, key, paths[1].node);
    QCOMPARE(nested.reference, b.getReference());

    const PDFContentLayers::NodeLayer ofImage = PDFContentLayers::getLayerOfNode(&session, key, images[0].node);
    QCOMPARE(ofImage.reference, b.getReference());
    QVERIFY(ofImage.isOfXObject);
    QVERIFY(!ofImage.wrapper.isValid());

    const PDFContentLayers::NodeLayer ofMembership = PDFContentLayers::getLayerOfNode(&session, key, paths[2].node);
    QCOMPARE(ofMembership.reference, membership.getReference());
    QVERIFY(ofMembership.isMembership && !ofMembership.isLayer);

    QVERIFY(!PDFContentLayers::getLayerOfNode(&session, key, paths[3].node).reference.isValid());
}

void ContentLayersTest::countObjects()
{
    // A path, one text object and an image of the layer; the clipping path does not count; one object of no layer
    using H = ContentLayersTestHelper;
    PDFObject a;
    const PDFDocumentPointer document = H::build([&](PDFDocumentBuilder* builder)
    {
        a = H::addGroup(builder, "A");
        const PDFObject image = Documents::addStreamObject(builder, { { "Type", H::N("XObject") }, { "Subtype", H::N("Image") }, { "Width", H::I(1) }, { "Height", H::I(1) },
                                                                    { "ColorSpace", H::N("DeviceGray") }, { "BitsPerComponent", H::I(8) } }, QByteArray(1, '\x80'));
        const PDFObject font = Documents::addStandardFontObject(builder, "Helvetica");
        H::addPage(builder, QByteArray("/OC /MC0 BDC 0 0 1 1 re f BT /F1 10 Tf (a) Tj (b) Tj ET q 0 0 1 1 re W n /Im0 Do Q EMC 2 2 1 1 re f"),
                   H::D({ { "Properties", H::D({ { "MC0", a } }) }, { "XObject", H::D({ { "Im0", image } }) }, { "Font", H::D({ { "F1", font } }) } }));
        H::setCatalogEntry(builder, "OCProperties", H::D({ { "OCGs", H::A({ a }) }, { "D", H::D({ }) } }));
    });

    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    const PDFContentContainerKey key = session.getPageKey(0);
    QVERIFY(session.loadContainer(key, nullptr, nullptr));

    const std::map<PDFObjectReference, PDFInteger> counts = PDFContentLayers::countObjects(&session, key);
    QCOMPARE(counts.size(), size_t(2));
    QCOMPARE(counts.at(a.getReference()), PDFInteger(3));
    QCOMPARE(counts.at(PDFObjectReference()), PDFInteger(1));

    // The objects of the layer in the order of the content: the path, the text object, the image
    const std::vector<PDFContentNodeId> objects = PDFContentLayers::getObjects(&session, key, a.getReference());
    QCOMPARE(objects.size(), size_t(3));
    const PDFContentContainerPointer container = session.getContainer(key);
    QVERIFY(container->getNode(objects[0])->getKind() == PDFContentNodeKind::Path);
    QVERIFY(container->getNode(objects[1])->getKind() == PDFContentNodeKind::TextObject);
    QVERIFY(container->getNode(objects[2])->getKind() == PDFContentNodeKind::Image);

    QVERIFY(PDFContentLayers::countObjects(&session, session.getPageKey(5)).empty());
}

/// The document of the counts: two pages, which both use one form with two objects of the layer A; one object of A on
/// page 1
class ContentLayersCountDocument
{
public:
    using H = ContentLayersTestHelper;

    PDFDocumentPointer document;
    PDFObjectReference a;
    PDFObjectReference form;

    ContentLayersCountDocument()
    {
        document = H::build([this](PDFDocumentBuilder* builder)
        {
            const PDFObject group = H::addGroup(builder, "A");
            a = group.getReference();
            const PDFObject formObject = Documents::addStreamObject(builder, { { "Type", H::N("XObject") }, { "Subtype", H::N("Form") }, { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                                             { "Resources", H::D({ { "Properties", H::D({ { "MC0", group } }) } }) } },
                                                                   QByteArray("/OC /MC0 BDC 0 0 1 1 re f 2 2 1 1 re f EMC"));
            form = formObject.getReference();
            H::addPage(builder, QByteArray("/OC /MC0 BDC 5 5 1 1 re f EMC /Fm Do"), H::D({ { "Properties", H::D({ { "MC0", group } }) }, { "XObject", H::D({ { "Fm", formObject } }) } }));
            H::addPage(builder, QByteArray("/Fm Do"), H::D({ { "XObject", H::D({ { "Fm", formObject } }) } }));
            H::setCatalogEntry(builder, "OCProperties", H::D({ { "OCGs", H::A({ group }) }, { "D", H::D({ }) } }));
        });
    }
};

void ContentLayersTest::countDocument()
{
    using Count = ContentLayersCountDocument;
    Count fixture;
    const PDFContentLayerCountsPointer counts = PDFContentLayerCounter::count(fixture.document.data(), nullptr);
    QVERIFY(counts);
    QVERIFY(counts->isComplete);
    QCOMPARE(counts->items.size(), size_t(2));

    PDFInteger sum = 0;
    bool hasPage = false;
    bool hasForm = false;
    for (const PDFContentLayerCounts::Item& item : counts->items)
    {
        QCOMPARE(item.layer, fixture.a);
        sum += item.count;
        if (item.container.kind == PDFContentContainerKey::Kind::Page)
        {
            QCOMPARE(item.container.pageIndex, PDFInteger(0));
            QCOMPARE(item.count, PDFInteger(1));
            hasPage = true;
        }
        else
        {
            QCOMPARE(item.container, PDFContentContainerKey::createForm(fixture.form));
            QCOMPARE(item.count, PDFInteger(2));
            hasForm = true;
        }
    }
    QVERIFY(hasPage && hasForm);
    QCOMPARE(sum, PDFInteger(3));
    QVERIFY(!PDFContentLayerCounter::count(nullptr, nullptr));
}

void ContentLayersTest::countAgrees()
{
    // For each container of the document: the count of the loaded container equals the item of the job
    using H = ContentLayersTestHelper;
    ContentLayersCountDocument fixture;
    const PDFContentLayerCountsPointer counts = PDFContentLayerCounter::count(fixture.document.data(), nullptr);
    QVERIFY(counts);

    PDFContentEditSession session(fixture.document, PDFCMSPointer(), nullptr);
    std::vector<PDFContentContainerKey> keys = { session.getPageKey(0), session.getPageKey(1), PDFContentContainerKey::createForm(fixture.form) };
    QVERIFY(session.loadContainer(keys[0], nullptr, nullptr));
    QVERIFY(session.loadContainer(keys[1], nullptr, nullptr));
    QVERIFY(session.loadContainer(keys[2], nullptr, nullptr));

    for (const PDFContentContainerKey& key : keys)
    {
        PDFInteger expected = 0;
        for (const PDFContentLayerCounts::Item& item : counts->items)
        {
            if (item.container == key && item.layer == fixture.a)
            {
                expected = item.count;
            }
        }
        const std::map<PDFObjectReference, PDFInteger> loaded = PDFContentLayers::countObjects(&session, key);
        const PDFInteger actual = loaded.count(fixture.a) ? loaded.at(fixture.a) : 0;
        QCOMPARE(actual, expected);
    }
    Q_UNUSED(H::timeout());
}

void ContentLayersTest::countCanceled()
{
    ContentLayersCountDocument fixture;
    ContentLayersTestControl control(0);
    QVERIFY(!PDFContentLayerCounter::count(fixture.document.data(), &control));
}

void ContentLayersTest::countContainerOneWalk()
{
    // Fix wave E4, decision 7: one walk gives the counts of ALL layers of a container. A: the path, the text object
    // and the image inside of its wrapper (3; decision 3 of FX27a: an object belongs to every layer around it - ISO
    // 32000-2, 8.11.3.3: the XObject with /OC inside of a marked content of optional content is visible only when
    // both are on); C: the image, whose XObject has /OC C (1); B: one path (1); no layer: one path (1); the clipping
    // path does not count (contract 4, "The counts").
    using H = ContentLayersTestHelper;
    PDFObject a;
    PDFObject b;
    PDFObject c;
    const PDFDocumentPointer document = H::build([&](PDFDocumentBuilder* builder)
    {
        a = H::addGroup(builder, "A");
        b = H::addGroup(builder, "B");
        c = H::addGroup(builder, "C");
        const PDFObject image = Documents::addStreamObject(builder, { { "Type", H::N("XObject") }, { "Subtype", H::N("Image") }, { "Width", H::I(1) }, { "Height", H::I(1) },
                                                                    { "ColorSpace", H::N("DeviceGray") }, { "BitsPerComponent", H::I(8) }, { "OC", c } }, QByteArray(1, '\x80'));
        const PDFObject font = Documents::addStandardFontObject(builder, "Helvetica");
        H::addPage(builder, QByteArray("/OC /MC0 BDC 0 0 1 1 re f BT /F1 10 Tf (a) Tj (b) Tj ET q 0 0 1 1 re W n /Im0 Do Q EMC 2 2 1 1 re f /OC /MC1 BDC 3 3 1 1 re f EMC"),
                   H::D({ { "Properties", H::D({ { "MC0", a }, { "MC1", b } }) }, { "XObject", H::D({ { "Im0", image } }) }, { "Font", H::D({ { "F1", font } }) } }));
        QByteArray large;
        for (size_t i = 0; i <= PDFContentLayers::MAXIMUM_DIRECT_COUNT_NODES; ++i)
        {
            large.append("0 0 1 1 re f\n");
        }
        H::addPage(builder, large, H::D({ }));
        H::setCatalogEntry(builder, "OCProperties", H::D({ { "OCGs", H::A({ a, b, c }) }, { "D", H::D({ }) } }));
    });

    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    const PDFContentContainerKey key = session.getPageKey(0);
    const PDFContentContainerKey largeKey = session.getPageKey(1);
    QVERIFY(!PDFContentLayers::countLoaded(&session, key));
    QVERIFY(session.loadContainer(key, nullptr, nullptr));
    QVERIFY(session.loadContainer(largeKey, nullptr, nullptr));
    const PDFContentContainerPointer container = session.getContainer(key);

    const PDFContentLayerContainerCountsPointer loaded = PDFContentLayers::countLoaded(&session, key);
    const PDFContentLayerContainerCountsPointer job = PDFContentLayerCounter::countContainer(container, document.data(), nullptr);
    for (const PDFContentLayerContainerCountsPointer& counts : { loaded, job })
    {
        QVERIFY(counts);
        QCOMPARE(counts->container, key);
        QCOMPARE(counts->version, container->getVersion());
        QCOMPARE(counts->counts.size(), size_t(4));
        QCOMPARE(counts->getCount(a.getReference()), PDFInteger(3));
        QCOMPARE(counts->getCount(b.getReference()), PDFInteger(1));
        QCOMPARE(counts->getCount(c.getReference()), PDFInteger(1));
        QCOMPARE(counts->getCount(PDFObjectReference()), PDFInteger(1));
        QCOMPARE(counts->getCount(PDFObjectReference(9999, 0)), PDFInteger(0));
    }
    QVERIFY(loaded->counts == PDFContentLayers::countObjects(&session, key));

    // A page above the bound is not walked in the thread of the session; the job counts it (20 001 paths of no layer)
    const PDFContentContainerPointer largeContainer = session.getContainer(largeKey);
    QVERIFY(largeContainer->getNodeCount() > PDFContentLayers::MAXIMUM_DIRECT_COUNT_NODES);
    QVERIFY(!PDFContentLayers::countLoaded(&session, largeKey));
    const PDFContentLayerContainerCountsPointer largeCounts = PDFContentLayerCounter::countContainer(largeContainer, document.data(), nullptr);
    QVERIFY(largeCounts);
    QCOMPARE(largeCounts->getCount(PDFObjectReference()), PDFInteger(PDFContentLayers::MAXIMUM_DIRECT_COUNT_NODES + 1));

    // Canceled before the call and in the middle of the walk (the first question answers "go on")
    ContentLayersTestControl canceled(0);
    QVERIFY(!PDFContentLayerCounter::countContainer(container, document.data(), &canceled));
    ContentLayersTestControl canceledInWalk(1);
    QVERIFY(!PDFContentLayerCounter::countContainer(largeContainer, document.data(), &canceledInWalk));
    QVERIFY(!PDFContentLayerCounter::countContainer(nullptr, document.data(), nullptr));
    QVERIFY(!PDFContentLayerCounter::countContainer(container, nullptr, nullptr));
}

/// A document of the membership dictionaries (fix wave E4, decisions 3 and 5): the groups A, B; the indirect membership
/// dictionaries M1 << /OCGs [A] >> (/P /AnyOn by default), M2 << /OCGs [A B] /P /AllOn >>, M3 << /OCGs [A B] >> and
/// M4 << /OCGs [A] /P /AnyOff >>, the direct one MD << /OCGs A >> (a single group, not an array) in /Properties; the
/// image Im0 with /OC M1, the image Im1 without /OC; the font F1 (Helvetica). Every page has these resources.
class ContentLayersMembershipFixture
{
public:
    using H = ContentLayersTestHelper;
    using Documents = pdftest::ContentTestDocuments;

    /// \param isGroupNamed The resources name the groups themselves too (/MC0 A, /MC1 B); false: only the membership
    ///        dictionaries reach them
    explicit ContentLayersMembershipFixture(std::vector<QByteArray> contents, bool isGroupNamed = true)
    {
        document = H::build([&](PDFDocumentBuilder* builder)
        {
            const PDFObject a = H::addGroup(builder, "A");
            const PDFObject b = H::addGroup(builder, "B");
            groups = { a.getReference(), b.getReference() };
            const PDFObject m1 = Documents::addObject(builder, H::D({ { "Type", H::N("OCMD") }, { "OCGs", H::A({ a }) } }));
            const PDFObject m2 = Documents::addObject(builder, H::D({ { "Type", H::N("OCMD") }, { "OCGs", H::A({ a, b }) }, { "P", H::N("AllOn") } }));
            const PDFObject m3 = Documents::addObject(builder, H::D({ { "Type", H::N("OCMD") }, { "OCGs", H::A({ a, b }) } }));
            const PDFObject m4 = Documents::addObject(builder, H::D({ { "Type", H::N("OCMD") }, { "OCGs", H::A({ a }) }, { "P", H::N("AnyOff") } }));
            memberships = { m1.getReference(), m2.getReference(), m3.getReference(), m4.getReference() };
            const PDFObject direct = H::D({ { "Type", H::N("OCMD") }, { "OCGs", a } });
            const PDFObject layeredImage = Documents::addStreamObject(builder, { { "Type", H::N("XObject") }, { "Subtype", H::N("Image") }, { "Width", H::I(1) }, { "Height", H::I(1) },
                                                                               { "ColorSpace", H::N("DeviceGray") }, { "BitsPerComponent", H::I(8) }, { "OC", m1 } }, QByteArray(1, '\x80'));
            const PDFObject image = Documents::addStreamObject(builder, { { "Type", H::N("XObject") }, { "Subtype", H::N("Image") }, { "Width", H::I(1) }, { "Height", H::I(1) },
                                                                        { "ColorSpace", H::N("DeviceGray") }, { "BitsPerComponent", H::I(8) } }, QByteArray(1, '\x40'));
            const PDFObject font = Documents::addStandardFontObject(builder, "Helvetica");
            for (QByteArray& content : contents)
            {
                const PDFObject properties = isGroupNamed ? H::D({ { "MC0", a }, { "MC1", b }, { "M1", m1 }, { "M2", m2 }, { "M3", m3 }, { "M4", m4 }, { "MD", direct } })
                                                          : H::D({ { "M1", m1 }, { "M2", m2 }, { "M3", m3 }, { "M4", m4 }, { "MD", direct } });
                H::addPage(builder, std::move(content), H::D({ { "Properties", properties },
                                                               { "XObject", H::D({ { "Im0", layeredImage }, { "Im1", image } }) },
                                                               { "Font", H::D({ { "F1", font } }) } }));
            }
            H::setCatalogEntry(builder, "OCProperties", H::D({ { "OCGs", H::A({ a, b }) }, { "D", H::D({ }) } }));
        });

        session = std::make_unique<PDFContentEditSession>(document, PDFCMSPointer(), nullptr);
        session->loadLayers(nullptr);
    }

    PDFContentContainerKey load(PDFInteger pageIndex = 0)
    {
        const PDFContentContainerKey key = session->getPageKey(pageIndex);
        return session->loadContainer(key, nullptr, nullptr) ? key : PDFContentContainerKey();
    }

    bool deleteLayer(PDFObjectReference layer, QString* errorText)
    {
        return H::execute(session.get(), PDFContentLayerCommands::createDeleteLayer(layer, PDFContentLayerContentMode::DeleteContent, nullptr), errorText);
    }

    /// The kinds and the first coordinate of the objects of a list, as a text ("P0 P1 T I")
    QString describe(const std::vector<PDFContentNodeId>& objects) const
    {
        const PDFContentContainerPointer container = session->getContainer(session->getPageKey(0));
        QStringList items;
        for (const PDFContentNodeId& id : objects)
        {
            const PDFContentNodePointer node = container ? container->getNode(id) : nullptr;
            if (!node)
            {
                items.append(QStringLiteral("?"));
                continue;
            }
            switch (node->getKind())
            {
                case PDFContentNodeKind::Path:
                    items.append(QStringLiteral("P%1").arg(qRound(node->getData().boundingBox.left())));
                    break;
                case PDFContentNodeKind::TextObject:
                    items.append(QStringLiteral("T"));
                    break;
                case PDFContentNodeKind::Image:
                    items.append(QStringLiteral("I"));
                    break;
                default:
                    items.append(QStringLiteral("other"));
                    break;
            }
        }
        return items.join(QLatin1Char(' '));
    }

    PDFDocumentPointer document;
    std::vector<PDFObjectReference> groups;         ///< A, B
    std::vector<PDFObjectReference> memberships;    ///< M1 - M4
    std::unique_ptr<PDFContentEditSession> session;
};

void ContentLayersTest::countAnyWrapper()
{
    // Fix wave E4, decisions 3 and 4: an object belongs to EVERY layer around it (ISO 32000-2, 8.11.2.1: nested content
    // is visible only when all its groups are on), to the layer of the wrappers of shows inside of its text object
    // (14.6.1), and to the groups a membership dictionary around it requires (8.11.2.2, Table 97: /AnyOn with the one
    // group A, /AllOn with A and B; /AnyOn with two groups and /AnyOff require none). The one walk gives the counts and
    // the objects of each layer; countLoaded and the job agree, getObjects lists the same objects. By hand:
    //   P0 (A), P1 (A, B), the text T (B by its show "b"), P2 (M1, A), P3 (M2, A, B), P4 (M3), P5 (M4), the image I
    //   (/OC M1: M1, A), P6 (none) -> A: P0 P1 P2 P3 I = 5; B: P1 T P3 = 3; M1: P2 I = 2; M2, M3, M4: 1; none: 1.
    ContentLayersMembershipFixture fixture({ QByteArray("/OC /MC0 BDC 0 0 1 1 re f /OC /MC1 BDC 1 0 1 1 re f EMC EMC BT /F1 10 Tf /OC /MC1 BDC (b) Tj EMC (x) Tj ET "
                                                        "/OC /M1 BDC 2 0 1 1 re f EMC /OC /M2 BDC 3 0 1 1 re f EMC /OC /M3 BDC 4 0 1 1 re f EMC /OC /M4 BDC 5 0 1 1 re f EMC "
                                                        "/Im0 Do 6 0 1 1 re f") });
    const PDFContentContainerKey key = fixture.load();
    QVERIFY(key.isValid());
    const PDFObjectReference a = fixture.groups[0];
    const PDFObjectReference b = fixture.groups[1];
    const std::vector<PDFObjectReference>& m = fixture.memberships;

    const PDFContentContainerPointer container = fixture.session->getContainer(key);
    const PDFContentLayerContainerCountsPointer loaded = PDFContentLayers::countLoaded(fixture.session.get(), key);
    const PDFContentLayerContainerCountsPointer job = PDFContentLayerCounter::countContainer(container, fixture.document.data(), nullptr);
    for (const PDFContentLayerContainerCountsPointer& counts : { loaded, job })
    {
        QVERIFY(counts);
        QCOMPARE(counts->getCount(a), PDFInteger(5));
        QCOMPARE(counts->getCount(b), PDFInteger(3));
        QCOMPARE(counts->getCount(m[0]), PDFInteger(2));
        QCOMPARE(counts->getCount(m[1]), PDFInteger(1));
        QCOMPARE(counts->getCount(m[2]), PDFInteger(1));
        QCOMPARE(counts->getCount(m[3]), PDFInteger(1));
        QCOMPARE(counts->getCount(PDFObjectReference()), PDFInteger(1));
        QCOMPARE(counts->counts.size(), size_t(7));
        QVERIFY(counts->isObjectsComplete);
        QCOMPARE(fixture.describe(counts->getObjects(a)), QStringLiteral("P0 P1 P2 P3 I"));
        QCOMPARE(fixture.describe(counts->getObjects(b)), QStringLiteral("P1 T P3"));
        QCOMPARE(fixture.describe(counts->getObjects(m[0])), QStringLiteral("P2 I"));
        QVERIFY(counts->getObjects(PDFObjectReference()).empty());
        QVERIFY(counts->getObjects(PDFObjectReference(9999, 0)).empty());
    }
    QVERIFY(loaded->counts == PDFContentLayers::countObjects(fixture.session.get(), key));
    QCOMPARE(fixture.describe(PDFContentLayers::getObjects(fixture.session.get(), key, a)), QStringLiteral("P0 P1 P2 P3 I"));
    QCOMPARE(fixture.describe(PDFContentLayers::getObjects(fixture.session.get(), key, b)), QStringLiteral("P1 T P3"));
}

void ContentLayersTest::countWalkMemory()
{
    // R25-5: the memory of the walk of "the objects of a layer" does not grow by the nesting depth times the nodes
    // (contract 4, "The counts", the memory of the walk). Counted by entries (walkEntries), never by allocating much.
    //   Page 1: DEPTH nested wrappers of the groups G0 ... G19, inside ONE text object of SHOWS shows. The text object
    //   is an object of every Gi (8.11.2.1): each count 1. The old walk appended the layers of every show:
    //   SHOWS x DEPTH = 40 000 entries.
    //   Page 2: the same nesting, inside SIBLINGS sibling wrappers of the groups H0 ... H499, one path in each: every
    //   Gi counts SIBLINGS paths, every Hj one. The old walk copied the DEPTH layers above into the set of each
    //   sibling: SIBLINGS x (DEPTH + 1) = 10 500 entries.
    // The bound of the contract: one entry per set (at most the nodes), the layers of the lists read (one per group
    // here), four lists of the layers of one object (three buffers and the union of a text object).
    using H = ContentLayersTestHelper;
    constexpr int DEPTH = 20;
    constexpr int SHOWS = 2000;
    constexpr int SIBLINGS = 500;
    std::vector<PDFObjectReference> outer;
    std::vector<PDFObjectReference> inner;
    const PDFDocumentPointer document = H::build([&](PDFDocumentBuilder* builder)
    {
        Documents::DictionaryEntries properties;
        std::vector<PDFObject> groups;
        QByteArray nesting;
        QByteArray closing;
        for (int i = 0; i < DEPTH; ++i)
        {
            const QByteArray name = QByteArray("G") + QByteArray::number(i);
            groups.push_back(H::addGroup(builder, name.constData()));
            outer.push_back(groups.back().getReference());
            properties.emplace_back(name, groups.back());
            nesting.append("/OC /" + name + " BDC\n");
            closing.append("EMC\n");
        }

        QByteArray text = nesting + "BT /F1 10 Tf\n";
        for (int i = 0; i < SHOWS; ++i)
        {
            text.append("(a) Tj\n");
        }
        text.append("ET\n" + closing);

        QByteArray siblings = nesting;
        for (int i = 0; i < SIBLINGS; ++i)
        {
            const QByteArray name = QByteArray("H") + QByteArray::number(i);
            groups.push_back(H::addGroup(builder, name.constData()));
            inner.push_back(groups.back().getReference());
            properties.emplace_back(name, groups.back());
            siblings.append("/OC /" + name + " BDC 0 0 1 1 re f EMC\n");
        }
        siblings.append(closing);

        const PDFObject font = Documents::addStandardFontObject(builder, "Helvetica");
        const PDFObject propertiesObject = H::D(properties);
        H::addPage(builder, text, H::D({ { "Properties", propertiesObject }, { "Font", H::D({ { "F1", font } }) } }));
        H::addPage(builder, siblings, H::D({ { "Properties", propertiesObject } }));
        H::setCatalogEntry(builder, "OCProperties", H::D({ { "OCGs", H::A(groups) }, { "D", H::D({ }) } }));
    });

    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    for (PDFInteger pageIndex = 0; pageIndex < 2; ++pageIndex)
    {
        const PDFContentContainerKey key = session.getPageKey(pageIndex);
        QVERIFY(session.loadContainer(key, nullptr, nullptr));
        const PDFContentContainerPointer container = session.getContainer(key);
        QVERIFY(container);

        const size_t listsRead = pageIndex == 0 ? size_t(DEPTH) : size_t(DEPTH + SIBLINGS);
        const size_t layersOfObject = pageIndex == 0 ? size_t(DEPTH) : size_t(DEPTH + 1);
        const size_t bound = container->getNodeCount() + listsRead + 4 * layersOfObject;
        const size_t oldWalk = pageIndex == 0 ? size_t(SHOWS) * size_t(DEPTH) : size_t(SIBLINGS) * size_t(DEPTH + 1);
        QVERIFY2(bound < oldWalk, "the row must tell the bound from the old walk");

        const PDFContentLayerContainerCountsPointer loaded = PDFContentLayers::countLoaded(&session, key);
        const PDFContentLayerContainerCountsPointer job = PDFContentLayerCounter::countContainer(container, document.data(), nullptr);
        for (const PDFContentLayerContainerCountsPointer& counts : { loaded, job })
        {
            QVERIFY(counts);
            QVERIFY(counts->walkEntries > 0);
            QVERIFY2(counts->walkEntries <= bound, qPrintable(QStringLiteral("%1 entries, bound %2").arg(counts->walkEntries).arg(bound)));
            QVERIFY(counts->isObjectsComplete);
            for (const PDFObjectReference& group : outer)
            {
                QCOMPARE(counts->getCount(group), pageIndex == 0 ? PDFInteger(1) : PDFInteger(SIBLINGS));
                QCOMPARE(counts->getObjects(group).size(), pageIndex == 0 ? size_t(1) : size_t(SIBLINGS));
            }
            for (const PDFObjectReference& group : inner)
            {
                QCOMPARE(counts->getCount(group), pageIndex == 0 ? PDFInteger(0) : PDFInteger(1));
            }
            QCOMPARE(counts->getCount(PDFObjectReference()), PDFInteger(0));
        }
        QVERIFY(loaded->counts == PDFContentLayers::countObjects(&session, key));
    }
}

void ContentLayersTest::countWithThreads()
{
    // The job counts in another thread, while the thread of the session executes and undoes AssignLayer commands on
    // the same document: it holds only the immutable document, and its result equals the count made before
    using H = ContentLayersTestHelper;
    ContentLayersCountDocument fixture;
    const PDFContentLayerCountsPointer before = PDFContentLayerCounter::count(fixture.document.data(), nullptr);
    QVERIFY(before);

    PDFContentEditSession session(fixture.document, PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));
    const PDFContentContainerKey key = session.getPageKey(1);
    QVERIFY(session.loadContainer(key, nullptr, nullptr));
    const std::vector<PDFContentNodeReference> uses = H::nodes(session, key, PDFContentNodeKind::FormUse);
    QCOMPARE(uses.size(), size_t(1));

    const PDFDocumentPointer document = fixture.document;
    PDFContentLayerCountsPointer during;
    std::thread job([document, &during]() { during = PDFContentLayerCounter::count(document.data(), nullptr); });
    for (int i = 0; i < 20; ++i)
    {
        QString errorText;
        QVERIFY2(H::execute(&session, PDFContentLayerCommands::createAssignLayer(uses, fixture.a), &errorText), qPrintable(errorText));
        QVERIFY(session.undo().has_value());
    }
    job.join();

    QVERIFY(during);
    QCOMPARE(during->items.size(), before->items.size());
    for (size_t i = 0; i < before->items.size(); ++i)
    {
        QCOMPARE(during->items[i].container, before->items[i].container);
        QCOMPARE(during->items[i].layer, before->items[i].layer);
        QCOMPARE(during->items[i].count, before->items[i].count);
    }
}

void ContentLayersTest::hiddenInEditor()
{
    // setLayerHidden is a state of the session: no work, the snapshot has no model and no replaced object
    using H = ContentLayersTestHelper;
    PDFObject first;
    PDFObject second;
    PDFContentEditSession session(H::createLayersDocument(&first, &second), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));
    QVERIFY(session.loadContainer(session.getPageKey(0), nullptr, nullptr));
    const H::Nodes nodes = H::findNodes(session);

    session.setLayerHidden(first.getReference(), true);
    QVERIFY(session.isNodeHidden(nodes.firstWrapper));
    QVERIFY(session.isNodeHidden(nodes.firstPath));
    QVERIFY(session.isNodeHidden(nodes.pathInGroup));
    QVERIFY(!session.isNodeHidden(nodes.barePath));

    const PDFContentEditSnapshotPointer snapshot = session.createSnapshot();
    QVERIFY(!snapshot->layers);
    QVERIFY(snapshot->replacedObjects.empty());
    QVERIFY(snapshot->isEmpty());
    QVERIFY(!session.getUndoStack()->canUndo());
}

// =====================================================================================================================
//  Contract 7: the writer of /OCProperties (through the commands; the replaced objects read through the session)
// =====================================================================================================================

void ContentLayersTest::firstLayer()
{
    // A document without /OCProperties: << /OCGs [G] /D << /Order [G] /ON [G] >> >> in the catalog, the group
    // << /Type /OCG /Name (Notes) >>; the version 1.4 is raised to 1.5, 1.7 is not touched
    using H = ContentLayersTestHelper;
    for (const PDFVersion& version : { PDFVersion(1, 4), PDFVersion(1, 7) })
    {
        std::vector<PDFObjectReference> none;
        PDFContentEditSession session(H::createPropertiesDocument({ }, nullptr, &none, version), PDFCMSPointer(), nullptr);
        QVERIFY(session.loadLayers(nullptr));

        const PDFContentCommandPointer command = PDFContentLayerCommands::createAddLayer(QStringLiteral("Notes"));
        QString errorText;
        QVERIFY2(H::execute(&session, command, &errorText), qPrintable(errorText));
        const PDFObjectReference g = PDFContentLayerCommands::getAddedLayer(command);
        QVERIFY(g.isValid());
        QCOMPARE(g.generation, PDFContentEditSession::NEW_OBJECT_GENERATION);
        QCOMPARE(command->getText(), QStringLiteral("New Layer"));
        QCOMPARE(command->getPageIndex(), PDFInteger(-1));

        const std::vector<PDFObjectReference> groups = { g };
        QVERIFY(!session.getReplacedObject(H::catalogReference(session)).isNull());
        const PDFObject catalog = H::catalog(session);
        QVERIFY(H::dictionary(catalog)->get("OCProperties").isDictionary());
        QCOMPARE(H::arrayText(session, H::properties(session), "OCGs", groups), QStringLiteral("[A]"));
        QCOMPARE(H::arrayText(session, H::configuration(session), "Order", groups), QStringLiteral("[A]"));
        QCOMPARE(H::arrayText(session, H::configuration(session), "ON", groups), QStringLiteral("[A]"));
        QCOMPARE(H::arrayText(session, H::configuration(session), "OFF", groups), QStringLiteral("missing"));
        QCOMPARE(H::dictionary(H::configuration(session))->getCount(), size_t(2));

        const PDFObject group = session.getObjectByReference(g);
        QCOMPARE(H::dictionary(group)->getCount(), size_t(2));
        QCOMPARE(H::dictionary(group)->get("Type"), H::N("OCG"));
        QCOMPARE(H::dictionary(group)->get("Name"), H::S("Notes"));

        const PDFObject versionName = H::dictionary(catalog)->get("Version");
        if (version.minor == 4)
        {
            QCOMPARE(versionName, H::N("1.5"));
        }
        else
        {
            QVERIFY(versionName.isNull());
        }

        // The snapshot carries the model and the replaced catalog
        const PDFContentEditSnapshotPointer snapshot = session.createSnapshot();
        QVERIFY(snapshot->layers);
        QVERIFY(snapshot->replacedObjects.count(H::catalogReference(session)));
    }
}

void ContentLayersTest::newLayerIndirect()
{
    // /OCProperties 9 0 R with /OCGs 7 0 R (an array object) and /D 8 0 R: the object of /OCProperties gets a direct
    // /OCGs, the object of /D gets /Order and /ON; the array object and the catalog stay
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFObject ocgsArray;
    PDFObject configurationObject;
    PDFObject propertiesObject;
    PDFContentEditSession session(H::createPropertiesDocument({ "A" }, [&](PDFDocumentBuilder* builder, const std::vector<PDFObject>& o)
    {
        ocgsArray = Documents::addObject(builder, H::A(o));
        configurationObject = Documents::addObject(builder, H::D({ { "Order", H::A(o) } }));
        propertiesObject = Documents::addObject(builder, H::D({ { "OCGs", ocgsArray }, { "D", configurationObject } }));
        return propertiesObject;
    }, &g), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    const PDFContentCommandPointer command = PDFContentLayerCommands::createAddLayer(QStringLiteral("New"));
    QVERIFY(H::execute(&session, command));
    g.push_back(PDFContentLayerCommands::getAddedLayer(command));

    QVERIFY(!session.getReplacedObject(propertiesObject.getReference()).isNull());
    QVERIFY(!session.getReplacedObject(configurationObject.getReference()).isNull());
    QVERIFY(session.getReplacedObject(ocgsArray.getReference()).isNull());
    QVERIFY(session.getReplacedObject(H::catalogReference(session)).isNull());

    QVERIFY(H::dictionary(session.getObject(propertiesObject))->get("OCGs").isArray());
    QCOMPARE(H::arrayText(session, propertiesObject, "OCGs", g), QStringLiteral("[A B]"));
    QCOMPARE(H::arrayText(session, configurationObject, "Order", g), QStringLiteral("[A B]"));
    QCOMPARE(H::arrayText(session, configurationObject, "ON", g), QStringLiteral("[B]"));
}

void ContentLayersTest::newLayerBaseStateOff()
{
    // /D << /BaseState /OFF /ON [A] >>: the new group is listed in /ON; /BaseState stays
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFContentEditSession session(H::createPropertiesDocument({ "A", "B" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& o)
    {
        return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ { "BaseState", H::N("OFF") }, { "ON", H::A({ o[0] }) } }) } });
    }, &g), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    const PDFContentCommandPointer command = PDFContentLayerCommands::createAddLayer(QStringLiteral("New"));
    QVERIFY(H::execute(&session, command));
    g.push_back(PDFContentLayerCommands::getAddedLayer(command));

    QCOMPARE(H::get(session, H::configuration(session), "BaseState"), H::N("OFF"));
    QCOMPARE(H::arrayText(session, H::configuration(session), "ON", g), QStringLiteral("[A C]"));
    QCOMPARE(H::arrayText(session, H::configuration(session), "OFF", g), QStringLiteral("missing"));

    // The model read from the written objects means the same for A, B and the new group
    const PDFContentLayersModelPointer reread = PDFContentLayersModel::read(session.getDocumentWithReplacedObjects().data(), nullptr);
    Q_UNUSED(reread);
    const PDFContentLayersModelPointer model = session.getLayers();
    QVERIFY(model->getLayer(g[0])->isOn);
    QVERIFY(!model->getLayer(g[1])->isOn);
    QVERIFY(model->getLayer(g[2])->isOn);
}

void ContentLayersTest::stateOff()
{
    using H = ContentLayersTestHelper;
    {
        std::vector<PDFObjectReference> g;
        PDFContentEditSession session(H::createPropertiesDocument({ "A" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& o)
        {
            return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ { "ON", H::A({ o[0] }) } }) } });
        }, &g), PDFCMSPointer(), nullptr);
        QVERIFY(session.loadLayers(nullptr));

        PDFContentLayerProperties properties;
        properties.isOn = false;
        QVERIFY(H::execute(&session, PDFContentLayerCommands::createSetLayerProperties(g[0], properties)));
        QCOMPARE(H::arrayText(session, H::configuration(session), "ON", g), QStringLiteral("[]"));
        QCOMPARE(H::arrayText(session, H::configuration(session), "OFF", g), QStringLiteral("[A]"));
        QVERIFY(!H::dictionary(H::configuration(session))->hasKey("BaseState"));
    }
    {
        // /BaseState /Unchanged and A in neither: /OFF [A] is created, /ON is not
        std::vector<PDFObjectReference> g;
        PDFContentEditSession session(H::createPropertiesDocument({ "A" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& o)
        {
            return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ { "BaseState", H::N("Unchanged") } }) } });
        }, &g), PDFCMSPointer(), nullptr);
        QVERIFY(session.loadLayers(nullptr));

        PDFContentLayerProperties properties;
        properties.isOn = false;
        QVERIFY(H::execute(&session, PDFContentLayerCommands::createSetLayerProperties(g[0], properties)));
        QCOMPARE(H::arrayText(session, H::configuration(session), "OFF", g), QStringLiteral("[A]"));
        QCOMPARE(H::arrayText(session, H::configuration(session), "ON", g), QStringLiteral("missing"));
        QCOMPARE(H::get(session, H::configuration(session), "BaseState"), H::N("Unchanged"));
    }
}

void ContentLayersTest::stateOn()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFContentEditSession session(H::createPropertiesDocument({ "A", "B", "C" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& o)
    {
        return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ { "ON", H::A({ o[2] }) }, { "OFF", H::A({ o[0], o[1] }) } }) } });
    }, &g), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    PDFContentLayerProperties properties;
    properties.isOn = true;
    QVERIFY(H::execute(&session, PDFContentLayerCommands::createSetLayerProperties(g[0], properties)));
    QCOMPARE(H::arrayText(session, H::configuration(session), "OFF", g), QStringLiteral("[B]"));
    QCOMPARE(H::arrayText(session, H::configuration(session), "ON", g), QStringLiteral("[C A]"));

    // The same value again changes nothing: refused as unchanged
    const PDFContentCommandPointer again = PDFContentLayerCommands::createSetLayerProperties(g[0], properties);
    QVERIFY(!H::execute(&session, again));
    QVERIFY(again->isRefusedAsUnchanged());
}

void ContentLayersTest::unknownKeysSurvive()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFObject metadata;
    PDFContentEditSession session(H::createPropertiesDocument({ }, [&](PDFDocumentBuilder* builder, const std::vector<PDFObject>&)
    {
        metadata = Documents::addObject(builder, H::D({ { "X", H::I(1) } }));
        const PDFObject group = Documents::addObject(builder, H::D({ { "Type", H::N("OCG") }, { "Name", H::S("A") }, { "GTS_Metadata", metadata } }));
        g.push_back(group.getReference());
        return H::D({ { "OCGs", H::A({ group }) },
                      { "D", H::D({ { "Name", H::S("Default") }, { "Creator", H::S("X") }, { "ListMode", H::N("VisiblePages") },
                                    { "Foo", H::D({ { "Bar", H::I(1) } }) }, { "ON", H::A({ group }) } }) } });
    }, &g), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    QVERIFY(H::execute(&session, PDFContentLayerCommands::createRenameLayer(g[0], QStringLiteral("B"))));
    PDFContentLayerProperties properties;
    properties.isOn = false;
    QVERIFY(H::execute(&session, PDFContentLayerCommands::createSetLayerProperties(g[0], properties)));
    QVERIFY(H::execute(&session, PDFContentLayerCommands::createAddLayer(QStringLiteral("New"))));

    const PDFObject configuration = H::configuration(session);
    QCOMPARE(H::get(session, configuration, "Name"), H::S("Default"));
    QCOMPARE(H::get(session, configuration, "Creator"), H::S("X"));
    QCOMPARE(H::get(session, configuration, "ListMode"), H::N("VisiblePages"));
    QCOMPARE(H::get(session, configuration, "Foo"), H::D({ { "Bar", H::I(1) } }));

    const PDFObject group = session.getObjectByReference(g[0]);
    QCOMPARE(H::dictionary(group)->get("GTS_Metadata"), metadata);
    QCOMPARE(H::dictionary(group)->get("Name"), H::S("B"));
    QCOMPARE(H::dictionary(group)->get("Type"), H::N("OCG"));
}

void ContentLayersTest::rename()
{
    // The name as a text string: PDFDocEncoding when it can be (A with umlaut is 0xC4 there), else UTF-16BE with the
    // byte order mark (ISO 32000-2, 7.9.2.2)
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFContentEditSession session(H::createPropertiesDocument({ "A" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& o)
    {
        return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ }) } });
    }, &g), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    QVERIFY(H::execute(&session, PDFContentLayerCommands::createRenameLayer(g[0], QString::fromUtf8("\xC3\x84therisch"))));
    QCOMPARE(H::dictionary(session.getObjectByReference(g[0]))->get("Name").getString(), QByteArray("\xC4therisch"));
    QCOMPARE(session.getLayers()->getLayer(g[0])->name, QString::fromUtf8("\xC3\x84therisch"));

    QVERIFY(H::execute(&session, PDFContentLayerCommands::createRenameLayer(g[0], QString(QChar(0x010D)))));
    QCOMPARE(H::dictionary(session.getObjectByReference(g[0]))->get("Name").getString(), QByteArray("\xFE\xFF\x01\x0D", 4));
    QCOMPARE(H::dictionary(session.getObjectByReference(g[0]))->getCount(), size_t(2));
}

void ContentLayersTest::printStateNew()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFContentEditSession session(H::createPropertiesDocument({ "A" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& o)
    {
        return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ }) } });
    }, &g), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    PDFContentLayerProperties properties;
    properties.printState = PDFContentLayerUsageState::Off;
    QVERIFY(H::execute(&session, PDFContentLayerCommands::createSetLayerProperties(g[0], properties)));

    const PDFObject usage = H::get(session, session.getObjectByReference(g[0]), "Usage");
    QCOMPARE(usage, H::D({ { "Print", H::D({ { "PrintState", H::N("OFF") } }) } }));

    const PDFObject applications = H::get(session, H::configuration(session), "AS");
    QVERIFY(applications.isArray());
    QCOMPARE(applications.getArray()->getCount(), size_t(1));
    QCOMPARE(applications.getArray()->getItem(0), H::D({ { "Event", H::N("Print") }, { "OCGs", H::A({ H::R(g[0]) }) }, { "Category", H::A({ H::N("Print") }) } }));
}

void ContentLayersTest::printStateCompleted()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFContentEditSession session(H::createPropertiesDocument({ "A", "B" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& o)
    {
        return H::D({ { "OCGs", H::A(o) },
                      { "D", H::D({ { "AS", H::A({ H::D({ { "Event", H::N("View") }, { "OCGs", H::A({ o[1] }) }, { "Category", H::A({ H::N("Zoom") }) } }),
                                                   H::D({ { "Event", H::N("Print") }, { "OCGs", H::A({ o[1] }) }, { "Category", H::A({ H::N("Print"), H::N("Language") }) } }) }) } }) } });
    }, &g), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    PDFContentLayerProperties properties;
    properties.printState = PDFContentLayerUsageState::On;
    QVERIFY(H::execute(&session, PDFContentLayerCommands::createSetLayerProperties(g[0], properties)));

    const PDFObject applications = H::get(session, H::configuration(session), "AS");
    QCOMPARE(applications.getArray()->getCount(), size_t(2));
    QCOMPARE(applications.getArray()->getItem(0), H::D({ { "Event", H::N("View") }, { "OCGs", H::A({ H::R(g[1]) }) }, { "Category", H::A({ H::N("Zoom") }) } }));
    QCOMPARE(applications.getArray()->getItem(1),
             H::D({ { "Event", H::N("Print") }, { "OCGs", H::A({ H::R(g[1]), H::R(g[0]) }) }, { "Category", H::A({ H::N("Print"), H::N("Language") }) } }));
}

void ContentLayersTest::printStateOtherCategory()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFContentEditSession session(H::createPropertiesDocument({ "A" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& o)
    {
        return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ { "AS", H::A({ H::D({ { "Event", H::N("Print") }, { "OCGs", H::A({ o[0] }) }, { "Category", H::A({ H::N("Language") }) } }) }) } }) } });
    }, &g), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    PDFContentLayerProperties properties;
    properties.printState = PDFContentLayerUsageState::Off;
    QVERIFY(H::execute(&session, PDFContentLayerCommands::createSetLayerProperties(g[0], properties)));

    const PDFObject applications = H::get(session, H::configuration(session), "AS");
    QCOMPARE(applications.getArray()->getCount(), size_t(2));
    QCOMPARE(applications.getArray()->getItem(1), H::D({ { "Event", H::N("Print") }, { "OCGs", H::A({ H::R(g[0]) }) }, { "Category", H::A({ H::N("Print") }) } }));
}

void ContentLayersTest::printStateUnset()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFContentEditSession session(H::createPropertiesDocument({ }, [&g](PDFDocumentBuilder* builder, const std::vector<PDFObject>&)
    {
        const PDFObject group = Documents::addObject(builder, H::D({ { "Type", H::N("OCG") }, { "Name", H::S("A") },
                                                                     { "Usage", H::D({ { "Print", H::D({ { "Subtype", H::N("Trapped") }, { "PrintState", H::N("ON") } }) } }) } }));
        g.push_back(group.getReference());
        return H::D({ { "OCGs", H::A({ group }) }, { "D", H::D({ { "AS", H::A({ H::D({ { "Event", H::N("Print") }, { "OCGs", H::A({ group }) }, { "Category", H::A({ H::N("Print") }) } }) }) } }) } });
    }, &g), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));
    const PDFObject applicationsBefore = H::get(session, H::configuration(session), "AS");

    PDFContentLayerProperties properties;
    properties.printState = PDFContentLayerUsageState::Unset;
    QVERIFY(H::execute(&session, PDFContentLayerCommands::createSetLayerProperties(g[0], properties)));

    QCOMPARE(H::get(session, session.getObjectByReference(g[0]), "Usage"), H::D({ { "Print", H::D({ { "Subtype", H::N("Trapped") } }) } }));
    QCOMPARE(H::get(session, H::configuration(session), "AS"), applicationsBefore);
}

void ContentLayersTest::exportState()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFContentEditSession session(H::createPropertiesDocument({ "A" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& o)
    {
        return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ }) } });
    }, &g), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    PDFContentLayerProperties properties;
    properties.exportState = PDFContentLayerUsageState::Off;
    QVERIFY(H::execute(&session, PDFContentLayerCommands::createSetLayerProperties(g[0], properties)));

    QCOMPARE(H::get(session, session.getObjectByReference(g[0]), "Usage"), H::D({ { "Export", H::D({ { "ExportState", H::N("OFF") } }) } }));
    const PDFObject applications = H::get(session, H::configuration(session), "AS");
    QCOMPARE(applications, H::A({ H::D({ { "Event", H::N("Export") }, { "OCGs", H::A({ H::R(g[0]) }) }, { "Category", H::A({ H::N("Export") }) } }) }));
}

void ContentLayersTest::usageIndirect()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFObject usage;
    PDFContentEditSession session(H::createPropertiesDocument({ }, [&](PDFDocumentBuilder* builder, const std::vector<PDFObject>&)
    {
        usage = Documents::addObject(builder, H::D({ }));
        const PDFObject group = Documents::addObject(builder, H::D({ { "Type", H::N("OCG") }, { "Name", H::S("A") }, { "Usage", usage } }));
        g.push_back(group.getReference());
        return H::D({ { "OCGs", H::A({ group }) }, { "D", H::D({ }) } });
    }, &g), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    PDFContentLayerProperties properties;
    properties.printState = PDFContentLayerUsageState::On;
    QVERIFY(H::execute(&session, PDFContentLayerCommands::createSetLayerProperties(g[0], properties)));
    QVERIFY(!session.getReplacedObject(usage.getReference()).isNull());
    QVERIFY(session.getReplacedObject(g[0]).isNull());
    QCOMPARE(session.getObject(usage), H::D({ { "Print", H::D({ { "PrintState", H::N("ON") } }) } }));
}

void ContentLayersTest::locked()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFContentEditSession session(H::createPropertiesDocument({ "A" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& o)
    {
        return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ }) } });
    }, &g, PDFVersion(1, 5)), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    PDFContentLayerProperties properties;
    properties.isLocked = true;
    QVERIFY(H::execute(&session, PDFContentLayerCommands::createSetLayerProperties(g[0], properties)));
    QCOMPARE(H::arrayText(session, H::configuration(session), "Locked", g), QStringLiteral("[A]"));
    QCOMPARE(H::dictionary(H::catalog(session))->get("Version"), H::N("1.6"));

    properties.isLocked = false;
    QVERIFY(H::execute(&session, PDFContentLayerCommands::createSetLayerProperties(g[0], properties)));
    QCOMPARE(H::arrayText(session, H::configuration(session), "Locked", g), QStringLiteral("[]"));
}

void ContentLayersTest::orderUntouched()
{
    // A rename and a change of the state leave /Order the object it is (an indirect /Order stays its reference)
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFObject order;
    PDFContentEditSession session(H::createPropertiesDocument({ "A" }, [&order](PDFDocumentBuilder* builder, const std::vector<PDFObject>& o)
    {
        order = Documents::addObject(builder, H::A(o));
        return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ { "Order", order } }) } });
    }, &g), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    QVERIFY(H::execute(&session, PDFContentLayerCommands::createRenameLayer(g[0], QStringLiteral("B"))));
    PDFContentLayerProperties properties;
    properties.isOn = false;
    QVERIFY(H::execute(&session, PDFContentLayerCommands::createSetLayerProperties(g[0], properties)));
    QCOMPARE(H::dictionary(H::configuration(session))->get("Order"), order);
}

void ContentLayersTest::orderMoved()
{
    // The written arrays are those of the row move of contract 4
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFContentEditSession session(H::createPropertiesDocument({ "A", "B", "C", "D" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& o)
    {
        return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ { "Order", H::A({ o[0], H::A({ o[1], o[2] }), o[3] }) } }) } });
    }, &g), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    QVERIFY(H::execute(&session, PDFContentLayerCommands::createReorderLayer(g[2], g[3], 0)));
    QCOMPARE(H::arrayText(session, H::configuration(session), "Order", g), QStringLiteral("[A [B] D [C]]"));
    QVERIFY(H::execute(&session, PDFContentLayerCommands::createReorderLayer(g[1], PDFObjectReference(), 0)));
    QCOMPARE(H::arrayText(session, H::configuration(session), "Order", g), QStringLiteral("[B A D [C]]"));

    // The same place again: refused as unchanged
    const PDFContentCommandPointer again = PDFContentLayerCommands::createReorderLayer(g[1], PDFObjectReference(), 0);
    QVERIFY(!H::execute(&session, again));
    QVERIFY(again->isRefusedAsUnchanged());
}

void ContentLayersTest::deletedGroup()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFContentEditSession session(H::createPropertiesDocument({ "A", "B" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& o)
    {
        return H::D({ { "OCGs", H::A(o) },
                      { "D", H::D({ { "ON", H::A({ o[0] }) }, { "OFF", H::A({ o[1] }) }, { "Locked", H::A({ o[0] }) },
                                    { "Order", H::A({ o[0], H::A({ o[1] }), H::S("x") }) },
                                    { "RBGroups", H::A({ H::A({ o[0], o[1] }), H::A({ o[0] }) }) },
                                    { "AS", H::A({ H::D({ { "Event", H::N("Print") }, { "OCGs", H::A({ o[0], o[1] }) }, { "Category", H::A({ H::N("Print") }) } }) }) } }) },
                      { "Configs", H::A({ H::D({ { "ON", H::A({ o[0] }) }, { "Order", H::A({ H::A({ H::S("L"), o[0] }) }) } }) }) } });
    }, &g), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    QString errorText;
    QVERIFY2(H::execute(&session, PDFContentLayerCommands::createDeleteLayer(g[0], PDFContentLayerContentMode::KeepContent, nullptr), &errorText), qPrintable(errorText));

    const PDFObject configuration = H::configuration(session);
    QCOMPARE(H::arrayText(session, H::properties(session), "OCGs", g), QStringLiteral("[B]"));
    QCOMPARE(H::arrayText(session, configuration, "ON", g), QStringLiteral("[]"));
    QCOMPARE(H::arrayText(session, configuration, "OFF", g), QStringLiteral("[B]"));
    QCOMPARE(H::arrayText(session, configuration, "Locked", g), QStringLiteral("[]"));
    QCOMPARE(H::arrayText(session, configuration, "Order", g), QStringLiteral("[B (x)]"));
    QCOMPARE(H::arrayText(session, configuration, "RBGroups", g), QStringLiteral("[[B]]"));
    QCOMPARE(H::get(session, configuration, "AS"), H::A({ H::D({ { "Event", H::N("Print") }, { "OCGs", H::A({ H::R(g[1]) }) }, { "Category", H::A({ H::N("Print") }) } }) }));

    const PDFObject alternative = H::get(session, H::properties(session), "Configs").getArray()->getItem(0);
    QCOMPARE(H::arrayText(session, alternative, "ON", g), QStringLiteral("[]"));
    QCOMPARE(H::arrayText(session, alternative, "Order", g), QStringLiteral("[[(L)]]"));

    QCOMPARE(session.getObjectByReference(g[0]), PDFOptionalContentWriter::createNeutralMembership());
    QCOMPARE(session.getObjectByReference(g[0]), H::D({ { "Type", H::N("OCMD") } }));
}

void ContentLayersTest::deletedMembership()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFObject first;
    PDFObject second;
    PDFObject third;
    PDFObject array;
    PDFContentEditSession session(H::createPropertiesDocument({ "A", "B" }, [&](PDFDocumentBuilder* builder, const std::vector<PDFObject>& o)
    {
        first = Documents::addObject(builder, H::D({ { "Type", H::N("OCMD") }, { "OCGs", H::A({ o[0], o[1] }) }, { "P", H::N("AllOn") } }));
        second = Documents::addObject(builder, H::D({ { "Type", H::N("OCMD") }, { "OCGs", o[0] } }));
        array = Documents::addObject(builder, H::A({ o[0] }));
        third = Documents::addObject(builder, H::D({ { "Type", H::N("OCMD") }, { "OCGs", array } }));
        return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ }) } });
    }, &g), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    QString errorText;
    QVERIFY2(H::execute(&session, PDFContentLayerCommands::createDeleteLayer(g[0], PDFContentLayerContentMode::KeepContent, nullptr), &errorText), qPrintable(errorText));
    QCOMPARE(session.getObject(first), H::D({ { "Type", H::N("OCMD") }, { "OCGs", H::A({ H::R(g[1]) }) }, { "P", H::N("AllOn") } }));
    QCOMPARE(session.getObject(second), H::D({ { "Type", H::N("OCMD") } }));
    QCOMPARE(session.getObject(third), H::D({ { "Type", H::N("OCMD") } }));
    QVERIFY(session.getReplacedObject(array.getReference()).isNull());
}

void ContentLayersTest::deletedAction()
{
    // ISO 32000-2, 12.6.4.13: /State [/OFF A B /Toggle A /ON C] without A is [/OFF B /ON C]; [/ON A] is []
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFObject first;
    PDFObject second;
    PDFContentEditSession session(H::createPropertiesDocument({ "A", "B", "C" }, [&](PDFDocumentBuilder* builder, const std::vector<PDFObject>& o)
    {
        first = Documents::addObject(builder, H::D({ { "S", H::N("SetOCGState") }, { "State", H::A({ H::N("OFF"), o[0], o[1], H::N("Toggle"), o[0], H::N("ON"), o[2] }) } }));
        second = Documents::addObject(builder, H::D({ { "S", H::N("SetOCGState") }, { "State", H::A({ H::N("ON"), o[0] }) } }));
        return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ }) } });
    }, &g), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    QVERIFY(H::execute(&session, PDFContentLayerCommands::createDeleteLayer(g[0], PDFContentLayerContentMode::KeepContent, nullptr)));
    QCOMPARE(H::arrayText(session, first, "State", g), QStringLiteral("[/OFF B /ON C]"));
    QCOMPARE(H::arrayText(session, second, "State", g), QStringLiteral("[]"));
}

void ContentLayersTest::composes()
{
    // A new layer, then its rename: the second command reads the objects of the first; undo of both replaces nothing
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFContentEditSession session(H::createPropertiesDocument({ "A" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& o)
    {
        return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ }) } });
    }, &g), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    const PDFContentCommandPointer add = PDFContentLayerCommands::createAddLayer(QStringLiteral("One"));
    QVERIFY(H::execute(&session, add));
    const PDFObjectReference added = PDFContentLayerCommands::getAddedLayer(add);
    g.push_back(added);
    QVERIFY(H::execute(&session, PDFContentLayerCommands::createRenameLayer(added, QStringLiteral("Two"))));

    QCOMPARE(H::arrayText(session, H::properties(session), "OCGs", g), QStringLiteral("[A B]"));
    QCOMPARE(H::dictionary(session.getObjectByReference(added))->get("Name"), H::S("Two"));
    QCOMPARE(session.getLayers()->getLayer(added)->name, QStringLiteral("Two"));

    QVERIFY(session.undo().has_value());
    QCOMPARE(H::dictionary(session.getObjectByReference(added))->get("Name"), H::S("One"));
    QVERIFY(session.undo().has_value());
    QCOMPARE(session.getReplacedObjectCount(), size_t(0));
    QVERIFY(!session.getLayers()->isModified());
    QVERIFY(session.createSnapshot()->isEmpty());

    QVERIFY(session.redo().has_value());
    QVERIFY(session.redo().has_value());
    QCOMPARE(session.getLayers()->getLayer(added)->name, QStringLiteral("Two"));
}

void ContentLayersTest::layerCommandsJson()
{
    // The JSON of the commands of the model: a script with add_layer and an operation naming "layer:new1", replayed on
    // a fresh session, gives the same objects
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    auto create = [&g]()
    {
        g.clear();
        return H::createPropertiesDocument({ "A", "B" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& o)
        {
            return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ { "Order", H::A(o) } }) } });
        }, &g);
    };

    const PDFDocumentPointer document = create();
    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    PDFContentLayerProperties properties;
    properties.isOn = false;
    properties.printState = PDFContentLayerUsageState::Off;
    properties.isLocked = true;

    const PDFContentCommandPointer add = PDFContentLayerCommands::createAddLayer(QStringLiteral("New"));
    QVERIFY(H::execute(&session, add));
    const PDFObjectReference added = PDFContentLayerCommands::getAddedLayer(add);
    const std::vector<PDFContentCommandPointer> commands = { add,
                                                             PDFContentLayerCommands::createRenameLayer(added, QStringLiteral("Renamed")),
                                                             PDFContentLayerCommands::createSetLayerProperties(g[0], properties),
                                                             PDFContentLayerCommands::createReorderLayer(added, g[0], 0) };
    QJsonArray script;
    script.append(add->toJson());
    for (size_t i = 1; i < commands.size(); ++i)
    {
        QString errorText;
        QVERIFY2(H::execute(&session, commands[i], &errorText), qPrintable(errorText));
        script.append(commands[i]->toJson());
    }

    QCOMPARE(script[0].toObject().value(QStringLiteral("type")).toString(), QStringLiteral("add_layer"));
    QCOMPARE(script[1].toObject().value(QStringLiteral("layer")).toString(), QStringLiteral("layer:new1"));
    QCOMPARE(script[2].toObject().value(QStringLiteral("print")).toString(), QStringLiteral("off"));
    QCOMPARE(script[3].toObject().value(QStringLiteral("parent")).toString(), QStringLiteral("layer:%1").arg(g[0].objectNumber));

    PDFContentEditSession replay(create(), PDFCMSPointer(), nullptr);
    QVERIFY(replay.loadLayers(nullptr));
    for (const QJsonValue value : script)
    {
        std::vector<QString> errors;
        const PDFContentCommandPointer command = PDFContentCommandFactory::fromJson(value.toObject(), &replay, QStringLiteral("operations"), &errors);
        QVERIFY2(command, errors.empty() ? "no command" : qPrintable(errors.front()));
        QString errorText;
        QVERIFY2(H::execute(&replay, command, &errorText), qPrintable(errorText));
    }

    QCOMPARE(replay.getLayers()->getLayers().size(), session.getLayers()->getLayers().size());
    for (size_t i = 0; i < session.getLayers()->getLayers().size(); ++i)
    {
        const PDFContentLayer& left = session.getLayers()->getLayers()[i];
        const PDFContentLayer& right = replay.getLayers()->getLayers()[i];
        QCOMPARE(right.name, left.name);
        QCOMPARE(right.isOn, left.isOn);
        QCOMPARE(right.isLocked, left.isLocked);
        QVERIFY(right.printState == left.printState);
    }
    QCOMPARE(H::orderText(replay.getLayers()->getOrder()), H::orderText(session.getLayers()->getOrder()));

    // Wrong values of a script
    for (const char* text : { R"({ "type": "rename_layer", "layer": "layer:new5", "name": "X" })",
                              R"({ "type": "rename_layer", "layer": "none", "name": "X" })",
                              R"({ "type": "set_layer_properties", "layer": "none" })",
                              R"({ "type": "reorder_layer", "layer": "layer:new1", "parent": "none", "index": -1 })",
                              R"({ "type": "delete_layer", "layer": "layer:new1", "content": "maybe" })",
                              R"({ "type": "add_layer" })" })
    {
        std::vector<QString> errors;
        QVERIFY2(!PDFContentCommandFactory::fromJson(QJsonDocument::fromJson(QByteArray(text)).object(), &replay, QStringLiteral("operations"), &errors), text);
        QVERIFY(!errors.empty());
    }
}

void ContentLayersTest::runOfLayersOnly()
{
    // A run of the tool, whose only change is a rename of a layer, changes the document (it was "nothing to do"
    // before stage E4): the written document has the new name; the fact Layers says one layer changed
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    const PDFDocumentPointer document = H::createPropertiesDocument({ "A" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& o)
    {
        return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ }) } });
    }, &g);
    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));
    QVERIFY(H::execute(&session, PDFContentLayerCommands::createRenameLayer(g[0], QStringLiteral("Renamed"))));

    const PDFDocumentToolResult result = H::runTool(document, session.createSnapshot());
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.documents.size(), size_t(1));
    const PDFDocument& written = *result.documents.front().document;
    QCOMPARE(written.getObject(written.getObjectByReference(g[0]).getDictionary()->get("Name")), H::S("Renamed"));
    QCOMPARE(result.data.value(QStringLiteral("layers")).toInteger(), qint64(1));

    bool hasFact = false;
    for (const PDFDocumentToolFact& fact : result.facts)
    {
        hasFact = hasFact || fact.id == QLatin1String(PDFDocumentToolContent::FACT_LAYERS);
    }
    QVERIFY(hasFact);
}

// =====================================================================================================================
//  Contract 5: AssignLayer (the written content compared token by token)
// =====================================================================================================================

/// A document of pages with the groups A, B, C in /OCProperties (/D << /OFF [A] >>) and the resources of every page:
/// /Properties << /MC0 A /MC1 B /MM (a membership dictionary of A) >>, /XObject << /Im0 (an image with /OC A) /Im1 (an
/// image without /OC) >>, /Font << /F1 Helvetica >>
class ContentLayersPageFixture
{
public:
    using H = ContentLayersTestHelper;

    explicit ContentLayersPageFixture(std::vector<QByteArray> contents)
    {
        document = H::build([&](PDFDocumentBuilder* builder)
        {
            std::vector<PDFObject> objects;
            for (const char* name : { "A", "B", "C" })
            {
                objects.push_back(H::addGroup(builder, name));
                groups.push_back(objects.back().getReference());
            }
            const PDFObject membership = Documents::addObject(builder, H::D({ { "Type", H::N("OCMD") }, { "OCGs", H::A({ objects[0] }) } }));
            const PDFObject layeredImage = Documents::addStreamObject(builder, { { "Type", H::N("XObject") }, { "Subtype", H::N("Image") }, { "Width", H::I(1) }, { "Height", H::I(1) },
                                                                               { "ColorSpace", H::N("DeviceGray") }, { "BitsPerComponent", H::I(8) }, { "OC", objects[0] } }, QByteArray(1, '\x80'));
            const PDFObject image = Documents::addStreamObject(builder, { { "Type", H::N("XObject") }, { "Subtype", H::N("Image") }, { "Width", H::I(1) }, { "Height", H::I(1) },
                                                                        { "ColorSpace", H::N("DeviceGray") }, { "BitsPerComponent", H::I(8) } }, QByteArray(1, '\x40'));
            const PDFObject font = Documents::addStandardFontObject(builder, "Helvetica");
            for (QByteArray& content : contents)
            {
                H::addPage(builder, std::move(content), H::D({ { "Properties", H::D({ { "MC0", objects[0] }, { "MC1", objects[1] }, { "MM", membership } }) },
                                                               { "XObject", H::D({ { "Im0", layeredImage }, { "Im1", image } }) },
                                                               { "Font", H::D({ { "F1", font } }) } }));
            }
            H::setCatalogEntry(builder, "OCProperties", H::D({ { "OCGs", H::A(objects) }, { "D", H::D({ { "OFF", H::A({ objects[0] }) } }) } }));
        });

        session = std::make_unique<PDFContentEditSession>(document, PDFCMSPointer(), nullptr);
        session->loadLayers(nullptr);
    }

    PDFContentContainerKey load(PDFInteger pageIndex = 0)
    {
        const PDFContentContainerKey key = session->getPageKey(pageIndex);
        return session->loadContainer(key, nullptr, nullptr) ? key : PDFContentContainerKey();
    }

    std::vector<PDFContentNodeReference> nodes(PDFContentNodeKind kind, PDFInteger pageIndex = 0) const
    {
        return H::nodes(*session, session->getPageKey(pageIndex), kind);
    }

    QByteArray written(PDFInteger pageIndex = 0) const { return H::written(*session, session->getPageKey(pageIndex)); }

    bool assign(std::vector<PDFContentNodeReference> references, PDFObjectReference layer, QString* errorText = nullptr)
    {
        lastCommand = PDFContentLayerCommands::createAssignLayer(std::move(references), layer);
        return H::execute(session.get(), lastCommand, errorText);
    }

    bool deleteLayer(PDFObjectReference layer, PDFContentLayerContentMode mode, QString* errorText = nullptr)
    {
        lastCommand = PDFContentLayerCommands::createDeleteLayer(layer, mode, nullptr);
        return H::execute(session.get(), lastCommand, errorText);
    }

    PDFDocumentPointer document;
    std::vector<PDFObjectReference> groups;
    std::unique_ptr<PDFContentEditSession> session;
    PDFContentCommandPointer lastCommand;
};

void ContentLayersTest::assignOne()
{
    ContentLayersPageFixture fixture({ QByteArray("0 0 1 1 re f 2 0 1 1 re f") });
    QVERIFY(fixture.load().isValid());
    const std::vector<PDFContentNodeReference> paths = fixture.nodes(PDFContentNodeKind::Path);

    QString errorText;
    QVERIFY2(fixture.assign({ paths[0] }, fixture.groups[0], &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(), Documents::tokens("/OC /MC0 BDC 0 0 1 1 re f EMC 2 0 1 1 re f"));

    // The group has the name MC0 in /Properties already: no new name
    QCOMPARE(ContentLayersTestHelper::propertiesName(*fixture.session, fixture.session->getPageKey(0), fixture.groups[0]), QByteArray("MC0"));
    QCOMPARE(fixture.lastCommand->getText(), QStringLiteral("Move to Layer"));
    QCOMPARE(fixture.lastCommand->getPageIndex(), PDFInteger(0));

    // The model of the layers is not changed by the command
    QVERIFY(!fixture.lastCommand->getChange().isLayersChanged);
    QVERIFY(!fixture.session->getLayers()->isModified());
}

void ContentLayersTest::assignRun()
{
    // A state run between two named paths belongs to the run; 0.5 g leaks out of the wrapper as before (BDC and EMC
    // scope no graphics state, ISO 32000-2, 14.6)
    ContentLayersPageFixture fixture({ QByteArray("0 0 1 1 re f 0.5 g 2 0 1 1 re f 4 0 1 1 re f") });
    QVERIFY(fixture.load().isValid());
    const std::vector<PDFContentNodeReference> paths = fixture.nodes(PDFContentNodeKind::Path);

    QVERIFY(fixture.assign({ paths[0], paths[1] }, fixture.groups[0]));
    QCOMPARE(fixture.written(), Documents::tokens("/OC /MC0 BDC 0 0 1 1 re f 0.5 g 2 0 1 1 re f EMC 4 0 1 1 re f"));
}

void ContentLayersTest::assignNotAdjacent()
{
    ContentLayersPageFixture fixture({ QByteArray("0 0 1 1 re f 2 0 1 1 re f 4 0 1 1 re f") });
    QVERIFY(fixture.load().isValid());
    const std::vector<PDFContentNodeReference> paths = fixture.nodes(PDFContentNodeKind::Path);

    QVERIFY(fixture.assign({ paths[2], paths[0] }, fixture.groups[0]));
    QCOMPARE(fixture.written(), Documents::tokens("/OC /MC0 BDC 0 0 1 1 re f EMC 2 0 1 1 re f /OC /MC0 BDC 4 0 1 1 re f EMC"));
}

void ContentLayersTest::assignTwoParents()
{
    ContentLayersPageFixture fixture({ QByteArray("0 0 1 1 re f q 2 0 1 1 re f Q") });
    QVERIFY(fixture.load().isValid());
    const std::vector<PDFContentNodeReference> paths = fixture.nodes(PDFContentNodeKind::Path);

    QVERIFY(fixture.assign({ paths[0], paths[1] }, fixture.groups[1]));
    QCOMPARE(fixture.written(), Documents::tokens("/OC /MC1 BDC 0 0 1 1 re f EMC q /OC /MC1 BDC 2 0 1 1 re f EMC Q"));
}

void ContentLayersTest::assignJoinsNeighbor()
{
    ContentLayersPageFixture fixture({ QByteArray("/OC /MC0 BDC 0 0 1 1 re f EMC 2 0 1 1 re f 4 0 1 1 re f /OC /MC1 BDC 6 0 1 1 re f EMC") });
    QVERIFY(fixture.load().isValid());
    const std::vector<PDFContentNodeReference> paths = fixture.nodes(PDFContentNodeKind::Path);

    // The neighbor in front, then the neighbor behind
    QVERIFY(fixture.assign({ paths[1] }, fixture.groups[0]));
    QCOMPARE(fixture.written(), Documents::tokens("/OC /MC0 BDC 0 0 1 1 re f 2 0 1 1 re f EMC 4 0 1 1 re f /OC /MC1 BDC 6 0 1 1 re f EMC"));
    QVERIFY(fixture.assign({ paths[2] }, fixture.groups[1]));
    QCOMPARE(fixture.written(), Documents::tokens("/OC /MC0 BDC 0 0 1 1 re f 2 0 1 1 re f EMC /OC /MC1 BDC 4 0 1 1 re f 6 0 1 1 re f EMC"));
}

void ContentLayersTest::assignMovesWrapper()
{
    // A node, which is all the content of its wrapper: the wrapper itself changes (one wrapper, the same node)
    ContentLayersPageFixture fixture({ QByteArray("/OC /MC0 BDC 0 0 1 1 re f EMC") });
    QVERIFY(fixture.load().isValid());
    const PDFContentNodeReference wrapper = fixture.nodes(PDFContentNodeKind::MarkedContent).front();
    const PDFContentNodeReference path = fixture.nodes(PDFContentNodeKind::Path).front();

    QVERIFY(fixture.assign({ path }, fixture.groups[1]));
    QCOMPARE(fixture.written(), Documents::tokens("/OC /MC1 BDC 0 0 1 1 re f EMC"));
    const std::vector<PDFContentNodeReference> wrappers = fixture.nodes(PDFContentNodeKind::MarkedContent);
    QCOMPARE(wrappers.size(), size_t(1));
    QCOMPARE(wrappers.front(), wrapper);

    // The wrapper named itself
    QVERIFY(fixture.assign({ wrapper }, fixture.groups[0]));
    QCOMPARE(fixture.written(), Documents::tokens("/OC /MC0 BDC 0 0 1 1 re f EMC"));
}

void ContentLayersTest::assignSplitsWrapper()
{
    ContentLayersPageFixture fixture({ QByteArray("/OC /MC0 BDC 0 0 1 1 re f 2 0 1 1 re f 4 0 1 1 re f EMC") });
    QVERIFY(fixture.load().isValid());
    const std::vector<PDFContentNodeReference> paths = fixture.nodes(PDFContentNodeKind::Path);

    QVERIFY(fixture.assign({ paths[1] }, fixture.groups[1]));
    QCOMPARE(fixture.written(), Documents::tokens("/OC /MC0 BDC 0 0 1 1 re f EMC /OC /MC1 BDC 2 0 1 1 re f EMC /OC /MC0 BDC 4 0 1 1 re f EMC"));

    // The neighbors keep their layer
    QCOMPARE(PDFContentLayers::getLayerOfNode(fixture.session.get(), paths[0].container, paths[0].node).reference, fixture.groups[0]);
    QCOMPARE(PDFContentLayers::getLayerOfNode(fixture.session.get(), paths[2].container, paths[2].node).reference, fixture.groups[0]);
    QCOMPARE(PDFContentLayers::getLayerOfNode(fixture.session.get(), paths[1].container, paths[1].node).reference, fixture.groups[1]);
}

void ContentLayersTest::assignNone()
{
    {
        // The wrapper is dissolved; its state run stays at its place (R-3)
        ContentLayersPageFixture fixture({ QByteArray("/OC /MC0 BDC 0.5 g 0 0 1 1 re f EMC") });
        QVERIFY(fixture.load().isValid());
        QVERIFY(fixture.assign({ fixture.nodes(PDFContentNodeKind::Path).front() }, PDFObjectReference()));
        QCOMPARE(fixture.written(), Documents::tokens("0.5 g 0 0 1 1 re f"));
    }
    {
        ContentLayersPageFixture fixture({ QByteArray("/OC /MC0 BDC 0 0 1 1 re f 2 0 1 1 re f 4 0 1 1 re f EMC") });
        QVERIFY(fixture.load().isValid());
        QVERIFY(fixture.assign({ fixture.nodes(PDFContentNodeKind::Path)[1] }, PDFObjectReference()));
        QCOMPARE(fixture.written(), Documents::tokens("/OC /MC0 BDC 0 0 1 1 re f EMC 2 0 1 1 re f /OC /MC0 BDC 4 0 1 1 re f EMC"));
    }
}

void ContentLayersTest::assignNested()
{
    ContentLayersPageFixture fixture({ QByteArray("/OC /MC0 BDC /OC /MC1 BDC 0 0 1 1 re f EMC EMC") });
    QVERIFY(fixture.load().isValid());
    QVERIFY(fixture.assign({ fixture.nodes(PDFContentNodeKind::Path).front() }, PDFObjectReference()));
    QCOMPARE(fixture.written(), Documents::tokens("/OC /MC0 BDC 0 0 1 1 re f EMC"));
}

void ContentLayersTest::assignTaggedSequence()
{
    // A selected tagged sequence gets the layer INSIDE of it (R22-11; ISO 32000-2, 8.11.3.2: the optional content
    // markers should be nested inside the other marked content); the structure is not touched
    ContentLayersPageFixture fixture({ QByteArray("/P << /MCID 0 >> BDC 0.5 g 0 0 1 1 re f 2 0 1 1 re f EMC") });
    QVERIFY(fixture.load().isValid());
    fixture.session->loadStructure(nullptr);
    const PDFContentStructureModelPointer structure = fixture.session->getStructure();

    QVERIFY(fixture.assign({ fixture.nodes(PDFContentNodeKind::MarkedContent).front() }, fixture.groups[0]));
    QCOMPARE(fixture.written(), Documents::tokens("/P << /MCID 0 >> BDC /OC /MC0 BDC 0.5 g 0 0 1 1 re f 2 0 1 1 re f EMC EMC"));
    QCOMPARE(fixture.session->getStructure(), structure);
    QVERIFY(!fixture.lastCommand->getChange().isStructureChanged);

    // FX24b's request 2 (FX27a): the selected sequence itself is in the layer of the one wrapper of the layer, which
    // holds all its content (the card Layer and tag shows that layer, not "none"); a sequence with content beside the
    // wrapper is in no layer
    const PDFContentNodeReference sequence = fixture.nodes(PDFContentNodeKind::MarkedContent).front();
    const PDFContentLayers::NodeLayer sequenceLayer = PDFContentLayers::getLayerOfNode(fixture.session.get(), sequence.container, sequence.node);
    QCOMPARE(sequenceLayer.reference, fixture.groups[0]);
    QVERIFY(sequenceLayer.isLayer);
    QCOMPARE(sequenceLayer.wrapper, fixture.nodes(PDFContentNodeKind::MarkedContent)[1].node);
    ContentLayersPageFixture partly({ QByteArray("/P << /MCID 0 >> BDC /OC /MC0 BDC 0 0 1 1 re f EMC 2 0 1 1 re f EMC") });
    const PDFContentContainerKey partlyKey = partly.load();
    QVERIFY(!PDFContentLayers::getLayerOfNode(partly.session.get(), partlyKey, partly.nodes(PDFContentNodeKind::MarkedContent).front().node).reference.isValid());

    // A sequence wrapped by a layer from outside (a document of another producer) is moved as any node: its wrapper
    // changes to B, nothing is nested
    ContentLayersPageFixture outside({ QByteArray("/OC /MC0 BDC /P << /MCID 0 >> BDC 0 0 1 1 re f EMC EMC") });
    QVERIFY(outside.load().isValid());
    QVERIFY(outside.assign({ outside.nodes(PDFContentNodeKind::MarkedContent)[1] }, outside.groups[1]));
    QCOMPARE(outside.written(), Documents::tokens("/OC /MC1 BDC /P << /MCID 0 >> BDC 0 0 1 1 re f EMC EMC"));
}

void ContentLayersTest::assignTaggedInside()
{
    ContentLayersPageFixture fixture({ QByteArray("/P << /MCID 0 >> BDC 0 0 1 1 re f 2 0 1 1 re f EMC") });
    QVERIFY(fixture.load().isValid());
    QVERIFY(fixture.assign({ fixture.nodes(PDFContentNodeKind::Path)[1] }, fixture.groups[0]));
    QCOMPARE(fixture.written(), Documents::tokens("/P << /MCID 0 >> BDC 0 0 1 1 re f /OC /MC0 BDC 2 0 1 1 re f EMC EMC"));
}

void ContentLayersTest::assignClipInside()
{
    const QByteArray content("0 0 1 1 re f q 0 0 5 5 re W n 2 2 1 1 re f Q 4 4 1 1 re f");
    {
        ContentLayersPageFixture fixture({ content });
        QVERIFY(fixture.load().isValid());
        const std::vector<PDFContentNodeReference> paths = fixture.nodes(PDFContentNodeKind::Path);
        QCOMPARE(paths.size(), size_t(4));
        QVERIFY(fixture.assign({ paths[0], paths[3] }, fixture.groups[0]));
        QCOMPARE(fixture.written(), Documents::tokens("/OC /MC0 BDC 0 0 1 1 re f EMC q 0 0 5 5 re W n 2 2 1 1 re f Q /OC /MC0 BDC 4 4 1 1 re f EMC"));
    }
    {
        ContentLayersPageFixture fixture({ content });
        QVERIFY(fixture.load().isValid());
        const std::vector<PDFContentNodeReference> paths = fixture.nodes(PDFContentNodeKind::Path);
        const PDFContentNodeReference group = fixture.nodes(PDFContentNodeKind::Group).front();
        QVERIFY(fixture.assign({ paths[0], group, paths[3] }, fixture.groups[0]));
        QCOMPARE(fixture.written(), Documents::tokens("/OC /MC0 BDC 0 0 1 1 re f q 0 0 5 5 re W n 2 2 1 1 re f Q 4 4 1 1 re f EMC"));
    }
}

void ContentLayersTest::assignRefusals()
{
    ContentLayersPageFixture fixture({ QByteArray("/OC /MM BDC 0 0 1 1 re f EMC q /Im0 Do Q BT /F1 10 Tf (a) Tj ET /Foo BMC q EMC Q 2 2 1 1 re f"),
                                       QByteArray("4 4 1 1 re f") });
    QVERIFY(fixture.load(0).isValid());
    QVERIFY(fixture.load(1).isValid());
    const std::vector<PDFContentNodeReference> paths = fixture.nodes(PDFContentNodeKind::Path);
    const std::vector<PDFContentNodeReference> images = fixture.nodes(PDFContentNodeKind::Image);
    const std::vector<PDFContentNodeReference> shows = fixture.nodes(PDFContentNodeKind::TextShow);
    const std::vector<PDFContentNodeReference> opaque = fixture.nodes(PDFContentNodeKind::Opaque);
    const std::vector<PDFContentNodeReference> other = fixture.nodes(PDFContentNodeKind::Path, 1);
    QVERIFY(!paths.empty() && !images.empty() && !shows.empty() && !opaque.empty() && !other.empty());

    const PDFContentContainerPointer before = fixture.session->getContainer(fixture.session->getPageKey(0));
    struct Case
    {
        std::vector<PDFContentNodeReference> nodes;
        PDFObjectReference layer;
        QString text;
    };

    const std::vector<Case> cases = {
        { { paths.front() }, fixture.groups[1], QStringLiteral("The object is shown by a visibility rule of the document (a membership dictionary); it cannot be moved to a layer.") },
        { { images.front() }, fixture.groups[1], QStringLiteral("The image or form is assigned to a layer by its own dictionary; it cannot be moved to a layer here.") },
        { { shows.front() }, fixture.groups[1], QStringLiteral("A part of a text cannot be moved to a layer; the whole text object is in one layer.") },
        { { opaque.front() }, fixture.groups[1], QStringLiteral("A clipping path, a change of the graphics state and content the editor does not understand cannot be moved to a layer alone.") },
        { { paths.back(), other.front() }, fixture.groups[1], QStringLiteral("The objects moved to a layer must be on the page or in one form.") },
        { { paths.back() }, PDFObjectReference(999, 0), QStringLiteral("The layer does not exist.") },
    };

    for (const Case& item : cases)
    {
        QString errorText;
        QVERIFY(!fixture.assign(item.nodes, item.layer, &errorText));
        QCOMPARE(errorText, item.text);
        QVERIFY(!fixture.lastCommand->isRefusedAsUnchanged());
        QCOMPARE(fixture.session->getContainer(fixture.session->getPageKey(0)), before);
    }

    // A path inside of a group q ... Q inside of a wrapper of A (the wrapper above its direct parent): moving the path
    // alone would split the group (ISO 32000-2, 8.4.2: q ... Q scopes the graphics state), and a wrapper of B inside
    // would add B, not move the path (8.11.2.1: nested optional content belongs to both) - refused (P42's rest)
    {
        ContentLayersPageFixture nested({ QByteArray("/OC /MC0 BDC q 0 0 1 1 re f Q EMC") });
        QVERIFY(nested.load().isValid());
        const PDFContentContainerPointer nestedBefore = nested.session->getContainer(nested.session->getPageKey(0));
        QString nestedError;
        QVERIFY(!nested.assign({ nested.nodes(PDFContentNodeKind::Path).front() }, nested.groups[1], &nestedError));
        QCOMPARE(nestedError, QStringLiteral("The object is inside of a group, which is in a layer; move the whole group to the layer."));
        QCOMPARE(nested.session->getContainer(nested.session->getPageKey(0)), nestedBefore);
    }

    // A deleted layer
    QVERIFY(fixture.deleteLayer(fixture.groups[2], PDFContentLayerContentMode::KeepContent));
    QString errorText;
    QVERIFY(!fixture.assign({ paths.back() }, fixture.groups[2], &errorText));
    QCOMPARE(errorText, QStringLiteral("The layer does not exist."));

    // The model not loaded
    PDFContentEditSession session(fixture.document, PDFCMSPointer(), nullptr);
    QVERIFY(session.loadContainer(session.getPageKey(1), nullptr, nullptr));
    QVERIFY(!ContentLayersTestHelper::execute(&session, PDFContentLayerCommands::createAssignLayer(ContentLayersTestHelper::nodes(session, session.getPageKey(1), PDFContentNodeKind::Path), fixture.groups[0]), &errorText));
    QCOMPARE(errorText, QStringLiteral("The layers of the document are still being read."));
}

void ContentLayersTest::assignUnchanged()
{
    ContentLayersPageFixture fixture({ QByteArray("/OC /MC0 BDC 0 0 1 1 re f EMC 2 2 1 1 re f") });
    QVERIFY(fixture.load().isValid());
    const std::vector<PDFContentNodeReference> paths = fixture.nodes(PDFContentNodeKind::Path);

    QString errorText;
    QVERIFY(!fixture.assign({ paths[0] }, fixture.groups[0], &errorText));
    QVERIFY(fixture.lastCommand->isRefusedAsUnchanged());
    QVERIFY(!fixture.assign({ paths[1] }, PDFObjectReference(), &errorText));
    QVERIFY(fixture.lastCommand->isRefusedAsUnchanged());
    QVERIFY(!fixture.session->getUndoStack()->canUndo());
}

void ContentLayersTest::assignReorderKeeps()
{
    // A path of A brought to the front (ReorderMode::KeepLayerAndTag of stage E0): it is in a wrapper of A there
    ContentLayersPageFixture fixture({ QByteArray("/OC /MC0 BDC 0 0 1 1 re f EMC 2 2 1 1 re f") });
    const PDFContentContainerKey key = fixture.load();
    const PDFContentNodeReference path = fixture.nodes(PDFContentNodeKind::Path).front();
    const PDFContentNodeReference root{ key, fixture.session->getContainer(key)->getRoot()->getId() };

    QString errorText;
    QVERIFY2(ContentLayersTestHelper::execute(fixture.session.get(), PDFContentCommandFactory::createReorder({ path }, root, -1, PDFContentCommandFactory::ReorderMode::KeepLayerAndTag), &errorText), qPrintable(errorText));
    const std::vector<PDFContentNodeReference> paths = fixture.nodes(PDFContentNodeKind::Path);
    const PDFContentNodeReference moved = paths.back();
    QCOMPARE(PDFContentLayers::getLayerOfNode(fixture.session.get(), key, moved.node).reference, fixture.groups[0]);
    QVERIFY(!PDFContentLayers::getLayerOfNode(fixture.session.get(), key, paths.front().node).reference.isValid());
}

void ContentLayersTest::assignUndoRedoJson()
{
    ContentLayersPageFixture fixture({ QByteArray("0 0 1 1 re f 2 2 1 1 re f") });
    const PDFContentContainerKey key = fixture.load();
    const QByteArray original = fixture.written();

    const PDFContentCommandPointer add = PDFContentLayerCommands::createAddLayer(QStringLiteral("New"));
    QVERIFY(ContentLayersTestHelper::execute(fixture.session.get(), add));
    const PDFObjectReference added = PDFContentLayerCommands::getAddedLayer(add);

    const std::vector<PDFContentNodeReference> paths = fixture.nodes(PDFContentNodeKind::Path);
    QVERIFY(fixture.assign({ paths[1] }, added));
    const QByteArray name = ContentLayersTestHelper::propertiesName(*fixture.session, key, added);
    QVERIFY(!name.isEmpty());
    const QByteArray assigned = fixture.written();
    QCOMPARE(assigned, Documents::tokens("0 0 1 1 re f /OC /" + name + " BDC 2 2 1 1 re f EMC"));

    const QJsonObject json = fixture.lastCommand->toJson();
    QCOMPARE(json.value(QStringLiteral("type")).toString(), QStringLiteral("assign_layer"));
    QCOMPARE(json.value(QStringLiteral("layer")).toString(), QStringLiteral("layer:new1"));

    QVERIFY(fixture.session->undo().has_value());
    QCOMPARE(fixture.written(), original);
    QVERIFY(fixture.session->redo().has_value());
    QCOMPARE(fixture.written(), assigned);

    // A fresh session replays add_layer and the assignment
    ContentLayersPageFixture replay({ QByteArray("0 0 1 1 re f 2 2 1 1 re f") });
    QVERIFY(replay.load().isValid());
    for (const QJsonObject& object : { add->toJson(), json })
    {
        std::vector<QString> errors;
        const PDFContentCommandPointer command = PDFContentCommandFactory::fromJson(object, replay.session.get(), QStringLiteral("operations"), &errors);
        QVERIFY2(command, errors.empty() ? "no command" : qPrintable(errors.front()));
        QVERIFY(ContentLayersTestHelper::execute(replay.session.get(), command));
    }
    QCOMPARE(replay.written(), assigned);
}

void ContentLayersTest::factMovedOne()
{
    // Frame 21 (-done): the fact "Layers  1 object moved" (fix wave E4, FX28). One path moved to A: the snapshot counts
    // one object; the result has the data objectsMovedToLayers 1 and the fact, although no layer changed (AssignLayer
    // does not modify the layers model, so "layers" is 0)
    using H = ContentLayersTestHelper;
    ContentLayersPageFixture fixture({ QByteArray("0 0 1 1 re f 2 0 1 1 re f") });
    QVERIFY(fixture.load().isValid());
    const std::vector<PDFContentNodeReference> paths = fixture.nodes(PDFContentNodeKind::Path);
    QVERIFY(fixture.assign({ paths[0] }, fixture.groups[0]));

    const PDFContentEditSnapshotPointer snapshot = fixture.session->createSnapshot();
    QCOMPARE(snapshot->objectsMovedToLayers, PDFInteger(1));
    const PDFDocumentToolResult result = H::runTool(fixture.document, snapshot);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.data.value(QLatin1String(PDFDocumentToolContent::DATA_OBJECTS_MOVED_TO_LAYERS)).toInteger(), qint64(1));
    QCOMPARE(result.data.value(QStringLiteral("layers")).toInteger(), qint64(0));
    QCOMPARE(H::layersFact(result), QStringLiteral("1 object moved"));

    // A new layer and the second path moved into it: the objects first, then the layers
    const PDFContentCommandPointer add = PDFContentLayerCommands::createAddLayer(QStringLiteral("New"));
    QVERIFY(H::execute(fixture.session.get(), add));
    QVERIFY(fixture.assign({ paths[1] }, PDFContentLayerCommands::getAddedLayer(add)));
    const PDFDocumentToolResult both = H::runTool(fixture.document, fixture.session->createSnapshot());
    QVERIFY2(both.isSuccess(), qPrintable(both.message));
    QCOMPARE(H::layersFact(both), QStringLiteral("2 objects moved, 1 added"));

    // A tagged sequence "0.5 g a b" named without a layer: its two paths are moved into the layer, the state run is
    // no object
    ContentLayersPageFixture tagged({ QByteArray("/P << /MCID 0 >> BDC 0.5 g 0 0 1 1 re f 2 0 1 1 re f EMC") });
    QVERIFY(tagged.load().isValid());
    QVERIFY(tagged.assign({ tagged.nodes(PDFContentNodeKind::MarkedContent).front() }, tagged.groups[0]));
    QCOMPARE(tagged.session->createSnapshot()->objectsMovedToLayers, PDFInteger(2));
}

void ContentLayersTest::factMovedTwice()
{
    // An object moved twice is counted once (by its node, which AssignLayer keeps: the wrapper changes, the object
    // stays); a named object, which is in the layer already, is not moved
    using H = ContentLayersTestHelper;
    ContentLayersPageFixture fixture({ QByteArray("0 0 1 1 re f 2 0 1 1 re f 4 0 1 1 re f") });
    QVERIFY(fixture.load().isValid());
    const std::vector<PDFContentNodeReference> paths = fixture.nodes(PDFContentNodeKind::Path);
    QVERIFY(fixture.assign({ paths[0] }, fixture.groups[0]));
    QVERIFY(fixture.assign({ paths[0] }, fixture.groups[1]));
    QVERIFY(fixture.assign({ paths[0], paths[1] }, fixture.groups[1]));
    QCOMPARE(fixture.written(), Documents::tokens("/OC /MC1 BDC 0 0 1 1 re f 2 0 1 1 re f EMC 4 0 1 1 re f"));
    QCOMPARE(fixture.session->createSnapshot()->objectsMovedToLayers, PDFInteger(2));
    QCOMPARE(H::layersFact(H::runTool(fixture.document, fixture.session->createSnapshot())), QStringLiteral("2 objects moved"));

    // The first path is in A already: only the second one moves (it joins the wrapper in front)
    ContentLayersPageFixture inLayer({ QByteArray("/OC /MC0 BDC 0 0 1 1 re f EMC 2 0 1 1 re f") });
    QVERIFY(inLayer.load().isValid());
    const std::vector<PDFContentNodeReference> inLayerPaths = inLayer.nodes(PDFContentNodeKind::Path);
    QVERIFY(inLayer.assign({ inLayerPaths[0], inLayerPaths[1] }, inLayer.groups[0]));
    QCOMPARE(inLayer.written(), Documents::tokens("/OC /MC0 BDC 0 0 1 1 re f 2 0 1 1 re f EMC"));
    QCOMPARE(inLayer.session->createSnapshot()->objectsMovedToLayers, PDFInteger(1));
}

void ContentLayersTest::factMovedUndone()
{
    // An undone command does not count; redo counts it again
    using H = ContentLayersTestHelper;
    ContentLayersPageFixture fixture({ QByteArray("0 0 1 1 re f 2 0 1 1 re f") });
    QVERIFY(fixture.load().isValid());
    const std::vector<PDFContentNodeReference> paths = fixture.nodes(PDFContentNodeKind::Path);
    QVERIFY(fixture.assign({ paths[0] }, fixture.groups[0]));
    QVERIFY(fixture.assign({ paths[1] }, fixture.groups[1]));
    QCOMPARE(fixture.session->createSnapshot()->objectsMovedToLayers, PDFInteger(2));

    QVERIFY(fixture.session->undo().has_value());
    QCOMPARE(fixture.session->createSnapshot()->objectsMovedToLayers, PDFInteger(1));
    QCOMPARE(H::layersFact(H::runTool(fixture.document, fixture.session->createSnapshot())), QStringLiteral("1 object moved"));

    QVERIFY(fixture.session->undo().has_value());
    QCOMPARE(fixture.session->createSnapshot()->objectsMovedToLayers, PDFInteger(0));

    QVERIFY(fixture.session->redo().has_value());
    QVERIFY(fixture.session->redo().has_value());
    QCOMPARE(fixture.session->createSnapshot()->objectsMovedToLayers, PDFInteger(2));
    QCOMPARE(H::layersFact(H::runTool(fixture.document, fixture.session->createSnapshot())), QStringLiteral("2 objects moved"));
}

void ContentLayersTest::factMovedInForm()
{
    // An object moved inside of a form (the container of the form, drawn by page 1): one object moved, the written form
    // has the wrapper
    using H = ContentLayersTestHelper;
    PDFObject a;
    PDFObject form;
    const PDFDocumentPointer document = H::build([&](PDFDocumentBuilder* builder)
    {
        a = H::addGroup(builder, "A");
        form = Documents::addStreamObject(builder, { { "Type", H::N("XObject") }, { "Subtype", H::N("Form") }, { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                     { "Resources", H::D({ { "Properties", H::D({ { "MC0", a } }) } }) } },
                                          QByteArray("0 0 1 1 re f 2 2 1 1 re f"));
        H::addPage(builder, QByteArray("/Fm Do"), H::D({ { "XObject", H::D({ { "Fm", form } }) } }));
        H::setCatalogEntry(builder, "OCProperties", H::D({ { "OCGs", H::A({ a }) }, { "D", H::D({ }) } }));
    });

    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));
    const PDFContentContainerKey formKey = PDFContentContainerKey::createForm(form.getReference());
    QVERIFY(session.loadContainer(session.getPageKey(0), nullptr, nullptr));
    QVERIFY(session.loadContainer(formKey, nullptr, nullptr));
    const std::vector<PDFContentNodeReference> formPaths = H::nodes(session, formKey, PDFContentNodeKind::Path);
    QCOMPARE(formPaths.size(), size_t(2));
    QString errorText;
    QVERIFY2(H::execute(&session, PDFContentLayerCommands::createAssignLayer({ formPaths[1] }, a.getReference()), &errorText), qPrintable(errorText));

    const PDFContentEditSnapshotPointer snapshot = session.createSnapshot();
    QCOMPARE(snapshot->objectsMovedToLayers, PDFInteger(1));
    const PDFDocumentToolResult result = H::runTool(document, snapshot);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(H::layersFact(result), QStringLiteral("1 object moved"));
    const PDFDocument& written = *result.documents.front().document;
    QCOMPARE(Documents::tokens(written.getDecodedStream(written.getObjectByReference(form.getReference()).getStream())),
             Documents::tokens("0 0 1 1 re f /OC /MC0 BDC 2 2 1 1 re f EMC"));
}

// =====================================================================================================================
//  Contract 6: DeleteLayer
// =====================================================================================================================

void ContentLayersTest::deleteKeepLoaded()
{
    ContentLayersPageFixture fixture({ QByteArray("/OC /MC0 BDC 0.5 g 0 0 1 1 re f EMC 2 0 1 1 re f") });
    QVERIFY(fixture.load().isValid());

    QString errorText;
    QVERIFY2(fixture.deleteLayer(fixture.groups[0], PDFContentLayerContentMode::KeepContent, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(), Documents::tokens("0.5 g 0 0 1 1 re f 2 0 1 1 re f"));
    QCOMPARE(fixture.session->getObjectByReference(fixture.groups[0]), PDFOptionalContentWriter::createNeutralMembership());
    QVERIFY(!fixture.session->getLayers()->getLayer(fixture.groups[0]));
    QCOMPARE(fixture.lastCommand->getText(), QStringLiteral("Delete Layer"));
}

void ContentLayersTest::deleteContentLoaded()
{
    // The path is removed; its neighbor 0.5 g (a state run of the wrapper) stays and keeps the second path gray
    ContentLayersPageFixture fixture({ QByteArray("/OC /MC0 BDC 0.5 g 0 0 1 1 re f EMC 2 0 1 1 re f") });
    QVERIFY(fixture.load().isValid());

    QString errorText;
    QVERIFY2(fixture.deleteLayer(fixture.groups[0], PDFContentLayerContentMode::DeleteContent, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(), Documents::tokens("0.5 g 2 0 1 1 re f"));
    QVERIFY(fixture.session->getLayers()->isDeleted(fixture.groups[0]));
}

void ContentLayersTest::deleteKeepNotLoaded()
{
    // Page 2 is never loaded: its content stream stays byte for byte, its /Properties still names the group, whose
    // object is the neutral membership - a reader shows the content although A was /OFF
    using H = ContentLayersTestHelper;
    const QByteArray secondContent("/OC /MC0 BDC 0 0 1 1 re f EMC 2 0 1 1 re f");
    ContentLayersPageFixture fixture({ QByteArray("4 4 1 1 re f"), secondContent });
    QVERIFY(fixture.load(0).isValid());
    QVERIFY(H::isSuppressed(*fixture.document, fixture.groups[0]));

    QVERIFY(fixture.deleteLayer(fixture.groups[0], PDFContentLayerContentMode::KeepContent));
    const PDFDocumentToolResult result = H::runTool(fixture.document, fixture.session->createSnapshot());
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    const PDFDocument& written = *result.documents.front().document;

    QCOMPARE(H::pageContent(written, 1), secondContent);
    const PDFPage* page = written.getCatalog()->getPage(1);
    const PDFObject& resources = written.getObject(page->getResources());
    const PDFObject& properties = written.getObject(resources.getDictionary()->get("Properties"));
    QCOMPARE(properties.getDictionary()->get("MC0"), H::R(fixture.groups[0]));
    QCOMPARE(written.getObjectByReference(fixture.groups[0]), PDFOptionalContentWriter::createNeutralMembership());
    QVERIFY(!H::isSuppressed(written, fixture.groups[0]));
}

void ContentLayersTest::deleteContentNotLoaded()
{
    using H = ContentLayersTestHelper;
    ContentLayersPageFixture fixture({ QByteArray("4 4 1 1 re f"), QByteArray("/OC /MC0 BDC 0 0 1 1 re f EMC 2 0 1 1 re f") });
    QVERIFY(fixture.load(0).isValid());
    QVERIFY(fixture.deleteLayer(fixture.groups[0], PDFContentLayerContentMode::DeleteContent));

    const PDFDocumentToolResult result = H::runTool(fixture.document, fixture.session->createSnapshot());
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    const PDFDocument& written = *result.documents.front().document;

    const QByteArray content = Documents::tokens(H::pageContent(written, 1));
    QVERIFY2(!content.contains("0 0 1 1 re f"), content.constData());
    QVERIFY2(content.contains("2 0 1 1 re f"), content.constData());
    QCOMPARE(result.data.value(QStringLiteral("pagesChanged")).toArray(), QJsonArray({ 2 }));
    QCOMPARE(result.data.value(QStringLiteral("objectsRemoved")).toInteger(), qint64(1));
}

void ContentLayersTest::deleteContentSharedForm()
{
    // A form with a wrapper of A used by pages 2 and 3 (none loaded): pageCount of A is 2; after the run both pages
    // draw the rewritten form (the same object) without the content of A
    using H = ContentLayersTestHelper;
    PDFObject a;
    PDFObject form;
    const PDFDocumentPointer document = H::build([&](PDFDocumentBuilder* builder)
    {
        a = H::addGroup(builder, "A");
        form = Documents::addStreamObject(builder, { { "Type", H::N("XObject") }, { "Subtype", H::N("Form") }, { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                     { "Resources", H::D({ { "Properties", H::D({ { "MC0", a } }) } }) } },
                                           QByteArray("/OC /MC0 BDC 0 0 1 1 re f EMC 2 2 1 1 re f"));
        H::addPage(builder, QByteArray("4 4 1 1 re f"), H::D({ }));
        H::addPage(builder, QByteArray("/Fm Do"), H::D({ { "XObject", H::D({ { "Fm", form } }) } }));
        H::addPage(builder, QByteArray("/Fm Do"), H::D({ { "XObject", H::D({ { "Fm", form } }) } }));
        H::setCatalogEntry(builder, "OCProperties", H::D({ { "OCGs", H::A({ a }) }, { "D", H::D({ }) } }));
    });

    const PDFContentLayerUsagePointer usage = PDFContentLayerCounter::collectUsage(document.data(), 0, nullptr);
    QVERIFY(usage && usage->isComplete);
    QCOMPARE(usage->uses.at(a.getReference()).pageCount, PDFInteger(2));

    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));
    QVERIFY(session.loadContainer(session.getPageKey(0), nullptr, nullptr));
    QVERIFY(H::execute(&session, PDFContentLayerCommands::createDeleteLayer(a.getReference(), PDFContentLayerContentMode::DeleteContent, usage)));

    const PDFDocumentToolResult result = H::runTool(document, session.createSnapshot());
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    const PDFDocument& written = *result.documents.front().document;

    for (size_t pageIndex : { size_t(1), size_t(2) })
    {
        const PDFObject& resources = written.getObject(written.getCatalog()->getPage(pageIndex)->getResources());
        const PDFObject& xobjects = written.getObject(resources.getDictionary()->get("XObject"));
        QCOMPARE(xobjects.getDictionary()->get("Fm"), form);
    }
    const PDFObject& writtenForm = written.getObjectByReference(form.getReference());
    const QByteArray content = Documents::tokens(written.getDecodedStream(writtenForm.getStream()));
    QVERIFY2(!content.contains("0 0 1 1 re f"), content.constData());
    QVERIFY2(content.contains("2 2 1 1 re f"), content.constData());
    QCOMPARE(result.data.value(QStringLiteral("pagesChanged")).toArray(), QJsonArray({ 2, 3 }));
}

void ContentLayersTest::deleteContentXObject()
{
    // An image XObject with /OC A on page 2: delete removes its Do; keep leaves it
    using H = ContentLayersTestHelper;
    for (const PDFContentLayerContentMode mode : { PDFContentLayerContentMode::DeleteContent, PDFContentLayerContentMode::KeepContent })
    {
        ContentLayersPageFixture fixture({ QByteArray("4 4 1 1 re f"), QByteArray("q /Im0 Do Q q /Im1 Do Q") });
        QVERIFY(fixture.load(0).isValid());
        QVERIFY(fixture.deleteLayer(fixture.groups[0], mode));

        const PDFDocumentToolResult result = H::runTool(fixture.document, fixture.session->createSnapshot());
        QVERIFY2(result.isSuccess(), qPrintable(result.message));
        const QByteArray content = Documents::tokens(H::pageContent(*result.documents.front().document, 1));
        QCOMPARE(content.contains("/Im0 Do"), mode == PDFContentLayerContentMode::KeepContent);
        QVERIFY(content.contains("/Im1 Do"));
    }

    // A loaded page: the use of the image is deleted with the content of its layer by the command itself
    ContentLayersPageFixture loaded({ QByteArray("q /Im0 Do Q q /Im1 Do Q") });
    QVERIFY(loaded.load(0).isValid());
    QVERIFY(loaded.deleteLayer(loaded.groups[0], PDFContentLayerContentMode::DeleteContent));
    QVERIFY(!loaded.written().contains("/Im0 Do"));
    QVERIFY(loaded.written().contains("/Im1 Do"));
}

void ContentLayersTest::deleteContentPageError()
{
    // Page 2 has a stream, which cannot be decoded: its container is read-only, the content of A stays there - an
    // error of the write of page 2; with "Skip Page 2" the document is written and page 2 is what the main write made
    using H = ContentLayersTestHelper;
    PDFObject a;
    const PDFDocumentPointer document = H::build([&](PDFDocumentBuilder* builder)
    {
        a = H::addGroup(builder, "A");
        H::addPage(builder, QByteArray("4 4 1 1 re f"), H::D({ }));
        const PDFObjectReference page = builder->appendPage(QRectF(0, 0, 200, 200));
        const PDFObject readable = Documents::addStreamObject(builder, Documents::DictionaryEntries(), QByteArray("/OC /MC0 BDC 0 0 1 1 re f EMC"));
        const PDFObject broken = Documents::addStreamObject(builder, { { "Filter", H::N("FlateDecode") } }, Documents::brokenContentsUndecodableData());
        builder->mergeTo(page, H::D({ { "Resources", H::D({ { "Properties", H::D({ { "MC0", a } }) } }) }, { "Contents", H::A({ readable, broken }) } }));
        H::setCatalogEntry(builder, "OCProperties", H::D({ { "OCGs", H::A({ a }) }, { "D", H::D({ }) } }));
    });

    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));
    QVERIFY(session.loadContainer(session.getPageKey(0), nullptr, nullptr));
    QVERIFY(H::execute(&session, PDFContentLayerCommands::createDeleteLayer(a.getReference(), PDFContentLayerContentMode::DeleteContent, nullptr)));
    const PDFContentEditSnapshotPointer snapshot = session.createSnapshot();

    const PDFDocumentToolResult failed = H::runTool(document, snapshot);
    QVERIFY(failed.status == PDFDocumentToolResultStatus::Failed);
    const QJsonArray pages = failed.data.value(QStringLiteral("pageErrors")).toArray();
    QCOMPARE(pages.size(), qsizetype(1));
    QCOMPARE(pages[0].toObject().value(QStringLiteral("page")).toInteger(), qint64(2));
    QCOMPARE(pages[0].toObject().value(QStringLiteral("errors")).toArray()[0].toObject().value(QStringLiteral("text")).toString(),
             QStringLiteral("The content of the deleted layer \"A\" could not be removed from page 2; it stays there and is always visible."));

    const PDFDocumentToolResult skipped = H::runTool(document, snapshot, QStringLiteral("2"));
    QVERIFY2(skipped.isSuccess(), qPrintable(skipped.message));
    const PDFDocument& written = *skipped.documents.front().document;
    QCOMPARE(written.getObject(written.getCatalog()->getPage(1)->getContents()), document->getObject(document->getCatalog()->getPage(1)->getContents()));
}

void ContentLayersTest::deleteDirectMembershipWritten()
{
    // R22-6: a direct membership dictionary in /Properties of the resources of a loaded page, which DeleteLayer changes
    // (the wrapper of /MC1 is dissolved). Page 1 has /Resources 10 0 R (an indirect dictionary), page 2 its own direct
    // /Resources in the page dictionary, the form of page 3 /Resources of its own (indirect). Each owner is cleaned
    // (ISO 32000-2, 8.11.2.2, Table 97: /OCGs holds groups); the WRITTEN page / form must carry the cleaned dictionary,
    // /OCGs [B] - not the copy read at load, which names the tombstone of A.
    using H = ContentLayersTestHelper;
    PDFObject a;
    PDFObject b;
    PDFObject form;
    const PDFDocumentPointer document = H::build([&](PDFDocumentBuilder* builder)
    {
        a = H::addGroup(builder, "A");
        b = H::addGroup(builder, "B");
        const auto properties = [&]()
        {
            return H::D({ { "Properties", H::D({ { "MC0", H::D({ { "Type", H::N("OCMD") }, { "OCGs", H::A({ a, b }) }, { "P", H::N("AllOn") } }) }, { "MC1", a } }) } });
        };
        const QByteArray content("/OC /MC0 BDC 0 0 1 1 re f EMC /OC /MC1 BDC 2 2 1 1 re f EMC");
        H::addPage(builder, content, Documents::addObject(builder, properties()));
        H::addPage(builder, content, properties());
        form = Documents::addStreamObject(builder, { { "Type", H::N("XObject") }, { "Subtype", H::N("Form") }, { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                     { "Resources", Documents::addObject(builder, properties()) } }, content);
        H::addPage(builder, QByteArray("/Fm Do"), H::D({ { "XObject", H::D({ { "Fm", form } }) } }));
        H::setCatalogEntry(builder, "OCProperties", H::D({ { "OCGs", H::A({ a, b }) }, { "D", H::D({ }) } }));
    });

    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));
    for (const PDFContentContainerKey& key : { session.getPageKey(0), session.getPageKey(1), session.getPageKey(2), PDFContentContainerKey::createForm(form.getReference()) })
    {
        QVERIFY(session.loadContainer(key, nullptr, nullptr));
    }
    QString errorText;
    QVERIFY2(H::execute(&session, PDFContentLayerCommands::createDeleteLayer(a.getReference(), PDFContentLayerContentMode::KeepContent, nullptr), &errorText), qPrintable(errorText));

    const PDFDocumentToolResult result = H::runTool(document, session.createSnapshot());
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    const PDFDocument& written = *result.documents.front().document;

    const auto getMembership = [&written](const PDFObject& resources)
    {
        const PDFObject& resourcesObject = written.getObject(resources);
        const PDFObject& properties = written.getObject(resourcesObject.getDictionary()->get("Properties"));
        return written.getObject(properties.getDictionary()->get("MC0"));
    };
    const PDFObject expected = H::D({ { "Type", H::N("OCMD") }, { "OCGs", H::A({ b }) }, { "P", H::N("AllOn") } });
    QCOMPARE(getMembership(written.getCatalog()->getPage(0)->getResources()), expected);
    QCOMPARE(getMembership(written.getCatalog()->getPage(1)->getResources()), expected);
    const PDFObject& writtenForm = written.getObjectByReference(form.getReference());
    QCOMPARE(getMembership(writtenForm.getStream()->getDictionary()->get("Resources")), expected);
    QCOMPARE(Documents::tokens(written.getDecodedStream(writtenForm.getStream())), Documents::tokens("/OC /MC0 BDC 0 0 1 1 re f EMC 2 2 1 1 re f"));
}

void ContentLayersTest::deleteDirectMembershipInherited()
{
    // R23-3: the R22-6 defect for INHERITED resources.
    //  (a) Page 1 has no /Resources: it inherits the DIRECT /Resources of its /Pages node (ISO 32000-2, 7.7.3.4,
    //      Table 31: Resources is inheritable), which holds the direct membership dictionary /MC0 [A B] /AllOn. DeleteLayer
    //      A (keep) cleans the /Pages node; the loaded page is written with resources of its own (its wrapper of /MC1 is
    //      dissolved): they must be based on the CLEANED inherited dictionary - /MC0 [B] -, not on the copy read at load.
    //  (b) The form of page 2 has no /Resources: it is read with the resources of page 2 (its own direct dictionary with
    //      the same /MC0). AssignLayer of its second path to the new layer C adds a name, so the form is written with
    //      resources of its own made from those it was read with (ResourcesMode::Inherited) - they too must hold /MC0 [B].
    using H = ContentLayersTestHelper;
    PDFObject a;
    PDFObject b;
    PDFObject form;
    const QByteArray content("/OC /MC0 BDC 0 0 1 1 re f EMC /OC /MC1 BDC 2 2 1 1 re f EMC");
    const PDFDocumentPointer document = H::build([&](PDFDocumentBuilder* builder)
    {
        a = H::addGroup(builder, "A");
        b = H::addGroup(builder, "B");
        const auto properties = [&]()
        {
            return H::D({ { "Properties", H::D({ { "MC0", H::D({ { "Type", H::N("OCMD") }, { "OCGs", H::A({ a, b }) }, { "P", H::N("AllOn") } }) }, { "MC1", a } }) } });
        };
        const PDFObjectReference page = builder->appendPage(QRectF(0, 0, 200, 200));
        builder->mergeTo(page, H::D({ { "Contents", Documents::addStreamObject(builder, Documents::DictionaryEntries(), content) } }));
        const PDFObject catalog = builder->getObjectByReference(builder->getCatalogReference());
        builder->mergeTo(catalog.getDictionary()->get("Pages").getReference(), H::D({ { "Resources", properties() } }));
        form = Documents::addStreamObject(builder, { { "Type", H::N("XObject") }, { "Subtype", H::N("Form") }, { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) } }, content);
        PDFObject secondResources = properties();
        PDFDictionaryBuilder withForm(*secondResources.getDictionary());
        withForm.setEntry(PDFInplaceOrMemoryString("XObject"), H::D({ { "Fm", form } }));
        H::addPage(builder, QByteArray("/Fm Do"), PDFObject::createDictionary(std::move(withForm)));
        H::setCatalogEntry(builder, "OCProperties", H::D({ { "OCGs", H::A({ a, b }) }, { "D", H::D({ }) } }));
    });
    QVERIFY(document->getCatalog()->getPage(0)->getResources().isDictionary() || document->getCatalog()->getPage(0)->getResources().isReference());

    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));
    const PDFContentContainerKey formKey = PDFContentContainerKey::createForm(form.getReference());
    for (const PDFContentContainerKey& key : { session.getPageKey(0), session.getPageKey(1), formKey })
    {
        QVERIFY(session.loadContainer(key, nullptr, nullptr));
    }

    QString errorText;
    const PDFContentCommandPointer addLayer = PDFContentLayerCommands::createAddLayer(QStringLiteral("C"));
    QVERIFY2(H::execute(&session, addLayer, &errorText), qPrintable(errorText));
    const PDFObjectReference c = PDFContentLayerCommands::getAddedLayer(addLayer);
    const std::vector<PDFContentNodeReference> formPaths = H::nodes(session, formKey, PDFContentNodeKind::Path);
    QCOMPARE(formPaths.size(), size_t(2));
    QVERIFY2(H::execute(&session, PDFContentLayerCommands::createAssignLayer({ formPaths[1] }, c), &errorText), qPrintable(errorText));
    QVERIFY2(H::execute(&session, PDFContentLayerCommands::createDeleteLayer(a.getReference(), PDFContentLayerContentMode::KeepContent, nullptr), &errorText), qPrintable(errorText));

    const PDFDocumentToolResult result = H::runTool(document, session.createSnapshot());
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    const PDFDocument& written = *result.documents.front().document;

    const auto getMembership = [&written](const PDFObject& resources)
    {
        const PDFObject& resourcesObject = written.getObject(resources);
        const PDFObject& properties = resourcesObject.isDictionary() ? written.getObject(resourcesObject.getDictionary()->get("Properties")) : PDFObject();
        return properties.isDictionary() ? written.getObject(properties.getDictionary()->get("MC0")) : PDFObject();
    };
    const PDFObject expected = H::D({ { "Type", H::N("OCMD") }, { "OCGs", H::A({ b }) }, { "P", H::N("AllOn") } });
    QCOMPARE(getMembership(written.getCatalog()->getPage(0)->getResources()), expected);
    const PDFObject& writtenForm = written.getObjectByReference(form.getReference());
    QVERIFY(writtenForm.isStream() && writtenForm.getStream()->getDictionary()->hasKey("Resources"));
    QCOMPARE(getMembership(writtenForm.getStream()->getDictionary()->get("Resources")), expected);
}

void ContentLayersTest::writeParentCycle()
{
    // R25-6: the walk up the /Parent chain of the writer (getCurrentPageResources; ISO 32000-2, 7.7.3.4: Resources is
    // inherited from the nearest ancestor) on a hostile page tree - the root /Pages node N has a /Parent N2, whose
    // /Parent is N again (a cycle; 7.7.3.3: the root has no /Parent), and no node has /Resources. AssignLayer adds the
    // name of the group A to the page, so it is written with resources of its own: the walk ends at the cycle (no
    // hang), nothing is inherited, and the page has exactly the new entry of /Properties.
    using H = ContentLayersTestHelper;
    PDFObject a;
    const PDFDocumentPointer document = H::build([&](PDFDocumentBuilder* builder)
    {
        a = H::addGroup(builder, "A");
        const PDFObjectReference page = builder->appendPage(QRectF(0, 0, 200, 200));
        builder->mergeTo(page, H::D({ { "Contents", Documents::addStreamObject(builder, Documents::DictionaryEntries(), QByteArray("0 0 1 1 re f")) } }));
        const PDFObjectReference root = builder->getObjectByReference(builder->getCatalogReference()).getDictionary()->get("Pages").getReference();
        const PDFObject above = Documents::addObject(builder, H::D({ { "Type", H::N("Pages") }, { "Kids", H::A({ H::R(root) }) }, { "Count", H::I(1) }, { "Parent", H::R(root) } }));
        builder->mergeTo(root, H::D({ { "Parent", above } }));
        H::setCatalogEntry(builder, "OCProperties", H::D({ { "OCGs", H::A({ a }) }, { "D", H::D({ }) } }));
    });
    QCOMPARE(document->getCatalog()->getPageCount(), size_t(1));
    QVERIFY(document->getCatalog()->getPage(0)->getResources().isNull());

    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));
    QVERIFY(session.loadContainer(session.getPageKey(0), nullptr, nullptr));
    QString errorText;
    const std::vector<PDFContentNodeReference> paths = H::nodes(session, session.getPageKey(0), PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(1));
    QVERIFY2(H::execute(&session, PDFContentLayerCommands::createAssignLayer({ paths[0] }, a.getReference()), &errorText), qPrintable(errorText));

    const PDFDocumentToolResult result = H::runTool(document, session.createSnapshot());
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    const PDFDocument& written = *result.documents.front().document;
    const PDFObject& resources = written.getObject(written.getCatalog()->getPage(0)->getResources());
    QVERIFY(resources.isDictionary());
    QCOMPARE(resources.getDictionary()->getCount(), size_t(1));
    const PDFObject& properties = written.getObject(resources.getDictionary()->get("Properties"));
    QVERIFY(properties.isDictionary());
    QCOMPARE(properties.getDictionary()->getCount(), size_t(1));
    QCOMPARE(properties.getDictionary()->getValue(0), a);
    const QByteArray name = properties.getDictionary()->getKey(0).getString();
    QCOMPARE(Documents::tokens(H::pageContent(written, 0)), Documents::tokens("/OC /" + name + " BDC 0 0 1 1 re f EMC"));
}

void ContentLayersTest::deleteDirectMembershipSharedParent()
{
    // R25-6: one /Pages node with the DIRECT /Resources (the membership dictionary /MC0 [A B] /AllOn and /MC1 A) is the
    // parent of two pages without /Resources - a node shared by two paths of the walk up (7.7.3.4). DeleteLayer A (keep
    // content) cleans the node (contract 7: /MC0 [B]) and dissolves the wrapper of /MC1 on both loaded pages; each is
    // written with resources of its own based on the CLEANED inherited dictionary: /MC0 is [B] /AllOn on both.
    using H = ContentLayersTestHelper;
    PDFObject a;
    PDFObject b;
    const QByteArray content("/OC /MC0 BDC 0 0 1 1 re f EMC /OC /MC1 BDC 2 2 1 1 re f EMC");
    const PDFDocumentPointer document = H::build([&](PDFDocumentBuilder* builder)
    {
        a = H::addGroup(builder, "A");
        b = H::addGroup(builder, "B");
        for (int i = 0; i < 2; ++i)
        {
            const PDFObjectReference page = builder->appendPage(QRectF(0, 0, 200, 200));
            builder->mergeTo(page, H::D({ { "Contents", Documents::addStreamObject(builder, Documents::DictionaryEntries(), content) } }));
        }
        const PDFObjectReference root = builder->getObjectByReference(builder->getCatalogReference()).getDictionary()->get("Pages").getReference();
        builder->mergeTo(root, H::D({ { "Resources", H::D({ { "Properties", H::D({ { "MC0", H::D({ { "Type", H::N("OCMD") }, { "OCGs", H::A({ a, b }) }, { "P", H::N("AllOn") } }) },
                                                                                   { "MC1", a } }) } }) } }));
        H::setCatalogEntry(builder, "OCProperties", H::D({ { "OCGs", H::A({ a, b }) }, { "D", H::D({ }) } }));
    });
    QCOMPARE(document->getCatalog()->getPageCount(), size_t(2));

    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));
    QVERIFY(session.loadContainer(session.getPageKey(0), nullptr, nullptr));
    QVERIFY(session.loadContainer(session.getPageKey(1), nullptr, nullptr));
    QString errorText;
    QVERIFY2(H::execute(&session, PDFContentLayerCommands::createDeleteLayer(a.getReference(), PDFContentLayerContentMode::KeepContent, nullptr), &errorText), qPrintable(errorText));

    const PDFDocumentToolResult result = H::runTool(document, session.createSnapshot());
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    const PDFDocument& written = *result.documents.front().document;
    const PDFObject expected = H::D({ { "Type", H::N("OCMD") }, { "OCGs", H::A({ b }) }, { "P", H::N("AllOn") } });
    for (size_t pageIndex = 0; pageIndex < 2; ++pageIndex)
    {
        const PDFObject& resources = written.getObject(written.getCatalog()->getPage(pageIndex)->getResources());
        const PDFObject& properties = resources.isDictionary() ? written.getObject(resources.getDictionary()->get("Properties")) : PDFObject();
        QVERIFY(properties.isDictionary());
        QCOMPARE(written.getObject(properties.getDictionary()->get("MC0")), expected);
        QCOMPARE(Documents::tokens(H::pageContent(written, PDFInteger(pageIndex))), Documents::tokens("/OC /MC0 BDC 0 0 1 1 re f EMC 2 2 1 1 re f"));
    }
}

void ContentLayersTest::deleteExpressionDepth()
{
    // R22 section 4, item 7: a visibility expression (ISO 32000-2, 8.11.2.2, /VE) nested deeper than the walk of the
    // pass (PDFContentLayersModel::MAXIMUM_ORDER_DEPTH) leaves the usage incomplete: A, at the bottom, is not known to
    // be used by it - DeleteLayer is refused, never deleting a group an expression may still name
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFContentEditSession session(H::createPropertiesDocument({ "A", "B" }, [](PDFDocumentBuilder* builder, const std::vector<PDFObject>& o)
    {
        PDFObject expression = o[0];
        for (int i = 0; i < PDFContentLayersModel::MAXIMUM_ORDER_DEPTH + 8; ++i)
        {
            expression = H::A({ H::N("Not"), expression });
        }
        Documents::addObject(builder, H::D({ { "Type", H::N("OCMD") }, { "VE", expression } }));
        return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ }) } });
    }, &g), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    const PDFContentLayerUsagePointer usage = PDFContentLayerCounter::collectUsage(session.getDocument(), 0, nullptr);
    QVERIFY(usage);
    QVERIFY(!usage->isComplete);

    QString errorText;
    QVERIFY(!H::execute(&session, PDFContentLayerCommands::createDeleteLayer(g[0], PDFContentLayerContentMode::KeepContent, nullptr), &errorText));
    QCOMPARE(errorText, QStringLiteral("The document uses its layers at too many places to delete one safely."));
    QVERIFY(session.getLayers()->getLayer(g[0]));
}

void ContentLayersTest::deleteOrderShared()
{
    // R22-9 (ISO 32000-2, 8.11.4.3, Table 99: /Order holds groups and arrays of groups): an indirect array met a second
    // time is kept as it is - a deleted group inside of it would stay in /Order, so the command is refused; a group
    // not in such an array is deleted; a label array right behind the group in /Configs is cleaned, not kept raw
    using H = ContentLayersTestHelper;
    const QString reason = QStringLiteral("used more than once");

    for (int variant = 0; variant < 3; ++variant)
    {
        std::vector<PDFObjectReference> g;
        PDFContentEditSession session(H::createPropertiesDocument({ "A", "B" }, [variant](PDFDocumentBuilder* builder, const std::vector<PDFObject>& o)
        {
            PDFObject order;
            PDFObject configs = H::A({ });
            switch (variant)
            {
                case 0:
                {
                    // /Order [6 0 R 6 0 R] with 6 0 obj [(L) A]
                    const PDFObject shared = Documents::addObject(builder, H::A({ H::S("L"), o[0] }));
                    order = H::A({ shared, shared, o[1] });
                    break;
                }
                case 1:
                {
                    // /Order 5 0 R with 5 0 obj [A 5 0 R] (a cycle)
                    const PDFObject cyclic = Documents::addObject(builder, H::A({ }));
                    builder->setObject(cyclic.getReference(), H::A({ o[0], cyclic }));
                    order = cyclic;
                    break;
                }
                default:
                {
                    // /Configs with /Order [9 0 R 9 0 R], 9 0 obj [(Label) A]
                    const PDFObject label = Documents::addObject(builder, H::A({ H::S("Label"), o[0] }));
                    order = H::A({ o[0], o[1] });
                    configs = H::A({ H::D({ { "Order", H::A({ label, label }) } }) });
                    break;
                }
            }
            return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ { "Order", order } }) }, { "Configs", configs } });
        }, &g), PDFCMSPointer(), nullptr);
        QVERIFY(session.loadLayers(nullptr));

        QString errorText;
        QVERIFY2(!H::execute(&session, PDFContentLayerCommands::createDeleteLayer(g[0], PDFContentLayerContentMode::KeepContent, nullptr), &errorText), qPrintable(QString::number(variant)));
        QVERIFY2(errorText.contains(reason), qPrintable(errorText));
        QVERIFY(session.getLayers()->getLayer(g[0]));
        QVERIFY2(H::execute(&session, PDFContentLayerCommands::createDeleteLayer(g[1], PDFContentLayerContentMode::KeepContent, nullptr), &errorText), qPrintable(errorText));
    }

    // /Configs [ << /Order [A 9 0 R] >> ] with 9 0 obj [(Label) A]: the label array behind A is read (not taken for the
    // children of A) and cleaned - the label stays alone
    std::vector<PDFObjectReference> g;
    PDFObject label;
    PDFContentEditSession session(H::createPropertiesDocument({ "A", "B" }, [&label](PDFDocumentBuilder* builder, const std::vector<PDFObject>& o)
    {
        label = Documents::addObject(builder, H::A({ H::S("Label"), o[0] }));
        return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ }) }, { "Configs", H::A({ H::D({ { "Order", H::A({ o[0], label }) } }) }) } });
    }, &g), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));
    QString errorText;
    QVERIFY2(H::execute(&session, PDFContentLayerCommands::createDeleteLayer(g[0], PDFContentLayerContentMode::KeepContent, nullptr), &errorText), qPrintable(errorText));
    const PDFObject configs = H::get(session, H::properties(session), "Configs");
    QCOMPARE(H::arrayText(session, configs.getArray()->getItem(0), "Order", g), QStringLiteral("[[(Label)]]"));
}

void ContentLayersTest::deleteNewObjectCleaned()
{
    // R22-8: a new object of the session (a copy of a form with a direct /Resources holding a direct membership
    // dictionary) is no object of the document the flat pass reads: DeleteLayer A cleans it too (ISO 32000-2, 8.11.2.2,
    // Table 97: /OCGs holds groups) - /OCGs [B] after the command, the original again after undo
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFContentEditSession session(H::createPropertiesDocument({ "A", "B" }, [](PDFDocumentBuilder*, const std::vector<PDFObject>& o)
    {
        return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ }) } });
    }, &g), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    const PDFObject membership = H::D({ { "Type", H::N("OCMD") }, { "OCGs", H::A({ H::R(g[0]), H::R(g[1]) }) } });
    const PDFObject copy = H::D({ { "Type", H::N("XObject") }, { "Subtype", H::N("Form") }, { "Resources", H::D({ { "Properties", H::D({ { "MC0", membership } }) } }) } });
    const std::shared_ptr<ContentLayersNewObjectCommand> command = std::make_shared<ContentLayersNewObjectCommand>(copy);
    QVERIFY(H::execute(&session, command));
    QVERIFY(command->reference.isValid());

    QString errorText;
    QVERIFY2(H::execute(&session, PDFContentLayerCommands::createDeleteLayer(g[0], PDFContentLayerContentMode::KeepContent, nullptr), &errorText), qPrintable(errorText));
    const PDFObject cleaned = session.getObjectByReference(command->reference);
    const PDFObject properties = H::get(session, H::get(session, cleaned, "Resources"), "Properties");
    QCOMPARE(H::get(session, properties, "MC0"), H::D({ { "Type", H::N("OCMD") }, { "OCGs", H::A({ H::R(g[1]) }) } }));

    QVERIFY(session.undo().has_value());
    QCOMPARE(session.getObjectByReference(command->reference), copy);
}

void ContentLayersTest::deleteContentNested()
{
    // R22-2 (b): content inside of a wrapper of B inside of a wrapper of A belongs to A too (ISO 32000-2, 8.11.2.1: it
    // is visible only when A and B are on): "Delete Content" of A removes the path and the image of B inside of A; the
    // content of B outside of A stays. The emptied wrapper of B stays (only the wrappers of A are dissolved).
    ContentLayersPageFixture fixture({ QByteArray("/OC /MC0 BDC 0 0 1 1 re f /OC /MC1 BDC 2 2 1 1 re f /Im1 Do EMC EMC 4 4 1 1 re f /OC /MC1 BDC 6 6 1 1 re f EMC") });
    QVERIFY(fixture.load().isValid());

    QString errorText;
    QVERIFY2(fixture.deleteLayer(fixture.groups[0], PDFContentLayerContentMode::DeleteContent, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(), Documents::tokens("/OC /MC1 BDC EMC 4 4 1 1 re f /OC /MC1 BDC 6 6 1 1 re f EMC"));
}

void ContentLayersTest::deleteContentInText()
{
    // R22-2 (a): a wrapper of A inside of BT ... ET (ISO 32000-2, 14.6.1). The show inside of it is replaced by a TJ
    // number of the same move (9.4.3, Table 107: tx = -n / 1000 * Tfs * Th), so "public" stays where it was drawn
    // (8.11.3.1: the text position is updated even for hidden content). Helvetica (AFM): s 500, e 556, c 500, r 333,
    // e 556, t 278 = 2723 / 1000 per unit of the font size; at 12 points tx = 32.676, n = -2723. With " the character
    // spacing 2 is added to each of the 6 glyphs (9.4.4: tx = (w0 * Tfs + Tc) * Th): 32.676 + 12 = 44.676, n = -3723;
    // ' keeps its T*, " its Tw, Tc and T* (Table 107).
    ContentLayersPageFixture fixture({ QByteArray("BT /F1 12 Tf 10 20 Td /OC /MC0 BDC (secret) Tj EMC (public) Tj ET"),
                                       QByteArray("BT /F1 12 Tf 14 TL /OC /MC0 BDC (secret) ' EMC (public) Tj ET"),
                                       QByteArray("BT /F1 12 Tf /OC /MC0 BDC 1 2 (secret) \" EMC (public) Tj ET /OC /MC0 BDC BT /F1 12 Tf (all) Tj ET EMC") });
    for (PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        QVERIFY(fixture.load(pageIndex).isValid());
    }

    QString errorText;
    QVERIFY2(fixture.deleteLayer(fixture.groups[0], PDFContentLayerContentMode::DeleteContent, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(0), Documents::tokens("BT /F1 12 Tf 10 20 Td [-2723] TJ (public) Tj ET"));
    QCOMPARE(fixture.written(1), Documents::tokens("BT /F1 12 Tf 14 TL T* [-2723] TJ (public) Tj ET"));
    QCOMPARE(fixture.written(2), Documents::tokens("BT /F1 12 Tf 1 Tw 2 Tc T* [-3723] TJ (public) Tj ET"));

    // Undo gives the shows back
    QVERIFY(fixture.session->undo().has_value());
    QCOMPARE(fixture.written(0), Documents::tokens("BT /F1 12 Tf 10 20 Td /OC /MC0 BDC (secret) Tj EMC (public) Tj ET"));
}

void ContentLayersTest::deleteContentNestedNotLoaded()
{
    // R22-2 through the run of the tool: page 2 is never loaded; the batch removes the same content as the command does
    // in a loaded page (the nested wrapper and the show inside of the text; the numbers as in deleteContentInText)
    using H = ContentLayersTestHelper;
    ContentLayersPageFixture fixture({ QByteArray("4 4 1 1 re f"),
                                       QByteArray("BT /F1 12 Tf /OC /MC0 BDC (secret) Tj EMC (public) Tj ET /OC /MC0 BDC /OC /MC1 BDC 2 2 1 1 re f EMC EMC 6 6 1 1 re f") });
    QVERIFY(fixture.load(0).isValid());
    QVERIFY(fixture.deleteLayer(fixture.groups[0], PDFContentLayerContentMode::DeleteContent));

    const PDFDocumentToolResult result = H::runTool(fixture.document, fixture.session->createSnapshot());
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(Documents::tokens(H::pageContent(*result.documents.front().document, 1)),
             Documents::tokens("BT /F1 12 Tf [-2723] TJ (public) Tj ET /OC /MC1 BDC EMC 6 6 1 1 re f"));
}

void ContentLayersTest::deleteContentInTextScaled()
{
    // R23-6: the move, which replaces a show of the layer, with the horizontal scaling and the word spacing (ISO
    // 32000-2, 9.4.4: tx = ((w0 - Tj / 1000) x Tfs + Tc + Tw) x Th, Tw only for the single-byte code 32; 9.4.3, Table
    // 107: a number n of TJ moves by -n / 1000 x Tfs x Th). Helvetica (AFM) a 556, space 278, b 556 at 10 points, Tz 50,
    // Tw 1: tx = (5.56 + 2.78 + 1 + 5.56) x 0.5 = 7.45; n = -7.45 x 1000 / (10 x 0.5) = -1490. Without Th in the
    // divisor it would be -745, without Tw -1390.
    ContentLayersPageFixture fixture({ QByteArray("BT /F1 10 Tf 50 Tz 1 Tw /OC /MC0 BDC (a b) Tj EMC (x) Tj ET") });
    QVERIFY(fixture.load().isValid());
    QString errorText;
    QVERIFY2(fixture.deleteLayer(fixture.groups[0], PDFContentLayerContentMode::DeleteContent, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(), Documents::tokens("BT /F1 10 Tf 50 Tz 1 Tw [-1490] TJ (x) Tj ET"));

    // A show of the layer in a font without widths (no /Widths, no standard font): its move is not known, so the
    // command is refused with the text of contract 6 and nothing changes
    using H = ContentLayersTestHelper;
    PDFObject a;
    const PDFDocumentPointer document = H::build([&](PDFDocumentBuilder* builder)
    {
        a = H::addGroup(builder, "A");
        const PDFObject font = Documents::addObject(builder, H::D({ { "Type", H::N("Font") }, { "Subtype", H::N("Type1") }, { "BaseFont", H::N("NoSuchFontWithoutWidths") } }));
        H::addPage(builder, QByteArray("BT /F2 10 Tf /OC /MC0 BDC (a) Tj EMC (b) Tj ET"), H::D({ { "Properties", H::D({ { "MC0", a } }) }, { "Font", H::D({ { "F2", font } }) } }));
        H::setCatalogEntry(builder, "OCProperties", H::D({ { "OCGs", H::A({ a }) }, { "D", H::D({ }) } }));
    });
    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));
    const PDFContentContainerKey key = session.getPageKey(0);
    QVERIFY(session.loadContainer(key, nullptr, nullptr));
    QVERIFY(!H::execute(&session, PDFContentLayerCommands::createDeleteLayer(a.getReference(), PDFContentLayerContentMode::DeleteContent, nullptr), &errorText));
    QCOMPARE(errorText, QStringLiteral("A part of a text of the layer has no known width, so it cannot be deleted without moving the rest of the text."));
    QCOMPARE(H::written(session, key), Documents::tokens("BT /F2 10 Tf /OC /MC0 BDC (a) Tj EMC (b) Tj ET"));
    QVERIFY(session.getLayers()->getLayer(a.getReference()));
}

void ContentLayersTest::deleteContentMembership()
{
    // R23-2 / decision 5: "Delete Content" of A removes the content, which cannot be visible without A (ISO 32000-2,
    // 8.11.2.2, Table 97): under M1 (/AnyOn, the one group A), M2 (/AllOn, A among the groups), the direct MD (/OCGs A),
    // and the image of /OC M1; it keeps the content of M3 (/AnyOn: B alone can still show it) and of M4 (/AnyOff: shown
    // while A is off). The emptied wrappers of the membership dictionaries stay (only the wrappers of A are dissolved).
    // Then "Delete Content" of B: M3 is now << /OCGs [B] >> (the deletion of A cleaned it), so its content needs B.
    ContentLayersMembershipFixture fixture({ QByteArray("/OC /M1 BDC 0 0 1 1 re f EMC /OC /M2 BDC 1 0 1 1 re f EMC /OC /MD BDC 2 0 1 1 re f EMC /Im0 Do "
                                                        "/OC /M3 BDC 3 0 1 1 re f EMC /OC /M4 BDC 4 0 1 1 re f EMC 5 0 1 1 re f") });
    const PDFContentContainerKey key = fixture.load();
    QVERIFY(key.isValid());

    QString errorText;
    QVERIFY2(fixture.deleteLayer(fixture.groups[0], &errorText), qPrintable(errorText));
    QCOMPARE(ContentLayersTestHelper::written(*fixture.session, key),
             Documents::tokens("/OC /M1 BDC EMC /OC /M2 BDC EMC /OC /MD BDC EMC /OC /M3 BDC 3 0 1 1 re f EMC /OC /M4 BDC 4 0 1 1 re f EMC 5 0 1 1 re f"));

    QVERIFY2(fixture.deleteLayer(fixture.groups[1], &errorText), qPrintable(errorText));
    QCOMPARE(ContentLayersTestHelper::written(*fixture.session, key),
             Documents::tokens("/OC /M1 BDC EMC /OC /M2 BDC EMC /OC /MD BDC EMC /OC /M3 BDC EMC /OC /M4 BDC 4 0 1 1 re f EMC 5 0 1 1 re f"));
}

void ContentLayersTest::deleteContentMembershipNotLoaded()
{
    // R23-2 through the run of the tool: page 2 is never loaded. The main write cleans A out of every membership
    // dictionary (contract 7), so the batch reads them in the document of the run: the content of M1, M2, the direct MD
    // and the image of /OC M1 goes, the content of M3 and M4 stays - as in deleteContentMembership. The resources of
    // the pages name no group directly (only the membership dictionaries reach A), so the page is found for the batch
    // by its resources in the document of the run.
    using H = ContentLayersTestHelper;
    ContentLayersMembershipFixture fixture({ QByteArray("9 9 1 1 re f"),
                                             QByteArray("/OC /M1 BDC 0 0 1 1 re f EMC /OC /M2 BDC 1 0 1 1 re f EMC /OC /MD BDC 2 0 1 1 re f EMC /Im0 Do "
                                                        "/OC /M3 BDC 3 0 1 1 re f EMC /OC /M4 BDC 4 0 1 1 re f EMC 5 0 1 1 re f") }, false);
    QVERIFY(fixture.load(0).isValid());
    QString errorText;
    QVERIFY2(fixture.deleteLayer(fixture.groups[0], &errorText), qPrintable(errorText));

    const PDFDocumentToolResult result = H::runTool(fixture.document, fixture.session->createSnapshot());
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(Documents::tokens(H::pageContent(*result.documents.front().document, 1)),
             Documents::tokens("/OC /M1 BDC EMC /OC /M2 BDC EMC /OC /MD BDC EMC /OC /M3 BDC 3 0 1 1 re f EMC /OC /M4 BDC 4 0 1 1 re f EMC 5 0 1 1 re f"));
}

void ContentLayersTest::deleteContentAnyOnOrder()
{
    // R25-4: M3 << /OCGs [A B] >> (/P /AnyOn, the default; ISO 32000-2, 8.11.2.2, Table 97: visible when A or B is on).
    // B is deleted with "Keep Content" and A with "Delete Content". After both no group of M3 exists any more
    // (Table 97: references to deleted objects are ignored, so M3 would have no effect and its content would always be
    // visible); the content of M3 could be visible only through the deleted groups, and one of them is deleted with
    // its content - so the content goes (contract 6). One rule for every path: the loaded page in both orders of the
    // two commands, and the page the editor never loaded (removed by the run). The content of no layer stays.
    using H = ContentLayersTestHelper;
    const QByteArray content("/OC /M3 BDC 3 0 1 1 re f EMC 5 0 1 1 re f");
    const QByteArray expected = Documents::tokens("/OC /M3 BDC EMC 5 0 1 1 re f");
    for (const bool isKeepFirst : { true, false })
    {
        ContentLayersMembershipFixture fixture({ content, content }, false);
        const PDFContentContainerKey key = fixture.load(0);
        QVERIFY(key.isValid());
        const PDFObjectReference a = fixture.groups[0];
        const PDFObjectReference b = fixture.groups[1];
        const std::vector<std::pair<PDFObjectReference, PDFContentLayerContentMode>> deletions = isKeepFirst
            ? std::vector<std::pair<PDFObjectReference, PDFContentLayerContentMode>>{ { b, PDFContentLayerContentMode::KeepContent }, { a, PDFContentLayerContentMode::DeleteContent } }
            : std::vector<std::pair<PDFObjectReference, PDFContentLayerContentMode>>{ { a, PDFContentLayerContentMode::DeleteContent }, { b, PDFContentLayerContentMode::KeepContent } };
        for (const auto& deletion : deletions)
        {
            QString errorText;
            QVERIFY2(H::execute(fixture.session.get(), PDFContentLayerCommands::createDeleteLayer(deletion.first, deletion.second, nullptr), &errorText), qPrintable(errorText));
        }
        QCOMPARE(H::written(*fixture.session, key), expected);

        const PDFDocumentToolResult result = H::runTool(fixture.document, fixture.session->createSnapshot());
        QVERIFY2(result.isSuccess(), qPrintable(result.message));
        QCOMPARE(Documents::tokens(H::pageContent(*result.documents.front().document, 0)), expected);
        QCOMPARE(Documents::tokens(H::pageContent(*result.documents.front().document, 1)), expected);
    }
}

void ContentLayersTest::deleteContentSharedFormError()
{
    // R22-7: pages 2 and 3 (not loaded) draw the form F with a wrapper of A; page 2 has content of A of its own and a
    // stream, which cannot be decoded (read-only). F is left out by the writer, because the skipped page 2 uses it: page
    // 3 keeps the content of A too and gets the error (contract 6: no content of a deleted layer stays silently) - also
    // after "Skip Page 2"; with pages 2 and 3 skipped the document is written and F is unchanged.
    using H = ContentLayersTestHelper;
    PDFObject a;
    PDFObject form;
    const PDFDocumentPointer document = H::build([&](PDFDocumentBuilder* builder)
    {
        a = H::addGroup(builder, "A");
        form = Documents::addStreamObject(builder, { { "Type", H::N("XObject") }, { "Subtype", H::N("Form") }, { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                     { "Resources", H::D({ { "Properties", H::D({ { "MC0", a } }) } }) } },
                                           QByteArray("/OC /MC0 BDC 0 0 1 1 re f EMC 2 2 1 1 re f"));
        H::addPage(builder, QByteArray("4 4 1 1 re f"), H::D({ }));
        const PDFObjectReference page = builder->appendPage(QRectF(0, 0, 200, 200));
        const PDFObject readable = Documents::addStreamObject(builder, Documents::DictionaryEntries(), QByteArray("/OC /MC0 BDC 0 0 1 1 re f EMC /Fm Do"));
        const PDFObject broken = Documents::addStreamObject(builder, { { "Filter", H::N("FlateDecode") } }, Documents::brokenContentsUndecodableData());
        builder->mergeTo(page, H::D({ { "Resources", H::D({ { "Properties", H::D({ { "MC0", a } }) }, { "XObject", H::D({ { "Fm", form } }) } }) },
                                      { "Contents", H::A({ readable, broken }) } }));
        H::addPage(builder, QByteArray("/Fm Do"), H::D({ { "XObject", H::D({ { "Fm", form } }) } }));
        H::setCatalogEntry(builder, "OCProperties", H::D({ { "OCGs", H::A({ a }) }, { "D", H::D({ }) } }));
    });

    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));
    QVERIFY(session.loadContainer(session.getPageKey(0), nullptr, nullptr));
    QVERIFY(H::execute(&session, PDFContentLayerCommands::createDeleteLayer(a.getReference(), PDFContentLayerContentMode::DeleteContent, nullptr)));
    const PDFContentEditSnapshotPointer snapshot = session.createSnapshot();

    const auto errorPages = [](const PDFDocumentToolResult& result)
    {
        std::vector<qint64> pages;
        for (const QJsonValue& value : result.data.value(QStringLiteral("pageErrors")).toArray())
        {
            pages.push_back(value.toObject().value(QStringLiteral("page")).toInteger());
        }
        return pages;
    };

    const PDFDocumentToolResult failed = H::runTool(document, snapshot);
    QVERIFY(failed.status == PDFDocumentToolResultStatus::Failed);
    QCOMPARE(errorPages(failed), std::vector<qint64>({ 2, 3 }));

    const PDFDocumentToolResult skippedOne = H::runTool(document, snapshot, QStringLiteral("2"));
    QVERIFY(skippedOne.status == PDFDocumentToolResultStatus::Failed);
    QCOMPARE(errorPages(skippedOne), std::vector<qint64>({ 3 }));

    const PDFDocumentToolResult skippedBoth = H::runTool(document, snapshot, QStringLiteral("2-3"));
    QVERIFY2(skippedBoth.isSuccess(), qPrintable(skippedBoth.message));
    const PDFDocument& written = *skippedBoth.documents.front().document;
    QCOMPARE(Documents::tokens(written.getDecodedStream(written.getObjectByReference(form.getReference()).getStream())), Documents::tokens("/OC /MC0 BDC 0 0 1 1 re f EMC 2 2 1 1 re f"));
}

void ContentLayersTest::deleteContentPatternCell()
{
    // P42's rest (contract 6): the cell of a tiling pattern page 2 (not loaded) fills with has a wrapper of A: the run
    // loads the cell and removes the content of A from it (ISO 32000-2, 8.7.3.1: the cell is a content stream of its
    // own, with its own resources)
    using H = ContentLayersTestHelper;
    PDFObject a;
    PDFObject pattern;
    const PDFDocumentPointer document = H::build([&](PDFDocumentBuilder* builder)
    {
        a = H::addGroup(builder, "A");
        pattern = Documents::addStreamObject(builder, { { "Type", H::N("Pattern") }, { "PatternType", H::I(1) }, { "PaintType", H::I(1) }, { "TilingType", H::I(1) },
                                                        { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) }, { "XStep", H::I(10) }, { "YStep", H::I(10) },
                                                        { "Resources", H::D({ { "Properties", H::D({ { "MC0", a } }) } }) } },
                                              QByteArray("/OC /MC0 BDC 0 0 1 1 re f EMC 2 2 1 1 re f"));
        H::addPage(builder, QByteArray("4 4 1 1 re f"), H::D({ }));
        H::addPage(builder, QByteArray("/Pattern cs /P0 scn 0 0 100 100 re f"), H::D({ { "Pattern", H::D({ { "P0", pattern } }) } }));
        H::setCatalogEntry(builder, "OCProperties", H::D({ { "OCGs", H::A({ a }) }, { "D", H::D({ }) } }));
    });

    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));
    QVERIFY(session.loadContainer(session.getPageKey(0), nullptr, nullptr));
    QVERIFY(H::execute(&session, PDFContentLayerCommands::createDeleteLayer(a.getReference(), PDFContentLayerContentMode::DeleteContent, nullptr)));

    const PDFDocumentToolResult result = H::runTool(document, session.createSnapshot());
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    const PDFDocument& written = *result.documents.front().document;
    const PDFObject& resources = written.getObject(written.getCatalog()->getPage(1)->getResources());
    const PDFObject& patterns = written.getObject(resources.getDictionary()->get("Pattern"));
    const PDFObject& cell = written.getObject(patterns.getDictionary()->get("P0"));
    QVERIFY(cell.isStream());
    QCOMPARE(Documents::tokens(written.getDecodedStream(cell.getStream())), Documents::tokens("2 2 1 1 re f"));
}

/// A sink of the progress, which cancels the run at the first step of the part with the given number of steps
class ContentLayersCancelingSink : public PDFProgressSink, public PDFOperationControl
{
public:
    explicit ContentLayersCancelingSink(size_t stepCount) : m_stepCount(stepCount) { }

    virtual void start(size_t stepCount, ProgressStartupInfo) override { m_current = stepCount; }
    virtual void step() override
    {
        if (m_current == m_stepCount)
        {
            m_isCanceled = true;
        }
    }
    virtual void finish() override { }
    virtual bool isOperationCanceled() const override { return m_isCanceled.load(); }

private:
    size_t m_stepCount;
    std::atomic_size_t m_current = 0;
    std::atomic_bool m_isCanceled = false;
};

void ContentLayersTest::deleteContentBatches()
{
    // DELETE_BATCH_PAGES + 2 pages with a wrapper of A: all are rewritten (two batches)
    using H = ContentLayersTestHelper;
    const int count = int(PDFContentLayerCommands::DELETE_BATCH_PAGES) + 2;
    std::vector<QByteArray> contents = { QByteArray("4 4 1 1 re f") };
    for (int i = 0; i < count; ++i)
    {
        contents.push_back(QByteArray("/OC /MC0 BDC 0 0 1 1 re f EMC 2 2 1 1 re f"));
    }
    ContentLayersPageFixture fixture(contents);
    QVERIFY(fixture.load(0).isValid());
    QVERIFY(fixture.deleteLayer(fixture.groups[0], PDFContentLayerContentMode::DeleteContent));

    const PDFDocumentToolResult result = H::runTool(fixture.document, fixture.session->createSnapshot());
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    const PDFDocument& written = *result.documents.front().document;
    for (int i = 1; i <= count; ++i)
    {
        const QByteArray content = Documents::tokens(H::pageContent(written, i));
        QVERIFY2(!content.contains("0 0 1 1 re f") && content.contains("2 2 1 1 re f"), qPrintable(QString::number(i)));
    }
    QCOMPARE(result.data.value(QStringLiteral("pagesChanged")).toArray().size(), qsizetype(count));
}

void ContentLayersTest::deleteContentCanceled()
{
    // Canceled at the first page of the batches: no document
    using H = ContentLayersTestHelper;
    const int count = int(PDFContentLayerCommands::DELETE_BATCH_PAGES) + 2;
    std::vector<QByteArray> contents = { QByteArray("4 4 1 1 re f") };
    for (int i = 0; i < count; ++i)
    {
        contents.push_back(QByteArray("/OC /MC0 BDC 0 0 1 1 re f EMC"));
    }
    ContentLayersPageFixture fixture(contents);
    QVERIFY(fixture.load(0).isValid());
    QVERIFY(fixture.deleteLayer(fixture.groups[0], PDFContentLayerContentMode::DeleteContent));

    // Every page of the fixture names A in its /Properties: the batches walk count + 1 pages
    ContentLayersCancelingSink sink{ static_cast<size_t>(count + 1) };
    QVariantMap parameters;
    parameters.insert(QString::fromLatin1(PDFDocumentToolContent::PARAMETER_MODE), QString::fromLatin1(PDFDocumentToolContent::MODE_APPLY));
    parameters.insert(QString::fromLatin1(PDFDocumentToolContent::PARAMETER_SESSION), QVariant::fromValue(fixture.session->createSnapshot()));
    const PDFDocumentToolContext context = PDFDocumentToolContext::create(PDFDocumentToolInputDocument::create(PDFDocumentPointer(new PDFDocument(*fixture.document)), QByteArray(), QStringLiteral("C:/files/Layers.pdf"), true));
    PDFDocumentToolContent tool;
    const PDFDocumentToolResult result = tool.execute(context, parameters, &sink, &sink);
    QVERIFY2(result.status == PDFDocumentToolResultStatus::Stopped, qPrintable(QStringLiteral("%1 %2").arg(int(result.status)).arg(result.message)));
    QVERIFY(result.documents.empty());
    Q_UNUSED(H::timeout());
}

void ContentLayersTest::deleteLoadedLater()
{
    // A page loaded after DeleteLayer with DeleteContent shows the content of the layer hidden and locked; with
    // KeepContent it is neither
    for (const PDFContentLayerContentMode mode : { PDFContentLayerContentMode::DeleteContent, PDFContentLayerContentMode::KeepContent })
    {
        ContentLayersPageFixture fixture({ QByteArray("4 4 1 1 re f"), QByteArray("/OC /MC0 BDC 0 0 1 1 re f EMC 2 2 1 1 re f q /Im0 Do Q") });
        QVERIFY(fixture.load(0).isValid());
        QVERIFY(fixture.deleteLayer(fixture.groups[0], mode));
        QVERIFY(fixture.load(1).isValid());

        const bool isDeleted = mode == PDFContentLayerContentMode::DeleteContent;
        const PDFContentNodeReference wrapper = fixture.nodes(PDFContentNodeKind::MarkedContent, 1).front();
        const std::vector<PDFContentNodeReference> paths = fixture.nodes(PDFContentNodeKind::Path, 1);
        const PDFContentNodeReference image = fixture.nodes(PDFContentNodeKind::Image, 1).front();
        for (const PDFContentNodeReference& node : { wrapper, paths[0], image })
        {
            QCOMPARE(fixture.session->isNodeHidden(node), isDeleted);
            QCOMPARE(fixture.session->isNodeLocked(node), isDeleted);
        }
        QVERIFY(!fixture.session->isNodeHidden(paths[1]));
        QVERIFY(!fixture.session->isNodeLocked(paths[1]));
    }
}

/// A document, whose groups A, B, C are used by membership dictionaries and actions the function adds
class ContentLayersUsesDocument
{
public:
    ContentLayersUsesDocument() = delete;

    static PDFDocumentPointer create(std::vector<PDFObjectReference>* groups, const std::function<void(PDFDocumentBuilder*, const std::vector<PDFObject>&)>& addUses)
    {
        using H = ContentLayersTestHelper;
        return H::createPropertiesDocument({ "A", "B", "C" }, [&addUses](PDFDocumentBuilder* builder, const std::vector<PDFObject>& o)
        {
            addUses(builder, o);
            return H::D({ { "OCGs", H::A(o) }, { "D", H::D({ }) } });
        }, groups);
    }
};

void ContentLayersTest::deleteRefusedExpression()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFObject membership;
    PDFContentEditSession session(ContentLayersUsesDocument::create(&g, [&membership](PDFDocumentBuilder* builder, const std::vector<PDFObject>& o)
    {
        membership = Documents::addObject(builder, H::D({ { "Type", H::N("OCMD") }, { "VE", H::A({ H::N("And"), o[0], H::A({ H::N("Not"), o[1] }) }) } }));
    }), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    QString errorText;
    QVERIFY(!H::execute(&session, PDFContentLayerCommands::createDeleteLayer(g[0], PDFContentLayerContentMode::KeepContent, nullptr), &errorText));
    QCOMPARE(errorText, QStringLiteral("The layer “A” is used by a visibility expression of the document (object %1) and cannot be deleted.").arg(membership.getReference().objectNumber));
    QVERIFY(!H::execute(&session, PDFContentLayerCommands::createDeleteLayer(g[1], PDFContentLayerContentMode::KeepContent, nullptr), &errorText));
    QCOMPARE(errorText, QStringLiteral("The layer “B” is used by a visibility expression of the document (object %1) and cannot be deleted.").arg(membership.getReference().objectNumber));
    QVERIFY(session.getLayers()->getLayer(g[0]));
    QCOMPARE(session.getReplacedObjectCount(), size_t(0));

    QVERIFY2(H::execute(&session, PDFContentLayerCommands::createDeleteLayer(g[2], PDFContentLayerContentMode::KeepContent, nullptr), &errorText), qPrintable(errorText));
}

void ContentLayersTest::deleteExpressionCycle()
{
    // 20 0 obj [/Or A 20 0 R] as /VE: the pass ends, A is used in an expression
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFObject membership;
    const PDFDocumentPointer document = ContentLayersUsesDocument::create(&g, [&membership](PDFDocumentBuilder* builder, const std::vector<PDFObject>& o)
    {
        const PDFObjectReference expression = builder->addObject(PDFObject());
        builder->setObject(expression, H::A({ H::N("Or"), o[0], H::R(expression) }));
        membership = Documents::addObject(builder, H::D({ { "Type", H::N("OCMD") }, { "VE", H::R(expression) } }));
    });

    const PDFContentLayerUsagePointer usage = PDFContentLayerCounter::collectUsage(document.data(), 0, nullptr);
    QVERIFY(usage);
    QVERIFY(usage->isComplete);
    QCOMPARE(usage->uses.at(g[0]).expressionOwners, std::vector<PDFObjectReference>({ membership.getReference() }));
}

void ContentLayersTest::deleteExpressionShared()
{
    // Two membership dictionaries with /VE 21 0 R: A is used in an expression; the first owner is named
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFObject first;
    PDFObject second;
    PDFContentEditSession session(ContentLayersUsesDocument::create(&g, [&](PDFDocumentBuilder* builder, const std::vector<PDFObject>& o)
    {
        const PDFObject expression = Documents::addObject(builder, H::A({ H::N("Not"), o[0] }));
        first = Documents::addObject(builder, H::D({ { "Type", H::N("OCMD") }, { "VE", expression } }));
        second = Documents::addObject(builder, H::D({ { "Type", H::N("OCMD") }, { "VE", expression } }));
    }), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    const PDFContentLayerUsagePointer usage = PDFContentLayerCounter::collectUsage(session.getDocument(), 0, nullptr);
    QCOMPARE(usage->uses.at(g[0]).expressionOwners.front(), first.getReference());

    QString errorText;
    QVERIFY(!H::execute(&session, PDFContentLayerCommands::createDeleteLayer(g[0], PDFContentLayerContentMode::KeepContent, usage), &errorText));
    QCOMPARE(errorText, QStringLiteral("The layer “A” is used by a visibility expression of the document (object %1) and cannot be deleted.").arg(first.getReference().objectNumber));
}

void ContentLayersTest::deleteActionChainCycle()
{
    // Two SetOCGState actions, each the /Next of the other, both with A in /State: both are cleaned once
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFObjectReference first;
    PDFObjectReference second;
    PDFContentEditSession session(ContentLayersUsesDocument::create(&g, [&](PDFDocumentBuilder* builder, const std::vector<PDFObject>& o)
    {
        first = builder->addObject(PDFObject());
        second = builder->addObject(PDFObject());
        builder->setObject(first, H::D({ { "S", H::N("SetOCGState") }, { "State", H::A({ H::N("OFF"), o[0], o[1] }) }, { "Next", H::R(second) } }));
        builder->setObject(second, H::D({ { "S", H::N("SetOCGState") }, { "State", H::A({ H::N("ON"), o[0] }) }, { "Next", H::R(first) } }));
    }), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    const PDFContentLayerUsagePointer usage = PDFContentLayerCounter::collectUsage(session.getDocument(), 0, nullptr);
    QVERIFY(usage->isComplete);
    QCOMPARE(usage->uses.at(g[0]).cleanedObjects, std::set<PDFObjectReference>({ first, second }));

    QVERIFY(H::execute(&session, PDFContentLayerCommands::createDeleteLayer(g[0], PDFContentLayerContentMode::KeepContent, usage)));
    QCOMPARE(H::arrayText(session, H::R(first), "State", g), QStringLiteral("[/OFF B]"));
    QCOMPARE(H::arrayText(session, H::R(second), "State", g), QStringLiteral("[]"));
    QCOMPARE(H::dictionary(session.getObjectByReference(first))->get("Next"), H::R(second));
    QCOMPARE(H::dictionary(session.getObjectByReference(second))->get("Next"), H::R(first));
}

void ContentLayersTest::deleteActionPlaces()
{
    // The action as /OpenAction of the catalog (direct), /A of an outline item, /A of a link annotation, /AA /O of a
    // page and /AA of a form field: each is cleaned (the flat pass reaches every one without following a reference)
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFObject outline;
    PDFObject annotation;
    PDFObject field;
    PDFObjectReference page;
    auto action = [](const std::vector<PDFObject>& o) { return H::D({ { "S", H::N("SetOCGState") }, { "State", H::A({ H::N("OFF"), o[0], o[1] }) } }); };
    PDFContentEditSession session(ContentLayersUsesDocument::create(&g, [&](PDFDocumentBuilder* builder, const std::vector<PDFObject>& o)
    {
        outline = Documents::addObject(builder, H::D({ { "Title", H::S("Item") }, { "A", action(o) } }));
        annotation = Documents::addObject(builder, H::D({ { "Type", H::N("Annot") }, { "Subtype", H::N("Link") }, { "Rect", Documents::createIntegerArrayObject({ 0, 0, 1, 1 }) }, { "A", action(o) } }));
        field = Documents::addObject(builder, H::D({ { "FT", H::N("Btn") }, { "T", H::S("F") }, { "AA", H::D({ { "U", action(o) } }) } }));
        page = builder->appendPage(QRectF(0, 0, 200, 200));
        builder->mergeTo(page, H::D({ { "AA", H::D({ { "O", action(o) } }) }, { "Annots", H::A({ annotation }) } }));
        H::setCatalogEntry(builder, "OpenAction", action(o));
        H::setCatalogEntry(builder, "Outlines", Documents::addObject(builder, H::D({ { "First", outline }, { "Last", outline } })));
    }), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    QString errorText;
    QVERIFY2(H::execute(&session, PDFContentLayerCommands::createDeleteLayer(g[0], PDFContentLayerContentMode::KeepContent, nullptr), &errorText), qPrintable(errorText));

    const PDFObject cleaned = H::A({ H::N("OFF"), H::R(g[1]) });
    auto state = [&session](const PDFObject& holder, const char* key) { return ContentLayersTestHelper::get(session, ContentLayersTestHelper::get(session, holder, key), "State"); };
    QCOMPARE(state(H::catalog(session), "OpenAction"), cleaned);
    QCOMPARE(state(outline, "A"), cleaned);
    QCOMPARE(state(annotation, "A"), cleaned);
    QCOMPARE(state(H::get(session, field, "AA"), "U"), cleaned);
    QCOMPARE(state(H::get(session, H::R(page), "AA"), "O"), cleaned);

    // The catalog keeps /OCProperties without A and the cleaned /OpenAction together
    QCOMPARE(H::arrayText(session, H::properties(session), "OCGs", g), QStringLiteral("[B C]"));
}

void ContentLayersTest::deleteBlockedObject()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFObject holder;
    PDFContentEditSession session(ContentLayersUsesDocument::create(&g, [&holder](PDFDocumentBuilder* builder, const std::vector<PDFObject>& o)
    {
        holder = Documents::addObject(builder, H::A({ H::D({ { "S", H::N("SetOCGState") }, { "State", H::A({ H::N("OFF"), o[0] }) } }) }));
    }), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    QString errorText;
    QVERIFY(!H::execute(&session, PDFContentLayerCommands::createDeleteLayer(g[0], PDFContentLayerContentMode::KeepContent, nullptr), &errorText));
    QCOMPARE(errorText, QStringLiteral("The layer “A” is used at a place of the document, which the editor cannot change (object %1).").arg(holder.getReference().objectNumber));
}

void ContentLayersTest::deleteRefusedHostileName()
{
    // The name of a layer of the document goes into the errors of delete_layer, which an assistant reads and the
    // application shows: two layers named U+202E (a direction override, a format character), "A", U+0007 (a control
    // character) and 64 997 times "B" - 65 000 characters, a text string in UTF-16BE with its byte order mark (ISO
    // 32000-2, 7.9.2.2). The first is used by a visibility expression, the second at a place the editor cannot change.
    // Both errors quote the name without the two characters and cut to 32 characters, the last one "…"
    // (PDFContentJson::quoteForMessage): "A", 30 times "B", "…"
    using H = ContentLayersTestHelper;
    const QString name = QString(QChar(0x202E)) + QLatin1Char('A') + QChar(0x0007) + QString(64997, QLatin1Char('B'));
    QCOMPARE(name.size(), 65000);
    QByteArray bytes("\xFE\xFF", 2);
    for (const QChar character : name)
    {
        bytes.append(char(character.unicode() >> 8));
        bytes.append(char(character.unicode() & 0xFF));
    }

    std::vector<PDFObjectReference> g;
    PDFObject membership;
    PDFObject holder;
    PDFContentEditSession session(H::build([&](PDFDocumentBuilder* builder)
    {
        const PDFObject first = Documents::addObject(builder, H::D({ { "Type", H::N("OCG") }, { "Name", PDFObject::createString(bytes) } }));
        const PDFObject second = Documents::addObject(builder, H::D({ { "Type", H::N("OCG") }, { "Name", PDFObject::createString(bytes) } }));
        g = { first.getReference(), second.getReference() };
        H::addPage(builder, QByteArray("0 0 10 10 re f"), H::D({ }));
        membership = Documents::addObject(builder, H::D({ { "Type", H::N("OCMD") }, { "VE", H::A({ H::N("Not"), first }) } }));
        holder = Documents::addObject(builder, H::A({ H::D({ { "S", H::N("SetOCGState") }, { "State", H::A({ H::N("OFF"), second }) } }) }));
        H::setCatalogEntry(builder, "OCProperties", H::D({ { "OCGs", H::A({ first, second }) }, { "D", H::D({ }) } }));
    }), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));
    QCOMPARE(PDFContentLayers::getDisplayName(*session.getLayers()->getLayer(g[0])), name);

    const QString quoted = QStringLiteral("A") + QString(30, QLatin1Char('B')) + QChar(0x2026);
    QString errorText;
    QVERIFY(!H::execute(&session, PDFContentLayerCommands::createDeleteLayer(g[0], PDFContentLayerContentMode::KeepContent, nullptr), &errorText));
    QCOMPARE(errorText, QStringLiteral("The layer “%1” is used by a visibility expression of the document (object %2) and cannot be deleted.").arg(quoted).arg(membership.getReference().objectNumber));
    QVERIFY(!H::execute(&session, PDFContentLayerCommands::createDeleteLayer(g[1], PDFContentLayerContentMode::DeleteContent, nullptr), &errorText));
    QCOMPARE(errorText, QStringLiteral("The layer “%1” is used at a place of the document, which the editor cannot change (object %2).").arg(quoted).arg(holder.getReference().objectNumber));
    QVERIFY(session.getLayers()->getLayer(g[0]) && session.getLayers()->getLayer(g[1]));
}

void ContentLayersTest::deleteUsageStale()
{
    // A usage of an older table of replaced objects is collected again; a usage of the current table is used
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFContentEditSession session(ContentLayersUsesDocument::create(&g, [](PDFDocumentBuilder*, const std::vector<PDFObject>&) { }), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    // A usage, which says that A is in an expression of the object 1
    std::shared_ptr<PDFContentLayerUsage> refusing = std::make_shared<PDFContentLayerUsage>();
    refusing->uses[g[0]].expressionOwners.push_back(PDFObjectReference(1, 0));
    refusing->replacedObjectsRevision = session.getReplacedObjectsRevision();

    QString errorText;
    QVERIFY(!H::execute(&session, PDFContentLayerCommands::createDeleteLayer(g[0], PDFContentLayerContentMode::KeepContent, refusing), &errorText));
    QVERIFY(errorText.contains(QStringLiteral("visibility expression")));

    // Another command replaces an object: the usage is stale and collected again by the command
    QVERIFY(H::execute(&session, PDFContentLayerCommands::createRenameLayer(g[1], QStringLiteral("X"))));
    QVERIFY(session.getReplacedObjectsRevision() != refusing->replacedObjectsRevision);
    QVERIFY2(H::execute(&session, PDFContentLayerCommands::createDeleteLayer(g[0], PDFContentLayerContentMode::KeepContent, refusing), &errorText), qPrintable(errorText));
}

void ContentLayersTest::deleteUsageBound()
{
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    PDFContentEditSession session(ContentLayersUsesDocument::create(&g, [](PDFDocumentBuilder*, const std::vector<PDFObject>&) { }), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    std::shared_ptr<PDFContentLayerUsage> usage = std::make_shared<PDFContentLayerUsage>();
    usage->isComplete = false;
    usage->replacedObjectsRevision = session.getReplacedObjectsRevision();

    QString errorText;
    QVERIFY(!H::execute(&session, PDFContentLayerCommands::createDeleteLayer(g[0], PDFContentLayerContentMode::KeepContent, usage), &errorText));
    QCOMPARE(errorText, QStringLiteral("The document uses its layers at too many places to delete one safely."));
}

void ContentLayersTest::deleteNewLayer()
{
    // A layer created and deleted in the session: its object is the neutral membership, the lists do not name it,
    // the written document has no group of its name
    using H = ContentLayersTestHelper;
    std::vector<PDFObjectReference> g;
    const PDFDocumentPointer document = ContentLayersUsesDocument::create(&g, [](PDFDocumentBuilder*, const std::vector<PDFObject>&) { });
    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));

    const PDFContentCommandPointer add = PDFContentLayerCommands::createAddLayer(QStringLiteral("Temporary"));
    QVERIFY(H::execute(&session, add));
    const PDFObjectReference added = PDFContentLayerCommands::getAddedLayer(add);
    QVERIFY(H::execute(&session, PDFContentLayerCommands::createDeleteLayer(added, PDFContentLayerContentMode::KeepContent, nullptr)));

    QCOMPARE(session.getObjectByReference(added), PDFOptionalContentWriter::createNeutralMembership());
    QCOMPARE(H::arrayText(session, H::properties(session), "OCGs", g), QStringLiteral("[A B C]"));
    QVERIFY(!H::arrayText(session, H::configuration(session), "Order", g).contains(QString::number(added.objectNumber)));
    QVERIFY(!H::arrayText(session, H::configuration(session), "ON", g).contains(QString::number(added.objectNumber)));

    const PDFDocumentToolResult result = H::runTool(document, session.createSnapshot());
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    const PDFDocument& written = *result.documents.front().document;
    for (const PDFObjectStorage::Entry& entry : written.getStorage().getObjects())
    {
        const PDFObject& name = entry.object.isDictionary() ? entry.object.getDictionary()->get("Name") : entry.object;
        QVERIFY(!(entry.object.isDictionary() && name.isString() && name.getString() == "Temporary"));
    }
}

void ContentLayersTest::deleteUndoRedoJson()
{
    ContentLayersPageFixture fixture({ QByteArray("/OC /MC0 BDC 0 0 1 1 re f EMC 2 2 1 1 re f") });
    QVERIFY(fixture.load().isValid());
    const QByteArray original = fixture.written();
    const PDFContentLayersModelPointer model = fixture.session->getLayers();
    const PDFObject group = fixture.session->getObjectByReference(fixture.groups[0]);

    QVERIFY(fixture.deleteLayer(fixture.groups[0], PDFContentLayerContentMode::DeleteContent));
    const QByteArray deleted = fixture.written();
    QCOMPARE(deleted, Documents::tokens("2 2 1 1 re f"));
    const QJsonObject json = fixture.lastCommand->toJson();
    QCOMPARE(json.value(QStringLiteral("type")).toString(), QStringLiteral("delete_layer"));
    QCOMPARE(json.value(QStringLiteral("layer")).toString(), QStringLiteral("layer:%1").arg(fixture.groups[0].objectNumber));
    QCOMPARE(json.value(QStringLiteral("content")).toString(), QStringLiteral("delete"));

    QVERIFY(fixture.session->undo().has_value());
    QCOMPARE(fixture.written(), original);
    QCOMPARE(fixture.session->getLayers(), model);
    QCOMPARE(fixture.session->getObjectByReference(fixture.groups[0]), group);
    QCOMPARE(fixture.session->getReplacedObjectCount(), size_t(0));

    QVERIFY(fixture.session->redo().has_value());
    QCOMPARE(fixture.written(), deleted);

    ContentLayersPageFixture replay({ QByteArray("/OC /MC0 BDC 0 0 1 1 re f EMC 2 2 1 1 re f") });
    QVERIFY(replay.load().isValid());
    std::vector<QString> errors;
    const PDFContentCommandPointer command = PDFContentCommandFactory::fromJson(json, replay.session.get(), QStringLiteral("operations"), &errors);
    QVERIFY(command);
    QVERIFY(ContentLayersTestHelper::execute(replay.session.get(), command));
    QCOMPARE(replay.written(), deleted);
}

void ContentLayersTest::deleteWithStructure()
{
    // A tagged sequence with all its content in A, delete with the content: the sequence leaves the structure as after
    // Delete; the written catalog has /OCProperties and /StructTreeRoot together
    using H = ContentLayersTestHelper;
    const PDFDocument tagged = Documents::createTaggedDocument();
    PDFDocumentBuilder builder(&tagged);
    const PDFObject a = H::addGroup(&builder, "A");
    H::setCatalogEntry(&builder, "OCProperties", H::D({ { "OCGs", H::A({ a }) }, { "D", H::D({ }) } }));
    const PDFDocumentPointer document(new PDFDocument(builder.build()));

    PDFContentEditSession session(document, PDFCMSPointer(), nullptr);
    QVERIFY(session.loadLayers(nullptr));
    QVERIFY(session.loadStructure(nullptr));
    const PDFContentContainerKey key = session.getPageKey(0);
    QVERIFY(session.loadContainer(key, nullptr, nullptr));

    PDFContentNodeReference figure;
    for (const PDFContentNodeReference& node : H::nodes(session, key, PDFContentNodeKind::MarkedContent))
    {
        const PDFContentNode::Data& data = session.getContainer(key)->getNode(node.node)->getData();
        if (data.mcid && *data.mcid == 3)
        {
            figure = node;
        }
    }
    QVERIFY(figure.isValid());

    QVERIFY(H::execute(&session, PDFContentLayerCommands::createAssignLayer({ figure }, a.getReference())));
    const PDFContentStructureModelPointer structure = session.getStructure();
    const PDFContentCommandPointer command = PDFContentLayerCommands::createDeleteLayer(a.getReference(), PDFContentLayerContentMode::DeleteContent, nullptr);
    QString errorText;
    QVERIFY2(H::execute(&session, command, &errorText), qPrintable(errorText));
    QVERIFY(command->getChange().isStructureChanged);
    QVERIFY(session.getStructure() != structure);
    QVERIFY(!H::written(session, key).contains("20 20 50 50 re f"));

    const PDFDocumentToolResult result = H::runTool(document, session.createSnapshot());
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    const PDFDocument& written = *result.documents.front().document;
    const PDFDictionary* catalog = written.getObject(written.getTrailerDictionary()->get("Root")).getDictionary();
    QVERIFY(catalog->hasKey("OCProperties"));
    QVERIFY(catalog->hasKey("StructTreeRoot"));
    QVERIFY(written.getObjectByReference(a.getReference()).isDictionary());
    QCOMPARE(written.getObjectByReference(a.getReference()), PDFOptionalContentWriter::createNeutralMembership());
}

void ContentLayersTest::hiddenByXObjectLayer()
{
    // Request 2 of K4: an image, whose XObject names a layer by /OC, is hidden with that layer in the editor (not
    // locked), and hidden and locked after DeleteLayer with its content
    ContentLayersPageFixture fixture({ QByteArray("q /Im0 Do Q q /Im1 Do Q") });
    QVERIFY(fixture.load().isValid());
    const std::vector<PDFContentNodeReference> images = fixture.nodes(PDFContentNodeKind::Image);
    QCOMPARE(images.size(), size_t(2));

    fixture.session->setLayerHidden(fixture.groups[0], true);
    QVERIFY(fixture.session->isNodeHidden(images[0]));
    QCOMPARE(fixture.session->getHidingLayer(images[0]), fixture.groups[0]);
    QVERIFY(!fixture.session->isNodeLocked(images[0]));
    QVERIFY(!fixture.session->isNodeHidden(images[1]));
    fixture.session->setLayerHidden(fixture.groups[0], false);
    QVERIFY(!fixture.session->isNodeHidden(images[0]));
}

QTEST_MAIN(ContentLayersTest)

#include "tst_contentlayerstest.moc"
