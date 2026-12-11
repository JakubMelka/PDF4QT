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

// Edit Content, stage E0, package P04: the structure tree as the editor reads it and the
// consistency of the structure with the edits of the content (zadani_jadro.md 4.12).
//
// ISO 32000-2: 14.7.2 (Table 354 structure tree root, Table 355 structure element), 14.7.3 (role
// map), 14.7.5.2 (Table 357 marked-content reference), 14.7.5.3 (Table 358 object reference),
// 14.7.5.4 (parent tree, Table 359 /StructParent and /StructParents), 7.9.7 (Table 37 number tree).
//
// What the model does not understand, it keeps: the other keys of an element in otherEntries, the
// items of /K, which are no children, as foreign children at their places, the items of the parent
// tree, which name no element of the model, raw. Nothing of it is changed by an edit of the content,
// except a foreign child, which names exactly one marked content of a page: it goes (a direct
// element loses its /K) with the last content of that sequence.

#include "pdfcontentstructure.h"

#include "pdfcontenthash.h"
#include "pdfcontentstructuretypes.h"
#include "pdfdocument.h"
#include "pdfdocumenttoolparameter.h"
#include "pdfencoding.h"
#include "pdfobjectutils.h"
#include "pdfoperationcontrol.h"
#include "pdfstructuretree.h"   // PDFStructureItem::getTypeFromName only: the names of the standard structure types

#include <QCryptographicHash>
#include <QStringList>

#include <algorithm>
#include <atomic>
#include <deque>
#include <iterator>
#include <limits>
#include <tuple>

namespace pdf
{

/// Reading of the structure of a document and the changes of a model.
///
/// Threads and ownership: static functions; a Reader lives on the stack of one call of read and
/// points to the document only during that call. The functions, which change a model, get a copy
/// nobody else sees yet (PDFContentStructureModel::applied).
class PDFContentStructureModelHelper
{
public:
    PDFContentStructureModelHelper() = delete;

    using Model = PDFContentStructureModel;
    using Element = PDFContentStructureElement;
    using ElementId = PDFContentStructureElementId;
    using Child = PDFContentStructureChild;
    using Change = PDFContentStructureChange;
    using ParentTreeItem = PDFContentParentTreeItem;

    /// Most texts of the issues of one model (a damaged document has one issue for each of its
    /// millions of elements; the last text says that more of them exist)
    static constexpr size_t MAXIMUM_ISSUE_COUNT = 100;

    /// Most null items a new marked content identifier may add at the end of an array of the
    /// parent tree. The array is indexed by the identifier (ISO 32000-2, 14.7.5.4), so a content
    /// with one identifier 2 000 000 000 would make an array of that length.
    static constexpr PDFInteger MAXIMUM_MARKED_CONTENT_GAP = 65536;

    /// Most steps along the role map (14.7.3, NOTE 2: chains and circles are permitted)
    static constexpr int MAXIMUM_ROLE_MAP_CHAIN = 32;

    /// Most items one reading stores: the children of the elements (also the foreign ones) and
    /// the items of the parent tree (zadani_overeni.md 6.2, the limit of the structure elements).
    /// The walks read each object once, but an indirect /K array listed by many elements, or an
    /// array of the parent tree listed by many keys, is stored for each of them: without one
    /// budget for the whole reading the model would cost the product of the two counts.
    static constexpr qint64 MAXIMUM_STORED_ITEMS = PDFObjectWalk::DEFAULT_MAXIMUM_NODES;

    /// State of one reading
    struct Reader
    {
        explicit Reader(const PDFObjectStorage* storage, const PDFOperationControl* control, Model* model) :
            storage(storage),
            control(control),
            model(model),
            walk(Model::MAXIMUM_DEPTH)
        {

        }

        const PDFObjectStorage* storage;
        const PDFOperationControl* control;
        Model* model;
        PDFObjectWalk walk;                                     ///< The one visited set of the elements
        std::map<PDFObjectReference, ElementId> elementIds;
        std::map<QByteArray, QByteArray> standardTypes;         ///< Type -> the result of the role map (Model::m_roleMap)
        qint64 attributeItemCount = 0;                          ///< Spent of MAXIMUM_READ_ATTRIBUTE_ITEMS
        std::set<PDFObjectReference> readOwners;                ///< Pages and streams, whose /StructParents was looked for
        std::vector<std::pair<ElementId, int>> pending;         ///< Elements to read, with their depth
        qint64 storedItemCount = 0;                             ///< Spent of MAXIMUM_STORED_ITEMS
        bool isStoredItemLimitReached = false;                  ///< Something was not stored: the model is incomplete
    };

    /// Spends the budget of the stored items for \p count items, which are stored together (the
    /// items of one array: an array is stored whole or not at all).
    /// \returns false, when the budget does not have them (then nothing more is stored)
    static bool spendStoredItems(Reader& reader, qint64 count)
    {
        if (reader.isStoredItemLimitReached || count > MAXIMUM_STORED_ITEMS - reader.storedItemCount)
        {
            reader.isStoredItemLimitReached = true;
            return false;
        }

        reader.storedItemCount += count;
        return true;
    }

    static bool isMarkedContentId(PDFInteger mcid)
    {
        return mcid >= 0 && mcid <= Model::MAXIMUM_MARKED_CONTENT_ID;
    }

    static bool isContentKind(const Child& child)
    {
        return child.kind == Child::Kind::MarkedContent || child.kind == Child::Kind::MarkedContentReference;
    }

    static void addIssue(Model& model, const QString& text)
    {
        if (model.m_issues.size() < MAXIMUM_ISSUE_COUNT)
        {
            model.m_issues.push_back(text);
        }
        else if (model.m_issues.size() == MAXIMUM_ISSUE_COUNT)
        {
            model.m_issues.push_back(PDFTranslationContext::tr("More problems of the structure were found; they are not listed."));
        }
    }

    // -------------------------------------------------------------------------------------------
    //  Reading
    // -------------------------------------------------------------------------------------------

    /// Reads the structure of the document into the empty model.
    /// \returns false, when the reading was canceled
    static bool read(const PDFDocument* document, const PDFOperationControl* control, Model& model)
    {
        const PDFObjectStorage* storage = &document->getStorage();
        const PDFDictionary* trailer = storage->getDictionaryFromObject(storage->getTrailerDictionary());
        const PDFDictionary* catalog = trailer ? storage->getDictionaryFromObject(trailer->get("Root")) : nullptr;
        if (!catalog)
        {
            return true;
        }

        if (!readPageKeys(document, control, model))
        {
            return false;
        }

        const PDFObject rootValue = catalog->get("StructTreeRoot");
        const PDFObject& rootObject = storage->getObject(rootValue);
        if (!rootObject.isDictionary())
        {
            if (!rootValue.isNull())
            {
                // Stage E5: an entry, which is no dictionary (also a reference to nothing), is no "document without
                // tags": a first tagging would replace what is there. The model stays empty and refuses every edit of
                // the structure commands; the commands of stage E0 see a document without tags, as before stage E5.
                model.m_isRootUnreadable = true;
                addIssue(model, PDFTranslationContext::tr("The structure tree root of the document is not a dictionary. The tags of the document cannot be read or changed."));
            }
            return true;
        }
        const PDFDictionary* rootDictionary = rootObject.getDictionary();

        Reader reader(storage, control, &model);

        if (const PDFDictionary* roleMap = storage->getDictionaryFromObject(rootDictionary->get("RoleMap")))
        {
            for (size_t i = 0; i < roleMap->getCount(); ++i)
            {
                const PDFObject& value = storage->getObject(roleMap->getValue(i));
                if (value.isName())
                {
                    model.m_roleMap.emplace(roleMap->getKey(i).getString(), value.getString());
                }
            }
        }

        readClassMap(reader, rootDictionary);
        readIdentifierTreeKeys(reader, rootDictionary);
        readNamespaces(reader, rootDictionary);

        // The root is the element 0 of the model, but no structure element: it is not among the
        // elements a value of the parent tree can name (such a value is kept as a foreign one)
        Element root;
        root.id = 0;
        if (rootValue.isReference())
        {
            root.reference = rootValue.getReference();
            reader.walk.enterReference(root.reference, 0);
        }
        model.m_structureTreeRoot = root.reference;
        model.m_elements.push_back(std::move(root));
        reader.pending.emplace_back(ElementId(0), 0);

        // Depth first, in the order of the document, without recursion: the element listed by
        // two parents belongs to the first of them in this order. When the budget of the stored
        // items is spent, the rest is not read.
        while (!reader.pending.empty() && !reader.isStoredItemLimitReached)
        {
            if (PDFOperationControl::isOperationCanceled(control))
            {
                return false;
            }

            const ElementId id = reader.pending.back().first;
            const int depth = reader.pending.back().second;
            reader.pending.pop_back();

            // An element is a dictionary of the storage: it was checked, when the element was found
            const PDFDictionary* dictionary = id == 0 ? rootDictionary : storage->getObject(model.m_elements[size_t(id)].reference).getDictionary();
            readElement(reader, id, depth, dictionary);
        }

        if (reader.walk.isLimitReached() || reader.isStoredItemLimitReached)
        {
            model.m_isComplete = false;
            addIssue(model, PDFTranslationContext::tr("The structure tree is deeper than %1 levels or too large. The rest of it was not read and the tagged content cannot be changed.").arg(Model::MAXIMUM_DEPTH));
        }

        return readParentTree(reader, rootDictionary) && readContent(reader);
    }

    /// The prefix of the identifiers (/ID) the editor gives header cells (allocateHeaderIdentifier)
    static QByteArray getHeaderIdentifierPrefix() { return QByteArrayLiteral("pdf4qt-th-"); }

    /// Stage E5: the keys of /IDTree of the root (ISO 32000-2, Table 354; 7.9.6), which have the prefix of the
    /// identifiers the editor gives (Model::m_reservedIdentifiers): a new identifier never takes the key of an entry,
    /// which names another object (an element the model does not read, a direct element). A walk without recursion,
    /// one visited set of the nodes, MAXIMUM_NUMBER_TREE_DEPTH levels, at most MAXIMUM_STORED_ITEMS keys looked at;
    /// a node, which cannot be read, is passed over (the writer refuses to re-point an entry of another object).
    static void readIdentifierTreeKeys(Reader& reader, const PDFDictionary* rootDictionary)
    {
        const PDFObjectStorage* storage = reader.storage;
        const QByteArray prefix = getHeaderIdentifierPrefix();
        std::set<PDFObjectReference> visited;
        std::vector<std::pair<PDFObject, int>> stack = { std::make_pair(rootDictionary->get("IDTree"), 0) };
        qint64 keyCount = 0;

        while (!stack.empty() && keyCount < MAXIMUM_STORED_ITEMS)
        {
            const std::pair<PDFObject, int> current = stack.back();
            stack.pop_back();
            if (current.first.isReference() && !visited.insert(current.first.getReference()).second)
            {
                continue;
            }

            const PDFDictionary* node = storage->getDictionaryFromObject(current.first);
            if (!node)
            {
                continue;
            }

            const PDFObject& names = storage->getObject(node->get("Names"));
            if (names.isArray())
            {
                const PDFArray* array = names.getArray();
                for (size_t i = 0; i < array->getCount() && keyCount < MAXIMUM_STORED_ITEMS; i += 2, ++keyCount)
                {
                    const PDFObject& key = storage->getObject(array->getItem(i));
                    if (key.isString() && key.getString().startsWith(prefix))
                    {
                        reader.model->m_reservedIdentifiers.insert(key.getString());
                    }
                }
            }

            const PDFObject& kids = storage->getObject(node->get("Kids"));
            if (kids.isArray() && current.second < Model::MAXIMUM_NUMBER_TREE_DEPTH)
            {
                const PDFArray* array = kids.getArray();
                for (size_t i = array->getCount(); i > 0; --i)
                {
                    stack.emplace_back(array->getItem(i - 1), current.second + 1);
                }
            }
        }
    }

    /// Most items of /Annots of all the pages, which readPageKeys looks at (more are not looked at)
    static constexpr size_t MAXIMUM_READ_ANNOTATIONS = size_t(PDFObjectWalk::DEFAULT_MAXIMUM_NODES);

    /// Stage E5: one pass over the page objects of the catalog (no content is loaded; ISO 32000-2, Table 359):
    /// /StructParents of every page (Model::m_pageKeys; a key two page objects carry goes to Model::m_sharedKeys) and
    /// /StructParent of the annotations of /Annots; the largest of all of them is Model::m_largestUsedKey. Bounds:
    /// the pages of the catalog (a page object listed twice is read once: a visited set), MAXIMUM_READ_ANNOTATIONS
    /// items of /Annots of all pages (an annotation of two pages is read once: a visited set).
    /// \returns false, when the reading was canceled
    static bool readPageKeys(const PDFDocument* document, const PDFOperationControl* control, Model& model)
    {
        const PDFObjectStorage* storage = &document->getStorage();
        const PDFCatalog* catalog = document->getCatalog();
        std::set<PDFObjectReference> visitedPages;
        std::set<PDFObjectReference> visitedAnnotations;
        std::map<PDFInteger, PDFObjectReference> firstPageOfKey;
        size_t annotationCount = 0;

        auto useKey = [&model](const PDFObject& value) -> PDFInteger
        {
            if (!value.isInt() || value.getInteger() < 0)
            {
                return -1;
            }
            model.m_largestUsedKey = qMax(model.m_largestUsedKey, value.getInteger());
            return value.getInteger();
        };

        const size_t pageCount = catalog ? catalog->getPageCount() : 0;
        for (size_t i = 0; i < pageCount; ++i)
        {
            if (i % 1024 == 0 && PDFOperationControl::isOperationCanceled(control))
            {
                return false;
            }

            const PDFObjectReference page = catalog->getPage(i)->getPageReference();
            const PDFDictionary* dictionary = page.isValid() && visitedPages.insert(page).second ? storage->getDictionaryFromObject(storage->getObject(page)) : nullptr;
            if (!dictionary)
            {
                continue;
            }

            const PDFInteger key = useKey(storage->getObject(dictionary->get("StructParents")));
            if (key >= 0)
            {
                model.m_pageKeys.emplace(page, key);
                auto itFirst = firstPageOfKey.emplace(key, page).first;
                if (itFirst->second != page && model.m_sharedKeys.insert(key).second)
                {
                    addIssue(model, PDFTranslationContext::tr("The key %1 of the parent tree of the structure is carried by more than one page. The content of those pages cannot be tagged and a part of their tagged content cannot be separated from the rest; deleted content is removed only from the tags of its own page.").arg(key));
                }
            }

            const PDFObject& annotations = storage->getObject(dictionary->get("Annots"));
            if (!annotations.isArray())
            {
                continue;
            }

            const PDFArray* array = annotations.getArray();
            for (size_t j = 0; j < array->getCount() && annotationCount < MAXIMUM_READ_ANNOTATIONS; ++j, ++annotationCount)
            {
                const PDFObject& item = array->getItem(j);
                if (item.isReference() && !visitedAnnotations.insert(item.getReference()).second)
                {
                    continue;
                }

                if (const PDFDictionary* annotation = storage->getDictionaryFromObject(storage->getObject(item)))
                {
                    useKey(storage->getObject(annotation->get("StructParent")));
                }
            }
        }

        return true;
    }

    static void readElement(Reader& reader, ElementId id, int depth, const PDFDictionary* dictionary)
    {
        Model& model = *reader.model;
        const bool isRoot = id == 0;

        PDFDictionaryBuilder otherEntries;
        PDFObject kids;

        {
            Element& element = model.m_elements[size_t(id)];
            for (size_t i = 0; i < dictionary->getCount(); ++i)
            {
                const PDFInplaceOrMemoryString& key = dictionary->getKey(i);
                const PDFObject& value = dictionary->getValue(i);

                if (key == "K")
                {
                    kids = value;
                    continue;
                }

                // The parent of an element is the element, which lists it: /P is written from the tree
                if (!isRoot && (key == "P" || readEntry(reader, element, key, value)))
                {
                    continue;
                }

                // An /NS, which is a reference to nothing, is null (7.3.10), and a null entry is no entry (7.3.7): the
                // element is in the default standard namespace (Table 355), mapped by /RoleMap
                if (!isRoot && key == "NS" && reader.storage->getObject(value).isNull())
                {
                    continue;
                }

                otherEntries.addEntry(key, value);
            }

            element.otherEntries = PDFObject::createDictionary(std::move(otherEntries));

            if (!isRoot)
            {
                // /RoleMap of the root is the map of the default namespace; the types of another
                // namespace are mapped by /RoleMapNS of the namespace (14.7.3, 14.8.6.2)
                const PDFObject& namespaceValue = dictionary->get("NS");
                if (reader.storage->getObject(namespaceValue).isNull())
                {
                    element.standardType = getStandardType(reader, element.type);
                }
                else
                {
                    readNamespaceChain(reader, element.type, namespaceValue);
                    element.standardType = getNamespaceStandardType(model, element.type, namespaceValue);
                }

                // The attribute objects behind references (the table attributes, 14.8.5.7)
                if (dictionary->hasKey("A"))
                {
                    readAttributeObjects(reader, dictionary->get("A"));
                }
                if (dictionary->hasKey("C"))
                {
                    readClassNames(reader, dictionary->get("C"));
                }
            }
        }

        // The elements found here are read in their order, before the later children of the parents
        const size_t firstPending = reader.pending.size();
        readChildren(reader, id, depth, kids);
        std::reverse(reader.pending.begin() + firstPending, reader.pending.end());
    }

    /// Reads an entry of a structure element (Table 355), which the model keeps as a value.
    /// \returns false for another key and for a value of a wrong type (kept among the other entries)
    static bool readEntry(Reader& reader, Element& element, const PDFInplaceOrMemoryString& key, const PDFObject& value)
    {
        const PDFObject& object = reader.storage->getObject(value);

        if (key == "S")
        {
            if (object.isName())
            {
                element.type = object.getString();
                return true;
            }
            return false;
        }

        if (key == "ID")
        {
            if (object.isString())
            {
                element.elementId = object.getString();
                return true;
            }
            return false;
        }

        if (key == "Pg")
        {
            if (value.isReference())
            {
                element.page = value.getReference();
                return true;
            }
            return false;
        }

        std::optional<QString>* text = nullptr;
        if (key == "T")
        {
            text = &element.title;
        }
        else if (key == "Alt")
        {
            text = &element.alternateText;
        }
        else if (key == "ActualText")
        {
            text = &element.actualText;
        }
        else if (key == "E")
        {
            text = &element.expandedText;
        }
        else if (key == "Lang")
        {
            text = &element.language;
        }

        if (text && object.isString())
        {
            *text = PDFEncoding::convertTextString(object.getString());
            return true;
        }

        return false;
    }

    /// The type an element has by the role map (ISO 32000-2, 14.7.3): a type is always mapped to
    /// its name in the role map, also a standard one; the chain is followed, until it comes to a
    /// standard type, to a type without a mapping, or back to a type it has met (the type then
    /// stays as it is written: nothing it could be taken for was found).
    static QByteArray getStandardType(Reader& reader, const QByteArray& type)
    {
        auto itCached = reader.standardTypes.find(type);
        if (itCached != reader.standardTypes.end())
        {
            return itCached->second;
        }

        QByteArray result = getStandardType(reader.model->m_roleMap, type);
        reader.standardTypes.emplace(type, result);
        return result;
    }

    /// The type a role map gives a type (see getStandardType of a reading): at most MAXIMUM_ROLE_MAP_CHAIN steps,
    /// one set of the types met (a map, which maps in a circle, ends at the type met again)
    static QByteArray getStandardType(const std::map<QByteArray, QByteArray>& roleMap, const QByteArray& type)
    {
        QByteArray result = type;
        QByteArray current = type;
        std::set<QByteArray> met = { type };

        for (int step = 0; ; ++step)
        {
            auto it = roleMap.find(current);
            if (it == roleMap.end())
            {
                result = current;
                break;
            }

            current = it->second;
            if (PDFStructureItem::getTypeFromName(current) != PDFStructureItem::Invalid)
            {
                result = current;
                break;
            }

            if (!met.insert(current).second || step + 1 >= MAXIMUM_ROLE_MAP_CHAIN)
            {
                break;
            }
        }

        return result;
    }

    // -------------------------------------------------------------------------------------------
    //  Namespaces (stage E5; ISO 32000-2, 14.7.4, 14.8.6)
    // -------------------------------------------------------------------------------------------

    /// Most namespace dictionaries one model keeps (Model::m_namespaces)
    static constexpr size_t MAXIMUM_NAMESPACES = 1000;

    /// Reads a namespace dictionary, which an indirect reference names (Table 356: /NS, /RoleMapNS), once; nullptr for
    /// a reference to no dictionary (a stream is no namespace dictionary, 14.7.4.2) and beyond MAXIMUM_NAMESPACES. The
    /// items of /RoleMapNS spend the budget of the stored items of the reading (a value, which is neither a name nor
    /// [name, reference], is not read).
    static const PDFContentStructureNamespace* readNamespace(Reader& reader, PDFObjectReference reference)
    {
        Model& model = *reader.model;
        auto it = model.m_namespaces.find(reference);
        if (it != model.m_namespaces.end())
        {
            return &it->second;
        }

        const PDFObjectStorage* storage = reader.storage;
        const PDFObject& object = storage->getObject(reference);
        const PDFDictionary* dictionary = (model.m_namespaces.size() < MAXIMUM_NAMESPACES && object.isDictionary()) ? object.getDictionary() : nullptr;
        if (!dictionary)
        {
            return nullptr;
        }

        PDFContentStructureNamespace item;
        const PDFObject& name = storage->getObject(dictionary->get("NS"));
        if (name.isString())
        {
            item.name = PDFEncoding::convertTextString(name.getString());
        }

        if (const PDFDictionary* roleMap = storage->getDictionaryFromObject(dictionary->get("RoleMapNS")))
        {
            if (spendStoredItems(reader, qint64(roleMap->getCount())))
            {
                for (size_t i = 0; i < roleMap->getCount(); ++i)
                {
                    const PDFObject& value = storage->getObject(roleMap->getValue(i));
                    const PDFArray* array = value.isArray() ? value.getArray() : nullptr;
                    if (value.isName())
                    {
                        item.roleMap.emplace(roleMap->getKey(i).getString(), std::make_pair(value.getString(), PDFObjectReference()));
                    }
                    else if (array && array->getCount() == 2 && storage->getObject(array->getItem(0)).isName() && array->getItem(1).isReference())
                    {
                        item.roleMap.emplace(roleMap->getKey(i).getString(), std::make_pair(storage->getObject(array->getItem(0)).getString(), array->getItem(1).getReference()));
                    }
                }
            }
        }

        return &model.m_namespaces.emplace(reference, std::move(item)).first->second;
    }

