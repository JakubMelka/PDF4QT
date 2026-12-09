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

// Edit Content, stage E0 (base; stage E5 extends it by package P51), package P04: the writer of a
// changed structure model (zadani_jadro.md 4.12, "Zapis").
//
// What is written, and what never:
//  - an element changed by the editor is written at its own object: the keys the model keeps as
//    values (/S, /P, /Pg, /ID, /T, /Lang, /Alt, /E, /ActualText, /K) and every other key as it
//    was read (/A, /C, /R, /Ref, /NS, unknown keys). A value, which says the same as the one in
//    the document, keeps the object of the document, so its bytes do not change;
//  - /ParentTree is built whole as a new number tree, when one of its items changed; an item,
//    which did not change, is the value it was read as (a foreign item included), a changed array
//    keeps its nulls and its foreign items at their indices;
//  - an object the model does not own is never overwritten: a changed array of the parent tree,
//    which was an indirect object, becomes a new object, and so does the root node of the new
//    number tree. A damaged document may use such an object for something else too. The old
//    nodes stay in the document unused.
//  - the check of the document comes first: with an error nothing is written.
//
// Stage E5 (package P51; contract 6 in the head of pdfstructuretreewriter.h):
//  - an element the editor has removed becomes the null object; an element the editor has made
//    and removed again is not written at all;
//  - a page, which got its key in the session, gets /StructParents;
//  - /IDTree: read whole from the document, changed and written as a new name tree, only when an
//    identifier of an element was added, changed or removed. An entry of a removed element goes,
//    when its value is that element (an entry of a damaged document, which names something else
//    under the identifier, is not the editor's to remove);
//  - a root the editor has made is a new object; the catalog gets /StructTreeRoot;
//  - /MarkInfo /Marked true, when a structure command changed the model; the dictionary is
//    written directly into the catalog (an indirect /MarkInfo object of the document is not
//    overwritten: the model does not own it), its other keys kept; with it /Version /1.4, when
//    the document is older (/MarkInfo is of PDF 1.4).

#include "pdfstructuretreewriter.h"

#include "pdfcontentstructuretypes.h"
#include "pdfdocumentbuilder.h"
#include "pdfencoding.h"
#include "pdfnametreewriter.h"
#include "pdfnumbertreewriter.h"

