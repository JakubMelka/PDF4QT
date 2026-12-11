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

// Edit Content, stage E5, package P51 (tagging): the commands of the structure (pdfcontentcommands_structure.*), the
// edits of the structure model (pdfcontentstructure.*), the structure of the content of a page
// (pdfcontenttagging.*), the list of the structure types (pdfcontentstructuretypes.*), the writer of the structure
// and of a name tree (pdfstructuretreewriter.*, pdfnametreewriter.*). The rows are the ones the heads of those
// headers name (contracts 1 - 7, 11); the expected values are worked out by hand from ISO 32000-2:2017 (14.6, 14.7,
// 14.8, 7.9.6). The rows below are the ones of the skeleton of the stage (K5): the list of the types, the names of
// the elements, the hooks of the command engine, the queries of the model, which are final. The package adds its
// rows and keeps these.

#include "contenttestdocuments.h"

#include "pdfcontentcommandengine.h"
#include "pdfcontentcommands.h"
#include "pdfcontentcommands_structure.h"
#include "pdfcontentdocumentwriter.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentfragment.h"
#include "pdfcontentjson.h"
#include "pdfcontentstreamwriter.h"
#include "pdfcontentstructure.h"
#include "pdfcontentstructuretypes.h"
#include "pdfcontenttagging.h"
#include "pdfcontentundostack.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool.h"
#include "pdfdocumenttool_content.h"
#include "pdfdocumentwriter.h"
#include "pdfencoding.h"
#include "pdfnametreewriter.h"
#include "pdfobjectutils.h"
#include "pdfoperationcontrol.h"
#include "pdfstructuretreewriter.h"

#include <QtTest>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <tuple>
#include <vector>

using namespace pdf;
using Documents = pdftest::ContentTestDocuments;

/// A command, which gives edits of the structure to the engine (what a structure command of the package does) and
/// adds a new object, so that it is never a refusal "nothing to change"
class ContentStructureEditCommand : public PDFContentModelCommand
{
public:
    explicit ContentStructureEditCommand(std::vector<PDFContentStructureChange> changes) : m_changes(std::move(changes)) { }

    virtual QString getText() const override { return QStringLiteral("Structure"); }
    virtual QByteArray getType() const override { return QByteArray("test_structure"); }
    virtual QJsonObject toJson() const override { return QJsonObject(); }

    std::vector<PDFContentStructureElementId> allocated;    ///< allocateStructureElementId before each edit
    size_t acceptedEdits = 0;                               ///< The edits addStructureEdit took
    QString editErrorText;                                  ///< The text of the edit it refused

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        const PDFObject object = Documents::createDictionaryObject({ { "Type", PDFObject::createName("Test") } });
        const PDFObjectReference reference = work.getSession()->addNewObject(object);
        if (!work.replaceObject(reference, object, errorText))
        {
            return false;
        }

        work.getSession()->allocateNodeId();

        for (const PDFContentStructureChange& change : m_changes)
        {
            allocated.push_back(work.allocateStructureElementId());
            if (!work.addStructureEdit(change, errorText))
            {
                editErrorText = *errorText;
                return false;
            }
            ++acceptedEdits;
        }
        return true;
    }

private:
    std::vector<PDFContentStructureChange> m_changes;
};

/// A control, which is canceled from the start
class ContentStructureCanceledControl : public PDFOperationControl
{
public:
    virtual bool isOperationCanceled() const override { return true; }
};

/// A control, which is canceled from its second question on
class ContentStructureLateCanceledControl : public PDFOperationControl
{
public:
    virtual bool isOperationCanceled() const override { return ++m_questions > 1; }

private:
    mutable int m_questions = 0;
};

/// A tagged document written by hand: pages with their content, structure elements with their children in the
/// order they are added, the parent tree as the arrays of the pages (ISO 32000-2, 14.7.2, 14.7.5.4). The page i has
/// /StructParents i, unless setPageKey says otherwise. Every element, the root and the parent tree are indirect
/// objects; an element is named by its index in the order of addElement.
class ContentStructureDocument
{
public:
    using Entries = Documents::DictionaryEntries;

    explicit ContentStructureDocument(const QList<QByteArray>& pageContents)
    {
        for (const QByteArray& content : pageContents)
        {
            Page page;
            page.reference = m_builder.appendPage(QRectF(0, 0, Documents::PAGE_SIZE, Documents::PAGE_SIZE));
            page.content = content;
            page.key = PDFInteger(m_pages.size());
            m_pages.push_back(std::move(page));
        }
        m_root = m_builder.addObject(PDFObject());
    }

    PDFDocumentBuilder* builder() { return &m_builder; }
    PDFObjectReference page(int index) const { return m_pages[size_t(index)].reference; }
    PDFObject pageObject(int index) const { return PDFObject::createReference(page(index)); }
    PDFObjectReference root() const { return m_root; }

    /// /StructParents of a page; -1: the page has none
    void setPageKey(int index, PDFInteger key) { m_pages[size_t(index)].key = key; }

    /// More entries of the resources of a page (beside /Font /F1)
    void setPageResources(int index, Entries entries) { m_pages[size_t(index)].resources = std::move(entries); }

    /// More entries of a page dictionary (/Annots)
    void setPageEntries(int index, Entries entries) { m_pages[size_t(index)].entries = std::move(entries); }

    /// The document is built without /StructTreeRoot and /MarkInfo (the pages keep their /StructParents): what a tool,
    /// which removed the tags, leaves
    void setWithoutRoot() { m_isWithoutRoot = true; }

    /// A new element under a parent (-1: the root); its index
    int addElement(const QByteArray& type, int parent = -1, int pageIndex = -1, Entries extra = Entries())
    {
        Element element;
        element.reference = m_builder.addObject(PDFObject());
        element.type = type;
        element.parent = parent;
        element.page = pageIndex;
        element.extra = std::move(extra);
        m_elements.push_back(std::move(element));

        const int index = int(m_elements.size()) - 1;
        addKid(parent, elementObject(index));
        return index;
    }

    PDFObjectReference element(int index) const { return m_elements[size_t(index)].reference; }
    PDFObject elementObject(int index) const { return PDFObject::createReference(element(index)); }

    /// More entries of an element (for values, which are objects added to builder() after the element)
    void addElementEntries(int index, const Entries& entries)
    {
        Entries& extra = m_elements[size_t(index)].extra;
        extra.insert(extra.end(), entries.cbegin(), entries.cend());
    }

    /// An item of /K of an element (-1: of the root) as it is
    void addKid(int elementIndex, PDFObject kid)
    {
        (elementIndex < 0 ? m_rootKids : m_elements[size_t(elementIndex)].kids).push_back(std::move(kid));
    }

    /// A content item of an element: an integer, or a marked-content reference with /Pg of the page (Table 357);
    /// the item of the parent tree of the page names the element
    void addContent(int elementIndex, int pageIndex, PDFInteger mcid, bool isReference = false)
    {
        if (isReference)
        {
            addKid(elementIndex, Documents::createDictionaryObject({ { "Type", PDFObject::createName("MCR") },
                                                                     { "Pg", pageObject(pageIndex) },
                                                                     { "MCID", PDFObject::createInteger(mcid) } }));
        }
        else
        {
            addKid(elementIndex, PDFObject::createInteger(mcid));
        }
        setParentTreeItem(pageIndex, mcid, elementIndex);
    }

    /// ParentTree[key of the page][mcid] = the element (-1: null); the array grows by nulls
    void setParentTreeItem(int pageIndex, PDFInteger mcid, int elementIndex)
    {
        std::vector<int>& array = m_parentTree[m_pages[size_t(pageIndex)].key];
        if (array.size() <= size_t(mcid))
        {
            array.resize(size_t(mcid) + 1, -1);
        }
        array[size_t(mcid)] = elementIndex;
    }

    /// Another entry of the parent tree, as it is
    void setParentTreeEntry(PDFInteger key, PDFObject value) { m_parentTreeEntries[key] = std::move(value); }

    /// More entries of the root (/RoleMap, /ClassMap, /IDTree)
    void setRootEntries(Entries entries) { m_rootEntries = std::move(entries); }

    void setNextKey(PDFInteger key) { m_nextKey = key; }

    PDFDocument build()
    {
        for (const Page& page : m_pages)
        {
            Entries resources = { { "Font", Documents::createDictionaryObject({ { "F1", Documents::addStandardFontObject(&m_builder, "Helvetica") } }) } };
            resources.insert(resources.end(), page.resources.cbegin(), page.resources.cend());

            Entries entries = { { "Resources", Documents::createDictionaryObject(std::move(resources)) },
                                { "Contents", Documents::addStreamObject(&m_builder, Entries(), page.content) } };
            if (page.key >= 0)
            {
                entries.emplace_back("StructParents", PDFObject::createInteger(page.key));
            }
            entries.insert(entries.end(), page.entries.cbegin(), page.entries.cend());
            m_builder.mergeTo(page.reference, Documents::createDictionaryObject(std::move(entries)));
        }

        if (m_isWithoutRoot)
        {
            return m_builder.build();
        }

        for (const Element& element : m_elements)
        {
            Entries entries = { { "Type", PDFObject::createName("StructElem") },
                                { "S", PDFObject::createName(element.type) },
                                { "P", element.parent < 0 ? PDFObject::createReference(m_root) : elementObject(element.parent) } };
            if (element.page >= 0)
            {
                entries.emplace_back("Pg", pageObject(element.page));
            }
            entries.insert(entries.end(), element.extra.cbegin(), element.extra.cend());
            if (!element.kids.empty())
            {
                entries.emplace_back("K", Documents::createArrayObject(element.kids));
            }
            m_builder.setObject(element.reference, Documents::createDictionaryObject(std::move(entries)));
        }

        // The parent tree: one node, the keys ascending
        std::map<PDFInteger, PDFObject> values = m_parentTreeEntries;
        for (const auto& item : m_parentTree)
        {
            std::vector<PDFObject> array;
            for (const int elementIndex : item.second)
            {
                array.push_back(elementIndex >= 0 ? elementObject(elementIndex) : PDFObject::createNull());
            }
            values[item.first] = Documents::createArrayObject(std::move(array));
        }

        std::vector<PDFObject> numbers;
        PDFInteger nextKey = 0;
        for (const auto& value : values)
        {
            numbers.push_back(PDFObject::createInteger(value.first));
            numbers.push_back(value.second);
            nextKey = value.first + 1;
        }

        Entries rootEntries = { { "Type", PDFObject::createName("StructTreeRoot") } };
        if (!m_rootKids.empty())
        {
            rootEntries.emplace_back("K", Documents::createArrayObject(m_rootKids));
        }
        rootEntries.emplace_back("ParentTree", Documents::addObject(&m_builder, Documents::createDictionaryObject({ { "Nums", Documents::createArrayObject(std::move(numbers)) } })));
        rootEntries.emplace_back("ParentTreeNextKey", PDFObject::createInteger(m_nextKey.value_or(nextKey)));
        rootEntries.insert(rootEntries.end(), m_rootEntries.cbegin(), m_rootEntries.cend());
        m_builder.setObject(m_root, Documents::createDictionaryObject(std::move(rootEntries)));

        m_builder.mergeTo(m_builder.getCatalogReference(), Documents::createDictionaryObject({ { "MarkInfo", Documents::createDictionaryObject({ { "Marked", PDFObject::createBool(true) } }) },
                                                                                               { "StructTreeRoot", PDFObject::createReference(m_root) } }));
        return m_builder.build();
    }

private:
    struct Page
    {
        PDFObjectReference reference;
        QByteArray content;
        PDFInteger key = -1;
        Entries resources;
        Entries entries;
    };

    struct Element
    {
        PDFObjectReference reference;
        QByteArray type;
        int parent = -1;
        int page = -1;
        Entries extra;
        std::vector<PDFObject> kids;
    };

    PDFDocumentBuilder m_builder;
    std::vector<Page> m_pages;
    std::vector<Element> m_elements;
    std::vector<PDFObject> m_rootKids;
    std::map<PDFInteger, std::vector<int>> m_parentTree;
    std::map<PDFInteger, PDFObject> m_parentTreeEntries;
    Entries m_rootEntries;
    std::optional<PDFInteger> m_nextKey;
    PDFObjectReference m_root;
    bool m_isWithoutRoot = false;
};

/// A session over a document of a row, with the lookups the rows share
class ContentStructureFixture : public pdftest::ContentSessionFixture
{
public:
    using Kind = PDFContentNodeKind;

    explicit ContentStructureFixture(const PDFDocument& document) : pdftest::ContentSessionFixture(document) { }

    PDFDocumentPointer document() const { return m_document; }

    /// The key of a page, whose container is loaded, with the structure of the document read
    PDFContentContainerKey load(PDFInteger pageIndex = 0) const
    {
        const PDFContentContainerKey key = loadPage(pageIndex);
        m_session->loadStructure(nullptr);
        return key;
    }

    PDFContentStructureModelPointer model() const { return m_session->getStructure(); }
    PDFContentContainerPointer container(const PDFContentContainerKey& key) const { return m_session->getContainer(key); }

    /// The node of a kind with an index in the order of the content
    PDFContentNodeId node(const PDFContentContainerKey& key, Kind kind, size_t index) const
    {
        const std::vector<PDFContentNodeId> ids = getNodeIds(key, kind);
        return index < ids.size() ? ids[index] : PDFContentNodeId();
    }

    PDFContentNodeReference reference(const PDFContentContainerKey& key, Kind kind, size_t index) const
    {
        return PDFContentNodeReference{ key, node(key, kind, index) };
    }

    /// The written content of a container, as tokens
    QByteArray written(const PDFContentContainerKey& key) const
    {
        const PDFContentContainerPointer content = m_session->getContainer(key);
        if (!content)
        {
            return QByteArray("<not loaded>");
        }

        const PDFContentStreamWriteResult result = PDFContentStreamWriter::write(*content);
        return result.isSuccess() ? Documents::tokens(result.content) : QByteArray("<error>");
    }

    /// The element of the model, whose object is \p reference; -1 for none
    PDFContentStructureElementId element(PDFObjectReference reference) const
    {
        return ContentStructureFixture::element(model(), reference);
    }

    /// The root of a loaded container
    PDFContentNodeReference root(const PDFContentContainerKey& key) const
    {
        const PDFContentContainerPointer content = m_session->getContainer(key);
        return PDFContentNodeReference{ key, (content && content->getRoot()) ? content->getRoot()->getId() : PDFContentNodeId() };
    }

    /// The MCIDs of the marked contents of a loaded container, in the order of the content
    std::vector<PDFInteger> mcids(const PDFContentContainerKey& key) const
    {
        std::vector<PDFInteger> result;
        for (const PDFContentNodeId& id : getNodeIds(key, Kind::MarkedContent))
        {
            const PDFContentNodePointer item = m_session->getContainer(key)->getNode(id);
            if (item && item->getData().mcid)
            {
                result.push_back(*item->getData().mcid);
            }
        }
        return result;
    }

    /// The tag of a node of a loaded container with the model of the session
    PDFContentNodeTag tag(const PDFContentContainerKey& key, PDFContentNodeId id) const
    {
        return PDFContentTagging::getTagOfNode(m_session->getContainer(key).get(), model().get(), id);
    }

    /// The document the document writer makes of the snapshot of the session (every page); nullptr, when the
    /// writer did not write it. \p result (may be nullptr) gets the result of the writer.
    PDFDocumentPointer writeDocument(PDFContentWriteResult* result = nullptr) const
    {
        const PDFContentEditSnapshotPointer snapshot = m_session->createSnapshot();
        PDFDocumentBuilder builder(m_document.data());
        const PDFContentWriteResult writeResult = PDFContentDocumentWriter::write(m_document.data(), *snapshot, &builder, PDFContentDocumentWriter::Options(), nullptr, nullptr);
        if (result)
        {
            *result = writeResult;
        }
        return writeResult.status == PDFContentWriteResult::Status::Success ? PDFDocumentPointer(new PDFDocument(builder.build())) : PDFDocumentPointer();
    }

    static PDFContentStructureElementId element(const PDFContentStructureModelPointer& model, PDFObjectReference reference)
    {
        if (model)
        {
            for (const PDFContentStructureElement& item : model->getElements())
            {
                if (item.reference == reference && item.reference.isValid())
                {
                    return item.id;
                }
            }
        }
        return -1;
    }
};

/// Documents and lookups of the rows
class ContentStructureTestHelper
{
public:
    ContentStructureTestHelper() = delete;

    static PDFDocumentPointer createTaggedDocument()
    {
        return PDFDocumentPointer(new PDFDocument(Documents::createTaggedDocument()));
    }

    static const PDFContentStructureElement* findElementOfType(const PDFContentStructureModel& model, const char* type)
    {
        for (const PDFContentStructureElement& element : model.getElements())
        {
            if (element.type == type)
            {
                return &element;
            }
        }
        return nullptr;
    }

    /// Documents::createTaggedDocument, whose element Figure has /ID \p identifier
    static PDFDocument createTaggedDocumentWithIdentifier(const QByteArray& identifier)
    {
        PDFDocument document = Documents::createTaggedDocument();
        const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&document, nullptr);
        const PDFContentStructureElement* figure = model ? findElementOfType(*model, "Figure") : nullptr;
        if (!figure)
        {
            return document;
        }

        PDFDocumentBuilder builder(&document);
        PDFDictionaryBuilder dictionary(*builder.getObjectByReference(figure->reference).getDictionary());
        dictionary.setEntry(PDFInplaceOrMemoryString("ID"), PDFObject::createString(identifier));
        builder.setObject(figure->reference, PDFObject::createDictionary(std::move(dictionary)));
        return builder.build();
    }

    static std::vector<QByteArray> getNames(const std::vector<PDFContentStructureTypeInfo>& types)
    {
        std::vector<QByteArray> names;
        for (const PDFContentStructureTypeInfo& info : types)
        {
            names.push_back(info.name);
        }
        return names;
    }

    static PDFContentStructureChange createAddElement(PDFContentStructureElementId element, PDFContentStructureElementId parent)
    {
        PDFContentStructureChange change;
        change.action = PDFContentStructureChange::Action::AddElement;
        change.element = element;
        change.parent = parent;
        change.type = QByteArray("P");
        return change;
    }

    using Change = PDFContentStructureChange;
    using ElementId = PDFContentStructureElementId;

    static Change createAdd(ElementId element, ElementId parent, PDFInteger position, const QByteArray& type, PDFObjectReference page = PDFObjectReference())
    {
        Change change;
        change.action = Change::Action::AddElement;
        change.element = element;
        change.parent = parent;
        change.position = position;
        change.type = type;
        change.page = page;
        return change;
    }

    static Change createMove(ElementId element, ElementId parent, PDFInteger position)
    {
        Change change;
        change.action = Change::Action::MoveElement;
        change.element = element;
        change.parent = parent;
        change.position = position;
        return change;
    }

    static Change createRemove(ElementId element, Change::Removal removal)
    {
        Change change;
        change.action = Change::Action::RemoveElement;
        change.element = element;
        change.removal = removal;
        return change;
    }

    static Change createProperties(ElementId element, PDFContentStructureProperties properties)
    {
        Change change;
        change.action = Change::Action::SetElementProperties;
        change.element = element;
        change.properties = std::move(properties);
        return change;
    }

    static Change createAttach(ElementId element, PDFObjectReference page, PDFInteger key, PDFInteger mcid, PDFInteger position = -1)
    {
        Change change;
        change.action = Change::Action::AttachContent;
        change.element = element;
        change.page = page;
        change.structuralParentKey = key;
        change.mcid = mcid;
        change.position = position;
        return change;
    }

    static Change createAssignKey(PDFObjectReference page, PDFInteger key)
    {
        Change change;
        change.action = Change::Action::AssignKey;
        change.page = page;
        change.structuralParentKey = key;
        return change;
    }

    static Change createRoot()
    {
        Change change;
        change.action = Change::Action::CreateRoot;
        change.element = 0;
        return change;
    }

    static PDFContentStructureProperties rowSpan(PDFInteger value)
    {
        PDFContentStructureProperties properties;
        properties.rowSpan = value;
        return properties;
    }

    static PDFContentStructureProperties columnSpan(PDFInteger value)
    {
        PDFContentStructureProperties properties;
        properties.columnSpan = value;
        return properties;
    }

    static PDFContentStructureProperties scope(PDFContentTableAttributes::Scope value)
    {
        PDFContentStructureProperties properties;
        properties.scope = value;
        return properties;
    }

    static PDFContentStructureProperties headers(std::vector<PDFContentTableHeader> value)
    {
        PDFContentStructureProperties properties;
        properties.headers = std::move(value);
        return properties;
    }

    /// The children of an element as a text: an integer identifier "3", a marked-content reference
    /// "mcr(<index of the page>,<identifier>)", an object reference "objr", a child element by its type
    static QByteArray children(const PDFContentStructureModel& model, ElementId id, const std::vector<PDFObjectReference>& pages = { })
    {
        const PDFContentStructureElement* element = model.getElement(id);
        if (!element)
        {
            return QByteArray("<none>");
        }

        QByteArrayList items;
        for (const PDFContentStructureChild& child : element->children)
        {
            switch (child.kind)
            {
                case PDFContentStructureChild::Kind::Element:
                    items << (model.getElement(child.element) ? model.getElement(child.element)->type : QByteArray("<none>"));
                    break;

                case PDFContentStructureChild::Kind::MarkedContent:
                    items << QByteArray::number(qlonglong(child.mcid));
                    break;

                case PDFContentStructureChild::Kind::MarkedContentReference:
                {
                    const auto it = std::find(pages.cbegin(), pages.cend(), child.page);
                    items << "mcr(" + (it != pages.cend() ? QByteArray::number(qlonglong(it - pages.cbegin())) : QByteArray("?")) + "," + QByteArray::number(qlonglong(child.mcid)) + ")";
                    break;
                }

                case PDFContentStructureChild::Kind::ObjectReference:
                    items << QByteArray("objr");
                    break;
            }
        }
        return items.join(' ');
    }

    /// The item of a key of the parent tree as a text: the types of the elements of the array of a page with "-"
    /// for null ("P - Figure"), "=<type>" for the element of an object, "<foreign>", "<none>"
    static QByteArray parentTree(const PDFContentStructureModel& model, PDFInteger key)
    {
        auto it = model.getParentTree().find(key);
        if (it == model.getParentTree().cend())
        {
            return QByteArray("<none>");
        }

        auto typeOf = [&model](ElementId id) { return model.getElement(id) ? model.getElement(id)->type : QByteArray("-"); };
        switch (it->second.kind)
        {
            case PDFContentParentTreeItem::Kind::MarkedContentArray:
            {
                QByteArrayList items;
                for (const ElementId id : it->second.elements)
                {
                    items << typeOf(id);
                }
                return items.join(' ');
            }

            case PDFContentParentTreeItem::Kind::Element:
                return "=" + typeOf(it->second.elements.empty() ? ElementId(-1) : it->second.elements.front());

            case PDFContentParentTreeItem::Kind::Foreign:
                break;
        }
        return QByteArray("<foreign>");
    }

    /// The value of a key of the other entries of an element (null for none)
    static PDFObject otherEntry(const PDFContentStructureModel& model, ElementId id, const char* key)
    {
        const PDFContentStructureElement* element = model.getElement(id);
        return (element && element->otherEntries.isDictionary()) ? element->otherEntries.getDictionary()->get(key) : PDFObject();
    }

    /// An attribute object of the owner Table with more entries
    static PDFObject tableObject(Documents::DictionaryEntries entries)
    {
        Documents::DictionaryEntries all = { { "O", PDFObject::createName("Table") } };
        all.insert(all.end(), entries.cbegin(), entries.cend());
        return Documents::createDictionaryObject(std::move(all));
    }

    static PDFObject strings(const std::vector<QByteArray>& items)
    {
        std::vector<PDFObject> objects;
        for (const QByteArray& item : items)
        {
            objects.push_back(PDFObject::createString(item));
        }
        return Documents::createArrayObject(std::move(objects));
    }

    // Three paths of the rows of the commands: unit squares at x = 0, 2 and 4
    static inline const QByteArray A = QByteArray("0 0 1 1 re f");
    static inline const QByteArray B = QByteArray("2 0 1 1 re f");
    static inline const QByteArray C = QByteArray("4 0 1 1 re f");

    static QByteArray tokens(const QByteArray& content) { return Documents::tokens(content); }

    /// The elements of every key of the parent tree
    static std::map<PDFInteger, std::vector<ElementId>> parentTreeElements(const PDFContentStructureModel& model)
    {
        std::map<PDFInteger, std::vector<ElementId>> result;
        for (const auto& item : model.getParentTree())
        {
            result[item.first] = item.second.elements;
        }
        return result;
    }

    /// The name of a node of a page in a script
    static QString id(const PDFContentNodeReference& reference)
    {
        return PDFContentJson::writeNodeId(reference.container.pageIndex, { reference.node });
    }

    static QJsonArray ids(const std::vector<PDFContentNodeReference>& references)
    {
        QJsonArray result;
        for (const PDFContentNodeReference& reference : references)
        {
            result.append(id(reference));
        }
        return result;
    }

    // ---- The written document (the rows of the writer) ----

    /// The document after the writer of the structure wrote \p model into a builder of \p document (the document
    /// the model was read from); nullptr, when nothing was written. \p errors (may be nullptr) gets the errors.
    static PDFDocumentPointer writeModel(const PDFDocument& document, const PDFContentStructureModel& model, std::vector<QString>* errors = nullptr)
    {
        PDFDocumentBuilder builder(&document);
        const PDFStructureTreeWriteResult result = PDFStructureTreeWriter::write(&builder, model);
        if (errors)
        {
            *errors = result.errors;
        }
        return result.isWritten ? PDFDocumentPointer(new PDFDocument(builder.build())) : PDFDocumentPointer();
    }

    /// The same with the version of the header of the document
    static PDFDocumentPointer writeModel(const PDFDocument& document, const PDFContentStructureModel& model, PDFVersion headerVersion)
    {
        PDFDocumentBuilder builder(&document);
        const PDFStructureTreeWriteResult result = PDFStructureTreeWriter::write(&builder, model, headerVersion);
        return result.isWritten ? PDFDocumentPointer(new PDFDocument(builder.build())) : PDFDocumentPointer();
    }

    static const PDFDictionary* catalog(const PDFDocument& document)
    {
        const PDFDictionary* trailer = document.getTrailerDictionary();
        return trailer ? document.getDictionaryFromObject(trailer->get("Root")) : nullptr;
    }

    /// The structure tree root of a document; nullptr for none
    static const PDFDictionary* root(const PDFDocument& document)
    {
        const PDFDictionary* dictionary = catalog(document);
        return dictionary ? document.getDictionaryFromObject(dictionary->get("StructTreeRoot")) : nullptr;
    }

    /// The dictionary of an object; nullptr, when the object is none
    static const PDFDictionary* dictionary(const PDFDocument& document, PDFObjectReference reference)
    {
        return document.getDictionaryFromObject(PDFObject::createReference(reference));
    }

    /// The first object, in which two object tables differ, as a failure message ("object 7: <<...>> / <<...>>"); empty,
    /// when they are the same
    static QByteArray firstDifference(const PDFObjectStorage::PDFObjects& first, const PDFObjectStorage::PDFObjects& second)
    {
        for (size_t i = 0; i < qMax(first.size(), second.size()); ++i)
        {
            if (i >= first.size() || i >= second.size() || first[i] != second[i])
            {
                const QByteArray firstText = i < first.size() ? PDFDocumentWriter::getSerializedObject(first[i].object) : QByteArray("(none)");
                const QByteArray secondText = i < second.size() ? PDFDocumentWriter::getSerializedObject(second[i].object) : QByteArray("(none)");
                return "object " + QByteArray::number(qulonglong(i)) + ": " + firstText.left(500) + " / " + secondText.left(500);
            }
        }
        return QByteArray();
    }

    /// The value of a key of the parent tree of a document, whose tree is ONE node with /Nums (ISO 32000-2, 7.9.7),
    /// resolved; null for a key, which is not there
    static PDFObject parentTreeValue(const PDFDocument& document, PDFInteger key)
    {
        const PDFDictionary* rootDictionary = root(document);
        const PDFDictionary* tree = rootDictionary ? document.getDictionaryFromObject(rootDictionary->get("ParentTree")) : nullptr;
        const PDFObject numbers = tree ? document.getObject(tree->get("Nums")) : PDFObject();
        if (numbers.isArray())
        {
            const PDFArray* array = numbers.getArray();
            for (size_t i = 0; i + 1 < array->getCount(); i += 2)
            {
                if (array->getItem(i).isInt() && array->getItem(i).getInteger() == key)
                {
                    return document.getObject(array->getItem(i + 1));
                }
            }
        }
        return PDFObject();
    }

    /// The entries of a name tree, which is ONE node with /Names and nothing else (ISO 32000-2, 7.9.6: a root has no
    /// /Limits), in the order they are written: the keys and the values. No value for another shape.
    static std::optional<std::vector<std::pair<QByteArray, PDFObject>>> names(const PDFDocument& document, const PDFObject& tree)
    {
        const PDFDictionary* node = document.getDictionaryFromObject(tree);
        if (!node || node->getCount() != 1 || !node->get("Names").isArray())
        {
            return std::nullopt;
        }

        std::vector<std::pair<QByteArray, PDFObject>> result;
        const PDFArray* array = node->get("Names").getArray();
        if (array->getCount() % 2 != 0)
        {
            return std::nullopt;
        }
        for (size_t i = 0; i < array->getCount(); i += 2)
        {
            if (!array->getItem(i).isString())
            {
                return std::nullopt;
            }
            result.emplace_back(array->getItem(i).getString(), array->getItem(i + 1));
        }
        return result;
    }

    /// A node of a name tree as an object of the builder: /Names of the pairs (the order given), then \p extra
    static PDFObject nameTreeNode(PDFDocumentBuilder* builder, const std::vector<std::pair<QByteArray, PDFObject>>& items, Documents::DictionaryEntries extra = { })
    {
        std::vector<PDFObject> array;
        for (const auto& item : items)
        {
            array.push_back(PDFObject::createString(item.first));
            array.push_back(item.second);
        }

        Documents::DictionaryEntries entries;
        if (!items.empty())
        {
            entries.emplace_back("Names", Documents::createArrayObject(std::move(array)));
        }
        entries.insert(entries.end(), extra.cbegin(), extra.cend());
        return Documents::addObject(builder, Documents::createDictionaryObject(std::move(entries)));
    }

    /// The decoded content of the page of an index ("<none>", when the page has no content stream)
    static QByteArray pageContent(const PDFDocument& document, int pageIndex)
    {
        const PDFDictionary* page = dictionary(document, document.getCatalog()->getPage(size_t(pageIndex))->getPageReference());
        const PDFObject contents = page ? document.getObject(page->get("Contents")) : PDFObject();
        return contents.isStream() ? Documents::tokens(document.getDecodedStream(contents.getStream())) : QByteArray("<none>");
    }

    /// An indirect namespace dictionary (ISO 32000-2, Table 356): /Type /Namespace, /NS \p name (a byte string as it
    /// is given), /RoleMapNS \p roleMap (when it is not null)
    static PDFObject namespaceObject(PDFDocumentBuilder* builder, const QByteArray& name, PDFObject roleMap = PDFObject())
    {
        Documents::DictionaryEntries entries = { { "Type", PDFObject::createName("Namespace") }, { "NS", PDFObject::createString(name) } };
        if (!roleMap.isNull())
        {
            entries.emplace_back("RoleMapNS", std::move(roleMap));
        }
        return Documents::addObject(builder, Documents::createDictionaryObject(std::move(entries)));
    }

    /// The element of a type of a model (the first one); -1 for none
    static ElementId elementOfType(const PDFContentStructureModel& model, const char* type)
    {
        const PDFContentStructureElement* element = findElementOfType(model, type);
        return element ? element->id : ElementId(-1);
    }

    /// The identifiers of the headers of a cell with the elements they name ("h1=TH nobody=-")
    static QByteArray headersText(const PDFContentStructureModel& model, ElementId id)
    {
        QByteArrayList items;
        for (const PDFContentTableHeader& header : model.getTableAttributes(id).headers)
        {
            items << header.identifier + "=" + (model.getElement(header.element) ? model.getElement(header.element)->type : QByteArray("-"));
        }
        return items.join(' ');
    }
};

/// The table of the rows of the table attributes (ISO 32000-2, 14.8.4.8.3, Table 371):
///   Table (T) > THead (HD) > TR (R1) > TH (H1), TH (H2)
///             > TR (R2)    > TD (D1), TD (D2) > Table (T2) > TR (R3) > TH (N)
/// The entries of \p extras go into the element of their name ("D1": /A ...).
class ContentStructureTable
{
public:
    using Entries = Documents::DictionaryEntries;

    explicit ContentStructureTable(std::map<QByteArray, Entries> extras = { }) :
        document(QList<QByteArray>{ QByteArray("0 0 1 1 re f") })
    {
        T = document.addElement("Table", -1, -1, extras["T"]);
        HD = document.addElement("THead", T, -1, extras["HD"]);
        R1 = document.addElement("TR", HD, -1, extras["R1"]);
        H1 = document.addElement("TH", R1, -1, extras["H1"]);
        H2 = document.addElement("TH", R1, -1, extras["H2"]);
        R2 = document.addElement("TR", T, -1, extras["R2"]);
        D1 = document.addElement("TD", R2, -1, extras["D1"]);
        D2 = document.addElement("TD", R2, -1, extras["D2"]);
        T2 = document.addElement("Table", D2, -1, extras["T2"]);
        R3 = document.addElement("TR", T2, -1, extras["R3"]);
        N = document.addElement("TH", R3, -1, extras["N"]);
    }

    /// Builds the document and reads its model
    PDFContentStructureModelPointer read()
    {
        m_document.reset(new PDFDocument(document.build()));
        return PDFContentStructureModel::read(m_document.data(), nullptr);
    }

    PDFDocumentPointer builtDocument() const { return m_document; }

    /// The element of the model of an index of this table
    PDFContentStructureElementId id(const PDFContentStructureModelPointer& model, int index) const
    {
        return ContentStructureFixture::element(model, document.element(index));
    }

    ContentStructureDocument document;
    int T = -1;
    int HD = -1;
    int R1 = -1;
    int H1 = -1;
    int H2 = -1;
    int R2 = -1;
    int D1 = -1;
    int D2 = -1;
    int T2 = -1;
    int R3 = -1;
    int N = -1;

private:
    PDFDocumentPointer m_document;
};

/// The structure of the rows of the edits. Four pages: the page i has /StructParents i, the page 3 has none.
///   Document (D) > Sect (E, /Pg page 0) > [MCID 0, P (F, /Pg page 0) > [MCID 2], MCID 1, MCR (page 1, MCID 0)]
///                > H1 (G, /Pg page 1) > [MCID 1]
/// /ParentTree: 0 [E E F], 1 [E G], 2 [null]; /ParentTreeNextKey 3
class ContentStructureSections
{
public:
    /// \param documentPage The page of /Pg of the element Document; -1: it has none
    explicit ContentStructureSections(int documentPage = -1) :
        document(QList<QByteArray>{ QByteArray("/Sect << /MCID 0 >> BDC 0 0 1 1 re f EMC /Sect << /MCID 1 >> BDC 2 0 1 1 re f EMC /P << /MCID 2 >> BDC 4 0 1 1 re f EMC"),
                                    QByteArray("/Sect << /MCID 0 >> BDC 0 0 1 1 re f EMC /H1 << /MCID 1 >> BDC 2 0 1 1 re f EMC"),
                                    QByteArray("0 0 1 1 re f"),
                                    QByteArray("0 0 1 1 re f") })
    {
        D = document.addElement("Document", -1, documentPage);
        E = document.addElement("Sect", D, 0);
        document.addContent(E, 0, 0);
        F = document.addElement("P", E, 0);
        document.addContent(F, 0, 2);
        document.addContent(E, 0, 1);
        document.addContent(E, 1, 0, true);
        G = document.addElement("H1", D, 1);
        document.addContent(G, 1, 1);
        document.setParentTreeItem(2, 0, -1);
        document.setPageKey(3, -1);
        pages = { document.page(0), document.page(1), document.page(2), document.page(3) };
    }

    PDFContentStructureModelPointer read()
    {
        m_document.reset(new PDFDocument(document.build()));
        return PDFContentStructureModel::read(m_document.data(), nullptr);
    }

    PDFDocumentPointer builtDocument() const { return m_document; }

    PDFContentStructureElementId id(const PDFContentStructureModelPointer& model, int index) const
    {
        return ContentStructureFixture::element(model, document.element(index));
    }

    ContentStructureDocument document;
    std::vector<PDFObjectReference> pages;
    int D = -1;
    int E = -1;
    int F = -1;
    int G = -1;

private:
    PDFDocumentPointer m_document;
};

/// A tagged document of the rows of the commands: Document (D) > P (E, /Pg page 0), which has the sequences of the
/// page 0 with the given MCIDs as its children, in their order
class ContentStructureParagraph
{
public:
    explicit ContentStructureParagraph(const QList<QByteArray>& contents, const std::vector<PDFInteger>& mcids = { 0 }) :
        document(contents)
    {
        D = document.addElement("Document");
        E = document.addElement("P", D, 0);
        for (const PDFInteger mcid : mcids)
        {
            document.addContent(E, 0, mcid);
        }
    }

    ContentStructureDocument document;
    int D = -1;
    int E = -1;
};

/// The structure of the rows of DeleteTag, two pages:
///   Document (D) > [ H1 (X), H2 (Y), Sect (E, /Pg page 0) > [ MCID 0, P (F, /Pg page 0) > [ MCID 2 ], MCID 1 ] ]
/// The page 0: "/Sect << /MCID 0 >> BDC A EMC /Sect << /MCID 1 >> BDC B EMC /P << /MCID 2 >> BDC C EMC"; /ParentTree 0
/// [E E F]
class ContentStructureRemoval
{
public:
    using H = ContentStructureTestHelper;

    /// \param documentPage The page of /Pg of the element Document; -1: it has none
    explicit ContentStructureRemoval(int documentPage = -1) :
        document(QList<QByteArray>{ content(), H::A })
    {
        D = document.addElement("Document", -1, documentPage);
        X = document.addElement("H1", D);
        Y = document.addElement("H2", D);
        E = document.addElement("Sect", D, 0);
        document.addContent(E, 0, 0);
        F = document.addElement("P", E, 0);
        document.addContent(F, 0, 2);
        document.addContent(E, 0, 1);
        pages = { document.page(0), document.page(1) };
    }

    static QByteArray content()
    {
        return "/Sect << /MCID 0 >> BDC " + H::A + " EMC /Sect << /MCID 1 >> BDC " + H::B + " EMC /P << /MCID 2 >> BDC " + H::C + " EMC";
    }

    ContentStructureDocument document;
    std::vector<PDFObjectReference> pages;
    int D = -1;
    int X = -1;
    int Y = -1;
    int E = -1;
    int F = -1;
};

class ContentStructureTest : public QObject
{
    Q_OBJECT

private:
    using Change = PDFContentStructureChange;
    using ElementId = PDFContentStructureElementId;
    using Kind = PDFContentNodeKind;
    using Tag = PDFContentNodeTag;
    using Scope = PDFContentTableAttributes::Scope;
    using Source = PDFContentTableAttributes::Source;

    /// A marked content, which decides the tag of its content (a sequence with an MCID or an artifact), stands inside
    /// of another one (14.7.5.1.1: sequences do not nest; 14.8.2.2.1: no artifact inside of tagged content and no
    /// tagged content inside of an artifact). An explicit stack over the tree of the container.
    static bool hasNestedDecidingContent(const PDFContentContainer& container)
    {
        std::vector<std::pair<const PDFContentNode*, bool>> stack = { std::make_pair(container.getRoot().get(), false) };
        while (!stack.empty())
        {
            const PDFContentNode* node = stack.back().first;
            bool isInside = stack.back().second;
            stack.pop_back();
            if (!node)
            {
                continue;
            }

            const PDFContentNode::Data& data = node->getData();
            if (data.kind == PDFContentNodeKind::MarkedContent && (data.isArtifact || data.mcid.has_value()))
            {
                if (isInside)
                {
                    return true;
                }
                isInside = true;
            }

            for (const PDFContentNodePointer& child : node->getChildren())
            {
                stack.emplace_back(child.get(), isInside);
            }
        }
        return false;
    }

    /// The number of marked contents, which decide the tag of their content (a sequence with an MCID or an artifact),
    /// and which stand inside of another one (the nesting hasNestedDecidingContent finds, counted)
    static int countNestedDecidingContent(const PDFContentNode* node, bool isInside = false)
    {
        int count = 0;
        const PDFContentNode::Data& data = node->getData();
        if (data.kind == PDFContentNodeKind::MarkedContent && (data.isArtifact || data.mcid.has_value()))
        {
            count += isInside ? 1 : 0;
            isInside = true;
        }

        for (const PDFContentNodePointer& child : node->getChildren())
        {
            count += countNestedDecidingContent(child.get(), isInside);
        }
        return count;
    }

    /// The number of marked contents without an object in them (only marked contents, groups, state runs or marked
    /// points below them, or nothing); \p hasContent gets whether the node holds an object
    static int countEmptyMarkedContent(const PDFContentNode* node, bool* hasContent = nullptr)
    {
        int count = 0;
        bool isContent = false;
        switch (node->getKind())
        {
            case PDFContentNodeKind::TextObject:
            case PDFContentNodeKind::TextShow:
            case PDFContentNodeKind::Path:
            case PDFContentNodeKind::Image:
            case PDFContentNodeKind::FormUse:
            case PDFContentNodeKind::Shading:
            case PDFContentNodeKind::Opaque:
                isContent = true;
                break;

            default:
                break;
        }

        for (const PDFContentNodePointer& child : node->getChildren())
        {
            bool isChildContent = false;
            count += countEmptyMarkedContent(child.get(), &isChildContent);
            isContent = isContent || isChildContent;
        }

        if (node->getKind() == PDFContentNodeKind::MarkedContent && !isContent)
        {
            ++count;
        }
        if (hasContent)
        {
            *hasContent = isContent;
        }
        return count;
    }

    /// The model after a list of edits; nullptr with the text of the refusal
    static PDFContentStructureModelPointer apply(const PDFContentStructureModelPointer& model, const std::vector<Change>& changes, QString* errorText = nullptr)
    {
        QString text;
        PDFContentStructureModelPointer result = model->applied(changes, nullptr, &text);
        if (errorText)
        {
            *errorText = text;
        }
        return result;
    }

private Q_SLOTS:
    // The tag of a node, the content of a page, the reading order (contract 7, pdfcontenttagging.h)
    void tagOfNodePlain();
    void tagOfNodeSequence();
    void tagOfNodeNearest();
    void tagOfNodeInsideGroup();
    void tagOfNodeOrphan();
    void tagOfNodeDuplicate();
    void tagOfArtifactTyped();
    void tagOfArtifactNamedList();
    void tagWithoutModel();
    void classifyOrder();
    void classifyTwoSequences();
    void classifyNested();
    void classifyOtherPage();
    void classifyMissingMcid();
    void classifyArtifactsAndRest();
    void classifyEmptyArtifact();
    void classifyTextObjectMixed();
    void classifyForm();
    void classifyBound();
    void classifyCanceled();
    void nodesOfElement();
    void nodesOfElements();

    // The edits of the model (contracts 1 - 4, pdfcontentstructure.h)
    void editCreateRoot();
    void editAddElement();
    void editAddTooDeep();
    void editMoveElement();
    void editRemoveChildrenToParent();
    void editRemoveDetachContent();
    void editRemoveSubtree();
    void editRemoveObjectReference();
    void editAttachContent();
    void editAssignKey();
    void editSetProperties();
    void editRoleMapCircle();
    void editRevertAndReapply();
    void editIncompleteModel();
    void elementText();

    // The table attributes (contract 5)
    void tableReadDictionary();
    void tableReadArrayWithRevisions();
    void tableReadStream();
    void tableReadClass();
    void tableElementWinsOverClass();
    void tableNearestTable();
    void tableHeaderCells();
    void tableSetSpan();
    void tableSetDefaultRemoves();
    void tableSetKeepsOtherOwner();
    void tableSetSharedObject();
    void tableSetOverClass();
    void tableHeadersGiveIdentifier();
    void tableHeadersAvoidIdentifierTree();
    void tableHeadersUnknownKept();
    void tableDeleteHeaderCell();
    void tableScopeNeedsHeader();
    void tableSpanBounds();
    void tableHeaderOfOtherTable();
    void tableHostileAttributes();

    // TagContent (contract 2)
    void tagNewInEmptyDocument();
    void tagNewAfterPrevious();
    void tagNewBeforeNext();
    void tagNewByPage();
    void tagMcidAboveParentTree();
    void tagTwoRuns();
    void twoRunsInOneSequence();
    void tagRunWithStateRun();
    void tagIntoExisting();
    void tagIntoExistingOtherPage();
    void tagElementWithoutPage();
    void tagPageWithoutKey();
    void keysSharedByTwoPages();
    void keysSharedRemoveOwnItems();
    void keysLeftoverInUntaggedDocument();
    void keysOfAnnotations();
    void tagRetagWhole();
    void tagEdgeOfSequence();
    void tagMiddleOfSequence();
    void tagInsideLayer();
    void tagPartOfLayer();
    void tagRefused();
    void tagArtifact();
    void tagArtifactInsideSequence();
    void artifactInsideGroupOfSequence();
    void tagArtifactFillingLayer();
    void nestingAfterEveryCommand();
    void artifactKeepsReplacementTexts();
    void tagGroupWithArtifactRefused();
    void artifactTypeOutsideTable();
    void tagOrphan();
    void tagNoFreeMcid();

    // Untag and MarkArtifact (contract 3)
    void artifactGeneric();
    void artifactTyped();
    void artifactSubtypeNeedsPagination();
    void artifactWholeSequence();
    void artifactMiddleOfSequence();
    void artifactRetyped();
    void artifactSplitDropsBox();
    void artifactInsideLayer();
    void untagWhole();
    void untagEdge();
    void untagMiddle();
    void untagArtifact();
    void untagNothing();

    // AddTag, DeleteTag, MoveTag, SetTagProperties (contract 4)
    void addEmpty();
    void addToEmptyModel();
    void addBadPosition();
    void addTooDeep();
    void deleteContent();
    void deleteChildren();
    void deleteChildrenOtherPage();
    void deleteSubtree();
    void deleteSubtreeWithObjectReference();
    void deleteUnloadedPage();
    void deleteRoot();
    void deleteDocumentElement();
    void deleteHeaderCell();
    void moveWithinParent();
    void moveToOtherParent();
    void moveKeepsParentTree();
    void moveIntoDescendant();
    void moveSamePlace();
    void moveTwo();
    void moveSharedElement();
    void setType();
    void setTypeRoleMapped();
    void setEmptyRemoves();
    void setTooLong();
    void setUnchanged();
    void setTwoElements();

    // A structure command in the undo stack, in a script (contracts 1 and 11)
    void undoRedoEach();
    void noMerge();
    void scriptWithoutGui();
    void structureNotReadable();
    void structureNotReadableKeepsCommandsOfE0();
    void jsonRoundTrip();
    void jsonErrors();

    // The list of the structure types (pdfcontentstructuretypes.h)
    void typesOfferedInOrder();
    void typesKnownNotOffered();
    void typesMenuTexts();
    void typesElementText();
    void typesTableCells();
    void artifactKinds();

    // The names of the elements (contract 11) and the queries of the model, which the skeleton made final
    void elementTextOfDocument();
    void modelQueriesOfDocument();
    void identifierIndexCost();

    // The writer of a name tree: the one node of the skeleton (pdfnametreewriter.h)
    void nameTreeOneNode();
    void nameTreeBalanced();

    // The writer of the structure (pdfstructuretreewriter.h, contract 6)
    void writeNewElement();
    void writeTwoChildren();
    void writeMcrChild();
    void writeRemovedElement();
    void writeAssignedKey();
    void writeIdTreeAdded();
    void writeIdTreeRemoved();
    void writeIdTreeUnsorted();
    void writeIdTreeUntouched();
    void writeIdTreeBroken();
    void writeNewRoot();
    void writeMarkInfoKept();
    void writeUnknownKeysSurvive();
    void writeForeignParentTree();
    void writeTwiceSame();
    void writeUnloadedPagesUntouched();
    void writeTableAttributes();
    void writeHostileStructure();

    // The standard structure namespace of PDF 2.0 (ISO 32000-2, 14.7.4, 14.8.6; R28-7)
    void namespaceNewElement();
    void namespaceReused();
    void namespaceFirstTagging();
    void namespaceTypeChange();
    void namespaceRoleMapNS();
    void namespaceHostile();
    void namespaceUndoAndSecondWrite();

    // The commands through the document writer (contracts 4 and 6), the facts of a run (contract 1)
    void setTextsPdfDoc();
    void setTextsUnicode();
    void deleteWithIdentifier();
    void factsOfSession();

    // The listing and the run of the tool (contract 11; zadani.md 12.7)
    void listTagOfObject();
    void listReadingOrder();
    void toolTagsTwoPagesAndWrites();
    void toolFactsOfStructure();

    // The consistency table of zadani_jadro.md 4.12 (stage E0): the rows, which had no proving row; hostile MCIDs
    void consistencyAlignInSequence();
    void consistencyPasteWithoutMcid();
    void consistencyObjectReferenceUse();
    void hostileMarkedContentIds();

    // The content of a page for the structure: the queries of the result and the refusals (contract 7)
    void taggedPageQueries();

    // The hooks of the command engine (contract 1)
    void structureEditIdentifiers();
    void structureEditBound();
    void refusedEditLeavesEverything();
};

void ContentStructureTest::typesOfferedInOrder()
{
    // ISO 32000-2:2017, 14.8.4: the standard structure types of PDF 2.0 in the order of Tables 364 - 374; H1 ... H6
    // of Hn (the default namespace has no more)
    const std::vector<QByteArray> expected = {
        "Document", "DocumentFragment",                                                 // Table 364
        "Part", "Div", "Aside",                                                         // Table 365
        "P", "H1", "H2", "H3", "H4", "H5", "H6", "H", "Title", "FENote",                // Table 366
        "Sub",                                                                          // Table 367
        "Lbl", "Span", "Em", "Strong", "Link", "Annot", "Form",                         // Table 368
        "Ruby", "RB", "RT", "RP", "Warichu", "WT", "WP",                                // Table 369
        "L", "LI", "LBody",                                                             // Table 370
        "Table", "TR", "TH", "TD", "THead", "TBody", "TFoot",                           // Table 371
        "Caption", "Figure", "Formula"                                                  // Tables 372 - 374
    };
    QCOMPARE(ContentStructureTestHelper::getNames(PDFContentStructureTypes::getOfferedTypes()), expected);

    // The types only PDF 2.0 defines (Annex M) are marked, the others not
    const std::vector<QByteArray> newTypes = { "DocumentFragment", "Aside", "Title", "FENote", "Sub", "Em", "Strong" };
    for (const PDFContentStructureTypeInfo& info : PDFContentStructureTypes::getOfferedTypes())
    {
        const bool isNew = std::find(newTypes.cbegin(), newTypes.cend(), info.name) != newTypes.cend();
        QVERIFY2(info.isNewInVersion2 == isNew, info.name.constData());
        QVERIFY(info.isOffered);
    }

    QCOMPARE(PDFContentStructureTypes::findType("TH")->category, PDFContentStructureTypeInfo::Category::Table);
    QCOMPARE(PDFContentStructureTypes::findType("LI")->category, PDFContentStructureTypeInfo::Category::List);
    QCOMPARE(PDFContentStructureTypes::findType("Sub")->category, PDFContentStructureTypeInfo::Category::SubBlock);
}

void ContentStructureTest::typesKnownNotOffered()
{
    // Annex M: the types of PDF 1.7, which PDF 2.0 dropped, are known and not offered; the structure type Artifact
    // (Table 375) neither (an artifact is marked in the content). A type of a document is not known.
    const std::vector<QByteArray> dropped = { "Sect", "Art", "BlockQuote", "TOC", "TOCI", "Index", "NonStruct", "Private", "Quote", "Note", "Reference",
                                              "BibEntry", "Code" };
    for (const QByteArray& name : dropped)
    {
        const PDFContentStructureTypeInfo* info = PDFContentStructureTypes::findType(name);
        QVERIFY2(info, name.constData());
        QVERIFY2(!info->isOffered, name.constData());
        QVERIFY2(!info->isNewInVersion2, name.constData());
    }

    const PDFContentStructureTypeInfo* artifact = PDFContentStructureTypes::findType("Artifact");
    QVERIFY(artifact);
    QVERIFY(!artifact->isOffered);

    QVERIFY(!PDFContentStructureTypes::findType("Heading1"));
    QVERIFY(!PDFContentStructureTypes::findType("p"));
    QVERIFY(!PDFContentStructureTypes::findType(QByteArray()));

    // Every type of the list: the offered ones and those 14
    QCOMPARE(PDFContentStructureTypes::getTypes().size(), PDFContentStructureTypes::getOfferedTypes().size() + dropped.size() + 1);
}

void ContentStructureTest::typesMenuTexts()
{
    // The menu Tag as of the frame edit-content-v2-structure-tag-selection: P, H1, H2, H3, L, Table, Figure, Span;
    // an abbreviation with its description behind a middle dot (U+00B7), a word alone
    const std::vector<QByteArray> menu = { "P", "H1", "H2", "H3", "L", "Table", "Figure", "Span" };
    QCOMPARE(PDFContentStructureTypes::getMenuTypes(), menu);

    const QString dot = QString(QChar(0x00B7));
    QCOMPARE(PDFContentStructureTypes::getMenuText("P"), QStringLiteral("P %1 paragraph").arg(dot));
    QCOMPARE(PDFContentStructureTypes::getMenuText("H1"), QStringLiteral("H1 %1 heading 1").arg(dot));
    QCOMPARE(PDFContentStructureTypes::getMenuText("H2"), QStringLiteral("H2 %1 heading 2").arg(dot));
    QCOMPARE(PDFContentStructureTypes::getMenuText("H3"), QStringLiteral("H3 %1 heading 3").arg(dot));
    QCOMPARE(PDFContentStructureTypes::getMenuText("L"), QStringLiteral("L %1 list").arg(dot));
    QCOMPARE(PDFContentStructureTypes::getMenuText("Table"), QStringLiteral("Table"));
    QCOMPARE(PDFContentStructureTypes::getMenuText("Figure"), QStringLiteral("Figure"));
    QCOMPARE(PDFContentStructureTypes::getMenuText("Span"), QStringLiteral("Span"));

    QCOMPARE(PDFContentStructureTypes::getDescription("LI"), QStringLiteral("list item"));
    QCOMPARE(PDFContentStructureTypes::getDescription("Table"), QString());
    QCOMPARE(PDFContentStructureTypes::getDescription("Heading1"), QString());

    // A type of a document has no description: its name alone
    QCOMPARE(PDFContentStructureTypes::getMenuText("Heading1"), QStringLiteral("Heading1"));
}

void ContentStructureTest::typesElementText()
{
    // The type of an element as the tree shows it: the name as written; a type the role map leads elsewhere with
    // the standard type
    QCOMPARE(PDFContentStructureTypes::getElementText("P", "P"), QStringLiteral("P"));
    QCOMPARE(PDFContentStructureTypes::getElementText("Heading1", "H1"), QStringLiteral("Heading1 (H1)"));
    QCOMPARE(PDFContentStructureTypes::getElementText("Sect", "Sect"), QStringLiteral("Sect"));
    QCOMPARE(PDFContentStructureTypes::getElementText("Custom", QByteArray()), QStringLiteral("Custom"));
}

void ContentStructureTest::typesTableCells()
{
    // ISO 32000-2, 14.8.4.8.3, Table 371: TH and TD are the cells, TH the header cell
    QVERIFY(PDFContentStructureTypes::isTableCell("TH"));
    QVERIFY(PDFContentStructureTypes::isTableCell("TD"));
    QVERIFY(!PDFContentStructureTypes::isTableCell("TR"));
    QVERIFY(!PDFContentStructureTypes::isTableCell("Table"));
    QVERIFY(PDFContentStructureTypes::isTableHeaderCell("TH"));
    QVERIFY(!PDFContentStructureTypes::isTableHeaderCell("TD"));
    QVERIFY(PDFContentStructureTypes::isTable("Table"));
    QVERIFY(!PDFContentStructureTypes::isTable("TBody"));
    QVERIFY(!PDFContentStructureTypes::isTable("TH"));
}

void ContentStructureTest::artifactKinds()
{
    // ISO 32000-2:2017, 14.8.2.2.2, Table 363: Type is Pagination, Layout, Page or Background; Subtype (only with
    // Pagination) Header, Footer, Watermark, PageNum, LineNum, Redaction, Bates
    const std::vector<QByteArray> types = { "Pagination", "Layout", "Page", "Background" };
    QCOMPARE(PDFContentStructureTypes::getArtifactTypes(), types);

    const std::vector<QByteArray> subtypes = { "Header", "Footer", "Watermark", "PageNum", "LineNum", "Redaction", "Bates" };
    QCOMPARE(PDFContentStructureTypes::getArtifactSubtypes("Pagination"), subtypes);
    QVERIFY(PDFContentStructureTypes::getArtifactSubtypes("Layout").empty());
    QVERIFY(PDFContentStructureTypes::getArtifactSubtypes("Page").empty());
    QVERIFY(PDFContentStructureTypes::getArtifactSubtypes("Background").empty());
    QVERIFY(PDFContentStructureTypes::getArtifactSubtypes(QByteArray()).empty());

    QCOMPARE(PDFContentStructureTypes::getArtifactText("Pagination"), QStringLiteral("Pagination"));
    QCOMPARE(PDFContentStructureTypes::getArtifactText("PageNum"), QStringLiteral("Page number"));
    QCOMPARE(PDFContentStructureTypes::getArtifactText("LineNum"), QStringLiteral("Line number"));
    QCOMPARE(PDFContentStructureTypes::getArtifactText("Bates"), QStringLiteral("Bates number"));
    QCOMPARE(PDFContentStructureTypes::getArtifactText("Stamp"), QStringLiteral("Stamp"));
    QCOMPARE(PDFContentStructureTypes::getArtifactText(QByteArray()), QStringLiteral("None"));
}

void ContentStructureTest::elementTextOfDocument()
{
    // Contract 11: "root" for the structure tree root, "tag:<object number>" for an element of the document (its
    // generation is 0 here); the text gives the element back. What names no element gives -1.
    const PDFDocument document = Documents::createTaggedDocument();
    const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&document, nullptr);
    QVERIFY(model);
    QCOMPARE(model->getElements().size(), size_t(6));

    QCOMPARE(model->getElementText(0), QStringLiteral("root"));
    QCOMPARE(model->parseElementText(QStringLiteral("root")), PDFContentStructureElementId(0));

    for (PDFContentStructureElementId id = 1; id < 6; ++id)
    {
        const PDFContentStructureElement* element = model->getElement(id);
        QVERIFY(element);
        QVERIFY(element->reference.isValid());
        QCOMPARE(element->reference.generation, PDFInteger(0));

        const QString text = model->getElementText(id);
        QCOMPARE(text, QStringLiteral("tag:") + QString::number(element->reference.objectNumber));
        QCOMPARE(model->parseElementText(text), id);

        // One element has one name: the generation 0 is never written
        QCOMPARE(model->parseElementText(text + QStringLiteral(":0")), PDFContentStructureElementId(-1));
        QCOMPARE(model->parseElementText(text + QStringLiteral(":1")), PDFContentStructureElementId(-1));
    }

    // Two elements never share a name
    QVERIFY(model->getElementText(1) != model->getElementText(2));

    QCOMPARE(model->getElementText(-1), QString());
    QCOMPARE(model->getElementText(6), QString());

    const QStringList wrong = { QString(), QStringLiteral("tag:"), QStringLiteral("tag:0"), QStringLiteral("tag:-3"), QStringLiteral("tag:x"),
                                QStringLiteral("tag:999999"), QStringLiteral("tag:new1"), QStringLiteral("tag:new0"), QStringLiteral("tag:new"),
                                QStringLiteral("tag:1:2:3"), QStringLiteral("layer:1"), QStringLiteral("Root"), QStringLiteral("1") };
    for (const QString& text : wrong)
    {
        QVERIFY2(model->parseElementText(text) == -1, qPrintable(text));
    }

    // A document without a structure has no root to name
    const PDFDocument plain = Documents::createDocument(QByteArray("0 0 10 10 re f"), &Documents::createNoResources);
    const PDFContentStructureModelPointer empty = PDFContentStructureModel::read(&plain, nullptr);
    QVERIFY(empty);
    QVERIFY(empty->isEmpty());
    QCOMPARE(empty->parseElementText(QStringLiteral("root")), PDFContentStructureElementId(-1));
    QCOMPARE(empty->getElementText(0), QString());
}

void ContentStructureTest::modelQueriesOfDocument()
{
    // Documents::createTaggedDocument: the page has /StructParents 0; /ParentTree /Nums [ 0 [P Span null Figure] 1
    // Link ]. The Figure gets /ID (fig-1) here.
    const PDFDocument document = ContentStructureTestHelper::createTaggedDocumentWithIdentifier("fig-1");
    const PDFObjectReference page = document.getCatalog()->getPage(0)->getPageReference();
    const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&document, nullptr);
    QVERIFY(model);

    const PDFContentStructureElement* figure = ContentStructureTestHelper::findElementOfType(*model, "Figure");
    const PDFContentStructureElement* paragraph = ContentStructureTestHelper::findElementOfType(*model, "P");
    QVERIFY(figure && paragraph);

    // The key of a page (ISO 32000-2, 14.7.5.4, Table 359); a page the model does not know has none
    QCOMPARE(model->getStructuralParentKey(page), PDFInteger(0));
    QCOMPARE(model->getStructuralParentKey(PDFObjectReference(999999, 0)), PDFInteger(-1));
    QCOMPARE(model->getStructuralParentKey(PDFObjectReference()), PDFInteger(-1));
    QVERIFY(model->getAssignedKeys().empty());

    // The content items with one owner: the identifiers 0, 1, 3; the null item 2, an item beyond the array and
    // another key are no content of an element
    QVERIFY(model->isContentRegular(0, 0));
    QVERIFY(model->isContentRegular(0, 1));
    QVERIFY(model->isContentRegular(0, 3));
    QVERIFY(!model->isContentRegular(0, 2));
    QVERIFY(!model->isContentRegular(0, 4));
    QVERIFY(!model->isContentRegular(0, -1));
    QVERIFY(!model->isContentRegular(5, 0));

    // /ID (Table 355): the byte string names its element; nothing else does
    QCOMPARE(figure->elementId.value_or(QByteArray()), QByteArray("fig-1"));
    QCOMPARE(model->getElementByIdentifier("fig-1"), figure->id);
    QCOMPARE(model->getElementByIdentifier("fig-2"), PDFContentStructureElementId(-1));
    QCOMPARE(model->getElementByIdentifier("FIG-1"), PDFContentStructureElementId(-1));
    QCOMPARE(model->getElementByIdentifier(QByteArray()), PDFContentStructureElementId(-1));

    // Nothing was added or removed by the editor
    QCOMPARE(model->getAddedAndRemovedElementCounts(), std::make_pair(PDFInteger(0), PDFInteger(0)));
}

void ContentStructureTest::identifierIndexCost()
{
    using H = ContentStructureTestHelper;

    // R28-6: the names of the elements are resolved through indexes built ONCE per model - one pass over its
    // elements, however many names a script resolves (zadani_overeni.md 6.2). The cost is counted by the test seam
    // getIndexedElementCount (the elements visited by the passes), not timed.
    ContentStructureDocument document({ H::A });
    const int d = document.addElement("Document");
    std::vector<int> paragraphs;
    for (int i = 0; i < 199; ++i)
    {
        paragraphs.push_back(document.addElement("P", d, -1, { { "ID", PDFObject::createString("id" + QByteArray::number(i)) } }));
    }
    const PDFDocument built = document.build();
    const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&built, nullptr);
    const size_t elementCount = model->getElements().size();
    QCOMPARE(elementCount, size_t(201));

    const quint64 before = PDFContentStructureModel::getIndexedElementCount();
    for (size_t i = 0; i < 100; ++i)
    {
        const ElementId element = ContentStructureFixture::element(model, document.element(paragraphs[i]));
        const QString text = model->getElementText(element);
        QCOMPARE(text, QStringLiteral("tag:%1").arg(document.element(paragraphs[i]).objectNumber));
        QCOMPARE(model->parseElementText(text), element);
        QCOMPARE(model->getElementByIdentifier("id" + QByteArray::number(qlonglong(i))), element);
    }
    QCOMPARE(model->getElementByIdentifier(QByteArray("nobody")), ElementId(-1));
    QCOMPARE(model->parseElementText(QStringLiteral("tag:999999")), ElementId(-1));
    QCOMPARE(PDFContentStructureModel::getIndexedElementCount() - before, quint64(elementCount));

    // A model made by an edit has its own indexes: three new elements, "tag:new1" ... "tag:new3", one pass more
    QString errorText;
    const PDFContentStructureModelPointer edited = apply(model, { H::createAdd(ElementId(elementCount), 1, -1, "Span"),
                                                                  H::createAdd(ElementId(elementCount + 1), 1, 0, "Span"),
                                                                  H::createAdd(ElementId(elementCount + 2), 2, -1, "Span") }, &errorText);
    QVERIFY2(edited, qPrintable(errorText));
    const quint64 beforeEdited = PDFContentStructureModel::getIndexedElementCount();
    for (int k = 1; k <= 3; ++k)
    {
        const ElementId element = ElementId(elementCount) + k - 1;
        QCOMPARE(edited->getElementText(element), QStringLiteral("tag:new%1").arg(k));
        QCOMPARE(edited->parseElementText(QStringLiteral("tag:new%1").arg(k)), element);
    }
    QCOMPARE(edited->parseElementText(QStringLiteral("tag:new4")), ElementId(-1));
    QCOMPARE(PDFContentStructureModel::getIndexedElementCount() - beforeEdited, quint64(elementCount + 3));

    // The model read first still answers from its own indexes (no pass more)
    const quint64 beforeAgain = PDFContentStructureModel::getIndexedElementCount();
    QCOMPARE(model->parseElementText(QStringLiteral("tag:new1")), ElementId(-1));
    QCOMPARE(PDFContentStructureModel::getIndexedElementCount(), beforeAgain);
}

void ContentStructureTest::nameTreeOneNode()
{
    // ISO 32000-2, 7.9.6, Table 36: the root of a small tree holds /Names [key1 value1 key2 value2 ...] with the keys
    // sorted "in lexical order" by their bytes - "a" < "ab" < "b" < 0xE9 (the bytes compared as unsigned), whatever
    // the order they were given in; the root has no /Limits; the values as they are
    std::map<QByteArray, PDFObject> items;
    items[QByteArray("b")] = PDFObject::createInteger(2);
    items[QByteArray("\xE9")] = PDFObject::createInteger(4);
    items[QByteArray("ab")] = PDFObject::createReference(PDFObjectReference(7, 0));
    items[QByteArray("a")] = PDFObject::createInteger(1);

    const PDFObject root = PDFNameTreeWriter::write(nullptr, items);
    QVERIFY(root.isDictionary());
    const PDFDictionary* dictionary = root.getDictionary();
    QCOMPARE(dictionary->getCount(), size_t(1));
    QVERIFY(!dictionary->hasKey("Limits"));
    QVERIFY(!dictionary->hasKey("Kids"));

    const PDFObject& names = dictionary->get("Names");
    QVERIFY(names.isArray());
    const PDFArray* array = names.getArray();
    QCOMPARE(array->getCount(), size_t(8));

    const std::vector<QByteArray> expectedKeys = { QByteArray("a"), QByteArray("ab"), QByteArray("b"), QByteArray("\xE9") };
    for (size_t i = 0; i < expectedKeys.size(); ++i)
    {
        QVERIFY(array->getItem(2 * i).isString());
        QCOMPARE(array->getItem(2 * i).getString(), expectedKeys[i]);
    }
    QCOMPARE(array->getItem(1).getInteger(), PDFInteger(1));
    QVERIFY(array->getItem(3).isReference());
    QCOMPARE(array->getItem(3).getReference(), PDFObjectReference(7, 0));
    QCOMPARE(array->getItem(5).getInteger(), PDFInteger(2));
    QCOMPARE(array->getItem(7).getInteger(), PDFInteger(4));

    // An empty tree is a root with an empty array
    const PDFObject emptyRoot = PDFNameTreeWriter::write(nullptr, std::map<QByteArray, PDFObject>());
    QVERIFY(emptyRoot.isDictionary());
    QVERIFY(emptyRoot.getDictionary()->get("Names").isArray());
    QCOMPARE(emptyRoot.getDictionary()->get("Names").getArray()->getCount(), size_t(0));
}

void ContentStructureTest::taggedPageQueries()
{
    // The queries of a classified page over data set by hand
    PDFContentTaggedPage page;
    PDFContentTaggedItem first;
    first.number = 1;
    first.element = 4;
    first.objects = { PDFContentNodeId{ 10 } };
    PDFContentTaggedItem second;
    second.number = 2;
    second.element = 2;
    second.objects = { PDFContentNodeId{ 11 }, PDFContentNodeId{ 12 } };
    page.items = { first, second };

    PDFContentTaggedArtifact header;
    header.objects = { PDFContentNodeId{ 20 }, PDFContentNodeId{ 21 } };
    PDFContentTaggedArtifact empty;
    PDFContentTaggedArtifact footer;
    footer.objects = { PDFContentNodeId{ 30 } };
    page.artifacts = { header, empty, footer };

    QVERIFY(page.getItem(4));
    QCOMPARE(page.getItem(4)->number, PDFInteger(1));
    QVERIFY(page.getItem(2));
    QCOMPARE(page.getItem(2)->number, PDFInteger(2));
    QCOMPARE(page.getItem(2)->objects.size(), size_t(2));
    QVERIFY(!page.getItem(3));
    QVERIFY(!page.getItem(-1));

    // The objects of the artifacts in the order of the artifacts
    const std::vector<PDFContentNodeId> expected = { PDFContentNodeId{ 20 }, PDFContentNodeId{ 21 }, PDFContentNodeId{ 30 } };
    QCOMPARE(page.getArtifactObjects(), expected);
    QVERIFY(PDFContentTaggedPage().getArtifactObjects().empty());

    // No container, a cancellation: no answer. A page: its key, the versions of what was classified
    QVERIFY(!PDFContentTagging::classify(nullptr, nullptr, nullptr));
    QVERIFY(!PDFContentTagging::classifyLoaded(nullptr, PDFContentContainerKey()));

    PDFContentEditSession session(ContentStructureTestHelper::createTaggedDocument(), PDFCMSPointer(), nullptr);
    const PDFContentContainerKey key = session.getPageKey(0);
    QVERIFY(!PDFContentTagging::classifyLoaded(&session, key));     // The container is not loaded

    QString errorText;
    QVERIFY2(session.loadContainer(key, nullptr, &errorText), qPrintable(errorText));
    QVERIFY(session.loadStructure(nullptr));
    const PDFContentContainerPointer container = session.getContainer(key);
    QVERIFY(container);

    const ContentStructureCanceledControl canceled;
    QVERIFY(!PDFContentTagging::classify(container, session.getStructure(), &canceled));

    const PDFContentTaggedPagePointer classified = PDFContentTagging::classifyLoaded(&session, key);
    QVERIFY(classified);
    QCOMPARE(classified->container, key);
    QCOMPARE(classified->containerVersion, container->getVersion());
    QCOMPARE(classified->structureVersion, session.getStructure()->getVersion());
    QVERIFY(classified->isPage);
    QCOMPARE(classified->structuralParentKey, PDFInteger(0));      // /StructParents 0 of the page

    // Without a model the version of the structure is 0
    const PDFContentTaggedPagePointer withoutModel = PDFContentTagging::classify(container, nullptr, nullptr);
    QVERIFY(withoutModel);
    QCOMPARE(withoutModel->structureVersion, quint64(0));
}

void ContentStructureTest::structureEditIdentifiers()
{
    // Contract 1: a new element gets the number of the elements of the model and of those the command has added
    // before - the tagged document has the root and five elements, so 6, then 7; an edit, which adds no element,
    // takes no number. The model applies the list once, at the end of the command: the element 1 (Document) has
    // the two new elements behind its four children, and its title.
    using H = ContentStructureTestHelper;
    PDFContentEditSession session(H::createTaggedDocument(), PDFCMSPointer(), nullptr);

    PDFContentStructureChange properties;
    properties.action = PDFContentStructureChange::Action::SetElementProperties;
    properties.element = 1;
    properties.properties.title = QStringLiteral("Title");

    const std::shared_ptr<ContentStructureEditCommand> command =
            std::make_shared<ContentStructureEditCommand>(std::vector<PDFContentStructureChange>{ H::createAddElement(6, 1), properties, H::createAddElement(7, 1), properties });
    QString errorText;
    QVERIFY2(session.execute(command, &errorText), qPrintable(errorText));

    const std::vector<PDFContentStructureElementId> expected = { 6, 7, 7, 8 };
    QCOMPARE(command->allocated, expected);
    QCOMPARE(command->acceptedEdits, size_t(4));

    const PDFContentStructureModelPointer model = session.getStructure();
    QVERIFY(model);
    QCOMPARE(model->getElements().size(), size_t(8));
    QCOMPARE(model->getElement(1)->type, QByteArray("Document"));
    QCOMPARE(H::children(*model, 1), QByteArray("P Span Figure Link P P"));
    QCOMPARE(model->getElement(6)->parent, PDFContentStructureElementId(1));
    QCOMPARE(model->getElement(7)->parent, PDFContentStructureElementId(1));
    QCOMPARE(model->getElement(1)->title.value_or(QString()), QStringLiteral("Title"));
    QCOMPARE(model->getAddedAndRemovedElementCounts(), std::make_pair(PDFInteger(2), PDFInteger(0)));

    // One step of the undo stack: the model before is back
    QVERIFY(session.getUndoStack()->canUndo());
    QVERIFY(session.undo().has_value());
    QCOMPARE(session.getStructure()->getElements().size(), size_t(6));
    QVERIFY(!session.getStructure()->getElement(1)->title.has_value());
    QVERIFY(!session.getStructure()->isModified());
}

void ContentStructureTest::structureEditBound()
{
    // Contract 1, bounds: PDFContentCommand::MAXIMUM_NODES_OF_COMMAND edits of one command are taken, the next one
    // is refused with the text of the bound
    using H = ContentStructureTestHelper;
    PDFContentEditSession session(H::createTaggedDocument(), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadStructure(nullptr));
    const PDFContentStructureModelPointer before = session.getStructure();

    PDFContentStructureChange properties;
    properties.action = PDFContentStructureChange::Action::SetElementProperties;
    properties.element = 1;
    properties.properties.title = QStringLiteral("Title");

    const std::shared_ptr<ContentStructureEditCommand> command =
            std::make_shared<ContentStructureEditCommand>(std::vector<PDFContentStructureChange>(PDFContentCommand::MAXIMUM_NODES_OF_COMMAND + 1, properties));
    QString errorText;
    QVERIFY(!session.execute(command, &errorText));
    QCOMPARE(command->acceptedEdits, size_t(PDFContentCommand::MAXIMUM_NODES_OF_COMMAND));
    QVERIFY(!command->editErrorText.isEmpty());
    QCOMPARE(errorText, command->editErrorText);

    // The text names the bound (the number is written by the locale: only its digits are compared)
    QString digits;
    for (const QChar character : std::as_const(errorText))
    {
        if (character.isDigit())
        {
            digits += character;
        }
    }
    QCOMPARE(digits, QStringLiteral("100000"));
    QCOMPARE(session.getStructure(), before);
    QVERIFY(!session.getUndoStack()->canUndo());
}

void ContentStructureTest::refusedEditLeavesEverything()
{
    // Contract 1: a list of edits the model cannot apply (a new element under a parent, which does not exist)
    // refuses the WHOLE command with the text of the model - the model of the session is the same object, nothing is
    // on the undo stack, the counter of the node identifiers is set back. The command is no "nothing to change": it
    // has replaced an object too.
    using H = ContentStructureTestHelper;
    PDFContentEditSession session(H::createTaggedDocument(), PDFCMSPointer(), nullptr);
    QVERIFY(session.loadStructure(nullptr));
    const PDFContentStructureModelPointer before = session.getStructure();
    QVERIFY(before);
    const quint64 counterBefore = session.getNodeIdCounter();

    const std::shared_ptr<ContentStructureEditCommand> command =
            std::make_shared<ContentStructureEditCommand>(std::vector<PDFContentStructureChange>{ H::createAddElement(6, 999999) });
    QString errorText;
    QVERIFY(!session.execute(command, &errorText));
    QCOMPARE(command->acceptedEdits, size_t(1));        // The engine took the edit; the model refused the list
    QVERIFY(command->editErrorText.isEmpty());
    QVERIFY(!errorText.isEmpty());
    QCOMPARE(session.getStructure(), before);
    QVERIFY(!session.getStructure()->isModified());
    QCOMPARE(session.getNodeIdCounter(), counterBefore);
    QVERIFY(!session.getUndoStack()->canUndo());

    // The same command without an edit is applied: the refusal above was the one of the structure
    const std::shared_ptr<ContentStructureEditCommand> plain = std::make_shared<ContentStructureEditCommand>(std::vector<PDFContentStructureChange>());
    QVERIFY2(session.execute(plain, &errorText), qPrintable(errorText));
    QVERIFY(session.getUndoStack()->canUndo());
    QCOMPARE(session.getStructure(), before);
}

// ---------------------------------------------------------------------------------------------------------------------
//  Contract 7: the tag of a node, the content of a page, the reading order (ISO 32000-2, 14.7.5.2, 14.7.5.4,
//  14.8.2.2.2, 14.8.2.5.1). The expected lists are worked out by hand from the content and the structure of each row.
// ---------------------------------------------------------------------------------------------------------------------

void ContentStructureTest::tagOfNodePlain()
{
    // A bare path of a tagged document: no marked content speaks for it
    ContentStructureDocument document({ QByteArray("0 0 1 1 re f") });
    document.addElement("Document");
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();
    QVERIFY(key.isValid());

    const Tag tag = PDFContentTagging::getTagOfNode(fixture.container(key).get(), fixture.model().get(), fixture.node(key, Kind::Path, 0));
    QVERIFY(tag.kind == Tag::Kind::NotTagged);
    QVERIFY(!tag.isOrphan);
    QVERIFY(!tag.sequence.isValid());
    QCOMPARE(tag.mcid, PDFInteger(-1));
    QCOMPARE(tag.element, ElementId(-1));

    // An unknown node and no container
    QVERIFY(PDFContentTagging::getTagOfNode(fixture.container(key).get(), fixture.model().get(), PDFContentNodeId{ 999999 }) == Tag());
    QVERIFY(PDFContentTagging::getTagOfNode(nullptr, fixture.model().get(), fixture.node(key, Kind::Path, 0)) == Tag());
}

void ContentStructureTest::tagOfNodeSequence()
{
    // 14.7.5.2, 14.7.5.4: the sequence /MCID 0 of the page with /StructParents 0 belongs to ParentTree[0][0] = P. The
    // model numbers the root 0, Document 1, P 2.
    ContentStructureDocument document({ QByteArray("/P << /MCID 0 >> BDC 0 0 1 1 re f EMC") });
    const int d = document.addElement("Document");
    const int p = document.addElement("P", d, 0);
    document.addContent(p, 0, 0);
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();

    QCOMPARE(fixture.element(document.element(p)), ElementId(2));
    const PDFContentNodeId sequence = fixture.node(key, Kind::MarkedContent, 0);
    QVERIFY(sequence.isValid());

    for (const PDFContentNodeId node : { fixture.node(key, Kind::Path, 0), sequence })
    {
        const Tag tag = PDFContentTagging::getTagOfNode(fixture.container(key).get(), fixture.model().get(), node);
        QVERIFY(tag.kind == Tag::Kind::Tagged);
        QCOMPARE(tag.element, ElementId(2));
        QCOMPARE(tag.mcid, PDFInteger(0));
        QCOMPARE(tag.sequence, sequence);
        QVERIFY(!tag.isOrphan);
        QVERIFY(tag.artifactType.isEmpty() && tag.artifactSubtype.isEmpty());
    }
}

void ContentStructureTest::tagOfNodeNearest()
{
    // The nearest marked content decides: the first path is in the artifact inside of the paragraph, the second one
    // in the paragraph itself
    ContentStructureDocument document({ QByteArray("/P << /MCID 0 >> BDC /Artifact BMC 0 0 1 1 re f EMC 2 0 1 1 re f EMC") });
    const int p = document.addElement("P", document.addElement("Document"), 0);
    document.addContent(p, 0, 0);
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();

    const Tag first = PDFContentTagging::getTagOfNode(fixture.container(key).get(), fixture.model().get(), fixture.node(key, Kind::Path, 0));
    QVERIFY(first.kind == Tag::Kind::Artifact);
    QCOMPARE(first.sequence, fixture.node(key, Kind::MarkedContent, 1));
    QCOMPARE(first.element, ElementId(-1));
    QCOMPARE(first.mcid, PDFInteger(-1));

    const Tag second = PDFContentTagging::getTagOfNode(fixture.container(key).get(), fixture.model().get(), fixture.node(key, Kind::Path, 1));
    QVERIFY(second.kind == Tag::Kind::Tagged);
    QCOMPARE(second.sequence, fixture.node(key, Kind::MarkedContent, 0));
    QCOMPARE(second.element, fixture.element(document.element(p)));

    // The same in the lists: one item with the second path, one artifact with the first
    const PDFContentTaggedPagePointer page = PDFContentTagging::classify(fixture.container(key), fixture.model(), nullptr);
    QVERIFY(page);
    QCOMPARE(page->items.size(), size_t(1));
    QCOMPARE(page->items.front().objects, std::vector<PDFContentNodeId>{ fixture.node(key, Kind::Path, 1) });
    QCOMPARE(page->artifacts.size(), size_t(1));
    QCOMPARE(page->artifacts.front().objects, std::vector<PDFContentNodeId>{ fixture.node(key, Kind::Path, 0) });
    QVERIFY(page->notTagged.empty());
}

void ContentStructureTest::tagOfNodeInsideGroup()
{
    // The climb passes the group q ... Q
    ContentStructureDocument document({ QByteArray("/P << /MCID 0 >> BDC q 0 0 1 1 re f Q EMC") });
    const int p = document.addElement("P", document.addElement("Document"), 0);
    document.addContent(p, 0, 0);
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();

    const Tag tag = PDFContentTagging::getTagOfNode(fixture.container(key).get(), fixture.model().get(), fixture.node(key, Kind::Path, 0));
    QVERIFY(tag.kind == Tag::Kind::Tagged);
    QCOMPARE(tag.element, fixture.element(document.element(p)));
    QCOMPARE(tag.sequence, fixture.node(key, Kind::MarkedContent, 0));
}

void ContentStructureTest::tagOfNodeOrphan()
{
    // 14.7.5.4: the parent tree gives the MCID 5 no element - the sequence is not tagged for the editor
    ContentStructureDocument document({ QByteArray("/P << /MCID 5 >> BDC 0 0 1 1 re f EMC") });
    document.addElement("Document");
    document.setParentTreeItem(0, 0, -1);
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();

    const Tag tag = PDFContentTagging::getTagOfNode(fixture.container(key).get(), fixture.model().get(), fixture.node(key, Kind::Path, 0));
    QVERIFY(tag.kind == Tag::Kind::NotTagged);
    QVERIFY(tag.isOrphan);
    QCOMPARE(tag.mcid, PDFInteger(5));
    QCOMPARE(tag.sequence, fixture.node(key, Kind::MarkedContent, 0));
    QCOMPARE(tag.element, ElementId(-1));

    const PDFContentTaggedPagePointer page = PDFContentTagging::classify(fixture.container(key), fixture.model(), nullptr);
    QVERIFY(page);
    QVERIFY(page->items.empty());
    QCOMPARE(page->notTagged, std::vector<PDFContentNodeId>{ fixture.node(key, Kind::Path, 0) });
}

void ContentStructureTest::tagOfNodeDuplicate()
{
    // The MCID 0 twice in the content, and two elements list it (14.7.5.2: an identifier "uniquely identifies the
    // marked-content sequence within its content stream" - it does not here): the parent tree can name one element
    // only, the content is not regular and neither sequence is tagged
    const QByteArray content("/P << /MCID 0 >> BDC 0 0 1 1 re f EMC /P << /MCID 0 >> BDC 2 0 1 1 re f EMC");
    {
        ContentStructureDocument document({ content });
        const int d = document.addElement("Document");
        const int a = document.addElement("P", d, 0);
        const int b = document.addElement("H1", d, 0);
        document.addContent(a, 0, 0);
        document.addKid(b, PDFObject::createInteger(0));
        ContentStructureFixture fixture(document.build());
        const PDFContentContainerKey key = fixture.load();

        QVERIFY(!fixture.model()->isContentRegular(0, 0));
        QCOMPARE(fixture.model()->getElementOfMarkedContent(0, 0), fixture.element(document.element(a)));
        for (size_t i = 0; i < 2; ++i)
        {
            const Tag tag = PDFContentTagging::getTagOfNode(fixture.container(key).get(), fixture.model().get(), fixture.node(key, Kind::Path, i));
            QVERIFY(tag.kind == Tag::Kind::NotTagged);
            QVERIFY(tag.isOrphan);
            QCOMPARE(tag.mcid, PDFInteger(0));
            QCOMPARE(tag.sequence, fixture.node(key, Kind::MarkedContent, i));
        }

        const PDFContentTaggedPagePointer page = PDFContentTagging::classify(fixture.container(key), fixture.model(), nullptr);
        QVERIFY(page->items.empty());
        QCOMPARE(page->notTagged.size(), size_t(2));
    }

    // One element lists the identifier once: the model is regular, and both sequences are content of that element
    // (the definition of contract 7 asks the model only); they are two sequences of one item
    {
        ContentStructureDocument document({ content });
        const int a = document.addElement("P", document.addElement("Document"), 0);
        document.addContent(a, 0, 0);
        ContentStructureFixture fixture(document.build());
        const PDFContentContainerKey key = fixture.load();

        const PDFContentTaggedPagePointer page = PDFContentTagging::classify(fixture.container(key), fixture.model(), nullptr);
        QCOMPARE(page->items.size(), size_t(1));
        QCOMPARE(page->items.front().mcids, (std::vector<PDFInteger>{ 0, 0 }));
        QCOMPARE(page->items.front().objects, (std::vector<PDFContentNodeId>{ fixture.node(key, Kind::Path, 0), fixture.node(key, Kind::Path, 1) }));
    }
}

void ContentStructureTest::tagOfArtifactTyped()
{
    // 14.8.2.2.2, Table 363: /Type and /Subtype of the property list of an artifact; a generic artifact has none
    ContentStructureDocument document({ QByteArray("/Artifact << /Type /Pagination /Subtype /Footer >> BDC 0 0 1 1 re f EMC /Artifact BMC 2 0 1 1 re f EMC") });
    document.addElement("Document");
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();

    const Tag typed = PDFContentTagging::getTagOfNode(fixture.container(key).get(), fixture.model().get(), fixture.node(key, Kind::Path, 0));
    QVERIFY(typed.kind == Tag::Kind::Artifact);
    QCOMPARE(typed.artifactType, QByteArray("Pagination"));
    QCOMPARE(typed.artifactSubtype, QByteArray("Footer"));
    QCOMPARE(typed.sequence, fixture.node(key, Kind::MarkedContent, 0));
    QVERIFY(!typed.isOrphan);

    const Tag generic = PDFContentTagging::getTagOfNode(fixture.container(key).get(), fixture.model().get(), fixture.node(key, Kind::Path, 1));
    QVERIFY(generic.kind == Tag::Kind::Artifact);
    QVERIFY(generic.artifactType.isEmpty());
    QVERIFY(generic.artifactSubtype.isEmpty());
}

void ContentStructureTest::tagOfArtifactNamedList()
{
    // 14.6.2: a property list named in /Properties of the resources
    ContentStructureDocument document({ QByteArray("/Artifact /PL0 BDC 0 0 1 1 re f EMC") });
    document.addElement("Document");
    document.setPageResources(0, { { "Properties", Documents::createDictionaryObject({ { "PL0", Documents::createDictionaryObject({ { "Type", PDFObject::createName("Layout") } }) } }) } });
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();

    const Tag tag = PDFContentTagging::getTagOfNode(fixture.container(key).get(), fixture.model().get(), fixture.node(key, Kind::Path, 0));
    QVERIFY(tag.kind == Tag::Kind::Artifact);
    QCOMPARE(tag.artifactType, QByteArray("Layout"));
    QVERIFY(tag.artifactSubtype.isEmpty());
}

void ContentStructureTest::tagWithoutModel()
{
    // Without a structure model nothing is tagged by an element; an artifact is an artifact all the same
    ContentStructureDocument document({ QByteArray("/P << /MCID 0 >> BDC 0 0 1 1 re f EMC /Artifact BMC 2 0 1 1 re f EMC") });
    const int p = document.addElement("P", document.addElement("Document"), 0);
    document.addContent(p, 0, 0);
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();

    const Tag sequence = PDFContentTagging::getTagOfNode(fixture.container(key).get(), nullptr, fixture.node(key, Kind::Path, 0));
    QVERIFY(sequence.kind == Tag::Kind::NotTagged);
    QVERIFY(sequence.isOrphan);
    QCOMPARE(sequence.mcid, PDFInteger(0));

    const Tag artifact = PDFContentTagging::getTagOfNode(fixture.container(key).get(), nullptr, fixture.node(key, Kind::Path, 1));
    QVERIFY(artifact.kind == Tag::Kind::Artifact);

    const PDFContentTaggedPagePointer page = PDFContentTagging::classify(fixture.container(key), nullptr, nullptr);
    QVERIFY(page);
    QVERIFY(page->items.empty());
    QCOMPARE(page->notTagged, std::vector<PDFContentNodeId>{ fixture.node(key, Kind::Path, 0) });
    QCOMPARE(page->artifacts.size(), size_t(1));
}

void ContentStructureTest::classifyOrder()
{
    // 14.8.2.5.1: the logical content order is the depth-first order of the structure - Document > [A (MCID 0),
    // B (MCID 1)] -, not the order of the content (MCID 1 is painted first)
    ContentStructureDocument document({ QByteArray("/H1 << /MCID 1 >> BDC 0 0 1 1 re f EMC /P << /MCID 0 >> BDC 2 0 1 1 re f EMC") });
    const int d = document.addElement("Document");
    const int a = document.addElement("P", d, 0);
    const int b = document.addElement("H1", d, 0);
    document.addContent(a, 0, 0);
    document.addContent(b, 0, 1);
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();

    const PDFContentTaggedPagePointer page = PDFContentTagging::classify(fixture.container(key), fixture.model(), nullptr);
    QVERIFY(page);
    QVERIFY(page->isComplete);
    QCOMPARE(page->items.size(), size_t(2));

    QCOMPARE(page->items[0].number, PDFInteger(1));
    QCOMPARE(page->items[0].element, fixture.element(document.element(a)));
    QCOMPARE(page->items[0].mcids, std::vector<PDFInteger>{ 0 });
    QCOMPARE(page->items[0].sequences, std::vector<PDFContentNodeId>{ fixture.node(key, Kind::MarkedContent, 1) });
    QCOMPARE(page->items[0].objects, std::vector<PDFContentNodeId>{ fixture.node(key, Kind::Path, 1) });

    QCOMPARE(page->items[1].number, PDFInteger(2));
    QCOMPARE(page->items[1].element, fixture.element(document.element(b)));
    QCOMPARE(page->items[1].mcids, std::vector<PDFInteger>{ 1 });
    QCOMPARE(page->items[1].sequences, std::vector<PDFContentNodeId>{ fixture.node(key, Kind::MarkedContent, 0) });
    QCOMPARE(page->items[1].objects, std::vector<PDFContentNodeId>{ fixture.node(key, Kind::Path, 0) });

    QVERIFY(page->artifacts.empty());
    QVERIFY(page->notTagged.empty());
    QCOMPARE(page->getItem(fixture.element(document.element(b))), &page->items[1]);
}

void ContentStructureTest::classifyTwoSequences()
{
    // One number per ELEMENT: A has the MCIDs 0 and 2, B the MCID 1 between them in the content; the tree order is
    // A, B - so A (0, 2) is the item 1 and B (1) the item 2
    ContentStructureDocument document({ QByteArray("/P << /MCID 0 >> BDC 0 0 1 1 re f EMC /H1 << /MCID 1 >> BDC 2 0 1 1 re f EMC /P << /MCID 2 >> BDC 4 0 1 1 re f EMC") });
    const int d = document.addElement("Document");
    const int a = document.addElement("P", d, 0);
    const int b = document.addElement("H1", d, 0);
    document.addContent(a, 0, 0);
    document.addContent(a, 0, 2);
    document.addContent(b, 0, 1);
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();

    const PDFContentTaggedPagePointer page = PDFContentTagging::classify(fixture.container(key), fixture.model(), nullptr);
    QCOMPARE(page->items.size(), size_t(2));
    QCOMPARE(page->items[0].element, fixture.element(document.element(a)));
    QCOMPARE(page->items[0].number, PDFInteger(1));
    QCOMPARE(page->items[0].mcids, (std::vector<PDFInteger>{ 0, 2 }));
    QCOMPARE(page->items[0].sequences, (std::vector<PDFContentNodeId>{ fixture.node(key, Kind::MarkedContent, 0), fixture.node(key, Kind::MarkedContent, 2) }));
    QCOMPARE(page->items[0].objects, (std::vector<PDFContentNodeId>{ fixture.node(key, Kind::Path, 0), fixture.node(key, Kind::Path, 2) }));
    QCOMPARE(page->items[1].element, fixture.element(document.element(b)));
    QCOMPARE(page->items[1].number, PDFInteger(2));
    QCOMPARE(page->items[1].mcids, std::vector<PDFInteger>{ 1 });
    QCOMPARE(page->items[1].objects, std::vector<PDFContentNodeId>{ fixture.node(key, Kind::Path, 1) });
}

void ContentStructureTest::classifyNested()
{
    // P > [MCID 0, Span > [MCID 1]]: depth first, the paragraph 1, the span 2
    ContentStructureDocument document({ QByteArray("/P << /MCID 0 >> BDC 0 0 1 1 re f EMC /Span << /MCID 1 >> BDC 2 0 1 1 re f EMC") });
    const int p = document.addElement("P", document.addElement("Document"), 0);
    document.addContent(p, 0, 0);
    const int span = document.addElement("Span", p, 0);
    document.addContent(span, 0, 1);
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();

    const PDFContentTaggedPagePointer page = PDFContentTagging::classify(fixture.container(key), fixture.model(), nullptr);
    QCOMPARE(page->items.size(), size_t(2));
    QCOMPARE(page->items[0].element, fixture.element(document.element(p)));
    QCOMPARE(page->items[0].number, PDFInteger(1));
    QCOMPARE(page->items[0].objects, std::vector<PDFContentNodeId>{ fixture.node(key, Kind::Path, 0) });
    QCOMPARE(page->items[1].element, fixture.element(document.element(span)));
    QCOMPARE(page->items[1].number, PDFInteger(2));
    QCOMPARE(page->items[1].objects, std::vector<PDFContentNodeId>{ fixture.node(key, Kind::Path, 1) });
}

void ContentStructureTest::classifyOtherPage()
{
    // One element with content on two pages (an integer on its /Pg, a marked-content reference on the other,
    // Table 357): the item of each page holds the sequence of that page only
    const QByteArray content("/P << /MCID 0 >> BDC 0 0 1 1 re f EMC");
    ContentStructureDocument document({ content, content });
    const int e = document.addElement("P", document.addElement("Document"), 0);
    document.addContent(e, 0, 0);
    document.addContent(e, 1, 0, true);
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey first = fixture.load(0);
    const PDFContentContainerKey second = fixture.load(1);
    QVERIFY(first.isValid() && second.isValid());

    for (const PDFContentContainerKey& key : { first, second })
    {
        const PDFContentTaggedPagePointer page = PDFContentTagging::classify(fixture.container(key), fixture.model(), nullptr);
        QVERIFY(page);
        QCOMPARE(page->structuralParentKey, key.pageIndex);
        QCOMPARE(page->items.size(), size_t(1));
        QCOMPARE(page->items[0].element, fixture.element(document.element(e)));
        QCOMPARE(page->items[0].number, PDFInteger(1));
        QCOMPARE(page->items[0].mcids, std::vector<PDFInteger>{ 0 });
        QCOMPARE(page->items[0].sequences, std::vector<PDFContentNodeId>{ fixture.node(key, Kind::MarkedContent, 0) });
        QCOMPARE(page->items[0].objects, std::vector<PDFContentNodeId>{ fixture.node(key, Kind::Path, 0) });
    }
}

void ContentStructureTest::classifyMissingMcid()
{
    // The structure lists A (MCID 0), B (MCID 3), C (MCID 1); the content has no MCID 3: B has no item and the
    // numbers stay consecutive
    ContentStructureDocument document({ QByteArray("/P << /MCID 0 >> BDC 0 0 1 1 re f EMC /H2 << /MCID 1 >> BDC 2 0 1 1 re f EMC") });
    const int d = document.addElement("Document");
    const int a = document.addElement("P", d, 0);
    const int b = document.addElement("H1", d, 0);
    const int c = document.addElement("H2", d, 0);
    document.addContent(a, 0, 0);
    document.addContent(b, 0, 3);
    document.addContent(c, 0, 1);
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();

    QCOMPARE(fixture.model()->getReadingOrder(0), (std::vector<PDFInteger>{ 0, 3, 1 }));
    const PDFContentTaggedPagePointer page = PDFContentTagging::classify(fixture.container(key), fixture.model(), nullptr);
    QCOMPARE(page->items.size(), size_t(2));
    QCOMPARE(page->items[0].element, fixture.element(document.element(a)));
    QCOMPARE(page->items[0].number, PDFInteger(1));
    QCOMPARE(page->items[1].element, fixture.element(document.element(c)));
    QCOMPARE(page->items[1].number, PDFInteger(2));
    QVERIFY(!page->getItem(fixture.element(document.element(b))));
}

void ContentStructureTest::classifyArtifactsAndRest()
{
    // Two artifacts and a bare path between them: no item, the artifacts in the order of the content with their types
    ContentStructureDocument document({ QByteArray("/Artifact BMC 0 0 1 1 re f EMC 2 0 1 1 re f /Artifact << /Type /Layout >> BDC 4 0 1 1 re f 6 0 1 1 re f EMC") });
    document.addElement("Document");
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();

    const PDFContentTaggedPagePointer page = PDFContentTagging::classify(fixture.container(key), fixture.model(), nullptr);
    QVERIFY(page->items.empty());
    QCOMPARE(page->artifacts.size(), size_t(2));
    QCOMPARE(page->artifacts[0].sequence, fixture.node(key, Kind::MarkedContent, 0));
    QVERIFY(page->artifacts[0].type.isEmpty());
    QCOMPARE(page->artifacts[0].objects, std::vector<PDFContentNodeId>{ fixture.node(key, Kind::Path, 0) });
    QCOMPARE(page->artifacts[1].sequence, fixture.node(key, Kind::MarkedContent, 1));
    QCOMPARE(page->artifacts[1].type, QByteArray("Layout"));
    QCOMPARE(page->artifacts[1].objects, (std::vector<PDFContentNodeId>{ fixture.node(key, Kind::Path, 2), fixture.node(key, Kind::Path, 3) }));
    QCOMPARE(page->notTagged, std::vector<PDFContentNodeId>{ fixture.node(key, Kind::Path, 1) });
    QCOMPARE(page->getArtifactObjects(), (std::vector<PDFContentNodeId>{ fixture.node(key, Kind::Path, 0), fixture.node(key, Kind::Path, 2), fixture.node(key, Kind::Path, 3) }));
}

void ContentStructureTest::classifyEmptyArtifact()
{
    // An artifact without an object is not listed; a clipping path (n) and a state run are no objects
    ContentStructureDocument document({ QByteArray("/Artifact BMC EMC /Artifact BMC 0 0 1 1 re W n 1 w EMC 0 0 1 1 re f") });
    document.addElement("Document");
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();

    const PDFContentTaggedPagePointer page = PDFContentTagging::classify(fixture.container(key), fixture.model(), nullptr);
    QVERIFY(page->artifacts.empty());
    QVERIFY(page->items.empty());
    QCOMPARE(page->notTagged.size(), size_t(1));
}

void ContentStructureTest::classifyTextObjectMixed()
{
    // 14.6.1: a marked content between BT and ET. The text object is one object with the tag of each of its
    // shows: it is in the item of the MCID 0 and among the objects not tagged; asked itself, its first show answers.
    ContentStructureDocument document({ QByteArray("BT /F1 12 Tf /P << /MCID 0 >> BDC (a) Tj EMC (b) Tj ET") });
    const int p = document.addElement("P", document.addElement("Document"), 0);
    document.addContent(p, 0, 0);
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();

    const PDFContentNodeId text = fixture.node(key, Kind::TextObject, 0);
    QVERIFY(text.isValid());
    QCOMPARE(fixture.getNodeIds(key, Kind::TextShow).size(), size_t(2));

    const PDFContentTaggedPagePointer page = PDFContentTagging::classify(fixture.container(key), fixture.model(), nullptr);
    QCOMPARE(page->items.size(), size_t(1));
    QCOMPARE(page->items[0].element, fixture.element(document.element(p)));
    QCOMPARE(page->items[0].objects, std::vector<PDFContentNodeId>{ text });
    QCOMPARE(page->notTagged, std::vector<PDFContentNodeId>{ text });

    const Tag tag = PDFContentTagging::getTagOfNode(fixture.container(key).get(), fixture.model().get(), text);
    QVERIFY(tag.kind == Tag::Kind::Tagged);
    QCOMPARE(tag.element, fixture.element(document.element(p)));

    // The shows themselves: the first one tagged, the second one not
    QVERIFY(PDFContentTagging::getTagOfNode(fixture.container(key).get(), fixture.model().get(), fixture.node(key, Kind::TextShow, 0)).kind == Tag::Kind::Tagged);
    QVERIFY(PDFContentTagging::getTagOfNode(fixture.container(key).get(), fixture.model().get(), fixture.node(key, Kind::TextShow, 1)).kind == Tag::Kind::NotTagged);
}

void ContentStructureTest::classifyForm()
{
    // The content of a form is not interpreted (14.7.5.2; contract 7, "Not a page"): its marks are kept, nothing in
    // it is tagged or an artifact for the editor
    const PDFDocument document = Documents::createDocumentFromObjects([](PDFDocumentBuilder* builder) { return Documents::addStreamObject(builder, Documents::DictionaryEntries(), QByteArray("/Fm1 Do")); },
                                                                      [](PDFDocumentBuilder* builder)
    {
        const PDFObject form = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") },
                                                                     { "Subtype", PDFObject::createName("Form") },
                                                                     { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) } },
                                                          QByteArray("/Artifact BMC 0 0 1 1 re f EMC /P << /MCID 0 >> BDC 2 0 1 1 re f EMC"));
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Fm1", form } }));
        return resources;
    });

    ContentStructureFixture fixture(document);
    const PDFContentContainerKey pageKey = fixture.load();
    QVERIFY(pageKey.isValid());
    const PDFContentNodeId use = fixture.node(pageKey, Kind::FormUse, 0);
    QVERIFY(use.isValid());

    const PDFContentContainerKey formKey = PDFContentContainerKey::createForm(fixture.container(pageKey)->getNode(use)->getData().xobject);
    QVERIFY(fixture.loadContainer(formKey));

    const PDFContentTaggedPagePointer form = PDFContentTagging::classify(fixture.container(formKey), fixture.model(), nullptr);
    QVERIFY(form);
    QVERIFY(!form->isPage);
    QCOMPARE(form->structuralParentKey, PDFInteger(-1));
    QVERIFY(form->items.empty());
    QVERIFY(form->artifacts.empty());
    QCOMPARE(form->notTagged, (std::vector<PDFContentNodeId>{ fixture.node(formKey, Kind::Path, 0), fixture.node(formKey, Kind::Path, 1) }));
    QVERIFY(PDFContentTagging::getTagOfNode(fixture.container(formKey).get(), fixture.model().get(), fixture.node(formKey, Kind::Path, 0)) == Tag());
    QVERIFY(PDFContentTagging::getTagOfNode(fixture.container(formKey).get(), fixture.model().get(), fixture.node(formKey, Kind::Path, 1)) == Tag());

    // The page: the use of the form is one object, not tagged
    const PDFContentTaggedPagePointer page = PDFContentTagging::classify(fixture.container(pageKey), fixture.model(), nullptr);
    QVERIFY(page->isPage);
    QCOMPARE(page->notTagged, std::vector<PDFContentNodeId>{ use });
}

void ContentStructureTest::classifyBound()
{
    // Five bare paths and a bound of three objects: exactly three are listed and the lists are not complete
    const PDFDocument document = Documents::createDocument(QByteArray("0 0 1 1 re f 2 0 1 1 re f 4 0 1 1 re f 6 0 1 1 re f 8 0 1 1 re f"), &Documents::createNoResources);
    ContentStructureFixture fixture(document);
    const PDFContentContainerKey key = fixture.load();

    const PDFContentTaggedPagePointer bounded = PDFContentTagging::classify(fixture.container(key), fixture.model(), nullptr, 3);
    QVERIFY(bounded);
    QVERIFY(!bounded->isComplete);
    QCOMPARE(bounded->notTagged, (std::vector<PDFContentNodeId>{ fixture.node(key, Kind::Path, 0), fixture.node(key, Kind::Path, 1), fixture.node(key, Kind::Path, 2) }));

    // The bound itself is no shortage
    const PDFContentTaggedPagePointer exact = PDFContentTagging::classify(fixture.container(key), fixture.model(), nullptr, 5);
    QVERIFY(exact->isComplete);
    QCOMPARE(exact->notTagged.size(), size_t(5));

    const PDFContentTaggedPagePointer none = PDFContentTagging::classify(fixture.container(key), fixture.model(), nullptr, 0);
    QVERIFY(!none->isComplete);
    QVERIFY(none->notTagged.empty());

    const PDFContentTaggedPagePointer whole = PDFContentTagging::classify(fixture.container(key), fixture.model(), nullptr);
    QVERIFY(whole->isComplete);
    QCOMPARE(whole->notTagged.size(), size_t(5));
}

void ContentStructureTest::classifyCanceled()
{
    // A control canceled inside of the walk (its first question, at the entry, is answered "go on"): no result
    const PDFDocument document = Documents::createDocument(QByteArray("0 0 1 1 re f"), &Documents::createNoResources);
    ContentStructureFixture fixture(document);
    const PDFContentContainerKey key = fixture.load();

    const ContentStructureLateCanceledControl late;
    QVERIFY(!PDFContentTagging::classify(fixture.container(key), fixture.model(), &late));

    const ContentStructureCanceledControl canceled;
    QVERIFY(!PDFContentTagging::classify(fixture.container(key), fixture.model(), &canceled));
}

void ContentStructureTest::nodesOfElement()
{
    // Document > [P > [MCID 0, Span > [MCID 1, P again]], Div > [Span again]]: /K of the span leads back to the
    // paragraph (a cycle) and the span is listed by two elements (a node shared by two paths). The reader keeps
    // the span at the paragraph; each element and each object is visited once.
    ContentStructureDocument document({ QByteArray("/P << /MCID 0 >> BDC 0 0 1 1 re f EMC /Span << /MCID 1 >> BDC 2 0 1 1 re f EMC 4 0 1 1 re f") });
    const int d = document.addElement("Document");
    const int p = document.addElement("P", d, 0);
    const int div = document.addElement("Div", d);
    document.addContent(p, 0, 0);
    const int span = document.addElement("Span", p, 0);
    document.addContent(span, 0, 1);
    document.addKid(span, document.elementObject(p));
    document.addKid(div, document.elementObject(span));
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();

    const PDFContentContainer* container = fixture.container(key).get();
    const PDFContentStructureModel* model = fixture.model().get();
    const PDFContentNodeId a = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeId b = fixture.node(key, Kind::Path, 1);
    const ElementId paragraph = fixture.element(document.element(p));
    const ElementId spanElement = fixture.element(document.element(span));

    QCOMPARE(model->getElement(spanElement)->parent, paragraph);
    QCOMPARE(PDFContentTagging::getNodesOfElement(container, model, paragraph, false), std::vector<PDFContentNodeId>{ a });
    QCOMPARE(PDFContentTagging::getNodesOfElement(container, model, paragraph, true), (std::vector<PDFContentNodeId>{ a, b }));
    QCOMPARE(PDFContentTagging::getNodesOfElement(container, model, spanElement, true), std::vector<PDFContentNodeId>{ b });
    QCOMPARE(PDFContentTagging::getNodesOfElement(container, model, fixture.element(document.element(d)), true), (std::vector<PDFContentNodeId>{ a, b }));
    QVERIFY(PDFContentTagging::getNodesOfElement(container, model, fixture.element(document.element(d)), false).empty());
    QVERIFY(PDFContentTagging::getNodesOfElement(container, model, fixture.element(document.element(div)), true).empty());

    // No element, no container, no model
    QVERIFY(PDFContentTagging::getNodesOfElement(container, model, 999, true).empty());
    QVERIFY(PDFContentTagging::getNodesOfElement(nullptr, model, paragraph, true).empty());
    QVERIFY(PDFContentTagging::getNodesOfElement(container, nullptr, paragraph, true).empty());
}

void ContentStructureTest::nodesOfElements()
{
    // The fixture of nodesOfElement: Document > [P (MCID 0: path a) > [Span (MCID 1: path b) > [P again]], Div >
    // [Span again]], the path c not tagged. Several elements by ONE walk of the container: the union of the objects
    // of each, in the order of the content, each once.
    ContentStructureDocument document({ QByteArray("/P << /MCID 0 >> BDC 0 0 1 1 re f EMC /Span << /MCID 1 >> BDC 2 0 1 1 re f EMC 4 0 1 1 re f") });
    const int d = document.addElement("Document");
    const int p = document.addElement("P", d, 0);
    const int div = document.addElement("Div", d);
    document.addContent(p, 0, 0);
    const int span = document.addElement("Span", p, 0);
    document.addContent(span, 0, 1);
    document.addKid(span, document.elementObject(p));
    document.addKid(div, document.elementObject(span));
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();

    const PDFContentContainer* container = fixture.container(key).get();
    const PDFContentStructureModel* model = fixture.model().get();
    const PDFContentNodeId a = fixture.node(key, Kind::Path, 0);
    const PDFContentNodeId b = fixture.node(key, Kind::Path, 1);
    const ElementId paragraph = fixture.element(document.element(p));
    const ElementId spanElement = fixture.element(document.element(span));
    const ElementId divElement = fixture.element(document.element(div));

    // The span is below the paragraph and the paragraph is given twice: a and b once each, in the order of the
    // content, by one walk
    const quint64 walks = PDFContentTagging::getContainerWalkCount();
    QCOMPARE(PDFContentTagging::getNodesOfElements(container, model, { spanElement, paragraph, paragraph }, true), (std::vector<PDFContentNodeId>{ a, b }));
    QCOMPARE(PDFContentTagging::getContainerWalkCount() - walks, quint64(1));

    // Without the descendants: the span has b, the div has no content of its own
    QCOMPARE(PDFContentTagging::getNodesOfElements(container, model, { divElement, spanElement }, false), std::vector<PDFContentNodeId>{ b });
    QCOMPARE(PDFContentTagging::getNodesOfElements(container, model, { paragraph, divElement }, false), std::vector<PDFContentNodeId>{ a });

    // The reader keeps the shared span at the paragraph only (as nodesOfElement shows), so the div holds nothing
    QVERIFY(PDFContentTagging::getNodesOfElements(container, model, { divElement }, true).empty());

    // An unknown element adds nothing; the rest still answers
    QCOMPARE(PDFContentTagging::getNodesOfElements(container, model, { 999, spanElement }, false), std::vector<PDFContentNodeId>{ b });

    // Nothing to look for: no walk
    const quint64 walksBefore = PDFContentTagging::getContainerWalkCount();
    QVERIFY(PDFContentTagging::getNodesOfElements(container, model, { }, true).empty());
    QVERIFY(PDFContentTagging::getNodesOfElements(container, model, { 999 }, true).empty());
    QCOMPARE(PDFContentTagging::getContainerWalkCount(), walksBefore);
    QVERIFY(PDFContentTagging::getNodesOfElements(nullptr, model, { paragraph }, true).empty());
    QVERIFY(PDFContentTagging::getNodesOfElements(container, nullptr, { paragraph }, true).empty());
}

// ---------------------------------------------------------------------------------------------------------------------
//  The edits of the model (PDFContentStructureModel::applied with an error text). The expected children and items of
//  the parent tree are written by hand from ISO 32000-2, 14.7.2 (Tables 354, 355, 357, 358) and 14.7.5.4; the texts of
//  H::children and H::parentTree are explained at those functions.
// ---------------------------------------------------------------------------------------------------------------------

void ContentStructureTest::editCreateRoot()
{
    using H = ContentStructureTestHelper;

    // A document without /StructTreeRoot: an empty model. CreateRoot gives it the root 0 and the next key 0.
    const PDFDocument plain = Documents::createDocument(QByteArray("0 0 1 1 re f"), &Documents::createNoResources);
    const PDFObjectReference page = plain.getCatalog()->getPage(0)->getPageReference();
    const PDFContentStructureModelPointer empty = PDFContentStructureModel::read(&plain, nullptr);
    QVERIFY(empty && empty->isEmpty() && empty->isComplete());

    QString errorText;
    const PDFContentStructureModelPointer rooted = apply(empty, { H::createRoot() }, &errorText);
    QVERIFY2(rooted, qPrintable(errorText));
    QCOMPARE(rooted->getElements().size(), size_t(1));
    QVERIFY(!rooted->getElement(0)->reference.isValid());
    QCOMPARE(rooted->getElement(0)->parent, ElementId(-1));
    QVERIFY(rooted->isModified());
    QCOMPARE(rooted->getNextParentTreeKey(), PDFInteger(0));
    QCOMPARE(rooted->getElementText(0), QStringLiteral("root"));
    QVERIFY(empty->isEmpty());      // The original is not touched

    // The first tagging: the root, Document, the element, the key of the page, the content (contract 2)
    const PDFContentStructureModelPointer tagged = apply(empty, { H::createRoot(), H::createAdd(1, 0, -1, "Document"), H::createAdd(2, 1, -1, "P", page),
                                                                  H::createAssignKey(page, 0), H::createAttach(2, page, 0, 0) }, &errorText);
    QVERIFY2(tagged, qPrintable(errorText));
    QCOMPARE(H::children(*tagged, 0), QByteArray("Document"));
    QCOMPARE(H::children(*tagged, 1), QByteArray("P"));
    QCOMPARE(H::children(*tagged, 2), QByteArray("0"));
    QCOMPARE(H::parentTree(*tagged, 0), QByteArray("P"));
    QCOMPARE(tagged->getNextParentTreeKey(), PDFInteger(1));
    QCOMPARE(tagged->getStructuralParentKey(page), PDFInteger(0));
    QCOMPARE(tagged->getElement(2)->page, page);
    QCOMPARE(tagged->getAddedAndRemovedElementCounts(), std::make_pair(PDFInteger(2), PDFInteger(0)));
    QVERIFY(tagged->isContentRegular(0, 0));

    // A second root is refused, and so is an element in a model without a root
    QVERIFY(!apply(rooted, { H::createRoot() }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The document has tags already."));
    QVERIFY(!apply(empty, { H::createAdd(0, 0, -1, "P") }, &errorText));
    QVERIFY(!errorText.isEmpty());
}

void ContentStructureTest::editAddElement()
{
    using H = ContentStructureTestHelper;
    ContentStructureSections sections;
    sections.document.setRootEntries({ { "RoleMap", Documents::createDictionaryObject({ { "Para", PDFObject::createName("P") } }) } });
    const PDFContentStructureModelPointer model = sections.read();
    QVERIFY(model);
    const ElementId d = sections.id(model, sections.D);
    const ElementId e = sections.id(model, sections.E);
    const ElementId next = ElementId(model->getElements().size());
    QCOMPARE(next, ElementId(5));       // The root and four elements

    // 14.8.4.2: an empty element. At the index 0 of E it stands before the MCID 0; -1 is behind the last child.
    QString errorText;
    const PDFContentStructureModelPointer first = apply(model, { H::createAdd(next, e, 0, "Figure") }, &errorText);
    QVERIFY2(first, qPrintable(errorText));
    QCOMPARE(H::children(*first, e, sections.pages), QByteArray("Figure 0 P 1 mcr(1,0)"));
    const PDFContentStructureElement* figure = first->getElement(next);
    QVERIFY(figure);
    QCOMPARE(figure->parent, e);
    QCOMPARE(figure->type, QByteArray("Figure"));
    QCOMPARE(figure->standardType, QByteArray("Figure"));
    QVERIFY(!figure->reference.isValid());
    QVERIFY(!figure->page.isValid());
    QVERIFY(figure->children.empty());
    QVERIFY(figure->isModified && !figure->isRemoved);
    QVERIFY(first->getElement(e)->isModified);
    QVERIFY(first->isModified());
    QCOMPARE(first->getAddedAndRemovedElementCounts(), std::make_pair(PDFInteger(1), PDFInteger(0)));
    QVERIFY(!model->isModified());

    const PDFContentStructureModelPointer last = apply(model, { H::createAdd(next, e, -1, "Figure"), H::createAdd(next + 1, d, 1, "Para", sections.pages[2]) }, &errorText);
    QVERIFY2(last, qPrintable(errorText));
    QCOMPARE(H::children(*last, e, sections.pages), QByteArray("0 P 1 mcr(1,0) Figure"));
    QCOMPARE(H::children(*last, d), QByteArray("Sect Para H1"));
    QCOMPARE(last->getElement(next + 1)->standardType, QByteArray("P"));    // /RoleMap (14.7.3)
    QCOMPARE(last->getElement(next + 1)->page, sections.pages[2]);

    // Refused: a parent, which does not exist; a place out of range; a number, which is not the next one; a type,
    // which is no valid name
    QVERIFY(!apply(model, { H::createAdd(next, 999, -1, "P") }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The tag does not exist."));
    QVERIFY(!apply(model, { H::createAdd(next, e, 5, "P") }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The place among the children of the tag is not valid."));
    QVERIFY(apply(model, { H::createAdd(next, e, 4, "P") }, &errorText));
    QVERIFY(!apply(model, { H::createAdd(next, e, -2, "P") }, &errorText));
    QVERIFY(!apply(model, { H::createAdd(next + 1, e, -1, "P") }, &errorText));
    for (const QByteArray& type : { QByteArray(), QByteArray("A B"), QByteArray("A/B"), QByteArray("A#20B"), QByteArray("(A)"), QByteArray("\xC4\x8D"), QByteArray(128, 'A') })
    {
        QVERIFY2(!apply(model, { H::createAdd(next, e, -1, type) }, &errorText), type.constData());
        QCOMPARE(errorText, QStringLiteral("The type of the tag is not a valid name."));
        QVERIFY(!PDFContentStructureModel::isValidTypeName(type));
    }
    QVERIFY(apply(model, { H::createAdd(next, e, -1, QByteArray(127, 'A')) }, &errorText));
    QVERIFY(PDFContentStructureModel::isValidTypeName("H1"));
    QVERIFY(PDFContentStructureModel::isValidTypeName("My-Type_1.2"));
}

void ContentStructureTest::editAddTooDeep()
{
    using H = ContentStructureTestHelper;

    // MAXIMUM_DEPTH (256) elements below the root: Document is the first, 255 more below it are taken, the 257th
    // level is refused
    ContentStructureDocument document({ QByteArray("0 0 1 1 re f") });
    document.addElement("Document");
    const PDFDocument built = document.build();
    const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&built, nullptr);
    QVERIFY(model);
    QCOMPARE(model->getElements().size(), size_t(2));

    std::vector<Change> changes;
    for (ElementId id = 2; id <= PDFContentStructureModel::MAXIMUM_DEPTH; ++id)
    {
        changes.push_back(H::createAdd(id, id - 1, -1, "Div"));
    }
    QCOMPARE(changes.size(), size_t(255));

    QString errorText;
    const PDFContentStructureModelPointer deep = apply(model, changes, &errorText);
    QVERIFY2(deep, qPrintable(errorText));
    QCOMPARE(deep->getElements().size(), size_t(257));

    changes.push_back(H::createAdd(257, 256, -1, "Div"));
    QVERIFY(!apply(model, changes, &errorText));
    QCOMPARE(errorText, QStringLiteral("The tags would be nested deeper than 256 levels."));

    // A move, which would put a subtree too deep: the element 2 with its 254 levels below under a new element at
    // the level 2
    std::vector<Change> move = { H::createAdd(257, 1, -1, "Part"), H::createMove(2, 257, -1) };
    QVERIFY(!apply(deep, move, &errorText));
    QCOMPARE(errorText, QStringLiteral("The tags would be nested deeper than 256 levels."));
}

void ContentStructureTest::editMoveElement()
{
    using H = ContentStructureTestHelper;
    ContentStructureSections sections;
    const PDFContentStructureModelPointer model = sections.read();
    const ElementId d = sections.id(model, sections.D);
    const ElementId e = sections.id(model, sections.E);
    const ElementId f = sections.id(model, sections.F);
    const ElementId g = sections.id(model, sections.G);
    QCOMPARE(H::children(*model, d), QByteArray("Sect H1"));
    QCOMPARE(H::children(*model, e, sections.pages), QByteArray("0 P 1 mcr(1,0)"));

    // Within the parent: the place counts the children WITHOUT the moved one - F (the index 1 of E) to the index 3
    // is behind the last child, to the index 0 the first
    QString errorText;
    PDFContentStructureModelPointer moved = apply(model, { H::createMove(f, e, 3) }, &errorText);
    QVERIFY2(moved, qPrintable(errorText));
    QCOMPARE(H::children(*moved, e, sections.pages), QByteArray("0 1 mcr(1,0) P"));
    moved = apply(model, { H::createMove(f, e, 0) }, &errorText);
    QCOMPARE(H::children(*moved, e, sections.pages), QByteArray("P 0 1 mcr(1,0)"));
    QVERIFY(!apply(model, { H::createMove(f, e, 4) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The place among the children of the tag is not valid."));

    // The same place changes nothing
    moved = apply(model, { H::createMove(f, e, 1) }, &errorText);
    QVERIFY(moved);
    QVERIFY(!moved->isModified());
    QVERIFY(moved->isEqual(*model));

    // To another parent: /P of the moved element and /K of both parents change; /Pg, the children and the WHOLE
    // parent tree stay (14.7.5.4: an item of the parent tree names the element of the content, not its parent)
    moved = apply(model, { H::createMove(g, e, 2) }, &errorText);
    QVERIFY2(moved, qPrintable(errorText));
    QCOMPARE(H::children(*moved, d), QByteArray("Sect"));
    QCOMPARE(H::children(*moved, e, sections.pages), QByteArray("0 P H1 1 mcr(1,0)"));
    QCOMPARE(moved->getElement(g)->parent, e);
    QCOMPARE(moved->getElement(g)->page, sections.pages[1]);
    QCOMPARE(H::children(*moved, g), QByteArray("1"));
    QVERIFY(moved->getElement(g)->isModified && moved->getElement(d)->isModified && moved->getElement(e)->isModified);
    QVERIFY(!moved->getElement(f)->isModified);
    QCOMPARE(H::parentTree(*moved, 0), QByteArray("Sect Sect P"));
    QCOMPARE(H::parentTree(*moved, 1), QByteArray("Sect H1"));
    for (const auto& item : moved->getParentTree())
    {
        QVERIFY(!item.second.isModified);
    }

    // Refused: into itself, into its own descendant, the root, an element, which does not exist
    QVERIFY(!apply(model, { H::createMove(e, e, -1) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("A tag cannot be moved into itself."));
    QVERIFY(!apply(model, { H::createMove(e, f, -1) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("A tag cannot be moved into itself."));
    QVERIFY(!apply(model, { H::createMove(0, e, -1) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The root of the tags cannot be moved."));
    QVERIFY(!apply(model, { H::createMove(e, 77, -1) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The tag does not exist."));
    QVERIFY(!apply(model, { H::createMove(77, e, -1) }, &errorText));

    // Under the root (an element may be a child of the root, Table 354)
    moved = apply(model, { H::createMove(f, 0, 0) }, &errorText);
    QVERIFY2(moved, qPrintable(errorText));
    QCOMPARE(H::children(*moved, 0), QByteArray("P Document"));
}

void ContentStructureTest::editRemoveChildrenToParent()
{
    using H = ContentStructureTestHelper;

    // Removal::MoveChildrenToParent of E = Sect (/Pg page 0) with /K [0, F, 1, MCR (page 1, 0)] under Document
    // at the index 0. Every child goes to Document at that place; ParentTree[0][0], [0][1] and [1][0] name Document.
    {
        // Document has no /Pg: it gets /Pg of the removed element, the integers stay integers (Table 355, /K)
        ContentStructureSections sections;
        const PDFContentStructureModelPointer model = sections.read();
        const ElementId d = sections.id(model, sections.D);
        const ElementId e = sections.id(model, sections.E);
        const ElementId f = sections.id(model, sections.F);

        QString errorText;
        const PDFContentStructureModelPointer removed = apply(model, { H::createRemove(e, Change::Removal::MoveChildrenToParent) }, &errorText);
        QVERIFY2(removed, qPrintable(errorText));
        QCOMPARE(H::children(*removed, d, sections.pages), QByteArray("0 P 1 mcr(1,0) H1"));
        QCOMPARE(removed->getElement(d)->page, sections.pages[0]);
        QCOMPARE(H::parentTree(*removed, 0), QByteArray("Document Document P"));
        QCOMPARE(H::parentTree(*removed, 1), QByteArray("Document H1"));
        QCOMPARE(removed->getElement(f)->parent, d);
        QVERIFY(removed->getElement(f)->isModified);       // Its /P is written
        QCOMPARE(H::children(*removed, f), QByteArray("2"));

        const PDFContentStructureElement* gone = removed->getElement(e);
        QVERIFY(gone->isRemoved && gone->isModified);
        QCOMPARE(gone->parent, ElementId(-1));
        QVERIFY(gone->children.empty());
        QVERIFY(gone->reference.isValid());
        QCOMPARE(removed->getAddedAndRemovedElementCounts(), std::make_pair(PDFInteger(0), PDFInteger(1)));
        QCOMPARE(removed->parseElementText(model->getElementText(e)), ElementId(-1));
        QVERIFY(removed->isContentRegular(0, 0));
        QCOMPARE(removed->getElementOfMarkedContent(0, 0), d);
        QCOMPARE(removed->getReadingOrder(0), (std::vector<PDFInteger>{ 0, 2, 1 }));

        // A removed element cannot be named again
        QVERIFY(!apply(removed, { H::createRemove(e, Change::Removal::MoveChildrenToParent) }, &errorText));
        QCOMPARE(errorText, QStringLiteral("The tag does not exist."));
        QVERIFY(!apply(removed, { H::createAdd(5, e, -1, "P") }, &errorText));
        QVERIFY(!apply(removed, { H::createMove(f, e, -1) }, &errorText));
    }
    {
        // /Pg of Document is the page 0 too: the integers stay
        ContentStructureSections sections(0);
        const PDFContentStructureModelPointer model = sections.read();
        const PDFContentStructureModelPointer removed = apply(model, { H::createRemove(sections.id(model, sections.E), Change::Removal::MoveChildrenToParent) });
        QVERIFY(removed);
        QCOMPARE(H::children(*removed, sections.id(model, sections.D), sections.pages), QByteArray("0 P 1 mcr(1,0) H1"));
        QCOMPARE(removed->getElement(sections.id(model, sections.D))->page, sections.pages[0]);
    }
    {
        // /Pg of Document is the page 1: the integers of the page 0 become marked-content references with /Pg of
        // the removed element (Table 357)
        ContentStructureSections sections(1);
        const PDFContentStructureModelPointer model = sections.read();
        const PDFContentStructureModelPointer removed = apply(model, { H::createRemove(sections.id(model, sections.E), Change::Removal::MoveChildrenToParent) });
        QVERIFY(removed);
        QCOMPARE(H::children(*removed, sections.id(model, sections.D), sections.pages), QByteArray("mcr(0,0) P mcr(0,1) mcr(1,0) H1"));
        QCOMPARE(removed->getElement(sections.id(model, sections.D))->page, sections.pages[1]);
        QCOMPARE(H::parentTree(*removed, 0), QByteArray("Document Document P"));
        QCOMPARE(removed->getReadingOrder(0), (std::vector<PDFInteger>{ 0, 2, 1 }));
    }
}

void ContentStructureTest::editRemoveDetachContent()
{
    using H = ContentStructureTestHelper;

    // Removal::DetachContent of E: its child element F goes to Document at the place of E; its content items 0,
    // 1 (page 0) and 0 (page 1) belong to no element any more - null in the parent tree, the arrays keep their length
    ContentStructureSections sections;
    const PDFContentStructureModelPointer model = sections.read();
    const ElementId d = sections.id(model, sections.D);
    const ElementId e = sections.id(model, sections.E);
    const ElementId f = sections.id(model, sections.F);

    QString errorText;
    const PDFContentStructureModelPointer removed = apply(model, { H::createRemove(e, Change::Removal::DetachContent) }, &errorText);
    QVERIFY2(removed, qPrintable(errorText));
    QCOMPARE(H::children(*removed, d, sections.pages), QByteArray("P H1"));
    QVERIFY(!removed->getElement(d)->page.isValid());
    QCOMPARE(H::parentTree(*removed, 0), QByteArray("- - P"));
    QCOMPARE(H::parentTree(*removed, 1), QByteArray("- H1"));
    QCOMPARE(removed->getElement(f)->parent, d);
    QVERIFY(removed->getElement(e)->isRemoved);
    QVERIFY(!removed->isContentRegular(0, 0));
    QCOMPARE(removed->getElementOfMarkedContent(0, 0), ElementId(-1));
    QCOMPARE(removed->getElementOfMarkedContent(0, 2), f);
    QCOMPARE(removed->getReadingOrder(0), std::vector<PDFInteger>{ 2 });
    QCOMPARE(removed->getReadingOrder(1), std::vector<PDFInteger>{ 1 });

    // The freed identifiers stay used: a new one is above the array
    QCOMPARE(removed->allocateMarkedContentId(0, -1), PDFInteger(3));

    // The root: refused
    QVERIFY(!apply(model, { H::createRemove(0, Change::Removal::DetachContent) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The root of the tags cannot be removed."));
}

void ContentStructureTest::editRemoveSubtree()
{
    using H = ContentStructureTestHelper;

    // Removal::RemoveSubtree of E: E and F are removed, all their content belongs to no element
    ContentStructureSections sections;
    const PDFContentStructureModelPointer model = sections.read();
    const ElementId d = sections.id(model, sections.D);
    const ElementId e = sections.id(model, sections.E);
    const ElementId f = sections.id(model, sections.F);

    QString errorText;
    const PDFContentStructureModelPointer removed = apply(model, { H::createRemove(e, Change::Removal::RemoveSubtree) }, &errorText);
    QVERIFY2(removed, qPrintable(errorText));
    QCOMPARE(H::children(*removed, d), QByteArray("H1"));
    QCOMPARE(H::parentTree(*removed, 0), QByteArray("- - -"));
    QCOMPARE(H::parentTree(*removed, 1), QByteArray("- H1"));
    QVERIFY(removed->getElement(e)->isRemoved && removed->getElement(f)->isRemoved);
    QVERIFY(removed->getElement(f)->children.empty());
    QCOMPARE(removed->getAddedAndRemovedElementCounts(), std::make_pair(PDFInteger(0), PDFInteger(2)));
    QVERIFY(removed->getReadingOrder(0).empty());

    // An element added and removed in one list counts as neither
    const PDFContentStructureModelPointer both = apply(model, { H::createAdd(5, d, -1, "P"), H::createRemove(5, Change::Removal::RemoveSubtree) }, &errorText);
    QVERIFY2(both, qPrintable(errorText));
    QCOMPARE(both->getAddedAndRemovedElementCounts(), std::make_pair(PDFInteger(0), PDFInteger(0)));
    QCOMPARE(H::children(*both, d), QByteArray("Sect H1"));
}

void ContentStructureTest::editRemoveObjectReference()
{
    using H = ContentStructureTestHelper;

    // Documents::createTaggedDocument: Document > [P (0), Span (MCR 1), Figure (3), Link (OBJR)]; /ParentTree 0 [P
    // Span null Figure], 1 Link (the annotation has /StructParent 1). Table 358: an object reference; 14.7.5.4: the
    // value of the key of an object is its element.
    const PDFDocument document = Documents::createTaggedDocument();
    const PDFObjectReference page = document.getCatalog()->getPage(0)->getPageReference();
    const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&document, nullptr);
    QVERIFY(model);
    const ElementId doc = H::findElementOfType(*model, "Document")->id;
    const ElementId link = H::findElementOfType(*model, "Link")->id;
    const ElementId figure = H::findElementOfType(*model, "Figure")->id;
    QCOMPARE(H::children(*model, doc, { page }), QByteArray("P Span Figure Link"));
    QCOMPARE(H::children(*model, link), QByteArray("objr"));
    QCOMPARE(H::parentTree(*model, 1), QByteArray("=Link"));

    // "children" and "content": the object reference goes to the parent, and so does the key of the object; the
    // reference names its page now (Document has no /Pg)
    QString errorText;
    for (const Change::Removal removal : { Change::Removal::MoveChildrenToParent, Change::Removal::DetachContent })
    {
        const PDFContentStructureModelPointer removed = apply(model, { H::createRemove(link, removal) }, &errorText);
        QVERIFY2(removed, qPrintable(errorText));
        QCOMPARE(H::children(*removed, doc, { page }), QByteArray("P Span Figure objr"));
        QCOMPARE(H::parentTree(*removed, 1), QByteArray("=Document"));
        QVERIFY(removed->getParentTree().at(1).isModified);
        const PDFContentStructureChild& reference = removed->getElement(doc)->children.back();
        QCOMPARE(reference.page, page);
        QVERIFY(reference.object.isValid());
        QCOMPARE(H::parentTree(*removed, 0), QByteArray("P Span - Figure"));
    }

    // "subtree" with an object reference in it: refused
    for (const ElementId id : { link, doc })
    {
        QVERIFY(!apply(model, { H::createRemove(id, Change::Removal::RemoveSubtree) }, &errorText));
        QCOMPARE(errorText, QStringLiteral("The tag holds an annotation or a form field; remove the tag only, not its subtree."));
    }

    // A subtree without one
    const PDFContentStructureModelPointer withoutFigure = apply(model, { H::createRemove(figure, Change::Removal::RemoveSubtree) }, &errorText);
    QVERIFY2(withoutFigure, qPrintable(errorText));
    QCOMPARE(H::children(*withoutFigure, doc, { page }), QByteArray("P Span Link"));
    QCOMPARE(H::parentTree(*withoutFigure, 0), QByteArray("P Span - -"));

    // The only child of the root can be removed: its children become children of the root (Table 354)
    const PDFContentStructureModelPointer flat = apply(model, { H::createRemove(doc, Change::Removal::DetachContent) }, &errorText);
    QVERIFY2(flat, qPrintable(errorText));
    QCOMPARE(H::children(*flat, 0), QByteArray("P Span Figure Link"));
    QCOMPARE(flat->getElement(link)->parent, ElementId(0));
    QCOMPARE(H::parentTree(*flat, 1), QByteArray("=Link"));

    // An element with content directly under the root: the root holds elements only (Table 354), so the content
    // is not tagged any more in every mode; one with an object reference there cannot be removed
    const PDFContentStructureModelPointer withoutParagraph = apply(flat, { H::createRemove(H::findElementOfType(*model, "P")->id, Change::Removal::MoveChildrenToParent) }, &errorText);
    QVERIFY2(withoutParagraph, qPrintable(errorText));
    QCOMPARE(H::children(*withoutParagraph, 0), QByteArray("Span Figure Link"));
    QCOMPARE(H::parentTree(*withoutParagraph, 0), QByteArray("- Span - Figure"));
    QVERIFY(!apply(flat, { H::createRemove(link, Change::Removal::MoveChildrenToParent) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The tag holds an annotation or a form field and is a child of the root of the tags; it cannot be removed."));
}

void ContentStructureTest::editAttachContent()
{
    using H = ContentStructureTestHelper;
    ContentStructureSections sections;
    const PDFContentStructureModelPointer model = sections.read();
    const ElementId d = sections.id(model, sections.D);
    const ElementId f = sections.id(model, sections.F);

    // /Pg of F is the page 0: a content of the page 0 is an integer child, ParentTree[0][3] = F
    QString errorText;
    PDFContentStructureModelPointer attached = apply(model, { H::createAttach(f, sections.pages[0], 0, 3) }, &errorText);
    QVERIFY2(attached, qPrintable(errorText));
    QCOMPARE(H::children(*attached, f, sections.pages), QByteArray("2 3"));
    QCOMPARE(H::parentTree(*attached, 0), QByteArray("Sect Sect P P"));
    QVERIFY(attached->isContentRegular(0, 3));
    QCOMPARE(attached->allocateMarkedContentId(0, -1), PDFInteger(4));
    QVERIFY(attached->getElement(f)->isModified && attached->getParentTree().at(0).isModified);
    QVERIFY(!attached->getParentTree().at(1).isModified);

    // A content of the page 1 at the index 0: << /Type /MCR /Pg <page 1> /MCID 2 >> (Table 357)
    attached = apply(model, { H::createAttach(f, sections.pages[1], 1, 2, 0) }, &errorText);
    QVERIFY2(attached, qPrintable(errorText));
    QCOMPARE(H::children(*attached, f, sections.pages), QByteArray("mcr(1,2) 2"));
    QCOMPARE(H::parentTree(*attached, 1), QByteArray("Sect H1 P"));
    QCOMPARE(attached->getElement(f)->page, sections.pages[0]);

    // An element without /Pg gets the page; the array of the page grows by nulls up to the identifier 5
    attached = apply(model, { H::createAttach(d, sections.pages[0], 0, 5) }, &errorText);
    QVERIFY2(attached, qPrintable(errorText));
    QCOMPARE(attached->getElement(d)->page, sections.pages[0]);
    QCOMPARE(H::children(*attached, d), QByteArray("Sect H1 5"));
    QCOMPARE(H::parentTree(*attached, 0), QByteArray("Sect Sect P - - Document"));

    // A page the model has not met (the page 2 has /StructParents 2 and a null in its array): its key is known now
    QCOMPARE(model->getStructuralParentKey(sections.pages[2]), PDFInteger(-1));
    attached = apply(model, { H::createAttach(f, sections.pages[2], 2, 0) }, &errorText);
    QVERIFY2(attached, qPrintable(errorText));
    QCOMPARE(H::children(*attached, f, sections.pages), QByteArray("2 mcr(2,0)"));
    QCOMPARE(H::parentTree(*attached, 2), QByteArray("P"));
    QCOMPARE(attached->getStructuralParentKey(sections.pages[2]), PDFInteger(2));
    QVERIFY(attached->getAssignedKeys().empty());
    QCOMPARE(attached->getReadingOrder(2), std::vector<PDFInteger>{ 0 });

    // Refused: a content an element owns; the root; a place out of range; another key than the page has; an
    // identifier beyond the gap the array may grow by (65536 nulls)
    QVERIFY(!apply(model, { H::createAttach(f, sections.pages[0], 0, 0) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The content is tagged already."));
    QVERIFY(!apply(model, { H::createAttach(0, sections.pages[0], 0, 3) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("Content cannot be placed directly under the root of the tags."));
    QVERIFY(!apply(model, { H::createAttach(f, sections.pages[0], 0, 3, 2) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The place among the children of the tag is not valid."));
    QVERIFY(!apply(model, { H::createAttach(f, sections.pages[0], 1, 3) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The page has another key in the tags of the document."));
    QVERIFY(!apply(model, { H::createAttach(f, sections.pages[0], 0, 3 + 65536 + 1) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The page has no free number for a marked content."));
    QVERIFY(!apply(model, { H::createAttach(f, sections.pages[0], 0, -1) }, &errorText));
    QVERIFY(!apply(model, { H::createAttach(f, PDFObjectReference(), 0, 3) }, &errorText));
    QVERIFY(!apply(model, { H::createAttach(99, sections.pages[0], 0, 3) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The tag does not exist."));
}

void ContentStructureTest::editAssignKey()
{
    using H = ContentStructureTestHelper;
    ContentStructureSections sections;
    const PDFContentStructureModelPointer model = sections.read();
    const ElementId f = sections.id(model, sections.F);
    QCOMPARE(model->getNextParentTreeKey(), PDFInteger(3));

    // Table 359, Table 354: the page 3 has no /StructParents - it gets the next key 3, the next key is 4, and the
    // parent tree has an (empty) array for the key
    QString errorText;
    const PDFContentStructureModelPointer assigned = apply(model, { H::createAssignKey(sections.pages[3], 3) }, &errorText);
    QVERIFY2(assigned, qPrintable(errorText));
    QCOMPARE(assigned->getStructuralParentKey(sections.pages[3]), PDFInteger(3));
    QCOMPARE(assigned->getAssignedKeys(), (std::map<PDFObjectReference, PDFInteger>{ { sections.pages[3], 3 } }));
    QCOMPARE(assigned->getNextParentTreeKey(), PDFInteger(4));
    QCOMPARE(H::parentTree(*assigned, 3), QByteArray(""));
    QVERIFY(assigned->isModified());
    QVERIFY(model->getAssignedKeys().empty());

    const PDFContentStructureModelPointer attached = apply(assigned, { H::createAttach(f, sections.pages[3], 3, 0) }, &errorText);
    QVERIFY2(attached, qPrintable(errorText));
    QCOMPARE(H::parentTree(*attached, 3), QByteArray("P"));
    QCOMPARE(H::children(*attached, f, sections.pages), QByteArray("2 mcr(3,0)"));
    QCOMPARE(attached->getReadingOrder(3), std::vector<PDFInteger>{ 0 });

    // Refused: a key, which is not the next one; a page, which has a key (of the document, or given before)
    for (const Change& change : { H::createAssignKey(sections.pages[3], 4), H::createAssignKey(sections.pages[3], 2), H::createAssignKey(sections.pages[0], 3), H::createAssignKey(PDFObjectReference(), 3) })
    {
        QVERIFY(!apply(model, { change }, &errorText));
        QCOMPARE(errorText, QStringLiteral("The page cannot get a key of the parent tree of the tags."));
    }
    QVERIFY(!apply(assigned, { H::createAssignKey(sections.pages[3], 4) }, &errorText));
}

void ContentStructureTest::editSetProperties()
{
    using H = ContentStructureTestHelper;

    // Documents::createTaggedDocument: Figure has /Alt (Square)
    ContentStructureDocument document({ QByteArray("0 0 1 1 re f") });
    const int d = document.addElement("Document");
    const int figureIndex = document.addElement("Figure", d, -1, { { "Alt", PDFObject::createString("Square") }, { "Xyz", PDFObject::createInteger(7) } });
    document.setRootEntries({ { "RoleMap", Documents::createDictionaryObject({ { "Para", PDFObject::createName("P") }, { "Custom", PDFObject::createName("Para") } }) } });
    const PDFDocument built = document.build();
    const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&built, nullptr);
    const ElementId figure = ContentStructureFixture::element(model, document.element(figureIndex));
    QVERIFY(figure > 0);
    QCOMPARE(model->getElement(figure)->alternateText.value_or(QString()), QStringLiteral("Square"));

    // Table 355: /S, /T, /Alt, /Lang; an empty text removes the key; a member without a value is left
    PDFContentStructureProperties properties;
    properties.type = QByteArray("H1");
    properties.title = QStringLiteral("Figure 1");
    properties.alternateText = QString();
    properties.language = QStringLiteral("en");

    QString errorText;
    PDFContentStructureModelPointer changed = apply(model, { H::createProperties(figure, properties) }, &errorText);
    QVERIFY2(changed, qPrintable(errorText));
    const PDFContentStructureElement* element = changed->getElement(figure);
    QCOMPARE(element->type, QByteArray("H1"));
    QCOMPARE(element->standardType, QByteArray("H1"));
    QCOMPARE(element->title.value_or(QString()), QStringLiteral("Figure 1"));
    QVERIFY(!element->alternateText.has_value());
    QCOMPARE(element->language.value_or(QString()), QStringLiteral("en"));
    QVERIFY(!element->actualText.has_value() && !element->expandedText.has_value());
    QVERIFY(element->isModified && changed->isModified());
    QCOMPARE(H::otherEntry(*changed, figure, "Xyz"), PDFObject::createInteger(7));     // The other keys stay
    QVERIFY(!model->isModified());

    // A type of the role map: the standard type follows the map (14.7.3), also along a chain
    properties = PDFContentStructureProperties();
    properties.type = QByteArray("Custom");
    changed = apply(model, { H::createProperties(figure, properties) }, &errorText);
    QVERIFY2(changed, qPrintable(errorText));
    QCOMPARE(changed->getElement(figure)->type, QByteArray("Custom"));
    QCOMPARE(changed->getElement(figure)->standardType, QByteArray("P"));
    properties.type = QByteArray("Unknown");
    changed = apply(model, { H::createProperties(figure, properties) }, &errorText);
    QCOMPARE(changed->getElement(figure)->standardType, QByteArray("Unknown"));

    // Every value equal to what the element has: nothing is modified
    properties = PDFContentStructureProperties();
    properties.type = QByteArray("Figure");
    properties.alternateText = QStringLiteral("Square");
    properties.title = QString();
    changed = apply(model, { H::createProperties(figure, properties) }, &errorText);
    QVERIFY2(changed, qPrintable(errorText));
    QVERIFY(!changed->isModified());
    QVERIFY(changed->isEqual(*model));

    // Refused: the root; an element, which does not exist; a type, which is no valid name; a text too long
    properties = PDFContentStructureProperties();
    properties.title = QStringLiteral("T");
    QVERIFY(!apply(model, { H::createProperties(0, properties) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The properties of the root of the tags cannot be changed."));
    QVERIFY(!apply(model, { H::createProperties(99, properties) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The tag does not exist."));

    properties.title = QString(PDFContentStructureModel::MAXIMUM_TEXT_LENGTH + 1, QLatin1Char('a'));
    QVERIFY(!apply(model, { H::createProperties(figure, properties) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The text of a tag is longer than 65536 characters."));
    properties.title = QString(PDFContentStructureModel::MAXIMUM_TEXT_LENGTH, QLatin1Char('a'));
    QVERIFY(apply(model, { H::createProperties(figure, properties) }, &errorText));

    properties = PDFContentStructureProperties();
    properties.type = QByteArray("Two Words");
    QVERIFY(!apply(model, { H::createProperties(figure, properties) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The type of the tag is not a valid name."));
}

void ContentStructureTest::editRoleMapCircle()
{
    using H = ContentStructureTestHelper;

    // 14.7.3, NOTE 2: a role map may map in a circle - /A to /B to /A. The type stays as it is written (nothing it
    // could be taken for was found), and the walk ends.
    ContentStructureDocument document({ QByteArray("0 0 1 1 re f") });
    const int a = document.addElement("A", document.addElement("Document"));
    document.setRootEntries({ { "RoleMap", Documents::createDictionaryObject({ { "A", PDFObject::createName("B") }, { "B", PDFObject::createName("A") },
                                                                               { "Loop", PDFObject::createName("Loop") }, { "C", PDFObject::createName("TD") } }) } });
    const PDFDocument built = document.build();
    const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&built, nullptr);
    const ElementId element = ContentStructureFixture::element(model, document.element(a));
    QCOMPARE(model->getElement(element)->standardType, QByteArray("A"));

    for (const auto& item : std::vector<std::pair<QByteArray, QByteArray>>{ { "B", "B" }, { "Loop", "Loop" }, { "C", "TD" }, { "P", "P" } })
    {
        PDFContentStructureProperties properties;
        properties.type = item.first;
        const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(element, properties) });
        QVERIFY(changed);
        QCOMPARE(changed->getElement(element)->standardType, item.second);
    }
}

void ContentStructureTest::editRevertAndReapply()
{
    using H = ContentStructureTestHelper;

    // Contract 1: an undo step keeps the difference. reverted gives a model equal to the one before - the elements
    // (the added one is gone again), the parent tree, the keys of the pages -, reapplied the one after.
    ContentStructureSections sections;
    const PDFContentStructureModelPointer model = sections.read();
    const ElementId d = sections.id(model, sections.D);
    const ElementId e = sections.id(model, sections.E);
    const ElementId f = sections.id(model, sections.F);
    const ElementId g = sections.id(model, sections.G);

    PDFContentStructureProperties properties;
    properties.title = QStringLiteral("Heading");

    const std::vector<Change> changes = { H::createAssignKey(sections.pages[3], 3),
                                          H::createAdd(5, d, 0, "Figure", sections.pages[3]),
                                          H::createAttach(5, sections.pages[3], 3, 0),
                                          H::createAttach(f, sections.pages[2], 2, 0),
                                          H::createMove(g, e, 0),
                                          H::createProperties(g, properties),
                                          H::createRemove(f, Change::Removal::DetachContent) };

    PDFContentStructureDifference difference;
    QString errorText;
    const PDFContentStructureModelPointer after = model->applied(changes, &difference, &errorText);
    QVERIFY2(after, qPrintable(errorText));
    QVERIFY(!difference.isEmpty());
    QCOMPARE(difference.getVersionBefore(), model->getVersion());
    QCOMPARE(difference.getVersionAfter(), after->getVersion());
    QVERIFY(after->getVersion() != model->getVersion());
    QCOMPARE(after->getElements().size(), size_t(6));
    QCOMPARE(H::children(*after, d), QByteArray("Figure Sect"));
    QCOMPARE(H::children(*after, e, sections.pages), QByteArray("H1 0 1 mcr(1,0)"));
    QCOMPARE(H::parentTree(*after, 0), QByteArray("Sect Sect -"));
    QCOMPARE(H::parentTree(*after, 2), QByteArray("-"));
    QCOMPARE(H::parentTree(*after, 3), QByteArray("Figure"));
    QVERIFY(!after->isEqual(*model));

    const PDFContentStructureModelPointer reverted = after->reverted(difference);
    QVERIFY(reverted);
    QVERIFY(reverted->isEqual(*model));
    QCOMPARE(reverted->getVersion(), model->getVersion());
    QCOMPARE(reverted->getElements().size(), size_t(5));
    QVERIFY(reverted->getAssignedKeys().empty());
    QCOMPARE(reverted->getStructuralParentKey(sections.pages[2]), PDFInteger(-1));
    QCOMPARE(reverted->getNextParentTreeKey(), PDFInteger(3));
    QVERIFY(!reverted->isModified());

    const PDFContentStructureModelPointer reapplied = reverted->reapplied(difference);
    QVERIFY(reapplied);
    QVERIFY(reapplied->isEqual(*after));
    QCOMPARE(reapplied->getVersion(), after->getVersion());
    QCOMPARE(reapplied->getStructuralParentKey(sections.pages[3]), PDFInteger(3));
    QCOMPARE(reapplied->getStructuralParentKey(sections.pages[2]), PDFInteger(2));
    QVERIFY(reapplied->getElement(f)->isRemoved);

    // The difference is of those two models only
    QVERIFY(!model->reverted(difference));
    QVERIFY(!after->reapplied(difference));

    // A list, which changes nothing, gives an empty difference; a refused list leaves the difference alone
    properties.title = QString();
    PDFContentStructureDifference none;
    const PDFContentStructureModelPointer same = model->applied({ H::createProperties(g, properties) }, &none, &errorText);
    QVERIFY(same);
    QVERIFY(none.isEmpty());
    QVERIFY(same->getVersion() != model->getVersion());
}

void ContentStructureTest::editIncompleteModel()
{
    using H = ContentStructureTestHelper;

    // /StructTreeRoot, which is no dictionary: the model is empty, not complete, and says why; a first tagging would
    // replace what is there, so every edit is refused (contract 1, structureNotReadable)
    {
        PDFDocument plain = Documents::createDocument(QByteArray("0 0 1 1 re f"), &Documents::createNoResources);
        PDFDocumentBuilder builder(&plain);
        builder.mergeTo(builder.getCatalogReference(), Documents::createDictionaryObject({ { "StructTreeRoot", PDFObject::createInteger(5) } }));
        const PDFDocument document = builder.build();
        const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&document, nullptr);
        QVERIFY(model);
        QVERIFY(model->isEmpty());
        QVERIFY(!model->isComplete());
        QCOMPARE(model->getIssues().size(), size_t(1));

        QString errorText;
        QVERIFY(!apply(model, { H::createRoot() }, &errorText));
        QCOMPARE(errorText, QStringLiteral("The tags of the document cannot be read."));
    }

    // A document without the entry is complete
    {
        const PDFDocument plain = Documents::createDocument(QByteArray("0 0 1 1 re f"), &Documents::createNoResources);
        const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&plain, nullptr);
        QVERIFY(model->isComplete());
        QVERIFY(model->getIssues().empty());
    }

    // A structure deeper than MAXIMUM_DEPTH: the rest was not read, and what would be written would lose it
    {
        ContentStructureDocument document({ QByteArray("0 0 1 1 re f") });
        int parent = document.addElement("Document");
        for (int i = 0; i < PDFContentStructureModel::MAXIMUM_DEPTH + 10; ++i)
        {
            parent = document.addElement("Div", parent);
        }
        const PDFDocument built = document.build();
        const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&built, nullptr);
        QVERIFY(model);
        QVERIFY(!model->isComplete());

        PDFContentStructureProperties properties;
        properties.title = QStringLiteral("T");
        QString errorText;
        QVERIFY(!apply(model, { H::createProperties(1, properties) }, &errorText));
        QCOMPARE(errorText, QStringLiteral("The structure of the document was not read whole, so the tagged content cannot be changed."));
    }
}

void ContentStructureTest::elementText()
{
    using H = ContentStructureTestHelper;

    // Contract 11: "tag:<object number>" for an element of the document, with ":<generation>" for a generation
    // other than 0; "tag:new<k>" for the k-th element added in the session; a removed element has no name
    ContentStructureDocument document({ QByteArray("0 0 1 1 re f") });
    const int d = document.addElement("Document");
    const int p = document.addElement("P", d);
    const PDFObjectReference paragraph = document.element(p);
    const PDFDocument built = document.build();

    // The object of P gets the generation 3 (its references in the document with it)
    PDFObjectStorage storage = built.getStorage();
    const PDFObjectReference paragraph3(paragraph.objectNumber, 3);
    const std::map<PDFObjectReference, PDFObjectReference> mapping = { { paragraph, paragraph3 } };
    for (PDFObjectStorage::Entry& entry : storage.getObjects())
    {
        entry.object = PDFObjectUtils::replaceReferences(entry.object, mapping);
    }
    storage.getObjects()[size_t(paragraph.objectNumber)].generation = 3;
    PDFDocumentBuilder generationBuilder(storage, PDFVersion(1, 7));
    const PDFDocument generationDocument = generationBuilder.build();

    const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&generationDocument, nullptr);
    QVERIFY(model);
    QCOMPARE(model->getElements().size(), size_t(3));
    const ElementId documentElement = ContentStructureFixture::element(model, document.element(d));
    const ElementId paragraphElement = ContentStructureFixture::element(model, paragraph3);
    QVERIFY(documentElement > 0 && paragraphElement > 0);

    const QString documentText = QStringLiteral("tag:%1").arg(document.element(d).objectNumber);
    const QString paragraphText = QStringLiteral("tag:%1:3").arg(paragraph.objectNumber);
    QCOMPARE(model->getElementText(0), QStringLiteral("root"));
    QCOMPARE(model->getElementText(documentElement), documentText);
    QCOMPARE(model->getElementText(paragraphElement), paragraphText);
    QCOMPARE(model->parseElementText(documentText), documentElement);
    QCOMPARE(model->parseElementText(paragraphText), paragraphElement);
    QCOMPARE(model->parseElementText(QStringLiteral("tag:%1").arg(paragraph.objectNumber)), ElementId(-1));      // Another generation
    QCOMPARE(model->parseElementText(QStringLiteral("tag:%1:2").arg(paragraph.objectNumber)), ElementId(-1));

    // Two elements added in the session: "tag:new1", "tag:new2" in the order of adding
    QString errorText;
    const PDFContentStructureModelPointer added = apply(model, { H::createAdd(3, documentElement, -1, "H1"), H::createAdd(4, 3, -1, "Span") }, &errorText);
    QVERIFY2(added, qPrintable(errorText));
    QCOMPARE(added->getElementText(3), QStringLiteral("tag:new1"));
    QCOMPARE(added->getElementText(4), QStringLiteral("tag:new2"));
    QCOMPARE(added->parseElementText(QStringLiteral("tag:new1")), ElementId(3));
    QCOMPARE(added->parseElementText(QStringLiteral("tag:new2")), ElementId(4));
    QCOMPARE(added->parseElementText(QStringLiteral("tag:new3")), ElementId(-1));
    QCOMPARE(added->parseElementText(documentText), documentElement);
    QCOMPARE(model->parseElementText(QStringLiteral("tag:new1")), ElementId(-1));

    for (const QString& text : { QStringLiteral("tag:%1:0").arg(document.element(d).objectNumber), QStringLiteral("tag:0"), QStringLiteral("tag:new0"), QStringLiteral("tag:x"),
                                 QStringLiteral("layer:12"), QString() })
    {
        QVERIFY2(added->parseElementText(text) == -1, qPrintable(text));
    }

    // A removed element gives -1 and keeps its number: the second new element is still "tag:new2"
    const PDFContentStructureModelPointer removed = apply(added, { H::createMove(4, documentElement, -1), H::createRemove(3, Change::Removal::DetachContent),
                                                                   H::createRemove(paragraphElement, Change::Removal::DetachContent) }, &errorText);
    QVERIFY2(removed, qPrintable(errorText));
    QCOMPARE(removed->parseElementText(QStringLiteral("tag:new1")), ElementId(-1));
    QCOMPARE(removed->parseElementText(paragraphText), ElementId(-1));
    QCOMPARE(removed->getElementText(4), QStringLiteral("tag:new2"));
    QCOMPARE(removed->parseElementText(QStringLiteral("tag:new2")), ElementId(4));

    // The root created in the session is "root", and the first element under it "tag:new1"
    const PDFDocument plain = Documents::createDocument(QByteArray("0 0 1 1 re f"), &Documents::createNoResources);
    const PDFContentStructureModelPointer empty = PDFContentStructureModel::read(&plain, nullptr);
    const PDFContentStructureModelPointer created = apply(empty, { H::createRoot(), H::createAdd(1, 0, -1, "Document") }, &errorText);
    QVERIFY2(created, qPrintable(errorText));
    QCOMPARE(created->getElementText(0), QStringLiteral("root"));
    QCOMPARE(created->parseElementText(QStringLiteral("root")), ElementId(0));
    QCOMPARE(created->getElementText(1), QStringLiteral("tag:new1"));
    QCOMPARE(created->parseElementText(QStringLiteral("tag:new1")), ElementId(1));
}

// ---------------------------------------------------------------------------------------------------------------------
//  Contract 5: the table attributes (ISO 32000-2, 14.7.6.1 - 14.7.6.3, 14.8.5.7, Table 384). The table of the rows is
//  ContentStructureTable; the expected attribute objects are written by hand.
// ---------------------------------------------------------------------------------------------------------------------

void ContentStructureTest::tableReadDictionary()
{
    using H = ContentStructureTestHelper;

    // /A as one dictionary of the owner Table (Table 376): /RowSpan 2 /ColSpan 3 of a TD, /Scope /Column of a TH
    ContentStructureTable table({ { "D1", { { "A", H::tableObject({ { "RowSpan", PDFObject::createInteger(2) }, { "ColSpan", PDFObject::createInteger(3) } }) } } },
                                  { "H1", { { "A", H::tableObject({ { "Scope", PDFObject::createName("Column") } }) } } },
                                  { "D2", { { "A", H::tableObject({ { "Scope", PDFObject::createName("Row") } }) } } } });
    const PDFContentStructureModelPointer model = table.read();
    QVERIFY(model);
    QVERIFY(model->isAttributesComplete());

    const PDFContentTableAttributes cell = model->getTableAttributes(table.id(model, table.D1));
    QVERIFY(cell.isCell && !cell.isHeaderCell);
    QCOMPARE(cell.table, table.id(model, table.T));
    QCOMPARE(cell.rowSpan, PDFInteger(2));
    QCOMPARE(cell.columnSpan, PDFInteger(3));
    QVERIFY(cell.rowSpanSource == Source::Element && cell.columnSpanSource == Source::Element);
    QVERIFY(cell.scope == Scope::None && cell.scopeSource == Source::Default);
    QVERIFY(cell.headers.empty() && cell.headersSource == Source::Default);

    const PDFContentTableAttributes header = model->getTableAttributes(table.id(model, table.H1));
    QVERIFY(header.isCell && header.isHeaderCell);
    QCOMPARE(header.table, table.id(model, table.T));
    QVERIFY(header.scope == Scope::Column && header.scopeSource == Source::Element);
    QCOMPARE(header.rowSpan, PDFInteger(1));
    QCOMPARE(header.columnSpan, PDFInteger(1));
    QVERIFY(header.rowSpanSource == Source::Default && header.columnSpanSource == Source::Default);

    // /Scope has an effect for a TH only (Table 384): not reported for a TD
    QVERIFY(model->getTableAttributes(table.id(model, table.D2)).scope == Scope::None);

    // An element, which is no cell: the defaults; the root and no element too
    for (const ElementId id : { table.id(model, table.R1), table.id(model, table.T), ElementId(0), ElementId(-1), ElementId(999) })
    {
        QVERIFY(model->getTableAttributes(id) == PDFContentTableAttributes());
    }
}

void ContentStructureTest::tableReadArrayWithRevisions()
{
    using H = ContentStructureTestHelper;

    // 14.7.6.3: in an array an integer behind an attribute object is its revision number; 14.7.6.1: "If a given
    // attribute is specified more than once, the later (in array order) entry shall take precedence". An object of
    // another owner does not count.
    //   /A [ << /O /Table /RowSpan 2 /ColSpan 7 >> 0 << /O /Layout /RowSpan 9 >> << /O /Table /RowSpan 5 >> 2 ]
    const PDFObject attributes = Documents::createArrayObject({ H::tableObject({ { "RowSpan", PDFObject::createInteger(2) }, { "ColSpan", PDFObject::createInteger(7) } }),
                                                               PDFObject::createInteger(0),
                                                               Documents::createDictionaryObject({ { "O", PDFObject::createName("Layout") }, { "RowSpan", PDFObject::createInteger(9) } }),
                                                               H::tableObject({ { "RowSpan", PDFObject::createInteger(5) } }),
                                                               PDFObject::createInteger(2) });
    ContentStructureTable table({ { "D1", { { "A", attributes } } } });
    const PDFContentStructureModelPointer model = table.read();

    const PDFContentTableAttributes cell = model->getTableAttributes(table.id(model, table.D1));
    QCOMPARE(cell.rowSpan, PDFInteger(5));      // The later object wins
    QCOMPARE(cell.columnSpan, PDFInteger(7));   // Only the first one has it
    QVERIFY(cell.rowSpanSource == Source::Element);
}

void ContentStructureTest::tableReadStream()
{
    using H = ContentStructureTestHelper;

    // 14.7.6.1: an attribute object is a dictionary or a stream - of a stream its dictionary. The array of /A, the
    // object and the value of /ColSpan are indirect objects here.
    //   D1: /A 20 0 R, 20 0 obj [ 21 0 R 1 ], 21 0 obj << /O /Table /ColSpan 22 0 R >> stream ..., 22 0 obj 4
    //   D2: /A 23 0 R, 23 0 obj << /O /Table /RowSpan 3 >>
    ContentStructureTable table;
    PDFDocumentBuilder* builder = table.document.builder();
    const PDFObject stream = Documents::addStreamObject(builder, { { "O", PDFObject::createName("Table") }, { "ColSpan", Documents::addObject(builder, PDFObject::createInteger(4)) } }, QByteArray("data"));
    const PDFObject array = Documents::addObject(builder, Documents::createArrayObject({ stream, PDFObject::createInteger(1) }));
    const PDFObject dictionary = Documents::addObject(builder, H::tableObject({ { "RowSpan", PDFObject::createInteger(3) } }));
    QVERIFY(stream.isReference() && array.isReference() && dictionary.isReference());
    table.document.addElementEntries(table.D1, { { "A", array } });
    table.document.addElementEntries(table.D2, { { "A", dictionary } });

    const PDFContentStructureModelPointer model = table.read();
    QVERIFY(model);
    QVERIFY(model->isAttributesComplete());

    const PDFContentTableAttributes first = model->getTableAttributes(table.id(model, table.D1));
    QCOMPARE(first.columnSpan, PDFInteger(4));
    QVERIFY(first.columnSpanSource == Source::Element);
    QCOMPARE(first.rowSpan, PDFInteger(1));

    const PDFContentTableAttributes second = model->getTableAttributes(table.id(model, table.D2));
    QCOMPARE(second.rowSpan, PDFInteger(3));
    QVERIFY(second.rowSpanSource == Source::Element);

    // The value of the element is kept as it is written: the reference
    QCOMPARE(H::otherEntry(*model, table.id(model, table.D1), "A"), array);
}

void ContentStructureTest::tableReadClass()
{
    using H = ContentStructureTestHelper;

    // 14.7.6.2: /C is a class name or an array of class names (with revision numbers); /ClassMap of the root maps a
    // name to an attribute object or an array of them (Table 354)
    //   /ClassMap << /c1 << /O /Table /RowSpan 2 /Scope /Row >>
    //                /c2 [ << /O /Table /ColSpan 3 >> 0 << /O /Table /ColSpan 4 >> ] >>
    ContentStructureTable table({ { "H1", { { "C", PDFObject::createName("c1") } } },
                                  { "D1", { { "C", Documents::createArrayObject({ PDFObject::createName("c1"), PDFObject::createInteger(1), PDFObject::createName("c2") }) } } },
                                  { "D2", { { "C", PDFObject::createName("unknown") } } } });
    table.document.setRootEntries({ { "ClassMap", Documents::createDictionaryObject({
        { "c1", H::tableObject({ { "RowSpan", PDFObject::createInteger(2) }, { "Scope", PDFObject::createName("Row") } }) },
        { "c2", Documents::createArrayObject({ H::tableObject({ { "ColSpan", PDFObject::createInteger(3) } }), PDFObject::createInteger(0), H::tableObject({ { "ColSpan", PDFObject::createInteger(4) } }) }) } }) } });
    const PDFContentStructureModelPointer model = table.read();
    QVERIFY(model);

    const PDFContentTableAttributes header = model->getTableAttributes(table.id(model, table.H1));
    QCOMPARE(header.rowSpan, PDFInteger(2));
    QVERIFY(header.rowSpanSource == Source::Class);
    QVERIFY(header.scope == Scope::Row && header.scopeSource == Source::Class);
    QVERIFY(header.columnSpanSource == Source::Default);

    const PDFContentTableAttributes cell = model->getTableAttributes(table.id(model, table.D1));
    QCOMPARE(cell.rowSpan, PDFInteger(2));
    QCOMPARE(cell.columnSpan, PDFInteger(4));       // The later object of the class wins (14.7.6.1)
    QVERIFY(cell.rowSpanSource == Source::Class && cell.columnSpanSource == Source::Class);
    QVERIFY(cell.scope == Scope::None);             // A TD

    // A class the map does not have, and an element without /C: the defaults
    for (const int index : { table.D2, table.H2 })
    {
        const PDFContentTableAttributes none = model->getTableAttributes(table.id(model, index));
        QCOMPARE(none.rowSpan, PDFInteger(1));
        QVERIFY(none.rowSpanSource == Source::Default && none.columnSpanSource == Source::Default && none.scopeSource == Source::Default);
    }
}

void ContentStructureTest::tableElementWinsOverClass()
{
    using H = ContentStructureTestHelper;

    // 14.7.6.2: "If both the A and C entries are present and a given attribute is specified by both, the one
    // specified by the A entry shall take precedence."
    ContentStructureTable table({ { "D1", { { "C", PDFObject::createName("c1") }, { "A", H::tableObject({ { "RowSpan", PDFObject::createInteger(5) } }) } } } });
    table.document.setRootEntries({ { "ClassMap", Documents::createDictionaryObject({
        { "c1", H::tableObject({ { "RowSpan", PDFObject::createInteger(2) }, { "ColSpan", PDFObject::createInteger(3) } }) } }) } });
    const PDFContentStructureModelPointer model = table.read();

    const PDFContentTableAttributes cell = model->getTableAttributes(table.id(model, table.D1));
    QCOMPARE(cell.rowSpan, PDFInteger(5));
    QVERIFY(cell.rowSpanSource == Source::Element);
    QCOMPARE(cell.columnSpan, PDFInteger(3));
    QVERIFY(cell.columnSpanSource == Source::Class);
}

void ContentStructureTest::tableNearestTable()
{
    // "The same table" is the nearest ancestor of the standard type Table: a cell of a nested table belongs to the
    // nested one. /RoleMap << /Grid /Table /Cell /TD >> (14.7.3): the types count after the map.
    ContentStructureTable table;
    const int outside = table.document.addElement("TD");
    const int grid = table.document.addElement("Grid", table.D1);
    const int gridRow = table.document.addElement("TR", grid);
    const int gridCell = table.document.addElement("Cell", gridRow);
    const int plainCell = table.document.addElement("Cell", table.R2);
    table.document.setRootEntries({ { "RoleMap", Documents::createDictionaryObject({ { "Grid", PDFObject::createName("Table") }, { "Cell", PDFObject::createName("TD") } }) } });
    const PDFContentStructureModelPointer model = table.read();
    QVERIFY(model);

    QCOMPARE(model->getTableAttributes(table.id(model, table.H1)).table, table.id(model, table.T));     // Through TR and THead
    QCOMPARE(model->getTableAttributes(table.id(model, table.D2)).table, table.id(model, table.T));     // The cell, which holds the nested table
    QCOMPARE(model->getTableAttributes(table.id(model, table.N)).table, table.id(model, table.T2));

    const PDFContentTableAttributes mapped = model->getTableAttributes(table.id(model, gridCell));
    QVERIFY(mapped.isCell && !mapped.isHeaderCell);
    QCOMPARE(mapped.table, table.id(model, grid));
    QCOMPARE(model->getTableAttributes(table.id(model, plainCell)).table, table.id(model, table.T));

    const PDFContentTableAttributes alone = model->getTableAttributes(table.id(model, outside));
    QVERIFY(alone.isCell);
    QCOMPARE(alone.table, ElementId(-1));
}

void ContentStructureTest::tableHeaderCells()
{
    // The header cells of a table in the depth-first order of the tree; those of a nested table are left out.
    //   T > [ THead > TR > [H1, H2], TR (R2) > [D1, D2 > T2 > TR > N, H3], H0 ]
    ContentStructureTable table;
    const int h3 = table.document.addElement("TH", table.R2);
    const int h0 = table.document.addElement("TH", table.T);
    const PDFContentStructureModelPointer model = table.read();
    QVERIFY(model);

    QCOMPARE(model->getTableHeaderCells(table.id(model, table.T)),
             (std::vector<ElementId>{ table.id(model, table.H1), table.id(model, table.H2), table.id(model, h3), table.id(model, h0) }));
    QCOMPARE(model->getTableHeaderCells(table.id(model, table.T2)), std::vector<ElementId>{ table.id(model, table.N) });

    // No table: none
    for (const ElementId id : { table.id(model, table.R1), table.id(model, table.H1), ElementId(0), ElementId(-1), ElementId(999) })
    {
        QVERIFY(model->getTableHeaderCells(id).empty());
    }

    // A removed header cell is no cell of the table any more
    const PDFContentStructureModelPointer removed = apply(model, { ContentStructureTestHelper::createRemove(table.id(model, table.H1), Change::Removal::DetachContent) });
    QVERIFY(removed);
    QCOMPARE(removed->getTableHeaderCells(table.id(model, table.T)), (std::vector<ElementId>{ table.id(model, table.H2), table.id(model, h3), table.id(model, h0) }));
}

void ContentStructureTest::tableSetSpan()
{
    using H = ContentStructureTestHelper;
    ContentStructureTable table;
    const PDFContentStructureModelPointer model = table.read();
    const ElementId d1 = table.id(model, table.D1);
    QVERIFY(H::otherEntry(*model, d1, "A").isNull());

    // Table 384: /RowSpan 2 of a cell without /A: /A << /O /Table /RowSpan 2 >> - one dictionary, no array
    QString errorText;
    const PDFContentStructureModelPointer rows = apply(model, { H::createProperties(d1, H::rowSpan(2)) }, &errorText);
    QVERIFY2(rows, qPrintable(errorText));
    QCOMPARE(H::otherEntry(*rows, d1, "A"), H::tableObject({ { "RowSpan", PDFObject::createInteger(2) } }));
    QVERIFY(rows->getElement(d1)->isModified && rows->isModified());
    QVERIFY(!model->isModified());

    PDFContentTableAttributes attributes = rows->getTableAttributes(d1);
    QCOMPARE(attributes.rowSpan, PDFInteger(2));
    QVERIFY(attributes.rowSpanSource == Source::Element);
    QCOMPARE(attributes.columnSpan, PDFInteger(1));

    // /ColSpan goes into the same object
    const PDFContentStructureModelPointer both = apply(rows, { H::createProperties(d1, H::columnSpan(3)) }, &errorText);
    QVERIFY2(both, qPrintable(errorText));
    QCOMPARE(H::otherEntry(*both, d1, "A"), H::tableObject({ { "RowSpan", PDFObject::createInteger(2) }, { "ColSpan", PDFObject::createInteger(3) } }));

    // A new value replaces the old one: one /RowSpan, one object
    const PDFContentStructureModelPointer changed = apply(both, { H::createProperties(d1, H::rowSpan(4)) }, &errorText);
    QVERIFY2(changed, qPrintable(errorText));
    const PDFObject written = H::otherEntry(*changed, d1, "A");
    QVERIFY(written.isDictionary());
    QCOMPARE(written.getDictionary()->getCount(), size_t(3));
    QCOMPARE(written.getDictionary()->get("O"), PDFObject::createName("Table"));
    QCOMPARE(written.getDictionary()->get("RowSpan"), PDFObject::createInteger(4));
    QCOMPARE(written.getDictionary()->get("ColSpan"), PDFObject::createInteger(3));
    attributes = changed->getTableAttributes(d1);
    QCOMPARE(attributes.rowSpan, PDFInteger(4));
    QCOMPARE(attributes.columnSpan, PDFInteger(3));

    // The value the cell has: nothing changes
    const PDFContentStructureModelPointer same = apply(rows, { H::createProperties(d1, H::rowSpan(2)) }, &errorText);
    QVERIFY(same);
    QVERIFY(same->isEqual(*rows));

    // Both spans and a header cell in one change
    PDFContentStructureProperties properties;
    properties.rowSpan = 2;
    properties.columnSpan = 2;
    const PDFContentStructureModelPointer header = apply(model, { H::createProperties(table.id(model, table.H1), properties) }, &errorText);
    QVERIFY2(header, qPrintable(errorText));
    QCOMPARE(H::otherEntry(*header, table.id(model, table.H1), "A"), H::tableObject({ { "RowSpan", PDFObject::createInteger(2) }, { "ColSpan", PDFObject::createInteger(2) } }));
}

void ContentStructureTest::tableSetDefaultRemoves()
{
    using H = ContentStructureTestHelper;

    // A value equal to the default of Table 384 removes the key; an attribute object left with /O alone is removed;
    // /A left empty is removed
    {
        ContentStructureTable table({ { "D1", { { "A", H::tableObject({ { "RowSpan", PDFObject::createInteger(2) } }) } } } });
        const PDFContentStructureModelPointer model = table.read();
        const ElementId d1 = table.id(model, table.D1);
        QCOMPARE(model->getTableAttributes(d1).rowSpan, PDFInteger(2));

        QString errorText;
        const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(d1, H::rowSpan(1)) }, &errorText);
        QVERIFY2(changed, qPrintable(errorText));
        QVERIFY(changed->getElement(d1)->otherEntries.isDictionary());
        QVERIFY(!changed->getElement(d1)->otherEntries.getDictionary()->hasKey("A"));
        QVERIFY(changed->getElement(d1)->isModified);
        QVERIFY(changed->getTableAttributes(d1).rowSpanSource == Source::Default);
        QCOMPARE(changed->getTableAttributes(d1).rowSpan, PDFInteger(1));

        // The default for a cell, which has the default: nothing changes
        const PDFContentStructureModelPointer same = apply(model, { H::createProperties(d1, H::columnSpan(1)) }, &errorText);
        QVERIFY(same);
        QVERIFY(!same->isModified());
    }

    // The object keeps its other keys (/Short of PDF 2.0 is kept, not edited)
    {
        ContentStructureTable table({ { "D1", { { "A", H::tableObject({ { "RowSpan", PDFObject::createInteger(2) }, { "Short", PDFObject::createString("x") } }) } } } });
        const PDFContentStructureModelPointer model = table.read();
        const ElementId d1 = table.id(model, table.D1);
        const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(d1, H::rowSpan(1)) });
        QVERIFY(changed);
        QCOMPARE(H::otherEntry(*changed, d1, "A"), H::tableObject({ { "Short", PDFObject::createString("x") } }));
    }

    // An array, which keeps an object of another owner, stays an array
    {
        const PDFObject layout = Documents::createDictionaryObject({ { "O", PDFObject::createName("Layout") }, { "Placement", PDFObject::createName("Block") } });
        ContentStructureTable table({ { "D1", { { "A", Documents::createArrayObject({ layout, H::tableObject({ { "RowSpan", PDFObject::createInteger(2) } }) }) } } } });
        const PDFContentStructureModelPointer model = table.read();
        const ElementId d1 = table.id(model, table.D1);
        const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(d1, H::rowSpan(1)) });
        QVERIFY(changed);
        QCOMPARE(H::otherEntry(*changed, d1, "A"), Documents::createArrayObject({ layout }));
    }
}

void ContentStructureTest::tableSetKeepsOtherOwner()
{
    using H = ContentStructureTestHelper;
    const PDFObject layout = Documents::createDictionaryObject({ { "O", PDFObject::createName("Layout") }, { "Placement", PDFObject::createName("Block") }, { "ColSpan", PDFObject::createInteger(9) } });
    const PDFObject tableObject = H::tableObject({ { "ColSpan", PDFObject::createInteger(2) } });

    // /A << /O /Layout ... >>: the object of the owner Table is created behind it, /A becomes an array (14.7.6.1)
    {
        ContentStructureTable table({ { "D1", { { "A", layout } } } });
        const PDFContentStructureModelPointer model = table.read();
        const ElementId d1 = table.id(model, table.D1);
        QCOMPARE(model->getTableAttributes(d1).columnSpan, PDFInteger(1));      // /ColSpan of another owner is no table attribute

        QString errorText;
        const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(d1, H::columnSpan(2)) }, &errorText);
        QVERIFY2(changed, qPrintable(errorText));
        QCOMPARE(H::otherEntry(*changed, d1, "A"), Documents::createArrayObject({ layout, tableObject }));
        QCOMPARE(changed->getTableAttributes(d1).columnSpan, PDFInteger(2));
    }

    // /A [ << /O /Layout ... >> 3 ]: the revision number stays with its object (14.7.6.3)
    {
        ContentStructureTable table({ { "D1", { { "A", Documents::createArrayObject({ layout, PDFObject::createInteger(3) }) } } } });
        const PDFContentStructureModelPointer model = table.read();
        const ElementId d1 = table.id(model, table.D1);
        const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(d1, H::columnSpan(2)) });
        QVERIFY(changed);
        QCOMPARE(H::otherEntry(*changed, d1, "A"), Documents::createArrayObject({ layout, PDFObject::createInteger(3), tableObject }));
    }

    // /A [ << /O /Table /RowSpan 3 >> 5 << /O /Layout ... >> ]: the object of the owner Table is changed where it
    // stands, its revision number stays
    {
        ContentStructureTable table({ { "D1", { { "A", Documents::createArrayObject({ H::tableObject({ { "RowSpan", PDFObject::createInteger(3) } }), PDFObject::createInteger(5), layout }) } } } });
        const PDFContentStructureModelPointer model = table.read();
        const ElementId d1 = table.id(model, table.D1);
        const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(d1, H::columnSpan(2)) });
        QVERIFY(changed);
        QCOMPARE(H::otherEntry(*changed, d1, "A"), Documents::createArrayObject({ H::tableObject({ { "RowSpan", PDFObject::createInteger(3) }, { "ColSpan", PDFObject::createInteger(2) } }),
                                                                                  PDFObject::createInteger(5), layout }));
    }

    // Two objects of the owner Table with the key: the key leaves both, the new value is in the last one (it wins)
    {
        ContentStructureTable table({ { "D1", { { "A", Documents::createArrayObject({ H::tableObject({ { "RowSpan", PDFObject::createInteger(3) }, { "ColSpan", PDFObject::createInteger(7) } }),
                                                                                    H::tableObject({ { "RowSpan", PDFObject::createInteger(5) } }) }) } } } });
        const PDFContentStructureModelPointer model = table.read();
        const ElementId d1 = table.id(model, table.D1);
        QCOMPARE(model->getTableAttributes(d1).rowSpan, PDFInteger(5));
        const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(d1, H::rowSpan(1)) });
        QVERIFY(changed);
        QCOMPARE(H::otherEntry(*changed, d1, "A"), Documents::createArrayObject({ H::tableObject({ { "ColSpan", PDFObject::createInteger(7) } }) }));
        QCOMPARE(changed->getTableAttributes(d1).rowSpan, PDFInteger(1));
    }
}

void ContentStructureTest::tableSetSharedObject()
{
    using H = ContentStructureTestHelper;

    // 20 0 obj << /O /Table /RowSpan 2 >> is /A of D1 and of D2. A change of D1 writes a direct copy into /A of D1;
    // the shared object, and so D2, are not touched.
    ContentStructureTable table;
    const PDFObject shared = Documents::addObject(table.document.builder(), H::tableObject({ { "RowSpan", PDFObject::createInteger(2) } }));
    QVERIFY(shared.isReference());
    table.document.addElementEntries(table.D1, { { "A", shared } });
    table.document.addElementEntries(table.D2, { { "A", shared } });
    const PDFContentStructureModelPointer model = table.read();
    const ElementId d1 = table.id(model, table.D1);
    const ElementId d2 = table.id(model, table.D2);
    QCOMPARE(model->getTableAttributes(d1).rowSpan, PDFInteger(2));
    QCOMPARE(model->getTableAttributes(d2).rowSpan, PDFInteger(2));

    QString errorText;
    const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(d1, H::rowSpan(4)) }, &errorText);
    QVERIFY2(changed, qPrintable(errorText));
    QCOMPARE(H::otherEntry(*changed, d1, "A"), H::tableObject({ { "RowSpan", PDFObject::createInteger(4) } }));
    QCOMPARE(changed->getTableAttributes(d1).rowSpan, PDFInteger(4));

    QCOMPARE(H::otherEntry(*changed, d2, "A"), shared);
    QCOMPARE(changed->getTableAttributes(d2).rowSpan, PDFInteger(2));
    QVERIFY(!changed->getElement(d2)->isModified);

    // The same with the default: the copy has no key left, so /A of D1 goes; D2 keeps the object
    const PDFContentStructureModelPointer removed = apply(model, { H::createProperties(d1, H::rowSpan(1)) }, &errorText);
    QVERIFY2(removed, qPrintable(errorText));
    QVERIFY(!removed->getElement(d1)->otherEntries.getDictionary()->hasKey("A"));
    QCOMPARE(removed->getTableAttributes(d2).rowSpan, PDFInteger(2));

    // A key the shared object does not have: the copy holds its keys and the new one
    const PDFContentStructureModelPointer added = apply(model, { H::createProperties(d1, H::columnSpan(3)) }, &errorText);
    QVERIFY2(added, qPrintable(errorText));
    QCOMPARE(H::otherEntry(*added, d1, "A"), H::tableObject({ { "RowSpan", PDFObject::createInteger(2) }, { "ColSpan", PDFObject::createInteger(3) } }));
    QCOMPARE(H::otherEntry(*added, d2, "A"), shared);
    QCOMPARE(added->getTableAttributes(d2).columnSpan, PDFInteger(1));
}

void ContentStructureTest::tableSetOverClass()
{
    using H = ContentStructureTestHelper;

    // The class gives /RowSpan 2. The default 1 must be WRITTEN into /A: removing the key would give the value of
    // the class back (14.7.6.2).
    ContentStructureTable table({ { "D1", { { "C", PDFObject::createName("c1") } } }, { "H1", { { "C", PDFObject::createName("c2") } } } });
    table.document.setRootEntries({ { "ClassMap", Documents::createDictionaryObject({
        { "c1", H::tableObject({ { "RowSpan", PDFObject::createInteger(2) } }) },
        { "c2", H::tableObject({ { "Scope", PDFObject::createName("Row") } }) } }) } });
    const PDFContentStructureModelPointer model = table.read();
    const ElementId d1 = table.id(model, table.D1);
    const ElementId h1 = table.id(model, table.H1);
    QCOMPARE(model->getTableAttributes(d1).rowSpan, PDFInteger(2));

    QString errorText;
    const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(d1, H::rowSpan(1)) }, &errorText);
    QVERIFY2(changed, qPrintable(errorText));
    QCOMPARE(H::otherEntry(*changed, d1, "A"), H::tableObject({ { "RowSpan", PDFObject::createInteger(1) } }));
    QCOMPARE(changed->getTableAttributes(d1).rowSpan, PDFInteger(1));
    QVERIFY(changed->getTableAttributes(d1).rowSpanSource == Source::Element);
    QCOMPARE(H::otherEntry(*changed, d1, "C"), PDFObject::createName("c1"));       // The class stays

    // The value of the class itself: nothing changes
    const PDFContentStructureModelPointer same = apply(model, { H::createProperties(d1, H::rowSpan(2)) }, &errorText);
    QVERIFY(same);
    QVERIFY(!same->isModified());

    // Another value than the class has
    const PDFContentStructureModelPointer other = apply(model, { H::createProperties(d1, H::rowSpan(3)) }, &errorText);
    QVERIFY(other);
    QCOMPARE(H::otherEntry(*other, d1, "A"), H::tableObject({ { "RowSpan", PDFObject::createInteger(3) } }));

    // /Scope has no default value to write: a scope of a class can be changed, not removed
    QVERIFY(!apply(model, { H::createProperties(h1, H::scope(Scope::None)) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The scope of the header cell comes from a class of the document; it can be changed, not removed."));
    const PDFContentStructureModelPointer scoped = apply(model, { H::createProperties(h1, H::scope(Scope::Column)) }, &errorText);
    QVERIFY2(scoped, qPrintable(errorText));
    QCOMPARE(H::otherEntry(*scoped, h1, "A"), H::tableObject({ { "Scope", PDFObject::createName("Column") } }));
    QVERIFY(scoped->getTableAttributes(h1).scope == Scope::Column && scoped->getTableAttributes(h1).scopeSource == Source::Element);
}

void ContentStructureTest::tableHeadersAvoidIdentifierTree()
{
    using H = ContentStructureTestHelper;

    // Table 355: /ID "shall be unique among all elements in the document's structure hierarchy". /IDTree of the root
    // names by "pdf4qt-th-1" an element, which /K does not reach (the model does not read it as an element): the cell
    // H1 gets "pdf4qt-th-2", and the written /IDTree has both entries, the first one unchanged.
    ContentStructureTable table;
    const PDFObject other = Documents::addObject(table.document.builder(), Documents::createDictionaryObject({ { "Type", PDFObject::createName("StructElem") },
                                                                                                                 { "S", PDFObject::createName("TH") },
                                                                                                                 { "ID", PDFObject::createString("pdf4qt-th-1") } }));
    table.document.setRootEntries({ { "IDTree", H::nameTreeNode(table.document.builder(), { { QByteArray("pdf4qt-th-1"), other } }) } });
    const PDFContentStructureModelPointer model = table.read();
    const ElementId d1 = table.id(model, table.D1);
    const ElementId h1 = table.id(model, table.H1);
    QCOMPARE(model->getElementByIdentifier("pdf4qt-th-1"), ElementId(-1));

    QString errorText;
    const PDFContentStructureModelPointer edited = apply(model, { H::createProperties(d1, H::headers({ { h1, QByteArray() } })) }, &errorText);
    QVERIFY2(edited, qPrintable(errorText));
    QCOMPARE(edited->getElement(h1)->elementId.value_or(QByteArray()), QByteArray("pdf4qt-th-2"));

    std::vector<QString> errors;
    const PDFDocumentPointer written = H::writeModel(*table.builtDocument(), *edited, &errors);
    QVERIFY2(written, errors.empty() ? "" : qPrintable(errors.front()));
    const std::optional<std::vector<std::pair<QByteArray, PDFObject>>> entries = H::names(*written, H::root(*written)->get("IDTree"));
    QVERIFY(entries.has_value());
    QCOMPARE(entries->size(), size_t(2));
    QCOMPARE(entries->at(0).first, QByteArray("pdf4qt-th-1"));
    QCOMPARE(entries->at(0).second, other);
    QCOMPARE(entries->at(1).first, QByteArray("pdf4qt-th-2"));
    QCOMPARE(entries->at(1).second, PDFObject::createReference(table.document.element(table.H1)));

    // The writer never re-points an entry of another object: the node of /IDTree got the key "pdf4qt-th-1" after the
    // model was read (changed in place: the reference of the root is the same) - an entry, which names another element,
    // refuses the write; an entry, which names nothing (7.3.10: a reference to no object is null), is replaced
    for (const bool isLive : { true, false })
    {
        ContentStructureTable plain;
        const PDFObject tree = H::nameTreeNode(plain.document.builder(), { { QByteArray("a"), plain.document.elementObject(plain.H2) } });
        plain.document.setRootEntries({ { "IDTree", tree } });
        const PDFContentStructureModelPointer plainModel = plain.read();
        const PDFContentStructureModelPointer plainEdited = apply(plainModel, { H::createProperties(plain.id(plainModel, plain.D1), H::headers({ { plain.id(plainModel, plain.H1), QByteArray() } })) }, &errorText);
        QVERIFY2(plainEdited, qPrintable(errorText));
        QCOMPARE(plainEdited->getElement(plain.id(plainModel, plain.H1))->elementId.value_or(QByteArray()), QByteArray("pdf4qt-th-1"));

        PDFDocumentBuilder builder(plain.builtDocument().data());
        const PDFObject target = isLive ? Documents::addObject(&builder, Documents::createDictionaryObject({ { "Type", PDFObject::createName("StructElem") }, { "S", PDFObject::createName("TH") } }))
                                        : PDFObject::createReference(PDFObjectReference(9999, 0));
        builder.setObject(tree.getReference(), Documents::createDictionaryObject({ { "Names", Documents::createArrayObject({ PDFObject::createString("a"), plain.document.elementObject(plain.H2),
                                                                                                                            PDFObject::createString("pdf4qt-th-1"), target }) } }));
        const PDFDocument changed = builder.build();
        const PDFDocumentPointer result = H::writeModel(changed, *plainEdited, &errors);
        if (isLive)
        {
            QVERIFY(!result);
            QCOMPARE(errors, std::vector<QString>{ QStringLiteral("The identifier pdf4qt-th-1 of a tag is the identifier of another tag of the document.") });
        }
        else
        {
            QVERIFY2(result, errors.empty() ? "" : qPrintable(errors.front()));
            const std::optional<std::vector<std::pair<QByteArray, PDFObject>>> replacedEntries = H::names(*result, H::root(*result)->get("IDTree"));
            QVERIFY(replacedEntries.has_value() && replacedEntries->size() == 2);
            QCOMPARE(replacedEntries->at(1).first, QByteArray("pdf4qt-th-1"));
            QCOMPARE(replacedEntries->at(1).second, plain.document.elementObject(plain.H1));
        }
    }
}

void ContentStructureTest::tableHeadersGiveIdentifier()
{
    using H = ContentStructureTestHelper;

    // Table 384: /Headers is an array of byte strings, each the /ID of a TH. A header cell without /ID gets
    // "pdf4qt-th-<n>" with the first n no element has (Table 355: /ID is unique among the elements).
    {
        ContentStructureTable table;
        const PDFContentStructureModelPointer model = table.read();
        const ElementId d1 = table.id(model, table.D1);
        const ElementId d2 = table.id(model, table.D2);
        const ElementId h1 = table.id(model, table.H1);
        const ElementId h2 = table.id(model, table.H2);
        QVERIFY(!model->getElement(h1)->elementId.has_value());

        QString errorText;
        const PDFContentStructureModelPointer first = apply(model, { H::createProperties(d1, H::headers({ { h1, QByteArray() } })) }, &errorText);
        QVERIFY2(first, qPrintable(errorText));
        QCOMPARE(first->getElement(h1)->elementId.value_or(QByteArray()), QByteArray("pdf4qt-th-1"));
        QVERIFY(first->getElement(h1)->isModified && first->getElement(d1)->isModified);
        QCOMPARE(H::otherEntry(*first, d1, "A"), H::tableObject({ { "Headers", H::strings({ "pdf4qt-th-1" }) } }));
        QCOMPARE(first->getElementByIdentifier("pdf4qt-th-1"), h1);
        QCOMPARE(H::headersText(*first, d1), QByteArray("pdf4qt-th-1=TH"));
        QVERIFY(first->getTableAttributes(d1).headersSource == Source::Element);
        QCOMPARE(first->getTableAttributes(d1).headers, (std::vector<PDFContentTableHeader>{ { h1, QByteArray("pdf4qt-th-1") } }));

        // A second cell in a later change: the cell H1 keeps its identifier, H2 gets the next one
        const PDFContentStructureModelPointer second = apply(first, { H::createProperties(d2, H::headers({ { h1, QByteArray() }, { h2, QByteArray() } })) }, &errorText);
        QVERIFY2(second, qPrintable(errorText));
        QCOMPARE(second->getElement(h1)->elementId.value_or(QByteArray()), QByteArray("pdf4qt-th-1"));
        QCOMPARE(second->getElement(h2)->elementId.value_or(QByteArray()), QByteArray("pdf4qt-th-2"));
        QCOMPARE(H::otherEntry(*second, d2, "A"), H::tableObject({ { "Headers", H::strings({ "pdf4qt-th-1", "pdf4qt-th-2" }) } }));

        // Two cells in one change, in the order of the list
        const PDFContentStructureModelPointer both = apply(model, { H::createProperties(d1, H::headers({ { h2, QByteArray() }, { h1, QByteArray() } })) }, &errorText);
        QVERIFY2(both, qPrintable(errorText));
        QCOMPARE(both->getElement(h2)->elementId.value_or(QByteArray()), QByteArray("pdf4qt-th-1"));
        QCOMPARE(both->getElement(h1)->elementId.value_or(QByteArray()), QByteArray("pdf4qt-th-2"));
        QCOMPARE(H::otherEntry(*both, d1, "A"), H::tableObject({ { "Headers", H::strings({ "pdf4qt-th-1", "pdf4qt-th-2" }) } }));

        // The cell named by its identifier
        const PDFContentStructureModelPointer named = apply(first, { H::createProperties(d2, H::headers({ { ElementId(-1), QByteArray("pdf4qt-th-1") } })) }, &errorText);
        QVERIFY2(named, qPrintable(errorText));
        QCOMPARE(H::headersText(*named, d2), QByteArray("pdf4qt-th-1=TH"));
    }

    // "pdf4qt-th-1" is the /ID of another element: the first free one is "pdf4qt-th-2"
    {
        ContentStructureTable table({ { "D2", { { "ID", PDFObject::createString("pdf4qt-th-1") } } }, { "H2", { { "ID", PDFObject::createString("h2") } } } });
        const PDFContentStructureModelPointer model = table.read();
        const ElementId d1 = table.id(model, table.D1);
        const ElementId h1 = table.id(model, table.H1);
        const ElementId h2 = table.id(model, table.H2);

        QString errorText;
        const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(d1, H::headers({ { h1, QByteArray() }, { h2, QByteArray() } })) }, &errorText);
        QVERIFY2(changed, qPrintable(errorText));
        QCOMPARE(changed->getElement(h1)->elementId.value_or(QByteArray()), QByteArray("pdf4qt-th-2"));
        QCOMPARE(changed->getElement(h2)->elementId.value_or(QByteArray()), QByteArray("h2"));      // An /ID of the document stays
        QVERIFY(!changed->getElement(h2)->isModified);
        QCOMPARE(H::otherEntry(*changed, d1, "A"), H::tableObject({ { "Headers", H::strings({ "pdf4qt-th-2", "h2" }) } }));
        QCOMPARE(changed->getElementByIdentifier("pdf4qt-th-1"), table.id(model, table.D2));
    }
}

void ContentStructureTest::tableHeadersUnknownKept()
{
    using H = ContentStructureTestHelper;

    // /Headers [ (nobody) (h1) ]: no element has the /ID "nobody". The item is reported with the element -1 and
    // stays in the list, which is written.
    ContentStructureTable table({ { "H1", { { "ID", PDFObject::createString("h1") } } },
                                  { "D1", { { "A", H::tableObject({ { "Headers", H::strings({ "nobody", "h1" }) } }) } } } });
    const PDFContentStructureModelPointer model = table.read();
    const ElementId d1 = table.id(model, table.D1);
    const ElementId h1 = table.id(model, table.H1);
    const ElementId h2 = table.id(model, table.H2);

    const PDFContentTableAttributes attributes = model->getTableAttributes(d1);
    QCOMPARE(attributes.headers, (std::vector<PDFContentTableHeader>{ { ElementId(-1), QByteArray("nobody") }, { h1, QByteArray("h1") } }));
    QVERIFY(attributes.headersSource == Source::Element);
    QCOMPARE(H::headersText(*model, d1), QByteArray("nobody=- h1=TH"));

    // The list as it was read with one more cell
    std::vector<PDFContentTableHeader> headers = attributes.headers;
    headers.push_back({ h2, QByteArray() });
    QString errorText;
    const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(d1, H::headers(headers)) }, &errorText);
    QVERIFY2(changed, qPrintable(errorText));
    QCOMPARE(H::otherEntry(*changed, d1, "A"), H::tableObject({ { "Headers", H::strings({ "nobody", "h1", "pdf4qt-th-1" }) } }));
    QCOMPARE(H::headersText(*changed, d1), QByteArray("nobody=- h1=TH pdf4qt-th-1=TH"));

    // The list as it was read: nothing changes
    const PDFContentStructureModelPointer same = apply(model, { H::createProperties(d1, H::headers(attributes.headers)) }, &errorText);
    QVERIFY(same);
    QVERIFY(!same->isModified());

    // The list given is the list written: without the unknown item it goes
    const PDFContentStructureModelPointer known = apply(model, { H::createProperties(d1, H::headers({ { h1, QByteArray("h1") } })) }, &errorText);
    QVERIFY2(known, qPrintable(errorText));
    QCOMPARE(H::otherEntry(*known, d1, "A"), H::tableObject({ { "Headers", H::strings({ "h1" }) } }));

    // An empty list removes the key, and /A with it
    const PDFContentStructureModelPointer none = apply(model, { H::createProperties(d1, H::headers({ })) }, &errorText);
    QVERIFY2(none, qPrintable(errorText));
    QVERIFY(!none->getElement(d1)->otherEntries.getDictionary()->hasKey("A"));
    QVERIFY(none->getTableAttributes(d1).headers.empty());
}

void ContentStructureTest::tableDeleteHeaderCell()
{
    using H = ContentStructureTestHelper;

    // H1 /ID (h1), H2 /ID (h2); D1 /Headers [ (h1) (h2) ], D2 /Headers [ (h1) ]. The removal of H1: every /Headers
    // loses the items equal to its /ID; a list left empty removes the key, the object and /A.
    {
        ContentStructureTable table({ { "H1", { { "ID", PDFObject::createString("h1") } } }, { "H2", { { "ID", PDFObject::createString("h2") } } },
                                      { "D1", { { "A", H::tableObject({ { "Headers", H::strings({ "h1", "h2" }) } }) } } },
                                      { "D2", { { "A", H::tableObject({ { "Headers", H::strings({ "h1" }) } }) } } } });
        const PDFContentStructureModelPointer model = table.read();
        const ElementId d1 = table.id(model, table.D1);
        const ElementId d2 = table.id(model, table.D2);
        QCOMPARE(H::headersText(*model, d1), QByteArray("h1=TH h2=TH"));

        QString errorText;
        const PDFContentStructureModelPointer removed = apply(model, { H::createRemove(table.id(model, table.H1), Change::Removal::DetachContent) }, &errorText);
        QVERIFY2(removed, qPrintable(errorText));
        QCOMPARE(H::otherEntry(*removed, d1, "A"), H::tableObject({ { "Headers", H::strings({ "h2" }) } }));
        QVERIFY(!removed->getElement(d2)->otherEntries.getDictionary()->hasKey("A"));
        QVERIFY(removed->getElement(d1)->isModified && removed->getElement(d2)->isModified);
        QCOMPARE(removed->getElementByIdentifier("h1"), ElementId(-1));
        QCOMPARE(H::headersText(*removed, d1), QByteArray("h2=TH"));

        // The removal of a cell nobody names leaves the lists alone
        const PDFContentStructureModelPointer other = apply(model, { H::createRemove(table.id(model, table.N), Change::Removal::DetachContent) }, &errorText);
        QVERIFY2(other, qPrintable(errorText));
        QVERIFY(!other->getElement(d1)->isModified && !other->getElement(d2)->isModified);
        QCOMPARE(H::headersText(*other, d1), QByteArray("h1=TH h2=TH"));
    }

    // A damaged document, in which another element has the same /ID: the identifier still names an element, so the
    // lists keep it
    {
        ContentStructureTable table({ { "H1", { { "ID", PDFObject::createString("h1") } } }, { "N", { { "ID", PDFObject::createString("h1") } } },
                                      { "D1", { { "A", H::tableObject({ { "Headers", H::strings({ "h1" }) } }) } } } });
        const PDFContentStructureModelPointer model = table.read();
        const ElementId d1 = table.id(model, table.D1);
        const PDFContentStructureModelPointer removed = apply(model, { H::createRemove(table.id(model, table.H1), Change::Removal::DetachContent) });
        QVERIFY(removed);
        QCOMPARE(H::otherEntry(*removed, d1, "A"), H::tableObject({ { "Headers", H::strings({ "h1" }) } }));
        QVERIFY(!removed->getElement(d1)->isModified);
        QCOMPARE(removed->getElementByIdentifier("h1"), table.id(model, table.N));
    }
}

void ContentStructureTest::tableScopeNeedsHeader()
{
    using H = ContentStructureTestHelper;
    ContentStructureTable table;
    const int outside = table.document.addElement("TD");
    const PDFContentStructureModelPointer model = table.read();
    const ElementId h1 = table.id(model, table.H1);

    // Table 384: /Scope applies to a TH
    QString errorText;
    QVERIFY(!apply(model, { H::createProperties(table.id(model, table.D1), H::scope(Scope::Row)) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The scope can be set for a header cell only."));
    QVERIFY(!apply(model, { H::createProperties(table.id(model, table.R1), H::scope(Scope::Row)) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The scope can be set for a header cell only."));

    // The other table attributes: a TH or a TD, which is inside of a table
    QVERIFY(!apply(model, { H::createProperties(table.id(model, table.R1), H::rowSpan(2)) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The table attributes can be set for a table cell only."));
    QVERIFY(!apply(model, { H::createProperties(table.id(model, table.T), H::headers({ { h1, QByteArray() } })) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The table attributes can be set for a table cell only."));
    QVERIFY(!apply(model, { H::createProperties(table.id(model, outside), H::rowSpan(2)) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The cell is not inside of a table."));

    // The three values of Table 384 and none
    const std::vector<std::pair<Scope, QByteArray>> scopes = { { Scope::Row, "Row" }, { Scope::Column, "Column" }, { Scope::Both, "Both" } };
    for (const auto& item : scopes)
    {
        const PDFContentStructureModelPointer scoped = apply(model, { H::createProperties(h1, H::scope(item.first)) }, &errorText);
        QVERIFY2(scoped, qPrintable(errorText));
        QCOMPARE(H::otherEntry(*scoped, h1, "A"), H::tableObject({ { "Scope", PDFObject::createName(item.second) } }));
        QVERIFY(scoped->getTableAttributes(h1).scope == item.first);
        QVERIFY(scoped->getTableAttributes(h1).scopeSource == Source::Element);

        const PDFContentStructureModelPointer cleared = apply(scoped, { H::createProperties(h1, H::scope(Scope::None)) }, &errorText);
        QVERIFY2(cleared, qPrintable(errorText));
        QVERIFY(!cleared->getElement(h1)->otherEntries.getDictionary()->hasKey("A"));
        QVERIFY(cleared->getTableAttributes(h1).scope == Scope::None);
    }

    // A refused table attribute refuses the whole change: the title is not set either
    PDFContentStructureProperties properties = H::scope(Scope::Row);
    properties.title = QStringLiteral("T");
    QVERIFY(!apply(model, { H::createProperties(table.id(model, table.D1), properties) }, &errorText));
}

void ContentStructureTest::tableSpanBounds()
{
    using H = ContentStructureTestHelper;
    ContentStructureTable table;
    const PDFContentStructureModelPointer model = table.read();
    const ElementId d1 = table.id(model, table.D1);
    const ElementId h1 = table.id(model, table.H1);

    // 1 ... MAXIMUM_SPAN (1000)
    QString errorText;
    for (const PDFInteger span : { PDFInteger(0), PDFInteger(-1), PDFInteger(1001), PDFInteger(2147483647) })
    {
        QVERIFY(!apply(model, { H::createProperties(d1, H::rowSpan(span)) }, &errorText));
        QCOMPARE(errorText, QStringLiteral("A cell can span from 1 to 1000 rows or columns."));
        QVERIFY(!apply(model, { H::createProperties(d1, H::columnSpan(span)) }, &errorText));
        QCOMPARE(errorText, QStringLiteral("A cell can span from 1 to 1000 rows or columns."));
    }

    const PDFContentStructureModelPointer largest = apply(model, { H::createProperties(d1, H::rowSpan(1000)) }, &errorText);
    QVERIFY2(largest, qPrintable(errorText));
    QCOMPARE(largest->getTableAttributes(d1).rowSpan, PDFInteger(1000));

    // At most MAXIMUM_HEADERS (1000) header cells
    std::vector<PDFContentTableHeader> headers(1001, PDFContentTableHeader{ h1, QByteArray() });
    QVERIFY(!apply(model, { H::createProperties(d1, H::headers(headers)) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("A cell can name at most 1000 header cells."));
    headers.resize(1000);
    const PDFContentStructureModelPointer many = apply(model, { H::createProperties(d1, H::headers(headers)) }, &errorText);
    QVERIFY2(many, qPrintable(errorText));
    QCOMPARE(many->getTableAttributes(d1).headers.size(), size_t(1000));
}

void ContentStructureTest::tableHeaderOfOtherTable()
{
    using H = ContentStructureTestHelper;

    // Every header cell named must be a TH of the same table
    ContentStructureTable table;
    const int nestedCell = table.document.addElement("TD", table.R3);
    const PDFContentStructureModelPointer model = table.read();
    const ElementId d1 = table.id(model, table.D1);
    const ElementId h1 = table.id(model, table.H1);
    const ElementId n = table.id(model, table.N);
    const ElementId inner = table.id(model, nestedCell);

    QString errorText;
    for (const ElementId header : { n, table.id(model, table.D2), table.id(model, table.R1), table.id(model, table.T) })
    {
        QVERIFY(!apply(model, { H::createProperties(d1, H::headers({ { h1, QByteArray() }, { header, QByteArray() } })) }, &errorText));
        QCOMPARE(errorText, QStringLiteral("The header cell is not a part of the same table."));
    }

    // The cell of the nested table: its header cell is N, not H1
    QVERIFY(!apply(model, { H::createProperties(inner, H::headers({ { h1, QByteArray() } })) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The header cell is not a part of the same table."));
    const PDFContentStructureModelPointer nested = apply(model, { H::createProperties(inner, H::headers({ { n, QByteArray() } })) }, &errorText);
    QVERIFY2(nested, qPrintable(errorText));
    QCOMPARE(H::headersText(*nested, inner), QByteArray("pdf4qt-th-1=TH"));
    QVERIFY(!nested->getElement(h1)->elementId.has_value());       // A refused or unrelated cell gets no /ID

    // An element, which does not exist; a header, which names nothing at all
    QVERIFY(!apply(model, { H::createProperties(d1, H::headers({ { ElementId(999), QByteArray() } })) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The tag does not exist."));
    QVERIFY(!apply(model, { H::createProperties(d1, H::headers({ { ElementId(-1), QByteArray() } })) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The tag does not exist."));
    QVERIFY(!apply(model, { H::createProperties(d1, H::headers({ { ElementId(0), QByteArray() } })) }, &errorText));
}

void ContentStructureTest::tableHostileAttributes()
{
    using H = ContentStructureTestHelper;

    // Values, which are not what Table 384 says: no value. /RowSpan of any size is reported as it is read.
    {
        ContentStructureTable table({ { "D1", { { "A", H::tableObject({ { "RowSpan", PDFObject::createInteger(2000000000) }, { "ColSpan", PDFObject::createInteger(0) },
                                                                        { "Headers", Documents::createArrayObject({ PDFObject::createString("nobody"), PDFObject::createInteger(5), PDFObject::createName("h1") }) } }) } } },
                                      { "H1", { { "A", H::tableObject({ { "Scope", PDFObject::createName("Diagonal") }, { "RowSpan", PDFObject::createReal(2.5) }, { "Headers", PDFObject::createString("h1") } }) } } },
                                      { "H2", { { "A", Documents::createArrayObject({ PDFObject::createInteger(3), PDFObject::createNull(), PDFObject::createName("Table"),
                                                                                      H::tableObject({ { "RowSpan", PDFObject::createInteger(-4) }, { "Scope", PDFObject::createName("Both") } }) }) } } } });
        const PDFContentStructureModelPointer model = table.read();
        QVERIFY(model);

        const PDFContentTableAttributes cell = model->getTableAttributes(table.id(model, table.D1));
        QCOMPARE(cell.rowSpan, PDFInteger(2000000000));
        QCOMPARE(cell.columnSpan, PDFInteger(1));
        QVERIFY(cell.columnSpanSource == Source::Default);
        QCOMPARE(cell.headers, (std::vector<PDFContentTableHeader>{ { ElementId(-1), QByteArray("nobody") } }));

        const PDFContentTableAttributes header = model->getTableAttributes(table.id(model, table.H1));
        QVERIFY(header.scope == Scope::None && header.scopeSource == Source::Default);
        QCOMPARE(header.rowSpan, PDFInteger(1));
        QVERIFY(header.headers.empty() && header.headersSource == Source::Default);

        const PDFContentTableAttributes mixed = model->getTableAttributes(table.id(model, table.H2));
        QVERIFY(mixed.scope == Scope::Both);
        QCOMPARE(mixed.rowSpan, PDFInteger(1));

        // A huge span can be set back into the range
        QString errorText;
        const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(table.id(model, table.D1), H::rowSpan(2)) }, &errorText);
        QVERIFY2(changed, qPrintable(errorText));
        QCOMPARE(changed->getTableAttributes(table.id(model, table.D1)).rowSpan, PDFInteger(2));
    }

    // /A in a circle: an array, which holds itself; an attribute object, whose value is the object itself; a class,
    // which is the class map. Nothing is followed twice: the reading ends and gives what is readable.
    {
        ContentStructureTable table;
        PDFDocumentBuilder* builder = table.document.builder();

        const PDFObjectReference circle = builder->addObject(PDFObject());
        builder->setObject(circle, Documents::createArrayObject({ PDFObject::createReference(circle), H::tableObject({ { "RowSpan", PDFObject::createInteger(2) } }) }));

        const PDFObjectReference self = builder->addObject(PDFObject());
        builder->setObject(self, H::tableObject({ { "RowSpan", PDFObject::createReference(self) }, { "ColSpan", PDFObject::createInteger(3) },
                                                  { "Headers", Documents::createArrayObject({ PDFObject::createReference(self) }) } }));

        const PDFObjectReference classMap = builder->addObject(PDFObject());
        builder->setObject(classMap, Documents::createDictionaryObject({ { "c1", PDFObject::createReference(classMap) },
                                                                         { "c2", Documents::createArrayObject({ PDFObject::createReference(classMap), PDFObject::createReference(circle) }) } }));

        table.document.addElementEntries(table.D1, { { "A", PDFObject::createReference(circle) } });
        table.document.addElementEntries(table.D2, { { "A", PDFObject::createReference(self) } });
        table.document.addElementEntries(table.H1, { { "C", Documents::createArrayObject({ PDFObject::createName("c1"), PDFObject::createName("c2") }) } });
        table.document.setRootEntries({ { "ClassMap", PDFObject::createReference(classMap) } });

        const PDFContentStructureModelPointer model = table.read();
        QVERIFY(model);
        QVERIFY(model->isAttributesComplete());
        QCOMPARE(model->getTableAttributes(table.id(model, table.D1)).rowSpan, PDFInteger(2));

        const PDFContentTableAttributes self2 = model->getTableAttributes(table.id(model, table.D2));
        QCOMPARE(self2.rowSpan, PDFInteger(1));
        QCOMPARE(self2.columnSpan, PDFInteger(3));
        QVERIFY(self2.headers.empty());

        const PDFContentTableAttributes classes = model->getTableAttributes(table.id(model, table.H1));
        QCOMPARE(classes.rowSpan, PDFInteger(1));
        QVERIFY(classes.rowSpanSource == Source::Default);

        // A change of the cell with the circle: the copy of the readable object, the reference to the array stays
        QString errorText;
        const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(table.id(model, table.D1), H::rowSpan(5)) }, &errorText);
        QVERIFY2(changed, qPrintable(errorText));
        QCOMPARE(H::otherEntry(*changed, table.id(model, table.D1), "A"),
                 Documents::createArrayObject({ PDFObject::createReference(circle), H::tableObject({ { "RowSpan", PDFObject::createInteger(5) } }) }));
    }

    // More attribute objects than are read (MAXIMUM_ATTRIBUTE_OBJECTS = 1000): the items behind the bound are not
    // seen, and a change, which would write the array without them, is refused
    {
        std::vector<PDFObject> items;
        items.push_back(H::tableObject({ { "RowSpan", PDFObject::createInteger(3) } }));
        for (int i = 0; i < 999; ++i)
        {
            items.push_back(Documents::createDictionaryObject({ { "O", PDFObject::createName("Layout") } }));
        }
        items.push_back(H::tableObject({ { "RowSpan", PDFObject::createInteger(9) } }));
        QCOMPARE(items.size(), size_t(1001));

        ContentStructureTable table({ { "D1", { { "A", Documents::createArrayObject(items) } } } });
        const PDFContentStructureModelPointer model = table.read();
        const ElementId d1 = table.id(model, table.D1);
        QCOMPARE(model->getTableAttributes(d1).rowSpan, PDFInteger(3));

        QString errorText;
        QVERIFY(!apply(model, { H::createProperties(d1, H::rowSpan(5)) }, &errorText));
        QCOMPARE(errorText, QStringLiteral("The tag has more than 1000 attribute objects, so its table attributes cannot be changed."));

        // The other properties of the element can be changed, /A is kept whole
        PDFContentStructureProperties properties;
        properties.title = QStringLiteral("T");
        const PDFContentStructureModelPointer titled = apply(model, { H::createProperties(d1, properties) }, &errorText);
        QVERIFY2(titled, qPrintable(errorText));
        QCOMPARE(H::otherEntry(*titled, d1, "A"), Documents::createArrayObject(items));
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  Contract 2: TagContent. The content is compared token by token with what ISO 32000-2, 14.7.5.2 and 14.6.2 say is
//  written ("/<S> << /MCID n >> BDC ... EMC"), the model by its functions (Table 355 /K, 14.7.5.4 the parent tree).
//  A, B and C are the three paths of ContentStructureTestHelper.
// ---------------------------------------------------------------------------------------------------------------------

void ContentStructureTest::tagNewInEmptyDocument()
{
    using H = ContentStructureTestHelper;

    // No /StructTreeRoot: the command creates the root, ONE Document element (14.8.4.3), the element P under it, the
    // key 0 of the page (Table 359) and the sequence with the MCID 0
    ContentStructureFixture fixture(Documents::createDocument(H::A, &Documents::createNoResources));
    const PDFContentContainerKey key = fixture.load();
    QVERIFY(key.isValid());
    const PDFObjectReference page = key.reference;
    const PDFContentStructureModelPointer before = fixture.model();
    QVERIFY(before && before->isEmpty());
    QCOMPARE(fixture.container(key)->getStructuralParentKey(), PDFInteger(-1));
    const PDFContentNodeReference path = fixture.reference(key, Kind::Path, 0);

    const PDFContentCommandPointer command = PDFContentStructureCommands::createTagContent({ path }, QByteArray("P"));
    QVERIFY(command);
    QCOMPARE(PDFContentStructureCommands::getAddedTag(command), ElementId(-1));     // Before the first apply
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));

    QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC"));
    QCOMPARE(fixture.container(key)->getStructuralParentKey(), PDFInteger(0));

    const PDFContentStructureModelPointer model = fixture.model();
    QCOMPARE(model->getElements().size(), size_t(3));
    QCOMPARE(H::children(*model, 0), QByteArray("Document"));
    QCOMPARE(H::children(*model, 1), QByteArray("P"));
    QCOMPARE(H::children(*model, 2), QByteArray("0"));
    QCOMPARE(model->getElementText(1), QStringLiteral("tag:new1"));
    QCOMPARE(model->getElementText(2), QStringLiteral("tag:new2"));
    QCOMPARE(model->getElement(2)->page, page);
    QCOMPARE(model->getStructuralParentKey(page), PDFInteger(0));
    QCOMPARE(model->getNextParentTreeKey(), PDFInteger(1));
    QCOMPARE(H::parentTree(*model, 0), QByteArray("P"));
    QCOMPARE(model->getAssignedKeys(), (std::map<PDFObjectReference, PDFInteger>{ { page, 0 } }));

    QCOMPARE(PDFContentStructureCommands::getAddedTag(command), ElementId(2));
    QVERIFY(command->getChange().isStructureChanged);
    QCOMPARE(command->getChange().containers, std::vector<PDFContentContainerKey>{ key });

    // The node is tagged by the new element (contract 7)
    const Tag tag = PDFContentTagging::getTagOfNode(fixture.container(key).get(), model.get(), path.node);
    QVERIFY(tag.kind == Tag::Kind::Tagged);
    QCOMPARE(tag.element, ElementId(2));
    QCOMPARE(tag.mcid, PDFInteger(0));

    // One step of the undo stack: the content, the key of the page and the model are as before; redo gives the
    // same content and a model equal to the one after
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(1));
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.written(key), H::tokens(H::A));
    QCOMPARE(fixture.container(key)->getStructuralParentKey(), PDFInteger(-1));
    QVERIFY(fixture.model()->isEmpty());
    QVERIFY(fixture.model()->isEqual(*before));

    QVERIFY(fixture.session()->redo().has_value());
    QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC"));
    QCOMPARE(fixture.container(key)->getStructuralParentKey(), PDFInteger(0));
    QVERIFY(fixture.model()->isEqual(*model));
    QCOMPARE(fixture.model()->getVersion(), model->getVersion());
}

void ContentStructureTest::tagNewAfterPrevious()
{
    using H = ContentStructureTestHelper;

    // "/P << /MCID 0 >> BDC A EMC B", Document > [P, H2]: B tagged as H1 is right AFTER the element of the nearest
    // sequence before it (the place (1)); the MCID 1 is the first above the array [P] of the page
    ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " EMC " + H::B });
    paragraph.document.addElement("H2", paragraph.D);
    ContentStructureFixture fixture(paragraph.document.build());
    const PDFContentContainerKey key = fixture.load();
    const ElementId d = fixture.element(paragraph.document.element(paragraph.D));

    const PDFContentCommandPointer command = PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 1) }, QByteArray("H1"));
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));

    QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC /H1 << /MCID 1 >> BDC " + H::B + " EMC"));
    const PDFContentStructureModelPointer model = fixture.model();
    QCOMPARE(H::children(*model, d), QByteArray("P H1 H2"));
    const ElementId added = PDFContentStructureCommands::getAddedTag(command);
    QCOMPARE(model->getElement(added)->type, QByteArray("H1"));
    QCOMPARE(model->getElement(added)->page, key.reference);
    QCOMPARE(H::children(*model, added), QByteArray("1"));
    QCOMPARE(H::parentTree(*model, 0), QByteArray("P H1"));
    QVERIFY(model->getAssignedKeys().empty());      // The page had its key
}

void ContentStructureTest::tagNewBeforeNext()
{
    using H = ContentStructureTestHelper;

    // "A /P << /MCID 0 >> BDC B EMC", Document > [H2, P]: no sequence stands before A, so the new element is
    // right BEFORE the element of the nearest sequence after it (the place (2))
    ContentStructureDocument document({ H::A + " /P << /MCID 0 >> BDC " + H::B + " EMC" });
    const int d = document.addElement("Document");
    document.addElement("H2", d);
    const int e = document.addElement("P", d, 0);
    document.addContent(e, 0, 0);
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();

    const PDFContentCommandPointer command = PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0) }, QByteArray("H1"));
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));

    QCOMPARE(fixture.written(key), H::tokens("/H1 << /MCID 1 >> BDC " + H::A + " EMC /P << /MCID 0 >> BDC " + H::B + " EMC"));
    QCOMPARE(H::children(*fixture.model(), fixture.element(document.element(d))), QByteArray("H2 H1 P"));
    QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("P H1"));
}

void ContentStructureTest::tagNewByPage()
{
    using H = ContentStructureTestHelper;

    // Three pages; the page 1 has no tagged content. Document > [Div (empty), P (the page 0), Div (empty), Sect > P
    // (the page 2)]: the new element goes before the first child, whose first content is on a later page (the place
    // (3)) - before Sect; the children without content are passed over
    const QByteArray tagged = "/P << /MCID 0 >> BDC " + H::A + " EMC";
    ContentStructureDocument document({ tagged, H::A, tagged });
    const int d = document.addElement("Document");
    document.addElement("Div", d);
    const int first = document.addElement("P", d, 0);
    document.addContent(first, 0, 0);
    document.addElement("Div", d);
    const int section = document.addElement("Sect", d);
    const int last = document.addElement("P", section, 2);
    document.addContent(last, 2, 0);

    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load(1);
    QVERIFY(key.isValid());
    QCOMPARE(fixture.container(key)->getStructuralParentKey(), PDFInteger(1));

    const PDFContentCommandPointer command = PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0) }, QByteArray("H1"));
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));

    QCOMPARE(fixture.written(key), H::tokens("/H1 << /MCID 0 >> BDC " + H::A + " EMC"));
    const PDFContentStructureModelPointer model = fixture.model();
    QCOMPARE(H::children(*model, fixture.element(document.element(d))), QByteArray("Div P Div H1 Sect"));
    QCOMPARE(H::parentTree(*model, 1), QByteArray("H1"));
    QCOMPARE(model->getStructuralParentKey(key.reference), PDFInteger(1));
    QVERIFY(model->getAssignedKeys().empty());

    // On the last page the new element is behind the last child
    ContentStructureFixture lastFixture(document.build());
    const PDFContentContainerKey lastKey = lastFixture.load(2);
    QVERIFY2(lastFixture.execute(PDFContentStructureCommands::createUntag({ lastFixture.reference(lastKey, Kind::Path, 0) }), &errorText), qPrintable(errorText));
    QVERIFY2(lastFixture.execute(PDFContentStructureCommands::createTagContent({ lastFixture.reference(lastKey, Kind::Path, 0) }, QByteArray("H1")), &errorText), qPrintable(errorText));
    QCOMPARE(H::children(*lastFixture.model(), lastFixture.element(document.element(d))), QByteArray("Div P Div Sect H1"));
}

void ContentStructureTest::tagMcidAboveParentTree()
{
    using H = ContentStructureTestHelper;

    // /ParentTree of the page: [null P null null null]; the content uses the MCID 1 only. 14.7.5.4: the array is
    // indexed by the MCID, so its five indices are used - the new MCID is 5.
    ContentStructureParagraph paragraph({ "/P << /MCID 1 >> BDC " + H::A + " EMC " + H::B }, { 1 });
    paragraph.document.setParentTreeItem(0, 4, -1);
    ContentStructureFixture fixture(paragraph.document.build());
    const PDFContentContainerKey key = fixture.load();
    QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("- P - - -"));

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 1) }, QByteArray("H1")), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 1 >> BDC " + H::A + " EMC /H1 << /MCID 5 >> BDC " + H::B + " EMC"));
    QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("- P - - - H1"));
}

void ContentStructureTest::tagTwoRuns()
{
    using H = ContentStructureTestHelper;

    // A, B, C with A and C selected: two sequences, two content items of ONE new element in the order of the content
    ContentStructureDocument document({ H::A + " " + H::B + " " + H::C });
    const int d = document.addElement("Document");
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();

    // The selection is a set: the order it is given in does not count
    const PDFContentCommandPointer command = PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 2), fixture.reference(key, Kind::Path, 0) }, QByteArray("P"));
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));

    QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC " + H::B + " /P << /MCID 1 >> BDC " + H::C + " EMC"));
    const PDFContentStructureModelPointer model = fixture.model();
    QCOMPARE(H::children(*model, fixture.element(document.element(d))), QByteArray("P"));
    QCOMPARE(H::children(*model, PDFContentStructureCommands::getAddedTag(command)), QByteArray("0 1"));
    QCOMPARE(H::parentTree(*model, 0), QByteArray("P P"));
    QCOMPARE(model->getElements().size(), size_t(3));      // One element for both
}

void ContentStructureTest::twoRunsInOneSequence()
{
    using H = ContentStructureTestHelper;

    // Contract 2, "More nodes at once": runs, which are not adjacent, are not refused. Here both lie in ONE sequence
    // (A B X C Y in the MCID 0 of P; B and C selected - line numbers inside of a paragraph): the first run splits
    // the sequence, the second one stands in the rest, which the split gave a new MCID of the same element, and splits
    // that rest again. The MCIDs are allocated in the order of the content (14.7.5.2: unique in the content stream).
    const QByteArray x("6 0 1 1 re f");
    const QByteArray y("8 0 1 1 re f");
    const QByteArray content = "/P << /MCID 0 >> BDC " + H::A + " " + H::B + " " + x + " " + H::C + " " + y + " EMC";

    // TagContent: B gets 1 (taken before the split), the rest 2; C gets 3, the rest of the rest 4. The new element is
    // inside P behind the content item 0 (rule (0)); the second split puts 4 behind 2.
    {
        ContentStructureParagraph paragraph({ content });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        const PDFContentCommandPointer command = PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 1), fixture.reference(key, Kind::Path, 3) }, QByteArray("H1"));
        QString errorText;
        QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC /H1 << /MCID 1 >> BDC " + H::B + " EMC /P << /MCID 2 >> BDC " + x +
                                                 " EMC /H1 << /MCID 3 >> BDC " + H::C + " EMC /P << /MCID 4 >> BDC " + y + " EMC"));
        const ElementId e = fixture.element(paragraph.document.element(paragraph.E));
        QCOMPARE(H::children(*fixture.model(), e), QByteArray("0 H1 2 4"));
        QCOMPARE(H::children(*fixture.model(), PDFContentStructureCommands::getAddedTag(command)), QByteArray("1 3"));
        QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("P H1 P H1 P"));
    }

    // MarkArtifact: B and C leave the sequence by splits (1, then 2); the element keeps 0 1 2
    {
        ContentStructureParagraph paragraph({ content });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        QString errorText;
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createMarkArtifact({ fixture.reference(key, Kind::Path, 1), fixture.reference(key, Kind::Path, 3) }, QByteArray(), QByteArray()), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC /Artifact BMC " + H::B + " EMC /P << /MCID 1 >> BDC " + x +
                                                 " EMC /Artifact BMC " + H::C + " EMC /P << /MCID 2 >> BDC " + y + " EMC"));
        QCOMPARE(H::children(*fixture.model(), fixture.element(paragraph.document.element(paragraph.E))), QByteArray("0 1 2"));
        QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("P P P"));
    }

    // Untag: the same, B and C bare
    {
        ContentStructureParagraph paragraph({ content });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        QString errorText;
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createUntag({ fixture.reference(key, Kind::Path, 1), fixture.reference(key, Kind::Path, 3) }), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC " + H::B + " /P << /MCID 1 >> BDC " + x + " EMC " + H::C + " /P << /MCID 2 >> BDC " + y + " EMC"));
        QCOMPARE(H::children(*fixture.model(), fixture.element(paragraph.document.element(paragraph.E))), QByteArray("0 1 2"));
        QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("P P P"));
    }
}

void ContentStructureTest::tagRunWithStateRun()
{
    using H = ContentStructureTestHelper;

    // A, a state run, C with A and C selected: the state run between them belongs to the run - one sequence
    ContentStructureDocument document({ H::A + " 0.5 g " + H::C });
    document.addElement("Document");
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();
    QVERIFY(fixture.node(key, Kind::StateRun, 0).isValid());

    const PDFContentCommandPointer command = PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0), fixture.reference(key, Kind::Path, 1) }, QByteArray("P"));
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " 0.5 g " + H::C + " EMC"));
    QCOMPARE(H::children(*fixture.model(), PDFContentStructureCommands::getAddedTag(command)), QByteArray("0"));
}

void ContentStructureTest::tagIntoExisting()
{
    using H = ContentStructureTestHelper;
    const QByteArray content = "/P << /MCID 0 >> BDC " + H::A + " EMC " + H::B + " /P << /MCID 1 >> BDC " + H::C + " EMC";

    // P has the MCIDs 0 and 1; B stands between their sequences. The new content item goes right after the last
    // one of the page, which stands before it in the content: [0, 2, 1]
    {
        ContentStructureParagraph paragraph({ content }, { 0, 1 });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        const ElementId e = fixture.element(paragraph.document.element(paragraph.E));

        const PDFContentCommandPointer command = PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 1) }, e, -1);
        QString errorText;
        QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC /P << /MCID 2 >> BDC " + H::B + " EMC /P << /MCID 1 >> BDC " + H::C + " EMC"));
        QCOMPARE(H::children(*fixture.model(), e), QByteArray("0 2 1"));
        QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("P P P"));
        QCOMPARE(PDFContentStructureCommands::getAddedTag(command), ElementId(-1));
        QCOMPARE(fixture.model()->getElements().size(), size_t(3));
    }

    // A place given: the child gets it
    {
        ContentStructureParagraph paragraph({ content }, { 0, 1 });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        const ElementId e = fixture.element(paragraph.document.element(paragraph.E));

        QString errorText;
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 1) }, e, 0), &errorText), qPrintable(errorText));
        QCOMPARE(H::children(*fixture.model(), e), QByteArray("2 0 1"));

        // A place out of range; content, which is content of the element already
        QVERIFY(!fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 2) }, e, 4), &errorText));
        QCOMPARE(errorText, QStringLiteral("The place among the children of the tag is not valid."));

        const PDFContentCommandPointer same = PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0) }, e, -1);
        QVERIFY(!fixture.execute(same, &errorText));
        QVERIFY(same->isRefusedAsUnchanged());
        QCOMPARE(errorText, QStringLiteral("There is nothing to change."));
    }

    // No content item of the page stands before the run: right before the first one, which stands after it
    {
        ContentStructureParagraph paragraph({ H::B + " " + content }, { 0, 1 });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        const ElementId e = fixture.element(paragraph.document.element(paragraph.E));

        QString errorText;
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0) }, e, -1), &errorText), qPrintable(errorText));
        QCOMPARE(H::children(*fixture.model(), e), QByteArray("2 0 1"));
    }
}

void ContentStructureTest::tagIntoExistingOtherPage()
{
    using H = ContentStructureTestHelper;

    // /Pg of P is the page 0; the run is on the page 1: the child is << /Type /MCR /Pg <page 1> /MCID 0 >> (Table 357)
    ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " EMC", H::A });
    ContentStructureFixture fixture(paragraph.document.build());
    const PDFContentContainerKey key = fixture.load(1);
    const ElementId e = fixture.element(paragraph.document.element(paragraph.E));
    const std::vector<PDFObjectReference> pages = { paragraph.document.page(0), paragraph.document.page(1) };

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0) }, e, -1), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC"));

    const PDFContentStructureModelPointer model = fixture.model();
    QCOMPARE(H::children(*model, e, pages), QByteArray("0 mcr(1,0)"));
    QCOMPARE(model->getElement(e)->page, pages[0]);
    QCOMPARE(H::parentTree(*model, 0), QByteArray("P"));
    QCOMPARE(H::parentTree(*model, 1), QByteArray("P"));
    QCOMPARE(model->getReadingOrder(1), std::vector<PDFInteger>{ 0 });
}

void ContentStructureTest::tagElementWithoutPage()
{
    using H = ContentStructureTestHelper;

    // An element without /Pg gets the page as its /Pg and an integer child (Table 355)
    ContentStructureDocument document({ H::A });
    const int d = document.addElement("Document");
    const int e = document.addElement("P", d);
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();
    const ElementId element = fixture.element(document.element(e));
    QVERIFY(!fixture.model()->getElement(element)->page.isValid());

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0) }, element, -1), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.model()->getElement(element)->page, key.reference);
    QCOMPARE(H::children(*fixture.model(), element), QByteArray("0"));
    QVERIFY(fixture.model()->getElement(element)->children.front().kind == PDFContentStructureChild::Kind::MarkedContent);
}

void ContentStructureTest::tagPageWithoutKey()
{
    using H = ContentStructureTestHelper;

    // Table 359, Table 354: a page without /StructParents in a tagged document with /ParentTreeNextKey 7 gets the
    // key 7; the next key is 8; ParentTree[7] = [P]
    ContentStructureDocument document({ H::A });
    const int d = document.addElement("Document");
    const int e = document.addElement("P", d);
    document.setPageKey(0, -1);
    document.setNextKey(7);
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();
    const ElementId element = fixture.element(document.element(e));
    QCOMPARE(fixture.model()->getNextParentTreeKey(), PDFInteger(7));
    QCOMPARE(fixture.container(key)->getStructuralParentKey(), PDFInteger(-1));

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0) }, element, -1), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC"));
    QCOMPARE(fixture.container(key)->getStructuralParentKey(), PDFInteger(7));

    const PDFContentStructureModelPointer model = fixture.model();
    QCOMPARE(model->getNextParentTreeKey(), PDFInteger(8));
    QCOMPARE(H::parentTree(*model, 7), QByteArray("P"));
    QCOMPARE(model->getAssignedKeys(), (std::map<PDFObjectReference, PDFInteger>{ { key.reference, 7 } }));

    // A second command on the page uses the key the first one gave: no other key is taken
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createUntag({ fixture.reference(key, Kind::Path, 0) }), &errorText), qPrintable(errorText));
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0) }, element, -1), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.model()->getNextParentTreeKey(), PDFInteger(8));
    QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 1 >> BDC " + H::A + " EMC"));
    QCOMPARE(H::parentTree(*fixture.model(), 7), QByteArray("- P"));

    // Undone to the beginning: the page has no key again
    while (fixture.session()->getUndoStack()->canUndo())
    {
        QVERIFY(fixture.session()->undo().has_value());
    }
    QCOMPARE(fixture.container(key)->getStructuralParentKey(), PDFInteger(-1));
    QVERIFY(fixture.model()->getAssignedKeys().empty());
    QCOMPARE(fixture.model()->getNextParentTreeKey(), PDFInteger(7));
}

void ContentStructureTest::keysSharedByTwoPages()
{
    using H = ContentStructureTestHelper;
    using Factory = PDFContentCommandFactory;

    // ISO 32000-2, 14.7.5.4: one key of the parent tree per page. Both pages carry /StructParents 0 (a page duplicated
    // by a tool); ParentTree[0] = [P], and P (/Pg page 0) lists the MCID 0 of the page 0. The page 1 has an MCID 0 of
    // its own, which the array cannot tell from that of the page 0.
    ContentStructureDocument document({ "/P << /MCID 0 >> BDC " + H::A + " EMC", "/P << /MCID 0 >> BDC " + H::B + " EMC " + H::C });
    const int d = document.addElement("Document");
    const int e = document.addElement("P", d, 0);
    document.addContent(e, 0, 0);
    document.setPageKey(1, 0);
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey first = fixture.load(0);
    const PDFContentContainerKey second = fixture.load(1);
    const ElementId paragraph = fixture.element(document.element(e));
    const PDFContentStructureModelPointer model = fixture.model();

    // The content of the key is not regular: neither page shows it as tagged, nothing of it can be split or tagged
    QVERIFY(!model->isContentRegular(0, 0));
    QVERIFY(fixture.tag(first, fixture.node(first, Kind::Path, 0)).kind == Tag::Kind::NotTagged);
    QVERIFY(fixture.tag(second, fixture.node(second, Kind::Path, 0)).kind == Tag::Kind::NotTagged);
    QCOMPARE(model->getIssues().size(), size_t(1));
    QCOMPARE(model->getIssues().front(), QStringLiteral("The key 0 of the parent tree of the structure is carried by more than one page. The content of those pages cannot be tagged and a part "
                                                        "of their tagged content cannot be separated from the rest; deleted content is removed only from the tags of its own page."));

    // A Delete of the last content of the sequence of the page 1 (the consequence the commands of stage E0 have:
    // the wrap goes with its content, nothing is refused) leaves the element of the page 0 whole
    QString errorText;
    QVERIFY2(fixture.execute(Factory::createDelete({ fixture.reference(second, Kind::Path, 0) }), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(second), H::tokens(H::C));
    QCOMPARE(H::children(*fixture.model(), paragraph), QByteArray("0"));
    QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("P"));
    QCOMPARE(fixture.written(first), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC"));

    // No content is attached to the key: TagContent on either page is refused, the model stays
    const PDFContentStructureModelPointer afterDelete = fixture.model();
    const QString sharedText = QStringLiteral("The key of the page in the parent tree of the tags is carried by another page of the document, so the content of the page cannot be tagged.");
    QVERIFY(!fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(second, Kind::Path, 0) }, QByteArray("Figure")), &errorText));
    QCOMPARE(errorText, sharedText);
    QVERIFY(!fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(second, Kind::Path, 0) }, paragraph, -1), &errorText));
    QCOMPARE(errorText, sharedText);
    QCOMPARE(fixture.model(), afterDelete);
    QCOMPARE(fixture.written(second), H::tokens(H::C));

    // The model edit itself: content of the page 1 (no /StructParents) attached to the key of the page 0 is refused;
    // to a key nobody carries it is attached
    ContentStructureDocument other({ "/P << /MCID 0 >> BDC " + H::A + " EMC", H::B });
    const int od = other.addElement("Document");
    const int oe = other.addElement("P", od, 0);
    other.addContent(oe, 0, 0);
    other.setPageKey(1, -1);
    const PDFDocument otherDocument = other.build();
    const PDFContentStructureModelPointer otherModel = PDFContentStructureModel::read(&otherDocument, nullptr);
    const ElementId otherElement = ContentStructureFixture::element(otherModel, other.element(oe));
    QVERIFY(!apply(otherModel, { H::createAttach(otherElement, other.page(1), 0, 1) }, &errorText));
    QCOMPARE(errorText, sharedText);
    QVERIFY(apply(otherModel, { H::createAttach(otherElement, other.page(1), 1, 0) }, &errorText));
}

void ContentStructureTest::keysSharedRemoveOwnItems()
{
    using H = ContentStructureTestHelper;
    using Factory = PDFContentCommandFactory;

    // R29-3: two pages carry /StructParents 0, each is tagged - E1 (/Pg page 0, /K 0) and E2 (/K 0 of the page 1);
    // ParentTree[0] = [E1] (the array of a key cannot name the elements of two pages, 14.7.5.4). The whole sequence of
    // the page 1 goes (Delete, Untag, MarkArtifact): E2 loses its content item, whose page is known to be the page 1 -
    // an integer child of an element with /Pg page 1, or a marked-content reference with /Pg page 1 (Table 357); E2
    // stays without its item of the page (the rule of RemoveSequence: the element stays). E1 and ParentTree[0] are not
    // changed: written, they are the objects of the document as they were.
    // R31-1: the page 1 paints the form Fm0 (/StructParents 5, ParentTree[5] = [E2]), whose sequence has the same MCID
    // 0; E2 lists it by << /Type /MCR /Stm Fm0 /MCID 0 >>, with /Pg page 1 or without (then the page of E2, when it has
    // one). Table 357, Stm: the sequence is of the page only when /Stm is absent - the reference names the content of
    // the form, which no command on the page removes: it stays, E2 is written with /K [<< /Type /MCR [/Pg page 1]
    // /Stm Fm0 /MCID 0 >>] (an element of the document keeps its array), ParentTree[5] is as it was.
    for (const bool isReference : { false, true })
    {
        for (const bool isFormPage : { false, true })
        {
            for (int command = 0; command < 3; ++command)
            {
                ContentStructureDocument document({ "/P << /MCID 0 >> BDC " + H::A + " EMC", "/P << /MCID 0 >> BDC " + H::B + " EMC " + H::C + " /Fm0 Do" });
                const PDFObject form = Documents::addStreamObject(document.builder(), { { "Type", PDFObject::createName("XObject") },
                                                                                       { "Subtype", PDFObject::createName("Form") },
                                                                                       { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) },
                                                                                       { "StructParents", PDFObject::createInteger(5) } },
                                                                  QByteArray("/Span << /MCID 0 >> BDC ") + H::A + " EMC");
                document.setPageResources(1, { { "XObject", Documents::createDictionaryObject({ { "Fm0", form } }) } });
                const int d = document.addElement("Document");
                const int e1 = document.addElement("P", d, 0);
                document.addContent(e1, 0, 0);
                const int e2 = document.addElement("P", d, isReference ? -1 : 1);
                document.addKid(e2, isReference ? Documents::createDictionaryObject({ { "Type", PDFObject::createName("MCR") }, { "Pg", document.pageObject(1) }, { "MCID", PDFObject::createInteger(0) } })
                                                : PDFObject::createInteger(0));
                Documents::DictionaryEntries formReference = { { "Type", PDFObject::createName("MCR") } };
                if (isFormPage)
                {
                    formReference.emplace_back("Pg", document.pageObject(1));
                }
                formReference.emplace_back("Stm", form);
                formReference.emplace_back("MCID", PDFObject::createInteger(0));
                document.addKid(e2, Documents::createDictionaryObject(formReference));
                document.setParentTreeEntry(5, Documents::createArrayObject({ document.elementObject(e2) }));
                document.setPageKey(1, 0);
                const PDFDocument original = document.build();

                ContentStructureFixture fixture(original);
                fixture.load(0);
                const PDFContentContainerKey second = fixture.load(1);
                const ElementId first = fixture.element(document.element(e1));
                const ElementId other = fixture.element(document.element(e2));
                const QByteArray formChild = isFormPage ? QByteArray("mcr(1,0)") : QByteArray("mcr(?,0)");
                QCOMPARE(H::children(*fixture.model(), other, { document.page(0), document.page(1) }), (isReference ? QByteArray("mcr(1,0) ") : QByteArray("0 ")) + formChild);
                QCOMPARE(H::parentTree(*fixture.model(), 5), QByteArray("P"));

                const std::vector<PDFContentNodeReference> path = { fixture.reference(second, Kind::Path, 0) };
                const PDFContentCommandPointer commands[] = { Factory::createDelete(path), PDFContentStructureCommands::createUntag(path),
                                                              PDFContentStructureCommands::createMarkArtifact(path, QByteArray(), QByteArray()) };
                QString errorText;
                QVERIFY2(fixture.execute(commands[command], &errorText), qPrintable(errorText));
                const QByteArray written[] = { H::tokens(H::C + " /Fm0 Do"), H::tokens(H::B + " " + H::C + " /Fm0 Do"), H::tokens("/Artifact BMC " + H::B + " EMC " + H::C + " /Fm0 Do") };
                QCOMPARE(fixture.written(second), written[command]);

                const PDFContentStructureModelPointer model = fixture.model();
                QCOMPARE(H::children(*model, other, { document.page(0), document.page(1) }), formChild);
                QVERIFY(model->getElement(other)->children.front().stream == form.getReference());
                QVERIFY(!model->getElement(other)->isRemoved);
                QCOMPARE(H::children(*model, first), QByteArray("0"));
                QCOMPARE(H::parentTree(*model, 0), QByteArray("P"));
                QCOMPARE(H::parentTree(*model, 5), QByteArray("P"));
                QVERIFY(!model->getElement(first)->isModified);

                const PDFDocumentPointer result = fixture.writeDocument();
                QVERIFY(result);
                QVERIFY(*H::dictionary(*result, document.element(e1)) == *H::dictionary(original, document.element(e1)));
                QVERIFY(H::parentTreeValue(*result, 0) == H::parentTreeValue(original, 0));
                QVERIFY(H::parentTreeValue(*result, 5) == H::parentTreeValue(original, 5));
                const PDFObject kids = result->getObject(H::dictionary(*result, document.element(e2))->get("K"));
                QVERIFY(kids.isArray() && kids.getArray()->getCount() == 1);
                QVERIFY(result->getObject(kids.getArray()->getItem(0)) == Documents::createDictionaryObject(formReference));
            }
        }
    }
}

void ContentStructureTest::keysLeftoverInUntaggedDocument()
{
    using H = ContentStructureTestHelper;

    // A document without /StructTreeRoot, whose page 0 kept /StructParents 3 and its BDC operators (a tool removed the
    // tags). The first tagging on the page 1 must not take the key 3 (14.7.5.4: one key per page; Table 354: the next
    // key is greater than any key in use): the page 1 gets the key 4, the next key is 5, ParentTree = { 4: [P] }.
    ContentStructureDocument document({ "/P << /MCID 0 >> BDC " + H::A + " EMC", H::B });
    document.setPageKey(0, 3);
    document.setPageKey(1, -1);
    document.setWithoutRoot();
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey first = fixture.load(0);
    const PDFContentContainerKey second = fixture.load(1);
    QVERIFY(fixture.model()->isEmpty());
    QCOMPARE(fixture.model()->getNextParentTreeKey(), PDFInteger(4));

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(second, Kind::Path, 0) }, QByteArray("P")), &errorText), qPrintable(errorText));
    const PDFContentStructureModelPointer model = fixture.model();
    QCOMPARE(fixture.container(second)->getStructuralParentKey(), PDFInteger(4));
    QCOMPARE(model->getNextParentTreeKey(), PDFInteger(5));
    QCOMPARE(H::parentTree(*model, 4), QByteArray("P"));
    QCOMPARE(H::parentTree(*model, 3), QByteArray("<none>"));
    QCOMPARE(model->getParentTree().size(), size_t(1));

    // The leftover sequence of the page 0 is no content of the new element
    const Tag tag = fixture.tag(first, fixture.node(first, Kind::Path, 0));
    QVERIFY(tag.kind == Tag::Kind::NotTagged && tag.isOrphan);

    // Written: the page 1 /StructParents 4, the root /ParentTreeNextKey 5
    const PDFDocumentPointer written = fixture.writeDocument();
    QVERIFY(written);
    const PDFDictionary* rootDictionary = H::root(*written);
    QVERIFY(rootDictionary);
    QCOMPARE(written->getObject(rootDictionary->get("ParentTreeNextKey")).getInteger(), PDFInteger(5));
    QCOMPARE(H::dictionary(*written, document.page(1))->get("StructParents").getInteger(), PDFInteger(4));
    QCOMPARE(H::dictionary(*written, document.page(0))->get("StructParents").getInteger(), PDFInteger(3));
}

void ContentStructureTest::keysOfAnnotations()
{
    using H = ContentStructureTestHelper;

    // Table 359: an annotation carries /StructParent - a key of the parent tree. The tagged document has the next key
    // 1 by its tree; the annotation of the page 0 carries /StructParent 1 without an entry of the tree (equal to the
    // next key). The page 1 without /StructParents gets the key 2 (not 1), the next key is 3.
    ContentStructureDocument document({ "/P << /MCID 0 >> BDC " + H::A + " EMC", H::B });
    const int d = document.addElement("Document");
    const int e = document.addElement("P", d, 0);
    document.addContent(e, 0, 0);
    document.setPageKey(1, -1);
    document.setNextKey(1);
    const PDFObject annotation = Documents::addObject(document.builder(), Documents::createDictionaryObject({ { "Type", PDFObject::createName("Annot") },
                                                                                                                { "Subtype", PDFObject::createName("Square") },
                                                                                                                { "Rect", Documents::createArrayObject({ PDFObject::createInteger(0), PDFObject::createInteger(0), PDFObject::createInteger(5), PDFObject::createInteger(5) }) },
                                                                                                                { "StructParent", PDFObject::createInteger(1) } }));
    document.setPageEntries(0, { { "Annots", Documents::createArrayObject({ annotation }) } });
    ContentStructureFixture fixture(document.build());
    fixture.load(0);
    const PDFContentContainerKey second = fixture.load(1);
    QCOMPARE(fixture.model()->getNextParentTreeKey(), PDFInteger(2));

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(second, Kind::Path, 0) }, QByteArray("Figure")), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.container(second)->getStructuralParentKey(), PDFInteger(2));
    QCOMPARE(fixture.model()->getNextParentTreeKey(), PDFInteger(3));
    QCOMPARE(H::parentTree(*fixture.model(), 2), QByteArray("Figure"));
    QCOMPARE(H::parentTree(*fixture.model(), 1), QByteArray("<none>"));
}

void ContentStructureTest::tagRetagWhole()
{
    using H = ContentStructureTestHelper;

    // The whole sequence of the MCID 3 of P to a new H2: the content item moves to the new element WITHOUT a new
    // MCID, the tag of the BDC operator becomes /H2; P has no child any more and stays
    ContentStructureParagraph paragraph({ "/P << /MCID 3 >> BDC " + H::A + " EMC" }, { 3 });
    ContentStructureFixture fixture(paragraph.document.build());
    const PDFContentContainerKey key = fixture.load();
    const ElementId d = fixture.element(paragraph.document.element(paragraph.D));
    const ElementId e = fixture.element(paragraph.document.element(paragraph.E));
    QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("- - - P"));

    const PDFContentCommandPointer command = PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0) }, QByteArray("H2"));
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));

    QCOMPARE(fixture.written(key), H::tokens("/H2 << /MCID 3 >> BDC " + H::A + " EMC"));
    const PDFContentStructureModelPointer model = fixture.model();
    QCOMPARE(H::children(*model, e), QByteArray(""));
    QVERIFY(!model->getElement(e)->isRemoved);
    QCOMPARE(H::children(*model, d), QByteArray("P H2"));
    QCOMPARE(H::children(*model, PDFContentStructureCommands::getAddedTag(command)), QByteArray("3"));
    QCOMPARE(H::parentTree(*model, 0), QByteArray("- - - H2"));

    // The sequence named itself is the same run
    ContentStructureFixture named(paragraph.document.build());
    const PDFContentContainerKey namedKey = named.load();
    QVERIFY2(named.execute(PDFContentStructureCommands::createTagContent({ named.reference(namedKey, Kind::MarkedContent, 0) }, QByteArray("H2")), &errorText), qPrintable(errorText));
    QCOMPARE(named.written(namedKey), H::tokens("/H2 << /MCID 3 >> BDC " + H::A + " EMC"));
    QCOMPARE(H::children(*named.model(), named.element(paragraph.document.element(paragraph.D))), QByteArray("P H2"));
}

void ContentStructureTest::tagEdgeOfSequence()
{
    using H = ContentStructureTestHelper;
    ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " " + H::B + " EMC" });

    // The last node of a sequence of two leaves it and gets its own sequence; the old one keeps its MCID
    {
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        QString errorText;
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 1) }, QByteArray("H1")), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC /H1 << /MCID 1 >> BDC " + H::B + " EMC"));
        QCOMPARE(H::children(*fixture.model(), fixture.element(paragraph.document.element(paragraph.D))), QByteArray("P H1"));
        QCOMPARE(H::children(*fixture.model(), fixture.element(paragraph.document.element(paragraph.E))), QByteArray("0"));
        QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("P H1"));
    }

    // The first node: its sequence stands before the old one, and so does its element
    {
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        QString errorText;
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0) }, QByteArray("H1")), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/H1 << /MCID 1 >> BDC " + H::A + " EMC /P << /MCID 0 >> BDC " + H::B + " EMC"));
        QCOMPARE(H::children(*fixture.model(), fixture.element(paragraph.document.element(paragraph.D))), QByteArray("H1 P"));
    }
}

void ContentStructureTest::tagMiddleOfSequence()
{
    using H = ContentStructureTestHelper;

    // A B C in the MCID 0 of P, B tagged as H1: the old sequence ends before B, the rest behind B gets a new MCID
    // attached to P right after the original child (SplitSequence), B gets its own. The new element goes INSIDE P
    // between the two content items (the decision of the coordinator for R28-4): /K of P = [0, H1, 2], so the
    // depth-first order (14.8.2.5.1) reads A, B, C - the order on the page
    ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " " + H::B + " " + H::C + " EMC" });
    ContentStructureFixture fixture(paragraph.document.build());
    const PDFContentContainerKey key = fixture.load();

    const PDFContentCommandPointer command = PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 1) }, QByteArray("H1"));
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));

    QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC /H1 << /MCID 1 >> BDC " + H::B + " EMC /P << /MCID 2 >> BDC " + H::C + " EMC"));
    const PDFContentStructureModelPointer model = fixture.model();
    const ElementId e = fixture.element(paragraph.document.element(paragraph.E));
    const ElementId added = PDFContentStructureCommands::getAddedTag(command);
    QCOMPARE(H::children(*model, e), QByteArray("0 H1 2"));
    QCOMPARE(H::children(*model, added), QByteArray("1"));
    QCOMPARE(model->getElement(added)->parent, e);
    QCOMPARE(H::parentTree(*model, 0), QByteArray("P H1 P"));
    QCOMPARE(H::children(*model, fixture.element(paragraph.document.element(paragraph.D))), QByteArray("P"));
    QVERIFY(model->isContentRegular(0, 0) && model->isContentRegular(0, 1) && model->isContentRegular(0, 2));
    QCOMPARE(model->getReadingOrder(0), (std::vector<PDFInteger>{ 0, 1, 2 }));

    // The numbers of the reading order (contract 7): P (MCIDs 0, 2) is 1, H1 is 2
    const PDFContentTaggedPagePointer page = PDFContentTagging::classify(fixture.container(key), model, nullptr);
    QCOMPARE(page->items.size(), size_t(2));
    QCOMPARE(page->items[0].element, e);
    QCOMPARE(page->items[0].mcids, (std::vector<PDFInteger>{ 0, 2 }));
    QCOMPARE(page->items[1].element, added);

    // At the beginning or at the end of the sequence the new element stays a sibling of P (rule (1))
    for (const size_t index : { size_t(0), size_t(2) })
    {
        ContentStructureParagraph edge({ "/P << /MCID 0 >> BDC " + H::A + " " + H::B + " " + H::C + " EMC" });
        ContentStructureFixture edgeFixture(edge.document.build());
        const PDFContentContainerKey edgeKey = edgeFixture.load();
        QVERIFY2(edgeFixture.execute(PDFContentStructureCommands::createTagContent({ edgeFixture.reference(edgeKey, Kind::Path, index) }, QByteArray("H1")), &errorText), qPrintable(errorText));
        QCOMPARE(H::children(*edgeFixture.model(), edgeFixture.element(edge.document.element(edge.D))), index == 0 ? QByteArray("H1 P") : QByteArray("P H1"));
    }
}

void ContentStructureTest::tagInsideLayer()
{
    using H = ContentStructureTestHelper;

    // 8.11.3.2: "the optional content markers should be nested inside the other marked-content" - the sequence
    // goes OUTSIDE of the marked content of the layer, whose whole content is tagged
    ContentStructureDocument document({ "/OC /MC0 BDC " + H::A + " EMC" });
    document.addElement("Document");
    const PDFObject layer = Documents::addObject(document.builder(), Documents::createDictionaryObject({ { "Type", PDFObject::createName("OCG") }, { "Name", PDFObject::createString("Layer") } }));
    document.setPageResources(0, { { "Properties", Documents::createDictionaryObject({ { "MC0", layer } }) } });
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0) }, QByteArray("P")), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC /OC /MC0 BDC " + H::A + " EMC EMC"));
}

void ContentStructureTest::tagPartOfLayer()
{
    using H = ContentStructureTestHelper;
    ContentStructureDocument document({ "/OC /MC0 BDC " + H::A + " " + H::B + " EMC" });
    document.addElement("Document");
    const PDFObject layer = Documents::addObject(document.builder(), Documents::createDictionaryObject({ { "Type", PDFObject::createName("OCG") }, { "Name", PDFObject::createString("Layer") } }));
    document.setPageResources(0, { { "Properties", Documents::createDictionaryObject({ { "MC0", layer } }) } });

    // A part of the marked content of a layer: the wrapper is split, the sequence stands between the parts with
    // its own wrapper of the layer inside
    {
        ContentStructureFixture fixture(document.build());
        const PDFContentContainerKey key = fixture.load();
        QString errorText;
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 1) }, QByteArray("P")), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/OC /MC0 BDC " + H::A + " EMC /P << /MCID 0 >> BDC /OC /MC0 BDC " + H::B + " EMC EMC"));
    }
    {
        ContentStructureFixture fixture(document.build());
        const PDFContentContainerKey key = fixture.load();
        QString errorText;
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0) }, QByteArray("P")), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC /OC /MC0 BDC " + H::A + " EMC EMC /OC /MC0 BDC " + H::B + " EMC"));
    }
}

void ContentStructureTest::tagRefused()
{
    using H = ContentStructureTestHelper;

    // Each refusal: the text of the contract, the content and the model as they were, nothing on the undo stack
    struct Refusal
    {
        static void check(ContentStructureFixture& fixture, const PDFContentContainerKey& key, const PDFContentCommandPointer& command, const QString& expectedText)
        {
            const QByteArray content = fixture.written(key);
            const PDFContentStructureModelPointer model = fixture.model();
            const size_t steps = fixture.session()->getUndoStack()->getCount();

            QString errorText;
            QVERIFY(command);
            QVERIFY(!fixture.execute(command, &errorText));
            QCOMPARE(errorText, expectedText);
            QVERIFY(!command->isRefusedAsUnchanged());
            QCOMPARE(fixture.written(key), content);
            QCOMPARE(fixture.model(), model);
            QCOMPARE(fixture.session()->getUndoStack()->getCount(), steps);
        }
    };

    // tagPartOfSpanRefused: a part of a marked content with a property list, which is no layer
    {
        ContentStructureDocument document({ "/Span << /ActualText (x) >> BDC " + H::A + " " + H::B + " EMC" });
        document.addElement("Document");
        ContentStructureFixture fixture(document.build());
        const PDFContentContainerKey key = fixture.load();
        Refusal::check(fixture, key, PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 1) }, QByteArray("P")),
                       QStringLiteral("The object is a part of a marked text (Span); tag the whole marked text."));

        // The whole of it is tagged from outside
        QString errorText;
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0), fixture.reference(key, Kind::Path, 1) }, QByteArray("P")), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC /Span << /ActualText (x) >> BDC " + H::A + " " + H::B + " EMC EMC"));
    }

    // The same with a hostile tag of the document (FX39): /Sp#07nnn... - "Sp", the control character U+0007 (7.3.5: #07
    // is the byte 7 of the name) and 60 times "n"; the error quotes it without the control character and cut to 32
    // characters, the last one "…" (PDFContentJson::quoteForMessage): "Sp", 29 times "n", "…"
    {
        ContentStructureDocument document({ "/Sp#07" + QByteArray(60, 'n') + " << /ActualText (x) >> BDC " + H::A + " " + H::B + " EMC" });
        document.addElement("Document");
        ContentStructureFixture fixture(document.build());
        const PDFContentContainerKey key = fixture.load();
        Refusal::check(fixture, key, PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 1) }, QByteArray("P")),
                       QStringLiteral("The object is a part of a marked text (Sp%1%2); tag the whole marked text.").arg(QString(29, QLatin1Char('n'))).arg(QChar(0x2026)));
    }

    // tagInsideGroupOfSequenceRefused: sequence > q ... Q > node
    {
        ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC q " + H::A + " " + H::B + " Q EMC" });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        Refusal::check(fixture, key, PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0) }, QByteArray("H1")),
                       QStringLiteral("The object is inside of a group, which is a part of tagged content; tag the whole group."));
    }

    // tagGroupWithSequencesRefused: 14.7.5.1.1 - structural sequences do not nest
    {
        ContentStructureParagraph paragraph({ "q /P << /MCID 0 >> BDC " + H::A + " EMC Q" });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        Refusal::check(fixture, key, PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Group, 0) }, QByteArray("H1")),
                       QStringLiteral("The selection contains tagged content; select the tagged objects themselves."));
    }

    // tagTextShowRefused
    {
        ContentStructureDocument document({ QByteArray("BT /F1 12 Tf (a) Tj ET") });
        document.addElement("Document");
        ContentStructureFixture fixture(document.build());
        const PDFContentContainerKey key = fixture.load();
        Refusal::check(fixture, key, PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::TextShow, 0) }, QByteArray("P")),
                       QStringLiteral("Only a whole text object can be tagged."));

        // The same refusal of Untag and of MarkArtifact does not speak about tagging
        Refusal::check(fixture, key, PDFContentStructureCommands::createUntag({ fixture.reference(key, Kind::TextShow, 0) }),
                       QStringLiteral("Only a whole text object can be untagged or marked as an artifact."));
        Refusal::check(fixture, key, PDFContentStructureCommands::createMarkArtifact({ fixture.reference(key, Kind::TextShow, 0) }, QByteArray(), QByteArray()),
                       QStringLiteral("Only a whole text object can be untagged or marked as an artifact."));

        // The whole text object is tagged
        QString errorText;
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::TextObject, 0) }, QByteArray("P")), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC BT /F1 12 Tf (a) Tj ET EMC"));
    }

    // tagFormContentRefused, tagTaggedFormUseRefused: the content of a form; the use of a form with /StructParents
    {
        const PDFDocument document = Documents::createDocumentFromObjects([](PDFDocumentBuilder* builder) { return Documents::addStreamObject(builder, Documents::DictionaryEntries(), QByteArray("/Fm1 Do /Fm2 Do /Fm3 Do")); },
                                                                          [](PDFDocumentBuilder* builder)
        {
            const PDFObject plain = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Form") },
                                                                          { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) } }, QByteArray("0 0 1 1 re f"));
            const PDFObject tagged = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Form") },
                                                                           { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) }, { "StructParents", PDFObject::createInteger(3) } }, QByteArray("0 0 1 1 re f"));
            // Table 359: /StructParent - the XObject is a content item as a whole (an object reference of the tags)
            const PDFObject referenced = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Form") },
                                                                               { "BBox", Documents::createIntegerArrayObject({ 0, 0, 10, 10 }) }, { "StructParent", PDFObject::createInteger(4) } }, QByteArray("0 0 1 1 re f"));
            PDFDictionaryBuilder resources;
            resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Fm1", plain }, { "Fm2", tagged }, { "Fm3", referenced } }));
            return resources;
        });

        ContentStructureFixture fixture(document);
        const PDFContentContainerKey key = fixture.load();
        const PDFContentContainerKey formKey = PDFContentContainerKey::createForm(fixture.container(key)->getNode(fixture.node(key, Kind::FormUse, 0))->getData().xobject);
        QVERIFY(fixture.loadContainer(formKey));

        Refusal::check(fixture, formKey, PDFContentStructureCommands::createTagContent({ fixture.reference(formKey, Kind::Path, 0) }, QByteArray("P")),
                       QStringLiteral("Content inside of a form or a pattern cannot be tagged."));
        Refusal::check(fixture, formKey, PDFContentStructureCommands::createUntag({ fixture.reference(formKey, Kind::Path, 0) }),
                       QStringLiteral("Content inside of a form or a pattern cannot be untagged or marked as an artifact."));
        Refusal::check(fixture, key, PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::FormUse, 1) }, QByteArray("Figure")),
                       QStringLiteral("The form is tagged by its own content; it cannot be tagged as a whole."));
        Refusal::check(fixture, key, PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::FormUse, 2) }, QByteArray("Figure")),
                       QStringLiteral("The object is tagged already by a reference from the tags of the document; it cannot be tagged again."));
        Refusal::check(fixture, key, PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::FormUse, 0), fixture.reference(formKey, Kind::Path, 0) }, QByteArray("P")),
                       QStringLiteral("The objects must be on one page."));

        // The use of a form without its own tags is an object as any other
        QString errorText;
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::FormUse, 0) }, QByteArray("Figure")), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/Figure << /MCID 0 >> BDC /Fm1 Do EMC /Fm2 Do /Fm3 Do"));
    }

    // tagRootRefused, tagRemovedElementRefused, tagBadTypeRefused; a clipping path alone
    {
        ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " EMC " + H::B + " 0 0 1 1 re W n" });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        const ElementId e = fixture.element(paragraph.document.element(paragraph.E));
        const PDFContentNodeReference path = fixture.reference(key, Kind::Path, 1);

        Refusal::check(fixture, key, PDFContentStructureCommands::createTagContent({ path }, ElementId(0), -1), QStringLiteral("Content cannot be placed directly under the root of the tags."));
        Refusal::check(fixture, key, PDFContentStructureCommands::createTagContent({ path }, ElementId(99), -1), QStringLiteral("The tag does not exist."));
        for (const QByteArray& type : { QByteArray("A B"), QByteArray(), QByteArray("A/B"), QByteArray(128, 'A') })
        {
            Refusal::check(fixture, key, PDFContentStructureCommands::createTagContent({ path }, type), QStringLiteral("The type of the tag is not a valid name."));
        }
        Refusal::check(fixture, key, PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 2) }, QByteArray("P")),
                       QStringLiteral("A clipping path, a change of the graphics state and content the editor does not understand cannot be tagged alone."));
        Refusal::check(fixture, key, PDFContentStructureCommands::createMarkArtifact({ fixture.reference(key, Kind::Path, 2) }, QByteArray(), QByteArray()),
                       QStringLiteral("A clipping path, a change of the graphics state and content the editor does not understand cannot be untagged or marked as an artifact alone."));
        Refusal::check(fixture, key, PDFContentStructureCommands::createTagContent({ path, path }, QByteArray("P")), QStringLiteral("The change names an object twice."));
        QVERIFY(!PDFContentStructureCommands::createTagContent({ }, QByteArray("P")));

        QString errorText;
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createDeleteTag({ e }, Change::Removal::DetachContent), &errorText), qPrintable(errorText));
        Refusal::check(fixture, key, PDFContentStructureCommands::createTagContent({ path }, e, -1), QStringLiteral("The tag does not exist."));
    }
}

void ContentStructureTest::tagArtifact()
{
    using H = ContentStructureTestHelper;

    // An artifact, which becomes tagged: the Artifact marked content is replaced by the sequence
    ContentStructureDocument document({ "/Artifact << /Type /Layout >> BDC " + H::A + " EMC /Artifact BMC " + H::B + " " + H::C + " EMC" });
    document.addElement("Document");
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0) }, QByteArray("P")), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC /Artifact BMC " + H::B + " " + H::C + " EMC"));

    // A part of an artifact leaves it
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 2) }, QByteArray("H1")), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC /Artifact BMC " + H::B + " EMC /H1 << /MCID 1 >> BDC " + H::C + " EMC"));
    QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("P H1"));
}

void ContentStructureTest::tagArtifactInsideSequence()
{
    using H = ContentStructureTestHelper;

    // A whole artifact inside of a tagged sequence (a line number inside of a paragraph, contract 7) tagged as H1: it
    // leaves the sequence first, exactly as a run of plain content does (14.7.5.1.1: no sequence of a content item
    // nested in another one). The artifact is in the middle: the sequence is split (the run takes the MCID 1 first, the
    // rest gets 2), the new element goes inside P between the two parts (rule (0)). The same, whether the path inside
    // of the artifact or the artifact itself is selected.
    for (const Kind kind : { Kind::Path, Kind::MarkedContent })
    {
        ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " /Artifact BMC " + H::B + " EMC " + H::C + " EMC" });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        const PDFContentCommandPointer command = PDFContentStructureCommands::createTagContent({ fixture.reference(key, kind, 1) }, QByteArray("H1"));
        QString errorText;
        QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC /H1 << /MCID 1 >> BDC " + H::B + " EMC /P << /MCID 2 >> BDC " + H::C + " EMC"));
        const ElementId e = fixture.element(paragraph.document.element(paragraph.E));
        QCOMPARE(H::children(*fixture.model(), e), QByteArray("0 H1 2"));
        QCOMPARE(H::children(*fixture.model(), PDFContentStructureCommands::getAddedTag(command)), QByteArray("1"));
        QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("P H1 P"));
    }

    // The artifact is all the content of the sequence: the sequence is retagged as a whole (it keeps its MCID 0, the
    // content item goes to the new element), the artifact is released into it - its replacement text stays with its
    // content in a /Span (14.9.4; the Span is no structure sequence)
    for (const Kind kind : { Kind::Path, Kind::MarkedContent })
    {
        ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC /Artifact << /ActualText (7) >> BDC " + H::B + " EMC EMC" });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        const PDFContentCommandPointer command = PDFContentStructureCommands::createTagContent({ fixture.reference(key, kind, kind == Kind::Path ? 0 : 1) }, QByteArray("H1"));
        QString errorText;
        QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/H1 << /MCID 0 >> BDC /Span << /ActualText (7) >> BDC " + H::B + " EMC EMC"));
        QCOMPARE(H::children(*fixture.model(), fixture.element(paragraph.document.element(paragraph.E))), QByteArray());
        QCOMPARE(H::children(*fixture.model(), PDFContentStructureCommands::getAddedTag(command)), QByteArray("0"));
        QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("H1"));
    }

    // Tagged into the element of the sequence it stands in: its content is content of that sequence then
    {
        ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " /Artifact BMC " + H::B + " EMC " + H::C + " EMC" });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        const ElementId e = fixture.element(paragraph.document.element(paragraph.E));
        QString errorText;
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 1) }, e, -1), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " " + H::B + " " + H::C + " EMC"));
        QCOMPARE(H::children(*fixture.model(), e), QByteArray("0"));
    }
}

void ContentStructureTest::artifactInsideGroupOfSequence()
{
    using H = ContentStructureTestHelper;

    // R29-1: a line number inside of a paragraph, standing in a group (q ... Q), in a text object (BT ... ET; a marked
    // content inside of BT is a child of the text object) or in a marked text (a /Span with /ActualText, 14.9.4; no
    // layer, so it cannot be split as a layer wrapper is). The artifact cannot leave the sequence: MarkArtifact (the
    // type change of the card Artifact) and Untag change it where it stands, the model stays (an artifact has no
    // content item, 14.8.2.2.2). TagContent into a new element or into another element (Document) would put a
    // sequence into the sequence (14.7.5.1.1) and is refused with a text, which names the obstacle by its kind (R31-2),
    // and says what the user can do - which works: untag the artifact, then tag the whole group, text object or
    // marked text. R31-3 (changed from the refusal FX33 asserted): TagContent into the element of the paragraph itself
    // (a drop of the line number onto the row of its own paragraph) nests nothing - the artifact is released where it
    // stands, its content becomes content of the paragraph, as without the obstacle (tagArtifactInsideSequence); the
    // model stays (the content item is the MCID 0 of the paragraph). Table 363: /Subtype only of the type Pagination,
    // so /LineNum goes with /Type /Layout. A text show cannot be selected alone (only a whole text object is tagged),
    // so in the text object only the artifact itself is selected.
    struct Case
    {
        QByteArray around;          ///< The content around the artifact (before, after)
        QByteArray aroundEnd;
        QByteArray inner;           ///< The content of the artifact
        bool isPathSelected;        ///< The path inside of the artifact is selected too (besides the artifact)
        size_t artifactIndex;       ///< The index of the artifact among the marked contents
        Kind wholeKind;             ///< The group, the text object or the marked text, tagged after the untagging
        size_t wholeIndex;
        QString refusal;
    };
    const QList<Case> cases = { { "q ", " Q", H::B, true, 1, Kind::Group, 0,
                                  QStringLiteral("The artifact is inside of a group, which is a part of tagged content; untag the artifact, then tag the whole group.") },
                                { "BT /F1 12 Tf ", " ET", "(12) Tj", false, 1, Kind::TextObject, 0,
                                  QStringLiteral("The artifact is inside of a text object, which is a part of tagged content; untag the artifact, then tag the whole text object.") },
                                { "/Span << /ActualText (7) >> BDC ", " EMC", H::B, true, 2, Kind::MarkedContent, 1,
                                  QStringLiteral("The artifact is inside of a marked text (Span), which is a part of tagged content; untag the artifact, then tag the whole marked text.") } };

    for (const Case& item : cases)
    {
        const QByteArray content = "/P << /MCID 0 >> BDC " + H::A + " " + item.around + "/Artifact << /Type /Pagination /Subtype /LineNum >> BDC " + item.inner + " EMC" + item.aroundEnd + " " + H::C + " EMC";
        for (const Kind selected : { Kind::Path, Kind::MarkedContent })
        {
            if (selected == Kind::Path && !item.isPathSelected)
            {
                continue;
            }

            const size_t index = selected == Kind::Path ? 1 : item.artifactIndex;
            ContentStructureParagraph paragraph({ content });
            ContentStructureFixture fixture(paragraph.document.build());
            const PDFContentContainerKey key = fixture.load();
            const ElementId e = fixture.element(paragraph.document.element(paragraph.E));
            const ElementId d = fixture.element(paragraph.document.element(paragraph.D));
            const QByteArray before = fixture.written(key);

            // TagContent into a new element and into another element: refused, nothing changed
            QString errorText;
            QVERIFY(!fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, selected, index) }, QByteArray("H1")), &errorText));
            QCOMPARE(errorText, item.refusal);
            QVERIFY(!fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, selected, index) }, d, -1), &errorText));
            QCOMPARE(errorText, item.refusal);
            QCOMPARE(fixture.written(key), before);

            // TagContent into the element of the paragraph: the artifact is released where it stands (Table 363: no
            // replacement text in its property list, so its marked content is dissolved); Undo gives it back
            QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, selected, index) }, e, -1), &errorText), qPrintable(errorText));
            QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " " + item.around + item.inner + item.aroundEnd + " " + H::C + " EMC"));
            QCOMPARE(H::children(*fixture.model(), e), QByteArray("0"));
            QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("P"));
            QVERIFY(fixture.session()->undo().has_value());
            QCOMPARE(fixture.written(key), before);

            // MarkArtifact of the type Layout: changed where it stands
            QVERIFY2(fixture.execute(PDFContentStructureCommands::createMarkArtifact({ fixture.reference(key, selected, index) }, QByteArray("Layout"), QByteArray()), &errorText), qPrintable(errorText));
            QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " " + item.around + "/Artifact << /Type /Layout >> BDC " + item.inner + " EMC" + item.aroundEnd + " " + H::C + " EMC"));
            QCOMPARE(H::children(*fixture.model(), e), QByteArray("0"));
            QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("P"));

            // Untag: the artifact is dissolved where it stands, its content is content of the paragraph
            QVERIFY2(fixture.execute(PDFContentStructureCommands::createUntag({ fixture.reference(key, selected, index) }), &errorText), qPrintable(errorText));
            QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " " + item.around + item.inner + item.aroundEnd + " " + H::C + " EMC"));
            QCOMPARE(H::children(*fixture.model(), e), QByteArray("0"));

            // What the refusal says: the whole group, text object or marked text is tagged now (the middle of P:
            // split, the new element inside P between the two parts, rule (0) of contract 2)
            const PDFContentCommandPointer command = PDFContentStructureCommands::createTagContent({ fixture.reference(key, item.wholeKind, item.wholeIndex) }, QByteArray("H1"));
            QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
            QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC /H1 << /MCID 1 >> BDC " + item.around + item.inner + item.aroundEnd + " EMC /P << /MCID 2 >> BDC " + H::C + " EMC"));
            QCOMPARE(H::children(*fixture.model(), e), QByteArray("0 H1 2"));
            QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("P H1 P"));
        }
    }
}

void ContentStructureTest::tagArtifactFillingLayer()
{
    using H = ContentStructureTestHelper;

    // R29-2: the artifact is all the content of the marked content of a layer inside of a paragraph. Tagged as H1, it
    // leaves the paragraph (R28-1) - the layer wrapper is taken whole, as the climb of a run takes a layer wrapper,
    // whose content is all selected; no copy of it, no wrapper without content left behind. The artifact becomes the
    // sequence where it stands (in the wrapper), its element goes inside P between the two parts (rule (0)).
    ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " /OC /MC0 BDC /Artifact BMC " + H::B + " EMC EMC " + H::C + " EMC" });
    const PDFObject layer = Documents::addObject(paragraph.document.builder(), Documents::createDictionaryObject({ { "Type", PDFObject::createName("OCG") }, { "Name", PDFObject::createString("Layer") } }));
    paragraph.document.setPageResources(0, { { "Properties", Documents::createDictionaryObject({ { "MC0", layer } }) } });
    const PDFDocument document = paragraph.document.build();

    for (const Kind selected : { Kind::Path, Kind::MarkedContent })
    {
        ContentStructureFixture fixture(document);
        const PDFContentContainerKey key = fixture.load();
        const PDFContentCommandPointer command = PDFContentStructureCommands::createTagContent({ fixture.reference(key, selected, selected == Kind::Path ? 1 : 2) }, QByteArray("H1"));
        QString errorText;
        QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC /OC /MC0 BDC /H1 << /MCID 1 >> BDC " + H::B + " EMC EMC /P << /MCID 2 >> BDC " + H::C + " EMC"));
        QCOMPARE(countEmptyMarkedContent(fixture.container(key)->getRoot().get()), 0);
        const ElementId e = fixture.element(paragraph.document.element(paragraph.E));
        QCOMPARE(H::children(*fixture.model(), e), QByteArray("0 H1 2"));
        QCOMPARE(H::children(*fixture.model(), PDFContentStructureCommands::getAddedTag(command)), QByteArray("1"));
        QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("P H1 P"));
    }
}

void ContentStructureTest::nestingAfterEveryCommand()
{
    // R28-1: after any command of this stage the content holds no structure sequence inside of a structure sequence,
    // no artifact inside of tagged content and no tagged content inside of an artifact (14.7.5.1.1, 14.8.2.2.1). Every
    // command over a selection at the start, in the middle and at the end of a sequence, of an artifact and of
    // content, which is not tagged; and over an artifact standing inside of a sequence (at its middle, its start, its
    // end, all of it - the path inside of it and the artifact itself).
    auto path = [](int index) { return QByteArray::number(2 * index) + " 0 1 1 re f"; };
    auto createCommand = [](int kind, std::vector<PDFContentNodeReference> nodes, ElementId element) -> PDFContentCommandPointer
    {
        switch (kind)
        {
            case 0:
                return PDFContentStructureCommands::createTagContent(std::move(nodes), QByteArray("H1"));
            case 1:
                return PDFContentStructureCommands::createTagContent(std::move(nodes), element, -1);
            case 2:
                return PDFContentStructureCommands::createUntag(std::move(nodes));
            case 3:
                return PDFContentStructureCommands::createMarkArtifact(std::move(nodes), QByteArray(), QByteArray());
            default:
                return PDFContentStructureCommands::createMarkArtifact(std::move(nodes), QByteArray("Layout"), QByteArray());
        }
    };

    // Content without nesting: a sequence, an artifact, content not tagged - three paths each
    const QByteArray clean = "/P << /MCID 0 >> BDC " + path(0) + " " + path(1) + " " + path(2) + " EMC /Artifact BMC " + path(3) + " " + path(4) + " " + path(5) + " EMC " +
                             path(6) + " " + path(7) + " " + path(8);
    for (size_t index = 0; index < 9; ++index)
    {
        for (int kind = 0; kind < 5; ++kind)
        {
            ContentStructureParagraph paragraph({ clean });
            ContentStructureFixture fixture(paragraph.document.build());
            const PDFContentContainerKey key = fixture.load();
            const PDFContentCommandPointer command = createCommand(kind, { fixture.reference(key, Kind::Path, index) }, fixture.element(paragraph.document.element(paragraph.E)));
            QString errorText;
            const bool isExecuted = fixture.execute(command, &errorText);
            QVERIFY2(isExecuted || command->isRefusedAsUnchanged(), qPrintable(QStringLiteral("path %1, command %2: %3").arg(index).arg(kind).arg(errorText)));
            QVERIFY2(!hasNestedDecidingContent(*fixture.container(key)), qPrintable(QStringLiteral("path %1, command %2: %3").arg(index).arg(kind).arg(QString::fromLatin1(fixture.written(key)))));
            QVERIFY2(countEmptyMarkedContent(fixture.container(key)->getRoot().get()) == 0, qPrintable(QStringLiteral("path %1, command %2: %3").arg(index).arg(kind).arg(QString::fromLatin1(fixture.written(key)))));
        }
    }

    // An artifact inside of a sequence: every command changes something and leaves no nesting
    const QList<QByteArray> nested = { "/P << /MCID 0 >> BDC " + path(0) + " /Artifact BMC " + path(1) + " EMC " + path(2) + " EMC",
                                       "/P << /MCID 0 >> BDC /Artifact BMC " + path(1) + " EMC " + path(2) + " EMC",
                                       "/P << /MCID 0 >> BDC " + path(0) + " /Artifact BMC " + path(1) + " EMC EMC",
                                       "/P << /MCID 0 >> BDC /Artifact BMC " + path(1) + " EMC EMC" };
    for (const QByteArray& content : nested)
    {
        for (const Kind selected : { Kind::Path, Kind::MarkedContent })
        {
            for (int kind = 0; kind < 5; ++kind)
            {
                ContentStructureParagraph paragraph({ content });
                ContentStructureFixture fixture(paragraph.document.build());
                const PDFContentContainerKey key = fixture.load();
                QVERIFY(hasNestedDecidingContent(*fixture.container(key)));

                // The path inside of the artifact; the artifact is the second marked content in the order of the content
                const size_t index = selected == Kind::MarkedContent ? 1 : (content.startsWith("/P << /MCID 0 >> BDC /Artifact") ? 0 : 1);
                const PDFContentCommandPointer command = createCommand(kind, { fixture.reference(key, selected, index) }, fixture.element(paragraph.document.element(paragraph.E)));
                QString errorText;
                QVERIFY2(fixture.execute(command, &errorText), qPrintable(QStringLiteral("%1, command %2: %3").arg(QString::fromLatin1(content)).arg(kind).arg(errorText)));
                QVERIFY2(!hasNestedDecidingContent(*fixture.container(key)), qPrintable(QStringLiteral("%1, command %2: %3").arg(QString::fromLatin1(content)).arg(kind).arg(QString::fromLatin1(fixture.written(key)))));
                QVERIFY2(countEmptyMarkedContent(fixture.container(key)->getRoot().get()) == 0, qPrintable(QStringLiteral("%1, command %2: %3").arg(QString::fromLatin1(content)).arg(kind).arg(QString::fromLatin1(fixture.written(key)))));
            }
        }
    }

    // An artifact, which cannot leave the sequence (in a group, a text object or a marked text of no layer, R29-1),
    // and one, which is all the content of a layer wrapper (R29-2). The property: no command makes the nesting worse
    // than the input had it, and none leaves a marked content without content. TagContent of the first three into a
    // new element (command 0) or into another element (command 5: Document) is refused (with the texts of
    // artifactInsideGroupOfSequence); TagContent into the element of the paragraph (command 1) releases the artifact
    // where it stands (R31-3); every other command changes something.
    struct NestedCase
    {
        QByteArray content;
        size_t artifactIndex;
        bool isTagRefused;
        bool isPathSelected;    ///< The path inside of the artifact is selected too (a text show cannot be selected alone)
    };
    const QList<NestedCase> cannotLeave = { { "/P << /MCID 0 >> BDC " + path(0) + " q /Artifact << /Type /Pagination /Subtype /LineNum >> BDC " + path(1) + " EMC Q " + path(2) + " EMC", 1, true, true },
                                            { "/P << /MCID 0 >> BDC " + path(0) + " BT /F1 12 Tf /Artifact << /Type /Pagination /Subtype /LineNum >> BDC (12) Tj EMC ET " + path(2) + " EMC", 1, true, false },
                                            { "/P << /MCID 0 >> BDC " + path(0) + " /Span << /ActualText (7) >> BDC /Artifact << /Type /Pagination /Subtype /LineNum >> BDC " + path(1) + " EMC EMC " + path(2) + " EMC", 2, true, true },
                                            { "/P << /MCID 0 >> BDC " + path(0) + " /OC /MC0 BDC /Artifact BMC " + path(1) + " EMC EMC " + path(2) + " EMC", 2, false, true } };
    for (const NestedCase& item : cannotLeave)
    {
        for (const Kind selected : { Kind::Path, Kind::MarkedContent })
        {
            if (selected == Kind::Path && !item.isPathSelected)
            {
                continue;
            }

            for (int kind = 0; kind < 6; ++kind)
            {
                ContentStructureParagraph paragraph({ item.content });
                const PDFObject layer = Documents::addObject(paragraph.document.builder(), Documents::createDictionaryObject({ { "Type", PDFObject::createName("OCG") }, { "Name", PDFObject::createString("Layer") } }));
                paragraph.document.setPageResources(0, { { "Properties", Documents::createDictionaryObject({ { "MC0", layer } }) } });
                ContentStructureFixture fixture(paragraph.document.build());
                const PDFContentContainerKey key = fixture.load();
                const int nestingBefore = countNestedDecidingContent(fixture.container(key)->getRoot().get());
                QCOMPARE(nestingBefore, 1);

                const ElementId target = fixture.element(paragraph.document.element(kind == 5 ? paragraph.D : paragraph.E));
                const PDFContentCommandPointer command = createCommand(kind == 5 ? 1 : kind, { fixture.reference(key, selected, selected == Kind::Path ? 1 : item.artifactIndex) }, target);
                QString errorText;
                const bool isExecuted = fixture.execute(command, &errorText);
                const QString where = QStringLiteral("%1, command %2: %3 %4").arg(QString::fromLatin1(item.content)).arg(kind).arg(errorText, QString::fromLatin1(fixture.written(key)));
                QVERIFY2(isExecuted == !(item.isTagRefused && (kind == 0 || kind == 5)), qPrintable(where));
                QVERIFY2(countNestedDecidingContent(fixture.container(key)->getRoot().get()) <= nestingBefore, qPrintable(where));
                QVERIFY2(countEmptyMarkedContent(fixture.container(key)->getRoot().get()) == 0, qPrintable(where));
            }
        }
    }
}

void ContentStructureTest::artifactKeepsReplacementTexts()
{
    using H = ContentStructureTestHelper;

    // ISO 32000-2, Table 363 (last paragraph): Alt, ActualText, E and Lang may be entries of the property list of an
    // artifact - the replacement texts of the content are kept, where the content changes its kind only

    // A whole sequence becomes an artifact: its /ActualText goes with it (its /MCID does not)
    {
        ContentStructureParagraph paragraph({ "/P << /MCID 0 /ActualText (fi) >> BDC " + H::A + " EMC" });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        QString errorText;
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createMarkArtifact({ fixture.reference(key, Kind::Path, 0) }, QByteArray(), QByteArray()), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/Artifact << /ActualText (fi) >> BDC " + H::A + " EMC"));
    }

    // A whole artifact becomes tagged: its replacement texts go with it, its /Type and /Subtype do not
    {
        ContentStructureDocument document({ "/Artifact << /Type /Pagination /Subtype /PageNum /ActualText (7) /Lang (en) >> BDC " + H::A + " EMC" });
        document.addElement("Document");
        ContentStructureFixture fixture(document.build());
        const PDFContentContainerKey key = fixture.load();
        QString errorText;
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0) }, QByteArray("P")), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/P << /ActualText (7) /Lang (en) /MCID 0 >> BDC " + H::A + " EMC"));
    }

    // An artifact, which is all the content of a sequence, marked as an artifact of a type: the sequence goes, and
    // its /Lang goes to the artifact (the content of the two is the same)
    {
        ContentStructureParagraph paragraph({ "/P << /MCID 0 /Lang (en) >> BDC /Artifact BMC " + H::A + " EMC EMC" });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        QString errorText;
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createMarkArtifact({ fixture.reference(key, Kind::Path, 0) }, QByteArray("Layout"), QByteArray()), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/Artifact << /Lang (en) /Type /Layout >> BDC " + H::A + " EMC"));
        QCOMPARE(H::children(*fixture.model(), fixture.element(paragraph.document.element(paragraph.E))), QByteArray());
        QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("-"));
    }
}

void ContentStructureTest::tagGroupWithArtifactRefused()
{
    using H = ContentStructureTestHelper;

    // The decision for R28-10: a group or a text object, which holds an artifact, is not tagged as a whole (the
    // artifact would be inside of the new sequence, 14.8.2.2.1) - as a group, which holds sequences, is not. The text
    // says what the user can do: the objects of a group can be selected; those of a text object cannot (only a whole
    // text object is tagged), it can be tagged after its artifact is untagged (R29-4).
    const QList<std::tuple<QByteArray, Kind, QString>> cases = { { "q /Artifact BMC " + H::A + " EMC 1 0 0 1 5 5 cm " + H::B + " Q", Kind::Group,
                                                                   QStringLiteral("The selection contains an artifact; select the artifact or the objects themselves.") },
                                                                 { QByteArray("BT /F1 12 Tf /Artifact BMC (x) Tj EMC (y) Tj ET"), Kind::TextObject,
                                                                   QStringLiteral("The text object contains an artifact; it can be tagged after the artifact is untagged.") } };
    for (const auto& item : cases)
    {
        ContentStructureDocument document({ std::get<0>(item) });
        document.addElement("Document");
        ContentStructureFixture fixture(document.build());
        const PDFContentContainerKey key = fixture.load();
        const QByteArray before = fixture.written(key);
        QString errorText;
        QVERIFY(!fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, std::get<1>(item), 0) }, QByteArray("P")), &errorText));
        QCOMPARE(errorText, std::get<2>(item));
        QCOMPARE(fixture.written(key), before);

        // What the text says is true: the objects of the group are tagged; the artifact of the text object is untagged
        // (it becomes real content), then the text object is tagged as a whole
        if (std::get<1>(item) == Kind::Group)
        {
            QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 1) }, QByteArray("P")), &errorText), qPrintable(errorText));
            QCOMPARE(fixture.written(key), H::tokens("q /Artifact BMC " + H::A + " EMC 1 0 0 1 5 5 cm /P << /MCID 0 >> BDC " + H::B + " EMC Q"));
        }
        else
        {
            QVERIFY2(fixture.execute(PDFContentStructureCommands::createUntag({ fixture.reference(key, Kind::MarkedContent, 0) }), &errorText), qPrintable(errorText));
            QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::TextObject, 0) }, QByteArray("P")), &errorText), qPrintable(errorText));
            QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC BT /F1 12 Tf (x) Tj (y) Tj ET EMC"));
        }
    }

    // A sequence named itself keeps what it holds: a paragraph with a line number is retagged
    ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " /Artifact BMC " + H::B + " EMC EMC" });
    ContentStructureFixture fixture(paragraph.document.build());
    const PDFContentContainerKey key = fixture.load();
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::MarkedContent, 0) }, QByteArray("H1")), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens("/H1 << /MCID 0 >> BDC " + H::A + " /Artifact BMC " + H::B + " EMC EMC"));
}

void ContentStructureTest::artifactTypeOutsideTable()
{
    using H = ContentStructureTestHelper;

    // Table 363: /Type of an artifact "shall be one of the names Pagination, Layout, Page or Background". Another type
    // is refused - unless the artifact has it already (a type of the document, which the GUI shows)
    ContentStructureDocument document({ H::A + " /Artifact << /Type /Inline /Subtype /X >> BDC " + H::B + " EMC" });
    document.addElement("Document");
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();
    const QString text = QStringLiteral("The type of the artifact is not valid.");

    QString errorText;
    QVERIFY(!fixture.execute(PDFContentStructureCommands::createMarkArtifact({ fixture.reference(key, Kind::Path, 0) }, QByteArray("Inline"), QByteArray()), &errorText));
    QCOMPARE(errorText, text);
    QVERIFY(!fixture.execute(PDFContentStructureCommands::createMarkArtifact({ fixture.reference(key, Kind::Path, 0), fixture.reference(key, Kind::Path, 1) }, QByteArray("Inline"), QByteArray()), &errorText));
    QCOMPARE(errorText, text);

    // The artifact of the type Inline: its subtype removed, the type kept
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createMarkArtifact({ fixture.reference(key, Kind::Path, 1) }, QByteArray("Inline"), QByteArray()), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens(H::A + " /Artifact << /Type /Inline >> BDC " + H::B + " EMC"));

    // A type of the table is written
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createMarkArtifact({ fixture.reference(key, Kind::Path, 0) }, QByteArray("Pagination"), QByteArray("LineNum")), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens("/Artifact << /Type /Pagination /Subtype /LineNum >> BDC " + H::A + " EMC /Artifact << /Type /Inline >> BDC " + H::B + " EMC"));
}

void ContentStructureTest::tagOrphan()
{
    using H = ContentStructureTestHelper;

    // A sequence with the MCID 4, which the parent tree gives no element: its wrap is reused with a NEW MCID - 5, the
    // first above the MCIDs of the content
    ContentStructureDocument document({ "/P << /MCID 4 >> BDC " + H::A + " EMC" });
    document.addElement("Document");
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();
    QVERIFY(PDFContentTagging::getTagOfNode(fixture.container(key).get(), fixture.model().get(), fixture.node(key, Kind::Path, 0)).isOrphan);

    const PDFContentCommandPointer command = PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0) }, QByteArray("H1"));
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens("/H1 << /MCID 5 >> BDC " + H::A + " EMC"));
    QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("- - - - - H1"));
    QCOMPARE(H::children(*fixture.model(), PDFContentStructureCommands::getAddedTag(command)), QByteArray("5"));
}

void ContentStructureTest::tagNoFreeMcid()
{
    using H = ContentStructureTestHelper;

    // The content uses the largest MCID there is (2147483647): no number is free above it
    ContentStructureDocument document({ "/P << /MCID 2147483647 >> BDC " + H::A + " EMC " + H::B });
    document.addElement("Document");
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();
    const PDFContentStructureModelPointer model = fixture.model();

    QString errorText;
    QVERIFY(!fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 1) }, QByteArray("P")), &errorText));
    QCOMPARE(errorText, QStringLiteral("The page has no free number for a marked content."));
    QCOMPARE(fixture.model(), model);
    QVERIFY(!fixture.session()->getUndoStack()->canUndo());
}

// ---------------------------------------------------------------------------------------------------------------------
//  Contract 3: Untag and MarkArtifact (ISO 32000-2, 14.8.2.2.2, Table 363)
// ---------------------------------------------------------------------------------------------------------------------

void ContentStructureTest::artifactGeneric()
{
    using H = ContentStructureTestHelper;

    // A document without tags: an artifact needs no structure tree
    ContentStructureFixture fixture(Documents::createDocument(H::A, &Documents::createNoResources));
    const PDFContentContainerKey key = fixture.load();
    const PDFContentNodeReference path = fixture.reference(key, Kind::Path, 0);

    const PDFContentCommandPointer command = PDFContentStructureCommands::createMarkArtifact({ path }, QByteArray(), QByteArray());
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens("/Artifact BMC " + H::A + " EMC"));
    QCOMPARE(PDFContentStructureCommands::getArtifactObjects(command), std::vector<PDFContentNodeReference>{ path });
    QVERIFY(!command->getChange().isStructureChanged);
    QVERIFY(fixture.model()->isEmpty());
    QCOMPARE(fixture.container(key)->getStructuralParentKey(), PDFInteger(-1));

    const Tag tag = PDFContentTagging::getTagOfNode(fixture.container(key).get(), fixture.model().get(), path.node);
    QVERIFY(tag.kind == Tag::Kind::Artifact);

    // The same again: nothing to change
    const PDFContentCommandPointer again = PDFContentStructureCommands::createMarkArtifact({ path }, QByteArray(), QByteArray());
    QVERIFY(!fixture.execute(again, &errorText));
    QVERIFY(again->isRefusedAsUnchanged());
}

void ContentStructureTest::artifactTyped()
{
    using H = ContentStructureTestHelper;
    ContentStructureFixture fixture(Documents::createDocument(H::A + " " + H::B, &Documents::createNoResources));
    const PDFContentContainerKey key = fixture.load();

    // Table 363: /Type /Pagination with /Subtype /Footer, an inline property list (14.6.2)
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createMarkArtifact({ fixture.reference(key, Kind::Path, 0) }, QByteArray("Pagination"), QByteArray("Footer")), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens("/Artifact << /Type /Pagination /Subtype /Footer >> BDC " + H::A + " EMC " + H::B));

    QVERIFY2(fixture.execute(PDFContentStructureCommands::createMarkArtifact({ fixture.reference(key, Kind::Path, 1) }, QByteArray("Layout"), QByteArray()), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens("/Artifact << /Type /Pagination /Subtype /Footer >> BDC " + H::A + " EMC /Artifact << /Type /Layout >> BDC " + H::B + " EMC"));

    const Tag tag = PDFContentTagging::getTagOfNode(fixture.container(key).get(), fixture.model().get(), fixture.node(key, Kind::Path, 0));
    QCOMPARE(tag.artifactType, QByteArray("Pagination"));
    QCOMPARE(tag.artifactSubtype, QByteArray("Footer"));
}

void ContentStructureTest::artifactSubtypeNeedsPagination()
{
    using H = ContentStructureTestHelper;
    ContentStructureFixture fixture(Documents::createDocument(H::A, &Documents::createNoResources));
    const PDFContentContainerKey key = fixture.load();
    const PDFContentNodeReference path = fixture.reference(key, Kind::Path, 0);

    // Table 363: the subtypes belong to the type Pagination; a type and a subtype are regular names
    const std::vector<std::pair<QByteArray, QByteArray>> refused = { { "Layout", "Footer" }, { "", "Footer" }, { "Two Words", "" }, { "Pagination", "A/B" }, { QByteArray(128, 'A'), "" } };
    for (const auto& item : refused)
    {
        QString errorText;
        QVERIFY(!fixture.execute(PDFContentStructureCommands::createMarkArtifact({ path }, item.first, item.second), &errorText));
        QCOMPARE(errorText, QStringLiteral("The type of the artifact is not valid."));
        QCOMPARE(fixture.written(key), H::tokens(H::A));
    }

    // Table 363: /Type "shall be one of the names Pagination, Layout, Page or Background" - a type the list does not
    // have is refused for content, which is no artifact of that type (artifactTypeOutsideTable)
    QString errorText;
    QVERIFY(!fixture.execute(PDFContentStructureCommands::createMarkArtifact({ path }, QByteArray("Custom"), QByteArray()), &errorText));
    QCOMPARE(errorText, QStringLiteral("The type of the artifact is not valid."));
    QCOMPARE(fixture.written(key), H::tokens(H::A));
}

void ContentStructureTest::artifactWholeSequence()
{
    using H = ContentStructureTestHelper;

    // The whole MCID 0 of P becomes an artifact: the child of P and ParentTree[0][0] go; P stays, empty
    ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " EMC" });
    ContentStructureFixture fixture(paragraph.document.build());
    const PDFContentContainerKey key = fixture.load();
    const ElementId e = fixture.element(paragraph.document.element(paragraph.E));

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createMarkArtifact({ fixture.reference(key, Kind::Path, 0) }, QByteArray(), QByteArray()), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens("/Artifact BMC " + H::A + " EMC"));
    QCOMPARE(H::children(*fixture.model(), e), QByteArray(""));
    QVERIFY(!fixture.model()->getElement(e)->isRemoved);
    QCOMPARE(fixture.model()->getElement(e)->parent, fixture.element(paragraph.document.element(paragraph.D)));
    QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("-"));
}

void ContentStructureTest::artifactMiddleOfSequence()
{
    using H = ContentStructureTestHelper;
    ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " " + H::B + " " + H::C + " EMC" });
    ContentStructureFixture fixture(paragraph.document.build());
    const PDFContentContainerKey key = fixture.load();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createMarkArtifact({ fixture.reference(key, Kind::Path, 1) }, QByteArray(), QByteArray()), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC /Artifact BMC " + H::B + " EMC /P << /MCID 1 >> BDC " + H::C + " EMC"));
    QCOMPARE(H::children(*fixture.model(), fixture.element(paragraph.document.element(paragraph.E))), QByteArray("0 1"));
    QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("P P"));
}

void ContentStructureTest::artifactRetyped()
{
    using H = ContentStructureTestHelper;

    // The whole artifact gets another type: the property list is written new, /BBox stays (it is the box of the whole)
    {
        ContentStructureFixture fixture(Documents::createDocument("/Artifact << /Type /Layout /BBox [0 0 1 1] >> BDC " + H::A + " EMC", &Documents::createNoResources));
        const PDFContentContainerKey key = fixture.load();
        const PDFContentNodeReference path = fixture.reference(key, Kind::Path, 0);

        QString errorText;
        const PDFContentCommandPointer same = PDFContentStructureCommands::createMarkArtifact({ path }, QByteArray("Layout"), QByteArray());
        QVERIFY(!fixture.execute(same, &errorText));
        QVERIFY(same->isRefusedAsUnchanged());

        QVERIFY2(fixture.execute(PDFContentStructureCommands::createMarkArtifact({ path }, QByteArray("Page"), QByteArray()), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/Artifact << /Type /Page /BBox [0 0 1 1] >> BDC " + H::A + " EMC"));

        // A generic artifact: the type goes, the box stays
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createMarkArtifact({ path }, QByteArray(), QByteArray()), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/Artifact << /BBox [0 0 1 1] >> BDC " + H::A + " EMC"));
    }

    // A property list NAMED in /Properties: the new list is written inline, the name is not used any more
    {
        const PDFDocument document = Documents::createDocument("/Artifact /PL0 BDC " + H::A + " EMC", [](PDFDocumentBuilder*)
        {
            PDFDictionaryBuilder resources;
            resources.addEntry(PDFInplaceOrMemoryString("Properties"), Documents::createDictionaryObject({ { "PL0", Documents::createDictionaryObject({ { "Type", PDFObject::createName("Layout") } }) } }));
            return resources;
        });
        ContentStructureFixture fixture(document);
        const PDFContentContainerKey key = fixture.load();

        QString errorText;
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createMarkArtifact({ fixture.reference(key, Kind::Path, 0) }, QByteArray("Page"), QByteArray()), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/Artifact << /Type /Page >> BDC " + H::A + " EMC"));
    }
}

void ContentStructureTest::artifactSplitDropsBox()
{
    using H = ContentStructureTestHelper;

    // Table 363, /BBox: the box of the whole artifact is true for no part of it - both parts lose it
    const QByteArray content = "/Artifact << /Type /Layout /BBox [0 0 5 1] >> BDC " + H::A + " " + H::B + " " + H::C + " EMC";
    {
        ContentStructureFixture fixture(Documents::createDocument(content, &Documents::createNoResources));
        const PDFContentContainerKey key = fixture.load();
        QString errorText;
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createUntag({ fixture.reference(key, Kind::Path, 1) }), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/Artifact << /Type /Layout >> BDC " + H::A + " EMC " + H::B + " /Artifact << /Type /Layout >> BDC " + H::C + " EMC"));
    }

    // A node, which leaves the artifact by its edge: the rest is another extent too
    {
        ContentStructureFixture fixture(Documents::createDocument(content, &Documents::createNoResources));
        const PDFContentContainerKey key = fixture.load();
        QString errorText;
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createUntag({ fixture.reference(key, Kind::Path, 2) }), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/Artifact << /Type /Layout >> BDC " + H::A + " " + H::B + " EMC " + H::C));
    }
}

void ContentStructureTest::artifactInsideLayer()
{
    using H = ContentStructureTestHelper;
    ContentStructureDocument document({ "/OC /MC0 BDC " + H::A + " EMC" });
    const PDFObject layer = Documents::addObject(document.builder(), Documents::createDictionaryObject({ { "Type", PDFObject::createName("OCG") }, { "Name", PDFObject::createString("Layer") } }));
    document.setPageResources(0, { { "Properties", Documents::createDictionaryObject({ { "MC0", layer } }) } });
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();

    // The artifact is outside, the layer inside (as a sequence, contract 2)
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createMarkArtifact({ fixture.reference(key, Kind::Path, 0) }, QByteArray(), QByteArray()), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens("/Artifact BMC /OC /MC0 BDC " + H::A + " EMC EMC"));
}

void ContentStructureTest::untagWhole()
{
    using H = ContentStructureTestHelper;
    ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " EMC" });
    ContentStructureFixture fixture(paragraph.document.build());
    const PDFContentContainerKey key = fixture.load();
    const ElementId e = fixture.element(paragraph.document.element(paragraph.E));

    // All the content of the sequence: the wrap is dissolved, the child of P and ParentTree[0][0] go
    const PDFContentCommandPointer command = PDFContentStructureCommands::createUntag({ fixture.reference(key, Kind::Path, 0) });
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens(H::A));
    QCOMPARE(H::children(*fixture.model(), e), QByteArray(""));
    QVERIFY(!fixture.model()->getElement(e)->isRemoved);
    QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("-"));
    QVERIFY(command->getChange().isStructureChanged);
    QVERIFY(PDFContentStructureCommands::getArtifactObjects(command).empty());
}

void ContentStructureTest::untagEdge()
{
    using H = ContentStructureTestHelper;
    ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " " + H::B + " EMC" });
    ContentStructureFixture fixture(paragraph.document.build());
    const PDFContentContainerKey key = fixture.load();
    const PDFContentStructureModelPointer model = fixture.model();

    // The last node leaves the sequence and stands bare; the sequence and the structure stay as they are
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createUntag({ fixture.reference(key, Kind::Path, 1) }), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC " + H::B));
    QCOMPARE(H::children(*fixture.model(), fixture.element(paragraph.document.element(paragraph.E))), QByteArray("0"));
    QVERIFY(fixture.model()->isEqual(*model));

    // The first one of what is left: all the content of the sequence now
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createUntag({ fixture.reference(key, Kind::Path, 0) }), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens(H::A + " " + H::B));
    QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("-"));
}

void ContentStructureTest::untagMiddle()
{
    using H = ContentStructureTestHelper;
    ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " " + H::B + " " + H::C + " EMC" });
    ContentStructureFixture fixture(paragraph.document.build());
    const PDFContentContainerKey key = fixture.load();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createUntag({ fixture.reference(key, Kind::Path, 1) }), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC " + H::B + " /P << /MCID 1 >> BDC " + H::C + " EMC"));
    QCOMPARE(H::children(*fixture.model(), fixture.element(paragraph.document.element(paragraph.E))), QByteArray("0 1"));
    QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("P P"));
}

void ContentStructureTest::untagArtifact()
{
    using H = ContentStructureTestHelper;
    ContentStructureFixture fixture(Documents::createDocument("/Artifact BMC " + H::A + " EMC", &Documents::createNoResources));
    const PDFContentContainerKey key = fixture.load();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createUntag({ fixture.reference(key, Kind::Path, 0) }), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens(H::A));
}

void ContentStructureTest::untagNothing()
{
    using H = ContentStructureTestHelper;
    ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " EMC " + H::B });
    ContentStructureFixture fixture(paragraph.document.build());
    const PDFContentContainerKey key = fixture.load();

    // A bare node: refused as unchanged
    const PDFContentCommandPointer command = PDFContentStructureCommands::createUntag({ fixture.reference(key, Kind::Path, 1) });
    QString errorText;
    QVERIFY(!fixture.execute(command, &errorText));
    QVERIFY(command->isRefusedAsUnchanged());
    QCOMPARE(errorText, QStringLiteral("The objects are not tagged."));
    QVERIFY(!fixture.session()->getUndoStack()->canUndo());

    // With a tagged one: the bare node is skipped
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createUntag({ fixture.reference(key, Kind::Path, 0), fixture.reference(key, Kind::Path, 1) }), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens(H::A + " " + H::B));
}

// ---------------------------------------------------------------------------------------------------------------------
//  Contract 4: AddTag, DeleteTag, MoveTag, SetTagProperties
// ---------------------------------------------------------------------------------------------------------------------

void ContentStructureTest::addEmpty()
{
    using H = ContentStructureTestHelper;
    ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " EMC" });
    ContentStructureFixture fixture(paragraph.document.build());
    const PDFContentContainerKey key = fixture.load();
    const ElementId e = fixture.element(paragraph.document.element(paragraph.E));

    // 14.8.4.2: "Structure elements can be empty." Under P at 0: its first child, before the content item
    const PDFContentCommandPointer command = PDFContentStructureCommands::createAddTag(e, 0, QByteArray("Figure"));
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));

    const PDFContentStructureModelPointer model = fixture.model();
    const ElementId added = PDFContentStructureCommands::getAddedTag(command);
    QCOMPARE(added, ElementId(3));
    QCOMPARE(H::children(*model, e), QByteArray("Figure 0"));
    QCOMPARE(model->getElement(added)->type, QByteArray("Figure"));
    QCOMPARE(model->getElement(added)->parent, e);
    QVERIFY(!model->getElement(added)->page.isValid());
    QVERIFY(model->getElement(added)->children.empty());
    QVERIFY(!model->getElement(added)->elementId.has_value());
    QCOMPARE(model->getElementText(added), QStringLiteral("tag:new1"));

    // No content stream is touched
    QVERIFY(command->getChange().containers.empty());
    QVERIFY(command->getChange().isStructureChanged);
    QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC"));
}

void ContentStructureTest::addToEmptyModel()
{
    using H = ContentStructureTestHelper;
    ContentStructureFixture fixture(Documents::createDocument(H::A, &Documents::createNoResources));
    fixture.load();
    QVERIFY(fixture.model()->isEmpty());

    // An element, which is not the root, does not exist in a document without tags
    QString errorText;
    QVERIFY(!fixture.execute(PDFContentStructureCommands::createAddTag(5, -1, QByteArray("P")), &errorText));
    QCOMPARE(errorText, QStringLiteral("The tag does not exist."));

    // The parent "root": the root is created, the element is its child; no Document element is added by itself
    const PDFContentCommandPointer command = PDFContentStructureCommands::createAddTag(0, -1, QByteArray("Sect"));
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    const PDFContentStructureModelPointer model = fixture.model();
    QCOMPARE(model->getElements().size(), size_t(2));
    QCOMPARE(H::children(*model, 0), QByteArray("Sect"));
    QCOMPARE(PDFContentStructureCommands::getAddedTag(command), ElementId(1));
    QCOMPARE(model->getElementText(1), QStringLiteral("tag:new1"));
    QCOMPARE(model->getNextParentTreeKey(), PDFInteger(0));

    QVERIFY(fixture.session()->undo().has_value());
    QVERIFY(fixture.model()->isEmpty());
}

void ContentStructureTest::addBadPosition()
{
    using H = ContentStructureTestHelper;
    ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " EMC" });
    ContentStructureFixture fixture(paragraph.document.build());
    fixture.load();
    const ElementId e = fixture.element(paragraph.document.element(paragraph.E));
    const PDFContentStructureModelPointer model = fixture.model();

    const std::vector<std::pair<PDFContentCommandPointer, QString>> refused = {
        { PDFContentStructureCommands::createAddTag(e, 2, QByteArray("P")), QStringLiteral("The place among the children of the tag is not valid.") },
        { PDFContentStructureCommands::createAddTag(e, -2, QByteArray("P")), QStringLiteral("The place among the children of the tag is not valid.") },
        { PDFContentStructureCommands::createAddTag(99, -1, QByteArray("P")), QStringLiteral("The tag does not exist.") },
        { PDFContentStructureCommands::createAddTag(e, -1, QByteArray("Two Words")), QStringLiteral("The type of the tag is not a valid name.") } };
    for (const auto& item : refused)
    {
        QString errorText;
        QVERIFY(!fixture.execute(item.first, &errorText));
        QCOMPARE(errorText, item.second);
        QCOMPARE(fixture.model(), model);
        QCOMPARE(PDFContentStructureCommands::getAddedTag(item.first), ElementId(-1));     // A refused command added nothing
    }

    // The place behind the one child is valid
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createAddTag(e, 1, QByteArray("Span")), &errorText), qPrintable(errorText));
    QCOMPARE(H::children(*fixture.model(), e), QByteArray("0 Span"));
}

void ContentStructureTest::addTooDeep()
{
    // A chain of MAXIMUM_DEPTH (256) elements below the root: no element can be added under the last one
    ContentStructureDocument document({ QByteArray("0 0 1 1 re f") });
    int parent = document.addElement("Document");
    for (int i = 1; i < PDFContentStructureModel::MAXIMUM_DEPTH; ++i)
    {
        parent = document.addElement("Div", parent);
    }
    ContentStructureFixture fixture(document.build());
    fixture.load();
    QVERIFY(fixture.model()->isComplete());
    QCOMPARE(fixture.model()->getElements().size(), size_t(257));

    QString errorText;
    QVERIFY(!fixture.execute(PDFContentStructureCommands::createAddTag(fixture.element(document.element(parent)), -1, QByteArray("P")), &errorText));
    QCOMPARE(errorText, QStringLiteral("The tags would be nested deeper than 256 levels."));
    QVERIFY(!fixture.session()->getUndoStack()->canUndo());

    // Under the one above it there is room
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createAddTag(fixture.element(document.element(parent - 1)), -1, QByteArray("P")), &errorText), qPrintable(errorText));
}

void ContentStructureTest::deleteContent()
{
    using H = ContentStructureTestHelper;

    // "content" (the button Remove Tag): the child element P of Sect goes to Document at the place of Sect (the
    // index 2); the content items 0 and 1 of Sect are not tagged any more - on the loaded page their wraps go
    ContentStructureRemoval removal;
    ContentStructureFixture fixture(removal.document.build());
    const PDFContentContainerKey key = fixture.load();
    const ElementId d = fixture.element(removal.document.element(removal.D));
    const ElementId e = fixture.element(removal.document.element(removal.E));
    const ElementId f = fixture.element(removal.document.element(removal.F));
    QCOMPARE(H::children(*fixture.model(), d), QByteArray("H1 H2 Sect"));

    const PDFContentCommandPointer command = PDFContentStructureCommands::createDeleteTag({ e }, Change::Removal::DetachContent);
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));

    const PDFContentStructureModelPointer model = fixture.model();
    QCOMPARE(H::children(*model, d), QByteArray("H1 H2 P"));
    QCOMPARE(model->getElement(f)->parent, d);
    QVERIFY(model->getElement(e)->isRemoved);
    QCOMPARE(H::parentTree(*model, 0), QByteArray("- - P"));
    QCOMPARE(fixture.written(key), H::tokens(H::A + " " + H::B + " /P << /MCID 2 >> BDC " + H::C + " EMC"));
    QCOMPARE(model->getAddedAndRemovedElementCounts(), std::make_pair(PDFInteger(0), PDFInteger(1)));

    // The nodes are not tagged for the editor (contract 7)
    QVERIFY(PDFContentTagging::getTagOfNode(fixture.container(key).get(), model.get(), fixture.node(key, Kind::Path, 0)) == Tag());
}

void ContentStructureTest::deleteChildren()
{
    using H = ContentStructureTestHelper;

    // "children": every child of Sect goes to Document at the index 2 - [0, P, 1]; Document has no /Pg and gets
    // the one of Sect, so the integers stay integers (Table 355); the content of the page is not touched
    ContentStructureRemoval removal;
    ContentStructureFixture fixture(removal.document.build());
    const PDFContentContainerKey key = fixture.load();
    const ElementId d = fixture.element(removal.document.element(removal.D));
    const ElementId e = fixture.element(removal.document.element(removal.E));

    const PDFContentCommandPointer command = PDFContentStructureCommands::createDeleteTag({ e }, Change::Removal::MoveChildrenToParent);
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));

    const PDFContentStructureModelPointer model = fixture.model();
    QCOMPARE(H::children(*model, d, removal.pages), QByteArray("H1 H2 0 P 1"));
    QCOMPARE(model->getElement(d)->page, removal.pages[0]);
    QCOMPARE(H::parentTree(*model, 0), QByteArray("Document Document P"));
    QVERIFY(command->getChange().containers.empty());
    QCOMPARE(fixture.written(key), H::tokens(ContentStructureRemoval::content()));
}

void ContentStructureTest::deleteChildrenOtherPage()
{
    using H = ContentStructureTestHelper;

    // /Pg of Document is the page 1: the content items of the page 0 become marked-content references (Table 357)
    ContentStructureRemoval removal(1);
    ContentStructureFixture fixture(removal.document.build());
    fixture.load();
    const ElementId d = fixture.element(removal.document.element(removal.D));
    const ElementId e = fixture.element(removal.document.element(removal.E));

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createDeleteTag({ e }, Change::Removal::MoveChildrenToParent), &errorText), qPrintable(errorText));
    QCOMPARE(H::children(*fixture.model(), d, removal.pages), QByteArray("H1 H2 mcr(0,0) P mcr(0,1)"));
    QCOMPARE(fixture.model()->getElement(d)->page, removal.pages[1]);
    QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("Document Document P"));
}

void ContentStructureTest::deleteSubtree()
{
    using H = ContentStructureTestHelper;

    // "subtree": Sect and P go, all their content is not tagged any more
    ContentStructureRemoval removal;
    ContentStructureFixture fixture(removal.document.build());
    const PDFContentContainerKey key = fixture.load();
    const ElementId d = fixture.element(removal.document.element(removal.D));
    const ElementId e = fixture.element(removal.document.element(removal.E));
    const ElementId f = fixture.element(removal.document.element(removal.F));

    // P is below Sect: it goes with it, though it is named too
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createDeleteTag({ f, e }, Change::Removal::RemoveSubtree), &errorText), qPrintable(errorText));
    const PDFContentStructureModelPointer model = fixture.model();
    QCOMPARE(H::children(*model, d), QByteArray("H1 H2"));
    QVERIFY(model->getElement(e)->isRemoved && model->getElement(f)->isRemoved);
    QCOMPARE(H::parentTree(*model, 0), QByteArray("- - -"));
    QCOMPARE(fixture.written(key), H::tokens(H::A + " " + H::B + " " + H::C));
    QCOMPARE(model->getAddedAndRemovedElementCounts(), std::make_pair(PDFInteger(0), PDFInteger(2)));
}

void ContentStructureTest::deleteSubtreeWithObjectReference()
{
    // Documents::createTaggedDocument: Link holds an object reference to an annotation (Table 358). The editor does
    // not untag an object: "subtree" is refused, the modes "content" and "children" take the reference to the parent
    ContentStructureFixture fixture(Documents::createTaggedDocument());
    const PDFContentContainerKey key = fixture.load();
    const PDFContentStructureModelPointer model = fixture.model();
    const ElementId link = ContentStructureTestHelper::findElementOfType(*model, "Link")->id;
    const ElementId document = ContentStructureTestHelper::findElementOfType(*model, "Document")->id;
    const QByteArray content = fixture.written(key);

    QString errorText;
    for (const ElementId id : { link, document })
    {
        QVERIFY(!fixture.execute(PDFContentStructureCommands::createDeleteTag({ id }, Change::Removal::RemoveSubtree), &errorText));
        QCOMPARE(errorText, QStringLiteral("The tag holds an annotation or a form field; remove the tag only, not its subtree."));
        QCOMPARE(fixture.model(), model);
        QCOMPARE(fixture.written(key), content);
    }

    QVERIFY2(fixture.execute(PDFContentStructureCommands::createDeleteTag({ link }, Change::Removal::DetachContent), &errorText), qPrintable(errorText));
    QCOMPARE(ContentStructureTestHelper::children(*fixture.model(), document), QByteArray("P Span Figure objr"));
    QCOMPARE(ContentStructureTestHelper::parentTree(*fixture.model(), 1), QByteArray("=Document"));
}

void ContentStructureTest::deleteUnloadedPage()
{
    using H = ContentStructureTestHelper;

    // P has content on the pages 0 and 1; only the page 0 is loaded. The wrap of the loaded page is dissolved; of
    // the other page nothing is loaded or touched - ParentTree[1][0] is null, and its sequence stays with an MCID
    // nobody owns (14.7.5.4)
    const QByteArray tagged = "/P << /MCID 0 >> BDC " + H::A + " EMC";
    ContentStructureDocument document({ tagged, tagged });
    const int d = document.addElement("Document");
    const int e = document.addElement("P", d, 0);
    document.addContent(e, 0, 0);
    document.addContent(e, 1, 0, true);
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();
    const PDFContentContainerKey otherKey = fixture.session()->getPageKey(1);
    QVERIFY(!fixture.container(otherKey));

    const PDFContentCommandPointer command = PDFContentStructureCommands::createDeleteTag({ fixture.element(document.element(e)) }, Change::Removal::DetachContent);
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens(H::A));
    QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("-"));
    QCOMPARE(H::parentTree(*fixture.model(), 1), QByteArray("-"));
    QVERIFY(!fixture.container(otherKey));
    QCOMPARE(command->getChange().containers, std::vector<PDFContentContainerKey>{ key });

    // Loaded afterwards, its sequence is an orphan: not tagged
    QVERIFY(fixture.loadContainer(otherKey));
    QCOMPARE(fixture.written(otherKey), H::tokens(tagged));
    const Tag tag = PDFContentTagging::getTagOfNode(fixture.container(otherKey).get(), fixture.model().get(), fixture.node(otherKey, Kind::Path, 0));
    QVERIFY(tag.kind == Tag::Kind::NotTagged && tag.isOrphan);
}

void ContentStructureTest::deleteRoot()
{
    ContentStructureRemoval removal;
    ContentStructureFixture fixture(removal.document.build());
    fixture.load();
    const ElementId e = fixture.element(removal.document.element(removal.E));
    const PDFContentStructureModelPointer model = fixture.model();

    const std::vector<std::pair<std::vector<ElementId>, QString>> refused = {
        { { ElementId(0) }, QStringLiteral("The root of the tags cannot be removed.") },
        { { e, ElementId(0) }, QStringLiteral("The root of the tags cannot be removed.") },
        { { ElementId(99) }, QStringLiteral("The tag does not exist.") },
        { { ElementId(-1) }, QStringLiteral("The tag does not exist.") },
        { { e, e }, QStringLiteral("The change names a tag twice.") },
        { { }, QStringLiteral("Choose a tag.") } };
    for (const auto& item : refused)
    {
        for (const Change::Removal mode : { Change::Removal::DetachContent, Change::Removal::MoveChildrenToParent, Change::Removal::RemoveSubtree })
        {
            QString errorText;
            QVERIFY(!fixture.execute(PDFContentStructureCommands::createDeleteTag(item.first, mode), &errorText));
            QCOMPARE(errorText, item.second);
            QCOMPARE(fixture.model(), model);
        }
    }

    // A removed element cannot be removed again
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createDeleteTag({ e }, Change::Removal::DetachContent), &errorText), qPrintable(errorText));
    QVERIFY(!fixture.execute(PDFContentStructureCommands::createDeleteTag({ e }, Change::Removal::DetachContent), &errorText));
    QCOMPARE(errorText, QStringLiteral("The tag does not exist."));
}

void ContentStructureTest::deleteDocumentElement()
{
    using H = ContentStructureTestHelper;

    // The only child of the root CAN be removed: its children become children of the root (Table 354)
    ContentStructureRemoval removal;
    ContentStructureFixture fixture(removal.document.build());
    const PDFContentContainerKey key = fixture.load();
    const ElementId d = fixture.element(removal.document.element(removal.D));

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createDeleteTag({ d }, Change::Removal::DetachContent), &errorText), qPrintable(errorText));
    QCOMPARE(H::children(*fixture.model(), 0), QByteArray("H1 H2 Sect"));
    QCOMPARE(fixture.written(key), H::tokens(ContentStructureRemoval::content()));
    QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("Sect Sect P"));

    // Two elements, one below the other, as two steps of one command: the result does not depend on their order
    for (const bool isChildFirst : { true, false })
    {
        ContentStructureRemoval other;
        ContentStructureFixture otherFixture(other.document.build());
        const PDFContentContainerKey otherKey = otherFixture.load();
        const ElementId e = otherFixture.element(other.document.element(other.E));
        const ElementId f = otherFixture.element(other.document.element(other.F));
        const std::vector<ElementId> elements = isChildFirst ? std::vector<ElementId>{ f, e } : std::vector<ElementId>{ e, f };

        QVERIFY2(otherFixture.execute(PDFContentStructureCommands::createDeleteTag(elements, Change::Removal::DetachContent), &errorText), qPrintable(errorText));
        QCOMPARE(H::children(*otherFixture.model(), otherFixture.element(other.document.element(other.D))), QByteArray("H1 H2"));
        QCOMPARE(H::parentTree(*otherFixture.model(), 0), QByteArray("- - -"));
        QCOMPARE(otherFixture.written(otherKey), H::tokens(H::A + " " + H::B + " " + H::C));
    }
}

void ContentStructureTest::deleteHeaderCell()
{
    using H = ContentStructureTestHelper;

    // Contract 5: DeleteTag of a TH with an /ID - every /Headers, which names it, loses the item
    ContentStructureTable table({ { "H1", { { "ID", PDFObject::createString("h1") } } }, { "H2", { { "ID", PDFObject::createString("h2") } } },
                                  { "D1", { { "A", H::tableObject({ { "Headers", H::strings({ "h1", "h2" }) } }) } } } });
    ContentStructureFixture fixture(table.document.build());
    fixture.load();
    const ElementId d1 = fixture.element(table.document.element(table.D1));
    QCOMPARE(H::headersText(*fixture.model(), d1), QByteArray("h1=TH h2=TH"));

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createDeleteTag({ fixture.element(table.document.element(table.H1)) }, Change::Removal::DetachContent), &errorText), qPrintable(errorText));
    QCOMPARE(H::headersText(*fixture.model(), d1), QByteArray("h2=TH"));
    QCOMPARE(H::otherEntry(*fixture.model(), d1, "A"), H::tableObject({ { "Headers", H::strings({ "h2" }) } }));

    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(H::headersText(*fixture.model(), d1), QByteArray("h1=TH h2=TH"));
}

void ContentStructureTest::moveWithinParent()
{
    using H = ContentStructureTestHelper;

    // Document > [P, H1, H2]; H2 to the index 0: [H2, P, H1]. The order of the children is the reading order
    // (14.8.2.5.1).
    ContentStructureDocument document({ H::A });
    const int d = document.addElement("Document");
    document.addElement("P", d);
    document.addElement("H1", d);
    const int c = document.addElement("H2", d);
    ContentStructureFixture fixture(document.build());
    fixture.load();
    const ElementId parent = fixture.element(document.element(d));
    const ElementId moved = fixture.element(document.element(c));

    const PDFContentCommandPointer command = PDFContentStructureCommands::createMoveTag({ moved }, parent, 0);
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QCOMPARE(H::children(*fixture.model(), parent), QByteArray("H2 P H1"));
    QCOMPARE(PDFContentStructureCommands::getMovedTags(command), std::vector<ElementId>{ moved });
    QVERIFY(command->getChange().containers.empty());

    // The place counts the children WITHOUT the moved one: the index 1 of [P, H1] is between them
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createMoveTag({ moved }, parent, 1), &errorText), qPrintable(errorText));
    QCOMPARE(H::children(*fixture.model(), parent), QByteArray("P H2 H1"));
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createMoveTag({ moved }, parent, -1), &errorText), qPrintable(errorText));
    QCOMPARE(H::children(*fixture.model(), parent), QByteArray("P H1 H2"));

    QVERIFY(!fixture.execute(PDFContentStructureCommands::createMoveTag({ moved }, parent, 3), &errorText));
    QCOMPARE(errorText, QStringLiteral("The place among the children of the tag is not valid."));
}

void ContentStructureTest::moveToOtherParent()
{
    using H = ContentStructureTestHelper;

    // Document > [Sect > P, H1]; H1 under Sect at 0: /P of H1 is Sect, /K of Document and of Sect change
    ContentStructureDocument document({ H::A });
    const int d = document.addElement("Document");
    const int s = document.addElement("Sect", d);
    document.addElement("P", s);
    const int b = document.addElement("H1", d);
    ContentStructureFixture fixture(document.build());
    fixture.load();
    const ElementId section = fixture.element(document.element(s));
    const ElementId moved = fixture.element(document.element(b));

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createMoveTag({ moved }, section, 0), &errorText), qPrintable(errorText));
    const PDFContentStructureModelPointer model = fixture.model();
    QCOMPARE(H::children(*model, section), QByteArray("H1 P"));
    QCOMPARE(H::children(*model, fixture.element(document.element(d))), QByteArray("Sect"));
    QCOMPARE(model->getElement(moved)->parent, section);
    QVERIFY(model->getElement(moved)->isModified && model->getElement(section)->isModified && model->getElement(fixture.element(document.element(d)))->isModified);

    // Refused: the root moved, a parent or an element, which does not exist
    QVERIFY(!fixture.execute(PDFContentStructureCommands::createMoveTag({ ElementId(0) }, section, 0), &errorText));
    QCOMPARE(errorText, QStringLiteral("The root of the tags cannot be moved."));
    QVERIFY(!fixture.execute(PDFContentStructureCommands::createMoveTag({ moved }, ElementId(99), 0), &errorText));
    QCOMPARE(errorText, QStringLiteral("The tag does not exist."));
    QVERIFY(!fixture.execute(PDFContentStructureCommands::createMoveTag({ ElementId(99) }, section, 0), &errorText));
    QCOMPARE(errorText, QStringLiteral("The tag does not exist."));
}

void ContentStructureTest::moveKeepsParentTree()
{
    using H = ContentStructureTestHelper;

    // ContentStructureSections: H1 (/Pg page 1, the MCID 1 of the page 1) moves under Sect (/Pg page 0). /Pg of a
    // moved element is its own key: its integer child stays an integer, and NO item of the parent tree changes (the
    // items name the element of the content, not its parent - 14.7.5.4)
    ContentStructureSections sections;
    ContentStructureFixture fixture(sections.document.build());
    const PDFContentContainerKey key = fixture.load(1);
    const ElementId e = fixture.element(sections.document.element(sections.E));
    const ElementId g = fixture.element(sections.document.element(sections.G));
    const std::map<PDFInteger, std::vector<ElementId>> parentTree = H::parentTreeElements(*fixture.model());
    const QByteArray content = fixture.written(key);

    const PDFContentCommandPointer command = PDFContentStructureCommands::createMoveTag({ g }, e, 0);
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));

    const PDFContentStructureModelPointer model = fixture.model();
    QCOMPARE(H::children(*model, e, sections.pages), QByteArray("H1 0 P 1 mcr(1,0)"));
    QCOMPARE(H::children(*model, g, sections.pages), QByteArray("1"));
    QVERIFY(model->getElement(g)->children.front().kind == PDFContentStructureChild::Kind::MarkedContent);
    QCOMPARE(model->getElement(g)->page, sections.pages[1]);
    QCOMPARE(H::parentTreeElements(*model), parentTree);
    for (const auto& item : model->getParentTree())
    {
        QVERIFY(!item.second.isModified);
    }

    // No content stream changes
    QVERIFY(command->getChange().containers.empty());
    QCOMPARE(fixture.written(key), content);
}

void ContentStructureTest::moveIntoDescendant()
{
    using H = ContentStructureTestHelper;

    // Document > Sect > Div > P: Sect cannot go under itself, under Div or under P - refused, not a loop
    ContentStructureDocument document({ H::A });
    const int d = document.addElement("Document");
    const int s = document.addElement("Sect", d);
    const int v = document.addElement("Div", s);
    const int p = document.addElement("P", v);
    ContentStructureFixture fixture(document.build());
    fixture.load();
    const PDFContentStructureModelPointer model = fixture.model();
    const ElementId section = fixture.element(document.element(s));

    for (const int target : { s, v, p })
    {
        QString errorText;
        QVERIFY(!fixture.execute(PDFContentStructureCommands::createMoveTag({ section }, fixture.element(document.element(target)), -1), &errorText));
        QCOMPARE(errorText, QStringLiteral("A tag cannot be moved into itself."));
        QCOMPARE(fixture.model(), model);
    }

    // Two elements, the parent below the second one
    QString errorText;
    QVERIFY(!fixture.execute(PDFContentStructureCommands::createMoveTag({ fixture.element(document.element(p)), fixture.element(document.element(v)) }, fixture.element(document.element(p)), -1), &errorText));
    QCOMPARE(errorText, QStringLiteral("A tag cannot be moved into itself."));
}

void ContentStructureTest::moveSamePlace()
{
    using H = ContentStructureTestHelper;
    ContentStructureDocument document({ H::A });
    const int d = document.addElement("Document");
    const int a = document.addElement("P", d);
    const int b = document.addElement("H1", d);
    document.addElement("H2", d);
    ContentStructureFixture fixture(document.build());
    fixture.load();
    const ElementId parent = fixture.element(document.element(d));
    const ElementId first = fixture.element(document.element(a));
    const ElementId second = fixture.element(document.element(b));
    const PDFContentStructureModelPointer model = fixture.model();

    // [P, H1, H2]: H1 at the index 1 of [P, H2]; P and H1 at the index 0 of [H2]; H2 behind the last one - each is
    // where it stands
    const std::vector<PDFContentCommandPointer> same = { PDFContentStructureCommands::createMoveTag({ second }, parent, 1),
                                                         PDFContentStructureCommands::createMoveTag({ second, first }, parent, 0),
                                                         PDFContentStructureCommands::createMoveTag({ fixture.element(document.element(b + 1)) }, parent, -1) };
    for (const PDFContentCommandPointer& command : same)
    {
        QString errorText;
        QVERIFY(!fixture.execute(command, &errorText));
        QVERIFY(command->isRefusedAsUnchanged());
        QCOMPARE(errorText, QStringLiteral("There is nothing to change."));
        QCOMPARE(fixture.model(), model);
        QVERIFY(PDFContentStructureCommands::getMovedTags(command).empty());
    }
    QVERIFY(!fixture.session()->getUndoStack()->canUndo());

    // One place further it is a move
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createMoveTag({ second }, parent, 2), &errorText), qPrintable(errorText));
    QCOMPARE(H::children(*fixture.model(), parent), QByteArray("P H2 H1"));
}

void ContentStructureTest::moveTwo()
{
    using H = ContentStructureTestHelper;

    // Document > [Sect > Div, P, H1, H2]: P and H2 under Sect at 0 - [P, H2, Div], following each other in the order
    // of the tree, whatever order they are named in
    ContentStructureDocument document({ H::A });
    const int d = document.addElement("Document");
    const int s = document.addElement("Sect", d);
    document.addElement("Div", s);
    const int a = document.addElement("P", d);
    document.addElement("H1", d);
    const int c = document.addElement("H2", d);
    {
        ContentStructureFixture fixture(document.build());
        fixture.load();
        const ElementId section = fixture.element(document.element(s));
        const ElementId first = fixture.element(document.element(a));
        const ElementId second = fixture.element(document.element(c));

        const PDFContentCommandPointer command = PDFContentStructureCommands::createMoveTag({ second, first }, section, 0);
        QString errorText;
        QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
        QCOMPARE(H::children(*fixture.model(), section), QByteArray("P H2 Div"));
        QCOMPARE(H::children(*fixture.model(), fixture.element(document.element(d))), QByteArray("Sect H1"));
        QCOMPARE(PDFContentStructureCommands::getMovedTags(command), (std::vector<ElementId>{ first, second }));
        QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(1));
    }

    // Inside of their own parent: the place counts the children without BOTH - [Sect, H1] with P and H2 at 1 and at
    // the end
    {
        ContentStructureFixture fixture(document.build());
        fixture.load();
        const ElementId parent = fixture.element(document.element(d));
        const std::vector<ElementId> moved = { fixture.element(document.element(c)), fixture.element(document.element(a)) };

        QString errorText;
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createMoveTag(moved, parent, 2), &errorText), qPrintable(errorText));
        QCOMPARE(H::children(*fixture.model(), parent), QByteArray("Sect H1 P H2"));
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createMoveTag(moved, parent, 1), &errorText), qPrintable(errorText));
        QCOMPARE(H::children(*fixture.model(), parent), QByteArray("Sect P H2 H1"));
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createMoveTag(moved, parent, 0), &errorText), qPrintable(errorText));
        QCOMPARE(H::children(*fixture.model(), parent), QByteArray("P H2 Sect H1"));
        QVERIFY(!fixture.execute(PDFContentStructureCommands::createMoveTag(moved, parent, 3), &errorText));
        QCOMPARE(errorText, QStringLiteral("The place among the children of the tag is not valid."));
    }

    // An element below another one of the list moves with it
    {
        ContentStructureFixture fixture(document.build());
        fixture.load();
        const ElementId section = fixture.element(document.element(s));
        const ElementId inner = fixture.element(document.element(s + 1));
        const ElementId target = fixture.element(document.element(a));

        const PDFContentCommandPointer command = PDFContentStructureCommands::createMoveTag({ inner, section }, target, -1);
        QString errorText;
        QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
        QCOMPARE(H::children(*fixture.model(), target), QByteArray("Sect"));
        QCOMPARE(H::children(*fixture.model(), section), QByteArray("Div"));
        QCOMPARE(PDFContentStructureCommands::getMovedTags(command), std::vector<ElementId>{ section });
    }
}

void ContentStructureTest::moveSharedElement()
{
    using H = ContentStructureTestHelper;

    // A hostile file: H1 is in /K of Document AND of Sect. The model keeps one parent (the first found) and the
    // other one names it as a foreign child; the move changes the parent the model knows and ends.
    ContentStructureDocument document({ H::A });
    const int d = document.addElement("Document");
    const int s = document.addElement("Sect", d);
    const int g = document.addElement("H1", d);
    document.addKid(s, document.elementObject(g));
    const int x = document.addElement("Div", d);
    ContentStructureFixture fixture(document.build());
    fixture.load();
    QVERIFY(fixture.model());

    const ElementId shared = fixture.element(document.element(g));
    const ElementId target = fixture.element(document.element(x));
    const ElementId known = fixture.model()->getElement(shared)->parent;
    QVERIFY(known == fixture.element(document.element(d)) || known == fixture.element(document.element(s)));

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createMoveTag({ shared }, target, 0), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.model()->getElement(shared)->parent, target);
    QCOMPARE(H::children(*fixture.model(), target), QByteArray("H1"));
    QVERIFY(!H::children(*fixture.model(), known).contains("H1"));

    // And back by undo: the model is the one before
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.model()->getElement(shared)->parent, known);
}

void ContentStructureTest::setType()
{
    using H = ContentStructureTestHelper;

    // /S of P becomes H1: 14.7.5.2 - the tag of a sequence "should be the same as the structure type" of its
    // element, so the BDC operator of the loaded page is rewritten; a page, which is not loaded, keeps its tag
    const QByteArray tagged = "/P << /MCID 0 >> BDC " + H::A + " EMC";
    ContentStructureDocument document({ tagged, tagged });
    const int d = document.addElement("Document");
    const int e = document.addElement("P", d, 0);
    document.addContent(e, 0, 0);
    document.addContent(e, 1, 0, true);
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();
    const ElementId element = fixture.element(document.element(e));

    PDFContentStructureProperties properties;
    properties.type = QByteArray("H1");
    const PDFContentCommandPointer command = PDFContentStructureCommands::createSetTagProperties({ element }, properties);
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));

    QCOMPARE(fixture.model()->getElement(element)->type, QByteArray("H1"));
    QCOMPARE(fixture.model()->getElement(element)->standardType, QByteArray("H1"));
    QCOMPARE(fixture.written(key), H::tokens("/H1 << /MCID 0 >> BDC " + H::A + " EMC"));
    QCOMPARE(PDFContentStructureCommands::getChangedTags(command), std::vector<ElementId>{ element });
    QCOMPARE(command->getChange().containers, std::vector<PDFContentContainerKey>{ key });
    QVERIFY(!fixture.container(fixture.session()->getPageKey(1)));

    // The MCID and the structure of the content did not change
    QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("H1"));
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(1));

    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.written(key), H::tokens(tagged));
    QCOMPARE(fixture.model()->getElement(element)->type, QByteArray("P"));

    // Refused: the root, a type, which is no name
    QVERIFY(!fixture.execute(PDFContentStructureCommands::createSetTagProperties({ ElementId(0) }, properties), &errorText));
    QCOMPARE(errorText, QStringLiteral("The properties of the root of the tags cannot be changed."));
    properties.type = QByteArray("Two Words");
    QVERIFY(!fixture.execute(PDFContentStructureCommands::createSetTagProperties({ element }, properties), &errorText));
    QCOMPARE(errorText, QStringLiteral("The type of the tag is not a valid name."));
    QCOMPARE(fixture.written(key), H::tokens(tagged));
}

void ContentStructureTest::setTypeRoleMapped()
{
    using H = ContentStructureTestHelper;

    // /RoleMap << /Para /P >> (14.7.3): the type is written as it is given, the standard type follows the map; the
    // tag of the BDC operator is /S as written (the reader maps it by the same role map)
    ContentStructureDocument document({ "/H1 << /MCID 0 >> BDC " + H::A + " EMC" });
    const int d = document.addElement("Document");
    const int e = document.addElement("H1", d, 0);
    document.addContent(e, 0, 0);
    document.setRootEntries({ { "RoleMap", Documents::createDictionaryObject({ { "Para", PDFObject::createName("P") } }) } });
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey key = fixture.load();
    const ElementId element = fixture.element(document.element(e));

    PDFContentStructureProperties properties;
    properties.type = QByteArray("Para");
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createSetTagProperties({ element }, properties), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.model()->getElement(element)->type, QByteArray("Para"));
    QCOMPARE(fixture.model()->getElement(element)->standardType, QByteArray("P"));
    QCOMPARE(fixture.written(key), H::tokens("/Para << /MCID 0 >> BDC " + H::A + " EMC"));

    // TagContent into the element writes /S as written too
    ContentStructureDocument other({ H::A });
    const int otherElement = other.addElement("Para", other.addElement("Document"));
    other.setRootEntries({ { "RoleMap", Documents::createDictionaryObject({ { "Para", PDFObject::createName("P") } }) } });
    ContentStructureFixture otherFixture(other.build());
    const PDFContentContainerKey otherKey = otherFixture.load();
    QVERIFY2(otherFixture.execute(PDFContentStructureCommands::createTagContent({ otherFixture.reference(otherKey, Kind::Path, 0) }, otherFixture.element(other.element(otherElement)), -1), &errorText), qPrintable(errorText));
    QCOMPARE(otherFixture.written(otherKey), H::tokens("/Para << /MCID 0 >> BDC " + H::A + " EMC"));
}

void ContentStructureTest::setEmptyRemoves()
{
    using H = ContentStructureTestHelper;
    ContentStructureDocument document({ H::A });
    const int d = document.addElement("Document");
    const int e = document.addElement("Figure", d, -1, { { "T", PDFObject::createString("Title") }, { "Alt", PDFObject::createString("Square") } });
    ContentStructureFixture fixture(document.build());
    fixture.load();
    const ElementId element = fixture.element(document.element(e));
    QCOMPARE(fixture.model()->getElement(element)->title.value_or(QString()), QStringLiteral("Title"));

    // An EMPTY text removes the key; the texts given are set; the others stay
    PDFContentStructureProperties properties;
    properties.title = QString();
    properties.actualText = QStringLiteral("A square");
    properties.expandedText = QStringLiteral("Expanded");
    properties.language = QStringLiteral("en-US");
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createSetTagProperties({ element }, properties), &errorText), qPrintable(errorText));

    const PDFContentStructureElement* changed = fixture.model()->getElement(element);
    QVERIFY(!changed->title.has_value());
    QCOMPARE(changed->alternateText.value_or(QString()), QStringLiteral("Square"));
    QCOMPARE(changed->actualText.value_or(QString()), QStringLiteral("A square"));
    QCOMPARE(changed->expandedText.value_or(QString()), QStringLiteral("Expanded"));
    QCOMPARE(changed->language.value_or(QString()), QStringLiteral("en-US"));
}

void ContentStructureTest::setTooLong()
{
    using H = ContentStructureTestHelper;
    ContentStructureParagraph paragraph({ H::A }, { });
    ContentStructureFixture fixture(paragraph.document.build());
    fixture.load();
    const ElementId e = fixture.element(paragraph.document.element(paragraph.E));
    const PDFContentStructureModelPointer model = fixture.model();

    PDFContentStructureProperties properties;
    properties.alternateText = QString(PDFContentStructureModel::MAXIMUM_TEXT_LENGTH + 1, QLatin1Char('x'));
    QString errorText;
    QVERIFY(!fixture.execute(PDFContentStructureCommands::createSetTagProperties({ e }, properties), &errorText));
    QCOMPARE(errorText, QStringLiteral("The text of a tag is longer than 65536 characters."));
    QCOMPARE(fixture.model(), model);

    properties.alternateText = QString(PDFContentStructureModel::MAXIMUM_TEXT_LENGTH, QLatin1Char('x'));
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createSetTagProperties({ e }, properties), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.model()->getElement(e)->alternateText.value_or(QString()).size(), qsizetype(65536));
}

void ContentStructureTest::setUnchanged()
{
    using H = ContentStructureTestHelper;
    ContentStructureDocument document({ "/Figure << /MCID 0 >> BDC " + H::A + " EMC" });
    const int d = document.addElement("Document");
    const int e = document.addElement("Figure", d, 0, { { "Alt", PDFObject::createString("Square") } });
    document.addContent(e, 0, 0);
    ContentStructureFixture fixture(document.build());
    fixture.load();
    const ElementId element = fixture.element(document.element(e));
    const PDFContentStructureModelPointer model = fixture.model();

    // Every value equal to what the element has (an empty text for a key it does not have): refused as unchanged
    PDFContentStructureProperties properties;
    properties.type = QByteArray("Figure");
    properties.alternateText = QStringLiteral("Square");
    properties.title = QString();
    const PDFContentCommandPointer command = PDFContentStructureCommands::createSetTagProperties({ element }, properties);
    QString errorText;
    QVERIFY(!fixture.execute(command, &errorText));
    QVERIFY(command->isRefusedAsUnchanged());
    QCOMPARE(errorText, QStringLiteral("There is nothing to change."));
    QCOMPARE(fixture.model(), model);
    QVERIFY(!fixture.session()->getUndoStack()->canUndo());
    QVERIFY(PDFContentStructureCommands::getChangedTags(command).empty());

    // No property at all
    const PDFContentCommandPointer empty = PDFContentStructureCommands::createSetTagProperties({ element }, PDFContentStructureProperties());
    QVERIFY(!fixture.execute(empty, &errorText));
    QVERIFY(empty->isRefusedAsUnchanged());
}

void ContentStructureTest::setTwoElements()
{
    using H = ContentStructureTestHelper;
    ContentStructureDocument document({ H::A });
    const int d = document.addElement("Document");
    const int a = document.addElement("P", d, -1, { { "T", PDFObject::createString("Same") } });
    const int b = document.addElement("P", d);
    ContentStructureFixture fixture(document.build());
    fixture.load();
    const ElementId first = fixture.element(document.element(a));
    const ElementId second = fixture.element(document.element(b));

    // The title of two elements in ONE step; the first one has it already - only the second one is changed
    PDFContentStructureProperties properties;
    properties.title = QStringLiteral("Same");
    const PDFContentCommandPointer command = PDFContentStructureCommands::createSetTagProperties({ first, second }, properties);
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.model()->getElement(second)->title.value_or(QString()), QStringLiteral("Same"));
    QCOMPARE(PDFContentStructureCommands::getChangedTags(command), std::vector<ElementId>{ second });
    QVERIFY(!fixture.model()->getElement(first)->isModified);
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(1));

    properties.title = QStringLiteral("Other");
    const PDFContentCommandPointer both = PDFContentStructureCommands::createSetTagProperties({ first, second }, properties);
    QVERIFY2(fixture.execute(both, &errorText), qPrintable(errorText));
    QCOMPARE(PDFContentStructureCommands::getChangedTags(both), (std::vector<ElementId>{ first, second }));
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(2));

    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.model()->getElement(first)->title.value_or(QString()), QStringLiteral("Same"));
    QCOMPARE(fixture.model()->getElement(second)->title.value_or(QString()), QStringLiteral("Same"));
}

// ---------------------------------------------------------------------------------------------------------------------
//  Contracts 1 and 11: a structure command in the undo stack and in a script
// ---------------------------------------------------------------------------------------------------------------------

void ContentStructureTest::undoRedoEach()
{
    using H = ContentStructureTestHelper;

    // One row per command: after undo the content streams and the model equal the originals (isEqual, and the
    // version of the model is the one before), after redo those after the command
    struct Check
    {
        static QString run(ContentStructureFixture& fixture, const std::vector<PDFContentContainerKey>& keys, const PDFContentCommandPointer& command)
        {
            std::vector<QByteArray> contentBefore;
            std::vector<PDFInteger> keysBefore;
            for (const PDFContentContainerKey& key : keys)
            {
                contentBefore.push_back(fixture.written(key));
                keysBefore.push_back(fixture.container(key)->getStructuralParentKey());
            }
            const PDFContentStructureModelPointer modelBefore = fixture.model();

            QString errorText;
            if (!command || !fixture.execute(command, &errorText))
            {
                return QStringLiteral("refused: %1").arg(errorText);
            }

            std::vector<QByteArray> contentAfter;
            for (const PDFContentContainerKey& key : keys)
            {
                contentAfter.push_back(fixture.written(key));
            }
            const PDFContentStructureModelPointer modelAfter = fixture.model();
            if (contentAfter == contentBefore && modelAfter == modelBefore)
            {
                return QStringLiteral("the command changed nothing");
            }

            if (!fixture.session()->undo().has_value())
            {
                return QStringLiteral("no undo");
            }
            for (size_t i = 0; i < keys.size(); ++i)
            {
                if (fixture.written(keys[i]) != contentBefore[i] || fixture.container(keys[i])->getStructuralParentKey() != keysBefore[i])
                {
                    return QStringLiteral("the content after undo differs");
                }
            }
            if (!fixture.model()->isEqual(*modelBefore) || fixture.model()->getVersion() != modelBefore->getVersion())
            {
                return QStringLiteral("the model after undo differs");
            }

            if (!fixture.session()->redo().has_value())
            {
                return QStringLiteral("no redo");
            }
            for (size_t i = 0; i < keys.size(); ++i)
            {
                if (fixture.written(keys[i]) != contentAfter[i])
                {
                    return QStringLiteral("the content after redo differs");
                }
            }
            if (!fixture.model()->isEqual(*modelAfter) || fixture.model()->getVersion() != modelAfter->getVersion())
            {
                return QStringLiteral("the model after redo differs");
            }
            return QString();
        }
    };

    const QByteArray sequence = "/P << /MCID 0 >> BDC " + H::A + " " + H::B + " " + H::C + " EMC";

    // TagContent: the middle of a sequence into a new element (a split, a new element, an attached content)
    {
        ContentStructureParagraph paragraph({ sequence });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        QCOMPARE(Check::run(fixture, { key }, PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 1) }, QByteArray("H1"))), QString());
    }

    // TagContent into an element on a page without a key (the key of the page is a part of the step)
    {
        ContentStructureDocument document({ H::A });
        const int e = document.addElement("P", document.addElement("Document"));
        document.setPageKey(0, -1);
        ContentStructureFixture fixture(document.build());
        const PDFContentContainerKey key = fixture.load();
        QCOMPARE(Check::run(fixture, { key }, PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0) }, fixture.element(document.element(e)), -1)), QString());
    }

    // Untag and MarkArtifact
    {
        ContentStructureParagraph paragraph({ sequence });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        QCOMPARE(Check::run(fixture, { key }, PDFContentStructureCommands::createUntag({ fixture.reference(key, Kind::Path, 1) })), QString());
        QCOMPARE(Check::run(fixture, { key }, PDFContentStructureCommands::createMarkArtifact({ fixture.reference(key, Kind::Path, 0) }, QByteArray("Layout"), QByteArray())), QString());
    }

    // AddTag, MoveTag, SetTagProperties (with the tag of the loaded page), DeleteTag (with the wraps of the loaded page)
    {
        ContentStructureRemoval removal;
        ContentStructureFixture fixture(removal.document.build());
        const PDFContentContainerKey key = fixture.load();
        const ElementId d = fixture.element(removal.document.element(removal.D));
        const ElementId e = fixture.element(removal.document.element(removal.E));
        const ElementId f = fixture.element(removal.document.element(removal.F));

        QCOMPARE(Check::run(fixture, { key }, PDFContentStructureCommands::createAddTag(e, 0, QByteArray("Figure"))), QString());
        QCOMPARE(Check::run(fixture, { key }, PDFContentStructureCommands::createMoveTag({ f }, d, 0)), QString());

        PDFContentStructureProperties properties;
        properties.type = QByteArray("Div");
        properties.title = QStringLiteral("Title");
        QCOMPARE(Check::run(fixture, { key }, PDFContentStructureCommands::createSetTagProperties({ e, f }, properties)), QString());
        QCOMPARE(Check::run(fixture, { key }, PDFContentStructureCommands::createDeleteTag({ e }, Change::Removal::DetachContent)), QString());
        QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(4));
    }
}

void ContentStructureTest::noMerge()
{
    using H = ContentStructureTestHelper;
    ContentStructureParagraph paragraph({ H::A }, { });
    ContentStructureFixture fixture(paragraph.document.build());
    fixture.load();
    const ElementId e = fixture.element(paragraph.document.element(paragraph.E));

    // Two SetTagProperties of the same element right after each other are two steps (a structure command is never
    // merged with its neighbor)
    PDFContentStructureProperties properties;
    properties.title = QStringLiteral("First");
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createSetTagProperties({ e }, properties), &errorText), qPrintable(errorText));
    properties.title = QStringLiteral("Second");
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createSetTagProperties({ e }, properties), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(2));

    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.model()->getElement(e)->title.value_or(QString()), QStringLiteral("First"));
    QVERIFY(fixture.session()->undo().has_value());
    QVERIFY(!fixture.model()->getElement(e)->title.has_value());
}

void ContentStructureTest::scriptWithoutGui()
{
    using H = ContentStructureTestHelper;

    // zadani.md 12.7: every command is created from values only and runs in a session nobody shows - no canvas, no
    // selection, no widget. Each of the seven commands from its JSON form (contract 11), on two pages; toJson of
    // the command read gives the form back.
    ContentStructureDocument document({ H::A + " " + H::B, H::A });
    const int d = document.addElement("Document");
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey first = fixture.load(0);
    const PDFContentContainerKey second = fixture.load(1);
    const QString documentText = fixture.model()->getElementText(fixture.element(document.element(d)));
    QVERIFY(documentText.startsWith(QStringLiteral("tag:")));

    const QString firstA = H::id(fixture.reference(first, Kind::Path, 0));
    const QString firstB = H::id(fixture.reference(first, Kind::Path, 1));
    const QString secondA = H::id(fixture.reference(second, Kind::Path, 0));

    const QList<QJsonObject> script = {
        QJsonObject{ { "type", "tag" }, { "ids", QJsonArray{ firstA } }, { "tagType", "P" } },
        QJsonObject{ { "type", "tag" }, { "ids", QJsonArray{ secondA } }, { "tag", "tag:new1" } },
        QJsonObject{ { "type", "mark_artifact" }, { "ids", QJsonArray{ firstB } }, { "artifact", "Pagination" }, { "subtype", "Footer" } },
        QJsonObject{ { "type", "add_tag" }, { "parent", documentText }, { "tagType", "Sect" }, { "index", 0 } },
        QJsonObject{ { "type", "move_tag" }, { "tags", QJsonArray{ "tag:new1" } }, { "parent", "tag:new2" }, { "index", 0 } },
        QJsonObject{ { "type", "set_tag_properties" }, { "tags", QJsonArray{ "tag:new1" } }, { "tagType", "H1" }, { "title", "Title" } },
        QJsonObject{ { "type", "untag" }, { "ids", QJsonArray{ secondA } } },
        QJsonObject{ { "type", "delete_tag" }, { "tags", QJsonArray{ "tag:new2" } }, { "mode", "children" } } };

    for (qsizetype i = 0; i < script.size(); ++i)
    {
        std::vector<QString> errors;
        const PDFContentCommandPointer command = PDFContentCommandFactory::fromJson(script[i], fixture.session(), QStringLiteral("items[%1]").arg(i), &errors);
        QVERIFY2(command, errors.empty() ? "no error" : qPrintable(errors.front()));
        QCOMPARE(command->toJson(), script[i]);

        QString errorText;
        QVERIFY2(fixture.execute(command, &errorText), qPrintable(QStringLiteral("%1: %2").arg(i).arg(errorText)));
        QCOMPARE(command->toJson(), script[i]);     // The same form after the command was applied
    }

    // The page 0: A in the sequence of the element (retyped to H1), B a footer; the page 1: A bare again
    QCOMPARE(fixture.written(first), H::tokens("/H1 << /MCID 0 >> BDC " + H::A + " EMC /Artifact << /Type /Pagination /Subtype /Footer >> BDC " + H::B + " EMC"));
    QCOMPARE(fixture.written(second), H::tokens(H::A));

    const PDFContentStructureModelPointer model = fixture.model();
    const ElementId documentElement = fixture.element(document.element(d));
    QCOMPARE(H::children(*model, documentElement), QByteArray("H1"));
    const ElementId heading = model->parseElementText(QStringLiteral("tag:new1"));
    QVERIFY(heading > 0);
    QCOMPARE(model->getElement(heading)->parent, documentElement);
    QCOMPARE(model->getElement(heading)->title.value_or(QString()), QStringLiteral("Title"));
    QCOMPARE(H::children(*model, heading), QByteArray("0"));
    QCOMPARE(H::parentTree(*model, 0), QByteArray("H1"));
    QCOMPARE(H::parentTree(*model, 1), QByteArray("-"));
    QCOMPARE(model->parseElementText(QStringLiteral("tag:new2")), ElementId(-1));      // Removed
    QCOMPARE(model->getAddedAndRemovedElementCounts(), std::make_pair(PDFInteger(1), PDFInteger(0)));
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(8));

    // Every step can be taken back: the document is as it was
    while (fixture.session()->getUndoStack()->canUndo())
    {
        QVERIFY(fixture.session()->undo().has_value());
    }
    QCOMPARE(fixture.written(first), H::tokens(H::A + " " + H::B));
    QCOMPARE(fixture.written(second), H::tokens(H::A));
    QVERIFY(!fixture.model()->isModified());
    QCOMPARE(fixture.model()->getElements().size(), size_t(2));
}

void ContentStructureTest::structureNotReadable()
{
    using H = ContentStructureTestHelper;

    // /StructTreeRoot of the catalog is no dictionary: the model cannot be read. A first tagging would replace what
    // is there, so every structure command is refused with the text of contract 1.
    PDFDocument plain = Documents::createDocument(H::A, &Documents::createNoResources);
    PDFDocumentBuilder builder(&plain);
    builder.mergeTo(builder.getCatalogReference(), Documents::createDictionaryObject({ { "StructTreeRoot", PDFObject::createInteger(5) } }));
    ContentStructureFixture fixture(builder.build());
    const PDFContentContainerKey key = fixture.load();
    QVERIFY(fixture.model() && !fixture.model()->isComplete());
    const PDFContentNodeReference path = fixture.reference(key, Kind::Path, 0);

    PDFContentStructureProperties properties;
    properties.title = QStringLiteral("T");
    const std::vector<PDFContentCommandPointer> commands = { PDFContentStructureCommands::createTagContent({ path }, QByteArray("P")),
                                                             PDFContentStructureCommands::createTagContent({ path }, ElementId(1), -1),
                                                             PDFContentStructureCommands::createUntag({ path }),
                                                             PDFContentStructureCommands::createMarkArtifact({ path }, QByteArray(), QByteArray()),
                                                             PDFContentStructureCommands::createAddTag(0, -1, QByteArray("Document")),
                                                             PDFContentStructureCommands::createDeleteTag({ ElementId(1) }, Change::Removal::DetachContent),
                                                             PDFContentStructureCommands::createMoveTag({ ElementId(1) }, 0, 0),
                                                             PDFContentStructureCommands::createSetTagProperties({ ElementId(1) }, properties) };
    for (const PDFContentCommandPointer& command : commands)
    {
        QString errorText;
        QVERIFY(command);
        QVERIFY(!fixture.execute(command, &errorText));
        QCOMPARE(errorText, QStringLiteral("The tags of the document cannot be read."));
        QVERIFY(!command->isRefusedAsUnchanged());
        QCOMPARE(fixture.written(key), H::tokens(H::A));
    }
    QVERIFY(!fixture.session()->getUndoStack()->canUndo());
}

void ContentStructureTest::structureNotReadableKeepsCommandsOfE0()
{
    using H = ContentStructureTestHelper;
    using Factory = PDFContentCommandFactory;

    // /StructTreeRoot of the catalog is a reference to nothing (a tool removed the tags and left the entry). The
    // structure commands are refused (structureNotReadable); the commands of stage E0 work as on a document without
    // tags (zadani_jadro.md 4.12, "Konzistence od E0", rows 2, 3, 4, 6, 11): a Delete of the last content of a sequence
    // removes its wrap, Clear Page removes everything, a reorder out of a sequence splits it - as before stage E5.
    const QByteArray content = "/Span << /MCID 0 >> BDC " + H::A + " EMC /Span << /MCID 1 >> BDC " + H::B + " " + H::C + " EMC";
    auto createDocument = [&content](bool isDangling)
    {
        PDFDocument plain = Documents::createDocument(content, &Documents::createNoResources);
        if (!isDangling)
        {
            return plain;
        }

        PDFDocumentBuilder builder(&plain);
        builder.mergeTo(builder.getCatalogReference(), Documents::createDictionaryObject({ { "StructTreeRoot", PDFObject::createReference(PDFObjectReference(9999, 0)) } }));
        return builder.build();
    };

    using Command = std::function<PDFContentCommandPointer(ContentStructureFixture&, const PDFContentContainerKey&)>;
    const std::vector<std::pair<Command, QByteArray>> commands = {
        { [](ContentStructureFixture& fixture, const PDFContentContainerKey& key) { return Factory::createDelete({ fixture.reference(key, Kind::Path, 0) }); },
          H::tokens("/Span << /MCID 1 >> BDC " + H::B + " " + H::C + " EMC") },
        { [](ContentStructureFixture&, const PDFContentContainerKey& key) { return Factory::createClearPage(key); },
          H::tokens(QByteArray()) },
        { [](ContentStructureFixture& fixture, const PDFContentContainerKey& key) { return Factory::createReorder({ fixture.reference(key, Kind::Path, 1) }, fixture.root(key), -1, Factory::ReorderMode::KeepLayerAndTag); },
          QByteArray() } };

    for (const auto& item : commands)
    {
        // The document without the entry gives what the commands of stage E0 do
        ContentStructureFixture plainFixture(createDocument(false));
        const PDFContentContainerKey plainKey = plainFixture.load();
        QString errorText;
        QVERIFY2(plainFixture.execute(item.first(plainFixture, plainKey), &errorText), qPrintable(errorText));
        const QByteArray expected = item.second.isEmpty() ? plainFixture.written(plainKey) : item.second;
        QCOMPARE(plainFixture.written(plainKey), expected);

        ContentStructureFixture fixture(createDocument(true));
        const PDFContentContainerKey key = fixture.load();
        const PDFContentStructureModelPointer model = fixture.model();
        QVERIFY(model && model->isEmpty() && !model->isComplete());

        QVERIFY2(fixture.execute(item.first(fixture, key), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), expected);
        QVERIFY(fixture.session()->getUndoStack()->canUndo());
        QVERIFY(fixture.model()->isEmpty());

        // The structure commands are still refused
        QVERIFY(!fixture.execute(PDFContentStructureCommands::createAddTag(0, -1, QByteArray("Document")), &errorText));
        QCOMPARE(errorText, QStringLiteral("The tags of the document cannot be read."));
    }

    // The reorder of one of two contents of a sequence splits it (the moved node keeps a sequence of its own): two
    // marked contents with an MCID after it, as on the document without the entry
    ContentStructureFixture fixture(createDocument(true));
    const PDFContentContainerKey key = fixture.load();
    QString errorText;
    QVERIFY2(fixture.execute(Factory::createReorder({ fixture.reference(key, Kind::Path, 1) }, fixture.root(key), -1, Factory::ReorderMode::KeepLayerAndTag), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.mcids(key).size(), size_t(3));
}

void ContentStructureTest::jsonRoundTrip()
{
    using H = ContentStructureTestHelper;

    // Contract 11: fromJson(toJson(c)) equals c - the forms the script of scriptWithoutGui does not have
    ContentStructureTable table;
    table.document.addElementEntries(table.H1, { { "ID", PDFObject::createString("h1") } });
    ContentStructureFixture fixture(table.document.build());
    const PDFContentContainerKey key = fixture.load();
    const PDFContentStructureModelPointer model = fixture.model();
    const QString path = H::id(fixture.reference(key, Kind::Path, 0));
    const QString cell = model->getElementText(fixture.element(table.document.element(table.D1)));
    const QString header = model->getElementText(fixture.element(table.document.element(table.H1)));
    const QString otherHeader = model->getElementText(fixture.element(table.document.element(table.H2)));
    const QString row = model->getElementText(fixture.element(table.document.element(table.R2)));

    const QList<QJsonObject> objects = {
        QJsonObject{ { "type", "tag" }, { "ids", QJsonArray{ path } }, { "tag", cell }, { "index", 0 } },
        QJsonObject{ { "type", "tag" }, { "ids", QJsonArray{ path } }, { "tag", cell } },
        QJsonObject{ { "type", "tag" }, { "ids", QJsonArray{ path } }, { "tagType", "Figure" } },
        QJsonObject{ { "type", "untag" }, { "ids", QJsonArray{ path } } },
        QJsonObject{ { "type", "mark_artifact" }, { "ids", QJsonArray{ path } } },
        QJsonObject{ { "type", "mark_artifact" }, { "ids", QJsonArray{ path } }, { "artifact", "Layout" } },
        QJsonObject{ { "type", "add_tag" }, { "parent", "root" }, { "tagType", "Sect" } },
        QJsonObject{ { "type", "add_tag" }, { "parent", row }, { "tagType", "TD" }, { "index", 1 } },
        QJsonObject{ { "type", "delete_tag" }, { "tags", QJsonArray{ cell, header } }, { "mode", "content" } },
        QJsonObject{ { "type", "delete_tag" }, { "tags", QJsonArray{ cell } }, { "mode", "children" } },
        QJsonObject{ { "type", "delete_tag" }, { "tags", QJsonArray{ cell } }, { "mode", "subtree" } },
        QJsonObject{ { "type", "move_tag" }, { "tags", QJsonArray{ cell } }, { "parent", row }, { "index", -1 } },
        QJsonObject{ { "type", "set_tag_properties" }, { "tags", QJsonArray{ cell, header } }, { "tagType", "TH" }, { "title", "T" }, { "alt", "" }, { "actualText", "A" },
                     { "expanded", "E" }, { "lang", "cs" }, { "rowSpan", 2 }, { "colSpan", 3 }, { "headers", QJsonArray{ header, otherHeader } } },
        QJsonObject{ { "type", "set_tag_properties" }, { "tags", QJsonArray{ header } }, { "scope", "column" } },
        QJsonObject{ { "type", "set_tag_properties" }, { "tags", QJsonArray{ header } }, { "scope", "none" }, { "headers", QJsonArray() } } };

    for (const QJsonObject& object : objects)
    {
        std::vector<QString> errors;
        const PDFContentCommandPointer command = PDFContentCommandFactory::fromJson(object, fixture.session(), QStringLiteral("items[0]"), &errors);
        QVERIFY2(command, errors.empty() ? qPrintable(QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact))) : qPrintable(errors.front()));
        QCOMPARE(command->toJson(), object);
        QCOMPARE(QString::fromLatin1(command->getType()), object.value(QStringLiteral("type")).toString());
    }

    // A delete without a mode is "content" (the button Remove Tag); one object by "id"
    std::vector<QString> errors;
    PDFContentCommandPointer command = PDFContentCommandFactory::fromJson(QJsonObject{ { "type", "delete_tag" }, { "tags", QJsonArray{ cell } } }, fixture.session(), QStringLiteral("items[0]"), &errors);
    QVERIFY(command);
    QCOMPARE(command->toJson().value(QStringLiteral("mode")).toString(), QStringLiteral("content"));
    command = PDFContentCommandFactory::fromJson(QJsonObject{ { "type", "untag" }, { "id", path } }, fixture.session(), QStringLiteral("items[0]"), &errors);
    QVERIFY(command);
    QCOMPARE(command->toJson().value(QStringLiteral("ids")).toArray(), QJsonArray{ path });

    // A command made from values gives the same form, once it was computed: the scope and the headers of a cell
    PDFContentStructureProperties properties = H::headers({ { fixture.element(table.document.element(table.H1)), QByteArray() } });
    properties.rowSpan = 2;
    command = PDFContentStructureCommands::createSetTagProperties({ fixture.element(table.document.element(table.D1)) }, properties);
    QString errorText;
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QCOMPARE(command->toJson(), (QJsonObject{ { "type", "set_tag_properties" }, { "tags", QJsonArray{ cell } }, { "rowSpan", 2 }, { "headers", QJsonArray{ header } } }));
}

void ContentStructureTest::jsonErrors()
{
    using H = ContentStructureTestHelper;
    ContentStructureTable table;
    ContentStructureFixture fixture(table.document.build());
    const PDFContentContainerKey key = fixture.load();
    const PDFContentStructureModelPointer model = fixture.model();
    const QString path = H::id(fixture.reference(key, Kind::Path, 0));
    const QString cell = model->getElementText(fixture.element(table.document.element(table.D1)));

    // Each object is refused with an error, which names the path of the operation; the text of the contract, where
    // it gives one
    const std::vector<std::pair<QJsonObject, QString>> refused = {
        { QJsonObject{ { "type", "tag" }, { "ids", QJsonArray{ path } }, { "tag", cell }, { "tagType", "P" } }, QStringLiteral("items[3]: The operation needs exactly one of 'tag' and 'tagType'.") },
        { QJsonObject{ { "type", "tag" }, { "ids", QJsonArray{ path } } }, QStringLiteral("items[3]: The operation needs exactly one of 'tag' and 'tagType'.") },
        { QJsonObject{ { "type", "tag" }, { "ids", QJsonArray{ path } }, { "tagType", "P" }, { "index", 0 } }, QStringLiteral("items[3].index: ") },
        { QJsonObject{ { "type", "tag" }, { "ids", QJsonArray{ path } }, { "tagType", 5 } }, QStringLiteral("items[3].tagType: A name is expected.") },
        { QJsonObject{ { "type", "tag" }, { "ids", QJsonArray{ path } }, { "tag", "tag:999999" } }, QStringLiteral("items[3].tag: The tag does not exist.") },
        { QJsonObject{ { "type", "tag" }, { "tag", cell } }, QStringLiteral("items[3]: ") },
        { QJsonObject{ { "type", "untag" }, { "ids", QJsonArray{ path } }, { "tag", cell } }, QStringLiteral("items[3]: The operation has an unknown key “tag”.") },
        { QJsonObject{ { "type", "mark_artifact" }, { "ids", QJsonArray{ path } }, { "artifact", true } }, QStringLiteral("items[3].artifact: A name is expected.") },
        { QJsonObject{ { "type", "add_tag" }, { "tagType", "P" } }, QStringLiteral("items[3].parent: ") },
        { QJsonObject{ { "type", "add_tag" }, { "parent", cell } }, QStringLiteral("items[3].tagType: A name is expected.") },
        { QJsonObject{ { "type", "add_tag" }, { "parent", cell }, { "tagType", "P" }, { "index", 1.5 } }, QStringLiteral("items[3].index: ") },
        { QJsonObject{ { "type", "delete_tag" }, { "tags", QJsonArray{ cell } }, { "mode", "all" } }, QStringLiteral("items[3].mode: The mode \"content\", \"children\" or \"subtree\" is expected.") },
        { QJsonObject{ { "type", "delete_tag" }, { "tags", cell } }, QStringLiteral("items[3].tags: A list of tags is expected.") },
        { QJsonObject{ { "type", "delete_tag" }, { "tags", QJsonArray() } }, QStringLiteral("items[3].tags: A list of tags is expected.") },
        { QJsonObject{ { "type", "delete_tag" }, { "tags", QJsonArray{ cell, "layer:1" } } }, QStringLiteral("items[3].tags[1]: The tag does not exist.") },
        { QJsonObject{ { "type", "move_tag" }, { "tags", QJsonArray{ cell } }, { "parent", "root" } }, QStringLiteral("items[3].index: ") },
        { QJsonObject{ { "type", "move_tag" }, { "tags", QJsonArray{ cell } }, { "index", 0 } }, QStringLiteral("items[3].parent: ") },
        { QJsonObject{ { "type", "set_tag_properties" }, { "tags", QJsonArray{ cell } } }, QStringLiteral("items[3]: The operation names no property of the tags to change.") },
        { QJsonObject{ { "type", "set_tag_properties" }, { "tags", QJsonArray{ cell } }, { "headers", QJsonArray{ "tag:999999" } } }, QStringLiteral("items[3].headers[0]: The tag does not exist.") },
        { QJsonObject{ { "type", "set_tag_properties" }, { "tags", QJsonArray{ cell } }, { "headers", QJsonArray{ 5 } } }, QStringLiteral("items[3].headers[0]: ") },
        { QJsonObject{ { "type", "set_tag_properties" }, { "tags", QJsonArray{ cell } }, { "scope", "diagonal" } }, QStringLiteral("items[3].scope: ") },
        { QJsonObject{ { "type", "set_tag_properties" }, { "tags", QJsonArray{ cell } }, { "rowSpan", "2" } }, QStringLiteral("items[3].rowSpan: A whole number is expected.") },
        { QJsonObject{ { "type", "set_tag_properties" }, { "tags", QJsonArray{ cell } }, { "title", 1 } }, QStringLiteral("items[3].title: A text is expected.") } };

    for (const auto& item : refused)
    {
        std::vector<QString> errors;
        const PDFContentCommandPointer command = PDFContentCommandFactory::fromJson(item.first, fixture.session(), QStringLiteral("items[3]"), &errors);
        const QByteArray text = QJsonDocument(item.first).toJson(QJsonDocument::Compact);
        QVERIFY2(!command, text.constData());
        QVERIFY2(!errors.empty(), text.constData());
        QVERIFY2(std::any_of(errors.cbegin(), errors.cend(), [&item](const QString& error) { return error.startsWith(item.second); }),
                 qPrintable(QStringLiteral("%1 -> %2").arg(QString::fromUtf8(text), errors.front())));
    }
    QCOMPARE(fixture.model(), model);

    // A session, whose structure was not read: an element cannot be named
    ContentStructureFixture unread(table.document.build());
    QVERIFY(unread.loadPage(0).isValid());
    QVERIFY(!unread.session()->getStructure());
    std::vector<QString> errors;
    QVERIFY(!PDFContentCommandFactory::fromJson(QJsonObject{ { "type", "add_tag" }, { "parent", "root" }, { "tagType", "P" } }, unread.session(), QStringLiteral("items[0]"), &errors));
    QCOMPARE(errors, std::vector<QString>{ QStringLiteral("items[0].parent: The tags of the document are not read.") });
}

// ---------------------------------------------------------------------------------------------------------------------
//  The writer of a name tree and of the structure (pdfnametreewriter.h; pdfstructuretreewriter.h, contract 6)
// ---------------------------------------------------------------------------------------------------------------------

void ContentStructureTest::nameTreeBalanced()
{
    // ISO 32000-2, 7.9.6, Table 36: a root has /Names or /Kids and no /Limits; an intermediate node /Kids and /Limits;
    // a leaf /Names and /Limits; /Limits is "the least and greatest keys included in the Names array of a leaf node
    // or in the Names arrays of any leaf nodes that are descendants of an intermediate node". The shape of the
    // contract: 64 keys per leaf, 64 kids per node, every leaf at the same depth.
    auto key = [](int index) -> QByteArray { return QByteArray("k") + QByteArray::number(index).rightJustified(4, '0'); };
    auto createItems = [&key](int count)
    {
        std::map<QByteArray, PDFObject> items;
        for (int i = 0; i < count; ++i)
        {
            items[key(i)] = PDFObject::createInteger(i);
        }
        return items;
    };
    auto limits = [](const PDFDictionary* node) -> QByteArray
    {
        const PDFObject& value = node->get("Limits");
        if (!value.isArray() || value.getArray()->getCount() != 2 || !value.getArray()->getItem(0).isString() || !value.getArray()->getItem(1).isString())
        {
            return QByteArray("<none>");
        }
        return value.getArray()->getItem(0).getString() + " " + value.getArray()->getItem(1).getString();
    };

    // 64 keys: still the root alone
    {
        PDFDocumentBuilder builder;
        const PDFObject root = PDFNameTreeWriter::write(&builder, createItems(64));
        QCOMPARE(root.getDictionary()->getCount(), size_t(1));
        QCOMPARE(root.getDictionary()->get("Names").getArray()->getCount(), size_t(128));
    }

    // 65 keys: two leaves under the root - 64 keys and the last one
    {
        PDFDocumentBuilder builder;
        const PDFObject root = PDFNameTreeWriter::write(&builder, createItems(65));
        QVERIFY(root.isDictionary());
        QCOMPARE(root.getDictionary()->getCount(), size_t(1));
        const PDFObject& kids = root.getDictionary()->get("Kids");
        QVERIFY(kids.isArray());
        QCOMPARE(kids.getArray()->getCount(), size_t(2));

        const PDFObject first = builder.getObject(kids.getArray()->getItem(0));
        const PDFObject second = builder.getObject(kids.getArray()->getItem(1));
        QVERIFY(kids.getArray()->getItem(0).isReference() && kids.getArray()->getItem(1).isReference());
        QVERIFY(first.isDictionary() && second.isDictionary());
        QCOMPARE(first.getDictionary()->getCount(), size_t(2));
        QCOMPARE(second.getDictionary()->getCount(), size_t(2));
        QCOMPARE(first.getDictionary()->get("Names").getArray()->getCount(), size_t(128));
        QCOMPARE(limits(first.getDictionary()), QByteArray("k0000 k0063"));
        QCOMPARE(second.getDictionary()->get("Names").getArray()->getCount(), size_t(2));
        QCOMPARE(limits(second.getDictionary()), QByteArray("k0064 k0064"));

        // The keys ascending through the leaves, each with its value
        const PDFArray* names = first.getDictionary()->get("Names").getArray();
        QCOMPARE(names->getItem(0).getString(), QByteArray("k0000"));
        QCOMPARE(names->getItem(1).getInteger(), PDFInteger(0));
        QCOMPARE(names->getItem(126).getString(), QByteArray("k0063"));
        QCOMPARE(names->getItem(127).getInteger(), PDFInteger(63));
        QCOMPARE(second.getDictionary()->get("Names").getArray()->getItem(0).getString(), QByteArray("k0064"));
        QCOMPARE(second.getDictionary()->get("Names").getArray()->getItem(1).getInteger(), PDFInteger(64));

        // Without a builder there is nowhere to put a node: the root holds every key
        const PDFObject alone = PDFNameTreeWriter::write(nullptr, createItems(65));
        QCOMPARE(alone.getDictionary()->get("Names").getArray()->getCount(), size_t(130));
        QVERIFY(!alone.getDictionary()->hasKey("Kids"));
    }

    // 64 * 64 + 1 keys: 65 leaves do not fit under the root - two intermediate nodes of 64 leaves and of 1 leaf
    {
        PDFDocumentBuilder builder;
        const PDFObject root = PDFNameTreeWriter::write(&builder, createItems(64 * 64 + 1));
        QCOMPARE(root.getDictionary()->getCount(), size_t(1));
        const PDFArray* kids = root.getDictionary()->get("Kids").getArray();
        QCOMPARE(kids->getCount(), size_t(2));

        const PDFObject first = builder.getObject(kids->getItem(0));
        const PDFObject second = builder.getObject(kids->getItem(1));
        QVERIFY(!first.getDictionary()->hasKey("Names") && !second.getDictionary()->hasKey("Names"));
        QCOMPARE(first.getDictionary()->get("Kids").getArray()->getCount(), size_t(64));
        QCOMPARE(limits(first.getDictionary()), QByteArray("k0000 k4095"));
        QCOMPARE(second.getDictionary()->get("Kids").getArray()->getCount(), size_t(1));
        QCOMPARE(limits(second.getDictionary()), QByteArray("k4096 k4096"));

        // The leaves are one level below: the second leaf of the first node
        const PDFObject leaf = builder.getObject(first.getDictionary()->get("Kids").getArray()->getItem(1));
        QVERIFY(leaf.isDictionary() && !leaf.getDictionary()->hasKey("Kids"));
        QCOMPARE(leaf.getDictionary()->get("Names").getArray()->getCount(), size_t(128));
        QCOMPARE(limits(leaf.getDictionary()), QByteArray("k0064 k0127"));
    }

    // A null value stays in its place (the pairs of /Names are counted by two)
    {
        PDFDocumentBuilder builder;
        std::map<QByteArray, PDFObject> items = createItems(65);
        items[key(3)] = PDFObject();
        const PDFObject root = PDFNameTreeWriter::write(&builder, items);
        const PDFObject leaf = builder.getObject(root.getDictionary()->get("Kids").getArray()->getItem(0));
        const PDFArray* names = leaf.getDictionary()->get("Names").getArray();
        QCOMPARE(names->getCount(), size_t(128));
        QCOMPARE(names->getItem(6).getString(), QByteArray("k0003"));
        QVERIFY(names->getItem(7).isNull());
        QCOMPARE(names->getItem(8).getString(), QByteArray("k0004"));
    }
}

void ContentStructureTest::writeNewElement()
{
    using H = ContentStructureTestHelper;

    // Table 355: a structure element has /Type /StructElem (optional), /S and /P (required; /P "shall be an indirect
    // reference"), /Pg and /K. One content item of the page of /Pg is an integer (Table 355, K: "An integer
    // marked-content identifier"), and the parent tree names the element at the index of the identifier (14.7.5.4).
    ContentStructureSections sections;
    const PDFContentStructureModelPointer model = sections.read();
    const ElementId d = sections.id(model, sections.D);
    const ElementId added = ElementId(model->getElements().size());

    QString errorText;
    const PDFContentStructureModelPointer changed = apply(model, { H::createAdd(added, d, -1, "P", sections.pages[2]), H::createAttach(added, sections.pages[2], 2, 0) }, &errorText);
    QVERIFY2(changed, qPrintable(errorText));

    const PDFDocumentPointer written = H::writeModel(*sections.builtDocument(), *changed);
    QVERIFY(written);

    // The parent lists the new object as its last child
    const PDFDictionary* parent = H::dictionary(*written, sections.document.element(sections.D));
    QVERIFY(parent && parent->get("K").isArray());
    QCOMPARE(parent->get("K").getArray()->getCount(), size_t(3));
    QCOMPARE(parent->get("K").getArray()->getItem(0), sections.document.elementObject(sections.E));
    QCOMPARE(parent->get("K").getArray()->getItem(1), sections.document.elementObject(sections.G));
    const PDFObject newElement = parent->get("K").getArray()->getItem(2);
    QVERIFY(newElement.isReference());

    // A new indirect object, which was no object of the document
    QVERIFY(sections.builtDocument()->getObjectByReference(newElement.getReference()).isNull());
    const PDFDictionary* element = written->getDictionaryFromObject(newElement);
    QVERIFY(element);
    QCOMPARE(element->getCount(), size_t(5));
    QCOMPARE(element->get("Type"), PDFObject::createName("StructElem"));
    QCOMPARE(element->get("S"), PDFObject::createName("P"));
    QCOMPARE(element->get("P"), sections.document.elementObject(sections.D));
    QCOMPARE(element->get("Pg"), PDFObject::createReference(sections.pages[2]));
    QCOMPARE(element->get("K"), PDFObject::createInteger(0));

    // ParentTree[2][0] is the new element
    const PDFObject array = H::parentTreeValue(*written, 2);
    QVERIFY(array.isArray());
    QCOMPARE(array.getArray()->getCount(), size_t(1));
    QCOMPARE(array.getArray()->getItem(0), newElement);

    // The other elements and the other items of the parent tree are what they were
    for (const int index : { sections.E, sections.F, sections.G })
    {
        QCOMPARE(written->getObjectByReference(sections.document.element(index)), sections.builtDocument()->getObjectByReference(sections.document.element(index)));
    }
    QCOMPARE(H::parentTreeValue(*written, 0), H::parentTreeValue(*sections.builtDocument(), 0));
    QCOMPARE(H::parentTreeValue(*written, 1), H::parentTreeValue(*sections.builtDocument(), 1));

    // Read again, the element is an element of the document
    const PDFContentStructureModelPointer reread = PDFContentStructureModel::read(written.data(), nullptr);
    QVERIFY(reread && reread->getIssues().empty());
    QCOMPARE(reread->getElements().size(), model->getElements().size() + 1);
    const ElementId rereadElement = ContentStructureFixture::element(reread, newElement.getReference());
    QVERIFY(rereadElement > 0);
    QCOMPARE(H::children(*reread, rereadElement), QByteArray("0"));
    QCOMPARE(reread->getElementOfMarkedContent(2, 0), rereadElement);
    QCOMPARE(reread->getElementText(rereadElement), QStringLiteral("tag:%1").arg(newElement.getReference().objectNumber));
    QVERIFY(!reread->isModified());
}

void ContentStructureTest::writeTwoChildren()
{
    using H = ContentStructureTestHelper;

    // Table 355, K: more children are "an array, each of whose elements is one of the objects listed above"
    ContentStructureSections sections;
    sections.document.setParentTreeItem(2, 1, -1);      // The page 2 has the array [null null]
    const PDFContentStructureModelPointer model = sections.read();
    const ElementId d = sections.id(model, sections.D);
    const ElementId added = ElementId(model->getElements().size());

    QString errorText;
    const PDFContentStructureModelPointer changed = apply(model, { H::createAdd(added, d, 0, "P", sections.pages[2]),
                                                                   H::createAttach(added, sections.pages[2], 2, 0),
                                                                   H::createAttach(added, sections.pages[2], 2, 1) }, &errorText);
    QVERIFY2(changed, qPrintable(errorText));
    const PDFDocumentPointer written = H::writeModel(*sections.builtDocument(), *changed);
    QVERIFY(written);

    // The new element is the FIRST child of its parent
    const PDFDictionary* parent = H::dictionary(*written, sections.document.element(sections.D));
    QVERIFY(parent && parent->get("K").isArray());
    QCOMPARE(parent->get("K").getArray()->getCount(), size_t(3));
    QCOMPARE(parent->get("K").getArray()->getItem(1), sections.document.elementObject(sections.E));
    const PDFObject newElement = parent->get("K").getArray()->getItem(0);
    const PDFDictionary* element = written->getDictionaryFromObject(newElement);
    QVERIFY(element);
    QCOMPARE(element->get("K"), Documents::createArrayObject({ PDFObject::createInteger(0), PDFObject::createInteger(1) }));

    const PDFObject array = H::parentTreeValue(*written, 2);
    QCOMPARE(array, Documents::createArrayObject({ newElement, newElement }));
}

void ContentStructureTest::writeMcrChild()
{
    using H = ContentStructureTestHelper;

    // Table 357: a content item of another page than /Pg of the element is a marked-content reference dictionary
    // << /Type /MCR /Pg <page> /MCID n >>. F has /Pg of the page 0 and the child 2; it gets the content 0 of the page 2.
    ContentStructureSections sections;
    const PDFContentStructureModelPointer model = sections.read();
    const ElementId f = sections.id(model, sections.F);

    QString errorText;
    const PDFContentStructureModelPointer changed = apply(model, { H::createAttach(f, sections.pages[2], 2, 0) }, &errorText);
    QVERIFY2(changed, qPrintable(errorText));
    const PDFDocumentPointer written = H::writeModel(*sections.builtDocument(), *changed);
    QVERIFY(written);

    const PDFDictionary* element = H::dictionary(*written, sections.document.element(sections.F));
    QVERIFY(element && element->get("K").isArray());
    QCOMPARE(element->get("K").getArray()->getCount(), size_t(2));
    QCOMPARE(element->get("K").getArray()->getItem(0), PDFObject::createInteger(2));

    const PDFObject& reference = element->get("K").getArray()->getItem(1);
    QVERIFY(reference.isDictionary());
    QCOMPARE(reference.getDictionary()->getCount(), size_t(3));
    QCOMPARE(reference.getDictionary()->get("Type"), PDFObject::createName("MCR"));
    QCOMPARE(reference.getDictionary()->get("Pg"), PDFObject::createReference(sections.pages[2]));
    QCOMPARE(reference.getDictionary()->get("MCID"), PDFObject::createInteger(0));

    // /Pg of the element is its own page still
    QCOMPARE(element->get("Pg"), PDFObject::createReference(sections.pages[0]));
    QCOMPARE(H::parentTreeValue(*written, 2), Documents::createArrayObject({ sections.document.elementObject(sections.F) }));
}

void ContentStructureTest::writeRemovedElement()
{
    using H = ContentStructureTestHelper;

    // G (H1 with the content 1 of the page 1) is removed: /K of its parent does not list it, its object is the null
    // object (7.3.9), ParentTree[1][1] is null (14.7.5.4: the array keeps its length)
    ContentStructureSections sections;
    const PDFContentStructureModelPointer model = sections.read();
    const ElementId g = sections.id(model, sections.G);

    QString errorText;
    const PDFContentStructureModelPointer changed = apply(model, { H::createRemove(g, Change::Removal::DetachContent) }, &errorText);
    QVERIFY2(changed, qPrintable(errorText));

    PDFDocumentBuilder builder(sections.builtDocument().data());
    QVERIFY(PDFStructureTreeWriter::write(&builder, *changed).isWritten);

    // The objects the writer left, before build(): build() merges the time of the call into /ModDate of the document
    // information dictionary (PDFDocumentBuilder::updateTrailerDictionary, seconds) - not a part of the write
    const PDFObjectStorage::PDFObjects writtenObjects = builder.getStorage()->getObjects();
    const PDFDocument written = builder.build();

    QVERIFY(sections.builtDocument()->getObjectByReference(sections.document.element(sections.G)).isDictionary());
    QVERIFY(written.getObjectByReference(sections.document.element(sections.G)).isNull());

    const PDFDictionary* parent = H::dictionary(written, sections.document.element(sections.D));
    QVERIFY(parent);
    QCOMPARE(parent->get("K"), Documents::createArrayObject({ sections.document.elementObject(sections.E) }));
    QCOMPARE(H::parentTreeValue(written, 1), Documents::createArrayObject({ sections.document.elementObject(sections.E), PDFObject() }));

    const PDFContentStructureModelPointer reread = PDFContentStructureModel::read(&written, nullptr);
    QVERIFY(reread);
    QCOMPARE(reread->getElements().size(), model->getElements().size() - 1);
    QCOMPARE(ContentStructureFixture::element(reread, sections.document.element(sections.G)), ElementId(-1));

    // An element the editor has made and removed again is not written at all: the same objects as without it
    const ElementId added = ElementId(model->getElements().size());
    const PDFContentStructureModelPointer withAdded = apply(model, { H::createAdd(added, sections.id(model, sections.D), -1, "Zz"),
                                                                     H::createRemove(added, Change::Removal::DetachContent),
                                                                     H::createRemove(g, Change::Removal::DetachContent) }, &errorText);
    QVERIFY2(withAdded, qPrintable(errorText));
    PDFDocumentBuilder otherBuilder(sections.builtDocument().data());
    QVERIFY(PDFStructureTreeWriter::write(&otherBuilder, *withAdded).isWritten);
    QVERIFY2(otherBuilder.getStorage()->getObjects() == writtenObjects, H::firstDifference(otherBuilder.getStorage()->getObjects(), writtenObjects).constData());
}

void ContentStructureTest::writeAssignedKey()
{
    using H = ContentStructureTestHelper;

    // Table 359: /StructParents of a page is "the integer key of the page's entry in the structural parent tree";
    // Table 354: /ParentTreeNextKey is "an integer greater than any key in the parent tree". The document says 7:
    // the page 3 (it has no key) gets 7, the next key is 8, the tree has the key 7.
    ContentStructureSections sections;
    sections.document.setNextKey(7);
    const PDFContentStructureModelPointer model = sections.read();
    QCOMPARE(model->getNextParentTreeKey(), PDFInteger(7));
    const ElementId d = sections.id(model, sections.D);
    const ElementId added = ElementId(model->getElements().size());
    QVERIFY(!H::dictionary(*sections.builtDocument(), sections.pages[3])->hasKey("StructParents"));

    QString errorText;
    const PDFContentStructureModelPointer changed = apply(model, { H::createAdd(added, d, -1, "P", sections.pages[3]),
                                                                   H::createAssignKey(sections.pages[3], 7),
                                                                   H::createAttach(added, sections.pages[3], 7, 0) }, &errorText);
    QVERIFY2(changed, qPrintable(errorText));
    const PDFDocumentPointer written = H::writeModel(*sections.builtDocument(), *changed);
    QVERIFY(written);

    const PDFDictionary* page = H::dictionary(*written, sections.pages[3]);
    QVERIFY(page);
    QCOMPARE(page->get("StructParents"), PDFObject::createInteger(7));

    // Nothing else of the page changed, and the other pages are not touched
    const PDFDictionary* originalPage = H::dictionary(*sections.builtDocument(), sections.pages[3]);
    QCOMPARE(page->getCount(), originalPage->getCount() + 1);
    QCOMPARE(page->get("Contents"), originalPage->get("Contents"));
    for (int i = 0; i < 3; ++i)
    {
        QCOMPARE(written->getObjectByReference(sections.pages[size_t(i)]), sections.builtDocument()->getObjectByReference(sections.pages[size_t(i)]));
    }

    QCOMPARE(H::root(*written)->get("ParentTreeNextKey"), PDFObject::createInteger(8));
    const PDFObject array = H::parentTreeValue(*written, 7);
    QVERIFY(array.isArray());
    QCOMPARE(array.getArray()->getCount(), size_t(1));
    QVERIFY(array.getArray()->getItem(0).isReference());
    QCOMPARE(H::dictionary(*written, array.getArray()->getItem(0).getReference())->get("S"), PDFObject::createName("P"));

    const PDFContentStructureModelPointer reread = PDFContentStructureModel::read(written.data(), nullptr);
    QVERIFY(reread);
    QCOMPARE(reread->getStructuralParentKey(sections.pages[3]), PDFInteger(7));
    QCOMPARE(reread->getNextParentTreeKey(), PDFInteger(8));
    QVERIFY(reread->getAssignedKeys().empty());
}

void ContentStructureTest::writeIdTreeAdded()
{
    using H = ContentStructureTestHelper;

    // Table 354: /IDTree is "a name tree that maps element identifiers to the structure elements they denote" (the
    // key is the byte string of /ID, Table 355); 7.9.6: the keys of a name tree are sorted "in lexical order".
    // A header cell, which /Headers of a cell names, gets the /ID "pdf4qt-th-1" (contract 5).

    // The document has no tree: the root gets one with the one entry
    {
        ContentStructureTable table;
        const PDFContentStructureModelPointer model = table.read();
        QVERIFY(!H::root(*table.builtDocument())->hasKey("IDTree"));

        QString errorText;
        const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(table.id(model, table.D1), H::headers({ { table.id(model, table.H1), QByteArray() } })) }, &errorText);
        QVERIFY2(changed, qPrintable(errorText));
        const PDFDocumentPointer written = H::writeModel(*table.builtDocument(), *changed);
        QVERIFY(written);

        const auto names = H::names(*written, H::root(*written)->get("IDTree"));
        QVERIFY(names.has_value());
        QCOMPARE(names->size(), size_t(1));
        QCOMPARE(names->front().first, QByteArray("pdf4qt-th-1"));
        QCOMPARE(names->front().second, table.document.elementObject(table.H1));
        QCOMPARE(H::dictionary(*written, table.document.element(table.H1))->get("ID"), PDFObject::createString("pdf4qt-th-1"));

        // The reading finds the element by its identifier
        const PDFContentStructureModelPointer reread = PDFContentStructureModel::read(written.data(), nullptr);
        QCOMPARE(reread->getElementByIdentifier("pdf4qt-th-1"), ContentStructureFixture::element(reread, table.document.element(table.H1)));
    }

    // The document has a tree: the new key at its place among the keys ("b" < "pdf4qt-th-1" < "zz"), the entries of
    // the document kept; the tree is a new object and the old one is not touched. A key the tree has already (an entry
    // for something else) is not taken (R28-8, Table 355: /ID is unique): the cell gets "pdf4qt-th-2" then, and the
    // entry of the document stays.
    for (const bool hasForeignEntry : { false, true })
    {
        ContentStructureTable table({ { "H2", { { "ID", PDFObject::createString("b") } } }, { "N", { { "ID", PDFObject::createString("zz") } } } });
        std::vector<std::pair<QByteArray, PDFObject>> entries = { { "b", table.document.elementObject(table.H2) } };
        if (hasForeignEntry)
        {
            entries.emplace_back("pdf4qt-th-1", PDFObject::createInteger(5));
        }
        entries.emplace_back("zz", table.document.elementObject(table.N));
        const PDFObject tree = H::nameTreeNode(table.document.builder(), entries);
        table.document.setRootEntries({ { "IDTree", tree } });
        const PDFContentStructureModelPointer model = table.read();

        QString errorText;
        const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(table.id(model, table.D1), H::headers({ { table.id(model, table.H1), QByteArray() } })) }, &errorText);
        QVERIFY2(changed, qPrintable(errorText));
        const QByteArray identifier = hasForeignEntry ? QByteArray("pdf4qt-th-2") : QByteArray("pdf4qt-th-1");
        QCOMPARE(changed->getElement(table.id(model, table.H1))->elementId.value_or(QByteArray()), identifier);
        const PDFDocumentPointer written = H::writeModel(*table.builtDocument(), *changed);
        QVERIFY(written);

        const PDFObject& writtenTree = H::root(*written)->get("IDTree");
        QVERIFY(writtenTree.isReference() && writtenTree != tree);
        const auto names = H::names(*written, writtenTree);
        QVERIFY(names.has_value());
        std::vector<std::pair<QByteArray, PDFObject>> expected = { { "b", table.document.elementObject(table.H2) } };
        if (hasForeignEntry)
        {
            expected.emplace_back("pdf4qt-th-1", PDFObject::createInteger(5));
        }
        expected.emplace_back(identifier, table.document.elementObject(table.H1));
        expected.emplace_back("zz", table.document.elementObject(table.N));
        QVERIFY(*names == expected);
        QCOMPARE(written->getObject(tree), table.builtDocument()->getObject(tree));
    }
}

void ContentStructureTest::writeIdTreeRemoved()
{
    using H = ContentStructureTestHelper;

    // The entry of a removed element goes (contract 4, DeleteTag; contract 6); a tree left without an entry is
    // removed from the root
    auto createTable = [](PDFObject* tree, bool isWrongValue)
    {
        auto table = std::make_unique<ContentStructureTable>(std::map<QByteArray, Documents::DictionaryEntries>{ { "H2", { { "ID", PDFObject::createString("h2") } } },
                                                                                                                  { "N", { { "ID", PDFObject::createString("n") } } } });
        *tree = H::nameTreeNode(table->document.builder(), { { "h2", table->document.elementObject(isWrongValue ? table->N : table->H2) }, { "n", table->document.elementObject(table->N) } });
        table->document.setRootEntries({ { "IDTree", *tree } });
        return table;
    };

    {
        PDFObject tree;
        const auto table = createTable(&tree, false);
        const PDFContentStructureModelPointer model = table->read();

        QString errorText;
        const PDFContentStructureModelPointer changed = apply(model, { H::createRemove(table->id(model, table->H2), Change::Removal::DetachContent) }, &errorText);
        QVERIFY2(changed, qPrintable(errorText));
        const PDFDocumentPointer written = H::writeModel(*table->builtDocument(), *changed);
        QVERIFY(written);

        const auto names = H::names(*written, H::root(*written)->get("IDTree"));
        QVERIFY(names.has_value());
        const std::vector<std::pair<QByteArray, PDFObject>> expected = { { "n", table->document.elementObject(table->N) } };
        QVERIFY(*names == expected);
        QVERIFY(written->getObjectByReference(table->document.element(table->H2)).isNull());

        // Both elements with an identifier removed: no tree is left
        const PDFContentStructureModelPointer both = apply(model, { H::createRemove(table->id(model, table->H2), Change::Removal::DetachContent),
                                                                    H::createRemove(table->id(model, table->N), Change::Removal::DetachContent) }, &errorText);
        QVERIFY2(both, qPrintable(errorText));
        const PDFDocumentPointer writtenBoth = H::writeModel(*table->builtDocument(), *both);
        QVERIFY(writtenBoth);
        QVERIFY(!H::root(*writtenBoth)->hasKey("IDTree"));
        QVERIFY(H::root(*writtenBoth)->hasKey("ParentTree"));
    }

    // The tree of a damaged document names ANOTHER object under the identifier of the removed element: the entry
    // is not the editor's - the tree stays the object it was
    {
        PDFObject tree;
        const auto table = createTable(&tree, true);
        const PDFContentStructureModelPointer model = table->read();

        QString errorText;
        const PDFContentStructureModelPointer changed = apply(model, { H::createRemove(table->id(model, table->H2), Change::Removal::DetachContent) }, &errorText);
        QVERIFY2(changed, qPrintable(errorText));
        const PDFDocumentPointer written = H::writeModel(*table->builtDocument(), *changed);
        QVERIFY(written);
        QCOMPARE(H::root(*written)->get("IDTree"), tree);
        QCOMPARE(written->getObject(tree), table->builtDocument()->getObject(tree));
        QVERIFY(written->getObjectByReference(table->document.element(table->H2)).isNull());
    }
}

void ContentStructureTest::writeIdTreeUnsorted()
{
    using H = ContentStructureTestHelper;

    // 7.9.6: the keys "shall be sorted in lexical order" - the tree of this document is not: two leaves "m", "a"
    // and "z", "c", "m" (the key "m" twice), with limits, which say nothing true. Every entry is read wherever it
    // stands, the first one of a key is kept, and the tree is written sorted: a c m pdf4qt-th-1 z.
    ContentStructureTable table;
    PDFDocumentBuilder* builder = table.document.builder();
    const PDFObject wrongLimits = Documents::createArrayObject({ PDFObject::createString("x"), PDFObject::createString("b") });
    const PDFObject first = H::nameTreeNode(builder, { { "m", PDFObject::createInteger(7) }, { "a", PDFObject::createInteger(1) } }, { { "Limits", wrongLimits } });
    const PDFObject second = H::nameTreeNode(builder, { { "z", PDFObject::createInteger(2) }, { "c", PDFObject::createInteger(3) }, { "m", PDFObject::createInteger(99) } });
    const PDFObject tree = H::nameTreeNode(builder, { }, { { "Kids", Documents::createArrayObject({ first, second }) } });
    table.document.setRootEntries({ { "IDTree", tree } });
    const PDFContentStructureModelPointer model = table.read();

    QString errorText;
    const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(table.id(model, table.D1), H::headers({ { table.id(model, table.H1), QByteArray() } })) }, &errorText);
    QVERIFY2(changed, qPrintable(errorText));
    const PDFDocumentPointer written = H::writeModel(*table.builtDocument(), *changed);
    QVERIFY(written);

    const auto names = H::names(*written, H::root(*written)->get("IDTree"));
    QVERIFY(names.has_value());
    const std::vector<std::pair<QByteArray, PDFObject>> expected = { { "a", PDFObject::createInteger(1) },
                                                                     { "c", PDFObject::createInteger(3) },
                                                                     { "m", PDFObject::createInteger(7) },
                                                                     { "pdf4qt-th-1", table.document.elementObject(table.H1) },
                                                                     { "z", PDFObject::createInteger(2) } };
    QVERIFY(*names == expected);
}

void ContentStructureTest::writeIdTreeUntouched()
{
    using H = ContentStructureTestHelper;

    // No identifier changed: the tree is not read and not written - an unsorted and even a broken tree stays the
    // object it was (the editor repairs nothing it was not asked to change)
    for (const bool isBroken : { false, true })
    {
        ContentStructureTable table;
        PDFDocumentBuilder* builder = table.document.builder();
        const PDFObject leaf = H::nameTreeNode(builder, { { "m", PDFObject::createInteger(7) }, { "a", PDFObject::createInteger(1) } });
        const PDFObject tree = H::nameTreeNode(builder, { }, { { "Kids", Documents::createArrayObject({ leaf, isBroken ? PDFObject::createInteger(5) : leaf }) } });
        table.document.setRootEntries({ { "IDTree", tree } });
        const PDFContentStructureModelPointer model = table.read();

        PDFContentStructureProperties properties;
        properties.title = QStringLiteral("Cell");
        QString errorText;
        const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(table.id(model, table.D1), properties) }, &errorText);
        QVERIFY2(changed, qPrintable(errorText));

        PDFDocumentBuilder writtenBuilder(table.builtDocument().data());
        QCOMPARE(PDFStructureTreeWriter::check(&writtenBuilder, *changed), QString());
        const PDFDocumentPointer written = H::writeModel(*table.builtDocument(), *changed);
        QVERIFY(written);
        QCOMPARE(H::root(*written)->get("IDTree"), tree);
        QCOMPARE(written->getObject(tree), table.builtDocument()->getObject(tree));
        QCOMPARE(written->getObject(leaf), table.builtDocument()->getObject(leaf));
        QCOMPARE(H::dictionary(*written, table.document.element(table.D1))->get("T"), PDFObject::createString("Cell"));
    }
}

void ContentStructureTest::writeIdTreeBroken()
{
    using H = ContentStructureTestHelper;

    // A tree, which cannot be read whole, cannot be written again without losing entries: when an identifier must be
    // added, the write is refused with the text of contract 6 and NOTHING is written
    using TreeFactory = std::function<PDFObject(ContentStructureTable&)>;
    auto createChain = [](ContentStructureTable& table, int levels)
    {
        // The root (level 0) and \p levels nodes below it, each the only kid of the one above; the last has the entry
        PDFObject node = H::nameTreeNode(table.document.builder(), { { "deep", PDFObject::createInteger(1) } });
        for (int i = 0; i < levels; ++i)
        {
            node = H::nameTreeNode(table.document.builder(), { }, { { "Kids", Documents::createArrayObject({ node }) } });
        }
        return node;
    };

    struct Row
    {
        const char* name;
        TreeFactory tree;
        bool isReadable;
        std::vector<QByteArray> expectedKeys;   ///< Of a readable tree after the write
    };

    const std::vector<Row> rows = {
        { "no dictionary", [](ContentStructureTable&) { return PDFObject::createInteger(5); }, false, { } },
        { "a kid, which is no dictionary", [](ContentStructureTable& table) { return H::nameTreeNode(table.document.builder(), { }, { { "Kids", Documents::createArrayObject({ PDFObject::createInteger(5) }) } }); }, false, { } },
        { "a kid, which is null", [](ContentStructureTable& table) { return H::nameTreeNode(table.document.builder(), { }, { { "Kids", Documents::createArrayObject({ PDFObject() }) } }); }, false, { } },
        { "names, which are no array", [](ContentStructureTable& table) { return H::nameTreeNode(table.document.builder(), { }, { { "Names", PDFObject::createString("x") } }); }, false, { } },
        { "kids, which are no array", [](ContentStructureTable& table) { return H::nameTreeNode(table.document.builder(), { }, { { "Kids", PDFObject::createInteger(1) } }); }, false, { } },
        { "a key, which is no string", [](ContentStructureTable& table) { return H::nameTreeNode(table.document.builder(), { }, { { "Names", Documents::createArrayObject({ PDFObject::createName("a"), PDFObject::createInteger(1) }) } }); }, false, { } },
        // PDFContentStructureModel::MAXIMUM_NUMBER_TREE_DEPTH (32) levels below the root are read, the 33rd is not
        { "33 levels", [createChain](ContentStructureTable& table) { return createChain(table, 33); }, false, { } },
        { "32 levels", [createChain](ContentStructureTable& table) { return createChain(table, 32); }, true, { "deep", "pdf4qt-th-1" } },
        // A node, which is its own kid, and a node listed twice are read once: no error, no entry twice
        { "a cycle", [](ContentStructureTable& table)
          {
              PDFDocumentBuilder* builder = table.document.builder();
              const PDFObjectReference node = builder->addObject(PDFObject());
              const PDFObject leaf = H::nameTreeNode(builder, { { "leaf", PDFObject::createInteger(2) } });
              builder->setObject(node, Documents::createDictionaryObject({ { "Kids", Documents::createArrayObject({ PDFObject::createReference(node), leaf, leaf }) } }));
              return PDFObject::createReference(node);
          }, true, { "leaf", "pdf4qt-th-1" } } };

    for (const Row& row : rows)
    {
        ContentStructureTable table;
        table.document.setRootEntries({ { "IDTree", row.tree(table) } });
        const PDFContentStructureModelPointer model = table.read();
        QVERIFY2(model, row.name);

        QString errorText;
        const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(table.id(model, table.D1), H::headers({ { table.id(model, table.H1), QByteArray() } })) }, &errorText);
        QVERIFY2(changed, qPrintable(errorText));

        PDFDocumentBuilder builder(table.builtDocument().data());
        const PDFObjectStorage::PDFObjects before = builder.getStorage()->getObjects();
        const QString checkText = PDFStructureTreeWriter::check(&builder, *changed);
        const PDFStructureTreeWriteResult result = PDFStructureTreeWriter::write(&builder, *changed);

        if (!row.isReadable)
        {
            QVERIFY2(!result.isWritten, row.name);
            QVERIFY2(result.errors == std::vector<QString>{ QStringLiteral("The identifiers of the tags of the document cannot be read.") }, row.name);
            QVERIFY2(checkText == QStringLiteral("The identifiers of the tags of the document cannot be read."), row.name);
            QVERIFY2(builder.getStorage()->getObjects() == before, row.name);
            continue;
        }

        QVERIFY2(result.isWritten && result.errors.empty() && checkText.isEmpty(), row.name);
        const PDFDocument written = builder.build();
        const auto names = H::names(written, H::root(written)->get("IDTree"));
        QVERIFY2(names.has_value(), row.name);
        std::vector<QByteArray> keys;
        for (const auto& item : *names)
        {
            keys.push_back(item.first);
        }
        QVERIFY2(keys == row.expectedKeys, row.name);
    }
}

void ContentStructureTest::writeNewRoot()
{
    using H = ContentStructureTestHelper;

    // A document without /StructTreeRoot is tagged for the first time (the edits of TagContent, contract 2). Table
    // 354: the root has /Type /StructTreeRoot, /K (its child: "a dictionary representing a single structure
    // element"), /ParentTree and /ParentTreeNextKey; Table 29: the catalog gets /StructTreeRoot and /MarkInfo;
    // 14.7.1, Table 353: /Marked true says, that the document conforms to tagged PDF conventions; 7.7.2, Table 29:
    // /Version of the catalog, when it is later than the version of the header (MarkInfo is of PDF 1.4).
    const PDFDocument plain = Documents::createDocument(H::A, &Documents::createNoResources);
    const PDFObjectReference page = plain.getCatalog()->getPage(0)->getPageReference();
    const PDFContentStructureModelPointer empty = PDFContentStructureModel::read(&plain, nullptr);
    QVERIFY(empty && empty->isEmpty());
    QVERIFY(!H::catalog(plain)->hasKey("StructTreeRoot") && !H::catalog(plain)->hasKey("MarkInfo") && !H::catalog(plain)->hasKey("Version"));

    QString errorText;
    const PDFContentStructureModelPointer tagged = apply(empty, { H::createRoot(), H::createAdd(1, 0, -1, "Document"), H::createAdd(2, 1, -1, "P", page),
                                                                  H::createAssignKey(page, 0), H::createAttach(2, page, 0, 0) }, &errorText);
    QVERIFY2(tagged, qPrintable(errorText));

    // The header says 1.3: the catalog gets /Version /1.4
    {
        PDFDocumentBuilder builder(&plain);
        QCOMPARE(PDFStructureTreeWriter::check(&builder, *tagged), QString());
        const PDFDocumentPointer written = H::writeModel(plain, *tagged, PDFVersion(1, 3));
        QVERIFY(written);

        const PDFDictionary* catalog = H::catalog(*written);
        QCOMPARE(catalog->get("Version"), PDFObject::createName("1.4"));
        QCOMPARE(catalog->get("MarkInfo"), Documents::createDictionaryObject({ { "Marked", PDFObject::createBool(true) } }));
        QVERIFY(catalog->get("StructTreeRoot").isReference());
        QVERIFY(plain.getObjectByReference(catalog->get("StructTreeRoot").getReference()).isNull());    // A new object

        const PDFDictionary* root = H::root(*written);
        QVERIFY(root);
        QCOMPARE(root->getCount(), size_t(4));
        QCOMPARE(root->get("Type"), PDFObject::createName("StructTreeRoot"));
        QCOMPARE(root->get("ParentTreeNextKey"), PDFObject::createInteger(1));
        QVERIFY(root->get("ParentTree").isReference());
        QVERIFY(root->get("K").isReference());

        // Document: /P is the root, its child the element P
        const PDFDictionary* documentElement = written->getDictionaryFromObject(root->get("K"));
        QVERIFY(documentElement);
        QCOMPARE(documentElement->getCount(), size_t(4));
        QCOMPARE(documentElement->get("Type"), PDFObject::createName("StructElem"));
        QCOMPARE(documentElement->get("S"), PDFObject::createName("Document"));
        QCOMPARE(documentElement->get("P"), catalog->get("StructTreeRoot"));
        QVERIFY(documentElement->get("K").isReference());

        const PDFDictionary* paragraph = written->getDictionaryFromObject(documentElement->get("K"));
        QVERIFY(paragraph);
        QCOMPARE(paragraph->getCount(), size_t(5));
        QCOMPARE(paragraph->get("S"), PDFObject::createName("P"));
        QCOMPARE(paragraph->get("P"), root->get("K"));
        QCOMPARE(paragraph->get("Pg"), PDFObject::createReference(page));
        QCOMPARE(paragraph->get("K"), PDFObject::createInteger(0));

        QCOMPARE(H::parentTreeValue(*written, 0), Documents::createArrayObject({ documentElement->get("K") }));
        QCOMPARE(H::dictionary(*written, page)->get("StructParents"), PDFObject::createInteger(0));

        // Read again: a tagged document, nothing to complain about
        const PDFContentStructureModelPointer reread = PDFContentStructureModel::read(written.data(), nullptr);
        QVERIFY(reread && !reread->isEmpty() && reread->isComplete());
        QVERIFY(reread->getIssues().empty());
        QCOMPARE(reread->getElements().size(), size_t(3));
        QCOMPARE(H::children(*reread, 0), QByteArray("Document"));
        QCOMPARE(H::children(*reread, 1), QByteArray("P"));
        QCOMPARE(H::children(*reread, 2), QByteArray("0"));
        QCOMPARE(H::parentTree(*reread, 0), QByteArray("P"));
        QVERIFY(reread->isContentRegular(0, 0));

        // The document has a root now: the model of the document without one is not written into it again
        PDFDocumentBuilder second(written.data());
        QCOMPARE(PDFStructureTreeWriter::check(&second, *tagged), QStringLiteral("The structure tree of the document is not the one, which was edited."));
        QVERIFY(!PDFStructureTreeWriter::write(&second, *tagged, PDFVersion(1, 3)).isWritten);
    }

    // 1.4 and 1.7: no /Version; a header, which cannot be read, counts as older; the overload without a version
    // never writes one
    QVERIFY(!H::catalog(*H::writeModel(plain, *tagged, PDFVersion(1, 4)))->hasKey("Version"));
    QVERIFY(!H::catalog(*H::writeModel(plain, *tagged, PDFVersion(1, 7)))->hasKey("Version"));
    QVERIFY(!H::catalog(*H::writeModel(plain, *tagged, PDFVersion(2, 0)))->hasKey("Version"));
    QCOMPARE(H::catalog(*H::writeModel(plain, *tagged, PDFVersion()))->get("Version"), PDFObject::createName("1.4"));
    QVERIFY(!H::catalog(*H::writeModel(plain, *tagged))->hasKey("Version"));

    // /Version of the catalog is later than the header already: it is never lowered; an older one is raised
    for (const auto& [catalogVersion, expectedVersion] : { std::pair<QByteArray, QByteArray>("1.5", "1.5"), std::pair<QByteArray, QByteArray>("1.2", "1.4") })
    {
        PDFDocumentBuilder builder(&plain);
        builder.mergeTo(builder.getCatalogReference(), Documents::createDictionaryObject({ { "Version", PDFObject::createName(catalogVersion) } }));
        const PDFDocument versioned = builder.build();
        const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&versioned, nullptr);
        const PDFContentStructureModelPointer changed = apply(model, { H::createRoot(), H::createAdd(1, 0, -1, "Document") }, &errorText);
        QVERIFY2(changed, qPrintable(errorText));
        const PDFDocumentPointer written = H::writeModel(versioned, *changed, PDFVersion(1, 3));
        QVERIFY(written);
        QCOMPARE(H::catalog(*written)->get("Version"), PDFObject::createName(expectedVersion));

        // A root without content (AddTag in an empty document): the tree has no key, the next key is 0
        const PDFDictionary* root = H::root(*written);
        QCOMPARE(root->get("ParentTreeNextKey"), PDFObject::createInteger(0));
        const PDFDictionary* tree = written->getDictionaryFromObject(root->get("ParentTree"));
        QVERIFY(tree && tree->get("Nums").isArray());
        QCOMPARE(tree->get("Nums").getArray()->getCount(), size_t(0));
    }
}

void ContentStructureTest::writeMarkInfoKept()
{
    using H = ContentStructureTestHelper;

    // 14.8.1: a tagged PDF "shall" have /MarkInfo with /Marked true. A document with tags and /Marked false, whose
    // tags a structure command changes, gets /Marked true; the other keys of the dictionary (Table 353) stay.
    auto withMarkInfo = [](const PDFDocument& document, const PDFObject& markInfo)
    {
        PDFDocumentBuilder builder(&document);
        builder.mergeTo(builder.getCatalogReference(), Documents::createDictionaryObject({ { "MarkInfo", markInfo } }));
        return builder.build();
    };
    const PDFObject notMarked = Documents::createDictionaryObject({ { "Marked", PDFObject::createBool(false) }, { "Suspects", PDFObject::createBool(true) } });

    ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " EMC" });
    const PDFDocument original = paragraph.document.build();
    PDFContentStructureProperties properties;
    properties.title = QStringLiteral("Title");
    QString errorText;

    {
        const PDFDocument document = withMarkInfo(original, notMarked);
        const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&document, nullptr);
        const ElementId e = ContentStructureFixture::element(model, paragraph.document.element(paragraph.E));
        const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(e, properties) }, &errorText);
        QVERIFY2(changed, qPrintable(errorText));

        const PDFDocumentPointer written = H::writeModel(document, *changed, PDFVersion(1, 7));
        QVERIFY(written);
        const PDFObject& markInfo = H::catalog(*written)->get("MarkInfo");
        QVERIFY(markInfo.isDictionary());
        QCOMPARE(markInfo.getDictionary()->getCount(), size_t(2));
        QCOMPARE(markInfo.getDictionary()->get("Marked"), PDFObject::createBool(true));
        QCOMPARE(markInfo.getDictionary()->get("Suspects"), PDFObject::createBool(true));
        QVERIFY(!H::catalog(*written)->hasKey("Version"));

        // /MarkInfo is of PDF 1.4: a document of 1.3, in which it is set, says so
        QCOMPARE(H::catalog(*H::writeModel(document, *changed, PDFVersion(1, 3)))->get("Version"), PDFObject::createName("1.4"));

        // The consistency rules of stage E0 alone (the content of a sequence deleted) leave /MarkInfo as it is
        const PDFContentStructureModelPointer consistent = model->applied({ model->getChangeForDelete(0, 0, true) });
        QVERIFY(consistent && consistent->isModified());
        const PDFDocumentPointer writtenConsistent = H::writeModel(document, *consistent, PDFVersion(1, 3));
        QVERIFY(writtenConsistent);
        QCOMPARE(H::catalog(*writtenConsistent)->get("MarkInfo"), notMarked);
        QVERIFY(!H::catalog(*writtenConsistent)->hasKey("Version"));
    }

    // /MarkInfo is an indirect object: the object is not overwritten (the model does not own it), the catalog gets
    // the dictionary with /Marked true and the other keys
    {
        PDFDocumentBuilder builder(&original);
        const PDFObjectReference markInfoReference = builder.addObject(PDFObject());
        builder.setObject(markInfoReference, notMarked);
        builder.mergeTo(builder.getCatalogReference(), Documents::createDictionaryObject({ { "MarkInfo", PDFObject::createReference(markInfoReference) } }));
        const PDFDocument document = builder.build();
        QCOMPARE(H::catalog(document)->get("MarkInfo"), PDFObject::createReference(markInfoReference));

        const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&document, nullptr);
        const ElementId e = ContentStructureFixture::element(model, paragraph.document.element(paragraph.E));
        const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(e, properties) }, &errorText);
        QVERIFY2(changed, qPrintable(errorText));
        const PDFDocumentPointer written = H::writeModel(document, *changed);
        QVERIFY(written);
        QCOMPARE(written->getObjectByReference(markInfoReference), notMarked);
        const PDFObject& markInfo = H::catalog(*written)->get("MarkInfo");
        QVERIFY(markInfo.isDictionary());
        QCOMPARE(markInfo.getDictionary()->get("Marked"), PDFObject::createBool(true));
        QCOMPARE(markInfo.getDictionary()->get("Suspects"), PDFObject::createBool(true));
    }

    // A document, which is marked: the catalog is not touched
    {
        const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&original, nullptr);
        const ElementId e = ContentStructureFixture::element(model, paragraph.document.element(paragraph.E));
        const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(e, properties) }, &errorText);
        QVERIFY2(changed, qPrintable(errorText));
        const PDFDocumentPointer written = H::writeModel(original, *changed, PDFVersion(1, 3));
        QVERIFY(written);
        PDFDocumentBuilder builder(&original);
        QCOMPARE(written->getObjectByReference(builder.getCatalogReference()), original.getObjectByReference(builder.getCatalogReference()));
    }
}

void ContentStructureTest::writeUnknownKeysSurvive()
{
    using H = ContentStructureTestHelper;

    // An element, which the editor changes, keeps every key it does not edit: /A (attributes of another owner), /C
    // (a class), /R (the revision number), /NS (a namespace of PDF 2.0, Table 355) and a key no version of the
    // standard knows - as they were read, in the order of the dictionary; the new key /T behind them
    const PDFObject attributes = Documents::createDictionaryObject({ { "O", PDFObject::createName("Layout") }, { "Placement", PDFObject::createName("Block") } });
    const PDFObject nameSpace = Documents::createDictionaryObject({ { "Type", PDFObject::createName("Namespace") }, { "NS", PDFObject::createString("http://example.com/ns") } });
    const PDFObject unknown = Documents::createArrayObject({ PDFObject::createInteger(1), PDFObject::createName("two"), PDFObject() });
    ContentStructureTable table({ { "D1", { { "A", attributes }, { "C", PDFObject::createName("cls") }, { "R", PDFObject::createInteger(3) }, { "NS", nameSpace }, { "Xyz", unknown } } } });
    const PDFContentStructureModelPointer model = table.read();

    PDFContentStructureProperties properties;
    properties.title = QStringLiteral("Cell");
    QString errorText;
    const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(table.id(model, table.D1), properties) }, &errorText);
    QVERIFY2(changed, qPrintable(errorText));
    const PDFDocumentPointer written = H::writeModel(*table.builtDocument(), *changed);
    QVERIFY(written);

    const PDFDictionary* original = H::dictionary(*table.builtDocument(), table.document.element(table.D1));
    const PDFDictionary* element = H::dictionary(*written, table.document.element(table.D1));
    QVERIFY(original && element);
    QCOMPARE(element->getCount(), original->getCount() + 1);
    for (size_t i = 0; i < original->getCount(); ++i)
    {
        QCOMPARE(element->getKey(i).getString(), original->getKey(i).getString());
        QCOMPARE(element->getValue(i), original->getValue(i));
    }
    QCOMPARE(element->getKey(original->getCount()).getString(), QByteArray("T"));
    QCOMPARE(element->get("A"), attributes);
    QCOMPARE(element->get("C"), PDFObject::createName("cls"));
    QCOMPARE(element->get("R"), PDFObject::createInteger(3));
    QCOMPARE(element->get("NS"), nameSpace);
    QCOMPARE(element->get("Xyz"), unknown);
    QCOMPARE(element->get("T"), PDFObject::createString("Cell"));

    // The root keeps its keys too (a /RoleMap, a key nobody knows), when its children change
    ContentStructureTable rootTable;
    const PDFObject roleMap = Documents::createDictionaryObject({ { "Para", PDFObject::createName("P") } });
    rootTable.document.setRootEntries({ { "RoleMap", roleMap }, { "Xyz", unknown } });
    const PDFContentStructureModelPointer rootModel = rootTable.read();
    const PDFContentStructureModelPointer rootChanged = apply(rootModel, { H::createAdd(ElementId(rootModel->getElements().size()), 0, 0, "Para") }, &errorText);
    QVERIFY2(rootChanged, qPrintable(errorText));
    const PDFDocumentPointer rootWritten = H::writeModel(*rootTable.builtDocument(), *rootChanged);
    QVERIFY(rootWritten);
    QCOMPARE(H::root(*rootWritten)->get("RoleMap"), roleMap);
    QCOMPARE(H::root(*rootWritten)->get("Xyz"), unknown);
    QCOMPARE(H::root(*rootWritten)->get("Type"), PDFObject::createName("StructTreeRoot"));
    QCOMPARE(H::root(*rootWritten)->get("K").getArray()->getCount(), size_t(2));
}

void ContentStructureTest::writeForeignParentTree()
{
    using H = ContentStructureTestHelper;

    // 14.7.5.4: the value of a key of the parent tree is an array indexed by the marked-content identifier (a page)
    // or a reference to an element (an object). This tree also has what the editor does not own: a null in the
    // middle of the array of the page, an item of the array, which is no element (the page object), and two keys
    // with values, which are neither (an integer, a dictionary). A new content of the page changes the array - all
    // of them are written back as they were, at their places.
    ContentStructureDocument document({ H::A });
    const int d = document.addElement("Document");
    const int e = document.addElement("P", d, 0);
    document.addKid(e, PDFObject::createInteger(0));
    document.addKid(e, PDFObject::createInteger(3));
    const PDFObject foreignDictionary = Documents::createDictionaryObject({ { "Foo", PDFObject::createInteger(1) } });
    document.setParentTreeEntry(0, Documents::createArrayObject({ document.elementObject(e), PDFObject(), document.pageObject(0), document.elementObject(e) }));
    document.setParentTreeEntry(5, PDFObject::createInteger(42));
    document.setParentTreeEntry(6, foreignDictionary);
    const PDFDocument original = document.build();

    const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&original, nullptr);
    QVERIFY(model && model->isComplete());
    const ElementId element = ContentStructureFixture::element(model, document.element(e));
    QCOMPARE(H::children(*model, element), QByteArray("0 3"));

    QString errorText;
    const PDFContentStructureModelPointer changed = apply(model, { H::createAttach(element, document.page(0), 0, 4) }, &errorText);
    QVERIFY2(changed, qPrintable(errorText));
    const PDFDocumentPointer written = H::writeModel(original, *changed);
    QVERIFY(written);

    QCOMPARE(H::parentTreeValue(*written, 0), Documents::createArrayObject({ document.elementObject(e), PDFObject(), document.pageObject(0), document.elementObject(e), document.elementObject(e) }));
    QCOMPARE(H::parentTreeValue(*written, 5), PDFObject::createInteger(42));
    QCOMPARE(H::parentTreeValue(*written, 6), foreignDictionary);
    QCOMPARE(H::root(*written)->get("ParentTreeNextKey"), PDFObject::createInteger(7));
    QCOMPARE(H::dictionary(*written, document.element(e))->get("K"), Documents::createArrayObject({ PDFObject::createInteger(0), PDFObject::createInteger(3), PDFObject::createInteger(4) }));
}

void ContentStructureTest::writeTwiceSame()
{
    using H = ContentStructureTestHelper;

    // The writer never changes the model: two writes of one model into two builders of the document give the same
    // objects with the same numbers; the new elements get their objects in the order of their identifiers
    ContentStructureSections sections;
    const PDFContentStructureModelPointer model = sections.read();
    const ElementId d = sections.id(model, sections.D);
    const ElementId first = ElementId(model->getElements().size());
    const ElementId second = first + 1;

    QString errorText;
    const PDFContentStructureModelPointer changed = apply(model, { H::createAdd(first, d, -1, "L"),
                                                                   H::createAdd(second, d, 0, "H2", sections.pages[2]),
                                                                   H::createAttach(second, sections.pages[2], 2, 0),
                                                                   H::createRemove(sections.id(model, sections.G), Change::Removal::DetachContent) }, &errorText);
    QVERIFY2(changed, qPrintable(errorText));
    const quint64 version = changed->getVersion();

    PDFDocumentBuilder firstBuilder(sections.builtDocument().data());
    PDFDocumentBuilder secondBuilder(sections.builtDocument().data());
    QVERIFY(PDFStructureTreeWriter::write(&firstBuilder, *changed).isWritten);
    QVERIFY(PDFStructureTreeWriter::write(&secondBuilder, *changed).isWritten);
    QVERIFY(firstBuilder.getStorage()->getObjects() == secondBuilder.getStorage()->getObjects());
    QCOMPARE(changed->getVersion(), version);

    // D lists [H2 (the second new element), E, L (the first)]: the first has the smaller object number
    const PDFObject parent = firstBuilder.getObjectByReference(sections.document.element(sections.D));
    const PDFArray* kids = parent.getDictionary()->get("K").getArray();
    QCOMPARE(kids->getCount(), size_t(3));
    QCOMPARE(firstBuilder.getDictionaryFromObject(kids->getItem(0))->get("S"), PDFObject::createName("H2"));
    QCOMPARE(firstBuilder.getDictionaryFromObject(kids->getItem(2))->get("S"), PDFObject::createName("L"));
    QVERIFY(kids->getItem(2).getReference().objectNumber < kids->getItem(0).getReference().objectNumber);
}

void ContentStructureTest::writeTableAttributes()
{
    using H = ContentStructureTestHelper;

    // Table 384 (14.8.5.7): /RowSpan and /ColSpan are integers, /Scope a name (Row, Column, Both), in an attribute
    // object of the owner Table (Table 376: /O /Table) - the value of /A of the cell (Table 355)
    ContentStructureTable table;
    const PDFContentStructureModelPointer model = table.read();
    const ElementId d1 = table.id(model, table.D1);
    const ElementId h1 = table.id(model, table.H1);

    PDFContentStructureProperties cell = H::rowSpan(2);
    cell.columnSpan = 3;
    QString errorText;
    const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(d1, cell), H::createProperties(h1, H::scope(Scope::Column)) }, &errorText);
    QVERIFY2(changed, qPrintable(errorText));
    const PDFDocumentPointer written = H::writeModel(*table.builtDocument(), *changed);
    QVERIFY(written);

    const PDFObject& attributes = H::dictionary(*written, table.document.element(table.D1))->get("A");
    QVERIFY(attributes.isDictionary());
    QCOMPARE(attributes.getDictionary()->getCount(), size_t(3));
    QCOMPARE(attributes.getDictionary()->get("O"), PDFObject::createName("Table"));
    QCOMPARE(attributes.getDictionary()->get("RowSpan"), PDFObject::createInteger(2));
    QCOMPARE(attributes.getDictionary()->get("ColSpan"), PDFObject::createInteger(3));
    QCOMPARE(H::dictionary(*written, table.document.element(table.H1))->get("A"), H::tableObject({ { "Scope", PDFObject::createName("Column") } }));

    const PDFContentStructureModelPointer reread = PDFContentStructureModel::read(written.data(), nullptr);
    const PDFContentTableAttributes rereadCell = reread->getTableAttributes(table.id(reread, table.D1));
    QCOMPARE(rereadCell.rowSpan, PDFInteger(2));
    QCOMPARE(rereadCell.columnSpan, PDFInteger(3));
    QVERIFY(rereadCell.rowSpanSource == Source::Element);
    QVERIFY(reread->getTableAttributes(table.id(reread, table.H1)).scope == Scope::Column);

    // Back to the defaults: the element has no /A any more
    const PDFContentStructureModelPointer rereadDefault = apply(reread, { H::createProperties(table.id(reread, table.D1), [] { PDFContentStructureProperties properties; properties.rowSpan = 1; properties.columnSpan = 1; return properties; }()) }, &errorText);
    QVERIFY2(rereadDefault, qPrintable(errorText));
    const PDFDocumentPointer writtenDefault = H::writeModel(*written, *rereadDefault);
    QVERIFY(writtenDefault);
    QVERIFY(!H::dictionary(*writtenDefault, table.document.element(table.D1))->hasKey("A"));
}

void ContentStructureTest::writeHostileStructure()
{
    using H = ContentStructureTestHelper;

    // A /K, which is a cycle: the element P lists its own ancestor Document as a child. The reading cuts the cycle
    // (the reference is kept as an item the model does not own); the writer loops over the elements, never along
    // /K - it ends, writes every element once and puts the item back as it was.
    {
        ContentStructureDocument document({ H::A });
        const int d = document.addElement("Document");
        const int e = document.addElement("P", d, 0);
        document.addKid(e, document.elementObject(d));
        document.addContent(e, 0, 0);
        const PDFDocument original = document.build();

        const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&original, nullptr);
        QVERIFY(model && model->isComplete());
        QCOMPARE(model->getElements().size(), size_t(3));
        const ElementId element = ContentStructureFixture::element(model, document.element(e));
        QCOMPARE(H::children(*model, element), QByteArray("0"));

        PDFContentStructureProperties properties;
        properties.title = QStringLiteral("T");
        QString errorText;
        const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(element, properties), H::createAttach(element, document.page(0), 0, 1) }, &errorText);
        QVERIFY2(changed, qPrintable(errorText));
        const PDFDocumentPointer written = H::writeModel(original, *changed);
        QVERIFY(written);
        QCOMPARE(H::dictionary(*written, document.element(e))->get("K"), Documents::createArrayObject({ document.elementObject(d), PDFObject::createInteger(0), PDFObject::createInteger(1) }));
        QCOMPARE(H::dictionary(*written, document.element(e))->get("P"), document.elementObject(d));
        QCOMPARE(written->getObjectByReference(document.element(d)), original.getObjectByReference(document.element(d)));
    }

    // An element with two parents: X is listed by Document and by Sect. The model keeps one parent; the writer
    // writes X once, with /P of the parent the model has, and the other parent keeps its item. Removed with its
    // subtree, the object of X is null and the item of the other parent names nothing (7.3.10: "An indirect
    // reference to an undefined object shall not be considered an error ...; it shall be treated as a reference to
    // the null object") - the written document reads without X.
    {
        ContentStructureDocument document({ H::A });
        const int d = document.addElement("Document");
        const int s = document.addElement("Sect", d);
        const int x = document.addElement("P", d);
        document.addKid(s, document.elementObject(x));
        const PDFDocument original = document.build();

        const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&original, nullptr);
        QVERIFY(model);
        QCOMPARE(model->getElements().size(), size_t(4));
        const ElementId shared = ContentStructureFixture::element(model, document.element(x));
        const ElementId parent = model->getElement(shared)->parent;
        const int parentIndex = parent == ContentStructureFixture::element(model, document.element(d)) ? d : s;
        const int otherIndex = parentIndex == d ? s : d;
        QCOMPARE(parent, ContentStructureFixture::element(model, document.element(parentIndex)));

        PDFContentStructureProperties properties;
        properties.title = QStringLiteral("T");
        QString errorText;
        const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(shared, properties) }, &errorText);
        QVERIFY2(changed, qPrintable(errorText));
        const PDFDocumentPointer written = H::writeModel(original, *changed);
        QVERIFY(written);
        QCOMPARE(H::dictionary(*written, document.element(x))->get("P"), document.elementObject(parentIndex));
        QCOMPARE(H::dictionary(*written, document.element(x))->get("T"), PDFObject::createString("T"));
        QCOMPARE(written->getObjectByReference(document.element(otherIndex)), original.getObjectByReference(document.element(otherIndex)));

        const PDFContentStructureModelPointer removed = apply(model, { H::createRemove(shared, Change::Removal::RemoveSubtree) }, &errorText);
        QVERIFY2(removed, qPrintable(errorText));
        const PDFDocumentPointer writtenRemoved = H::writeModel(original, *removed);
        QVERIFY(writtenRemoved);
        QVERIFY(writtenRemoved->getObjectByReference(document.element(x)).isNull());
        const PDFContentStructureModelPointer reread = PDFContentStructureModel::read(writtenRemoved.data(), nullptr);
        QVERIFY(reread);
        QCOMPARE(reread->getElements().size(), size_t(3));
        QCOMPARE(ContentStructureFixture::element(reread, document.element(x)), ElementId(-1));
    }

    // The checks of the writer: a model is written only into the document it was read from
    {
        ContentStructureSections sections;
        const PDFContentStructureModelPointer model = sections.read();
        PDFContentStructureProperties properties;
        properties.title = QStringLiteral("T");
        QString errorText;
        const PDFContentStructureModelPointer changed = apply(model, { H::createProperties(sections.id(model, sections.G), properties), H::createAssignKey(sections.pages[3], 3) }, &errorText);
        QVERIFY2(changed, qPrintable(errorText));

        // The object of a changed element is gone
        PDFDocumentBuilder builder(sections.builtDocument().data());
        builder.setObject(sections.document.element(sections.G), PDFObject());
        QCOMPARE(PDFStructureTreeWriter::check(&builder, *changed), QStringLiteral("The structure element %1 is not in the document.").arg(sections.document.element(sections.G).objectNumber));

        // The page, which got a key, is gone: nothing is written
        PDFDocumentBuilder pageBuilder(sections.builtDocument().data());
        pageBuilder.setObject(sections.pages[3], PDFObject());
        const PDFObjectStorage::PDFObjects before = pageBuilder.getStorage()->getObjects();
        const PDFStructureTreeWriteResult result = PDFStructureTreeWriter::write(&pageBuilder, *changed);
        QVERIFY(!result.isWritten);
        QVERIFY(result.errors == std::vector<QString>{ QStringLiteral("The page object %1 of a tagged page is not in the document.").arg(sections.pages[3].objectNumber) });
        QVERIFY(pageBuilder.getStorage()->getObjects() == before);

        // A model, which is not modified, and no builder
        PDFDocumentBuilder plainBuilder(sections.builtDocument().data());
        QVERIFY(!PDFStructureTreeWriter::write(&plainBuilder, *model).isWritten);
        QVERIFY(PDFStructureTreeWriter::write(&plainBuilder, *model).errors.empty());
        QVERIFY(!PDFStructureTreeWriter::write(nullptr, *changed).isWritten);
        QCOMPARE(PDFStructureTreeWriter::write(nullptr, *changed).errors.size(), size_t(1));
    }
}

void ContentStructureTest::writeUnloadedPagesUntouched()
{
    using H = ContentStructureTestHelper;

    // P has content on the pages 0 and 1; only the page 0 is loaded, and P is removed (contract 4, DeleteTag). The
    // document writer writes the page 0 without the wrap; of the page 1 nothing is read or written - its content
    // stream is the object it was, with a sequence nobody owns (14.7.5.4: the parent tree gives null for it).
    const QByteArray tagged = "/P << /MCID 0 >> BDC " + H::A + " EMC";
    ContentStructureDocument document({ tagged, tagged });
    const int d = document.addElement("Document");
    const int e = document.addElement("P", d, 0);
    document.addContent(e, 0, 0);
    document.addContent(e, 1, 0, true);
    ContentStructureFixture fixture(document.build());
    fixture.load();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createDeleteTag({ fixture.element(document.element(e)) }, Change::Removal::DetachContent), &errorText), qPrintable(errorText));
    QVERIFY(!fixture.container(fixture.session()->getPageKey(1)));

    PDFContentWriteResult result;
    const PDFDocumentPointer written = fixture.writeDocument(&result);
    QVERIFY(written);
    QVERIFY(result.isStructureChanged);
    QCOMPARE(result.pagesChanged, std::vector<PDFInteger>{ 0 });

    // The page 0 has the bare path; the page 1 has the same page object and the same stream object
    QCOMPARE(H::pageContent(*written, 0), H::tokens(H::A));
    const PDFDocument& original = *fixture.document();
    QCOMPARE(written->getObjectByReference(document.page(1)), original.getObjectByReference(document.page(1)));
    const PDFObject& contents = H::dictionary(original, document.page(1))->get("Contents");
    QVERIFY(contents.isReference());
    QCOMPARE(written->getObjectByReference(contents.getReference()), original.getObjectByReference(contents.getReference()));
    QCOMPARE(H::pageContent(*written, 1), H::tokens(tagged));

    // The element is gone: its object null, its parent without /K, the parent tree with nulls
    QVERIFY(written->getObjectByReference(document.element(e)).isNull());
    QVERIFY(!H::dictionary(*written, document.element(d))->hasKey("K"));
    QCOMPARE(H::parentTreeValue(*written, 0), Documents::createArrayObject({ PDFObject() }));
    QCOMPARE(H::parentTreeValue(*written, 1), Documents::createArrayObject({ PDFObject() }));
}

void ContentStructureTest::namespaceNewElement()
{
    using H = ContentStructureTestHelper;

    // ISO 32000-2, Table 355: /NS - "An indirect reference to a namespace dictionary ... If not present, the element
    // shall be considered to be in the default standard structure namespace"; 14.8.6.1: the default one is that of PDF
    // 1.7, the one of PDF 2.0 is "http://iso.org/pdf2/ssn"; Annex M: Aside and Hn (n > 6) are defined in the namespace
    // of PDF 2.0 only, P in both. Table 356: the namespace dictionary has /Type /Namespace and /NS (a text string);
    // Table 354, 14.8.6.2: it is listed in /Namespaces of the root. 7.7.2, Table 29: /Version of the catalog.
    // The root maps Title to H1 (/RoleMap, 14.7.3) - it is the map of the default namespace only.
    ContentStructureDocument document({ H::A });
    const int d = document.addElement("Document");
    const int oldTitle = document.addElement("Title", d);
    document.setRootEntries({ { "RoleMap", Documents::createDictionaryObject({ { "Title", PDFObject::createName("H1") } }) } });
    const PDFDocument built = document.build();
    const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&built, nullptr);
    const ElementId documentElement = ContentStructureFixture::element(model, document.element(d));
    QCOMPARE(model->getElement(ContentStructureFixture::element(model, document.element(oldTitle)))->standardType, QByteArray("H1"));

    const ElementId aside = ElementId(model->getElements().size());
    const ElementId paragraph = aside + 1;
    const ElementId heading = aside + 2;
    const ElementId title = aside + 3;
    QString errorText;
    const PDFContentStructureModelPointer edited = apply(model, { H::createAdd(aside, documentElement, -1, "Aside"), H::createAdd(paragraph, documentElement, -1, "P"),
                                                                  H::createAdd(heading, documentElement, -1, "H7"), H::createAdd(title, documentElement, -1, "Title") }, &errorText);
    QVERIFY2(edited, qPrintable(errorText));
    QVERIFY(edited->getElement(aside)->hasNewNamespace && edited->getElement(heading)->hasNewNamespace && edited->getElement(title)->hasNewNamespace);
    QVERIFY(!edited->getElement(paragraph)->hasNewNamespace);
    QCOMPARE(edited->getElement(title)->standardType, QByteArray("Title"));
    QCOMPARE(edited->getElement(aside)->standardType, QByteArray("Aside"));

    const PDFDocumentPointer written = H::writeModel(built, *edited);
    QVERIFY(written);
    const PDFObject& namespaces = H::root(*written)->get("Namespaces");
    QVERIFY(namespaces.isArray() && namespaces.getArray()->getCount() == 1);
    const PDFObject namespaceReference = namespaces.getArray()->getItem(0);
    QVERIFY(namespaceReference.isReference());
    QCOMPARE(written->getObject(namespaceReference), Documents::createDictionaryObject({ { "Type", PDFObject::createName("Namespace") }, { "NS", PDFObject::createString("http://iso.org/pdf2/ssn") } }));
    QCOMPARE(H::catalog(*written)->get("Version"), PDFObject::createName("2.0"));

    // Read again: /NS of the three new elements names it, P and the Document have none (the new Title is the last
    // element of its type: the old one stands before it)
    const PDFContentStructureModelPointer reread = PDFContentStructureModel::read(written.data(), nullptr);
    for (const char* type : { "Aside", "H7", "Title" })
    {
        ElementId id = -1;
        for (const PDFContentStructureElement& element : reread->getElements())
        {
            id = element.type == type ? element.id : id;
        }
        QCOMPARE(H::otherEntry(*reread, id, "NS"), namespaceReference);
        QCOMPARE(reread->getElement(id)->standardType, QByteArray(type));
    }
    QVERIFY(H::otherEntry(*reread, H::elementOfType(*reread, "P"), "NS").isNull());
    QVERIFY(H::otherEntry(*reread, H::elementOfType(*reread, "Document"), "NS").isNull());

    // Only elements of the default namespace: nothing of the namespaces is written, the version stays
    const PDFContentStructureModelPointer plain = apply(model, { H::createAdd(aside, documentElement, -1, "P") }, &errorText);
    const PDFDocumentPointer plainWritten = H::writeModel(built, *plain);
    QVERIFY(plainWritten && !H::root(*plainWritten)->hasKey("Namespaces") && !H::catalog(*plainWritten)->hasKey("Version"));

    // The header says 2.0 already: the catalog gets no /Version
    const PDFDocumentPointer modern = H::writeModel(built, *edited, PDFVersion(2, 0));
    QVERIFY(modern && !H::catalog(*modern)->hasKey("Version"));
}

void ContentStructureTest::namespaceReused()
{
    using H = ContentStructureTestHelper;

    // A namespace dictionary of the document with the name of PDF 2.0 is reused (14.7.4.2: the name identifies the
    // namespace; a text string, 7.9.2.2: here in UTF-16BE with its byte order mark): /NS of the new element names it,
    // /Namespaces is not written again
    QByteArray utf16 = QByteArray("\xFE\xFF", 2);
    for (const char character : QByteArray("http://iso.org/pdf2/ssn"))
    {
        utf16.append('\0').append(character);
    }

    ContentStructureDocument document({ H::A });
    const int d = document.addElement("Document");
    const PDFObject other = H::namespaceObject(document.builder(), "http://www.w3.org/1998/Math/MathML");
    const PDFObject version2 = H::namespaceObject(document.builder(), utf16);
    const PDFObject namespaces = Documents::createArrayObject({ other, version2 });
    document.setRootEntries({ { "Namespaces", namespaces } });
    const PDFDocument built = document.build();
    const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&built, nullptr);

    const ElementId strong = ElementId(model->getElements().size());
    QString errorText;
    const PDFContentStructureModelPointer edited = apply(model, { H::createAdd(strong, ContentStructureFixture::element(model, document.element(d)), -1, "Strong") }, &errorText);
    QVERIFY2(edited, qPrintable(errorText));
    QVERIFY(!edited->getElement(strong)->hasNewNamespace);
    QCOMPARE(H::otherEntry(*edited, strong, "NS"), version2);

    const PDFDocumentPointer written = H::writeModel(built, *edited);
    QVERIFY(written);
    QCOMPARE(H::root(*written)->get("Namespaces"), namespaces);
    const PDFContentStructureModelPointer reread = PDFContentStructureModel::read(written.data(), nullptr);
    QCOMPARE(H::otherEntry(*reread, H::elementOfType(*reread, "Strong"), "NS"), version2);
    QCOMPARE(H::catalog(*written)->get("Version"), PDFObject::createName("2.0"));

    // A DIRECT dictionary of that name cannot be named by /NS (Table 355: an indirect reference): a new one is made,
    // the direct one stays at its place in the new array
    ContentStructureDocument directDocument({ H::A });
    const int directD = directDocument.addElement("Document");
    const PDFObject direct = Documents::createDictionaryObject({ { "Type", PDFObject::createName("Namespace") }, { "NS", PDFObject::createString("http://iso.org/pdf2/ssn") } });
    directDocument.setRootEntries({ { "Namespaces", Documents::createArrayObject({ direct }) } });
    const PDFDocument directBuilt = directDocument.build();
    const PDFContentStructureModelPointer directModel = PDFContentStructureModel::read(&directBuilt, nullptr);
    const ElementId directStrong = ElementId(directModel->getElements().size());
    const PDFContentStructureModelPointer directEdited = apply(directModel, { H::createAdd(directStrong, ContentStructureFixture::element(directModel, directDocument.element(directD)), -1, "Strong") }, &errorText);
    QVERIFY2(directEdited, qPrintable(errorText));
    QVERIFY(directEdited->getElement(directStrong)->hasNewNamespace);
    const PDFDocumentPointer directWritten = H::writeModel(directBuilt, *directEdited);
    QVERIFY(directWritten);
    const PDFObject& directNamespaces = H::root(*directWritten)->get("Namespaces");
    QVERIFY(directNamespaces.isArray() && directNamespaces.getArray()->getCount() == 2);
    QCOMPARE(directNamespaces.getArray()->getItem(0), direct);
    QVERIFY(directNamespaces.getArray()->getItem(1).isReference());
}

void ContentStructureTest::namespaceFirstTagging()
{
    using H = ContentStructureTestHelper;

    // R28's trap: the first tagging of a document without tags with a type only PDF 2.0 defines. The new root gets
    // /Namespaces from the writer (not from the model - the root of the model must stay "new": check of the writer
    // allows a first tagging only), Em gets /NS, the Document element none (Annex M: Document is in both)
    ContentStructureFixture fixture(Documents::createDocument(H::A, &Documents::createNoResources));
    const PDFContentContainerKey key = fixture.load();
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0) }, QByteArray("Em")), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(key), H::tokens("/Em << /MCID 0 >> BDC " + H::A + " EMC"));

    const PDFDocumentPointer written = fixture.writeDocument();
    QVERIFY(written);
    const PDFObject& namespaces = H::root(*written)->get("Namespaces");
    QVERIFY(namespaces.isArray() && namespaces.getArray()->getCount() == 1);
    const PDFContentStructureModelPointer reread = PDFContentStructureModel::read(written.data(), nullptr);
    QCOMPARE(H::otherEntry(*reread, H::elementOfType(*reread, "Em"), "NS"), namespaces.getArray()->getItem(0));
    QVERIFY(H::otherEntry(*reread, H::elementOfType(*reread, "Document"), "NS").isNull());
    QCOMPARE(H::catalog(*written)->get("Version"), PDFObject::createName("2.0"));
    QCOMPARE(H::catalog(*written)->get("MarkInfo"), Documents::createDictionaryObject({ { "Marked", PDFObject::createBool(true) } }));
}

void ContentStructureTest::namespaceTypeChange()
{
    using H = ContentStructureTestHelper;

    // R28-7: the namespace follows the type the editor sets (Table 355, /NS; 14.8.6.2; Annex M)
    ContentStructureDocument document({ H::A });
    const PDFObject mathML = H::namespaceObject(document.builder(), "http://www.w3.org/1998/Math/MathML");
    const PDFObject version2 = H::namespaceObject(document.builder(), "http://iso.org/pdf2/ssn");
    const PDFObject version17 = H::namespaceObject(document.builder(), "http://iso.org/pdf/ssn");
    const int d = document.addElement("Document");
    const int p = document.addElement("P", d);
    const int aside = document.addElement("Aside", d, -1, { { "NS", version2 } });
    const int math = document.addElement("math", d, -1, { { "NS", mathML } });
    const int sect = document.addElement("Sect", d, -1, { { "NS", version17 } });

    // R29-5: a namespace dictionary without /NS (no name), and an /NS, which is a reference to nothing (7.3.10: null)
    const PDFObject unnamed = Documents::addObject(document.builder(), Documents::createDictionaryObject({ { "Type", PDFObject::createName("Namespace") } }));
    const int nameless = document.addElement("x", d, -1, { { "NS", unnamed } });
    const int dangling = document.addElement("Strong", d, -1, { { "NS", PDFObject::createReference(PDFObjectReference(9999, 0)) } });
    QByteArray hostileName("\xFE\xFF", 2);
    for (const QChar character : QString(QChar(0x202E)) + QStringLiteral("urn:") + QChar(0x0007) + QString(1000, QLatin1Char('n')))
    {
        hostileName.append(char(character.unicode() >> 8));
        hostileName.append(char(character.unicode() & 0xFF));
    }
    const PDFObject hostileNamespace = H::namespaceObject(document.builder(), hostileName);
    const int hostile = document.addElement("z", d, -1, { { "NS", hostileNamespace } });
    document.setRootEntries({ { "Namespaces", Documents::createArrayObject({ mathML, version2, version17, unnamed, hostileNamespace }) } });
    const PDFDocument built = document.build();
    const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&built, nullptr);
    auto id = [&](int index) { return ContentStructureFixture::element(model, document.element(index)); };
    auto type = [](const QByteArray& name) { PDFContentStructureProperties properties; properties.type = name; return properties; };

    // 14.8.6.3: MathML needs no role map - its types are no standard types
    QCOMPARE(model->getElement(id(math))->standardType, QByteArray());

    QString errorText;

    // P (no /NS) -> Aside: the namespace of PDF 2.0 of the document; and back to P: no /NS
    const PDFContentStructureModelPointer toAside = apply(model, { H::createProperties(id(p), type("Aside")) }, &errorText);
    QVERIFY2(toAside, qPrintable(errorText));
    QCOMPARE(H::otherEntry(*toAside, id(p), "NS"), version2);
    const PDFContentStructureModelPointer backToP = apply(toAside, { H::createProperties(id(p), type("P")) }, &errorText);
    QVERIFY2(backToP, qPrintable(errorText));
    QVERIFY(H::otherEntry(*backToP, id(p), "NS").isNull() && !backToP->getElement(id(p))->hasNewNamespace);

    // Aside of the namespace of PDF 2.0 -> Sect (PDF 1.7 only): the default namespace
    const PDFContentStructureModelPointer toSect = apply(model, { H::createProperties(id(aside), type("Sect")) }, &errorText);
    QVERIFY2(toSect, qPrintable(errorText));
    QVERIFY(H::otherEntry(*toSect, id(aside), "NS").isNull());
    QCOMPARE(toSect->getElement(id(aside))->standardType, QByteArray("Sect"));

    // Sect of the explicit namespace of PDF 1.7 -> P: the default namespace (the same one, without /NS)
    const PDFContentStructureModelPointer sectToP = apply(model, { H::createProperties(id(sect), type("P")) }, &errorText);
    QVERIFY2(sectToP, qPrintable(errorText));
    QVERIFY(H::otherEntry(*sectToP, id(sect), "NS").isNull());

    // math of MathML -> Figure: a standard type, the default namespace; -> Em: the namespace of PDF 2.0
    const PDFContentStructureModelPointer mathToFigure = apply(model, { H::createProperties(id(math), type("Figure")) }, &errorText);
    QVERIFY2(mathToFigure, qPrintable(errorText));
    QVERIFY(H::otherEntry(*mathToFigure, id(math), "NS").isNull());
    QCOMPARE(mathToFigure->getElement(id(math))->standardType, QByteArray("Figure"));
    const PDFContentStructureModelPointer mathToEm = apply(model, { H::createProperties(id(math), type("Em")) }, &errorText);
    QVERIFY2(mathToEm, qPrintable(errorText));
    QCOMPARE(H::otherEntry(*mathToEm, id(math), "NS"), version2);

    // math -> mi (a type of its own namespace, which the editor does not map): refused, nothing changed
    QVERIFY(!apply(model, { H::createProperties(id(math), type("mi")) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The tag is in the namespace http://www.w3.org/1998/Math/MathML; its type can be changed to a standard type only."));

    // A namespace without a name is another namespace too (not the default one), and the text names no "?"; to a
    // standard type it changes as MathML does
    QVERIFY(!apply(model, { H::createProperties(id(nameless), type("y")) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The tag is in a namespace without a name; its type can be changed to a standard type only."));

    // A hostile name of a namespace (FX39): U+202E (a direction override), "urn:", U+0007 and 1 000 times "n" (a text
    // string in UTF-16BE, 7.9.2.2) is quoted without the two characters and cut to 256 characters, the last one "…":
    // "urn:", 251 times "n", "…"
    QVERIFY(!apply(model, { H::createProperties(id(hostile), type("y")) }, &errorText));
    QCOMPARE(errorText, QStringLiteral("The tag is in the namespace urn:%1%2; its type can be changed to a standard type only.").arg(QString(251, QLatin1Char('n'))).arg(QChar(0x2026)));
    const PDFContentStructureModelPointer namelessToP = apply(model, { H::createProperties(id(nameless), type("P")) }, &errorText);
    QVERIFY2(namelessToP, qPrintable(errorText));
    QVERIFY(H::otherEntry(*namelessToP, id(nameless), "NS").isNull());

    // An /NS to nothing is no /NS: the default namespace, where any type can be set (/RoleMap maps it)
    const PDFContentStructureModelPointer danglingToCustom = apply(model, { H::createProperties(id(dangling), type("Custom")) }, &errorText);
    QVERIFY2(danglingToCustom, qPrintable(errorText));
    QCOMPARE(danglingToCustom->getElement(id(dangling))->standardType, QByteArray("Custom"));

    // Without a namespace dictionary of PDF 2.0 in the document: the writer makes one (hasNewNamespace)
    ContentStructureDocument bare({ H::A });
    const int bareD = bare.addElement("Document");
    const int bareP = bare.addElement("P", bareD);
    const PDFDocument bareBuilt = bare.build();
    const PDFContentStructureModelPointer bareModel = PDFContentStructureModel::read(&bareBuilt, nullptr);
    const ElementId bareId = ContentStructureFixture::element(bareModel, bare.element(bareP));
    const PDFContentStructureModelPointer bareAside = apply(bareModel, { H::createProperties(bareId, type("Aside")) }, &errorText);
    QVERIFY2(bareAside, qPrintable(errorText));
    QVERIFY(bareAside->getElement(bareId)->hasNewNamespace && H::otherEntry(*bareAside, bareId, "NS").isNull());
}

void ContentStructureTest::namespaceRoleMapNS()
{
    using H = ContentStructureTestHelper;

    // 14.8.6.2: an element of an explicit namespace is mapped by /RoleMapNS of that namespace (Table 356: a value is a
    // type of the default standard namespace, or [type, namespace]), never by /RoleMap of the root; the mapping is
    // followed across namespaces (a circle ends at the visited pair). The table attributes use the type after it.
    ContentStructureDocument document({ H::A });
    const PDFObject version2 = H::namespaceObject(document.builder(), "http://iso.org/pdf2/ssn");
    const PDFObject second = Documents::addObject(document.builder(), PDFObject());
    const PDFObject custom = H::namespaceObject(document.builder(), "urn:custom", Documents::createDictionaryObject({ { "Heading", Documents::createArrayObject({ PDFObject::createName("H1"), version2 }) },
                                                                                                                        { "cell", PDFObject::createName("TD") },
                                                                                                                        { "x", Documents::createArrayObject({ PDFObject::createName("y"), second }) } }));
    // The second namespace is listed nowhere in /Namespaces: it is read, where the mapping names it
    document.builder()->setObject(second.getReference(), Documents::createDictionaryObject({ { "Type", PDFObject::createName("Namespace") }, { "NS", PDFObject::createString("urn:second") },
                                                                                            { "RoleMapNS", Documents::createDictionaryObject({ { "y", Documents::createArrayObject({ PDFObject::createName("x"), custom }) } }) } }));
    const int d = document.addElement("Document");
    const int heading = document.addElement("Heading", d, -1, { { "NS", custom } });
    const int table = document.addElement("Table", d);
    const int row = document.addElement("TR", table);
    const int cell = document.addElement("cell", row, -1, { { "NS", custom } });
    const int circle = document.addElement("x", d, -1, { { "NS", custom } });
    const int title = document.addElement("Title", d, -1, { { "NS", version2 } });
    const int plainTitle = document.addElement("Title", d);
    const int dangling = document.addElement("Strong", d, -1, { { "NS", PDFObject::createReference(PDFObjectReference(9999, 0)) } });
    const int direct = document.addElement("Strong", d, -1, { { "NS", PDFObject::createInteger(5) } });

    // R29-5: a TH of a foreign namespace without /RoleMapNS (in a row of the table), and math of MathML (14.8.6.3: it
    // needs no role map - its types are no standard types)
    const PDFObject foreign = H::namespaceObject(document.builder(), "urn:x");
    const PDFObject mathML = H::namespaceObject(document.builder(), "http://www.w3.org/1998/Math/MathML");
    const int foreignCell = document.addElement("TH", row, -1, { { "NS", foreign } });
    const int math = document.addElement("math", d, -1, { { "NS", mathML } });
    document.setRootEntries({ { "Namespaces", Documents::createArrayObject({ version2, custom, foreign, mathML, PDFObject::createInteger(7) }) },
                              { "RoleMap", Documents::createDictionaryObject({ { "Title", PDFObject::createName("H1") }, { "Strong", PDFObject::createName("Span") } }) } });
    const PDFDocument built = document.build();
    const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&built, nullptr);
    QVERIFY(model && model->isComplete());
    auto elementId = [&](int index) { return ContentStructureFixture::element(model, document.element(index)); };
    auto standardType = [&](int index) { return model->getElement(elementId(index))->standardType; };

    // A standard type only where the mapping ends in a standard structure namespace (14.8.6.2)
    QCOMPARE(standardType(heading), QByteArray("H1"));       // custom -> [H1, PDF 2.0]: H1 has no mapping there
    QCOMPARE(standardType(cell), QByteArray("TD"));          // custom -> TD of the default namespace
    QCOMPARE(standardType(circle), QByteArray());            // x -> [y, second] -> [x, custom]: the visited pair ends it, in no standard namespace
    QCOMPARE(standardType(title), QByteArray("Title"));      // the namespace of PDF 2.0: /RoleMap of the root does not apply
    QCOMPARE(standardType(plainTitle), QByteArray("H1"));    // no /NS: /RoleMap
    QCOMPARE(standardType(dangling), QByteArray("Span"));    // /NS is a reference to nothing - null (7.3.10), no entry (7.3.7): /RoleMap
    QVERIFY(H::otherEntry(*model, elementId(dangling), "NS").isNull());
    QCOMPARE(standardType(direct), QByteArray());            // /NS is no reference: no namespace dictionary, no standard type, not by /RoleMap
    QCOMPARE(standardType(foreignCell), QByteArray());       // urn:x has no mapping of TH: no standard type
    QCOMPARE(standardType(math), QByteArray());              // MathML: no standard type

    // "Is this a TD": the cell of the custom namespace mapped to TD is a cell of the table; the TH of urn:x is no header
    // cell (the table has none)
    const PDFContentTableAttributes attributes = model->getTableAttributes(elementId(cell));
    QVERIFY(attributes.isCell);
    QCOMPARE(attributes.table, elementId(table));
    const PDFContentTableAttributes foreignAttributes = model->getTableAttributes(elementId(foreignCell));
    QVERIFY(!foreignAttributes.isCell && !foreignAttributes.isHeaderCell);
    QCOMPARE(model->getTableHeaderCells(elementId(table)).size(), size_t(0));
}

void ContentStructureTest::namespaceHostile()
{
    using H = ContentStructureTestHelper;

    // /Namespaces of the document, which is no array, and an indirect array with items, which are no dictionaries (a
    // number, a stream, a reference to nothing): the writer writes a NEW direct array with the items, which resolve to a
    // dictionary (Table 354: an array of namespace dictionaries, 14.7.4.2; a value, which is no array, first when it is
    // one) and the new namespace behind them; the indirect array of the document is not changed in place. A stream,
    // whose dictionary has the name of PDF 2.0, is no namespace dictionary: it is not reused (R29-6).
    enum class Value { Number, Dictionary, IndirectArray };
    for (const Value kind : { Value::Number, Value::Dictionary, Value::IndirectArray })
    {
        ContentStructureDocument document({ H::A });
        const int d = document.addElement("Document");
        const PDFObject foreign = H::namespaceObject(document.builder(), "urn:foreign");
        const PDFObject stream = Documents::addStreamObject(document.builder(), { { "Type", PDFObject::createName("Namespace") }, { "NS", PDFObject::createString("http://iso.org/pdf2/ssn") } }, QByteArray());
        const PDFObject nothing = PDFObject::createReference(PDFObjectReference(9999, 0));
        const PDFObject itemsObject = Documents::createArrayObject({ PDFObject::createInteger(7), stream, foreign, nothing });
        const PDFObject arrayObject = Documents::addObject(document.builder(), itemsObject);
        const PDFObject values[] = { PDFObject::createInteger(5), foreign, arrayObject };
        document.setRootEntries({ { "Namespaces", values[int(kind)] } });
        const PDFDocument built = document.build();
        const PDFContentStructureModelPointer model = PDFContentStructureModel::read(&built, nullptr);
        QVERIFY(model && model->isComplete());

        const ElementId added = ElementId(model->getElements().size());
        QString errorText;
        const PDFContentStructureModelPointer edited = apply(model, { H::createAdd(added, ContentStructureFixture::element(model, document.element(d)), -1, "Aside") }, &errorText);
        QVERIFY2(edited, qPrintable(errorText));
        QVERIFY(edited->getElement(added)->hasNewNamespace);

        const PDFDocumentPointer written = H::writeModel(built, *edited);
        QVERIFY(written);
        const PDFObject& namespaces = H::root(*written)->get("Namespaces");
        QVERIFY(namespaces.isArray());
        const PDFArray* array = namespaces.getArray();
        switch (kind)
        {
            case Value::Number:
                QCOMPARE(array->getCount(), size_t(1));
                break;

            case Value::Dictionary:
            case Value::IndirectArray:
                QCOMPARE(array->getCount(), size_t(2));
                QCOMPARE(array->getItem(0), foreign);
                break;
        }
        if (kind == Value::IndirectArray)
        {
            QCOMPARE(written->getObject(arrayObject), itemsObject);
        }

        const PDFObject& created = array->getItem(array->getCount() - 1);
        QVERIFY(created.isReference() && created != stream);
        QCOMPARE(written->getObject(created), Documents::createDictionaryObject({ { "Type", PDFObject::createName("Namespace") }, { "NS", PDFObject::createString("http://iso.org/pdf2/ssn") } }));
    }
}

void ContentStructureTest::namespaceUndoAndSecondWrite()
{
    using H = ContentStructureTestHelper;

    // Undo and redo of a command, which needs the namespace; two writes of one model give the same objects; after the
    // write and a new reading the namespace of the written document is reused - nothing of the namespaces is new
    ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " EMC " + H::B });
    ContentStructureFixture fixture(paragraph.document.build());
    const PDFContentContainerKey key = fixture.load();
    const PDFContentStructureModelPointer original = fixture.model();
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 1) }, QByteArray("Aside")), &errorText), qPrintable(errorText));
    const PDFContentStructureModelPointer tagged = fixture.model();
    const ElementId aside = H::elementOfType(*tagged, "Aside");
    QVERIFY(tagged->getElement(aside)->hasNewNamespace);

    QVERIFY(fixture.session()->undo().has_value());
    QVERIFY(fixture.model()->isEqual(*original));
    QVERIFY(fixture.session()->redo().has_value());
    QVERIFY(fixture.model()->isEqual(*tagged));

    PDFDocumentBuilder firstBuilder(fixture.document().data());
    PDFDocumentBuilder secondBuilder(fixture.document().data());
    QVERIFY(PDFStructureTreeWriter::write(&firstBuilder, *fixture.model()).isWritten);
    QVERIFY(PDFStructureTreeWriter::write(&secondBuilder, *fixture.model()).isWritten);
    QVERIFY(firstBuilder.getStorage()->getObjects() == secondBuilder.getStorage()->getObjects());

    const PDFDocument written = firstBuilder.build();
    const PDFObject namespaces = H::root(written)->get("Namespaces");
    const PDFContentStructureModelPointer reread = PDFContentStructureModel::read(&written, nullptr);
    const ElementId added = ElementId(reread->getElements().size());
    const PDFContentStructureModelPointer again = apply(reread, { H::createAdd(added, H::elementOfType(*reread, "Document"), -1, "Strong") }, &errorText);
    QVERIFY2(again, qPrintable(errorText));
    QVERIFY(!again->getElement(added)->hasNewNamespace);
    QCOMPARE(H::otherEntry(*again, added, "NS"), namespaces.getArray()->getItem(0));
    const PDFDocumentPointer writtenAgain = H::writeModel(written, *again);
    QVERIFY(writtenAgain);
    QCOMPARE(H::root(*writtenAgain)->get("Namespaces"), namespaces);
}

void ContentStructureTest::setTextsPdfDoc()
{
    using H = ContentStructureTestHelper;

    // 7.9.2.2: a text string is encoded in PDFDocEncoding or in UTF-16BE with the byte order mark. A text, whose
    // every character has a code in PDFDocEncoding (Annex D.3: e acute is 0xE9), is written so - the bytes of the
    // string are the codes. Table 355: /T, /Lang, /Alt, /E, /ActualText.
    ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " EMC" });
    paragraph.document.addElementEntries(paragraph.D, { { "T", PDFObject::createString("Old") } });
    ContentStructureFixture fixture(paragraph.document.build());
    fixture.load();
    const ElementId e = fixture.element(paragraph.document.element(paragraph.E));
    const ElementId d = fixture.element(paragraph.document.element(paragraph.D));

    PDFContentStructureProperties properties;
    properties.title = QStringLiteral("Figure 1");
    properties.alternateText = QString::fromUtf8("R\xC3\xA9sum\xC3\xA9");
    properties.language = QStringLiteral("en-US");
    properties.actualText = QStringLiteral("A");
    properties.expandedText = QStringLiteral("B");
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createSetTagProperties({ e }, properties), &errorText), qPrintable(errorText));

    // An empty text removes the key (contract 4)
    PDFContentStructureProperties noTitle;
    noTitle.title = QString();
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createSetTagProperties({ d }, noTitle), &errorText), qPrintable(errorText));

    const PDFDocumentPointer written = fixture.writeDocument();
    QVERIFY(written);
    const PDFDictionary* element = H::dictionary(*written, paragraph.document.element(paragraph.E));
    QVERIFY(element);
    QCOMPARE(element->get("T"), PDFObject::createString("Figure 1"));
    QCOMPARE(element->get("Alt"), PDFObject::createString("R\xE9sum\xE9"));
    QCOMPARE(element->get("Lang"), PDFObject::createString("en-US"));
    QCOMPARE(element->get("ActualText"), PDFObject::createString("A"));
    QCOMPARE(element->get("E"), PDFObject::createString("B"));

    QVERIFY(H::dictionary(*fixture.document(), paragraph.document.element(paragraph.D))->hasKey("T"));
    QVERIFY(!H::dictionary(*written, paragraph.document.element(paragraph.D))->hasKey("T"));

    // The content of the page is not touched by a change of the texts of a tag
    QCOMPARE(written->getObjectByReference(paragraph.document.page(0)), fixture.document()->getObjectByReference(paragraph.document.page(0)));
}

void ContentStructureTest::setTextsUnicode()
{
    using H = ContentStructureTestHelper;

    // 7.9.2.2: a text with a character outside of PDFDocEncoding is written in UTF-16BE: the bytes 254 and 255 (the
    // byte order mark U+FEFF), then two bytes per code unit, the high byte first - U+010D is 01 0D, "a" 00 61; a
    // character above U+FFFF is a surrogate pair (U+1F600 is D83D DE00). UTF-8 (the third encoding of PDF 2.0) is
    // not written (contract 4).
    ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " EMC" });
    ContentStructureFixture fixture(paragraph.document.build());
    fixture.load();
    const ElementId e = fixture.element(paragraph.document.element(paragraph.E));

    PDFContentStructureProperties properties;
    properties.title = QString(QChar(0x010D)) + QLatin1Char('a');
    properties.alternateText = QString::fromUcs4(U"\U0001F600");
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createSetTagProperties({ e }, properties), &errorText), qPrintable(errorText));

    const PDFDocumentPointer written = fixture.writeDocument();
    QVERIFY(written);
    const PDFDictionary* element = H::dictionary(*written, paragraph.document.element(paragraph.E));
    QVERIFY(element);
    QVERIFY(element->get("T").isString());
    QCOMPARE(element->get("T").getString().toHex(), QByteArray("feff010d0061"));
    QCOMPARE(element->get("Alt").getString().toHex(), QByteArray("feffd83dde00"));

    // Read again, the texts are the texts
    const PDFContentStructureModelPointer reread = PDFContentStructureModel::read(written.data(), nullptr);
    const PDFContentStructureElement* rereadElement = reread->getElement(ContentStructureFixture::element(reread, paragraph.document.element(paragraph.E)));
    QVERIFY(rereadElement);
    QCOMPARE(rereadElement->title.value_or(QString()), properties.title.value_or(QString()));
    QCOMPARE(rereadElement->alternateText.value_or(QString()), properties.alternateText.value_or(QString()));
}

void ContentStructureTest::deleteWithIdentifier()
{
    using H = ContentStructureTestHelper;

    // DeleteTag of an element with an /ID (contract 4): the document writer takes its entry out of /IDTree; the
    // entry of the other element stays
    ContentStructureTable table({ { "H2", { { "ID", PDFObject::createString("h2") } } }, { "N", { { "ID", PDFObject::createString("n") } } } });
    const PDFObject tree = H::nameTreeNode(table.document.builder(), { { "h2", table.document.elementObject(table.H2) }, { "n", table.document.elementObject(table.N) } });
    table.document.setRootEntries({ { "IDTree", tree } });
    ContentStructureFixture fixture(table.document.build());
    fixture.load();

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createDeleteTag({ fixture.element(table.document.element(table.H2)) }, Change::Removal::DetachContent), &errorText), qPrintable(errorText));

    PDFContentWriteResult result;
    const PDFDocumentPointer written = fixture.writeDocument(&result);
    QVERIFY(written);
    QVERIFY(result.isStructureChanged);
    QVERIFY(result.pagesChanged.empty());

    const auto names = H::names(*written, H::root(*written)->get("IDTree"));
    QVERIFY(names.has_value());
    const std::vector<std::pair<QByteArray, PDFObject>> expected = { { "n", table.document.elementObject(table.N) } };
    QVERIFY(*names == expected);
    QVERIFY(written->getObjectByReference(table.document.element(table.H2)).isNull());

    const PDFContentStructureModelPointer reread = PDFContentStructureModel::read(written.data(), nullptr);
    QCOMPARE(reread->getElementByIdentifier("h2"), ElementId(-1));
    QVERIFY(reread->getElementByIdentifier("n") > 0);
}

void ContentStructureTest::factsOfSession()
{
    using H = ContentStructureTestHelper;

    // Contract 1, "The facts of a run": the session counts what its APPLIED structure commands did - an element
    // moved or changed twice once, an undone command not; an element the session has added or removed counts as
    // added or removed only
    ContentStructureRemoval removal;
    ContentStructureFixture fixture(removal.document.build());
    const PDFContentContainerKey key = fixture.load();
    const ElementId d = fixture.element(removal.document.element(removal.D));
    const ElementId x = fixture.element(removal.document.element(removal.X));
    const ElementId y = fixture.element(removal.document.element(removal.Y));

    auto counts = [&fixture]()
    {
        const PDFContentEditSnapshotPointer snapshot = fixture.session()->createSnapshot();
        return QStringLiteral("%1 %2 %3").arg(snapshot->tagsMoved).arg(snapshot->tagsChanged).arg(snapshot->objectsMarkedAsArtifacts);
    };
    auto title = [](const QString& text)
    {
        PDFContentStructureProperties properties;
        properties.title = text;
        return properties;
    };
    QCOMPARE(counts(), QStringLiteral("0 0 0"));

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createMoveTag({ x }, d, 1), &errorText), qPrintable(errorText));
    QCOMPARE(counts(), QStringLiteral("1 0 0"));

    QVERIFY2(fixture.execute(PDFContentStructureCommands::createSetTagProperties({ x, y }, title(QStringLiteral("One"))), &errorText), qPrintable(errorText));
    QCOMPARE(counts(), QStringLiteral("1 2 0"));

    // The same elements once more: each is counted once
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createSetTagProperties({ x }, title(QStringLiteral("Two"))), &errorText), qPrintable(errorText));
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createMoveTag({ x }, d, 0), &errorText), qPrintable(errorText));
    QCOMPARE(counts(), QStringLiteral("1 2 0"));

    // The path A (the sequence 0 of Sect) becomes an artifact
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createMarkArtifact({ fixture.reference(key, Kind::Path, 0) }, QByteArray(), QByteArray()), &errorText), qPrintable(errorText));
    QCOMPARE(counts(), QStringLiteral("1 2 1"));

    // A refused command counts nothing
    QVERIFY(!fixture.execute(PDFContentStructureCommands::createMoveTag({ x }, x, 0), &errorText));
    QVERIFY(!fixture.execute(PDFContentStructureCommands::createSetTagProperties({ x }, title(QStringLiteral("Two"))), &errorText));
    QCOMPARE(counts(), QStringLiteral("1 2 1"));

    // An added element, which is changed and moved, counts as added only
    const PDFContentCommandPointer add = PDFContentStructureCommands::createAddTag(d, -1, QByteArray("Note"));
    QVERIFY2(fixture.execute(add, &errorText), qPrintable(errorText));
    const ElementId added = PDFContentStructureCommands::getAddedTag(add);
    QVERIFY(added > 0);
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createSetTagProperties({ added }, title(QStringLiteral("New"))), &errorText), qPrintable(errorText));
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createMoveTag({ added }, d, 0), &errorText), qPrintable(errorText));
    QCOMPARE(counts(), QStringLiteral("1 2 1"));
    QCOMPARE(fixture.model()->getAddedAndRemovedElementCounts(), std::make_pair(PDFInteger(1), PDFInteger(0)));

    // A removed element counts as removed only; the undo of the removal gives its count back
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createDeleteTag({ y }, Change::Removal::DetachContent), &errorText), qPrintable(errorText));
    QCOMPARE(counts(), QStringLiteral("1 1 1"));
    QCOMPARE(fixture.model()->getAddedAndRemovedElementCounts(), std::make_pair(PDFInteger(1), PDFInteger(1)));
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(counts(), QStringLiteral("1 2 1"));

    // Everything undone: nothing was done; one step again: the first move
    while (fixture.session()->getUndoStack()->canUndo())
    {
        QVERIFY(fixture.session()->undo().has_value());
    }
    QCOMPARE(counts(), QStringLiteral("0 0 0"));
    QVERIFY(fixture.session()->redo().has_value());
    QCOMPARE(counts(), QStringLiteral("1 0 0"));
    QVERIFY(fixture.session()->redo().has_value());
    QCOMPARE(counts(), QStringLiteral("1 2 0"));
}

// ---------------------------------------------------------------------------------------------------------------------
//  The listing and the run of the tool (contract 11; zadani.md 12.7)
// ---------------------------------------------------------------------------------------------------------------------

void ContentStructureTest::listTagOfObject()
{
    using H = ContentStructureTestHelper;

    // Contract 11: the key "tag" of an object inside of a regular sequence is { "element", "type", "mcid" }, inside
    // of an artifact { "artifact": true, "artifactType", "subtype" } (the two names only when given); an object,
    // which is not tagged, has none. A marked content node says also, what its operator says ("name", "mcid",
    // "artifact" - the form of stage E0). Every name of the document carries "origin": "document".
    const QByteArray content = "/P << /MCID 0 >> BDC " + H::A + " EMC "
                               "/Artifact << /Type /Pagination /Subtype /Footer >> BDC " + H::B + " EMC " +
                               H::C + " "
                               "/Span << /MCID 7 >> BDC " + H::A + " EMC "
                               "/Artifact BMC " + H::B + " EMC";
    ContentStructureParagraph paragraph({ content });
    ContentStructureFixture fixture(paragraph.document.build());
    fixture.load();

    const QString tagKey = QStringLiteral("tag");
    const QString elementText = QStringLiteral("tag:%1").arg(paragraph.document.element(paragraph.E).objectNumber);
    QCOMPARE(fixture.model()->getElementText(fixture.element(paragraph.document.element(paragraph.E))), elementText);

    const QJsonArray objects = PDFContentJson::writePage(fixture.session(), 0, PDFContentJson::ListOptions()).value(QStringLiteral("objects")).toArray();
    QCOMPARE(objects.size(), 5);
    auto child = [&objects](int index) { return objects[index].toObject().value(QStringLiteral("children")).toArray()[0].toObject(); };
    for (const int index : { 0, 1, 3, 4 })
    {
        QCOMPARE(objects[index].toObject().value(QStringLiteral("kind")).toString(), QStringLiteral("marked_content"));
        QCOMPARE(child(index).value(QStringLiteral("kind")).toString(), QStringLiteral("path"));
    }

    // The sequence of P and the path in it
    QCOMPARE(objects[0].toObject().value(tagKey).toObject(), QJsonObject({ { "name", "P" }, { "origin", "document" }, { "mcid", 0 }, { "element", elementText }, { "type", "P" } }));
    QCOMPARE(child(0).value(tagKey).toObject(), QJsonObject({ { "element", elementText }, { "type", "P" }, { "mcid", 0 }, { "origin", "document" } }));

    // The footer
    QCOMPARE(objects[1].toObject().value(tagKey).toObject(), QJsonObject({ { "name", "Artifact" }, { "origin", "document" }, { "artifact", true }, { "artifactType", "Pagination" }, { "subtype", "Footer" } }));
    QCOMPARE(child(1).value(tagKey).toObject(), QJsonObject({ { "artifact", true }, { "artifactType", "Pagination" }, { "subtype", "Footer" }, { "origin", "document" } }));

    // The bare path: no tag
    QCOMPARE(objects[2].toObject().value(QStringLiteral("kind")).toString(), QStringLiteral("path"));
    QVERIFY(!objects[2].toObject().contains(tagKey));

    // The sequence 7 nobody owns: the operator is described, the path in it is not tagged
    QCOMPARE(objects[3].toObject().value(tagKey).toObject(), QJsonObject({ { "name", "Span" }, { "origin", "document" }, { "mcid", 7 } }));
    QVERIFY(!child(3).contains(tagKey));

    // An artifact without a property list
    QCOMPARE(objects[4].toObject().value(tagKey).toObject(), QJsonObject({ { "name", "Artifact" }, { "origin", "document" }, { "artifact", true } }));
    QCOMPARE(child(4).value(tagKey).toObject(), QJsonObject({ { "artifact", true } }));

    // Without the structure model in the session nothing is tagged by an element; an artifact is an artifact
    ContentStructureFixture plain(*fixture.document());
    plain.loadPage(0);
    QVERIFY(!plain.model());
    const QJsonArray plainObjects = PDFContentJson::writePage(plain.session(), 0, PDFContentJson::ListOptions()).value(QStringLiteral("objects")).toArray();
    QCOMPARE(plainObjects.size(), 5);
    QCOMPARE(plainObjects[0].toObject().value(tagKey).toObject(), QJsonObject({ { "name", "P" }, { "origin", "document" }, { "mcid", 0 } }));
    QVERIFY(!plainObjects[0].toObject().value(QStringLiteral("children")).toArray()[0].toObject().contains(tagKey));
    QCOMPARE(plainObjects[4].toObject().value(QStringLiteral("children")).toArray()[0].toObject().value(tagKey).toObject(), QJsonObject({ { "artifact", true } }));
}

void ContentStructureTest::listReadingOrder()
{
    using H = ContentStructureTestHelper;

    // Contract 11: the page carries "structure": { "key", "readingOrder" } - the elements with content on the page
    // in the order of the structure tree (14.8.2.5.1: the depth-first traversal), not of the content. The content of
    // the page 0 is the sequence 1 (of H1), then the sequence 0 (of P); the tree is Document > [P, H1].
    ContentStructureDocument document({ "/H1 << /MCID 1 >> BDC " + H::A + " EMC /P << /MCID 0 >> BDC " + H::B + " EMC", H::A, H::A });
    const int d = document.addElement("Document");
    const int p = document.addElement("P", d, 0);
    document.addContent(p, 0, 0);
    const int h = document.addElement("H1", d, 0);
    document.addContent(h, 0, 1);
    document.setParentTreeItem(1, 0, -1);
    document.setPageKey(2, -1);
    ContentStructureFixture fixture(document.build());
    fixture.load(0);
    fixture.load(1);
    fixture.load(2);

    const QString structureKey = QStringLiteral("structure");
    auto text = [&document](int index) { return QStringLiteral("tag:%1").arg(document.element(index).objectNumber); };

    QCOMPARE(PDFContentJson::writePage(fixture.session(), 0, PDFContentJson::ListOptions()).value(structureKey).toObject(),
             QJsonObject({ { "key", 0 }, { "readingOrder", QJsonArray{ text(p), text(h) } } }));

    // A page without tagged content, and a page without /StructParents
    QCOMPARE(PDFContentJson::writePage(fixture.session(), 1, PDFContentJson::ListOptions()).value(structureKey).toObject(),
             QJsonObject({ { "key", 1 }, { "readingOrder", QJsonArray() } }));
    QCOMPARE(PDFContentJson::writePage(fixture.session(), 2, PDFContentJson::ListOptions()).value(structureKey).toObject(),
             QJsonObject({ { "readingOrder", QJsonArray() } }));

    // After MoveTag of H1 in front of P the order follows the tree
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentStructureCommands::createMoveTag({ fixture.element(document.element(h)) }, fixture.element(document.element(d)), 0), &errorText), qPrintable(errorText));
    QCOMPARE(PDFContentJson::writePage(fixture.session(), 0, PDFContentJson::ListOptions()).value(structureKey).toObject().value(QStringLiteral("readingOrder")).toArray(),
             QJsonArray({ text(h), text(p) }));

    // The structure is not loaded, or the document has none: no "structure"
    ContentStructureFixture notLoaded(*fixture.document());
    notLoaded.loadPage(0);
    QVERIFY(!PDFContentJson::writePage(notLoaded.session(), 0, PDFContentJson::ListOptions()).contains(structureKey));

    ContentStructureFixture plain(Documents::createDocument(H::A, &Documents::createNoResources));
    plain.load(0);
    QVERIFY(plain.model() && plain.model()->isEmpty());
    const QJsonObject plainPage = PDFContentJson::writePage(plain.session(), 0, PDFContentJson::ListOptions());
    QVERIFY(plainPage.contains(QStringLiteral("objects")));
    QVERIFY(!plainPage.contains(structureKey));
}

void ContentStructureTest::toolTagsTwoPagesAndWrites()
{
    using H = ContentStructureTestHelper;

    // zadani.md 12.7: the whole way without any object of the GUI - the tool lists two pages of a document without
    // tags, a script tags the path of the page 1 into a new element P and the path of the page 2 into the same
    // element, and the tool writes the document: a root with one Document, the element P with the content of both
    // pages (an integer for the page of its /Pg, a marked-content reference for the other one, Table 357), the
    // keys of the pages, /Marked true.
    PDFDocumentBuilder builder;
    std::vector<PDFObjectReference> pages;
    for (const QByteArray& content : { H::A, H::B })
    {
        const PDFObjectReference page = builder.appendPage(QRectF(0, 0, Documents::PAGE_SIZE, Documents::PAGE_SIZE));
        builder.mergeTo(page, Documents::createDictionaryObject({ { "Contents", Documents::addStreamObject(&builder, Documents::DictionaryEntries(), content) } }));
        pages.push_back(page);
    }
    const PDFDocumentPointer document(new PDFDocument(builder.build()));
    const PDFDocumentToolContext context = PDFDocumentToolContext::create(PDFDocumentToolInputDocument::create(document, QByteArray(), QStringLiteral("C:/files/Report.pdf"), true));
    const PDFDocumentToolContent tool;

    QVariantMap listParameters;
    listParameters.insert(QString::fromLatin1(PDFDocumentToolContent::PARAMETER_MODE), QString::fromLatin1(PDFDocumentToolContent::MODE_LIST));
    listParameters.insert(QString::fromLatin1(PDFDocumentToolContent::PARAMETER_PAGES), QStringLiteral("1-2"));
    const PDFDocumentToolResult listed = tool.run(context, listParameters, nullptr, nullptr);
    QVERIFY2(listed.isSuccess(), qPrintable(listed.message));
    const QJsonArray listedPages = listed.data.value(QStringLiteral("pages")).toArray();
    QCOMPARE(listedPages.size(), 2);

    QJsonObject revisions;
    QStringList ids;
    for (int i = 0; i < 2; ++i)
    {
        const QJsonObject page = listedPages[i].toObject();
        const QJsonArray objects = page.value(QStringLiteral("objects")).toArray();
        QCOMPARE(objects.size(), 1);
        QCOMPARE(objects[0].toObject().value(QStringLiteral("kind")).toString(), QStringLiteral("path"));
        QVERIFY(!objects[0].toObject().contains(QStringLiteral("tag")));
        QVERIFY(!page.contains(QStringLiteral("structure")));      // The document has no tags yet
        revisions.insert(QString::number(i + 1), page.value(QStringLiteral("revision")).toString());
        ids << objects[0].toObject().value(QStringLiteral("id")).toString();
    }

    const QJsonObject script{ { "revisions", revisions },
                              { "items", QJsonArray{ QJsonObject{ { "type", "tag" }, { "ids", QJsonArray{ ids[0] } }, { "tagType", "P" } },
                                                     QJsonObject{ { "type", "tag" }, { "ids", QJsonArray{ ids[1] } }, { "tag", "tag:new2" } } } } };
    QVariantMap applyParameters;
    applyParameters.insert(QString::fromLatin1(PDFDocumentToolContent::PARAMETER_MODE), QString::fromLatin1(PDFDocumentToolContent::MODE_APPLY));
    applyParameters.insert(QString::fromLatin1(PDFDocumentToolContent::PARAMETER_OPERATIONS), QString::fromUtf8(QJsonDocument(script).toJson(QJsonDocument::Compact)));
    const PDFDocumentToolResult result = tool.run(context, applyParameters, nullptr, nullptr);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.documents.size(), size_t(1));
    const PDFDocumentPointer written = result.documents.front().document;
    QVERIFY(written);

    // The content of both pages is one sequence of the element (the tag of BDC is /S of the element, 14.7.5.2)
    QCOMPARE(H::pageContent(*written, 0), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC"));
    QCOMPARE(H::pageContent(*written, 1), H::tokens("/P << /MCID 0 >> BDC " + H::B + " EMC"));
    QCOMPARE(H::dictionary(*written, pages[0])->get("StructParents"), PDFObject::createInteger(0));
    QCOMPARE(H::dictionary(*written, pages[1])->get("StructParents"), PDFObject::createInteger(1));

    const PDFDictionary* catalog = H::catalog(*written);
    QVERIFY(catalog && catalog->get("MarkInfo").isDictionary());
    QCOMPARE(catalog->get("MarkInfo").getDictionary()->get("Marked"), PDFObject::createBool(true));

    const PDFDictionary* root = H::root(*written);
    QVERIFY(root);
    QCOMPARE(root->get("ParentTreeNextKey"), PDFObject::createInteger(2));
    const PDFDictionary* documentElement = written->getDictionaryFromObject(root->get("K"));
    QVERIFY(documentElement);
    QCOMPARE(documentElement->get("S"), PDFObject::createName("Document"));
    const PDFObject paragraphReference = documentElement->get("K");
    const PDFDictionary* paragraph = written->getDictionaryFromObject(paragraphReference);
    QVERIFY(paragraph && paragraphReference.isReference());
    QCOMPARE(paragraph->get("S"), PDFObject::createName("P"));
    QCOMPARE(paragraph->get("Pg"), PDFObject::createReference(pages[0]));
    QCOMPARE(paragraph->get("K"), Documents::createArrayObject({ PDFObject::createInteger(0),
                                                                 Documents::createDictionaryObject({ { "Type", PDFObject::createName("MCR") },
                                                                                                     { "Pg", PDFObject::createReference(pages[1]) },
                                                                                                     { "MCID", PDFObject::createInteger(0) } }) }));
    QCOMPARE(H::parentTreeValue(*written, 0), Documents::createArrayObject({ paragraphReference }));
    QCOMPARE(H::parentTreeValue(*written, 1), Documents::createArrayObject({ paragraphReference }));

    // The reading of the written document agrees
    const PDFContentStructureModelPointer reread = PDFContentStructureModel::read(written.data(), nullptr);
    QVERIFY(reread && reread->getIssues().empty());
    QCOMPARE(reread->getElements().size(), size_t(3));
    QVERIFY(reread->isContentRegular(0, 0) && reread->isContentRegular(1, 0));

    // The facts of the run: two tags added (Document and P)
    QCOMPARE(result.data.value(QString::fromLatin1(PDFDocumentToolContent::DATA_STRUCTURE)).toBool(), true);
    QCOMPARE(result.data.value(QString::fromLatin1(PDFDocumentToolContent::DATA_TAGS_ADDED)), QJsonValue(2));
    QCOMPARE(result.data.value(QString::fromLatin1(PDFDocumentToolContent::DATA_TAGS_REMOVED)), QJsonValue(0));
    QCOMPARE(result.data.value(QString::fromLatin1(PDFDocumentToolContent::DATA_TAGS_MOVED)), QJsonValue(0));
    QCOMPARE(result.data.value(QString::fromLatin1(PDFDocumentToolContent::DATA_TAGS_CHANGED)), QJsonValue(0));
    QCOMPARE(result.data.value(QString::fromLatin1(PDFDocumentToolContent::DATA_OBJECTS_MARKED_AS_ARTIFACTS)), QJsonValue(0));
    QCOMPARE(result.data.value(QString::fromLatin1(PDFDocumentToolContent::DATA_PAGES_CHANGED)).toArray(), QJsonArray({ 1, 2 }));

    // The listing of the written document names the element and the reading order of each page
    const PDFDocumentToolContext writtenContext = PDFDocumentToolContext::create(PDFDocumentToolInputDocument::create(written, QByteArray(), QStringLiteral("C:/files/Report.pdf"), true));
    const PDFDocumentToolResult relisted = tool.run(writtenContext, listParameters, nullptr, nullptr);
    QVERIFY2(relisted.isSuccess(), qPrintable(relisted.message));
    const QString elementText = QStringLiteral("tag:%1").arg(paragraphReference.getReference().objectNumber);
    for (int i = 0; i < 2; ++i)
    {
        const QJsonObject page = relisted.data.value(QStringLiteral("pages")).toArray()[i].toObject();
        QCOMPARE(page.value(QStringLiteral("structure")).toObject(), QJsonObject({ { "key", i }, { "readingOrder", QJsonArray{ elementText } } }));
        const QJsonObject sequence = page.value(QStringLiteral("objects")).toArray()[0].toObject();
        QCOMPARE(sequence.value(QStringLiteral("tag")).toObject(), QJsonObject({ { "name", "P" }, { "origin", "document" }, { "mcid", 0 }, { "element", elementText }, { "type", "P" } }));
    }
}

void ContentStructureTest::toolFactsOfStructure()
{
    using H = ContentStructureTestHelper;

    // The fact Structure of a run (pdfdocumenttool_content.h, DATA_TAGS_ADDED ...): the parts, whose number is not
    // 0, in the order added, removed, moved, changed, marked as artifacts; the numbers are in the data of the run
    // whenever the structure was written. The texts are the untranslated ones ("%Ln tag(s) added" with the number).
    ContentStructureRemoval removal;
    const PDFDocumentPointer document(new PDFDocument(removal.document.build()));
    const PDFDocumentToolContext context = PDFDocumentToolContext::create(PDFDocumentToolInputDocument::create(document, QByteArray(), QStringLiteral("C:/files/Report.pdf"), true));
    const PDFDocumentToolContent tool;
    auto text = [&removal](int index) { return QStringLiteral("tag:%1").arg(removal.document.element(index).objectNumber); };

    // The page 2 (a bare path) is the page the scripts touch
    QVariantMap listParameters;
    listParameters.insert(QString::fromLatin1(PDFDocumentToolContent::PARAMETER_MODE), QString::fromLatin1(PDFDocumentToolContent::MODE_LIST));
    listParameters.insert(QString::fromLatin1(PDFDocumentToolContent::PARAMETER_PAGES), QStringLiteral("2"));
    const PDFDocumentToolResult listed = tool.run(context, listParameters, nullptr, nullptr);
    QVERIFY2(listed.isSuccess(), qPrintable(listed.message));
    const QJsonObject page = listed.data.value(QStringLiteral("pages")).toArray()[0].toObject();
    const QString path = page.value(QStringLiteral("objects")).toArray()[0].toObject().value(QStringLiteral("id")).toString();
    QVERIFY(path.startsWith(QStringLiteral("p2:")));

    // Stage E6 (pdfcontentmcp.h, contract 2, check 9): the scripts name existing tags, so they give the revision of
    // the tags, which the section structure of the mode list gives
    QVariantMap structureParameters;
    structureParameters.insert(QString::fromLatin1(PDFDocumentToolContent::PARAMETER_MODE), QString::fromLatin1(PDFDocumentToolContent::MODE_LIST));
    structureParameters.insert(QString::fromLatin1(PDFDocumentToolContent::PARAMETER_SECTION), QString::fromLatin1(PDFDocumentToolContent::SECTION_STRUCTURE));
    const PDFDocumentToolResult structureListed = tool.run(context, structureParameters, nullptr, nullptr);
    QVERIFY2(structureListed.isSuccess(), qPrintable(structureListed.message));
    const QString structureRevision = structureListed.data.value(QStringLiteral("structure")).toObject().value(QStringLiteral("revision")).toString();
    QVERIFY(!structureRevision.isEmpty());
    const QJsonObject revisions{ { "2", page.value(QStringLiteral("revision")).toString() }, { "structure", structureRevision } };

    auto run = [&tool, &context, &revisions](const QJsonArray& items)
    {
        QVariantMap parameters;
        parameters.insert(QString::fromLatin1(PDFDocumentToolContent::PARAMETER_MODE), QString::fromLatin1(PDFDocumentToolContent::MODE_APPLY));
        parameters.insert(QString::fromLatin1(PDFDocumentToolContent::PARAMETER_OPERATIONS),
                          QString::fromUtf8(QJsonDocument(QJsonObject{ { "revisions", revisions }, { "items", items } }).toJson(QJsonDocument::Compact)));
        return tool.run(context, parameters, nullptr, nullptr);
    };
    auto fact = [](const PDFDocumentToolResult& result)
    {
        for (const PDFDocumentToolFact& item : result.facts)
        {
            if (item.id == QLatin1String(PDFDocumentToolContent::FACT_STRUCTURE))
            {
                return item.value;
            }
        }
        return QStringLiteral("<none>");
    };
    auto numbers = [](const PDFDocumentToolResult& result)
    {
        QStringList items;
        for (const char* key : { PDFDocumentToolContent::DATA_TAGS_ADDED, PDFDocumentToolContent::DATA_TAGS_REMOVED, PDFDocumentToolContent::DATA_TAGS_MOVED,
                                 PDFDocumentToolContent::DATA_TAGS_CHANGED, PDFDocumentToolContent::DATA_OBJECTS_MARKED_AS_ARTIFACTS })
        {
            const QJsonValue value = result.data.value(QString::fromLatin1(key));
            items << (value.isDouble() ? QString::number(value.toInteger()) : QStringLiteral("-"));
        }
        return items.join(QLatin1Char(' '));
    };

    // One of each
    {
        const PDFDocumentToolResult result = run({ QJsonObject{ { "type", "move_tag" }, { "tags", QJsonArray{ text(removal.X) } }, { "parent", text(removal.D) }, { "index", 1 } },
                                                   QJsonObject{ { "type", "set_tag_properties" }, { "tags", QJsonArray{ text(removal.Y) } }, { "title", "Heading" } },
                                                   QJsonObject{ { "type", "mark_artifact" }, { "ids", QJsonArray{ path } } },
                                                   QJsonObject{ { "type", "add_tag" }, { "parent", text(removal.D) }, { "tagType", "Note" } },
                                                   QJsonObject{ { "type", "delete_tag" }, { "tags", QJsonArray{ text(removal.F) } }, { "mode", "content" } } });
        QVERIFY2(result.isSuccess(), qPrintable(result.message));
        QCOMPARE(numbers(result), QStringLiteral("1 1 1 1 1"));
        QCOMPARE(fact(result), QStringLiteral("1 tag(s) added, 1 tag(s) removed, 1 tag(s) moved, 1 tag(s) changed, 1 object(s) marked as artifacts"));
        QCOMPARE(result.data.value(QString::fromLatin1(PDFDocumentToolContent::DATA_STRUCTURE)).toBool(), true);

        // What was written: Document lists [H2, H1, Sect, Note]; the title; the footer; the removed P
        const PDFDocumentPointer written = result.documents.front().document;
        const PDFContentStructureModelPointer reread = PDFContentStructureModel::read(written.data(), nullptr);
        QCOMPARE(H::children(*reread, ContentStructureFixture::element(reread, removal.document.element(removal.D))), QByteArray("H2 H1 Sect Note"));
        QCOMPARE(H::dictionary(*written, removal.document.element(removal.Y))->get("T"), PDFObject::createString("Heading"));
        QCOMPARE(H::pageContent(*written, 1), H::tokens("/Artifact BMC " + H::A + " EMC"));
        QVERIFY(written->getObjectByReference(removal.document.element(removal.F)).isNull());
        // The page 1 is not loaded by the script: its content is as it was, the sequence 2 has no owner
        QCOMPARE(H::pageContent(*written, 0), H::tokens(ContentStructureRemoval::content()));
        QCOMPARE(H::parentTree(*reread, 0), QByteArray("Sect Sect -"));
    }

    // Two changed and nothing else: one part
    {
        const PDFDocumentToolResult result = run({ QJsonObject{ { "type", "set_tag_properties" }, { "tags", QJsonArray{ text(removal.X), text(removal.Y) } }, { "alt", "Text" } } });
        QVERIFY2(result.isSuccess(), qPrintable(result.message));
        QCOMPARE(numbers(result), QStringLiteral("0 0 0 2 0"));
        QCOMPARE(fact(result), QStringLiteral("2 tag(s) changed"));
    }

    // Content tagged into an existing tag changes no number: the text of stage E0
    {
        const PDFDocumentToolResult result = run({ QJsonObject{ { "type", "tag" }, { "ids", QJsonArray{ path } }, { "tag", text(removal.X) } } });
        QVERIFY2(result.isSuccess(), qPrintable(result.message));
        QCOMPARE(numbers(result), QStringLiteral("0 0 0 0 0"));
        QCOMPARE(fact(result), QStringLiteral("The tags of the changed content were updated"));
        QCOMPARE(H::pageContent(*result.documents.front().document, 1), H::tokens("/H1 << /MCID 0 >> BDC " + H::A + " EMC"));
    }

    // An artifact of content, which was not tagged: the structure is not written, the fact is told all the same
    {
        const PDFDocumentToolResult result = run({ QJsonObject{ { "type", "mark_artifact" }, { "ids", QJsonArray{ path } }, { "artifact", "Layout" } } });
        QVERIFY2(result.isSuccess(), qPrintable(result.message));
        QCOMPARE(result.data.value(QString::fromLatin1(PDFDocumentToolContent::DATA_STRUCTURE)).toBool(), false);
        QCOMPARE(numbers(result), QStringLiteral("0 0 0 0 1"));
        QCOMPARE(fact(result), QStringLiteral("1 object(s) marked as artifacts"));
        QCOMPARE(H::pageContent(*result.documents.front().document, 1), H::tokens("/Artifact << /Type /Layout >> BDC " + H::A + " EMC"));
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  The consistency table of stage E0 (zadani_jadro.md 4.12): the rows without a proving row; hostile MCIDs
// ---------------------------------------------------------------------------------------------------------------------

void ContentStructureTest::consistencyAlignInSequence()
{
    using H = ContentStructureTestHelper;
    using Factory = PDFContentCommandFactory;

    // "An order or alignment command over a node in a sequence: the tag stays."

    // An alignment is a move of the node (the output of PDFContentArrange is a Transform): the node stays in its
    // sequence, the sequence keeps its MCID, the model is not touched
    {
        ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " " + H::B + " EMC" });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        const PDFContentStructureModelPointer model = fixture.model();
        const ElementId e = fixture.element(paragraph.document.element(paragraph.E));
        const PDFContentNodeId first = fixture.node(key, Kind::Path, 0);
        const PDFContentNodeId second = fixture.node(key, Kind::Path, 1);

        QString errorText;
        QVERIFY2(fixture.execute(Factory::createTransform({ PDFContentNodeReference{ key, first } }, QTransform::fromTranslate(5, 3)), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.model(), model);
        QVERIFY(!fixture.model()->isModified());
        QCOMPARE(fixture.mcids(key), std::vector<PDFInteger>{ 0 });
        for (const PDFContentNodeId& id : { first, second })
        {
            const Tag tag = fixture.tag(key, id);
            QVERIFY(tag.kind == Tag::Kind::Tagged);
            QCOMPARE(tag.element, e);
            QCOMPARE(tag.mcid, PDFInteger(0));
        }

        // One sequence in the written content, around everything; the move is inside of it (8.3.4: a translation
        // is the matrix [1 0 0 1 tx ty] of the operator cm)
        const QByteArray written = fixture.written(key);
        QVERIFY2(written.startsWith("/P << /MCID 0 >> BDC ") && written.endsWith(" EMC"), written.constData());
        QCOMPARE(written.count("BDC"), 1);
        QCOMPARE(written.count("EMC"), 1);
        QVERIFY2(written.contains(" 1 0 0 1 5 3 cm "), written.constData());
        QVERIFY2(written.contains(H::tokens(H::A)) && written.contains(H::tokens(H::B)), written.constData());
    }

    // An order command (Bring to Front): the only content of a sequence moves with its wrap, the MCID is the same
    {
        ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " EMC " + H::C });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        const PDFContentStructureModelPointer model = fixture.model();

        QString errorText;
        QVERIFY2(fixture.execute(Factory::createReorder({ fixture.reference(key, Kind::Path, 0) }, fixture.root(key), -1, Factory::ReorderMode::KeepLayerAndTag), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens(H::C + " /P << /MCID 0 >> BDC " + H::A + " EMC"));
        QVERIFY(!fixture.model()->isModified());
        QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("P"));
    }

    // One of two contents of a sequence: the sequence is split into two sequences of the SAME element, with the
    // two numbers 0 and 1. The order of the content changes (A is painted last), the order of reading does not
    // (14.8.2.5.1: it is the order of /K of the element) - A is read before B still.
    {
        ContentStructureParagraph paragraph({ "/P << /MCID 0 >> BDC " + H::A + " " + H::B + " EMC " + H::C });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        const ElementId e = fixture.element(paragraph.document.element(paragraph.E));
        const PDFContentNodeId first = fixture.node(key, Kind::Path, 0);
        const PDFContentNodeId second = fixture.node(key, Kind::Path, 1);

        QString errorText;
        QVERIFY2(fixture.execute(Factory::createReorder({ PDFContentNodeReference{ key, first } }, fixture.root(key), -1, Factory::ReorderMode::KeepLayerAndTag), &errorText), qPrintable(errorText));

        const Tag firstTag = fixture.tag(key, first);
        const Tag secondTag = fixture.tag(key, second);
        QVERIFY(firstTag.kind == Tag::Kind::Tagged && secondTag.kind == Tag::Kind::Tagged);
        QCOMPARE(firstTag.element, e);
        QCOMPARE(secondTag.element, e);
        QCOMPARE((std::set<PDFInteger>{ firstTag.mcid, secondTag.mcid }), (std::set<PDFInteger>{ 0, 1 }));

        const QByteArray firstNumber = QByteArray::number(qlonglong(firstTag.mcid));
        const QByteArray secondNumber = QByteArray::number(qlonglong(secondTag.mcid));
        QCOMPARE(fixture.written(key), H::tokens("/P << /MCID " + secondNumber + " >> BDC " + H::B + " EMC " + H::C + " /P << /MCID " + firstNumber + " >> BDC " + H::A + " EMC"));
        QCOMPARE(H::children(*fixture.model(), e), firstNumber + " " + secondNumber);
        QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("P P"));

        // Undo: one sequence, one child
        QVERIFY(fixture.session()->undo().has_value());
        QCOMPARE(H::children(*fixture.model(), e), QByteArray("0"));
        QCOMPARE(fixture.mcids(key), std::vector<PDFInteger>{ 0 });
    }
}

void ContentStructureTest::consistencyPasteWithoutMcid()
{
    using H = ContentStructureTestHelper;
    using Factory = PDFContentCommandFactory;

    // "A copy or a paste (also on another page): the copy is without MCID" - 14.7.5.2: an MCID is unique in its
    // content stream and names ONE content item; a copy with the number would be a second owner of it
    ContentStructureDocument document({ "/P << /MCID 0 >> BDC " + H::A + " EMC", H::C });
    const int d = document.addElement("Document");
    const int e = document.addElement("P", d, 0);
    document.addContent(e, 0, 0);
    document.setParentTreeItem(1, 0, -1);
    ContentStructureFixture fixture(document.build());
    const PDFContentContainerKey first = fixture.load(0);
    const PDFContentContainerKey second = fixture.load(1);
    const PDFContentStructureModelPointer model = fixture.model();
    const PDFContentNodeId originalPath = fixture.node(first, Kind::Path, 0);

    // The fragments of the clipboard: of the path inside of the sequence, and of the sequence itself
    QString errorText;
    const std::optional<PDFContentFragment> pathFragment = PDFContentFragment::create(fixture.session(), { fixture.reference(first, Kind::Path, 0) }, QRectF(), &errorText);
    QVERIFY2(pathFragment.has_value(), qPrintable(errorText));
    const std::optional<PDFContentFragment> sequenceFragment = PDFContentFragment::create(fixture.session(), { fixture.reference(first, Kind::MarkedContent, 0) }, QRectF(), &errorText);
    QVERIFY2(sequenceFragment.has_value(), qPrintable(errorText));

    for (const PDFContentFragment& fragment : { *pathFragment, *sequenceFragment })
    {
        QVERIFY2(fixture.execute(Factory::createPaste(fragment, fixture.root(first), -1, QTransform::fromTranslate(10, 0)), &errorText), qPrintable(errorText));
        QVERIFY2(fixture.execute(Factory::createPaste(fragment, fixture.root(second), -1, QTransform()), &errorText), qPrintable(errorText));
    }

    // Duplicate (a copy inside of the session) of the path and of the sequence
    QVERIFY2(fixture.execute(Factory::createCopy({ PDFContentNodeReference{ first, originalPath } }, fixture.root(first), -1, QTransform::fromTranslate(20, 0)), &errorText), qPrintable(errorText));
    QVERIFY2(fixture.execute(Factory::createCopy({ fixture.reference(first, Kind::MarkedContent, 0) }, fixture.root(second), -1, QTransform()), &errorText), qPrintable(errorText));

    // The page 0 has its one MCID, the page 1 none; three copies on each page
    QCOMPARE(fixture.getNodeIds(first, Kind::Path).size(), size_t(4));
    QCOMPARE(fixture.getNodeIds(second, Kind::Path).size(), size_t(4));
    QCOMPARE(fixture.mcids(first), std::vector<PDFInteger>{ 0 });
    QCOMPARE(fixture.mcids(second), std::vector<PDFInteger>());

    // The original is tagged as it was; no copy is tagged, and none is an orphan
    for (const PDFContentContainerKey& key : { first, second })
    {
        for (const PDFContentNodeId& id : fixture.getNodeIds(key, Kind::Path))
        {
            const Tag tag = fixture.tag(key, id);
            if (key == first && id == originalPath)
            {
                QVERIFY(tag.kind == Tag::Kind::Tagged);
                QCOMPARE(tag.mcid, PDFInteger(0));
            }
            else
            {
                QVERIFY(tag.kind == Tag::Kind::NotTagged && !tag.isOrphan);
            }
        }
    }

    // The structure is not touched
    QCOMPARE(fixture.model(), model);
    QVERIFY(!fixture.model()->isModified());

    // Nothing written has a second /MCID
    const QByteArray writtenFirst = fixture.written(first);
    const QByteArray writtenSecond = fixture.written(second);
    QCOMPARE(writtenFirst.count("/MCID"), 1);
    QCOMPARE(writtenSecond.count("/MCID"), 0);
}

void ContentStructureTest::consistencyObjectReferenceUse()
{
    using H = ContentStructureTestHelper;
    using Factory = PDFContentCommandFactory;

    // "A delete or a copy of a use of an XObject with /StructParent: nothing - the object and its /OBJR stay (the
    // object can be used elsewhere)." Table 358: an object reference << /Type /OBJR /Pg /Obj >>; Table 359:
    // /StructParent of the object is the key of its entry of the parent tree, whose value is the element.
    auto createDocument = [](ContentStructureDocument& document, PDFObject* form, int* figure)
    {
        *form = Documents::addStreamObject(document.builder(), { { "Type", PDFObject::createName("XObject") },
                                                                 { "Subtype", PDFObject::createName("Form") },
                                                                 { "BBox", Documents::createArrayObject({ PDFObject::createInteger(0), PDFObject::createInteger(0), PDFObject::createInteger(10), PDFObject::createInteger(10) }) },
                                                                 { "StructParent", PDFObject::createInteger(5) } }, H::A);
        document.setPageResources(0, { { "XObject", Documents::createDictionaryObject({ { "Fm1", *form } }) } });
        const int d = document.addElement("Document");
        *figure = document.addElement("Figure", d, 0);
        document.addKid(*figure, Documents::createDictionaryObject({ { "Type", PDFObject::createName("OBJR") }, { "Pg", document.pageObject(0) }, { "Obj", *form } }));
        document.setParentTreeEntry(5, document.elementObject(*figure));
        return document.build();
    };
    auto checkStructure = [](const PDFDocument& original, const PDFDocument& written, const ContentStructureDocument& document, const PDFObject& form, int figure)
    {
        // The object with its /StructParent, the element with its /OBJR and the entry of the parent tree
        return written.getObject(form) == original.getObject(form) &&
               written.getObject(form).isStream() &&
               written.getObject(form).getStream()->getDictionary()->get("StructParent") == PDFObject::createInteger(5) &&
               written.getObjectByReference(document.element(figure)) == original.getObjectByReference(document.element(figure)) &&
               H::parentTreeValue(written, 5) == original.getObjectByReference(document.element(figure)) &&
               H::root(written)->get("ParentTree") == H::root(original)->get("ParentTree");
    };

    // Delete of the use
    {
        ContentStructureDocument document({ "q 1 0 0 1 20 20 cm /Fm1 Do Q " + H::C });
        PDFObject form;
        int figure = -1;
        ContentStructureFixture fixture(createDocument(document, &form, &figure));
        const PDFContentContainerKey key = fixture.load();
        const PDFContentStructureModelPointer model = fixture.model();
        QVERIFY(model && model->getIssues().empty());
        QCOMPARE(H::children(*model, fixture.element(document.element(figure))), QByteArray("objr"));
        QCOMPARE(H::parentTree(*model, 5), QByteArray("=Figure"));
        QCOMPARE(fixture.getNodeIds(key, Kind::FormUse).size(), size_t(1));

        QString errorText;
        QVERIFY2(fixture.execute(Factory::createDelete({ fixture.reference(key, Kind::FormUse, 0) }), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.getNodeIds(key, Kind::FormUse).size(), size_t(0));
        QCOMPARE(fixture.model(), model);
        QVERIFY(!fixture.model()->isModified());

        PDFContentWriteResult result;
        const PDFDocumentPointer written = fixture.writeDocument(&result);
        QVERIFY(written);
        QVERIFY(!result.isStructureChanged);
        QVERIFY(checkStructure(*fixture.document(), *written, document, form, figure));
        QVERIFY(!H::pageContent(*written, 0).contains("Do"));
    }

    // Duplicate of the use: two uses of the ONE object (a copy of the object would be a second object with the key 5)
    {
        ContentStructureDocument document({ "q 1 0 0 1 20 20 cm /Fm1 Do Q " + H::C });
        PDFObject form;
        int figure = -1;
        ContentStructureFixture fixture(createDocument(document, &form, &figure));
        const PDFContentContainerKey key = fixture.load();
        const PDFContentStructureModelPointer model = fixture.model();

        QString errorText;
        QVERIFY2(fixture.execute(Factory::createCopy({ fixture.reference(key, Kind::FormUse, 0) }, fixture.root(key), -1, QTransform::fromTranslate(30, 0)), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.getNodeIds(key, Kind::FormUse).size(), size_t(2));
        for (const PDFContentNodeId& id : fixture.getNodeIds(key, Kind::FormUse))
        {
            QCOMPARE(fixture.container(key)->getNode(id)->getData().xobject, form.getReference());
        }
        QCOMPARE(fixture.model(), model);
        QVERIFY(!fixture.model()->isModified());

        PDFContentWriteResult result;
        const PDFDocumentPointer written = fixture.writeDocument(&result);
        QVERIFY(written);
        QVERIFY(!result.isStructureChanged);
        QVERIFY(checkStructure(*fixture.document(), *written, document, form, figure));
        QCOMPARE(H::pageContent(*written, 0).count(" Do"), 2);

        // Every form the page names is that one object: no object with /StructParent 5 was added
        PDFInteger objectsWithKey = 0;
        for (const PDFObjectStorage::Entry& entry : written->getStorage().getObjects())
        {
            const PDFDictionary* dictionary = entry.object.isStream() ? entry.object.getStream()->getDictionary() : nullptr;
            if (dictionary && dictionary->get("StructParent") == PDFObject::createInteger(5))
            {
                ++objectsWithKey;
            }
        }
        QCOMPARE(objectsWithKey, PDFInteger(1));
    }
}

void ContentStructureTest::hostileMarkedContentIds()
{
    using H = ContentStructureTestHelper;

    // 14.7.5.2: a marked-content identifier is unique in its content stream. This page has the MCID 0 TWICE; the
    // structure lists it once (P). The editor does not know, which of the two the element means - so neither can be
    // split or keep its number by itself: the one, which is tagged anew, gets a new MCID, and P keeps its content
    // item as long as the other marked content with the number stays.
    const QByteArray content = "/P << /MCID 0 >> BDC " + H::A + " EMC /P << /MCID 0 >> BDC " + H::B + " EMC";

    // The second of them into a new element
    {
        ContentStructureParagraph paragraph({ content });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        const ElementId e = fixture.element(paragraph.document.element(paragraph.E));

        const PDFContentCommandPointer command = PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 1) }, QByteArray("H1"));
        QString errorText;
        QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/P << /MCID 0 >> BDC " + H::A + " EMC /H1 << /MCID 1 >> BDC " + H::B + " EMC"));
        QCOMPARE(H::children(*fixture.model(), e), QByteArray("0"));
        QCOMPARE(H::children(*fixture.model(), PDFContentStructureCommands::getAddedTag(command)), QByteArray("1"));
        QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("P H1"));

        // The first one is the only one with the number now: it is the content of P
        const Tag tag = fixture.tag(key, fixture.node(key, Kind::Path, 0));
        QVERIFY(tag.kind == Tag::Kind::Tagged);
        QCOMPARE(tag.element, e);

        // Undo gives the damaged page back as it was
        QVERIFY(fixture.session()->undo().has_value());
        QCOMPARE(fixture.written(key), H::tokens(content));
        QVERIFY(!fixture.model()->isModified());
    }

    // Both into a new element in one command: the first gets a new number, the second is the last with the number
    // 0 and takes the content item with it - P is left without content, nothing names an MCID nobody has
    {
        ContentStructureParagraph paragraph({ content });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        const ElementId e = fixture.element(paragraph.document.element(paragraph.E));

        const PDFContentCommandPointer command = PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0), fixture.reference(key, Kind::Path, 1) }, QByteArray("H1"));
        QString errorText;
        QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens("/H1 << /MCID 1 >> BDC " + H::A + " EMC /H1 << /MCID 0 >> BDC " + H::B + " EMC"));
        QCOMPARE(H::children(*fixture.model(), e), QByteArray(""));
        QCOMPARE(H::children(*fixture.model(), PDFContentStructureCommands::getAddedTag(command)), QByteArray("1 0"));
        QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("H1 H1"));
    }

    // Untag of one of them: its wrap goes; the element keeps its item for the other one
    {
        ContentStructureParagraph paragraph({ content });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        const ElementId e = fixture.element(paragraph.document.element(paragraph.E));

        QString errorText;
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createUntag({ fixture.reference(key, Kind::Path, 0) }), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens(H::A + " /P << /MCID 0 >> BDC " + H::B + " EMC"));
        QCOMPARE(H::children(*fixture.model(), e), QByteArray("0"));
        QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("P"));

        // The other one too: now the item goes
        QVERIFY2(fixture.execute(PDFContentStructureCommands::createUntag({ fixture.reference(key, Kind::Path, 1) }), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(key), H::tokens(H::A + " " + H::B));
        QCOMPARE(H::children(*fixture.model(), e), QByteArray(""));
        QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("-"));
    }

    // An MCID out of range (negative; 14.7.5.2 counts from 0) is no identifier for the editor: its marked content
    // is a plain marked content, and the content inside of it is not tagged and no orphan
    {
        ContentStructureParagraph paragraph({ "/P << /MCID -3 >> BDC " + H::A + " EMC /P << /MCID 0 >> BDC " + H::B + " EMC" });
        ContentStructureFixture fixture(paragraph.document.build());
        const PDFContentContainerKey key = fixture.load();
        QCOMPARE(fixture.mcids(key), std::vector<PDFInteger>{ 0 });
        const Tag tag = fixture.tag(key, fixture.node(key, Kind::Path, 0));
        QVERIFY(tag.kind == Tag::Kind::NotTagged && !tag.isOrphan);

        // Tagged, it is a new sequence with the first free number
        const PDFContentCommandPointer command = PDFContentStructureCommands::createTagContent({ fixture.reference(key, Kind::Path, 0) }, QByteArray("H1"));
        QString errorText;
        QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
        QCOMPARE(fixture.mcids(key), (std::vector<PDFInteger>{ 1, 0 }));
        QCOMPARE(H::children(*fixture.model(), PDFContentStructureCommands::getAddedTag(command)), QByteArray("1"));
        QCOMPARE(H::parentTree(*fixture.model(), 0), QByteArray("P H1"));
        const Tag tagged = fixture.tag(key, fixture.node(key, Kind::Path, 0));
        QVERIFY(tagged.kind == Tag::Kind::Tagged);
        QCOMPARE(tagged.mcid, PDFInteger(1));
    }
}

QTEST_MAIN(ContentStructureTest)

#include "tst_contentstructuretest.moc"