    /// /Namespaces of the root (Table 354): its indirect namespace dictionaries; the first one of the name of the
    /// standard structure namespace of PDF 2.0 is Model::m_namespace2. A value, which is no array, and an item, which is
    /// no indirect dictionary, are not read (the writer keeps them as they are).
    static void readNamespaces(Reader& reader, const PDFDictionary* rootDictionary)
    {
        const PDFObject& namespaces = reader.storage->getObject(rootDictionary->get("Namespaces"));
        if (!namespaces.isArray())
        {
            return;
        }

        const PDFArray* array = namespaces.getArray();
        for (size_t i = 0; i < array->getCount() && i < MAXIMUM_NAMESPACES; ++i)
        {
            const PDFObject& item = array->getItem(i);
            const PDFContentStructureNamespace* item2 = item.isReference() ? readNamespace(reader, item.getReference()) : nullptr;
            if (item2 && !reader.model->m_namespace2.isValid() && item2->name == QLatin1String(PDFContentStructureTypes::NAMESPACE_PDF_2_0))
            {
                reader.model->m_namespace2 = item.getReference();
            }
        }
    }

    /// Reads the namespaces the role mapping of a type of an element with /NS passes (14.8.6.2): one visited set of the
    /// pairs (type, namespace), at most MAXIMUM_ROLE_MAP_CHAIN steps
    static void readNamespaceChain(Reader& reader, const QByteArray& type, const PDFObject& namespaceValue)
    {
        if (!namespaceValue.isReference())
        {
            return;
        }

        QByteArray current = type;
        PDFObjectReference reference = namespaceValue.getReference();
        std::set<std::pair<QByteArray, PDFObjectReference>> visited;
        for (int step = 0; step < MAXIMUM_ROLE_MAP_CHAIN && reference.isValid() && visited.emplace(current, reference).second; ++step)
        {
            const PDFContentStructureNamespace* item = readNamespace(reader, reference);
            auto it = item ? item->roleMap.find(current) : std::map<QByteArray, std::pair<QByteArray, PDFObjectReference>>::const_iterator();
            if (!item || it == item->roleMap.cend())
            {
                return;
            }
            current = it->second.first;
            reference = it->second.second;
        }
    }

    /// The name is the name of one of the two standard structure namespaces (14.8.6.1)
    static bool isStandardNamespaceName(const QString& name)
    {
        return name == QLatin1String(PDFContentStructureTypes::NAMESPACE_PDF_2_0) || name == QLatin1String(PDFContentStructureTypes::NAMESPACE_PDF_1_7);
    }

    /// The standard type of a type in the namespace /NS names (ISO 32000-2, 14.8.6.2: an element of an explicit
    /// namespace is mapped by /RoleMapNS of its namespace, never by /RoleMap of the root; a value of /RoleMapNS is a type
    /// of the default standard namespace, or [type, namespace] followed on). The type is a standard type only, where
    /// the mapping ends in a standard structure namespace: a name of /RoleMapNS (the default one), or a namespace of
    /// one of the two standard names without a mapping of the type. Empty (no standard type): the mapping ends in
    /// another namespace without a mapping of the type (MathML, 14.8.6.3, needs none: its types are no standard types),
    /// at a namespace the model does not have (an /NS, which is no indirect reference, a reference to no dictionary), at
    /// a circle (the visited set of the pairs (type, namespace)) or after MAXIMUM_ROLE_MAP_CHAIN steps.
    static QByteArray getNamespaceStandardType(const Model& model, const QByteArray& type, const PDFObject& namespaceValue)
    {
        if (!namespaceValue.isReference())
        {
            return QByteArray();
        }

        QByteArray current = type;
        PDFObjectReference reference = namespaceValue.getReference();
        std::set<std::pair<QByteArray, PDFObjectReference>> visited;
        for (int step = 0; step < MAXIMUM_ROLE_MAP_CHAIN && visited.emplace(current, reference).second; ++step)
        {
            auto itNamespace = model.m_namespaces.find(reference);
            if (itNamespace == model.m_namespaces.cend())
            {
                return QByteArray();
            }

            auto it = itNamespace->second.roleMap.find(current);
            if (it == itNamespace->second.roleMap.cend())
            {
                return isStandardNamespaceName(itNamespace->second.name) ? current : QByteArray();
            }

            current = it->second.first;
            reference = it->second.second;
            if (!reference.isValid())
            {
                // A name of /RoleMapNS: a type of the default standard structure namespace
                return current;
            }
        }

        return QByteArray();
    }

    /// The standard type of an element of the model by its type and its namespace (/NS of otherEntries, the namespace
    /// the writer creates, or none: /RoleMap of the root)
    static QByteArray getElementStandardType(const Model& model, const Element& element)
    {
        if (element.hasNewNamespace)
        {
            return element.type;
        }

        const PDFObject namespaceValue = element.otherEntries.isDictionary() ? element.otherEntries.getDictionary()->get("NS") : PDFObject();
        return namespaceValue.isNull() ? getStandardType(model.m_roleMap, element.type) : getNamespaceStandardType(model, element.type, namespaceValue);
    }

    /// The element is in a namespace other than the two standard structure namespaces (14.8.6.1): its /NS names a
    /// namespace dictionary of another name (\p name gets it), or a namespace without a usable name (\p name empty: a
    /// dictionary without a text string /NS, an /NS, which is no indirect reference, or which names no dictionary the
    /// model read). No /NS (also an /NS, which the reading found to be null, 7.3.10) is the default standard namespace.
    static bool isElementInOtherNamespace(const Model& model, const Element& element, QString* name)
    {
        name->clear();
        if (element.hasNewNamespace)
        {
            return false;
        }

        const PDFObject namespaceValue = element.otherEntries.isDictionary() ? element.otherEntries.getDictionary()->get("NS") : PDFObject();
        if (namespaceValue.isNull())
        {
            return false;
        }

        auto it = namespaceValue.isReference() ? model.m_namespaces.find(namespaceValue.getReference()) : model.m_namespaces.cend();
        if (it != model.m_namespaces.cend())
        {
            *name = it->second.name;
        }
        return !isStandardNamespaceName(*name);
    }

    /// Sets the namespace of an element by its type (stage E5, the editor sets a type): a type only PDF 2.0 defines -
    /// the standard structure namespace of PDF 2.0 (/NS of the dictionary of the document, else the one the writer
    /// creates); any other type - the default standard namespace (no /NS). The standard type follows.
    static void setNamespaceOfType(Model& model, Element& element)
    {
        const bool isVersion2 = PDFContentStructureTypes::isOnlyInVersion2(element.type);
        element.hasNewNamespace = isVersion2 && !model.m_namespace2.isValid();

        const PDFObject namespaceValue = (isVersion2 && model.m_namespace2.isValid()) ? PDFObject::createReference(model.m_namespace2) : PDFObject();
        if (element.otherEntries.isDictionary() || !namespaceValue.isNull())
        {
            setOtherEntry(element, "NS", namespaceValue);
        }
        element.standardType = getElementStandardType(model, element);
    }

    // -------------------------------------------------------------------------------------------
    //  Reading of the attribute objects behind references (stage E5: the table attributes)
    // -------------------------------------------------------------------------------------------

    /// Most objects the reading stores for the attributes (Model::m_attributeObjects)
    static constexpr qint64 MAXIMUM_STORED_ATTRIBUTE_OBJECTS = 1000000;

    /// Most items of /A, of /C and of the classes one reading looks at (each costs a look into the storage)
    static constexpr qint64 MAXIMUM_READ_ATTRIBUTE_ITEMS = PDFObjectWalk::DEFAULT_MAXIMUM_NODES;

    /// Spends the budget of the attribute items; false (and the attributes are incomplete), when it is spent
    static bool spendAttributeItems(Reader& reader, qint64 count)
    {
        if (!reader.model->m_isAttributesComplete || count > MAXIMUM_READ_ATTRIBUTE_ITEMS - reader.attributeItemCount)
        {
            reader.model->m_isAttributesComplete = false;
            return false;
        }

        reader.attributeItemCount += count;
        return true;
    }

    /// Keeps the object of a reference for the attributes (the first one wins: an object is one value)
    static void storeAttributeObject(Reader& reader, const PDFObject& value, PDFObject object)
    {
        Model& model = *reader.model;
        if (!value.isReference() || model.m_attributeObjects.count(value.getReference()))
        {
            return;
        }

        if (qint64(model.m_attributeObjects.size()) >= MAXIMUM_STORED_ATTRIBUTE_OBJECTS)
        {
            model.m_isAttributesComplete = false;
            return;
        }

        model.m_attributeObjects.emplace(value.getReference(), std::move(object));
    }

    /// One attribute object (a dictionary, a stream or a reference to one): kept, when its owner is Table, with
    /// the values of the keys the editor reads, which are references. Anything else is not looked into.
    static void readAttributeObject(Reader& reader, const PDFObject& item)
    {
        const PDFObjectStorage* storage = reader.storage;
        const PDFObject& object = storage->getObject(item);
        const PDFDictionary* dictionary = object.isStream() ? object.getStream()->getDictionary() : (object.isDictionary() ? object.getDictionary() : nullptr);
        if (!dictionary)
        {
            return;
        }

        const PDFObject& owner = storage->getObject(dictionary->get("O"));
        if (!owner.isName() || owner.getString() != "Table")
        {
            return;
        }

        for (const char* key : { "O", "Scope", "RowSpan", "ColSpan", "Headers" })
        {
            const PDFObject& value = dictionary->get(key);
            storeAttributeObject(reader, value, storage->getObject(value));
        }

        const PDFObject& headers = storage->getObject(dictionary->get("Headers"));
        if (headers.isArray())
        {
            const size_t count = qMin(headers.getArray()->getCount(), Model::MAXIMUM_HEADERS);
            for (size_t i = 0; i < count; ++i)
            {
                const PDFObject& header = headers.getArray()->getItem(i);
                storeAttributeObject(reader, header, storage->getObject(header));
            }
        }

        // A stream is kept as its dictionary: its data are no attributes
        storeAttributeObject(reader, item, object.isStream() ? PDFObject::createDictionary(PDFDictionaryBuilder(*dictionary)) : object);
    }

    /// The value of /A of an element or of a class (14.7.6.1, 14.7.6.2): one attribute object, or an array of
    /// them with revision numbers (at most MAXIMUM_ATTRIBUTE_OBJECTS items are looked at)
    static void readAttributeObjects(Reader& reader, const PDFObject& value)
    {
        const PDFObject& object = reader.storage->getObject(value);
        if (object.isArray())
        {
            const size_t count = qMin(object.getArray()->getCount(), Model::MAXIMUM_ATTRIBUTE_OBJECTS);
            if (!spendAttributeItems(reader, qint64(count) + 1))
            {
                return;
            }

            storeAttributeObject(reader, value, object);
            for (size_t i = 0; i < count; ++i)
            {
                readAttributeObject(reader, object.getArray()->getItem(i));
            }
        }
        else if (spendAttributeItems(reader, 1))
        {
            readAttributeObject(reader, value);
        }
    }

    /// The value of /C of an element (14.7.6.2): a name or an array of names with revision numbers; what of it is
    /// behind a reference is kept
    static void readClassNames(Reader& reader, const PDFObject& value)
    {
        const PDFObject& object = reader.storage->getObject(value);
        if (object.isArray())
        {
            const size_t count = qMin(object.getArray()->getCount(), Model::MAXIMUM_ATTRIBUTE_OBJECTS);
            if (!spendAttributeItems(reader, qint64(count) + 1))
            {
                return;
            }

            storeAttributeObject(reader, value, object);
            for (size_t i = 0; i < count; ++i)
            {
                const PDFObject& item = object.getArray()->getItem(i);
                storeAttributeObject(reader, item, reader.storage->getObject(item));
            }
        }
        else if (object.isName() && spendAttributeItems(reader, 1))
        {
            storeAttributeObject(reader, value, object);
        }
    }

    /// /ClassMap of the root (Table 354; 14.7.6.2): a class name -> an attribute object or an array of them
    static void readClassMap(Reader& reader, const PDFDictionary* rootDictionary)
    {
        const PDFObject& classMap = reader.storage->getObject(rootDictionary->get("ClassMap"));
        if (!classMap.isDictionary())
        {
            return;
        }

        reader.model->m_classMap = classMap;
        const PDFDictionary* dictionary = classMap.getDictionary();
        for (size_t i = 0; i < dictionary->getCount() && reader.model->m_isAttributesComplete; ++i)
        {
            readAttributeObjects(reader, dictionary->getValue(i));
        }
    }

    static void readChildren(Reader& reader, ElementId id, int depth, const PDFObject& kidsValue)
    {
        const PDFObject& kids = reader.storage->getObject(kidsValue);
        if (kids.isNull())
        {
            return;
        }

        // Each item becomes one child or one foreign child
        if (kids.isArray())
        {
            if (!spendStoredItems(reader, qint64(kids.getArray()->getCount())))
            {
                return;
            }

            for (const PDFObject& item : *kids.getArray())
            {
                readChild(reader, id, depth, item);
            }
        }
        else
        {
            if (!spendStoredItems(reader, 1))
            {
                return;
            }

            reader.model->m_singleChildElements.insert(id);
            readChild(reader, id, depth, kidsValue);
        }
    }

    static void readChild(Reader& reader, ElementId id, int depth, const PDFObject& item)
    {
        Model& model = *reader.model;
        const PDFObject& object = reader.storage->getObject(item);
        const PDFInteger parentNumber = model.m_elements[size_t(id)].reference.objectNumber;

        Child child;

        if (object.isInt())
        {
            child.kind = Child::Kind::MarkedContent;
            child.mcid = object.getInteger();
            addChild(reader, id, child);
            return;
        }

        if (object.isDictionary())
        {
            const PDFDictionary* dictionary = object.getDictionary();
            const PDFObject& type = reader.storage->getObject(dictionary->get("Type"));
            const QByteArray typeName = type.isName() ? type.getString() : QByteArray();

            if (typeName == "MCR")
            {
                if (readMarkedContentReference(reader, dictionary, child))
                {
                    addChild(reader, id, child);
                    return;
                }
            }
            else if (typeName == "OBJR")
            {
                if (readObjectReference(dictionary, child))
                {
                    model.m_elements[size_t(id)].children.push_back(child);
                    return;
                }
            }
            else if ((type.isNull() || typeName == "StructElem") && item.isReference())
            {
                // Table 355, /K: a dictionary without /Type is a structure element. An element
                // is an indirect object here: its children and the parent tree refer to it
                // (/P "shall be an indirect reference").
                const PDFObjectReference reference = item.getReference();
                if (reader.walk.enterReference(reference, depth + 1))
                {
                    Element element;
                    element.id = ElementId(model.m_elements.size());
                    element.parent = id;
                    element.reference = reference;
                    reader.elementIds[reference] = element.id;
                    reader.pending.emplace_back(element.id, depth + 1);

                    child.kind = Child::Kind::Element;
                    child.element = element.id;
                    model.m_elements.push_back(std::move(element));
                    model.m_elements[size_t(id)].children.push_back(child);
                    return;
                }

                if (reader.walk.isVisited(reference))
                {
                    addIssue(model, PDFTranslationContext::tr("The structure element %1 is a child of more than one element or of itself. It is kept at its first parent.").arg(reference.objectNumber));
                }

                addForeignChild(model, id, item);
                return;
            }
        }

        addIssue(model, PDFTranslationContext::tr("A child of the structure element %1 is not a structure element, a marked content or an object reference. It is kept unchanged.").arg(parentNumber));
        addForeignChild(model, id, item);
    }

    static void addChild(Reader& reader, ElementId id, const Child& child)
    {
        Model& model = *reader.model;
        Element& element = model.m_elements[size_t(id)];

        if (!isMarkedContentId(child.mcid))
        {
            addIssue(model, PDFTranslationContext::tr("The marked content identifier %1 of the structure element %2 is out of range.").arg(child.mcid).arg(element.reference.objectNumber));
        }

        element.children.push_back(child);
    }

    static void addForeignChild(Model& model, ElementId id, const PDFObject& item)
    {
        Model::ForeignChild foreignChild;
        foreignChild.position = model.m_elements[size_t(id)].children.size();
        foreignChild.object = item;
        model.m_foreignChildren[id].push_back(std::move(foreignChild));
    }

    /// Reads a marked-content reference (Table 357). A dictionary with another key or with a value
    /// of a wrong type is not read: it could not be written back as it is.
    static bool readMarkedContentReference(Reader& reader, const PDFDictionary* dictionary, Child& child)
    {
        bool hasIdentifier = false;
        child.kind = Child::Kind::MarkedContentReference;

        for (size_t i = 0; i < dictionary->getCount(); ++i)
        {
            const PDFInplaceOrMemoryString& key = dictionary->getKey(i);
            const PDFObject& value = dictionary->getValue(i);

            if (key == "Type")
            {
                continue;
            }

            if (key == "MCID")
            {
                const PDFObject& identifier = reader.storage->getObject(value);
                if (!identifier.isInt())
                {
                    return false;
                }
                child.mcid = identifier.getInteger();
                hasIdentifier = true;
                continue;
            }

            PDFObjectReference* reference = nullptr;
            if (key == "Pg")
            {
                reference = &child.page;
            }
            else if (key == "Stm")
            {
                reference = &child.stream;
            }
            else if (key == "StmOwn")
            {
                reference = &child.streamOwner;
            }

            if (!reference || !value.isReference() || !value.getReference().isValid())
            {
                return false;
            }
            *reference = value.getReference();
        }

        return hasIdentifier;
    }

    /// Reads an object reference (Table 358), under the rule of readMarkedContentReference
    static bool readObjectReference(const PDFDictionary* dictionary, Child& child)
    {
        child.kind = Child::Kind::ObjectReference;

        for (size_t i = 0; i < dictionary->getCount(); ++i)
        {
            const PDFInplaceOrMemoryString& key = dictionary->getKey(i);
            const PDFObject& value = dictionary->getValue(i);

            if (key == "Type")
            {
                continue;
            }

            PDFObjectReference* reference = nullptr;
            if (key == "Pg")
            {
                reference = &child.page;
            }
            else if (key == "Obj")
            {
                reference = &child.object;
            }

            if (!reference || !value.isReference() || !value.getReference().isValid())
            {
                return false;
            }
            *reference = value.getReference();
        }

        return child.object.isValid();
    }

    /// \returns false, when the reading was canceled
    static bool readParentTree(Reader& reader, const PDFDictionary* rootDictionary)
    {
        Model& model = *reader.model;
        const PDFObjectStorage* storage = reader.storage;

        // The entries in the order of the tree, the values not dereferenced. A parent tree read
        // in part must never be written back: a walk stopped by a limit makes the model incomplete.
        bool isLimitReached = false;
        const std::vector<std::pair<PDFInteger, PDFObject>> entries = PDFObjectUtils::readNumberTree(storage, rootDictionary->get("ParentTree"), Model::MAXIMUM_NUMBER_TREE_DEPTH, &isLimitReached);

        // The budget of the stored items is shared with the children of the elements: when it is
        // spent, the rest of the parent tree is not read
        const bool isStoredItemLimitReachedBefore = reader.isStoredItemLimitReached;

        for (const auto& entry : entries)
        {
            if (PDFOperationControl::isOperationCanceled(reader.control))
            {
                return false;
            }

            if (reader.isStoredItemLimitReached)
            {
                break;
            }

            const PDFInteger key = entry.first;
            const PDFObject& value = entry.second;

            // A key has one value (7.9.7): the first one in the order of the tree is kept
            if (model.m_parentTree.count(key))
            {
                addIssue(model, PDFTranslationContext::tr("The key %1 is more than once in the parent tree of the structure. Its first value is used.").arg(key));
                continue;
            }

            ParentTreeItem item;
            item.raw = value;

            const PDFObject& object = storage->getObject(value);
            if (object.isArray())
            {
                // A page or a content stream: the array is indexed by the marked content identifier
                // (14.7.5.4), so every item keeps its index, whatever it is
                const PDFArray* array = object.getArray();
                if (!spendStoredItems(reader, qint64(array->getCount())))
                {
                    break;
                }

                item.kind = ParentTreeItem::Kind::MarkedContentArray;
                item.elements.reserve(array->getCount());

                for (size_t i = 0; i < array->getCount(); ++i)
                {
                    const PDFObject& arrayItem = array->getItem(i);
                    ElementId element = -1;

                    if (arrayItem.isReference())
                    {
                        auto it = reader.elementIds.find(arrayItem.getReference());
                        if (it != reader.elementIds.end())
                        {
                            element = it->second;
                        }
                    }

                    if (element < 0 && !storage->getObject(arrayItem).isNull())
                    {
                        model.m_foreignParentTreeItems.emplace(key, PDFInteger(i));
                    }

                    item.elements.push_back(element);
                }
            }
            else if (value.isReference())
            {
                auto it = reader.elementIds.find(value.getReference());
                if (it != reader.elementIds.end())
                {
                    if (!spendStoredItems(reader, 1))
                    {
                        break;
                    }

                    item.kind = ParentTreeItem::Kind::Element;
                    item.elements.push_back(it->second);
                }
            }

            model.m_parentTree.emplace(key, std::move(item));
        }

        if (isLimitReached || (reader.isStoredItemLimitReached && !isStoredItemLimitReachedBefore))
        {
            model.m_isComplete = false;
            addIssue(model, PDFTranslationContext::tr("The parent tree of the structure is nested deeper than %1 levels or too large. The rest of it was not read and the tagged content cannot be changed.").arg(Model::MAXIMUM_NUMBER_TREE_DEPTH));
        }

        const PDFObject& nextKey = storage->getObject(rootDictionary->get("ParentTreeNextKey"));
        model.m_nextParentTreeKey = nextKey.isInt() ? nextKey.getInteger() : 0;
        return true;
    }

    /// Reads /StructParents of a page or of a content stream a child names (Table 359)
    static void readStructuralParentKey(Reader& reader, PDFObjectReference owner)
    {
        if (!owner.isValid() || !reader.readOwners.insert(owner).second)
        {
            return;
        }

        if (const PDFDictionary* dictionary = reader.storage->getDictionaryFromObject(reader.storage->getObject(owner)))
        {
            const PDFObject& key = reader.storage->getObject(dictionary->get("StructParents"));
            if (key.isInt() && key.getInteger() >= 0)
            {
                reader.model->m_structuralParentKeys[owner] = key.getInteger();
            }
        }
    }

    /// The page or the content stream of a marked content child: /Stm of a marked-content
    /// reference, else its /Pg, else /Pg of the element (Tables 355 and 357)
    static PDFObjectReference getContentOwner(const Element& element, const Child& child)
    {
        if (child.stream.isValid())
        {
            return child.stream;
        }

        return child.page.isValid() ? child.page : element.page;
    }

    /// The key of the parent tree of a marked content child, -1 when it is not known
    static PDFInteger getStructuralParentKey(const Model& model, const Element& element, const Child& child)
    {
        auto it = model.m_structuralParentKeys.find(getContentOwner(element, child));
        return it != model.m_structuralParentKeys.end() ? it->second : -1;
    }