#include <QByteArray>
#include <QList>

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace pdf
{

/// Writing of a structure model.
///
/// Threads and ownership: static functions; a Context lives on the stack of one call of
/// PDFStructureTreeWriter::write and points to the builder and to the model of that call. An
/// object of the builder, which is read while the builder is written, is held as a PDFObject
/// value (it shares the content), never by a pointer into the storage.
class PDFStructureTreeWriterHelper
{
public:
    PDFStructureTreeWriterHelper() = delete;

    using Model = PDFContentStructureModel;
    using Element = PDFContentStructureElement;
    using ElementId = PDFContentStructureElementId;
    using Child = PDFContentStructureChild;
    using ParentTreeItem = PDFContentParentTreeItem;

    /// What the write does with /IDTree (ISO 32000-2, Table 354; 7.9.6)
    struct IdentifierTree
    {
        bool isRead = false;                                            ///< The tree must change: \p items are its entries in the document
        std::map<QByteArray, PDFObject> items;                          ///< Key -> value as it is in the document
        std::vector<std::pair<QByteArray, PDFObjectReference>> removed; ///< An identifier, which an element of the document has lost, and that element
        std::vector<std::pair<QByteArray, ElementId>> added;            ///< An identifier, which an element has got, in the order of the elements
    };

    struct Context
    {
        PDFDocumentBuilder* builder = nullptr;
        const Model* model = nullptr;
        PDFVersion headerVersion;                       ///< Of the header of the document
        IdentifierTree identifierTree;
        std::vector<PDFObjectReference> references;     ///< The object of each element, the new ones included; not valid for a removed element
        PDFObjectReference newNamespace;                ///< The namespace dictionary of PDF 2.0 the write creates (PDFContentStructureElement::hasNewNamespace); not valid: none
    };

    /// The root of the model was made by the editor: the document has no structure tree (a root
    /// read from the document has an object, or it is a dictionary of the catalog, whose entries
    /// the model keeps)
    static bool isNewRoot(const Model& model)
    {
        const Element& root = model.m_elements.front();
        return !root.reference.isValid() && !root.otherEntries.isDictionary();
    }

    /// The element has no object in the document (the root, which is a dictionary of the catalog,
    /// is an element of the document)
    static bool isNewElement(const Model& model, const Element& element)
    {
        return !element.reference.isValid() && (element.id != 0 || isNewRoot(model));
    }

    static QString getIdentifierTreeText()
    {
        return PDFTranslationContext::tr("The identifiers of the tags of the document cannot be read.");
    }

    /// The identifier (/ID) the object of an element has in the document
    static std::optional<QByteArray> getOriginalIdentifier(const PDFDocumentBuilder* builder, const Element& element)
    {
        if (!element.reference.isValid())
        {
            return std::nullopt;
        }

        const PDFObject object = builder->getObjectByReference(element.reference);
        if (!object.isDictionary())
        {
            return std::nullopt;
        }

        const PDFObject& identifier = builder->getObject(object.getDictionary()->get("ID"));
        return identifier.isString() ? std::optional<QByteArray>(identifier.getString()) : std::nullopt;
    }

    /// Reads the entries of a name tree of the document (ISO 32000-2, 7.9.6): one walk without
    /// recursion, at most MAXIMUM_NUMBER_TREE_DEPTH levels below the root, with one visited set of
    /// the nodes, which are objects (a node met again is not entered: a cycle ends, a node shared
    /// by two parents gives its entries once). An entry is taken wherever it stands - /Limits is
    /// not read, so a tree, which is not sorted, is read whole; of two entries of one key the first
    /// in the order of the document is kept.
    /// \returns false, when the tree cannot be read whole: a node, which is no dictionary; /Names
    ///          or /Kids, which is no array; a key, which is no string; a node below the bound
    static bool readNameTree(const PDFDocumentBuilder* builder, const PDFObject& tree, std::map<QByteArray, PDFObject>& items)
    {
        std::set<PDFObjectReference> visited;
        std::vector<std::pair<PDFObject, int>> stack;
        stack.emplace_back(tree, 0);

        while (!stack.empty())
        {
            const std::pair<PDFObject, int> current = std::move(stack.back());
            stack.pop_back();

            if (current.first.isReference() && !visited.insert(current.first.getReference()).second)
            {
                continue;
            }

            const PDFObject node = builder->getObject(current.first);
            if (!node.isDictionary())
            {
                return false;
            }

            const PDFObject names = builder->getObject(node.getDictionary()->get("Names"));
            if (names.isArray())
            {
                const PDFArray* array = names.getArray();
                for (size_t i = 0; i + 1 < array->getCount(); i += 2)
                {
                    const PDFObject& key = builder->getObject(array->getItem(i));
                    if (!key.isString())
                    {
                        return false;
                    }

                    items.emplace(key.getString(), array->getItem(i + 1));
                }
            }
            else if (!names.isNull())
            {
                return false;
            }

            const PDFObject kids = builder->getObject(node.getDictionary()->get("Kids"));
            if (kids.isArray())
            {
                const PDFArray* array = kids.getArray();
                if (array->getCount() > 0 && current.second >= Model::MAXIMUM_NUMBER_TREE_DEPTH)
                {
                    return false;
                }

                // From the last one: the stack gives the kids in the order of the array
                for (size_t i = array->getCount(); i > 0; --i)
                {
                    stack.emplace_back(array->getItem(i - 1), current.second + 1);
                }
            }
            else if (!kids.isNull())
            {
                return false;
            }
        }

        return true;
    }

    /// Finds, what the model changes in /IDTree, and reads the tree, when it must change.
    /// \returns false, when the tree must change and cannot be read
    static bool prepareIdentifierTree(const PDFDocumentBuilder* builder, const Model& model, IdentifierTree& tree)
    {
        tree = IdentifierTree();

        for (const Element& element : model.m_elements)
        {
            // An identifier changes only with its element
            if (element.id == 0 || (!element.isModified && !element.isRemoved))
            {
                continue;
            }

            const std::optional<QByteArray> original = getOriginalIdentifier(builder, element);
            const std::optional<QByteArray> current = element.isRemoved ? std::nullopt : element.elementId;
            if (original == current)
            {
                continue;
            }

            if (original)
            {
                tree.removed.emplace_back(*original, element.reference);
            }
            if (current)
            {
                tree.added.emplace_back(*current, element.id);
            }
        }

        const Element& root = model.m_elements.front();
        const PDFObject treeValue = root.otherEntries.isDictionary() ? root.otherEntries.getDictionary()->get("IDTree") : PDFObject();

        // A document without the tree has no entry to lose
        if (tree.added.empty() && (tree.removed.empty() || treeValue.isNull()))
        {
            return true;
        }

        tree.isRead = true;
        return treeValue.isNull() || readNameTree(builder, treeValue, tree.items);
    }

    /// Checks, that the document of the builder is the one the model was read from, and
    /// everything else the write needs.
    /// \param[out] tree What the write does with /IDTree
    /// \returns the error, empty when the model can be written
    static QString check(const PDFDocumentBuilder* builder, const Model& model, IdentifierTree& tree)
    {
        const PDFObject catalog = builder->getObjectByReference(builder->getCatalogReference());
        if (!catalog.isDictionary())
        {
            return PDFTranslationContext::tr("The document has no catalog, the structure cannot be written.");
        }

        const PDFObject& rootValue = catalog.getDictionary()->get("StructTreeRoot");
        const Element& root = model.m_elements.front();
        bool isSameRoot = false;
        if (isNewRoot(model))
        {
            // The first tagging of a document: it has no structure tree to lose
            isSameRoot = rootValue.isNull();
        }
        else if (root.reference.isValid())
        {
            isSameRoot = rootValue.isReference() && rootValue.getReference() == root.reference && builder->getObjectByReference(root.reference).isDictionary();
        }
        else
        {
            isSameRoot = rootValue.isDictionary();
        }

        if (!isSameRoot)
        {
            return PDFTranslationContext::tr("The structure tree of the document is not the one, which was edited.");
        }

        for (const Element& element : model.m_elements)
        {
            if (element.id > 0 && element.isModified && !element.isRemoved && element.reference.isValid() && !builder->getObjectByReference(element.reference).isDictionary())
            {
                return PDFTranslationContext::tr("The structure element %1 is not in the document.").arg(element.reference.objectNumber);
            }
        }

        for (const auto& assignedKey : model.m_assignedKeys)
        {
            if (!builder->getObjectByReference(assignedKey.first).isDictionary())
            {
                return PDFTranslationContext::tr("The page object %1 of a tagged page is not in the document.").arg(assignedKey.first.objectNumber);
            }
        }

        if (!prepareIdentifierTree(builder, model, tree))
        {
            return getIdentifierTreeText();
        }

        return checkIdentifierTree(builder, model, tree);
    }

    /// An identifier an element gets never re-points an entry of /IDTree, which names another object of the document
    /// (an element the model does not read - a direct element, one reachable from /IDTree only): Table 355, /ID is
    /// unique among all elements of the structure hierarchy, and every /Headers naming the other element would name
    /// this one. An entry, which names the element itself, an element, which lost the identifier in the session, or
    /// nothing (null, a reference to no dictionary), may be replaced.
    /// \returns the error, empty when no entry of another object would change
    static QString checkIdentifierTree(const PDFDocumentBuilder* builder, const Model& model, const IdentifierTree& tree)
    {
        for (const auto& item : tree.added)
        {
            auto it = tree.items.find(item.first);
            if (it == tree.items.cend())
            {
                continue;
            }

            const PDFObject& value = it->second;
            const Element& element = model.m_elements[size_t(item.second)];
            if (value.isReference() && element.reference.isValid() && value.getReference() == element.reference)
            {
                continue;
            }

            const bool isReleased = value.isReference() && std::any_of(tree.removed.cbegin(), tree.removed.cend(), [&](const std::pair<QByteArray, PDFObjectReference>& removed) { return removed.first == item.first && removed.second == value.getReference(); });
            if (!isReleased && builder->getObject(value).isDictionary())
            {
                return PDFTranslationContext::tr("The identifier %1 of a tag is the identifier of another tag of the document.").arg(QString::fromLatin1(item.first));
            }
        }

        return QString();
    }

    static bool isParentTreeModified(const Model& model)
    {
        for (const auto& item : model.m_parentTree)
        {
            if (item.second.isModified)
            {
                return true;
            }
        }

        return false;
    }

    static PDFObjectReference getReference(const Context& context, ElementId id)
    {
        return (id >= 0 && size_t(id) < context.references.size()) ? context.references[size_t(id)] : PDFObjectReference();
    }

    /// Adds an object as it is (PDFDocumentBuilder::addObject removes the null entries of a dictionary)
    static PDFObjectReference addObject(const Context& context, PDFObject object)
    {
        const PDFObjectReference reference = context.builder->addObject(PDFObject());
        context.builder->setObject(reference, std::move(object));
        return reference;
    }

    /// Sets an object, which differs from the one in the document
    static void setObject(const Context& context, PDFObjectReference reference, PDFObject object)
    {
        if (context.builder->getObjectByReference(reference) != object)
        {
            context.builder->setObject(reference, std::move(object));
        }
    }

    static void addReferenceEntry(PDFDictionaryBuilder& dictionary, const char* key, PDFObjectReference reference)
    {
        if (reference.isValid())
        {
            dictionary.addEntry(PDFInplaceOrMemoryString(key), PDFObject::createReference(reference));
        }
    }

    /// A child as an item of /K (ISO 32000-2, Table 355; Table 357; Table 358)
    static PDFObject createChild(const Context& context, const Child& child)
    {
        switch (child.kind)
        {
            case Child::Kind::Element:
            {
                const PDFObjectReference reference = getReference(context, child.element);
                return reference.isValid() ? PDFObject::createReference(reference) : PDFObject();
            }

            case Child::Kind::MarkedContent:
                return PDFObject::createInteger(child.mcid);

            case Child::Kind::MarkedContentReference:
            {
                PDFDictionaryBuilder dictionary;
                dictionary.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("MCR"));
                addReferenceEntry(dictionary, "Pg", child.page);
                addReferenceEntry(dictionary, "Stm", child.stream);
                addReferenceEntry(dictionary, "StmOwn", child.streamOwner);
                dictionary.addEntry(PDFInplaceOrMemoryString("MCID"), PDFObject::createInteger(child.mcid));
                return PDFObject::createDictionary(std::move(dictionary));
            }

            case Child::Kind::ObjectReference:
            {
                PDFDictionaryBuilder dictionary;
                dictionary.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("OBJR"));
                addReferenceEntry(dictionary, "Pg", child.page);
                addReferenceEntry(dictionary, "Obj", child.object);
                return PDFObject::createDictionary(std::move(dictionary));
            }
        }

        return PDFObject();
    }

    /// The value of /K of an element: its children and its foreign children at their places.
    /// Null for no child (the key is left out: the array of Table 355 has one item or more).
    static PDFObject createChildren(const Context& context, const Element& element)
    {
        const Model& model = *context.model;

        const std::vector<Model::ForeignChild>* foreignChildren = nullptr;
        auto itForeign = model.m_foreignChildren.find(element.id);
        if (itForeign != model.m_foreignChildren.end())
        {
            foreignChildren = &itForeign->second;
        }

        std::vector<PDFObject> items;
        items.reserve(element.children.size() + (foreignChildren ? foreignChildren->size() : 0));

        size_t foreignIndex = 0;
        for (size_t i = 0; i <= element.children.size(); ++i)
        {
            const bool isBehindLast = i == element.children.size();
            while (foreignChildren && foreignIndex < foreignChildren->size() && (isBehindLast || (*foreignChildren)[foreignIndex].position <= i))
            {
                items.push_back((*foreignChildren)[foreignIndex++].object);
            }

            if (!isBehindLast)
            {
                PDFObject child = createChild(context, element.children[i]);
                if (!child.isNull())
                {
                    items.push_back(std::move(child));
                }
            }
        }

        if (items.empty())
        {
            return PDFObject();
        }

        // One item is written directly for an element, which had it so in the document, and for an
        // element the editor has made (Table 355, K: "a single ... or an array"); an element of
        // the document with an array keeps its array
        if (items.size() == 1 && (model.m_singleChildElements.count(element.id) || isNewElement(model, element)))
        {
            return items.front();
        }

        return PDFObject::createArray(PDFArrayBuilder(std::move(items)));
    }

    /// Sets an entry of an element. When the entry of the document says the same, its object
    /// stays (a reference to the value, or the bytes of a text in its encoding).
    /// \param original The dictionary of the element in the document, nullptr for a new element
    /// \param isText The value is a text string: the texts are compared, not the bytes
    static void setEntry(const Context& context, PDFDictionaryBuilder& dictionary, const PDFDictionary* original, const char* key, PDFObject value, bool isText)
    {
        if (original && original->hasKey(key))
        {
            const PDFObject& originalValue = original->get(key);
            const PDFObject& originalObject = context.builder->getObject(originalValue);

            const bool isSame = isText ? (originalObject.isString() && PDFEncoding::convertTextString(originalObject.getString()) == PDFEncoding::convertTextString(value.getString()))
                                       : (originalValue == value || originalObject == value);
            if (isSame)
            {
                dictionary.setEntry(PDFInplaceOrMemoryString(key), originalValue);
                return;
            }
        }

        dictionary.setEntry(PDFInplaceOrMemoryString(key), std::move(value));
    }

    static void setTextEntry(const Context& context, PDFDictionaryBuilder& dictionary, const PDFDictionary* original, const char* key, const std::optional<QString>& text)
    {
        if (text.has_value())
        {
            setEntry(context, dictionary, original, key, PDFObjectFactory::createTextString(*text), true);
        }
    }

    static PDFDictionaryBuilder createOtherEntries(const Element& element)
    {
        return element.otherEntries.isDictionary() ? PDFDictionaryBuilder(*element.otherEntries.getDictionary()) : PDFDictionaryBuilder();
    }

    /// The dictionary with its entries in the order of the dictionary of the document, the new
    /// keys behind them: an object, which is written again, differs from the old one only in
    /// what changed.
    /// \param original The dictionary of the document, nullptr for a new object
    static PDFObject createDictionary(const PDFDictionaryBuilder& dictionary, const PDFDictionary* original)
    {
        if (!original)
        {
            return PDFObject::createDictionary(PDFDictionaryBuilder(dictionary));
        }

        std::map<QByteArray, PDFObject> entries;
        for (const auto& entry : dictionary)
        {
            entries.emplace(entry.first.getString(), entry.second);
        }

        PDFDictionaryBuilder ordered;
        ordered.reserve(entries.size());

        for (size_t i = 0; i < original->getCount(); ++i)
        {
            auto it = entries.find(original->getKey(i).getString());
            if (it != entries.end())
            {
                ordered.addEntry(original->getKey(i), std::move(it->second));
                entries.erase(it);
            }
        }

        for (const auto& entry : dictionary)
        {
            auto it = entries.find(entry.first.getString());
            if (it != entries.end())
            {
                ordered.addEntry(entry.first, std::move(it->second));
                entries.erase(it);
            }
        }

        return PDFObject::createDictionary(std::move(ordered));
    }

    /// The dictionary of a structure element (Table 355)
    static PDFObject createElement(const Context& context, const Element& element)
    {
        // The object of the document is held as a value: the builder is written meanwhile
        const PDFObject originalObject = element.reference.isValid() ? context.builder->getObjectByReference(element.reference) : PDFObject();
        const PDFDictionary* original = originalObject.isDictionary() ? originalObject.getDictionary() : nullptr;

        PDFDictionaryBuilder dictionary = createOtherEntries(element);

        if (!original && !dictionary.hasKey("Type"))
        {
            dictionary.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("StructElem"));
        }

        if (!element.type.isEmpty())
        {
            setEntry(context, dictionary, original, "S", PDFObject::createName(element.type), false);
        }

        const PDFObjectReference parent = getReference(context, element.parent);
        if (parent.isValid())
        {
            dictionary.setEntry(PDFInplaceOrMemoryString("P"), PDFObject::createReference(parent));
        }

        if (element.elementId.has_value())
        {
            setEntry(context, dictionary, original, "ID", PDFObject::createString(*element.elementId), false);
        }

        if (element.page.isValid())
        {
            setEntry(context, dictionary, original, "Pg", PDFObject::createReference(element.page), false);
        }

        setTextEntry(context, dictionary, original, "T", element.title);
        setTextEntry(context, dictionary, original, "Lang", element.language);
        setTextEntry(context, dictionary, original, "Alt", element.alternateText);
        setTextEntry(context, dictionary, original, "E", element.expandedText);
        setTextEntry(context, dictionary, original, "ActualText", element.actualText);

        if (element.hasNewNamespace && context.newNamespace.isValid())
        {
            // Table 355: /NS "an indirect reference to a namespace dictionary"
            dictionary.setEntry(PDFInplaceOrMemoryString("NS"), PDFObject::createReference(context.newNamespace));
        }

        PDFObject children = createChildren(context, element);
        if (!children.isNull())
        {
            dictionary.setEntry(PDFInplaceOrMemoryString("K"), std::move(children));
        }

        return createDictionary(dictionary, original);
    }

    /// An element, which is written (new or changed, not removed), is in the standard structure namespace of PDF 2.0
    /// (the one the write creates, or the one of the document the model names by m_namespace2)
    static bool isWrittenInVersion2(const Context& context, const Element& element)
    {
        if (element.id == 0 || element.isRemoved || (!element.isModified && element.reference.isValid()))
        {
            return false;
        }

        if (element.hasNewNamespace)
        {
            return true;
        }

        const PDFObject namespaceValue = element.otherEntries.isDictionary() ? element.otherEntries.getDictionary()->get("NS") : PDFObject();
        return context.model->m_namespace2.isValid() && namespaceValue.isReference() && namespaceValue.getReference() == context.model->m_namespace2;
    }

    /// /Namespaces of the root with the namespace dictionary the write creates (Table 354: "Required if any structure
    /// elements have namespace identifiers"; 14.8.6.2: the namespace of an element "shall be identified in the
    /// structure tree root dictionary's Namespaces array"): a NEW direct array - the items of the array of the document
    /// as they are (an indirect array of the document is not overwritten: the object stays for whoever else names it),
    /// a value, which is no array, as its first item, then the new dictionary. Table 354: the array holds namespace
    /// dictionaries (14.7.4.2) - an item, which does not resolve to a dictionary (a number, a name, a stream, a reference
    /// to nothing), is not carried into the new array.
    static PDFObject createNamespaces(const Context& context, const Element& root)
    {
        const PDFObject value = root.otherEntries.isDictionary() ? root.otherEntries.getDictionary()->get("Namespaces") : PDFObject();
        const PDFObject resolved = context.builder->getObject(value);

        std::vector<PDFObject> items;
        if (resolved.isArray())
        {
            const PDFArray* array = resolved.getArray();
            for (size_t i = 0; i < array->getCount(); ++i)
            {
                if (context.builder->getObject(array->getItem(i)).isDictionary())
                {
                    items.push_back(array->getItem(i));
                }
            }
        }
        else if (resolved.isDictionary())
        {
            items.push_back(value);
        }

        items.push_back(PDFObject::createReference(context.newNamespace));
        return PDFObject::createArray(PDFArrayBuilder(std::move(items)));
    }

    /// The value of a key of the parent tree (ISO 32000-2, 14.7.5.4)
    static PDFObject createParentTreeItem(const Context& context, PDFInteger key, const ParentTreeItem& item)
    {
        if (!item.isModified)
        {
            return item.raw;
        }

        switch (item.kind)
        {
            case ParentTreeItem::Kind::MarkedContentArray:
            {
                // The array is indexed by the marked content identifier: a null and an item,
                // which is no element of the model, keep their indices
                const PDFObject original = context.builder->getObject(item.raw);
                const PDFArray* originalArray = original.isArray() ? original.getArray() : nullptr;

                PDFArrayBuilder array;
                array.reserve(item.elements.size());
                for (size_t i = 0; i < item.elements.size(); ++i)
                {
                    const PDFObjectReference reference = getReference(context, item.elements[i]);
                    if (reference.isValid())
                    {
                        array.appendItem(PDFObject::createReference(reference));
                    }
                    else if (originalArray && i < originalArray->getCount() && context.model->m_foreignParentTreeItems.count(Model::ContentKey(key, PDFInteger(i))))
                    {
                        array.appendItem(originalArray->getItem(i));
                    }
                    else
                    {
                        array.appendItem(PDFObject());
                    }
                }

                PDFObject arrayObject = PDFObject::createArray(std::move(array));
                if (item.raw.isArray())
                {
                    return arrayObject;
                }

                return PDFObject::createReference(addObject(context, std::move(arrayObject)));
            }

            case ParentTreeItem::Kind::Element:
            {
                const PDFObjectReference reference = getReference(context, item.elements.empty() ? ElementId(-1) : item.elements.front());
                return reference.isValid() ? PDFObject::createReference(reference) : item.raw;
            }

            case ParentTreeItem::Kind::Foreign:
                break;
        }

        return item.raw;
    }

    /// Writes /StructParents of the pages, which got their key in the session (Table 359). A
    /// page, which has the key already, is not touched.
    static void writeAssignedKeys(const Context& context)
    {
        for (const auto& assignedKey : context.model->m_assignedKeys)
        {
            const PDFObject page = context.builder->getObjectByReference(assignedKey.first);
            if (!page.isDictionary())
            {
                // Not reachable: checked before the write
                continue;
            }

            const PDFObject& key = context.builder->getObject(page.getDictionary()->get("StructParents"));
            if (key.isInt() && key.getInteger() == assignedKey.second)
            {
                continue;
            }

            PDFDictionaryBuilder dictionary(*page.getDictionary());
            dictionary.setEntry(PDFInplaceOrMemoryString("StructParents"), PDFObject::createInteger(assignedKey.second));
            context.builder->setObject(assignedKey.first, createDictionary(dictionary, page.getDictionary()));
        }
    }

    /// Sets /IDTree of the root, when the identifiers of the elements changed: the entries of the
    /// document without those of the elements, which lost their identifier, with those of the
    /// elements, which got one (of two elements with one new identifier the first in the order of
    /// the model has the entry, as PDFContentStructureModel::getElementByIdentifier answers).
    /// The tree is a new object (the nodes of the old one stay in the document unused); a tree
    /// left without an entry is removed from the root.
    static void writeIdentifierTree(const Context& context, PDFDictionaryBuilder& rootDictionary)
    {
        const IdentifierTree& tree = context.identifierTree;
        if (!tree.isRead)
        {
            return;
        }

        std::map<QByteArray, PDFObject> items = tree.items;

        for (const auto& removed : tree.removed)
        {
            auto it = items.find(removed.first);
            if (it != items.end() && it->second.isReference() && it->second.getReference() == removed.second)
            {
                items.erase(it);
            }
        }

        std::set<QByteArray> added;
        for (const auto& item : tree.added)
        {
            const PDFObjectReference reference = getReference(context, item.second);
            if (reference.isValid() && added.insert(item.first).second)
            {
                items[item.first] = PDFObject::createReference(reference);
            }
        }

        if (items == tree.items)
        {
            return;
        }

        if (items.empty())
        {
            rootDictionary.removeEntry("IDTree");
            return;
        }

        const PDFObjectReference reference = addObject(context, PDFNameTreeWriter::write(context.builder, items));
        rootDictionary.setEntry(PDFInplaceOrMemoryString("IDTree"), PDFObject::createReference(reference));
    }

    /// The version /Version of the catalog names, as major * 10 + minor; 0 for none
    static int getCatalogVersion(const Context& context, const PDFDictionary* catalog)
    {
        const PDFObject& value = context.builder->getObject(catalog->get("Version"));
        if (!value.isName())
        {
            return 0;
        }

        const QList<QByteArray> parts = value.getString().split('.');
        if (parts.size() != 2)
        {
            return 0;
        }

        bool isMajorOk = false;
        bool isMinorOk = false;
        const int major = parts[0].toInt(&isMajorOk);
        const int minor = parts[1].toInt(&isMinorOk);
        return (isMajorOk && isMinorOk && major >= 0 && major < 100 && minor >= 0 && minor < 10) ? major * 10 + minor : 0;
    }

    /// Sets /Version of the catalog to \p name (\p version = major * 10 + minor), when neither the header nor /Version
    /// of the catalog says that version or a higher one (7.7.2, Table 29: /Version is used, when it is later than the
    /// version of the header; a version is never lowered)
    static void raiseVersion(const Context& context, PDFDictionaryBuilder& catalogDictionary, int version, const char* name)
    {
        const int headerVersion = context.headerVersion.isValid() ? context.headerVersion.major * 10 + context.headerVersion.minor : 0;
        if (qMax(headerVersion, getCatalogVersion(context, catalogDictionary.getDictionary())) < version)
        {
            catalogDictionary.setEntry(PDFInplaceOrMemoryString("Version"), PDFObject::createName(name));
        }
    }

    /// Sets /MarkInfo << /Marked true >> of the catalog (ISO 32000-2, 14.7.1, Table 353; 14.8.1),
    /// its other keys kept, and /Version /1.4 for an older document (7.7.2, Table 29: MarkInfo
    /// is of PDF 1.4; a higher version is never lowered). Nothing for a document, which is
    /// marked already.
    static void setMarked(const Context& context, PDFDictionaryBuilder& catalogDictionary)
    {
        const PDFObject markInfo = context.builder->getObject(catalogDictionary.get("MarkInfo"));
        const PDFDictionary* markInfoDictionary = markInfo.isDictionary() ? markInfo.getDictionary() : nullptr;
        if (markInfoDictionary)
        {
            const PDFObject& marked = context.builder->getObject(markInfoDictionary->get("Marked"));
            if (marked.isBool() && marked.getBool())
            {
                return;
            }
        }

        PDFDictionaryBuilder dictionary = markInfoDictionary ? PDFDictionaryBuilder(*markInfoDictionary) : PDFDictionaryBuilder();
        dictionary.setEntry(PDFInplaceOrMemoryString("Marked"), PDFObject::createBool(true));
        catalogDictionary.setEntry(PDFInplaceOrMemoryString("MarkInfo"), createDictionary(dictionary, markInfoDictionary));
        raiseVersion(context, catalogDictionary, 14, "1.4");
    }

    static void write(Context& context)
    {
        PDFDocumentBuilder* builder = context.builder;
        const Model& model = *context.model;
        const bool isRootNew = isNewRoot(model);

        // The objects of the new elements first, in the order of their identifiers: their parents
        // and the parent tree refer to them. A removed element has no object any more.
        context.references.reserve(model.m_elements.size());
        for (const Element& element : model.m_elements)
        {
            if (element.id > 0 && element.isRemoved)
            {
                context.references.emplace_back();
            }
            else
            {
                context.references.push_back(element.reference.isValid() ? element.reference : builder->addObject(PDFObject()));
            }
        }

        // The namespace dictionary of PDF 2.0 (14.7.4.2, Table 356; 14.8.6.1), when an element, which is written,
        // needs it and the document has none /NS could name: one object for all of them
        bool isVersion2 = false;
        for (const Element& element : model.m_elements)
        {
            if (element.id > 0 && !element.isRemoved && element.hasNewNamespace && !context.newNamespace.isValid())
            {
                PDFDictionaryBuilder namespaceDictionary;
                namespaceDictionary.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Namespace"));
                namespaceDictionary.addEntry(PDFInplaceOrMemoryString("NS"), PDFObject::createString(QByteArray(PDFContentStructureTypes::NAMESPACE_PDF_2_0)));
                context.newNamespace = addObject(context, PDFObject::createDictionary(std::move(namespaceDictionary)));
            }
            isVersion2 = isVersion2 || isWrittenInVersion2(context, element);
        }

        for (const Element& element : model.m_elements)
        {
            if (element.id == 0)
            {
                continue;
            }

            if (element.isRemoved)
            {
                // The model took the element out of its parent; whatever else refers to its
                // object reads null (ISO 32000-2, 7.3.10: a reference to nothing is null too)
                if (element.reference.isValid())
                {
                    setObject(context, element.reference, PDFObject());
                }
            }
            else if (element.isModified || !element.reference.isValid())
            {
                setObject(context, context.references[size_t(element.id)], createElement(context, element));
            }
        }

        writeAssignedKeys(context);

        // The root: its other keys as they were read, /K, and the parent tree, when it changed
        const Element& root = model.m_elements.front();
        const PDFObjectReference catalogReference = builder->getCatalogReference();
        const PDFObject catalog = builder->getObjectByReference(catalogReference);
        const PDFObject originalRoot = builder->getObject(catalog.getDictionary()->get("StructTreeRoot"));
        const PDFDictionary* originalRootDictionary = originalRoot.isDictionary() ? originalRoot.getDictionary() : nullptr;

        PDFDictionaryBuilder rootDictionary = createOtherEntries(root);
        if (isRootNew)
        {
            rootDictionary.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("StructTreeRoot"));
        }

        PDFObject children = (root.isModified || !originalRootDictionary) ? createChildren(context, root) : originalRootDictionary->get("K");
        if (!children.isNull())
        {
            rootDictionary.setEntry(PDFInplaceOrMemoryString("K"), std::move(children));
        }

        // A new root always has its parent tree (Table 354: required, when an element has content
        // items; a tree without a key is valid) and the next key
        if (isRootNew || isParentTreeModified(model))
        {
            std::map<PDFInteger, PDFObject> items;
            for (const auto& item : model.m_parentTree)
            {
                items.emplace(item.first, createParentTreeItem(context, item.first, item.second));
            }

            const PDFObjectReference parentTree = addObject(context, PDFNumberTreeWriter::write(builder, items));
            rootDictionary.setEntry(PDFInplaceOrMemoryString("ParentTree"), PDFObject::createReference(parentTree));
            rootDictionary.setEntry(PDFInplaceOrMemoryString("ParentTreeNextKey"), PDFObject::createInteger(model.getNextParentTreeKey()));
        }

        writeIdentifierTree(context, rootDictionary);

        if (context.newNamespace.isValid())
        {
            rootDictionary.setEntry(PDFInplaceOrMemoryString("Namespaces"), createNamespaces(context, root));
        }

        setObject(context, context.references.front(), createDictionary(rootDictionary, originalRootDictionary));

        // The catalog
        PDFDictionaryBuilder catalogDictionary(*catalog.getDictionary());

        if (!root.reference.isValid())
        {
            // The root is new, or it was a direct dictionary of the catalog: it is an object now,
            // as /P of its children needs (Table 355: "shall be an indirect reference")
            catalogDictionary.setEntry(PDFInplaceOrMemoryString("StructTreeRoot"), PDFObject::createReference(context.references.front()));
        }

        if (isRootNew || model.m_isEdited)
        {
            setMarked(context, catalogDictionary);
        }

        // An element of the standard structure namespace of PDF 2.0 is written: the document is of PDF 2.0
        if (isVersion2)
        {
            raiseVersion(context, catalogDictionary, 20, "2.0");
        }

        setObject(context, catalogReference, createDictionary(catalogDictionary, catalog.getDictionary()));
    }
};