    /// Compares the marked content children of the elements with the parent tree.
    /// \returns false, when the reading was canceled
    static bool readContent(Reader& reader)
    {
        Model& model = *reader.model;
        std::map<Model::ContentKey, ElementId> firstElements;

        for (size_t i = 0; i < model.m_elements.size(); ++i)
        {
            if (PDFOperationControl::isOperationCanceled(reader.control))
            {
                return false;
            }

            const Element& element = model.m_elements[i];
            readForeignContent(reader, element);

            for (const Child& child : element.children)
            {
                if (!isContentKind(child) || !isMarkedContentId(child.mcid))
                {
                    continue;
                }

                readStructuralParentKey(reader, getContentOwner(element, child));
                const PDFInteger key = getStructuralParentKey(model, element, child);
                if (key < 0)
                {
                    continue;
                }

                auto itLargest = model.m_largestChildContentId.emplace(key, child.mcid).first;
                itLargest->second = qMax(itLargest->second, child.mcid);

                const Model::ContentKey contentKey(key, child.mcid);
                if (!firstElements.emplace(contentKey, element.id).second)
                {
                    if (model.m_irregularContent.insert(contentKey).second)
                    {
                        addIssue(model, PDFTranslationContext::tr("The marked content %1 of the structure key %2 is a child of a structure element more than once.").arg(child.mcid).arg(key));
                    }
                }
                else if (model.getElementOfMarkedContent(key, child.mcid) != element.id)
                {
                    model.m_irregularContent.insert(contentKey);
                    addIssue(model, PDFTranslationContext::tr("The marked content %1 of the structure key %2 has another structure element in the parent tree than in the structure tree.").arg(child.mcid).arg(key));
                }
            }
        }

        // An item of the parent tree, whose element does not list the content (the element the
        // parent tree names takes also its child, whose page is not known, for the content: the
        // sorted MCIDs of such children of an element are collected, when they are needed first)
        std::map<ElementId, std::vector<PDFInteger>> unknownKeyMcids;
        for (const auto& itemOfKey : model.m_parentTree)
        {
            if (PDFOperationControl::isOperationCanceled(reader.control))
            {
                return false;
            }

            const ParentTreeItem& item = itemOfKey.second;
            if (item.kind != ParentTreeItem::Kind::MarkedContentArray)
            {
                continue;
            }

            for (size_t i = 0; i < item.elements.size(); ++i)
            {
                const ElementId element = item.elements[i];
                if (element < 0)
                {
                    continue;
                }

                const Model::ContentKey contentKey(itemOfKey.first, PDFInteger(i));
                auto it = firstElements.find(contentKey);
                if (it != firstElements.end() && it->second == element)
                {
                    continue;
                }

                auto itUnknown = unknownKeyMcids.find(element);
                if (itUnknown == unknownKeyMcids.end())
                {
                    itUnknown = unknownKeyMcids.emplace(element, getUnknownKeyMcids(model, element)).first;
                }

                if (!std::binary_search(itUnknown->second.cbegin(), itUnknown->second.cend(), PDFInteger(i)))
                {
                    model.m_irregularContent.insert(contentKey);
                }
            }
        }

        return true;
    }

    /// The sorted MCIDs of the marked content children of an element, whose page is not known
    static std::vector<PDFInteger> getUnknownKeyMcids(const Model& model, ElementId id)
    {
        std::vector<PDFInteger> result;
        if (id < 0 || size_t(id) >= model.m_elements.size())
        {
            return result;
        }

        const Element& element = model.m_elements[size_t(id)];
        for (const Child& child : element.children)
        {
            if (isContentKind(child) && isMarkedContentId(child.mcid) && getStructuralParentKey(model, element, child) < 0)
            {
                result.push_back(child.mcid);
            }
        }

        std::sort(result.begin(), result.end());
        return result;
    }

    /// A reference entry, which may be missing (\p reference stays as it is).
    /// \returns false for a value, which is no valid reference
    static bool readOptionalReference(const PDFObject& value, PDFObjectReference& reference)
    {
        if (value.isNull())
        {
            return true;
        }

        if (!value.isReference() || !value.getReference().isValid())
        {
            return false;
        }

        reference = value.getReference();
        return true;
    }

    /// The marked content a marked-content reference names (Table 357): an integer /MCID and the
    /// page or the stream of the references /Stm, /Pg, else \p defaultPage; other keys do not
    /// matter. \returns false, when it cannot be told
    static bool getContentOfReference(const PDFObjectStorage* storage, const PDFDictionary* dictionary, PDFObjectReference defaultPage, PDFObjectReference& owner, PDFInteger& mcid)
    {
        const PDFObject& identifier = storage->getObject(dictionary->get("MCID"));
        if (!identifier.isInt())
        {
            return false;
        }

        PDFObjectReference page = defaultPage;
        PDFObjectReference stream;
        if (!readOptionalReference(dictionary->get("Pg"), page) || !readOptionalReference(dictionary->get("Stm"), stream))
        {
            return false;
        }

        owner = stream.isValid() ? stream : page;
        mcid = identifier.getInteger();
        return owner.isValid();
    }

    /// The marked content a foreign child names exactly: a marked-content reference (also with
    /// other keys than those of Table 357), or a direct structure element dictionary, whose /K is
    /// one integer or one marked-content reference (alone or in an array of one item), on its own
    /// /Pg (no inheritance, as for the elements of the model).
    /// \returns false for anything else: such an item is not interpreted and stays as it is
    static bool getForeignContent(const Reader& reader, const Element& element, const PDFObject& item, PDFObjectReference& owner, PDFInteger& mcid, bool& isElement)
    {
        const PDFObjectStorage* storage = reader.storage;
        const PDFObject& object = storage->getObject(item);
        if (!object.isDictionary())
        {
            return false;
        }

        const PDFDictionary* dictionary = object.getDictionary();
        const PDFObject& type = storage->getObject(dictionary->get("Type"));
        if (type.isName() && type.getString() == "MCR")
        {
            isElement = false;
            return getContentOfReference(storage, dictionary, element.page, owner, mcid);
        }

        if (item.isReference() || !(type.isNull() || (type.isName() && type.getString() == "StructElem")))
        {
            return false;
        }

        const PDFObject& pageValue = dictionary->get("Pg");
        const PDFObjectReference page = pageValue.isReference() ? pageValue.getReference() : PDFObjectReference();

        const PDFObject* kids = &storage->getObject(dictionary->get("K"));
        if (kids->isArray())
        {
            if (kids->getArray()->getCount() != 1)
            {
                return false;
            }
            kids = &storage->getObject(kids->getArray()->getItem(0));
        }

        isElement = true;
        if (kids->isInt())
        {
            owner = page;
            mcid = kids->getInteger();
            return owner.isValid();
        }

        if (kids->isDictionary())
        {
            const PDFObject& kidType = storage->getObject(kids->getDictionary()->get("Type"));
            return kidType.isName() && kidType.getString() == "MCR" && getContentOfReference(storage, kids->getDictionary(), page, owner, mcid);
        }

        return false;
    }

    /// Finds the marked content the foreign children of an element name exactly: such content is
    /// irregular (its deletion removes them, it cannot be split)
    static void readForeignContent(Reader& reader, const Element& element)
    {
        Model& model = *reader.model;
        auto it = model.m_foreignChildren.find(element.id);
        if (it == model.m_foreignChildren.end())
        {
            return;
        }

        for (Model::ForeignChild& foreignChild : it->second)
        {
            PDFObjectReference owner;
            PDFInteger mcid = -1;
            bool isElement = false;
            if (!getForeignContent(reader, element, foreignChild.object, owner, mcid, isElement) || !isMarkedContentId(mcid))
            {
                continue;
            }

            readStructuralParentKey(reader, owner);
            auto itKey = model.m_structuralParentKeys.find(owner);
            if (itKey == model.m_structuralParentKeys.end())
            {
                continue;
            }

            foreignChild.key = itKey->second;
            foreignChild.mcid = mcid;
            foreignChild.isElement = isElement;
            model.m_irregularContent.insert(Model::ContentKey(itKey->second, mcid));
        }
    }

    // -------------------------------------------------------------------------------------------
    //  Consistency
    // -------------------------------------------------------------------------------------------

    /// The array of a page or of a content stream in the parent tree, nullptr when the key has none
    static const ParentTreeItem* getContentArray(const Model& model, PDFInteger key)
    {
        if (key < 0)
        {
            return nullptr;
        }

        auto it = model.m_parentTree.find(key);
        if (it == model.m_parentTree.end() || it->second.kind != ParentTreeItem::Kind::MarkedContentArray)
        {
            return nullptr;
        }

        return &it->second;
    }

    /// The same of a model being changed
    static ParentTreeItem* getContentArray(Model& model, PDFInteger key)
    {
        return const_cast<ParentTreeItem*>(getContentArray(const_cast<const Model&>(model), key));
    }

    static Change createChange(const Model& model, Change::Action action, PDFInteger key, PDFInteger mcid)
    {
        Change change;
        change.action = action;
        change.structuralParentKey = key;
        change.mcid = mcid;
        change.element = model.getElementOfMarkedContent(key, mcid);
        return change;
    }

    static Change createRefusal(const Model& model, PDFInteger key, PDFInteger mcid, const QString& text)
    {
        Change change = createChange(model, Change::Action::Refused, key, mcid);
        change.text = text;
        return change;
    }

    static QString getIncompleteText()
    {
        return PDFTranslationContext::tr("The structure of the document was not read whole, so the tagged content cannot be changed.");
    }

    /// The last content of a sequence is gone
    static Change createRemoval(const Model& model, PDFInteger key, PDFInteger mcid)
    {
        if (!model.m_isComplete)
        {
            return createRefusal(model, key, mcid, getIncompleteText());
        }

        return createChange(model, Change::Action::RemoveSequence, key, mcid);
    }

    /// A part of a sequence gets a new identifier of the same element
    static Change createSplit(const Model& model, PDFInteger key, PDFInteger mcid, PDFInteger largestUsedInContent)
    {
        if (!model.m_isComplete)
        {
            return createRefusal(model, key, mcid, getIncompleteText());
        }

        // The rest gets a new identifier of the one element, which lists the sequence, as its
        // child right behind the child of the sequence. A sequence, which the parent tree does not
        // tie to that one element, cannot be tagged anew (zadani_overeni.md 6.2): no element
        // would list the rest, or the parent tree would name an element without such a child.
        if (model.m_irregularContent.count(Model::ContentKey(key, mcid)) || model.m_sharedKeys.count(key))
        {
            return createRefusal(model, key, mcid, PDFTranslationContext::tr("The structure of the document does not list this tagged content consistently, so a part of it cannot be tagged separately."));
        }

        const PDFInteger newMcid = model.allocateMarkedContentId(key, qMax(largestUsedInContent, mcid));
        if (newMcid < 0)
        {
            return createRefusal(model, key, mcid, PDFTranslationContext::tr("The page has no free marked content identifier for a part of the tagged content."));
        }

        Change change = createChange(model, Change::Action::SplitSequence, key, mcid);
        change.newMcid = newMcid;
        return change;
    }

    /// The child is the marked content \p mcid of the key. A child, whose page is not known, is
    /// taken for it only in the element the parent tree names (\p isUnknownKeyAccepted).
    static bool isContentChild(const Model& model, const Element& element, const Child& child, PDFInteger key, PDFInteger mcid, bool isUnknownKeyAccepted)
    {
        if (!isContentKind(child) || child.mcid != mcid)
        {
            return false;
        }

        const PDFInteger childKey = getStructuralParentKey(model, element, child);
        return childKey == key || (isUnknownKeyAccepted && childKey < 0);
    }

    static void removeChild(Model& model, Element& element, size_t index)
    {
        element.children.erase(element.children.begin() + index);

        auto it = model.m_foreignChildren.find(element.id);
        if (it != model.m_foreignChildren.end())
        {
            for (Model::ForeignChild& foreignChild : it->second)
            {
                if (foreignChild.position > index)
                {
                    --foreignChild.position;
                }
            }
        }

        element.isModified = true;
        model.m_isModified = true;
    }

    /// Inserts a child in front of the child \p index (and of the foreign children there)
    static void insertChild(Model& model, Element& element, size_t index, const Child& child)
    {
        element.children.insert(element.children.begin() + index, child);

        auto it = model.m_foreignChildren.find(element.id);
        if (it != model.m_foreignChildren.end())
        {
            for (Model::ForeignChild& foreignChild : it->second)
            {
                if (foreignChild.position >= index)
                {
                    ++foreignChild.position;
                }
            }
        }

        element.isModified = true;
        model.m_isModified = true;
    }

    /// The children of the removed sequences, which one element loses
    struct ElementRemoval
    {
        std::set<Model::ContentKey> contents;   ///< (key, MCID): a child of the key
        std::set<PDFInteger> unknownKeyMcids;   ///< MCID: also a child, whose page is not known
    };

    /// The children the RemoveSequence changes of a command remove, collected first and removed in
    /// one pass over the children of each element (Clear Page gives a change for each sequence
    /// of a page: a pass for each change would cost their product). The result is the same as of
    /// the changes one at a time: a child is removed, when any of them names it, and a foreign
    /// child keeps its place among the children that stay.
    /// A content item of a known page: (the page object, MCID)
    using PageContent = std::pair<PDFObjectReference, PDFInteger>;

    struct RemovalBatch
    {
        std::map<ElementId, ElementRemoval> elements;   ///< The element the parent tree names
        std::set<Model::ContentKey> irregularContents;  ///< Removed from every element, which lists it
        std::set<PageContent> pageContents;             ///< A key more pages carry: removed from every element, which lists it as a child of that page
    };

    /// The child is a content item of the content stream of the page of \p pageContents, with its MCID: its owner
    /// (getContentOwner) is the page. A marked-content reference with /Stm names a sequence of that stream (a form,
    /// an appearance stream), never of the page, with or without its /Pg (Table 357, Stm: "If this entry is absent,
    /// the marked-content sequence shall be contained in the content stream of the page identified by Pg").
    static bool isPageContentChild(const Element& element, const Child& child, const std::set<PageContent>& pageContents)
    {
        if (pageContents.empty())
        {
            return false;
        }

        const PDFObjectReference owner = getContentOwner(element, child);
        return owner.isValid() && pageContents.count(PageContent(owner, child.mcid));
    }

    /// The child is named by a removal of the batch
    static bool isRemovedChild(const Model& model, const Element& element, const Child& child, const ElementRemoval* removal, const std::set<Model::ContentKey>& irregularContents, const std::set<PageContent>& pageContents)
    {
        if (!isContentKind(child))
        {
            return false;
        }

        if (isPageContentChild(element, child, pageContents))
        {
            return true;
        }

        const PDFInteger childKey = getStructuralParentKey(model, element, child);
        if (childKey < 0)
        {
            // A child, whose page is not known, is taken for the content only in the element the
            // parent tree names
            return removal && removal->unknownKeyMcids.count(child.mcid);
        }

        const Model::ContentKey contentKey(childKey, child.mcid);
        return (removal && removal->contents.count(contentKey)) || irregularContents.count(contentKey);
    }

    /// Removes the children of an element, which the batch names, in one pass
    static void removeContentChildren(Model& model, Element& element, const ElementRemoval* removal, const std::set<Model::ContentKey>& irregularContents, const std::set<PageContent>& pageContents)
    {
        auto itForeign = model.m_foreignChildren.find(element.id);
        const bool hasForeignChildren = itForeign != model.m_foreignChildren.end() && !itForeign->second.empty();

        // removedInFront[i] = the removed children of the indices below i (a foreign child at the
        // position i moves in front by them)
        std::vector<size_t> removedInFront;
        if (hasForeignChildren)
        {
            removedInFront.reserve(element.children.size() + 1);
        }

        const size_t count = element.children.size();
        size_t removedCount = 0;
        size_t keptCount = 0;
        for (size_t i = 0; i < count; ++i)
        {
            if (hasForeignChildren)
            {
                removedInFront.push_back(removedCount);
            }

            if (isRemovedChild(model, element, element.children[i], removal, irregularContents, pageContents))
            {
                ++removedCount;
                continue;
            }

            if (keptCount != i)
            {
                element.children[keptCount] = std::move(element.children[i]);
            }
            ++keptCount;
        }

        if (removedCount == 0)
        {
            return;
        }

        element.children.resize(keptCount);
        if (hasForeignChildren)
        {
            removedInFront.push_back(removedCount);
            for (Model::ForeignChild& foreignChild : itForeign->second)
            {
                foreignChild.position -= removedInFront[qMin(foreignChild.position, count)];
            }
        }

        element.isModified = true;
        model.m_isModified = true;
    }

    /// Removes the foreign children of an element, which name exactly a removed content (such
    /// content is irregular, readForeignContent): a marked-content reference is removed, a direct
    /// structure element loses its /K and stays with its other entries
    static void removeForeignContent(Model& model, Element& element, const std::set<Model::ContentKey>& irregularContents)
    {
        auto it = model.m_foreignChildren.find(element.id);
        if (it == model.m_foreignChildren.end())
        {
            return;
        }

        std::vector<Model::ForeignChild>& foreignChildren = it->second;
        bool isChanged = false;
        size_t keptCount = 0;
        for (size_t i = 0; i < foreignChildren.size(); ++i)
        {
            Model::ForeignChild& foreignChild = foreignChildren[i];
            if (foreignChild.key >= 0 && irregularContents.count(Model::ContentKey(foreignChild.key, foreignChild.mcid)))
            {
                isChanged = true;
                if (!foreignChild.isElement)
                {
                    continue;
                }

                // A direct dictionary (getForeignContent): its entries without /K
                PDFDictionaryBuilder entries;
                const PDFDictionary* dictionary = foreignChild.object.getDictionary();
                for (size_t j = 0; j < dictionary->getCount(); ++j)
                {
                    if (!(dictionary->getKey(j) == "K"))
                    {
                        entries.addEntry(dictionary->getKey(j), dictionary->getValue(j));
                    }
                }
                foreignChild.object = PDFObject::createDictionary(std::move(entries));
                foreignChild.key = -1;
                foreignChild.mcid = -1;
                foreignChild.isElement = false;
            }

            if (keptCount != i)
            {
                foreignChildren[keptCount] = std::move(foreignChild);
            }
            ++keptCount;
        }

        if (isChanged)
        {
            foreignChildren.resize(keptCount);
            element.isModified = true;
            model.m_isModified = true;
        }
    }

    /// Removes the children the batch collected and empties it
    static void applyRemovals(Model& model, RemovalBatch& batch)
    {
        if (batch.irregularContents.empty() && batch.pageContents.empty())
        {
            for (const auto& elementRemoval : batch.elements)
            {
                removeContentChildren(model, model.m_elements[size_t(elementRemoval.first)], &elementRemoval.second, batch.irregularContents, batch.pageContents);
            }
        }
        else
        {
            // Every element may list an irregular content or a content of a page with a shared key: one pass over
            // all of them
            for (Element& element : model.m_elements)
            {
                auto it = batch.elements.find(element.id);
                removeContentChildren(model, element, it != batch.elements.end() ? &it->second : nullptr, batch.irregularContents, batch.pageContents);
                removeForeignContent(model, element, batch.irregularContents);
            }
        }

        batch.elements.clear();
        batch.irregularContents.clear();
        batch.pageContents.clear();
    }

    /// Row "the last content of a sequence is deleted" of the table of zadani_jadro.md 4.12: the
    /// child of the element is removed and ParentTree[key][mcid] is null; the array keeps its
    /// length (the identifier stays used: nothing gets it again, an undone deletion gets it back).
    /// The parent tree is changed at once, the children are collected in \p batch (applyRemovals).
    static void removeSequence(Model& model, const Change& change, RemovalBatch& batch)
    {
        const PDFInteger key = change.structuralParentKey;
        const PDFInteger mcid = change.mcid;
        if (!model.m_isComplete || key < 0 || !isMarkedContentId(mcid))
        {
            return;
        }

        // Stage E5: a key more pages carry - the parent tree cannot tell, whose content its array lists, so
        // ParentTree[key] is not changed. The content items, whose page is known to be the page of the sequence (an
        // integer child of an element with /Pg of the page, a marked-content reference with /Pg of the page and without
        // /Stm), go; an item of another page, of a form or an appearance stream (/Stm) or of no known page stays (an
        // edit on one page never changes an item of another content stream).
        if (model.m_sharedKeys.count(key))
        {
            if (change.page.isValid())
            {
                batch.pageContents.insert(PageContent(change.page, mcid));
            }
            return;
        }

        const Model::ContentKey contentKey(key, mcid);
        ParentTreeItem* item = getContentArray(model, key);
        if (item && size_t(mcid) < item->elements.size())
        {
            const ElementId element = item->elements[size_t(mcid)];
            const bool isForeign = model.m_foreignParentTreeItems.erase(contentKey) > 0;
            if (element >= 0 || isForeign)
            {
                item->elements[size_t(mcid)] = -1;
                item->isModified = true;
                model.m_isModified = true;
            }

            if (element >= 0 && size_t(element) < model.m_elements.size())
            {
                ElementRemoval& removal = batch.elements[element];
                removal.contents.insert(contentKey);
                removal.unknownKeyMcids.insert(mcid);
            }
        }

        // The children do not agree with the parent tree: every element, which lists the content
        if (model.m_irregularContent.erase(contentKey) > 0)
        {
            batch.irregularContents.insert(contentKey);
        }
    }

    /// Rows "a node in the middle leaves its sequence" and "an order command moves a node of a
    /// sequence": the new identifier belongs to the element of the sequence, its child goes right
    /// behind the child of the sequence. A change, which does not fit the model (the identifier
    /// is not free, the sequence has no element, the element does not list it, the sequence is
    /// irregular: createSplit refuses it), changes nothing.
    static void splitSequence(Model& model, const Change& change)
    {
        const PDFInteger key = change.structuralParentKey;
        const PDFInteger mcid = change.mcid;
        const PDFInteger newMcid = change.newMcid;
        if (!model.m_isComplete || key < 0 || !isMarkedContentId(mcid) || !isMarkedContentId(newMcid) || mcid == newMcid ||
            model.m_irregularContent.count(Model::ContentKey(key, mcid)) || model.m_sharedKeys.count(key))
        {
            return;
        }

        ParentTreeItem* item = getContentArray(model, key);
        if (!item || size_t(mcid) >= item->elements.size())
        {
            return;
        }

        const ElementId elementId = item->elements[size_t(mcid)];
        if (elementId < 0 || size_t(elementId) >= model.m_elements.size())
        {
            return;
        }

        // The child of the sequence, before anything changes: the parent tree never names an
        // element for a new identifier, which the element does not list
        Element& element = model.m_elements[size_t(elementId)];
        auto itChild = std::find_if(element.children.cbegin(), element.children.cend(), [&](const Child& child) { return isContentChild(model, element, child, key, mcid, true); });
        if (itChild == element.children.cend())
        {
            return;
        }
        const size_t childIndex = size_t(itChild - element.children.cbegin());

        auto itLargest = model.m_largestChildContentId.find(key);
        if (itLargest != model.m_largestChildContentId.end() && itLargest->second >= newMcid)
        {
            return;
        }

        const PDFInteger size = PDFInteger(item->elements.size());
        if (newMcid < size)
        {
            if (item->elements[size_t(newMcid)] >= 0 || model.m_foreignParentTreeItems.count(Model::ContentKey(key, newMcid)))
            {
                return;
            }
        }
        else
        {
            if (newMcid - size > MAXIMUM_MARKED_CONTENT_GAP)
            {
                return;
            }
            item->elements.resize(size_t(newMcid) + 1, ElementId(-1));
        }

        item->elements[size_t(newMcid)] = elementId;
        item->isModified = true;
        model.m_isModified = true;

        Child child = element.children[childIndex];
        child.mcid = newMcid;
        insertChild(model, element, childIndex + 1, child);
        model.m_largestChildContentId[key] = newMcid;
    }

    // -------------------------------------------------------------------------------------------
    //  Comparison and differences (zadani_jadro.md 4.5: an undo step keeps the difference)
    // -------------------------------------------------------------------------------------------

    using Difference = PDFContentStructureDifference;
    using ForeignChildren = std::vector<Model::ForeignChild>;

    static bool isEqualChild(const Child& first, const Child& second)
    {
        return first.kind == second.kind && first.element == second.element && first.mcid == second.mcid && first.page == second.page &&
               first.stream == second.stream && first.streamOwner == second.streamOwner && first.object == second.object;
    }

    static bool isEqualElement(const Element& first, const Element& second)
    {
        return first.id == second.id && first.parent == second.parent && first.reference == second.reference && first.type == second.type &&
               first.standardType == second.standardType && first.title == second.title && first.alternateText == second.alternateText &&
               first.actualText == second.actualText && first.expandedText == second.expandedText && first.language == second.language &&
               first.elementId == second.elementId && first.page == second.page && first.isModified == second.isModified &&
               first.isRemoved == second.isRemoved && first.hasNewNamespace == second.hasNewNamespace &&
               std::equal(first.children.cbegin(), first.children.cend(), second.children.cbegin(), second.children.cend(), &PDFContentStructureModelHelper::isEqualChild) &&
               first.otherEntries == second.otherEntries;
    }

    static bool isEqualForeignChild(const Model::ForeignChild& first, const Model::ForeignChild& second)
    {
        return first.position == second.position && first.key == second.key && first.mcid == second.mcid && first.isElement == second.isElement &&
               first.object == second.object;
    }

    /// The foreign children of an element, nullptr for none
    static const ForeignChildren* getForeignChildren(const Model& model, ElementId id)
    {
        auto it = model.m_foreignChildren.find(id);
        return it != model.m_foreignChildren.end() ? &it->second : nullptr;
    }

    /// No foreign children and an empty list of them are the same
    static bool isEqualForeignChildren(const ForeignChildren* first, const ForeignChildren* second)
    {
        static const ForeignChildren none;
        const ForeignChildren& firstChildren = first ? *first : none;
        const ForeignChildren& secondChildren = second ? *second : none;
        return std::equal(firstChildren.cbegin(), firstChildren.cend(), secondChildren.cbegin(), secondChildren.cend(), &PDFContentStructureModelHelper::isEqualForeignChild);
    }

    static bool isEqualParentTreeItem(const ParentTreeItem& first, const ParentTreeItem& second)
    {
        return first.kind == second.kind && first.isModified == second.isModified && first.elements == second.elements && first.raw == second.raw;
    }

    static Difference::ElementState getElementState(const Model& model, ElementId id)
    {
        Difference::ElementState state;
        if (size_t(id) < model.m_elements.size())
        {
            state.element = model.m_elements[size_t(id)];
        }
        if (const ForeignChildren* foreignChildren = getForeignChildren(model, id))
        {
            state.foreignChildren = *foreignChildren;
        }
        return state;
    }

    /// The items of \p first, which are not in \p second
    static std::set<Model::ContentKey> getSetDifference(const std::set<Model::ContentKey>& first, const std::set<Model::ContentKey>& second)
    {
        std::set<Model::ContentKey> result;
        std::set_difference(first.cbegin(), first.cend(), second.cbegin(), second.cend(), std::inserter(result, result.end()));
        return result;
    }

    /// The items of \p contents, which are in \p set
    static std::set<Model::ContentKey> getIntersection(const std::set<Model::ContentKey>& contents, const std::set<Model::ContentKey>& set)
    {
        std::set<Model::ContentKey> result;
        std::set_intersection(contents.cbegin(), contents.cend(), set.cbegin(), set.cend(), std::inserter(result, result.end()));
        return result;
    }

    /// The parts, in which the two models differ, as they are in each of them. One pass over the
    /// model (applied copies the whole model anyway); the difference holds only what differs.
    static void computeDifference(const Model& before, const Model& after, Difference& difference)
    {
        difference = Difference();

        // Elements with their foreign children (the keys of the foreign children are elements)
        const size_t elementCount = qMax(before.m_elements.size(), after.m_elements.size());
        for (size_t i = 0; i < elementCount; ++i)
        {
            const ElementId id = ElementId(i);
            const bool isElementEqual = i < before.m_elements.size() && i < after.m_elements.size() && isEqualElement(before.m_elements[i], after.m_elements[i]);
            if (!isElementEqual || !isEqualForeignChildren(getForeignChildren(before, id), getForeignChildren(after, id)))
            {
                difference.m_before.elements.emplace(id, getElementState(before, id));
                difference.m_after.elements.emplace(id, getElementState(after, id));
            }
        }

        // Items of the parent tree
        for (const auto& item : before.m_parentTree)
        {
            auto it = after.m_parentTree.find(item.first);
            if (it == after.m_parentTree.end() || !isEqualParentTreeItem(item.second, it->second))
            {
                difference.m_before.parentTree.emplace(item.first, item.second);
                difference.m_after.parentTree.emplace(item.first, it != after.m_parentTree.end() ? std::optional<ParentTreeItem>(it->second) : std::nullopt);
            }
        }
        for (const auto& item : after.m_parentTree)
        {
            if (!before.m_parentTree.count(item.first))
            {
                difference.m_before.parentTree.emplace(item.first, std::nullopt);
                difference.m_after.parentTree.emplace(item.first, item.second);
            }
        }

        // The marked contents, whose membership in a private set differs; each state keeps, which
        // of them are in its sets
        for (const std::set<Model::ContentKey>& contents : { getSetDifference(before.m_foreignParentTreeItems, after.m_foreignParentTreeItems),
                                                             getSetDifference(after.m_foreignParentTreeItems, before.m_foreignParentTreeItems),
                                                             getSetDifference(before.m_irregularContent, after.m_irregularContent),
                                                             getSetDifference(after.m_irregularContent, before.m_irregularContent) })
        {
            difference.m_touchedContents.insert(contents.cbegin(), contents.cend());
        }
        difference.m_before.foreignParentTreeItems = getIntersection(difference.m_touchedContents, before.m_foreignParentTreeItems);
        difference.m_after.foreignParentTreeItems = getIntersection(difference.m_touchedContents, after.m_foreignParentTreeItems);
        difference.m_before.irregularContent = getIntersection(difference.m_touchedContents, before.m_irregularContent);
        difference.m_after.irregularContent = getIntersection(difference.m_touchedContents, after.m_irregularContent);

        // The largest identifiers the children name
        for (const auto& largest : before.m_largestChildContentId)
        {
            auto it = after.m_largestChildContentId.find(largest.first);
            if (it == after.m_largestChildContentId.end() || it->second != largest.second)
            {
                difference.m_before.largestChildContentId.emplace(largest.first, largest.second);
                difference.m_after.largestChildContentId.emplace(largest.first, it != after.m_largestChildContentId.end() ? std::optional<PDFInteger>(it->second) : std::nullopt);
            }
        }
        for (const auto& largest : after.m_largestChildContentId)
        {
            if (!before.m_largestChildContentId.count(largest.first))
            {
                difference.m_before.largestChildContentId.emplace(largest.first, std::nullopt);
                difference.m_after.largestChildContentId.emplace(largest.first, largest.second);
            }
        }

        // The keys of the pages (stage E5: AttachContent, AssignKey)
        computeKeyDifference(before.m_structuralParentKeys, after.m_structuralParentKeys, difference.m_before.structuralParentKeys, difference.m_after.structuralParentKeys);
        computeKeyDifference(before.m_assignedKeys, after.m_assignedKeys, difference.m_before.assignedKeys, difference.m_after.assignedKeys);

        difference.m_before.elementCount = before.m_elements.size();
        difference.m_after.elementCount = after.m_elements.size();
        difference.m_before.nextParentTreeKey = before.m_nextParentTreeKey;
        difference.m_after.nextParentTreeKey = after.m_nextParentTreeKey;
        difference.m_before.isModified = before.m_isModified;
        difference.m_after.isModified = after.m_isModified;
        difference.m_before.isEdited = before.m_isEdited;
        difference.m_after.isEdited = after.m_isEdited;
    }

    using PageKeys = std::map<PDFObjectReference, PDFInteger>;
    using PageKeyStates = std::map<PDFObjectReference, std::optional<PDFInteger>>;

    /// The entries of two maps page -> key, which differ, as they are in each of them
    static void computeKeyDifference(const PageKeys& before, const PageKeys& after, PageKeyStates& beforeState, PageKeyStates& afterState)
    {
        for (const auto& item : before)
        {
            auto it = after.find(item.first);
            if (it == after.end() || it->second != item.second)
            {
                beforeState.emplace(item.first, item.second);
                afterState.emplace(item.first, it != after.end() ? std::optional<PDFInteger>(it->second) : std::nullopt);
            }
        }
        for (const auto& item : after)
        {
            if (!before.count(item.first))
            {
                beforeState.emplace(item.first, std::nullopt);
                afterState.emplace(item.first, item.second);
            }
        }
    }

    static void applyKeyState(PageKeys& keys, const PageKeyStates& state)
    {
        for (const auto& item : state)
        {
            if (item.second)
            {
                keys[item.first] = *item.second;
            }
            else
            {
                keys.erase(item.first);
            }
        }
    }

    /// Puts the touched parts of \p state into the model
    static void applyState(Model& model, const Difference::State& state, const std::set<Model::ContentKey>& touchedContents)
    {
        applyKeyState(model.m_structuralParentKeys, state.structuralParentKeys);
        applyKeyState(model.m_assignedKeys, state.assignedKeys);

        model.m_elements.resize(state.elementCount);
        for (const auto& elementState : state.elements)
        {
            const ElementId id = elementState.first;
            if (elementState.second.element && size_t(id) < model.m_elements.size())
            {
                model.m_elements[size_t(id)] = *elementState.second.element;
            }

            if (elementState.second.foreignChildren)
            {
                model.m_foreignChildren[id] = *elementState.second.foreignChildren;
            }
            else
            {
                model.m_foreignChildren.erase(id);
            }
        }

        for (const auto& item : state.parentTree)
        {
            if (item.second)
            {
                model.m_parentTree[item.first] = *item.second;
            }
            else
            {
                model.m_parentTree.erase(item.first);
            }
        }

        for (const Model::ContentKey& contentKey : touchedContents)
        {
            model.m_foreignParentTreeItems.erase(contentKey);
            model.m_irregularContent.erase(contentKey);
        }
        model.m_foreignParentTreeItems.insert(state.foreignParentTreeItems.cbegin(), state.foreignParentTreeItems.cend());
        model.m_irregularContent.insert(state.irregularContent.cbegin(), state.irregularContent.cend());

        for (const auto& largest : state.largestChildContentId)
        {
            if (largest.second)
            {
                model.m_largestChildContentId[largest.first] = *largest.second;
            }
            else
            {
                model.m_largestChildContentId.erase(largest.first);
            }
        }

        model.m_nextParentTreeKey = state.nextParentTreeKey;
        model.m_isModified = state.isModified;
        model.m_isEdited = state.isEdited;
    }

    /// Order of the children for a comparison as multisets (every field)
    static bool isChildLess(const Child& first, const Child& second)
    {
        return std::tie(first.kind, first.element, first.mcid, first.page, first.stream, first.streamOwner, first.object) <
               std::tie(second.kind, second.element, second.mcid, second.page, second.stream, second.streamOwner, second.object);
    }

    /// The keys of the contents, whose children of the element differ between the two states
    /// (a child removed or added; a foreign child, which named a content of the key, removed or
    /// changed). \returns false, when a change cannot be given a key: a child, which is no
    /// marked content or whose page is not known, a changed entry of the element (a change of
    /// the structure itself, stage E5), an element, which exists in one state only.
    static bool getChangedKeys(const Model& model, const Difference::ElementState& before, const Difference::ElementState& after, std::set<PDFInteger>& keys)
    {
        if (!before.element || !after.element)
        {
            return false;
        }

        const Element& first = *before.element;
        const Element& second = *after.element;
        if (first.id != second.id || first.parent != second.parent || first.reference != second.reference || first.type != second.type ||
            first.standardType != second.standardType || first.title != second.title || first.alternateText != second.alternateText ||
            first.actualText != second.actualText || first.expandedText != second.expandedText || first.language != second.language ||
            first.elementId != second.elementId || first.page != second.page || first.otherEntries != second.otherEntries ||
            first.isRemoved != second.isRemoved)
        {
            return false;
        }

        std::vector<Child> firstChildren = first.children;
        std::vector<Child> secondChildren = second.children;
        std::sort(firstChildren.begin(), firstChildren.end(), &PDFContentStructureModelHelper::isChildLess);
        std::sort(secondChildren.begin(), secondChildren.end(), &PDFContentStructureModelHelper::isChildLess);
        std::vector<Child> changedChildren;
        std::set_symmetric_difference(firstChildren.cbegin(), firstChildren.cend(), secondChildren.cbegin(), secondChildren.cend(),
                                      std::back_inserter(changedChildren), &PDFContentStructureModelHelper::isChildLess);

        bool isKnown = true;
        for (const Child& child : changedChildren)
        {
            const PDFInteger key = isContentKind(child) ? getStructuralParentKey(model, first, child) : -1;
            if (key < 0)
            {
                isKnown = false;
                continue;
            }
            keys.insert(key);
        }

        // The foreign children, which named a content exactly (the only ones a change touches):
        // the keys of those, which are not in the second state as they were
        static const ForeignChildren none;
        const ForeignChildren& firstForeign = before.foreignChildren ? *before.foreignChildren : none;
        const ForeignChildren& secondForeign = after.foreignChildren ? *after.foreignChildren : none;
        std::multiset<std::pair<PDFInteger, PDFInteger>> firstContents;
        std::multiset<std::pair<PDFInteger, PDFInteger>> secondContents;
        for (const Model::ForeignChild& foreignChild : firstForeign)
        {
            firstContents.emplace(foreignChild.key, foreignChild.mcid);
        }
        for (const Model::ForeignChild& foreignChild : secondForeign)
        {
            secondContents.emplace(foreignChild.key, foreignChild.mcid);
        }
        std::vector<std::pair<PDFInteger, PDFInteger>> changedContents;
        std::set_symmetric_difference(firstContents.cbegin(), firstContents.cend(), secondContents.cbegin(), secondContents.cend(), std::back_inserter(changedContents));
        for (const auto& content : changedContents)
        {
            if (content.first >= 0)
            {
                keys.insert(content.first);
            }
        }

        return isKnown;
    }

    static QString getNotSeparableText()
    {
        return PDFTranslationContext::tr("A structure element lists tagged content of this page and of another page, and the changes of both are in it: the tags of the page cannot be left out alone. Undo the changes of the tags of the page instead.");
    }

    static QString getForeignChildrenText()
    {
        return PDFTranslationContext::tr("A structure element lists tagged content of this page and of another page together with items the editor does not read, and the changes of both are in it: the tags of the page cannot be left out alone. Undo the changes of the tags of the page instead.");
    }

    static QString getAmbiguousPlaceText()
    {
        return PDFTranslationContext::tr("A structure element lists tagged content of this page between tagged content of another page, which was split and partly deleted there: the place of the tags of this page among the parts is not known, so they cannot be left out alone. Undo the changes of the tags of the page instead.");
    }

    /// The child without its marked content identifier: a part made by a split is a copy of its
    /// original with another identifier (splitSequence), so the two are equal in it
    static Child getChildWithoutIdentifier(Child child)
    {
        child.mcid = -1;
        return child;
    }

    /// One segment of separateChildren: the children between two children, which both elements
    /// have (or an end). \p removed are the indices of the original children of the segment,
    /// which the current element does not have, \p inserted the indices of the current children
    /// of the segment, which the original does not have (the parts made by splits). The removed
    /// children of the keys come back at their places, the inserted children of the other keys
    /// stay. An inserted child is right behind its original (or behind another part of it) when
    /// it is made: its original is \p previousKept or one of \p removed with the same key, page
    /// and stream. A restored child goes in front of it, when it is in front of its original.
    /// \returns false, when the original of an inserted child is not known, or when restored
    ///          children lie between two children, which can be its original
    static bool appendSegment(const Model& model,
                              const Element& element,
                              const std::vector<Child>& original,
                              const std::vector<Child>& current,
                              std::optional<size_t> previousKept,
                              const std::vector<size_t>& removed,
                              const std::vector<size_t>& inserted,
                              const std::set<PDFInteger>& keys,
                              std::vector<Child>& children,
                              QString* errorText)
    {
        // Indices of the original children, which come back, ascending
        std::vector<size_t> restored;
        for (const size_t index : removed)
        {
            const PDFInteger key = getStructuralParentKey(model, element, original[index]);
            if (key < 0)
            {
                *errorText = getNotSeparableText();
                return false;
            }
            if (keys.count(key))
            {
                restored.push_back(index);
            }
        }

        // Indices of the current children, which stay
        std::vector<size_t> written;
        for (const size_t index : inserted)
        {
            const PDFInteger key = getStructuralParentKey(model, element, current[index]);
            if (key < 0)
            {
                *errorText = getNotSeparableText();
                return false;
            }
            if (!keys.count(key))
            {
                written.push_back(index);
            }
        }

        if (!restored.empty() && !written.empty())
        {
            // The places, where the original of a part can be: the first and the last original
            // child of the segment (with the kept one in front of it) equal to the part without
            // the identifier. One map per segment: the cost is linear in its children.
            std::map<Child, std::pair<size_t, size_t>, bool (*)(const Child&, const Child&)> places(&PDFContentStructureModelHelper::isChildLess);
            if (previousKept)
            {
                places.emplace(getChildWithoutIdentifier(original[*previousKept]), std::make_pair(*previousKept, *previousKept));
            }
            for (const size_t index : removed)
            {
                auto it = places.emplace(getChildWithoutIdentifier(original[index]), std::make_pair(index, index)).first;
                it->second.second = index;
            }

            size_t restoredCount = 0;
            for (const size_t index : written)
            {
                auto it = places.find(getChildWithoutIdentifier(current[index]));
                if (it == places.end())
                {
                    *errorText = getNotSeparableText();
                    return false;
                }

                // The restored children in front of the first and in front of the last possible
                // original: one number, else the place is not known; never less than the restored
                // children already in front of an earlier part (the order of /K)
                const size_t inFrontOfFirst = size_t(std::lower_bound(restored.cbegin(), restored.cend(), it->second.first) - restored.cbegin());
                const size_t inFrontOfLast = size_t(std::lower_bound(restored.cbegin(), restored.cend(), it->second.second) - restored.cbegin());
                if (inFrontOfFirst != inFrontOfLast || inFrontOfFirst < restoredCount)
                {
                    *errorText = getAmbiguousPlaceText();
                    return false;
                }

                for (; restoredCount < inFrontOfFirst; ++restoredCount)
                {
                    children.push_back(original[restored[restoredCount]]);
                }
                children.push_back(current[index]);
            }

            for (; restoredCount < restored.size(); ++restoredCount)
            {
                children.push_back(original[restored[restoredCount]]);
            }
            return true;
        }

        for (const size_t index : written)
        {
            children.push_back(current[index]);
        }
        for (const size_t index : restored)
        {
            children.push_back(original[index]);
        }
        return true;
    }

    /// The children of an element, whose children of the keys and of other keys changed, without
    /// the changes of the keys (review R2-3: a paragraph across a page break, one page skipped).
    /// The changes of the model are removals of children and parts of splits inserted right
    /// behind their originals: the children the two elements have are in the same order, the
    /// removed ones of the keys come back at their places, the inserted ones of the keys go, the
    /// rest is as it is now. Linear in the children (a map per segment, logarithmic lookups).
    /// \param model The model (the keys of the children)
    /// \param before The element in the original (getChangedKeys has returned true for the pair)
    /// \param after The element now
    /// \param keys The keys left out
    /// \param[out] children The children without the changes of the keys
    /// \param[out] errorText Why they cannot be separated: an element with foreign children (their
    ///             places among the children are not separated), a child, whose page is not
    ///             known, children, whose order changed, a part of a split, whose original is not
    ///             known or whose place among the restored children is not (appendSegment)
    static bool separateChildren(const Model& model,
                                 const Difference::ElementState& before,
                                 const Difference::ElementState& after,
                                 const std::set<PDFInteger>& keys,
                                 std::vector<Child>& children,
                                 QString* errorText)
    {
        if ((before.foreignChildren && !before.foreignChildren->empty()) || (after.foreignChildren && !after.foreignChildren->empty()))
        {
            *errorText = getForeignChildrenText();
            return false;
        }

        const Element& element = *before.element;
        const std::vector<Child>& original = before.element->children;
        const std::vector<Child>& current = after.element->children;

        std::vector<Child> sortedOriginal = original;
        std::sort(sortedOriginal.begin(), sortedOriginal.end(), &PDFContentStructureModelHelper::isChildLess);

        children.clear();
        children.reserve(original.size() + current.size());

        std::optional<size_t> previousKept;
        std::vector<size_t> removed;
        std::vector<size_t> inserted;
        size_t originalIndex = 0;
        for (size_t i = 0; i < current.size(); ++i)
        {
            const Child& child = current[i];
            if (!std::binary_search(sortedOriginal.cbegin(), sortedOriginal.cend(), child, &PDFContentStructureModelHelper::isChildLess))
            {
                inserted.push_back(i);
                continue;
            }

            // A child of both: the original children in front of it are removed
            while (originalIndex < original.size() && !isEqualChild(original[originalIndex], child))
            {
                removed.push_back(originalIndex++);
            }
            if (originalIndex == original.size())
            {
                // Not in the original behind the previous one: the order changed (no change of
                // the model does it)
                *errorText = getNotSeparableText();
                return false;
            }

            if (!appendSegment(model, element, original, current, previousKept, removed, inserted, keys, children, errorText))
            {
                return false;
            }
            children.push_back(child);
            previousKept = originalIndex++;
            removed.clear();
            inserted.clear();
        }

        for (; originalIndex < original.size(); ++originalIndex)
        {
            removed.push_back(originalIndex);
        }
        return appendSegment(model, element, original, current, previousKept, removed, inserted, keys, children, errorText);
    }