PDFStructureTreeWriteResult PDFStructureTreeWriter::write(PDFDocumentBuilder* builder, const PDFContentStructureModel& model)
{
    return write(builder, model, PDFVersion::getFallback());
}

PDFStructureTreeWriteResult PDFStructureTreeWriter::write(PDFDocumentBuilder* builder, const PDFContentStructureModel& model, PDFVersion headerVersion)
{
    PDFStructureTreeWriteResult result;

    if (model.isEmpty() || !model.isModified())
    {
        return result;
    }

    if (!builder)
    {
        result.errors.push_back(PDFTranslationContext::tr("There is no document to write the structure into."));
        return result;
    }

    PDFStructureTreeWriterHelper::Context context;
    context.builder = builder;
    context.model = &model;
    context.headerVersion = headerVersion;

    const QString error = PDFStructureTreeWriterHelper::check(builder, model, context.identifierTree);
    if (!error.isEmpty())
    {
        result.errors.push_back(error);
        return result;
    }

    PDFStructureTreeWriterHelper::write(context);
    result.isWritten = true;
    return result;
}

QString PDFStructureTreeWriter::check(const PDFDocumentBuilder* builder, const PDFContentStructureModel& model)
{
    if (model.isEmpty() || !model.isModified())
    {
        return QString();
    }

    if (!builder)
    {
        return PDFTranslationContext::tr("There is no document to write the structure into.");
    }

    PDFStructureTreeWriterHelper::IdentifierTree identifierTree;
    return PDFStructureTreeWriterHelper::check(builder, model, identifierTree);
}

}   // namespace pdf