    /// PDFContentStructureModel::withoutChangesOfKeys
    static PDFContentStructureModelPointer withoutChangesOfKeys(const Model& current, const Model& original, const std::set<PDFInteger>& keys, QString* errorText)
    {
        std::shared_ptr<Model> model = std::make_shared<Model>(current);
        Difference difference;
        computeDifference(original, current, difference);
        if (keys.empty() || difference.isEmpty())
        {
            return model;
        }

        if (original.m_elements.size() != current.m_elements.size())
        {
            if (errorText)
            {
                *errorText = getNotSeparableText();
            }
            return nullptr;
        }

        // Does a key of the contents left out have a change at all
        bool isKeyChanged = false;
        for (const auto& item : difference.m_before.parentTree)
        {
            isKeyChanged = isKeyChanged || keys.count(item.first);
        }
        for (const Model::ContentKey& contentKey : difference.m_touchedContents)
        {
            isKeyChanged = isKeyChanged || keys.count(contentKey.first);
        }

        // The elements: each one goes back to the original, when its changes are all of the keys;
        // an element with changes of the keys and of other keys is separated child by child
        std::vector<ElementId> restoredElements;
        std::vector<std::pair<ElementId, std::vector<Child>>> separatedElements;
        for (const auto& elementState : difference.m_before.elements)
        {
            const ElementId id = elementState.first;
            const Difference::ElementState& afterState = difference.m_after.elements.at(id);
            std::set<PDFInteger> changedKeys;
            const bool isKnown = getChangedKeys(current, elementState.second, afterState, changedKeys);

            bool isOfKeys = false;
            bool isOfOthers = !isKnown;
            for (const PDFInteger key : changedKeys)
            {
                const bool isLeftOut = keys.count(key) > 0;
                isOfKeys = isOfKeys || isLeftOut;
                isOfOthers = isOfOthers || !isLeftOut;
            }
            isKeyChanged = isKeyChanged || isOfKeys;

            if (isOfKeys && !isOfOthers)
            {
                restoredElements.push_back(id);
            }
            else if (isOfKeys)
            {
                std::vector<Child> children;
                QString separationError = getNotSeparableText();
                if (!isKnown || !separateChildren(current, elementState.second, afterState, keys, children, &separationError))
                {
                    if (errorText)
                    {
                        *errorText = separationError;
                    }
                    return nullptr;
                }
                separatedElements.emplace_back(id, std::move(children));
            }
        }

        if (!isKeyChanged)
        {
            return model;
        }

        // A change, whose content is not known, may be of a key left out
        for (const auto& elementState : difference.m_before.elements)
        {
            std::set<PDFInteger> changedKeys;
            if (!getChangedKeys(current, elementState.second, difference.m_after.elements.at(elementState.first), changedKeys))
            {
                if (errorText)
                {
                    *errorText = getNotSeparableText();
                }
                return nullptr;
            }
        }

        // The model leaves something out: another content, another version
        model->m_version = Model::allocateVersion();

        // Stage E5: a page left out, which got its key in the session, gets none (its page object stays as it is)
        for (auto it = model->m_assignedKeys.begin(); it != model->m_assignedKeys.end();)
        {
            if (keys.count(it->second))
            {
                model->m_structuralParentKeys.erase(it->first);
                it = model->m_assignedKeys.erase(it);
            }
            else
            {
                ++it;
            }
        }

        for (const ElementId id : restoredElements)
        {
            const Difference::ElementState& state = difference.m_before.elements.at(id);
            model->m_elements[size_t(id)] = *state.element;
            if (state.foreignChildren)
            {
                model->m_foreignChildren[id] = *state.foreignChildren;
            }
            else
            {
                model->m_foreignChildren.erase(id);
            }
        }

        // The separated elements: the entries as they are (the same in both), the children without
        // the changes of the keys; neither has foreign children (separateChildren). A change of
        // another key stays in them (a removed child stays removed, a part stays), so they
        // differ from the document: modified.
        for (auto& separated : separatedElements)
        {
            Element& element = model->m_elements[size_t(separated.first)];
            element.children = std::move(separated.second);
            element.isModified = true;
        }

        for (const auto& item : difference.m_before.parentTree)
        {
            if (keys.count(item.first))
            {
                if (item.second)
                {
                    model->m_parentTree[item.first] = *item.second;
                }
                else
                {
                    model->m_parentTree.erase(item.first);
                }
            }
        }

        for (const Model::ContentKey& contentKey : difference.m_touchedContents)
        {
            if (keys.count(contentKey.first))
            {
                model->m_foreignParentTreeItems.erase(contentKey);
                model->m_irregularContent.erase(contentKey);
                if (difference.m_before.foreignParentTreeItems.count(contentKey))
                {
                    model->m_foreignParentTreeItems.insert(contentKey);
                }
                if (difference.m_before.irregularContent.count(contentKey))
                {
                    model->m_irregularContent.insert(contentKey);
                }
            }
        }

        for (const auto& largest : difference.m_before.largestChildContentId)
        {
            if (keys.count(largest.first))
            {
                if (largest.second)
                {
                    model->m_largestChildContentId[largest.first] = *largest.second;
                }
                else
                {
                    model->m_largestChildContentId.erase(largest.first);
                }
            }
        }

        // Modified: something the writer writes differs from the document
        bool isModified = false;
        for (const Element& element : model->m_elements)
        {
            isModified = isModified || element.isModified;
        }
        for (const auto& item : model->m_parentTree)
        {
            isModified = isModified || item.second.isModified;
        }
        model->m_isModified = isModified;
        return model;
    }

    // -------------------------------------------------------------------------------------------
    //  Stage E5: the table attributes (ISO 32000-2, 14.7.6, 14.8.5.7, Table 384; the contract 5 of
    //  pdfcontentcommands_structure.h)
    // -------------------------------------------------------------------------------------------

    using Scope = PDFContentTableAttributes::Scope;
    using Source = PDFContentTableAttributes::Source;
    using Properties = PDFContentStructureProperties;

    /// The object an attribute value is: itself, or the object the reading kept for its reference (null, when
    /// the reading kept none: something the editor does not read)
    static PDFObject resolveAttribute(const Model& model, const PDFObject& object)
    {
        if (!object.isReference())
        {
            return object;
        }

        auto it = model.m_attributeObjects.find(object.getReference());
        return it != model.m_attributeObjects.end() ? it->second : PDFObject();
    }

    /// One item of /A of an element or of a class
    struct AttributeItem
    {
        PDFObject written;      ///< As the value holds it (a dictionary, a reference, anything else)
        PDFObject revision;     ///< The revision number behind it (14.7.6.3); null for none
        PDFObject table;        ///< Its dictionary, when it is an attribute object of the owner Table the model has read; null otherwise
        bool isChanged = false; ///< \p table was changed: it is written instead of \p written, as a direct dictionary
    };

    /// The items of /A of an element or of a class
    struct AttributeList
    {
        std::vector<AttributeItem> items;
        bool isArray = false;       ///< The value was an array (it stays one)
        bool isTruncated = false;   ///< The array has more items than are read (the rest is not in the list)
    };

    /// The dictionary of an item, when it is an attribute object of the owner Table (Table 376)
    static PDFObject getTableDictionary(const Model& model, const PDFObject& item)
    {
        const PDFObject object = resolveAttribute(model, item);
        if (!object.isDictionary())
        {
            return PDFObject();
        }

        const PDFObject owner = resolveAttribute(model, object.getDictionary()->get("O"));
        return (owner.isName() && owner.getString() == "Table") ? object : PDFObject();
    }

    /// The attribute objects of a value of /A or of a class: one object, or an array, in which an integer behind
    /// an object is its revision number (14.7.6.3). At most MAXIMUM_ATTRIBUTE_OBJECTS items of an array are read.
    static AttributeList parseAttributes(const Model& model, const PDFObject& value)
    {
        AttributeList list;
        if (value.isNull())
        {
            return list;
        }

        const PDFObject object = value.isReference() ? resolveAttribute(model, value) : value;
        if (!object.isArray())
        {
            AttributeItem item;
            item.written = value;
            item.table = getTableDictionary(model, value);
            list.items.push_back(std::move(item));
            return list;
        }

        list.isArray = true;
        const PDFArray* array = object.getArray();
        const size_t count = qMin(array->getCount(), Model::MAXIMUM_ATTRIBUTE_OBJECTS);
        list.isTruncated = count < array->getCount();
        list.items.reserve(count);
        for (size_t i = 0; i < count; ++i)
        {
            const PDFObject& arrayItem = array->getItem(i);
            if (arrayItem.isInt() && !list.items.empty() && list.items.back().revision.isNull())
            {
                list.items.back().revision = arrayItem;
                continue;
            }

            AttributeItem item;
            item.written = arrayItem;
            item.table = getTableDictionary(model, arrayItem);
            list.items.push_back(std::move(item));
        }

        return list;
    }

    /// The value of /A of a list; null for no item
    static PDFObject createAttributes(const AttributeList& list)
    {
        std::vector<PDFObject> items;
        items.reserve(2 * list.items.size());
        for (const AttributeItem& item : list.items)
        {
            items.push_back(item.isChanged ? item.table : item.written);
            if (!item.revision.isNull())
            {
                items.push_back(item.revision);
            }
        }

        if (items.empty())
        {
            return PDFObject();
        }

        if (items.size() == 1 && !list.isArray)
        {
            return items.front();
        }

        return PDFObject::createArray(PDFArrayBuilder(std::move(items)));
    }

    /// A dictionary without some keys
    static PDFObject createDictionaryWithout(const PDFObject& dictionaryObject, const std::vector<QByteArray>& keys)
    {
        const PDFDictionary* dictionary = dictionaryObject.getDictionary();
        PDFDictionaryBuilder builder;
        for (size_t i = 0; i < dictionary->getCount(); ++i)
        {
            if (std::find(keys.cbegin(), keys.cend(), dictionary->getKey(i).getString()) == keys.cend())
            {
                builder.addEntry(dictionary->getKey(i), dictionary->getValue(i));
            }
        }
        return PDFObject::createDictionary(std::move(builder));
    }

    /// Sets an entry of the other entries of an element (a null value removes the key); the other keys keep their order
    static void setOtherEntry(Element& element, const char* key, const PDFObject& value)
    {
        PDFDictionaryBuilder builder;
        bool isSet = false;
        if (element.otherEntries.isDictionary())
        {
            const PDFDictionary* dictionary = element.otherEntries.getDictionary();
            for (size_t i = 0; i < dictionary->getCount(); ++i)
            {
                if (dictionary->getKey(i) == key)
                {
                    if (!value.isNull() && !isSet)
                    {
                        builder.addEntry(dictionary->getKey(i), value);
                    }
                    isSet = true;
                    continue;
                }
                builder.addEntry(dictionary->getKey(i), dictionary->getValue(i));
            }
        }

        if (!isSet && !value.isNull())
        {
            builder.addEntry(PDFInplaceOrMemoryString(key), value);
        }
        element.otherEntries = PDFObject::createDictionary(std::move(builder));
    }

    /// The table attributes attribute objects give
    struct TableValues
    {
        std::optional<Scope> scope;
        std::optional<PDFInteger> rowSpan;
        std::optional<PDFInteger> columnSpan;
        std::optional<std::vector<QByteArray>> headers;
    };

    /// Takes the table attributes of an attribute object of the owner Table (Table 384): a later object wins over
    /// an earlier one for the same key (14.7.6.1). A value of a wrong type or out of its range is no value.
    static void readTableValues(const Model& model, const PDFObject& table, TableValues& values)
    {
        const PDFDictionary* dictionary = table.getDictionary();

        const PDFObject scope = resolveAttribute(model, dictionary->get("Scope"));
        if (scope.isName())
        {
            const QByteArray name = scope.getString();
            if (name == "Row")
            {
                values.scope = Scope::Row;
            }
            else if (name == "Column")
            {
                values.scope = Scope::Column;
            }
            else if (name == "Both")
            {
                values.scope = Scope::Both;
            }
        }

        const PDFObject rowSpan = resolveAttribute(model, dictionary->get("RowSpan"));
        if (rowSpan.isInt() && rowSpan.getInteger() >= 1)
        {
            values.rowSpan = rowSpan.getInteger();
        }

        const PDFObject columnSpan = resolveAttribute(model, dictionary->get("ColSpan"));
        if (columnSpan.isInt() && columnSpan.getInteger() >= 1)
        {
            values.columnSpan = columnSpan.getInteger();
        }

        const PDFObject headers = resolveAttribute(model, dictionary->get("Headers"));
        if (headers.isArray())
        {
            std::vector<QByteArray> identifiers;
            const size_t count = qMin(headers.getArray()->getCount(), Model::MAXIMUM_HEADERS);
            for (size_t i = 0; i < count; ++i)
            {
                const PDFObject header = resolveAttribute(model, headers.getArray()->getItem(i));
                if (header.isString())
                {
                    identifiers.push_back(header.getString());
                }
            }
            values.headers = std::move(identifiers);
        }
    }

    /// The table attributes of /A of an element
    static TableValues getElementTableValues(const Model& model, const Element& element)
    {
        TableValues values;
        if (element.otherEntries.isDictionary())
        {
            for (const AttributeItem& item : parseAttributes(model, element.otherEntries.getDictionary()->get("A")).items)
            {
                if (!item.table.isNull())
                {
                    readTableValues(model, item.table, values);
                }
            }
        }
        return values;
    }

    /// The table attributes of the classes of /C of an element through /ClassMap (14.7.6.2), in the order of /C
    static TableValues getClassTableValues(const Model& model, const Element& element)
    {
        TableValues values;
        if (!model.m_classMap.isDictionary() || !element.otherEntries.isDictionary())
        {
            return values;
        }

        std::vector<QByteArray> names;
        const PDFObject classes = resolveAttribute(model, element.otherEntries.getDictionary()->get("C"));
        if (classes.isName())
        {
            names.push_back(classes.getString());
        }
        else if (classes.isArray())
        {
            const size_t count = qMin(classes.getArray()->getCount(), Model::MAXIMUM_ATTRIBUTE_OBJECTS);
            for (size_t i = 0; i < count; ++i)
            {
                const PDFObject name = resolveAttribute(model, classes.getArray()->getItem(i));
                if (name.isName())
                {
                    names.push_back(name.getString());
                }
            }
        }

        for (const QByteArray& name : names)
        {
            for (const AttributeItem& item : parseAttributes(model, model.m_classMap.getDictionary()->get(name)).items)
            {
                if (!item.table.isNull())
                {
                    readTableValues(model, item.table, values);
                }
            }
        }
        return values;
    }

    /// "The same table": the nearest element above an element, whose standard type is Table; -1 for none. The
    /// climb is bounded by MAXIMUM_DEPTH.
    static ElementId getTableOfElement(const Model& model, ElementId id)
    {
        int depth = 0;
        ElementId current = model.m_elements[size_t(id)].parent;
        while (current > 0 && size_t(current) < model.m_elements.size() && depth++ <= Model::MAXIMUM_DEPTH + 1)
        {
            const Element& element = model.m_elements[size_t(current)];
            if (PDFContentStructureTypes::isTable(element.standardType))
            {
                return current;
            }
            current = element.parent;
        }
        return -1;
    }

    /// The elements of some identifiers (/ID) in one pass over the elements: the first element in the order of
    /// the model wins, a removed one does not count
    static std::map<QByteArray, ElementId> findIdentifiers(const Model& model, const std::set<QByteArray>& identifiers)
    {
        std::map<QByteArray, ElementId> result;
        if (identifiers.empty())
        {
            return result;
        }

        for (const Element& element : model.m_elements)
        {
            if (!element.isRemoved && element.elementId.has_value() && identifiers.count(*element.elementId))
            {
                result.emplace(*element.elementId, element.id);
            }
        }
        return result;
    }

    static PDFContentTableAttributes getTableAttributes(const Model& model, ElementId id)
    {
        PDFContentTableAttributes result;
        if (id <= 0 || size_t(id) >= model.m_elements.size() || model.m_elements[size_t(id)].isRemoved)
        {
            return result;
        }

        const Element& element = model.m_elements[size_t(id)];
        result.isCell = PDFContentStructureTypes::isTableCell(element.standardType);
        result.isHeaderCell = PDFContentStructureTypes::isTableHeaderCell(element.standardType);
        if (!result.isCell)
        {
            return result;
        }

        result.table = getTableOfElement(model, id);

        // A value of /A wins over a value of a class (14.7.6.2)
        const TableValues own = getElementTableValues(model, element);
        const TableValues inherited = getClassTableValues(model, element);

        if (result.isHeaderCell && (own.scope || inherited.scope))
        {
            result.scope = own.scope ? *own.scope : *inherited.scope;
            result.scopeSource = own.scope ? Source::Element : Source::Class;
        }

        if (own.rowSpan || inherited.rowSpan)
        {
            result.rowSpan = own.rowSpan ? *own.rowSpan : *inherited.rowSpan;
            result.rowSpanSource = own.rowSpan ? Source::Element : Source::Class;
        }

        if (own.columnSpan || inherited.columnSpan)
        {
            result.columnSpan = own.columnSpan ? *own.columnSpan : *inherited.columnSpan;
            result.columnSpanSource = own.columnSpan ? Source::Element : Source::Class;
        }

        if (own.headers || inherited.headers)
        {
            const std::vector<QByteArray>& identifiers = own.headers ? *own.headers : *inherited.headers;
            result.headersSource = own.headers ? Source::Element : Source::Class;

            const std::map<QByteArray, ElementId> elements = findIdentifiers(model, std::set<QByteArray>(identifiers.cbegin(), identifiers.cend()));
            result.headers.reserve(identifiers.size());
            for (const QByteArray& identifier : identifiers)
            {
                auto it = elements.find(identifier);
                result.headers.push_back(PDFContentTableHeader{ it != elements.end() ? it->second : ElementId(-1), identifier });
            }
        }

        return result;
    }

    // -------------------------------------------------------------------------------------------
    //  Stage E5: the edits of the structure commands (the contracts 1 - 5 of pdfcontentcommands_structure.h)
    // -------------------------------------------------------------------------------------------

    /// What the edits of one list share (PDFContentStructureModel::applied with an error text)
    struct EditState
    {
        std::set<ElementId> removedElements;                    ///< The elements the list removed
        std::set<QByteArray> removedIdentifiers;                ///< Their /ID
        std::optional<std::multimap<ElementId, PDFInteger>> objectKeys;     ///< An element -> the keys of the parent tree, whose value it is (an object with /StructParent); made when the first removal needs it
        std::optional<std::set<QByteArray>> headerIdentifiers;  ///< The identifiers "pdf4qt-th-<n>" in use; made when the first one is given
        PDFInteger nextHeaderIdentifier = 1;
        std::optional<std::map<PDFInteger, std::optional<PDFObjectReference>>> keyOwners;  ///< A key -> the page or stream, which carries it (std::nullopt: more than one); made when the first content is attached
    };

    /// The page or the content stream of the document, which carries a key (/StructParents of a page object, of an
    /// owner a child of an element names, of a page the session gave a key): std::nullopt for more than one owner,
    /// an invalid reference for none. One pass over the keys of the model when the first content is attached.
    static std::optional<PDFObjectReference> getKeyOwner(const Model& model, EditState& state, PDFInteger key)
    {
        if (!state.keyOwners)
        {
            state.keyOwners.emplace();
            for (const auto* keys : { &model.m_pageKeys, &model.m_structuralParentKeys, &model.m_assignedKeys })
            {
                for (const auto& item : *keys)
                {
                    auto it = state.keyOwners->emplace(item.second, item.first).first;
                    if (it->second.has_value() && *it->second != item.first)
                    {
                        it->second = std::nullopt;
                    }
                }
            }
        }

        auto it = state.keyOwners->find(key);
        return it != state.keyOwners->end() ? it->second : std::optional<PDFObjectReference>(PDFObjectReference());
    }

    static bool refuse(QString* errorText, const QString& text)
    {
        *errorText = text;
        return false;
    }

    static QString getNoElementText()
    {
        return PDFTranslationContext::tr("The tag does not exist.");
    }

    static bool hasStructureEdit(const std::vector<Change>& changes)
    {
        for (const Change& change : changes)
        {
            switch (change.action)
            {
                case Change::Action::CreateRoot:
                case Change::Action::AddElement:
                case Change::Action::RemoveElement:
                case Change::Action::MoveElement:
                case Change::Action::SetElementProperties:
                case Change::Action::AttachContent:
                case Change::Action::AssignKey:
                    return true;

                default:
                    break;
            }
        }
        return false;
    }

    /// The element exists and is not removed
    static bool isElement(const Model& model, ElementId id)
    {
        return id >= 0 && size_t(id) < model.m_elements.size() && !model.m_elements[size_t(id)].isRemoved;
    }

    /// The number of the elements above an element (the root: 0); bounded
    static int getDepth(const Model& model, ElementId id)
    {
        int depth = 0;
        while (id > 0 && size_t(id) < model.m_elements.size() && depth <= Model::MAXIMUM_DEPTH + 1)
        {
            id = model.m_elements[size_t(id)].parent;
            ++depth;
        }
        return depth;
    }

    /// The elements of the subtree of an element (itself first), by a walk without recursion with one visited
    /// set; \p height (may be nullptr) gets the number of the levels below the element
    static std::vector<ElementId> getSubtree(const Model& model, ElementId id, int* height)
    {
        std::vector<ElementId> result;
        std::set<ElementId> visited = { id };
        std::vector<std::pair<ElementId, int>> stack = { std::make_pair(id, 0) };
        int maximumLevel = 0;

        while (!stack.empty())
        {
            const ElementId current = stack.back().first;
            const int level = stack.back().second;
            stack.pop_back();

            result.push_back(current);
            maximumLevel = qMax(maximumLevel, level);
            if (level > Model::MAXIMUM_DEPTH + 1)
            {
                continue;
            }

            const std::vector<Child>& children = model.m_elements[size_t(current)].children;
            for (auto it = children.crbegin(); it != children.crend(); ++it)
            {
                if (it->kind == Child::Kind::Element && isElement(model, it->element) && visited.insert(it->element).second)
                {
                    stack.emplace_back(it->element, level + 1);
                }
            }
        }

        if (height)
        {
            *height = maximumLevel;
        }
        return result;
    }

    /// The index of a child element among the children of its parent; -1, when the parent does not list it
    static PDFInteger findElementChild(const Element& parent, ElementId id)
    {
        for (size_t i = 0; i < parent.children.size(); ++i)
        {
            if (parent.children[i].kind == Child::Kind::Element && parent.children[i].element == id)
            {
                return PDFInteger(i);
            }
        }
        return -1;
    }

    /// The index a place among \p count children names (-1: behind the last one); -1 for a place out of range
    static PDFInteger getPlace(PDFInteger position, size_t count)
    {
        if (position < 0)
        {
            return position == -1 ? PDFInteger(count) : -1;
        }
        return position <= PDFInteger(count) ? position : -1;
    }

    static QString getPlaceText()
    {
        return PDFTranslationContext::tr("The place among the children of the tag is not valid.");
    }

    static QString getDepthText()
    {
        return PDFTranslationContext::tr("The tags would be nested deeper than %1 levels.").arg(Model::MAXIMUM_DEPTH);
    }

    /// An element has a content item, whose page is its /Pg (an integer, or a marked-content reference without
    /// /Pg and /Stm): its /Pg cannot change without moving that content to another page
    static bool hasContentOfOwnPage(const Element& element)
    {
        for (const Child& child : element.children)
        {
            if (child.kind == Child::Kind::MarkedContent || (child.kind == Child::Kind::MarkedContentReference && !child.page.isValid() && !child.stream.isValid()))
            {
                return true;
            }
        }
        return false;
    }

    static bool createRoot(Model& model, QString* errorText)
    {
        if (!model.m_elements.empty())
        {
            return refuse(errorText, PDFTranslationContext::tr("The document has tags already."));
        }

        Element root;
        root.id = 0;
        root.isModified = true;
        model.m_elements.push_back(std::move(root));
        model.m_nextParentTreeKey = 0;
        model.m_isModified = true;
        return true;
    }

    static bool addElement(Model& model, const Change& change, QString* errorText)
    {
        if (change.element != ElementId(model.m_elements.size()) || !isElement(model, change.parent))
        {
            return refuse(errorText, getNoElementText());
        }

        if (!Model::isValidTypeName(change.type))
        {
            return refuse(errorText, PDFTranslationContext::tr("The type of the tag is not a valid name."));
        }

        if (getDepth(model, change.parent) + 1 > Model::MAXIMUM_DEPTH)
        {
            return refuse(errorText, getDepthText());
        }

        const PDFInteger index = getPlace(change.position, model.m_elements[size_t(change.parent)].children.size());
        if (index < 0)
        {
            return refuse(errorText, getPlaceText());
        }

        Element element;
        element.id = change.element;
        element.parent = change.parent;
        element.type = change.type;
        element.page = change.page;
        element.isModified = true;

        // A type only PDF 2.0 defines is in the standard structure namespace of PDF 2.0 (/NS; 14.8.6.1), never mapped
        // by /RoleMap of the root; any other type is in the default namespace and mapped by /RoleMap (14.8.6.2)
        setNamespaceOfType(model, element);
        model.m_elements.push_back(std::move(element));

        Child child;
        child.kind = Child::Kind::Element;
        child.element = change.element;
        insertChild(model, model.m_elements[size_t(change.parent)], size_t(index), child);
        return true;
    }

    static bool moveElement(Model& model, const Change& change, QString* errorText)
    {
        const ElementId id = change.element;
        if (!isElement(model, id) || !isElement(model, change.parent))
        {
            return refuse(errorText, getNoElementText());
        }

        if (id == 0)
        {
            return refuse(errorText, PDFTranslationContext::tr("The root of the tags cannot be moved."));
        }

        // Into itself or below itself: the new parent and the elements above it, up to the root
        int steps = 0;
        for (ElementId current = change.parent; current >= 0 && size_t(current) < model.m_elements.size() && steps <= Model::MAXIMUM_DEPTH + 1; ++steps)
        {
            if (current == id)
            {
                return refuse(errorText, PDFTranslationContext::tr("A tag cannot be moved into itself."));
            }
            current = model.m_elements[size_t(current)].parent;
        }

        int height = 0;
        getSubtree(model, id, &height);
        if (getDepth(model, change.parent) + 1 + height > Model::MAXIMUM_DEPTH)
        {
            return refuse(errorText, getDepthText());
        }

        const ElementId oldParentId = model.m_elements[size_t(id)].parent;
        const PDFInteger oldIndex = isElement(model, oldParentId) ? findElementChild(model.m_elements[size_t(oldParentId)], id) : -1;
        if (oldIndex < 0)
        {
            return refuse(errorText, getNoElementText());
        }

        const bool isSameParent = oldParentId == change.parent;
        const PDFInteger index = getPlace(change.position, model.m_elements[size_t(change.parent)].children.size() - (isSameParent ? 1 : 0));
        if (index < 0)
        {
            return refuse(errorText, getPlaceText());
        }

        if (isSameParent && index == oldIndex)
        {
            return true;
        }

        const Child child = model.m_elements[size_t(oldParentId)].children[size_t(oldIndex)];
        removeChild(model, model.m_elements[size_t(oldParentId)], size_t(oldIndex));
        insertChild(model, model.m_elements[size_t(change.parent)], size_t(index), child);

        // /P of the moved element changes; its /Pg, its children and the parent tree do not
        Element& element = model.m_elements[size_t(id)];
        element.parent = change.parent;
        element.isModified = true;
        return true;
    }

    /// The item of the parent tree of a content item of an element is set to another element (-1: null), when
    /// it names the element
    static void retargetContent(Model& model, const Element& element, const Child& child, ElementId target)
    {
        const PDFInteger key = getStructuralParentKey(model, element, child);
        ParentTreeItem* item = getContentArray(model, key);
        if (item && isMarkedContentId(child.mcid) && size_t(child.mcid) < item->elements.size() && item->elements[size_t(child.mcid)] == element.id)
        {
            item->elements[size_t(child.mcid)] = target;
            item->isModified = true;
            model.m_isModified = true;
        }
    }

    /// The keys of the parent tree, whose value is an element (an object with /StructParent, 14.7.5.4)
    static std::multimap<ElementId, PDFInteger>& getObjectKeys(const Model& model, EditState& state)
    {
        if (!state.objectKeys)
        {
            state.objectKeys.emplace();
            for (const auto& item : model.m_parentTree)
            {
                if (item.second.kind == ParentTreeItem::Kind::Element && !item.second.elements.empty())
                {
                    state.objectKeys->emplace(item.second.elements.front(), item.first);
                }
            }
        }
        return *state.objectKeys;
    }

    /// Marks an element as removed (it keeps its place in the model: the identifiers are indices)
    static void markRemoved(Model& model, EditState& state, ElementId id)
    {
        Element& element = model.m_elements[size_t(id)];
        element.isRemoved = true;
        element.parent = -1;
        element.children.clear();
        element.isModified = true;
        model.m_foreignChildren.erase(id);
        model.m_isModified = true;

        state.removedElements.insert(id);
        if (element.elementId.has_value())
        {
            state.removedIdentifiers.insert(*element.elementId);
        }
    }

    /// RemoveElement with MoveChildrenToParent or DetachContent
    static bool removeElementOnly(Model& model, EditState& state, ElementId id, bool isContentDetached, QString* errorText)
    {
        const ElementId parentId = model.m_elements[size_t(id)].parent;
        const PDFInteger place = isElement(model, parentId) ? findElementChild(model.m_elements[size_t(parentId)], id) : -1;
        if (place < 0)
        {
            return refuse(errorText, getNoElementText());
        }

        const size_t index = size_t(place);
        Element& element = model.m_elements[size_t(id)];
        Element& parent = model.m_elements[size_t(parentId)];

        // The root holds structure elements only (Table 354, /K): the content items of a child of the root are
        // not tagged any more in every mode, and an object reference cannot go there
        std::multimap<ElementId, PDFInteger>& objectKeys = getObjectKeys(model, state);
        const bool isParentRoot = parentId == 0;
        isContentDetached = isContentDetached || isParentRoot;

        bool hasOwnPageContent = false;
        bool hasObject = objectKeys.count(id) > 0;
        for (const Child& child : element.children)
        {
            hasOwnPageContent = hasOwnPageContent || (isContentKind(child) && !child.page.isValid() && !child.stream.isValid());
            hasObject = hasObject || child.kind == Child::Kind::ObjectReference;
        }

        if (isParentRoot && hasObject)
        {
            return refuse(errorText, PDFTranslationContext::tr("The tag holds an annotation or a form field and is a child of the root of the tags; it cannot be removed."));
        }

        // A content item, which goes to the parent: an integer stays an integer, when /Pg of the parent is /Pg of
        // the element; a parent without /Pg (and without content of its own page) gets that /Pg
        if (!isContentDetached && hasOwnPageContent)
        {
            if (!element.page.isValid() && parent.page.isValid())
            {
                return refuse(errorText, PDFTranslationContext::tr("The tag holds content, whose page is not known; remove the tag with its content untagged instead."));
            }

            if (element.page.isValid() && !parent.page.isValid() && !hasContentOfOwnPage(parent))
            {
                parent.page = element.page;
            }
        }

        std::vector<Child> moved;
        std::vector<size_t> movedInFront;   // [i]: the moved children of the indices below i
        moved.reserve(element.children.size());
        movedInFront.reserve(element.children.size() + 1);

        for (const Child& child : element.children)
        {
            movedInFront.push_back(moved.size());

            switch (child.kind)
            {
                case Child::Kind::Element:
                    if (isElement(model, child.element))
                    {
                        Element& childElement = model.m_elements[size_t(child.element)];
                        childElement.parent = parentId;
                        childElement.isModified = true;     // /P
                        moved.push_back(child);
                    }
                    break;

                case Child::Kind::ObjectReference:
                {
                    // Table 358: without /Pg the page is /Pg of the element
                    Child movedChild = child;
                    if (!movedChild.page.isValid() && element.page.isValid() && element.page != parent.page)
                    {
                        movedChild.page = element.page;
                    }
                    moved.push_back(movedChild);
                    break;
                }

                case Child::Kind::MarkedContent:
                case Child::Kind::MarkedContentReference:
                {
                    if (isContentDetached)
                    {
                        // No element owns the content any more
                        retargetContent(model, element, child, -1);
                        break;
                    }

                    Child movedChild = child;
                    const bool isOwnPage = !child.page.isValid() && !child.stream.isValid();
                    if (isOwnPage && element.page.isValid() && element.page != parent.page)
                    {
                        // Table 357: a marked-content reference with /Pg of the removed element
                        movedChild.kind = Child::Kind::MarkedContentReference;
                        movedChild.page = element.page;
                    }
                    retargetContent(model, element, child, parentId);
                    moved.push_back(movedChild);
                    break;
                }
            }
        }
        movedInFront.push_back(moved.size());

        // An object with /StructParent, whose element this is: the parent is its element now
        const auto range = objectKeys.equal_range(id);
        std::vector<PDFInteger> keys;
        for (auto it = range.first; it != range.second; ++it)
        {
            keys.push_back(it->second);
        }
        objectKeys.erase(range.first, range.second);
        for (const PDFInteger key : keys)
        {
            ParentTreeItem& item = model.m_parentTree[key];
            item.elements.front() = parentId;
            item.isModified = true;
            objectKeys.emplace(parentId, key);
        }

        // The foreign children: those of the parent in front of the element, those of the element at their
        // places among the moved children, the rest of the parent
        const size_t childCount = element.children.size();
        ForeignChildren merged;
        auto itParentForeign = model.m_foreignChildren.find(parentId);
        auto itForeign = model.m_foreignChildren.find(id);
        if (itParentForeign != model.m_foreignChildren.end())
        {
            for (const Model::ForeignChild& foreignChild : itParentForeign->second)
            {
                if (foreignChild.position <= index)
                {
                    merged.push_back(foreignChild);
                }
            }
        }
        if (itForeign != model.m_foreignChildren.end())
        {
            for (Model::ForeignChild foreignChild : itForeign->second)
            {
                foreignChild.position = index + movedInFront[qMin(foreignChild.position, childCount)];
                merged.push_back(std::move(foreignChild));
            }
        }
        if (itParentForeign != model.m_foreignChildren.end())
        {
            for (Model::ForeignChild foreignChild : itParentForeign->second)
            {
                if (foreignChild.position > index)
                {
                    foreignChild.position = foreignChild.position - 1 + moved.size();
                    merged.push_back(std::move(foreignChild));
                }
            }
        }

        parent.children.erase(parent.children.begin() + std::ptrdiff_t(index));
        parent.children.insert(parent.children.begin() + std::ptrdiff_t(index), moved.cbegin(), moved.cend());
        parent.isModified = true;

        markRemoved(model, state, id);
        if (merged.empty())
        {
            model.m_foreignChildren.erase(parentId);
        }
        else
        {
            model.m_foreignChildren[parentId] = std::move(merged);
        }
        return true;
    }

    /// RemoveElement with RemoveSubtree
    static bool removeSubtree(Model& model, EditState& state, ElementId id, QString* errorText)
    {
        const ElementId parentId = model.m_elements[size_t(id)].parent;
        const PDFInteger place = isElement(model, parentId) ? findElementChild(model.m_elements[size_t(parentId)], id) : -1;
        if (place < 0)
        {
            return refuse(errorText, getNoElementText());
        }

        const std::vector<ElementId> subtree = getSubtree(model, id, nullptr);
        std::multimap<ElementId, PDFInteger>& objectKeys = getObjectKeys(model, state);
        for (const ElementId elementId : subtree)
        {
            bool hasObject = objectKeys.count(elementId) > 0;
            for (const Child& child : model.m_elements[size_t(elementId)].children)
            {
                hasObject = hasObject || child.kind == Child::Kind::ObjectReference;
            }

            if (hasObject)
            {
                return refuse(errorText, PDFTranslationContext::tr("The tag holds an annotation or a form field; remove the tag only, not its subtree."));
            }
        }

        for (const ElementId elementId : subtree)
        {
            const Element& element = model.m_elements[size_t(elementId)];
            for (const Child& child : element.children)
            {
                if (isContentKind(child))
                {
                    retargetContent(model, element, child, -1);
                }
            }
        }

        removeChild(model, model.m_elements[size_t(parentId)], size_t(place));
        for (const ElementId elementId : subtree)
        {
            markRemoved(model, state, elementId);
        }
        return true;
    }

    static bool removeElement(Model& model, EditState& state, const Change& change, QString* errorText)
    {
        if (!isElement(model, change.element))
        {
            return refuse(errorText, getNoElementText());
        }

        if (change.element == 0)
        {
            return refuse(errorText, PDFTranslationContext::tr("The root of the tags cannot be removed."));
        }

        switch (change.removal)
        {
            case Change::Removal::RemoveSubtree:
                return removeSubtree(model, state, change.element, errorText);

            case Change::Removal::DetachContent:
                return removeElementOnly(model, state, change.element, true, errorText);

            case Change::Removal::MoveChildrenToParent:
                break;
        }

        return removeElementOnly(model, state, change.element, false, errorText);
    }

    static bool attachContent(Model& model, EditState& state, const Change& change, QString* errorText)
    {
        const ElementId id = change.element;
        const PDFInteger key = change.structuralParentKey;
        const PDFInteger mcid = change.mcid;
        if (!isElement(model, id))
        {
            return refuse(errorText, getNoElementText());
        }

        if (id == 0)
        {
            // Table 354: /K of the root holds structure elements only
            return refuse(errorText, PDFTranslationContext::tr("Content cannot be placed directly under the root of the tags."));
        }

        if (key < 0 || !isMarkedContentId(mcid) || !change.page.isValid())
        {
            return refuse(errorText, PDFTranslationContext::tr("The content to tag is not valid."));
        }

        auto itKey = model.m_structuralParentKeys.find(change.page);
        auto itPageKey = model.m_pageKeys.find(change.page);
        if ((itKey != model.m_structuralParentKeys.end() && itKey->second != key) || (itPageKey != model.m_pageKeys.end() && itPageKey->second != key))
        {
            return refuse(errorText, PDFTranslationContext::tr("The page has another key in the tags of the document."));
        }

        // ISO 32000-2, 14.7.5.4: one key of the parent tree per page - a key another page (or a content stream)
        // carries too names an array the two would share
        const std::optional<PDFObjectReference> owner = getKeyOwner(model, state, key);
        if (model.m_sharedKeys.count(key) || !owner.has_value() || (owner->isValid() && *owner != change.page))
        {
            return refuse(errorText, PDFTranslationContext::tr("The key of the page in the parent tree of the tags is carried by another page of the document, so the content of the page cannot be tagged."));
        }

        auto itItem = model.m_parentTree.find(key);
        if (itItem != model.m_parentTree.end() && itItem->second.kind != ParentTreeItem::Kind::MarkedContentArray)
        {
            return refuse(errorText, PDFTranslationContext::tr("The entry of the page in the parent tree of the tags is no list of tags, so the content of the page cannot be tagged."));
        }

        const Model::ContentKey contentKey(key, mcid);
        const PDFInteger size = itItem != model.m_parentTree.end() ? PDFInteger(itItem->second.elements.size()) : 0;
        const bool isOwned = (mcid < size && itItem->second.elements[size_t(mcid)] >= 0) || model.m_foreignParentTreeItems.count(contentKey) || model.m_irregularContent.count(contentKey);
        if (isOwned)
        {
            return refuse(errorText, PDFTranslationContext::tr("The content is tagged already."));
        }

        if (mcid >= size && mcid - size > MAXIMUM_MARKED_CONTENT_GAP)
        {
            return refuse(errorText, PDFTranslationContext::tr("The page has no free number for a marked content."));
        }

        Element& element = model.m_elements[size_t(id)];
        const PDFInteger index = getPlace(change.position, element.children.size());
        if (index < 0)
        {
            return refuse(errorText, getPlaceText());
        }

        if (itKey == model.m_structuralParentKeys.end())
        {
            model.m_structuralParentKeys.emplace(change.page, key);
        }

        if (itItem == model.m_parentTree.end())
        {
            ParentTreeItem newItem;
            newItem.kind = ParentTreeItem::Kind::MarkedContentArray;
            itItem = model.m_parentTree.emplace(key, std::move(newItem)).first;
        }

        ParentTreeItem& item = itItem->second;
        if (mcid >= size)
        {
            item.elements.resize(size_t(mcid) + 1, ElementId(-1));
        }
        item.elements[size_t(mcid)] = id;
        item.isModified = true;

        // An integer, when /Pg of the element is the page (an element without /Pg and without content of its own
        // page gets the page as its /Pg), else a marked-content reference (Table 355, /K; Table 357)
        Child child;
        child.mcid = mcid;
        if (!element.page.isValid() && !hasContentOfOwnPage(element))
        {
            element.page = change.page;
        }

        if (element.page == change.page)
        {
            child.kind = Child::Kind::MarkedContent;
        }
        else
        {
            child.kind = Child::Kind::MarkedContentReference;
            child.page = change.page;
        }

        insertChild(model, element, size_t(index), child);

        auto itLargest = model.m_largestChildContentId.emplace(key, mcid).first;
        itLargest->second = qMax(itLargest->second, mcid);
        return true;
    }

    static bool assignKey(Model& model, const Change& change, QString* errorText)
    {
        const PDFInteger key = change.structuralParentKey;
        if (model.m_elements.empty() || !change.page.isValid() || model.m_structuralParentKeys.count(change.page) || model.m_assignedKeys.count(change.page) ||
            key != model.getNextParentTreeKey() || key == std::numeric_limits<PDFInteger>::max() || model.m_parentTree.count(key))
        {
            return refuse(errorText, PDFTranslationContext::tr("The page cannot get a key of the parent tree of the tags."));
        }

        ParentTreeItem item;
        item.kind = ParentTreeItem::Kind::MarkedContentArray;
        item.isModified = true;
        model.m_parentTree.emplace(key, std::move(item));
        model.m_assignedKeys.emplace(change.page, key);
        model.m_structuralParentKeys.emplace(change.page, key);
        model.m_nextParentTreeKey = key + 1;
        model.m_isModified = true;
        return true;
    }

    /// Sets a text key: an empty text removes it
    static void setText(std::optional<QString>& target, const std::optional<QString>& value, bool* isChanged)
    {
        if (!value.has_value())
        {
            return;
        }

        std::optional<QString> newValue;
        if (!value->isEmpty())
        {
            newValue = value;
        }

        if (target != newValue)
        {
            target = std::move(newValue);
            *isChanged = true;
        }
    }

    /// A new identifier of a header cell: "pdf4qt-th-<n>" with the first n no element of the model has and no key of
    /// /IDTree of the document (Table 355: /ID "shall be unique among all elements in the document's structure
    /// hierarchy" - an entry of /IDTree may name an element the model does not read)
    static QByteArray allocateHeaderIdentifier(const Model& model, EditState& state)
    {
        const QByteArray prefix = getHeaderIdentifierPrefix();
        if (!state.headerIdentifiers)
        {
            state.headerIdentifiers.emplace(model.m_reservedIdentifiers);
            for (const Element& element : model.m_elements)
            {
                if (!element.isRemoved && element.elementId.has_value() && element.elementId->startsWith(prefix))
                {
                    state.headerIdentifiers->insert(*element.elementId);
                }
            }
        }

        // Ends: the set has less identifiers than the numbers tried
        for (;;)
        {
            const QByteArray identifier = prefix + QByteArray::number(qlonglong(state.nextHeaderIdentifier++));
            if (state.headerIdentifiers->insert(identifier).second)
            {
                return identifier;
            }
        }
    }

    /// Removes the changed attribute objects, which are left with /O alone
    static void removeEmptyAttributeObjects(AttributeList& list)
    {
        auto isEmptyObject = [](const AttributeItem& item)
        {
            return item.isChanged && item.table.getDictionary()->getCount() == 1 && item.table.getDictionary()->hasKey("O");
        };
        list.items.erase(std::remove_if(list.items.begin(), list.items.end(), isEmptyObject), list.items.end());
    }

    /// The table attributes of SetElementProperties (the contract 5)
    static bool setTableProperties(Model& model, EditState& state, ElementId id, const Properties& properties, bool* isChanged, QString* errorText)
    {
        const PDFContentTableAttributes current = getTableAttributes(model, id);
        if (properties.scope && !current.isHeaderCell)
        {
            return refuse(errorText, PDFTranslationContext::tr("The scope can be set for a header cell only."));
        }

        if (!current.isCell)
        {
            return refuse(errorText, PDFTranslationContext::tr("The table attributes can be set for a table cell only."));
        }

        if (current.table < 0)
        {
            return refuse(errorText, PDFTranslationContext::tr("The cell is not inside of a table."));
        }

        if (!model.m_isAttributesComplete)
        {
            return refuse(errorText, PDFTranslationContext::tr("The attributes of the tags of the document were not read whole, so the table attributes cannot be changed."));
        }

        for (const std::optional<PDFInteger>& span : { properties.rowSpan, properties.columnSpan })
        {
            if (span && (*span < 1 || *span > Model::MAXIMUM_SPAN))
            {
                return refuse(errorText, PDFTranslationContext::tr("A cell can span from 1 to %1 rows or columns.").arg(Model::MAXIMUM_SPAN));
            }
        }

        // The headers: each one a TH of the same table; a header, which names no element, is kept by its identifier
        std::vector<ElementId> headerElements;
        std::vector<QByteArray> headerIdentifiers;
        bool isHeaderWithoutIdentifier = false;
        if (properties.headers)
        {
            if (properties.headers->size() > Model::MAXIMUM_HEADERS)
            {
                return refuse(errorText, PDFTranslationContext::tr("A cell can name at most %1 header cells.").arg(Model::MAXIMUM_HEADERS));
            }

            std::set<QByteArray> named;
            for (const PDFContentTableHeader& header : *properties.headers)
            {
                if (header.element < 0)
                {
                    named.insert(header.identifier);
                }
            }
            const std::map<QByteArray, ElementId> elements = findIdentifiers(model, named);

            for (const PDFContentTableHeader& header : *properties.headers)
            {
                ElementId headerElement = header.element;
                if (headerElement < 0)
                {
                    auto it = elements.find(header.identifier);
                    headerElement = it != elements.end() ? it->second : ElementId(-1);
                    if (headerElement < 0 && header.identifier.isEmpty())
                    {
                        return refuse(errorText, getNoElementText());
                    }
                }

                QByteArray identifier = header.identifier;
                if (headerElement >= 0)
                {
                    if (!isElement(model, headerElement))
                    {
                        return refuse(errorText, getNoElementText());
                    }

                    const Element& cell = model.m_elements[size_t(headerElement)];
                    if (!PDFContentStructureTypes::isTableHeaderCell(cell.standardType) || getTableOfElement(model, headerElement) != current.table)
                    {
                        return refuse(errorText, PDFTranslationContext::tr("The header cell is not a part of the same table."));
                    }

                    identifier = cell.elementId.value_or(QByteArray());
                    isHeaderWithoutIdentifier = isHeaderWithoutIdentifier || !cell.elementId.has_value();
                }

                headerElements.push_back(headerElement);
                headerIdentifiers.push_back(std::move(identifier));
            }
        }

        // What differs from the values in effect
        std::vector<QByteArray> currentIdentifiers;
        for (const PDFContentTableHeader& header : current.headers)
        {
            currentIdentifiers.push_back(header.identifier);
        }

        const bool isScopeSet = properties.scope && *properties.scope != current.scope;
        const bool isRowSpanSet = properties.rowSpan && *properties.rowSpan != current.rowSpan;
        const bool isColumnSpanSet = properties.columnSpan && *properties.columnSpan != current.columnSpan;
        const bool isHeadersSet = properties.headers && (isHeaderWithoutIdentifier || headerIdentifiers != currentIdentifiers);
        if (!isScopeSet && !isRowSpanSet && !isColumnSpanSet && !isHeadersSet)
        {
            return true;
        }

        Element& element = model.m_elements[size_t(id)];
        AttributeList list = parseAttributes(model, element.otherEntries.isDictionary() ? element.otherEntries.getDictionary()->get("A") : PDFObject());
        if (list.isTruncated)
        {
            return refuse(errorText, PDFTranslationContext::tr("The tag has more than %1 attribute objects, so its table attributes cannot be changed.").arg(Model::MAXIMUM_ATTRIBUTE_OBJECTS));
        }

        // A value equal to the default removes the key - unless a class gives the key another value: then the
        // default is written (removing it would give the value of the class back)
        const TableValues inherited = getClassTableValues(model, element);
        std::vector<QByteArray> removedKeys;
        std::vector<std::pair<QByteArray, PDFObject>> writtenKeys;

        if (isScopeSet)
        {
            removedKeys.push_back("Scope");
            switch (*properties.scope)
            {
                case Scope::None:
                    if (inherited.scope)
                    {
                        return refuse(errorText, PDFTranslationContext::tr("The scope of the header cell comes from a class of the document; it can be changed, not removed."));
                    }
                    break;

                case Scope::Row:
                    writtenKeys.emplace_back("Scope", PDFObject::createName("Row"));
                    break;

                case Scope::Column:
                    writtenKeys.emplace_back("Scope", PDFObject::createName("Column"));
                    break;

                case Scope::Both:
                    writtenKeys.emplace_back("Scope", PDFObject::createName("Both"));
                    break;
            }
        }

        if (isRowSpanSet)
        {
            removedKeys.push_back("RowSpan");
            if (*properties.rowSpan != 1 || (inherited.rowSpan && *inherited.rowSpan != 1))
            {
                writtenKeys.emplace_back("RowSpan", PDFObject::createInteger(*properties.rowSpan));
            }
        }

        if (isColumnSpanSet)
        {
            removedKeys.push_back("ColSpan");
            if (*properties.columnSpan != 1 || (inherited.columnSpan && *inherited.columnSpan != 1))
            {
                writtenKeys.emplace_back("ColSpan", PDFObject::createInteger(*properties.columnSpan));
            }
        }

        if (isHeadersSet)
        {
            // A header cell without /ID gets one (Table 355: unique among the elements of the structure)
            PDFArrayBuilder headers;
            for (size_t i = 0; i < headerElements.size(); ++i)
            {
                if (headerElements[i] >= 0 && !model.m_elements[size_t(headerElements[i])].elementId.has_value())
                {
                    Element& cell = model.m_elements[size_t(headerElements[i])];
                    cell.elementId = allocateHeaderIdentifier(model, state);
                    cell.isModified = true;
                    headerIdentifiers[i] = *cell.elementId;
                }
                headers.appendItem(PDFObject::createString(headerIdentifiers[i]));
            }

            removedKeys.push_back("Headers");
            if (!headerIdentifiers.empty() || (inherited.headers && !inherited.headers->empty()))
            {
                writtenKeys.emplace_back("Headers", PDFObject::createArray(std::move(headers)));
            }
        }

        // The keys leave every attribute object of the owner Table of /A (a shared or indirect object is copied:
        // the copy is a direct dictionary of this element) ...
        for (AttributeItem& item : list.items)
        {
            if (item.table.isNull())
            {
                continue;
            }

            bool hasKey = false;
            for (const QByteArray& key : removedKeys)
            {
                hasKey = hasKey || item.table.getDictionary()->hasKey(key);
            }

            if (hasKey)
            {
                item.table = createDictionaryWithout(item.table, removedKeys);
                item.isChanged = true;
            }
        }

        // ... and the new values go into the last one of them, which wins (14.7.6.1); a new one, when there is none
        if (!writtenKeys.empty())
        {
            auto itTarget = std::find_if(list.items.rbegin(), list.items.rend(), [](const AttributeItem& item) { return !item.table.isNull(); });
            if (itTarget == list.items.rend())
            {
                PDFDictionaryBuilder builder;
                builder.addEntry(PDFInplaceOrMemoryString("O"), PDFObject::createName("Table"));

                AttributeItem item;
                item.table = PDFObject::createDictionary(std::move(builder));
                list.items.push_back(std::move(item));
                itTarget = list.items.rbegin();
            }

            PDFDictionaryBuilder builder(*itTarget->table.getDictionary());
            for (auto& key : writtenKeys)
            {
                builder.addEntry(PDFInplaceOrMemoryString(key.first), std::move(key.second));
            }
            itTarget->table = PDFObject::createDictionary(std::move(builder));
            itTarget->isChanged = true;
        }

        removeEmptyAttributeObjects(list);
        setOtherEntry(element, "A", createAttributes(list));
        *isChanged = true;
        return true;
    }

    static bool setElementProperties(Model& model, EditState& state, const Change& change, QString* errorText)
    {
        const ElementId id = change.element;
        if (!isElement(model, id))
        {
            return refuse(errorText, getNoElementText());
        }

        if (id == 0)
        {
            return refuse(errorText, PDFTranslationContext::tr("The properties of the root of the tags cannot be changed."));
        }

        const Properties& properties = change.properties;
        if (properties.type && !Model::isValidTypeName(*properties.type))
        {
            return refuse(errorText, PDFTranslationContext::tr("The type of the tag is not a valid name."));
        }

        for (const std::optional<QString>* text : { &properties.title, &properties.alternateText, &properties.actualText, &properties.expandedText, &properties.language })
        {
            if (text->has_value() && (*text)->size() > Model::MAXIMUM_TEXT_LENGTH)
            {
                return refuse(errorText, PDFTranslationContext::tr("The text of a tag is longer than %1 characters.").arg(Model::MAXIMUM_TEXT_LENGTH));
            }
        }

        bool isChanged = false;
        {
            Element& element = model.m_elements[size_t(id)];
            if (properties.type && *properties.type != element.type)
            {
                // The namespace follows the new type (Table 355, /NS; 14.8.6.2): the default namespace, or that of
                // PDF 2.0 for a type only PDF 2.0 defines. An element of another namespace (MathML ...) becomes a
                // standard type only - a type of its own namespace would be read by its /RoleMapNS, which the editor
                // does not change.
                QString namespaceName;
                if (isElementInOtherNamespace(model, element, &namespaceName) && !PDFContentStructureTypes::isStandardType(*properties.type))
                {
                    // The name of the namespace (a text of the document, a URI) in an error text: control and format
                    // characters removed, bounded - long enough for the URI of a namespace to stay whole
                    constexpr int MAXIMUM_QUOTED_NAMESPACE_LENGTH = 256;
                    namespaceName = PDFDocumentToolParameterDefinition::sanitizeForMessage(namespaceName, MAXIMUM_QUOTED_NAMESPACE_LENGTH);
                    return refuse(errorText, namespaceName.isEmpty() ? PDFTranslationContext::tr("The tag is in a namespace without a name; its type can be changed to a standard type only.")
                                                                     : PDFTranslationContext::tr("The tag is in the namespace %1; its type can be changed to a standard type only.").arg(namespaceName));
                }

                element.type = *properties.type;
                setNamespaceOfType(model, element);
                isChanged = true;
            }

            setText(element.title, properties.title, &isChanged);
            setText(element.alternateText, properties.alternateText, &isChanged);
            setText(element.actualText, properties.actualText, &isChanged);
            setText(element.expandedText, properties.expandedText, &isChanged);
            setText(element.language, properties.language, &isChanged);
        }

        if (properties.isTableChanged() && !setTableProperties(model, state, id, properties, &isChanged, errorText))
        {
            return false;
        }

        if (isChanged)
        {
            model.m_elements[size_t(id)].isModified = true;
            model.m_isModified = true;
        }
        return true;
    }

    static bool applyEdit(Model& model, EditState& state, const Change& change, QString* errorText)
    {
        switch (change.action)
        {
            case Change::Action::CreateRoot:
                return createRoot(model, errorText);

            case Change::Action::AddElement:
                return addElement(model, change, errorText);

            case Change::Action::RemoveElement:
                return removeElement(model, state, change, errorText);

            case Change::Action::MoveElement:
                return moveElement(model, change, errorText);

            case Change::Action::SetElementProperties:
                return setElementProperties(model, state, change, errorText);

            case Change::Action::AttachContent:
                return attachContent(model, state, change, errorText);

            case Change::Action::AssignKey:
                return assignKey(model, change, errorText);

            default:
                break;
        }
        return true;
    }

    /// The /Headers of the model lose the identifiers of removed header cells (one pass over the elements): by
    /// the write rule of the table attributes - a list left empty removes the key, an attribute object left with
    /// /O alone is removed, an indirect object is copied. The headers a class gives are not cleaned.
    static void removeHeaderIdentifiers(Model& model, const std::set<QByteArray>& identifiers)
    {
        for (Element& element : model.m_elements)
        {
            if (element.isRemoved || !element.otherEntries.isDictionary() || !element.otherEntries.getDictionary()->hasKey("A"))
            {
                continue;
            }

            AttributeList list = parseAttributes(model, element.otherEntries.getDictionary()->get("A"));
            if (list.isTruncated)
            {
                continue;
            }

            bool isListChanged = false;
            for (AttributeItem& item : list.items)
            {
                if (item.table.isNull())
                {
                    continue;
                }

                const PDFObject headers = resolveAttribute(model, item.table.getDictionary()->get("Headers"));
                if (!headers.isArray())
                {
                    continue;
                }

                PDFArrayBuilder kept;
                const PDFArray* array = headers.getArray();
                for (size_t i = 0; i < array->getCount(); ++i)
                {
                    const PDFObject header = resolveAttribute(model, array->getItem(i));
                    if (!header.isString() || !identifiers.count(header.getString()))
                    {
                        kept.appendItem(array->getItem(i));
                    }
                }

                if (kept.getCount() == array->getCount())
                {
                    continue;
                }

                if (kept.isEmpty())
                {
                    item.table = createDictionaryWithout(item.table, { QByteArray("Headers") });
                }
                else
                {
                    PDFDictionaryBuilder builder(*item.table.getDictionary());
                    builder.setEntry(PDFInplaceOrMemoryString("Headers"), PDFObject::createArray(std::move(kept)));
                    item.table = PDFObject::createDictionary(std::move(builder));
                }
                item.isChanged = true;
                isListChanged = true;
            }

            if (isListChanged)
            {
                removeEmptyAttributeObjects(list);
                setOtherEntry(element, "A", createAttributes(list));
                element.isModified = true;
                model.m_isModified = true;
            }
        }
    }

    /// The end of a list of edits: what the removed elements leave behind
    static void finishEdits(Model& model, EditState& state)
    {
        if (state.removedElements.empty())
        {
            return;
        }

        // No item of an array of the parent tree names a removed element (a content the tree and /K disagree about)
        for (auto& itemOfKey : model.m_parentTree)
        {
            ParentTreeItem& item = itemOfKey.second;
            if (item.kind != ParentTreeItem::Kind::MarkedContentArray)
            {
                continue;
            }

            for (ElementId& element : item.elements)
            {
                if (element >= 0 && size_t(element) < model.m_elements.size() && model.m_elements[size_t(element)].isRemoved)
                {
                    element = -1;
                    item.isModified = true;
                }
            }
        }

        // The identifiers no element has any more
        if (!state.removedIdentifiers.empty())
        {
            for (const auto& item : findIdentifiers(model, state.removedIdentifiers))
            {
                state.removedIdentifiers.erase(item.first);
            }

            if (!state.removedIdentifiers.empty())
            {
                removeHeaderIdentifiers(model, state.removedIdentifiers);
            }
        }
    }

    // -------------------------------------------------------------------------------------------
    //  Fingerprint of the source
    // -------------------------------------------------------------------------------------------

    /// Most levels of indirect objects the walk of the fingerprint enters: an element and its /K
    /// array behind a reference are two levels, so twice the depth of the elements and a margin
    static constexpr int MAXIMUM_FINGERPRINT_DEPTH = 2 * Model::MAXIMUM_DEPTH + Model::MAXIMUM_NUMBER_TREE_DEPTH + 8;

    /// Most levels of direct objects hashed inside one object (deeper ones are one marker)
    static constexpr int MAXIMUM_HASHED_NESTING = 128;

    /// State of one computation of the fingerprint
    struct FingerprintWalk
    {
        explicit FingerprintWalk(const PDFObjectStorage* storage) :
            storage(storage),
            hash(QCryptographicHash::Sha256),
            walk(MAXIMUM_FINGERPRINT_DEPTH)
        {

        }

        const PDFObjectStorage* storage;
        QCryptographicHash hash;
        PDFObjectWalk walk;                                         ///< The one visited set of the walk
        std::deque<std::pair<PDFObjectReference, int>> pending;     ///< Entered objects to hash, with their depth
        std::set<PDFObjectReference> owners;                        ///< /Pg and /Stm: pages and streams, whose /StructParents counts
    };

    /// A key, whose reference leads out of the structure (a page, a content stream, an annotation
    /// or another object of the page): the reference is hashed, the object is not entered
    static bool isLeavingKey(const PDFInplaceOrMemoryString& key)
    {
        return key == "Pg" || key == "Stm" || key == "StmOwn" || key == "Obj";
    }

    /// Hashes a value; the references it holds are entered into the walk (\p isFollowed), the
    /// pages and streams of /Pg and /Stm are collected for their /StructParents
    static void hashValue(FingerprintWalk& walk, const PDFObject& object, int depth, int nesting, bool isFollowed)
    {
        QCryptographicHash& hash = walk.hash;
        if (nesting > MAXIMUM_HASHED_NESTING)
        {
            hash.addData(QByteArrayView("?"));
            return;
        }

        if (PDFContentHash::hashSimpleValue(hash, object))
        {
            return;
        }

        switch (object.getType())
        {
            case PDFObject::Type::Array:
            {
                const PDFArray* array = object.getArray();
                hash.addData(QByteArrayView("["));
                PDFContentHash::hashInteger(hash, qint64(array->getCount()));
                for (size_t i = 0; i < array->getCount(); ++i)
                {
                    hashValue(walk, array->getItem(i), depth, nesting + 1, isFollowed);
                }
                break;
            }

            case PDFObject::Type::Dictionary:
            case PDFObject::Type::Stream:
            {
                // The dictionary of a stream: its data are no part of the structure
                const PDFDictionary* dictionary = object.isStream() ? object.getStream()->getDictionary() : object.getDictionary();
                hash.addData(QByteArrayView(object.isStream() ? "s" : "<"));
                PDFContentHash::hashInteger(hash, qint64(dictionary->getCount()));
                for (size_t i = 0; i < dictionary->getCount(); ++i)
                {
                    const PDFInplaceOrMemoryString& key = dictionary->getKey(i);
                    const PDFObject& value = dictionary->getValue(i);
                    PDFContentHash::hashBytes(hash, key.getString());

                    const bool isLeaving = isLeavingKey(key);
                    if (isLeaving && value.isReference() && (key == "Pg" || key == "Stm"))
                    {
                        walk.owners.insert(value.getReference());
                    }
                    hashValue(walk, value, depth, nesting + 1, isFollowed && !isLeaving);
                }
                break;
            }

            case PDFObject::Type::Reference:
            {
                const PDFObjectReference reference = object.getReference();
                PDFContentHash::hashReference(hash, reference);
                if (isFollowed && walk.walk.enterReference(reference, depth + 1))
                {
                    walk.pending.emplace_back(reference, depth + 1);
                }
                break;
            }

            default:
                Q_ASSERT(false);
                break;
        }
    }

    /// The fingerprint of computeSourceFingerprint; an empty array, when it was canceled
    static QByteArray computeSourceFingerprint(const PDFDocument* document, const PDFOperationControl* control)
    {
        if (PDFOperationControl::isOperationCanceled(control))
        {
            return QByteArray();
        }

        const PDFObjectStorage* storage = document ? &document->getStorage() : nullptr;
        FingerprintWalk walk(storage);
        walk.hash.addData(QByteArrayView("PDF4QT structure fingerprint 1"));

        const PDFDictionary* trailer = storage ? storage->getDictionaryFromObject(storage->getTrailerDictionary()) : nullptr;
        const PDFDictionary* catalog = trailer ? storage->getDictionaryFromObject(trailer->get("Root")) : nullptr;
        if (!catalog)
        {
            walk.hash.addData(QByteArrayView("no catalog"));
            return walk.hash.result();
        }

        // The value of the entry, then every object reachable from it in the breadth first order
        // (the same document gives the same order), except through the keys, which leave the
        // structure; each object once
        walk.hash.addData(QByteArrayView("root"));
        hashValue(walk, catalog->get("StructTreeRoot"), 0, 0, true);

        while (!walk.pending.empty())
        {
            if (PDFOperationControl::isOperationCanceled(control))
            {
                return QByteArray();
            }

            const PDFObjectReference reference = walk.pending.front().first;
            const int depth = walk.pending.front().second;
            walk.pending.pop_front();

            walk.hash.addData(QByteArrayView("object"));
            PDFContentHash::hashReference(walk.hash, reference);
            hashValue(walk, storage->getObject(reference), depth, 0, true);
        }

        // /StructParents of the pages and streams (Table 359): it gives the key of their content
        walk.hash.addData(QByteArrayView("owners"));
        PDFContentHash::hashInteger(walk.hash, qint64(walk.owners.size()));
        for (const PDFObjectReference& owner : walk.owners)
        {
            PDFContentHash::hashReference(walk.hash, owner);
            const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(owner));
            hashValue(walk, dictionary ? storage->getObject(dictionary->get("StructParents")) : PDFObject(), 0, 0, false);
        }

        // A walk stopped by its limits is a fingerprint of its own
        PDFContentHash::hashInteger(walk.hash, walk.walk.isLimitReached() ? 1 : 0);
        return walk.hash.result();
    }
};

quint64 PDFContentStructureModel::allocateVersion()
{
    static std::atomic<quint64> counter{ 0 };
    return ++counter;
}

/// The indexes of the names of the elements of one model (PDFContentStructureModel::getIdentifierIndex). Immutable,
/// once it is built; shared by the threads, which read the model.
struct PDFContentStructureIdentifierIndex
{
    std::map<PDFObjectReference, PDFContentStructureElementId> objects;   ///< The object of the document -> the least element with it (a removed one too)
    std::vector<PDFContentStructureElementId> newElements;                 ///< The elements without an object, the root aside, ascending ("tag:new<k>" is the item k - 1)
    std::map<QByteArray, PDFContentStructureElementId> identifiers;        ///< /ID -> the least element with it, which is not removed

    /// The elements, which the passes building the indexes visited (PDFContentStructureModel::getIndexedElementCount)
    static inline std::atomic<quint64> indexedElementCount = 0;
};

quint64 PDFContentStructureModel::getIndexedElementCount()
{
    return PDFContentStructureIdentifierIndex::indexedElementCount.load(std::memory_order_relaxed);
}

std::shared_ptr<const PDFContentStructureIdentifierIndex> PDFContentStructureModel::getIdentifierIndex() const
{
    std::lock_guard<std::mutex> lock(m_identifierIndex.mutex);
    if (!m_identifierIndex.index)
    {
        // One pass over the elements
        auto index = std::make_shared<PDFContentStructureIdentifierIndex>();
        for (size_t i = 1; i < m_elements.size(); ++i)
        {
            const PDFContentStructureElement& element = m_elements[i];
            if (element.reference.isValid())
            {
                index->objects.emplace(element.reference, element.id);
            }
            else
            {
                index->newElements.push_back(element.id);
            }

            if (!element.isRemoved && element.elementId.has_value())
            {
                index->identifiers.emplace(*element.elementId, element.id);
            }
        }

        PDFContentStructureIdentifierIndex::indexedElementCount.fetch_add(m_elements.size(), std::memory_order_relaxed);
        m_identifierIndex.index = std::move(index);
    }
    return m_identifierIndex.index;
}

PDFContentStructureModelPointer PDFContentStructureModel::read(const PDFDocument* document, const PDFOperationControl* control)
{
    if (PDFOperationControl::isOperationCanceled(control))
    {
        return nullptr;
    }

    std::shared_ptr<PDFContentStructureModel> model = std::make_shared<PDFContentStructureModel>();
    if (document && !PDFContentStructureModelHelper::read(document, control, *model))
    {
        return nullptr;
    }

    // A walk of its own over the same objects (the reading does not hash what it reads): the
    // fingerprint is defined once, by computeSourceFingerprint
    model->m_sourceFingerprint = PDFContentStructureModelHelper::computeSourceFingerprint(document, control);
    if (model->m_sourceFingerprint.isEmpty())
    {
        return nullptr;
    }

    return model;
}

bool PDFContentStructureModel::isEmpty() const
{
    return m_elements.empty();
}

const std::vector<PDFContentStructureElement>& PDFContentStructureModel::getElements() const
{
    return m_elements;
}

const PDFContentStructureElement* PDFContentStructureModel::getElement(PDFContentStructureElementId id) const
{
    if (id < 0 || size_t(id) >= m_elements.size())
    {
        return nullptr;
    }

    return &m_elements[size_t(id)];
}

const std::map<PDFInteger, PDFContentParentTreeItem>& PDFContentStructureModel::getParentTree() const
{
    return m_parentTree;
}

PDFInteger PDFContentStructureModel::getNextParentTreeKey() const
{
    // ISO 32000-2, Table 354: "an integer greater than any key in the parent tree"
    PDFInteger nextKey = qMax<PDFInteger>(m_nextParentTreeKey, 0);
    PDFInteger largestKey = m_largestUsedKey;
    if (!m_parentTree.empty())
    {
        largestKey = qMax(largestKey, m_parentTree.rbegin()->first);
    }

    // Stage E5: also above the keys the pages and their annotations carry (Table 359), which the parent tree may
    // not have (a document, whose tags were removed and whose pages kept their keys)
    if (largestKey >= nextKey)
    {
        nextKey = largestKey < std::numeric_limits<PDFInteger>::max() ? largestKey + 1 : largestKey;
    }

    return nextKey;
}

PDFContentStructureElementId PDFContentStructureModel::getElementOfMarkedContent(PDFInteger structuralParentKey, PDFInteger mcid) const
{
    const PDFContentParentTreeItem* item = PDFContentStructureModelHelper::getContentArray(*this, structuralParentKey);
    if (!item || mcid < 0 || size_t(mcid) >= item->elements.size())
    {
        return -1;
    }

    return item->elements[size_t(mcid)];
}

PDFInteger PDFContentStructureModel::allocateMarkedContentId(PDFInteger structuralParentKey, PDFInteger largestUsedInContent) const
{
    PDFInteger largest = qMax<PDFInteger>(largestUsedInContent, -1);

    // The array of the parent tree is indexed by the identifier (ISO 32000-2, 14.7.5.4): every
    // index up to its length is used, also the one of a null
    const PDFContentParentTreeItem* item = PDFContentStructureModelHelper::getContentArray(*this, structuralParentKey);
    const PDFInteger size = item ? PDFInteger(item->elements.size()) : 0;
    largest = qMax(largest, size - 1);

    // An identifier a child of an element names is used, though the array is shorter
    auto itLargest = m_largestChildContentId.find(structuralParentKey);
    if (itLargest != m_largestChildContentId.end())
    {
        largest = qMax(largest, itLargest->second);
    }

    if (largest >= MAXIMUM_MARKED_CONTENT_ID)
    {
        return -1;
    }

    const PDFInteger mcid = largest + 1;
    if (item && mcid - size > PDFContentStructureModelHelper::MAXIMUM_MARKED_CONTENT_GAP)
    {
        return -1;
    }

    return mcid;
}

const std::vector<QString>& PDFContentStructureModel::getIssues() const
{
    return m_issues;
}

std::vector<PDFInteger> PDFContentStructureModel::getReadingOrder(PDFInteger structuralParentKey) const
{
    std::vector<PDFInteger> result;
    if (m_elements.empty() || structuralParentKey < 0)
    {
        return result;
    }

    // Depth first without recursion; an element is entered once, whatever a later stage makes
    // of the tree, so the walk ends
    std::set<PDFInteger> listed;
    std::vector<bool> entered(m_elements.size(), false);
    std::vector<std::pair<PDFContentStructureElementId, size_t>> stack;
    stack.emplace_back(PDFContentStructureElementId(0), size_t(0));
    entered[0] = true;

    while (!stack.empty())
    {
        const PDFContentStructureElement& element = m_elements[size_t(stack.back().first)];
        const size_t index = stack.back().second;

        if (index >= element.children.size())
        {
            stack.pop_back();
            continue;
        }

        ++stack.back().second;
        const PDFContentStructureChild& child = element.children[index];

        if (child.kind == PDFContentStructureChild::Kind::Element)
        {
            if (child.element >= 0 && size_t(child.element) < m_elements.size() && !entered[size_t(child.element)])
            {
                entered[size_t(child.element)] = true;
                stack.emplace_back(child.element, size_t(0));
            }
        }
        else if (PDFContentStructureModelHelper::isContentKind(child) &&
                 PDFContentStructureModelHelper::isMarkedContentId(child.mcid) &&
                 PDFContentStructureModelHelper::getStructuralParentKey(*this, element, child) == structuralParentKey &&
                 listed.insert(child.mcid).second)
        {
            result.push_back(child.mcid);
        }
    }

    return result;
}

PDFContentStructureChange PDFContentStructureModel::getChangeForDelete(PDFInteger structuralParentKey, PDFInteger mcid, bool isSequenceEmptyAfterwards) const
{
    if (!isSequenceEmptyAfterwards)
    {
        return PDFContentStructureModelHelper::createChange(*this, PDFContentStructureChange::Action::None, structuralParentKey, mcid);
    }

    return PDFContentStructureModelHelper::createRemoval(*this, structuralParentKey, mcid);
}

PDFContentStructureChange PDFContentStructureModel::getChangeForMoveOut(PDFInteger structuralParentKey, PDFInteger mcid, bool isOnlyContent, bool isInMiddle, PDFInteger largestUsedInContent) const
{
    if (isOnlyContent)
    {
        // Nothing stays in the sequence: it ends as with a deletion, and the node has no tag
        return PDFContentStructureModelHelper::createRemoval(*this, structuralParentKey, mcid);
    }

    if (!isInMiddle)
    {
        // The first or the last node only leaves the wrap: the sequence goes on without it
        return PDFContentStructureModelHelper::createChange(*this, PDFContentStructureChange::Action::Untag, structuralParentKey, mcid);
    }

    return PDFContentStructureModelHelper::createSplit(*this, structuralParentKey, mcid, largestUsedInContent);
}

PDFContentStructureChange PDFContentStructureModel::getChangeForReorder(PDFInteger structuralParentKey, PDFInteger mcid, bool isOnlyContent, PDFInteger largestUsedInContent) const
{
    if (isOnlyContent)
    {
        return PDFContentStructureModelHelper::createChange(*this, PDFContentStructureChange::Action::KeepWithWrap, structuralParentKey, mcid);
    }

    return PDFContentStructureModelHelper::createSplit(*this, structuralParentKey, mcid, largestUsedInContent);
}

PDFContentStructureModelPointer PDFContentStructureModel::applied(const std::vector<PDFContentStructureChange>& changes) const
{
    return applied(changes, nullptr);
}

PDFContentStructureModelPointer PDFContentStructureModel::applied(const std::vector<PDFContentStructureChange>& changes, PDFContentStructureDifference* difference) const
{
    std::shared_ptr<PDFContentStructureModel> model = std::make_shared<PDFContentStructureModel>(*this);

    // The children of the removed sequences are removed together, before a split looks for its
    // child and at the end: the result is the one of the changes applied one at a time
    PDFContentStructureModelHelper::RemovalBatch removals;

    for (const PDFContentStructureChange& change : changes)
    {
        switch (change.action)
        {
            case PDFContentStructureChange::Action::RemoveSequence:
                PDFContentStructureModelHelper::removeSequence(*model, change, removals);
                break;

            case PDFContentStructureChange::Action::SplitSequence:
                PDFContentStructureModelHelper::applyRemovals(*model, removals);
                PDFContentStructureModelHelper::splitSequence(*model, change);
                break;

            case PDFContentStructureChange::Action::None:
            case PDFContentStructureChange::Action::Untag:
            case PDFContentStructureChange::Action::KeepWithWrap:
            case PDFContentStructureChange::Action::Refused:
                // The structure stays as it is
                break;

            case PDFContentStructureChange::Action::CreateRoot:
            case PDFContentStructureChange::Action::AddElement:
            case PDFContentStructureChange::Action::RemoveElement:
            case PDFContentStructureChange::Action::MoveElement:
            case PDFContentStructureChange::Action::SetElementProperties:
            case PDFContentStructureChange::Action::AttachContent:
            case PDFContentStructureChange::Action::AssignKey:
                // Stage E5: applied only by applied(changes, difference, errorText), which may refuse the
                // list; a list with such an edit never comes here from a command (the engine calls the
                // other function for it), and here the edit is left out
                break;
        }
    }

    PDFContentStructureModelHelper::applyRemovals(*model, removals);

    // A new version, also when nothing changed (a model made by applied is a version of its own)
    model->m_version = allocateVersion();

    if (difference)
    {
        PDFContentStructureModelHelper::computeDifference(*this, *model, *difference);
        difference->m_versionBefore = m_version;
        difference->m_versionAfter = model->m_version;
    }

    return model;
}

// ---- Stage E5: the edits of the structure commands (pdfcontentstructure.h, "Stage E5: the structure commands") ----

PDFContentStructureModelPointer PDFContentStructureModel::applied(const std::vector<PDFContentStructureChange>& changes, PDFContentStructureDifference* difference, QString* errorText) const
{
    using Helper = PDFContentStructureModelHelper;

    // A list without an edit of stage E5 is the list of a command of stage E0: never refused
    if (!Helper::hasStructureEdit(changes))
    {
        return applied(changes, difference);
    }

    QString text;
    if (!isComplete())
    {
        text = m_elements.empty() ? PDFTranslationContext::tr("The tags of the document cannot be read.") : Helper::getIncompleteText();
    }

    std::shared_ptr<PDFContentStructureModel> model;
    if (text.isEmpty())
    {
        model = std::make_shared<PDFContentStructureModel>(*this);

        // In the order of the list: the children of the removed sequences are removed before an edit looks at
        // the elements (see applied(changes, difference))
        Helper::RemovalBatch removals;
        Helper::EditState state;
        for (const PDFContentStructureChange& change : changes)
        {
            switch (change.action)
            {
                case PDFContentStructureChange::Action::RemoveSequence:
                    Helper::removeSequence(*model, change, removals);
                    break;

                case PDFContentStructureChange::Action::SplitSequence:
                    Helper::applyRemovals(*model, removals);
                    Helper::splitSequence(*model, change);
                    break;

                case PDFContentStructureChange::Action::None:
                case PDFContentStructureChange::Action::Untag:
                case PDFContentStructureChange::Action::KeepWithWrap:
                case PDFContentStructureChange::Action::Refused:
                    break;

                case PDFContentStructureChange::Action::CreateRoot:
                case PDFContentStructureChange::Action::AddElement:
                case PDFContentStructureChange::Action::RemoveElement:
                case PDFContentStructureChange::Action::MoveElement:
                case PDFContentStructureChange::Action::SetElementProperties:
                case PDFContentStructureChange::Action::AttachContent:
                case PDFContentStructureChange::Action::AssignKey:
                    Helper::applyRemovals(*model, removals);
                    if (!Helper::applyEdit(*model, state, change, &text))
                    {
                        model = nullptr;
                    }
                    break;
            }

            if (!model)
            {
                break;
            }
        }

        if (model)
        {
            Helper::applyRemovals(*model, removals);
            Helper::finishEdits(*model, state);
        }
    }

    if (!model)
    {
        if (errorText)
        {
            *errorText = text;
        }
        return nullptr;
    }

    model->m_version = allocateVersion();

    // The model is edited by a structure command, when the list has changed something (a list, which changes nothing,
    // gives an empty difference - a command tells by it, that there is nothing to do)
    PDFContentStructureDifference ownDifference;
    PDFContentStructureDifference& usedDifference = difference ? *difference : ownDifference;
    Helper::computeDifference(*this, *model, usedDifference);
    if (!usedDifference.isEmpty())
    {
        model->m_isEdited = true;
        usedDifference.m_after.isEdited = true;
    }
    usedDifference.m_versionBefore = m_version;
    usedDifference.m_versionAfter = model->m_version;

    return model;
}

bool PDFContentStructureModel::isValidTypeName(const QByteArray& name)
{
    if (name.isEmpty() || name.size() > MAXIMUM_TYPE_LENGTH)
    {
        return false;
    }

    for (const char character : name)
    {
        if (character < 0x21 || character > 0x7E)
        {
            return false;
        }

        switch (character)
        {
            case '(':
            case ')':
            case '<':
            case '>':
            case '[':
            case ']':
            case '{':
            case '}':
            case '/':
            case '%':
            case '#':
                return false;

            default:
                break;
        }
    }

    return true;
}

bool PDFContentStructureModel::isContentRegular(PDFInteger structuralParentKey, PDFInteger mcid) const
{
    return getElementOfMarkedContent(structuralParentKey, mcid) >= 0 && !m_irregularContent.count(ContentKey(structuralParentKey, mcid)) && !m_sharedKeys.count(structuralParentKey);
}

PDFInteger PDFContentStructureModel::getStructuralParentKey(PDFObjectReference page) const
{
    auto itAssigned = m_assignedKeys.find(page);
    if (itAssigned != m_assignedKeys.cend())
    {
        return itAssigned->second;
    }

    auto it = m_structuralParentKeys.find(page);
    return it != m_structuralParentKeys.cend() ? it->second : -1;
}

PDFContentStructureElementId PDFContentStructureModel::getElementByIdentifier(const QByteArray& identifier) const
{
    // The root has no /ID the model reads (its entries are kept as they are)
    const std::shared_ptr<const PDFContentStructureIdentifierIndex> index = getIdentifierIndex();
    auto it = index->identifiers.find(identifier);
    return it != index->identifiers.cend() ? it->second : -1;
}

PDFContentTableAttributes PDFContentStructureModel::getTableAttributes(PDFContentStructureElementId element) const
{
    return PDFContentStructureModelHelper::getTableAttributes(*this, element);
}

std::vector<PDFContentStructureElementId> PDFContentStructureModel::getTableHeaderCells(PDFContentStructureElementId table) const
{
    std::vector<PDFContentStructureElementId> result;
    if (!PDFContentStructureModelHelper::isElement(*this, table) || table == 0 || !PDFContentStructureTypes::isTable(m_elements[size_t(table)].standardType))
    {
        return result;
    }

    // Depth first in the order of /K, without recursion, each element once; a table below is not entered: its
    // cells belong to it
    size_t visitedCount = 0;
    std::set<PDFContentStructureElementId> visited = { table };
    std::vector<std::pair<PDFContentStructureElementId, int>> stack = { std::make_pair(table, 0) };
    while (!stack.empty() && visitedCount < MAXIMUM_TABLE_CELLS)
    {
        const PDFContentStructureElementId current = stack.back().first;
        const int level = stack.back().second;
        stack.pop_back();
        ++visitedCount;

        const PDFContentStructureElement& element = m_elements[size_t(current)];
        if (current != table)
        {
            if (PDFContentStructureTypes::isTable(element.standardType))
            {
                continue;
            }

            if (PDFContentStructureTypes::isTableHeaderCell(element.standardType))
            {
                result.push_back(current);
            }
        }

        if (level >= MAXIMUM_DEPTH)
        {
            continue;
        }

        for (auto it = element.children.crbegin(); it != element.children.crend(); ++it)
        {
            if (it->kind == PDFContentStructureChild::Kind::Element && PDFContentStructureModelHelper::isElement(*this, it->element) && visited.insert(it->element).second)
            {
                stack.emplace_back(it->element, level + 1);
            }
        }
    }

    return result;
}

std::pair<PDFInteger, PDFInteger> PDFContentStructureModel::getAddedAndRemovedElementCounts() const
{
    PDFInteger added = 0;
    PDFInteger removed = 0;
    for (const PDFContentStructureElement& element : m_elements)
    {
        if (element.id <= 0)
        {
            continue;
        }

        if (element.isRemoved)
        {
            removed += element.reference.isValid() ? 1 : 0;
        }
        else if (!element.reference.isValid())
        {
            ++added;
        }
    }

    return std::make_pair(added, removed);
}

QString PDFContentStructureModel::getElementText(PDFContentStructureElementId element) const
{
    const PDFContentStructureElement* data = getElement(element);
    if (!data)
    {
        return QString();
    }

    if (element == 0)
    {
        return QStringLiteral("root");
    }

    if (!data->reference.isValid())
    {
        // The number of the new element: the elements without an object before it, the root aside, + 1
        const std::shared_ptr<const PDFContentStructureIdentifierIndex> index = getIdentifierIndex();
        const auto it = std::lower_bound(index->newElements.cbegin(), index->newElements.cend(), element);
        return QStringLiteral("tag:new%1").arg(qlonglong(it - index->newElements.cbegin()) + 1);
    }

    if (data->reference.generation == 0)
    {
        return QStringLiteral("tag:%1").arg(data->reference.objectNumber);
    }
    return QStringLiteral("tag:%1:%2").arg(data->reference.objectNumber).arg(data->reference.generation);
}

PDFContentStructureElementId PDFContentStructureModel::parseElementText(const QString& text) const
{
    if (text == QLatin1String("root"))
    {
        return (!m_elements.empty() && !m_elements.front().isRemoved) ? 0 : -1;
    }

    const QLatin1String prefix("tag:");
    if (!text.startsWith(prefix))
    {
        return -1;
    }

    const QString name = text.mid(prefix.size());
    const QLatin1String newPrefix("new");
    if (name.startsWith(newPrefix))
    {
        bool isNumber = false;
        const qlonglong newIndex = name.mid(newPrefix.size()).toLongLong(&isNumber);
        if (!isNumber || newIndex < 1)
        {
            return -1;
        }

        const std::shared_ptr<const PDFContentStructureIdentifierIndex> index = getIdentifierIndex();
        if (newIndex > qlonglong(index->newElements.size()))
        {
            return -1;
        }

        const PDFContentStructureElement& element = m_elements[size_t(index->newElements[size_t(newIndex - 1)])];
        return element.isRemoved ? -1 : element.id;
    }

    const QStringList parts = name.split(QLatin1Char(':'));
    if (parts.size() < 1 || parts.size() > 2)
    {
        return -1;
    }

    bool isObjectNumber = false;
    bool isGeneration = true;
    const qlonglong objectNumber = parts[0].toLongLong(&isObjectNumber);
    const qlonglong generation = parts.size() == 2 ? parts[1].toLongLong(&isGeneration) : 0;
    if (!isObjectNumber || !isGeneration || objectNumber < 1 || generation < 0 || (parts.size() == 2 && generation == 0))
    {
        // "tag:12:0" is not the name getElementText gives: one element has one name
        return -1;
    }

    const std::shared_ptr<const PDFContentStructureIdentifierIndex> index = getIdentifierIndex();
    auto it = index->objects.find(PDFObjectReference(objectNumber, generation));
    if (it == index->objects.cend())
    {
        return -1;
    }

    return m_elements[size_t(it->second)].isRemoved ? -1 : it->second;
}

PDFContentStructureModelPointer PDFContentStructureModel::reverted(const PDFContentStructureDifference& difference) const
{
    if (m_elements.size() != difference.m_after.elementCount)
    {
        return nullptr;
    }

    std::shared_ptr<PDFContentStructureModel> model = std::make_shared<PDFContentStructureModel>(*this);
    PDFContentStructureModelHelper::applyState(*model, difference.m_before, difference.m_touchedContents);
    // The version it reproduces (a difference, which applied did not make, has none: a new one)
    model->m_version = (difference.m_versionBefore != 0) ? difference.m_versionBefore : allocateVersion();
    return model;
}

PDFContentStructureModelPointer PDFContentStructureModel::reapplied(const PDFContentStructureDifference& difference) const
{
    if (m_elements.size() != difference.m_before.elementCount)
    {
        return nullptr;
    }

    std::shared_ptr<PDFContentStructureModel> model = std::make_shared<PDFContentStructureModel>(*this);
    PDFContentStructureModelHelper::applyState(*model, difference.m_after, difference.m_touchedContents);
    model->m_version = (difference.m_versionAfter != 0) ? difference.m_versionAfter : allocateVersion();
    return model;
}

bool PDFContentStructureModel::isEqual(const PDFContentStructureModel& other) const
{
    using Helper = PDFContentStructureModelHelper;

    if (m_elements.size() != other.m_elements.size() || m_parentTree.size() != other.m_parentTree.size() ||
        m_nextParentTreeKey != other.m_nextParentTreeKey || m_issues != other.m_issues || m_structureTreeRoot != other.m_structureTreeRoot ||
        m_isModified != other.m_isModified || m_isComplete != other.m_isComplete || m_isRootUnreadable != other.m_isRootUnreadable || m_singleChildElements != other.m_singleChildElements ||
        m_foreignParentTreeItems != other.m_foreignParentTreeItems || m_structuralParentKeys != other.m_structuralParentKeys ||
        m_irregularContent != other.m_irregularContent || m_largestChildContentId != other.m_largestChildContentId ||
        m_sourceFingerprint != other.m_sourceFingerprint || m_assignedKeys != other.m_assignedKeys || m_isEdited != other.m_isEdited ||
        m_pageKeys != other.m_pageKeys || m_sharedKeys != other.m_sharedKeys || m_largestUsedKey != other.m_largestUsedKey ||
        m_reservedIdentifiers != other.m_reservedIdentifiers || m_namespaces != other.m_namespaces || m_namespace2 != other.m_namespace2)
    {
        return false;
    }

    for (size_t i = 0; i < m_elements.size(); ++i)
    {
        const PDFContentStructureElementId id = PDFContentStructureElementId(i);
        if (!Helper::isEqualElement(m_elements[i], other.m_elements[i]) ||
            !Helper::isEqualForeignChildren(Helper::getForeignChildren(*this, id), Helper::getForeignChildren(other, id)))
        {
            return false;
        }
    }

    // A foreign child of an identifier, which is no element (never made by the reading)
    for (const auto& foreignChildren : m_foreignChildren)
    {
        if (size_t(foreignChildren.first) >= m_elements.size() && !Helper::isEqualForeignChildren(&foreignChildren.second, Helper::getForeignChildren(other, foreignChildren.first)))
        {
            return false;
        }
    }
    for (const auto& foreignChildren : other.m_foreignChildren)
    {
        if (size_t(foreignChildren.first) >= m_elements.size() && !Helper::isEqualForeignChildren(Helper::getForeignChildren(*this, foreignChildren.first), &foreignChildren.second))
        {
            return false;
        }
    }

    auto itOther = other.m_parentTree.cbegin();
    for (const auto& item : m_parentTree)
    {
        if (item.first != itOther->first || !Helper::isEqualParentTreeItem(item.second, itOther->second))
        {
            return false;
        }
        ++itOther;
    }

    return true;
}

PDFContentStructureModelPointer PDFContentStructureModel::withoutChangesOfKeys(const PDFContentStructureModel& original, const std::set<PDFInteger>& structuralParentKeys, QString* errorText) const
{
    return PDFContentStructureModelHelper::withoutChangesOfKeys(*this, original, structuralParentKeys, errorText);
}

bool PDFContentStructureModel::isModified() const
{
    return m_isModified;
}

const QByteArray& PDFContentStructureModel::getSourceFingerprint() const
{
    return m_sourceFingerprint;
}

QByteArray PDFContentStructureModel::computeSourceFingerprint(const PDFDocument* document, const PDFOperationControl* control)
{
    return PDFContentStructureModelHelper::computeSourceFingerprint(document, control);
}

bool PDFContentStructureDifference::isEmpty() const
{
    return m_before.elements.empty() && m_before.parentTree.empty() && m_touchedContents.empty() && m_before.largestChildContentId.empty() &&
           m_before.structuralParentKeys.empty() && m_before.assignedKeys.empty() &&
           m_before.elementCount == m_after.elementCount && m_before.nextParentTreeKey == m_after.nextParentTreeKey && m_before.isModified == m_after.isModified;
}

size_t PDFContentStructureDifference::getElementCount() const
{
    return m_before.elements.size();
}

size_t PDFContentStructureDifference::getParentTreeItemCount() const
{
    return m_before.parentTree.size();
}

}   // namespace pdf
