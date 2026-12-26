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

#include "pdfoptionalcontentwriter.h"

#include "pdfcontentcommands_layers.h"
#include "pdfcontenteditsession.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"

#include <algorithm>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace pdf
{

// The contract is the head of pdfoptionalcontentwriter.h (contract 7).

/// The changes of the dictionaries of /OCProperties: every dictionary is changed key by key (never written anew)
class PDFOptionalContentWriterHelper
{
public:
    PDFOptionalContentWriterHelper() = delete;

    using Objects = std::map<PDFObjectReference, PDFObject>;
    using Items = std::vector<PDFObject>;

    /// A dictionary being changed: an indirect object (its reference) or a direct value of its holder
    struct Holder
    {
        PDFObjectReference reference;   ///< Valid: the dictionary is an indirect object
        PDFDictionaryBuilder builder;
        bool isChanged = false;

        PDFObject toObject() const { return PDFObject::createDictionary(PDFDictionaryBuilder(builder)); }
    };

    /// An object as the session sees it, with the objects of this computation first
    static PDFObject getObject(const PDFContentEditSession* session, const Objects& objects, const PDFObject& object)
    {
        if (object.isReference())
        {
            auto it = objects.find(object.getReference());
            if (it != objects.cend())
            {
                return it->second;
            }
            return session->getObject(object);
        }
        return object;
    }

    /// The items of an array (a direct array, or a reference to one); no value, when it is no array
    static std::optional<Items> getItems(const PDFContentEditSession* session, const Objects& objects, const PDFObject& object)
    {
        const PDFObject value = getObject(session, objects, object);
        if (!value.isArray())
        {
            return std::nullopt;
        }

        Items items;
        const PDFArray* array = value.getArray();
        items.reserve(array->getCount());
        for (size_t i = 0; i < array->getCount(); ++i)
        {
            items.push_back(array->getItem(i));
        }
        return items;
    }

    static PDFObject createArray(const Items& items)
    {
        PDFArrayBuilder array;
        for (const PDFObject& item : items)
        {
            array.appendItem(item);
        }
        return PDFObject::createArray(std::move(array));
    }

    static bool isReferenceTo(const PDFObject& object, PDFObjectReference reference)
    {
        return object.isReference() && object.getReference() == reference;
    }

    static bool contains(const Items& items, PDFObjectReference reference)
    {
        return std::any_of(items.cbegin(), items.cend(), [reference](const PDFObject& item) { return isReferenceTo(item, reference); });
    }

    static bool remove(Items* items, PDFObjectReference reference)
    {
        const size_t count = items->size();
        items->erase(std::remove_if(items->begin(), items->end(), [reference](const PDFObject& item) { return isReferenceTo(item, reference); }), items->end());
        return items->size() != count;
    }

    static QByteArray getName(const PDFContentEditSession* session, const Objects& objects, const PDFObject& object)
    {
        const PDFObject value = getObject(session, objects, object);
        return value.isName() ? value.getString() : QByteArray();
    }

    /// Loads a dictionary of a key of a holder: \p isDirect gets whether it is a direct value; false for a value,
    /// which is no dictionary (a missing key gives an empty dictionary)
    static bool load(const PDFContentEditSession* session, const Objects& objects, const PDFObject& value, Holder* holder)
    {
        *holder = Holder();
        if (value.isNull())
        {
            return true;
        }

        const PDFObject dictionary = getObject(session, objects, value);
        if (dictionary.isNull() && value.isReference())
        {
            // A reference to nothing is a missing value (ISO 32000-2, 7.3.10)
            return true;
        }
        if (!dictionary.isDictionary())
        {
            return false;
        }

        holder->reference = value.isReference() ? value.getReference() : PDFObjectReference();
        holder->builder = PDFDictionaryBuilder(*dictionary.getDictionary());
        return true;
    }

    /// An array of a key of a dictionary: its items, or none, when the key is missing or no array
    static std::optional<Items> getArray(const PDFContentEditSession* session, const Objects& objects, const Holder& holder, const char* key)
    {
        return getItems(session, objects, holder.builder.get(key));
    }

    static void setArray(Holder* holder, const char* key, const Items& items)
    {
        holder->builder.setEntry(PDFInplaceOrMemoryString(key), createArray(items));
        holder->isChanged = true;
    }

    /// Removes a group from an array of a dictionary (an emptied array stays as [])
    static void removeFromArray(const PDFContentEditSession* session, const Objects& objects, Holder* holder, const char* key, PDFObjectReference group)
    {
        std::optional<Items> items = getArray(session, objects, *holder, key);
        if (items && remove(&*items, group))
        {
            setArray(holder, key, *items);
        }
    }

    /// The tree of the model as the arrays of /Order (contract 7, "The order")
    static void writeOrder(const std::vector<PDFContentLayerOrderItem>& items, Items* result)
    {
        using Kind = PDFContentLayerOrderItem::Kind;
        for (const PDFContentLayerOrderItem& item : items)
        {
            switch (item.kind)
            {
                case Kind::Layer:
                {
                    result->push_back(PDFObject::createReference(item.layer));
                    if (!item.children.empty())
                    {
                        Items children;
                        writeOrder(item.children, &children);
                        result->push_back(createArray(children));
                    }
                    break;
                }

                case Kind::Label:
                {
                    Items children;
                    children.push_back(PDFObjectFactory::createTextString(item.label));
                    writeOrder(item.children, &children);
                    result->push_back(createArray(children));
                    break;
                }

                case Kind::List:
                {
                    Items children;
                    writeOrder(item.children, &children);
                    result->push_back(createArray(children));
                    break;
                }

                case Kind::Other:
                    result->push_back(item.object);
                    break;
            }
        }
    }

    static bool isEqualOrder(const std::vector<PDFContentLayerOrderItem>& left, const std::vector<PDFContentLayerOrderItem>& right)
    {
        if (left.size() != right.size())
        {
            return false;
        }
        for (size_t i = 0; i < left.size(); ++i)
        {
            const PDFContentLayerOrderItem& a = left[i];
            const PDFContentLayerOrderItem& b = right[i];
            if (a.kind != b.kind || a.layer != b.layer || a.label != b.label || a.isDuplicate != b.isDuplicate || a.object != b.object ||
                !isEqualOrder(a.children, b.children))
            {
                return false;
            }
        }
        return true;
    }

    /// Removes a group from a raw /Order tree of a configuration of /Configs (the rule of the model: the children of
    /// the group take its place, an emptied array without a label is removed, a label left alone stays). Each
    /// indirect array is entered once, the depth is bounded.
    /// \returns false, when the tree is deeper than the bound, or an indirect array met a second time (shared, a
    ///          cycle), which is kept as it is, names the group (R22-9): the change is refused
    static bool removeFromOrder(const PDFContentEditSession* session,
                                const Objects& objects,
                                const Items& items,
                                PDFObjectReference group,
                                int depth,
                                std::set<PDFObjectReference>* visited,
                                Items* result,
                                bool* isChanged)
    {
        for (size_t i = 0; i < items.size(); ++i)
        {
            const PDFObject& item = items[i];
            if (isReferenceTo(item, group))
            {
                *isChanged = true;
                if (i + 1 < items.size())
                {
                    // The array behind is entered here only, when it is the array of the sublayers; a label array
                    // behind the group is read by the next step (R22-9: not marked as visited by this look)
                    std::set<PDFObjectReference> lookahead = *visited;
                    const std::optional<Items> children = getNestedItems(session, objects, items[i + 1], &lookahead);
                    if (children && (children->empty() || !children->front().isString()))
                    {
                        *visited = std::move(lookahead);
                        if (depth + 1 > PDFContentLayersModel::MAXIMUM_ORDER_DEPTH)
                        {
                            return false;
                        }
                        bool isNestedChanged = false;
                        if (!removeFromOrder(session, objects, *children, group, depth + 1, visited, result, &isNestedChanged))
                        {
                            return false;
                        }
                        ++i;
                    }
                }
                continue;
            }

            const std::optional<Items> nested = getNestedItems(session, objects, item, visited);
            if (!nested)
            {
                // An indirect array met a second time is kept as it is: it must not name the group (R22-9)
                std::set<PDFObjectReference> sharedVisited;
                if (item.isReference() && isInArray(session, objects, item, group, &sharedVisited, depth))
                {
                    return false;
                }
                result->push_back(item);
                continue;
            }

            if (depth + 1 > PDFContentLayersModel::MAXIMUM_ORDER_DEPTH)
            {
                return false;
            }

            Items nestedResult;
            bool isNestedChanged = false;
            if (!removeFromOrder(session, objects, *nested, group, depth + 1, visited, &nestedResult, &isNestedChanged))
            {
                return false;
            }

            if (!isNestedChanged)
            {
                result->push_back(item);
            }
            else
            {
                *isChanged = true;
                if (!nestedResult.empty())
                {
                    result->push_back(createArray(nestedResult));
                }
            }
        }
        return true;
    }

    /// The group is named inside of an array of an /Order (directly or in a nested array), which is not rewritten: an
    /// indirect array met a second time (shared by two places of the tree, or a cycle) stays as it is, so a deleted
    /// group in it would stay in /Order (ISO 32000-2, 8.11.4.3, Table 99: /Order holds groups; fix wave E4, R22-9).
    /// One visited set for the walk, the depth bounded by MAXIMUM_ORDER_DEPTH.
    static bool isInArray(const PDFContentEditSession* session, const Objects& objects, const PDFObject& item, PDFObjectReference group, std::set<PDFObjectReference>* visited, int depth)
    {
        if (depth > PDFContentLayersModel::MAXIMUM_ORDER_DEPTH)
        {
            return false;
        }
        if (item.isReference() && !visited->insert(item.getReference()).second)
        {
            return false;
        }

        const std::optional<Items> items = getItems(session, objects, item);
        if (!items)
        {
            return false;
        }
        for (const PDFObject& child : *items)
        {
            if (isReferenceTo(child, group) || ((child.isReference() || child.isArray()) && isInArray(session, objects, child, group, visited, depth + 1)))
            {
                return true;
            }
        }
        return false;
    }

    /// An item of the order of the model, which is kept raw (Kind::Other: also an array read a second time), names
    /// the group inside of it (isInArray)
    static bool isInOtherItem(const PDFContentEditSession* session, const Objects& objects, const std::vector<PDFContentLayerOrderItem>& items, PDFObjectReference group)
    {
        for (const PDFContentLayerOrderItem& item : items)
        {
            if (item.kind == PDFContentLayerOrderItem::Kind::Other && (item.object.isReference() || item.object.isArray()))
            {
                std::set<PDFObjectReference> visited;
                if (isInArray(session, objects, item.object, group, &visited, 0))
                {
                    return true;
                }
            }
            if (isInOtherItem(session, objects, item.children, group))
            {
                return true;
            }
        }
        return false;
    }

    /// The items of a nested array of a raw /Order (an indirect array once: a second visit is not an array)
    static std::optional<Items> getNestedItems(const PDFContentEditSession* session, const Objects& objects, const PDFObject& item, std::set<PDFObjectReference>* visited)
    {
        if (item.isReference())
        {
            const PDFObject value = getObject(session, objects, item);
            if (!value.isArray() || !visited->insert(item.getReference()).second)
            {
                return std::nullopt;
            }
        }
        else if (!item.isArray())
        {
            return std::nullopt;
        }
        return getItems(session, objects, item);
    }

    /// /RBGroups: the group removed from each inner array, an emptied inner array removed
    static void removeFromRadioButtons(const PDFContentEditSession* session, const Objects& objects, Holder* configuration, PDFObjectReference group)
    {
        std::optional<Items> groups = getArray(session, objects, *configuration, "RBGroups");
        if (!groups)
        {
            return;
        }

        bool isChanged = false;
        Items result;
        for (const PDFObject& item : *groups)
        {
            std::optional<Items> inner = getItems(session, objects, item);
            if (inner && remove(&*inner, group))
            {
                isChanged = true;
                if (!inner->empty())
                {
                    result.push_back(createArray(*inner));
                }
                continue;
            }
            result.push_back(item);
        }

        if (isChanged)
        {
            setArray(configuration, "RBGroups", result);
        }
    }

    /// /AS: the group removed from /OCGs of each usage application dictionary (a dictionary stays, also emptied)
    static void removeFromUsageApplications(const PDFContentEditSession* session, Objects* objects, Holder* configuration, PDFObjectReference group)
    {
        std::optional<Items> applications = getArray(session, *objects, *configuration, "AS");
        if (!applications)
        {
            return;
        }

        bool isArrayChanged = false;
        for (PDFObject& item : *applications)
        {
            Holder application;
            if (!load(session, *objects, item, &application))
            {
                continue;
            }

            std::optional<Items> groups = getArray(session, *objects, application, "OCGs");
            if (groups && remove(&*groups, group))
            {
                setArray(&application, "OCGs", *groups);
                if (application.reference.isValid())
                {
                    (*objects)[application.reference] = application.toObject();
                }
                else
                {
                    item = application.toObject();
                    isArrayChanged = true;
                }
            }
        }

        if (isArrayChanged)
        {
            setArray(configuration, "AS", *applications);
        }
    }

    /// Removes a deleted group from a configuration dictionary: /ON, /OFF, /Locked, /RBGroups, /AS and - for the
    /// dictionaries of /Configs - the raw /Order
    static bool removeFromConfiguration(const PDFContentEditSession* session, Objects* objects, Holder* configuration, PDFObjectReference group, bool isOrderRaw)
    {
        for (const char* key : { "ON", "OFF", "Locked" })
        {
            removeFromArray(session, *objects, configuration, key, group);
        }
        removeFromRadioButtons(session, *objects, configuration, group);
        removeFromUsageApplications(session, objects, configuration, group);

        if (isOrderRaw)
        {
            const PDFObject& orderValue = configuration->builder.get("Order");
            std::optional<Items> order = getItems(session, *objects, orderValue);
            if (order)
            {
                std::set<PDFObjectReference> visited;
                if (orderValue.isReference())
                {
                    visited.insert(orderValue.getReference());
                }

                Items result;
                bool isChanged = false;
                if (!removeFromOrder(session, *objects, *order, group, 0, &visited, &result, &isChanged))
                {
                    return false;
                }
                if (isChanged)
                {
                    setArray(configuration, "Order", result);
                }
            }
        }
        return true;
    }

    /// The group is in /OCGs of a usage application dictionary of the event, whose /Category contains it; else it is
    /// appended to the first such dictionary, else a new dictionary is appended (contract 7, "/D /AS")
    static void addToUsageApplication(const PDFContentEditSession* session, Objects* objects, Holder* configuration, PDFObjectReference group, const char* event)
    {
        Items applications = getArray(session, *objects, *configuration, "AS").value_or(Items());

        std::optional<size_t> first;
        for (size_t i = 0; i < applications.size(); ++i)
        {
            Holder application;
            if (!load(session, *objects, applications[i], &application))
            {
                continue;
            }

            if (getName(session, *objects, application.builder.get("Event")) != event)
            {
                continue;
            }

            bool hasCategory = false;
            const PDFObject category = getObject(session, *objects, application.builder.get("Category"));
            if (category.isName())
            {
                hasCategory = category.getString() == event;
            }
            for (const PDFObject& item : getItems(session, *objects, category).value_or(Items()))
            {
                hasCategory = hasCategory || getName(session, *objects, item) == event;
            }
            if (!hasCategory)
            {
                continue;
            }

            const Items groups = getArray(session, *objects, application, "OCGs").value_or(Items());
            if (contains(groups, group))
            {
                return;
            }
            if (!first)
            {
                first = i;
            }
        }

        if (first)
        {
            Holder application;
            load(session, *objects, applications[*first], &application);
            Items groups = getArray(session, *objects, application, "OCGs").value_or(Items());
            groups.push_back(PDFObject::createReference(group));
            setArray(&application, "OCGs", groups);
            if (application.reference.isValid())
            {
                (*objects)[application.reference] = application.toObject();
                return;
            }
            applications[*first] = application.toObject();
        }
        else
        {
            PDFDictionaryBuilder application;
            application.addEntry(PDFInplaceOrMemoryString("Event"), PDFObject::createName(event));
            application.addEntry(PDFInplaceOrMemoryString("OCGs"), createArray({ PDFObject::createReference(group) }));
            application.addEntry(PDFInplaceOrMemoryString("Category"), createArray({ PDFObject::createName(event) }));
            applications.push_back(PDFObject::createDictionary(std::move(application)));
        }

        setArray(configuration, "AS", applications);
    }

    /// Sets the print or the export state of a group in its usage dictionary (contract 7, "The print and the export
    /// state"); false, when the group or its usage is no dictionary
    static bool setUsageState(const PDFContentEditSession* session,
                              Objects* objects,
                              PDFObjectReference groupReference,
                              const char* category,
                              const char* key,
                              PDFContentLayerUsageState state)
    {
        Holder group;
        if (!load(session, *objects, PDFObject::createReference(groupReference), &group) || !group.reference.isValid())
        {
            return false;
        }

        Holder usage;
        const PDFObject usageValue = group.builder.get("Usage");
        if (!load(session, *objects, usageValue, &usage))
        {
            return false;
        }

        Holder print;
        const PDFObject printValue = usage.builder.get(category);
        if (!load(session, *objects, printValue, &print))
        {
            return false;
        }
        const bool hasPrint = !printValue.isNull();

        if (state == PDFContentLayerUsageState::Unset)
        {
            if (!hasPrint || !print.builder.hasKey(key))
            {
                return true;
            }

            print.builder.removeEntry(key);
            if (print.builder.isEmpty())
            {
                usage.builder.removeEntry(category);
            }
            else if (print.reference.isValid())
            {
                (*objects)[print.reference] = print.toObject();
            }
            else
            {
                usage.builder.setEntry(PDFInplaceOrMemoryString(category), print.toObject());
            }
        }
        else
        {
            print.builder.setEntry(PDFInplaceOrMemoryString(key), PDFObject::createName(state == PDFContentLayerUsageState::On ? "ON" : "OFF"));
            if (print.reference.isValid())
            {
                (*objects)[print.reference] = print.toObject();
            }
            else
            {
                usage.builder.setEntry(PDFInplaceOrMemoryString(category), print.toObject());
            }
        }

        if (usage.reference.isValid())
        {
            (*objects)[usage.reference] = usage.toObject();
        }
        else
        {
            group.builder.setEntry(PDFInplaceOrMemoryString("Usage"), usage.toObject());
            (*objects)[group.reference] = group.toObject();
        }
        return true;
    }

    /// The version of the document: the larger of the header and of /Version of the catalog, as major * 10 + minor
    static int getVersion(const PDFContentEditSession* session, const Objects& objects, const Holder& catalog)
    {
        int version = 0;
        const PDFVersion& header = session->getDocument()->getInfo()->version;
        if (header.isValid())
        {
            version = header.major * 10 + header.minor;
        }

        const QByteArray name = getName(session, objects, catalog.builder.get("Version"));
        const QList<QByteArray> parts = name.split('.');
        if (parts.size() == 2)
        {
            bool isMajorOk = false;
            bool isMinorOk = false;
            const int major = parts[0].toInt(&isMajorOk);
            const int minor = parts[1].toInt(&isMinorOk);
            if (isMajorOk && isMinorOk && major >= 0 && minor >= 0 && minor < 10)
            {
                version = qMax(version, major * 10 + minor);
            }
        }
        return version;
    }

    /// Cleans a direct structure of an indirect object of the uses of a deleted group (contract 7, "the objects of
    /// PDFContentLayerUsage::Uses::cleanedObjects"); the depth is bounded as the pass, which found them
    static PDFObject clean(const PDFContentEditSession* session, const Objects& objects, const PDFObject& object, PDFObjectReference group, int depth, bool* isChanged)
    {
        if (depth > PDFContentLayerCommands::MAXIMUM_DIRECT_DEPTH)
        {
            return object;
        }

        if (object.isArray())
        {
            const PDFArray* array = object.getArray();
            Items items;
            bool isArrayChanged = false;
            for (size_t i = 0; i < array->getCount(); ++i)
            {
                items.push_back(clean(session, objects, array->getItem(i), group, depth + 1, &isArrayChanged));
            }
            if (!isArrayChanged)
            {
                return object;
            }
            *isChanged = true;
            return createArray(items);
        }

        const PDFDictionary* dictionary = object.isStream() ? object.getStream()->getDictionary() : (object.isDictionary() ? object.getDictionary() : nullptr);
        if (!dictionary)
        {
            return object;
        }

        PDFDictionaryBuilder builder(*dictionary);
        bool isDictionaryChanged = false;
        for (size_t i = 0; i < dictionary->getCount(); ++i)
        {
            const PDFObject& value = dictionary->getValue(i);
            if (value.isArray() || value.isDictionary())
            {
                bool isValueChanged = false;
                PDFObject cleaned = clean(session, objects, value, group, depth + 1, &isValueChanged);
                if (isValueChanged)
                {
                    builder.setEntry(PDFInplaceOrMemoryString(dictionary->getKey(i).getString()), std::move(cleaned));
                    isDictionaryChanged = true;
                }
            }
        }

        if (getName(session, objects, dictionary->get("Type")) == "OCMD")
        {
            // ISO 32000-2, 8.11.2.2: /OCGs without the group; an emptied value removes the key
            const PDFObject& groups = dictionary->get("OCGs");
            const PDFObject groupsValue = getObject(session, objects, groups);
            if (isReferenceTo(groups, group) || (groupsValue.isDictionary() && isReferenceTo(groups, group)))
            {
                builder.removeEntry("OCGs");
                isDictionaryChanged = true;
            }
            else if (groupsValue.isArray())
            {
                Items items = getItems(session, objects, groups).value_or(Items());
                if (remove(&items, group))
                {
                    if (items.empty())
                    {
                        builder.removeEntry("OCGs");
                    }
                    else
                    {
                        builder.setEntry(PDFInplaceOrMemoryString("OCGs"), createArray(items));
                    }
                    isDictionaryChanged = true;
                }
            }
        }

        if (getName(session, objects, dictionary->get("S")) == "SetOCGState")
        {
            // ISO 32000-2, 12.6.4.13: /State without the group; a state name followed by no group goes too
            std::optional<Items> state = getItems(session, objects, dictionary->get("State"));
            if (state && contains(*state, group))
            {
                Items result;
                std::optional<PDFObject> pendingName;
                for (const PDFObject& item : *state)
                {
                    if (item.isName())
                    {
                        pendingName = item;
                        continue;
                    }
                    if (isReferenceTo(item, group))
                    {
                        continue;
                    }
                    if (pendingName)
                    {
                        result.push_back(*pendingName);
                        pendingName.reset();
                    }
                    result.push_back(item);
                }
                builder.setEntry(PDFInplaceOrMemoryString("State"), createArray(result));
                isDictionaryChanged = true;
            }
        }

        if (!isDictionaryChanged)
        {
            return object;
        }

        *isChanged = true;
        if (object.isStream())
        {
            return PDFObject::createStream(PDFStream(std::move(builder), QByteArray(*object.getStream()->getContent())));
        }
        return PDFObject::createDictionary(std::move(builder));
    }
};

PDFObject PDFOptionalContentWriter::createGroup(const QString& name)
{
    PDFDictionaryBuilder group;
    group.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("OCG"));
    group.addEntry(PDFInplaceOrMemoryString("Name"), PDFObjectFactory::createTextString(name));
    return PDFObject::createDictionary(std::move(group));
}

PDFObject PDFOptionalContentWriter::createNeutralMembership()
{
    PDFDictionaryBuilder membership;
    membership.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("OCMD"));
    return PDFObject::createDictionary(std::move(membership));
}

bool PDFOptionalContentWriter::write(const PDFContentEditSession* session,
                                     const PDFContentLayersModel& before,
                                     const PDFContentLayersModel& after,
                                     std::map<PDFObjectReference, PDFObject>* replacedObjects,
                                     QString* errorText)
{
    using Helper = PDFOptionalContentWriterHelper;
    using Holder = Helper::Holder;
    using Items = Helper::Items;

    auto fail = [errorText](const QString& reason)
    {
        if (errorText)
        {
            *errorText = tr("The optional content of the document cannot be changed: %1.").arg(reason);
        }
        return false;
    };

    const PDFDocument* document = session ? session->getDocument() : nullptr;
    const PDFDictionary* trailer = document ? document->getTrailerDictionary() : nullptr;
    const PDFObject catalogValue = trailer ? trailer->get("Root") : PDFObject();
    if (!catalogValue.isReference())
    {
        return fail(tr("the catalog is not an indirect object"));
    }

    std::map<PDFObjectReference, PDFObject>& objects = *replacedObjects;

    Holder catalog;
    if (!Helper::load(session, objects, catalogValue, &catalog) || !catalog.reference.isValid())
    {
        return fail(tr("the catalog cannot be read"));
    }

    Holder properties;
    if (!Helper::load(session, objects, catalog.builder.get("OCProperties"), &properties))
    {
        return fail(tr("the optional content properties are not a dictionary"));
    }

    Holder configuration;
    if (!Helper::load(session, objects, properties.builder.get("D"), &configuration))
    {
        return fail(tr("the default configuration is not a dictionary"));
    }

    // The layers, which differ
    std::vector<const PDFContentLayer*> newLayers;
    std::vector<std::pair<const PDFContentLayer*, const PDFContentLayer*>> changedLayers;
    std::vector<PDFObjectReference> deletedLayers;
    for (const PDFContentLayer& layer : after.getLayers())
    {
        const PDFContentLayer* old = before.getLayer(layer.reference);
        if (!old)
        {
            newLayers.push_back(&layer);
        }
        else if (!(*old == layer))
        {
            changedLayers.emplace_back(old, &layer);
        }
    }
    for (const PDFContentLayer& layer : before.getLayers())
    {
        if (!after.getLayer(layer.reference) && after.isDeleted(layer.reference))
        {
            deletedLayers.push_back(layer.reference);
        }
    }

    bool isLockSet = false;

    // /OCProperties /OCGs
    if (!newLayers.empty() || !deletedLayers.empty())
    {
        Items groups = Helper::getArray(session, objects, properties, "OCGs").value_or(Items());
        bool isChanged = false;
        for (const PDFContentLayer* layer : newLayers)
        {
            groups.push_back(PDFObject::createReference(layer->reference));
            isChanged = true;
        }
        for (const PDFObjectReference& layer : deletedLayers)
        {
            isChanged = Helper::remove(&groups, layer) || isChanged;
        }
        if (isChanged)
        {
            Helper::setArray(&properties, "OCGs", groups);
        }
    }

    // /D /Order, written anew only for a tree, which differs
    if (!Helper::isEqualOrder(before.getOrder(), after.getOrder()))
    {
        Items order;
        Helper::writeOrder(after.getOrder(), &order);
        Helper::setArray(&configuration, "Order", order);
    }

    // The initial state: a touched group is in exactly one of /ON and /OFF; /BaseState is never written
    std::vector<const PDFContentLayer*> stateLayers = newLayers;
    std::vector<const PDFContentLayer*> lockLayers;
    for (const auto& item : changedLayers)
    {
        if (item.first->isOn != item.second->isOn || item.first->isInitialStateExplicit != item.second->isInitialStateExplicit)
        {
            stateLayers.push_back(item.second);
        }
        if (item.first->isLocked != item.second->isLocked)
        {
            lockLayers.push_back(item.second);
        }
    }

    for (const PDFContentLayer* layer : stateLayers)
    {
        std::optional<Items> on = Helper::getArray(session, objects, configuration, "ON");
        std::optional<Items> off = Helper::getArray(session, objects, configuration, "OFF");
        if (on && Helper::remove(&*on, layer->reference))
        {
            Helper::setArray(&configuration, "ON", *on);
        }
        if (off && Helper::remove(&*off, layer->reference))
        {
            Helper::setArray(&configuration, "OFF", *off);
        }

        std::optional<Items>& target = layer->isOn ? on : off;
        Items items = target.value_or(Items());
        items.push_back(PDFObject::createReference(layer->reference));
        Helper::setArray(&configuration, layer->isOn ? "ON" : "OFF", items);
    }

    // The lock
    for (const PDFContentLayer* layer : lockLayers)
    {
        Items locked = Helper::getArray(session, objects, configuration, "Locked").value_or(Items());
        Helper::remove(&locked, layer->reference);
        if (layer->isLocked)
        {
            locked.push_back(PDFObject::createReference(layer->reference));
            isLockSet = true;
        }
        Helper::setArray(&configuration, "Locked", locked);
    }

    // The name and the usage of a changed group
    for (const auto& item : changedLayers)
    {
        const PDFContentLayer& old = *item.first;
        const PDFContentLayer& layer = *item.second;

        if (old.name != layer.name)
        {
            Holder group;
            if (!Helper::load(session, objects, PDFObject::createReference(layer.reference), &group) || !group.reference.isValid())
            {
                return fail(tr("the group %1 is not a dictionary").arg(layer.reference.objectNumber));
            }
            group.builder.setEntry(PDFInplaceOrMemoryString("Name"), PDFObjectFactory::createTextString(layer.name));
            objects[group.reference] = group.toObject();
        }

        if (old.printState != layer.printState)
        {
            if (!Helper::setUsageState(session, &objects, layer.reference, "Print", "PrintState", layer.printState))
            {
                return fail(tr("the usage of the group %1 is not a dictionary").arg(layer.reference.objectNumber));
            }
            if (layer.printState != PDFContentLayerUsageState::Unset)
            {
                Helper::addToUsageApplication(session, &objects, &configuration, layer.reference, "Print");
            }
        }

        if (old.exportState != layer.exportState)
        {
            if (!Helper::setUsageState(session, &objects, layer.reference, "Export", "ExportState", layer.exportState))
            {
                return fail(tr("the usage of the group %1 is not a dictionary").arg(layer.reference.objectNumber));
            }
            if (layer.exportState != PDFContentLayerUsageState::Unset)
            {
                Helper::addToUsageApplication(session, &objects, &configuration, layer.reference, "Export");
            }
        }
    }

    // A deleted group: the neutral membership at its reference, the lists of /D and of every /Configs cleaned
    for (const PDFObjectReference& layer : deletedLayers)
    {
        // R22-9: the model keeps an array read a second time as it is (Kind::Other); it must not name the group
        if (Helper::isInOtherItem(session, objects, after.getOrder(), layer))
        {
            return fail(tr("the layer is named in an array of the order of the layers, which is used more than once"));
        }

        if (!Helper::removeFromConfiguration(session, &objects, &configuration, layer, false))
        {
            return fail(tr("the order of the layers is too deep"));
        }

        std::optional<Items> configurations = Helper::getArray(session, objects, properties, "Configs");
        if (configurations)
        {
            bool isArrayChanged = false;
            for (PDFObject& item : *configurations)
            {
                Holder alternative;
                if (!Helper::load(session, objects, item, &alternative))
                {
                    continue;
                }
                if (!Helper::removeFromConfiguration(session, &objects, &alternative, layer, true))
                {
                    return fail(tr("the order of the layers of an alternative configuration is too deep or names the layer in an array used more than once"));
                }
                if (!alternative.isChanged)
                {
                    continue;
                }
                if (alternative.reference.isValid())
                {
                    objects[alternative.reference] = alternative.toObject();
                }
                else
                {
                    item = alternative.toObject();
                    isArrayChanged = true;
                }
            }
            if (isArrayChanged)
            {
                Helper::setArray(&properties, "Configs", *configurations);
            }
        }

        objects[layer] = createNeutralMembership();
    }

    // The version (optional content is PDF 1.5, /Locked PDF 1.6; ISO 32000-2, 7.7.2): raised, never lowered
    const int requiredVersion = isLockSet ? 16 : 15;
    if (Helper::getVersion(session, objects, catalog) < requiredVersion)
    {
        catalog.builder.setEntry(PDFInplaceOrMemoryString("Version"), PDFObject::createName(isLockSet ? "1.6" : "1.5"));
        catalog.isChanged = true;
    }

    // The dictionaries back to their holders
    if (configuration.isChanged)
    {
        if (configuration.reference.isValid())
        {
            objects[configuration.reference] = configuration.toObject();
        }
        else
        {
            properties.builder.setEntry(PDFInplaceOrMemoryString("D"), configuration.toObject());
            properties.isChanged = true;
        }
    }

    if (properties.isChanged)
    {
        if (properties.reference.isValid())
        {
            objects[properties.reference] = properties.toObject();
        }
        else
        {
            catalog.builder.setEntry(PDFInplaceOrMemoryString("OCProperties"), properties.toObject());
            catalog.isChanged = true;
        }
    }

    if (catalog.isChanged)
    {
        objects[catalog.reference] = catalog.toObject();
    }

    return true;
}

bool PDFOptionalContentWriter::writeDeletedUses(const PDFContentEditSession* session,
                                                PDFObjectReference group,
                                                const PDFContentLayerUsage& usage,
                                                std::map<PDFObjectReference, PDFObject>* replacedObjects,
                                                QString* errorText)
{
    using Helper = PDFOptionalContentWriterHelper;

    if (!session || !usage.isComplete)
    {
        if (errorText)
        {
            *errorText = tr("The optional content of the document cannot be changed: %1.").arg(tr("the uses of the layer are not known"));
        }
        return false;
    }

    std::vector<PDFObjectReference> owners;
    auto it = usage.uses.find(group);
    if (it != usage.uses.cend())
    {
        owners.assign(it->second.cleanedObjects.cbegin(), it->second.cleanedObjects.cend());
    }

    // The new objects of the session (a copy made by MakeFormUnique, a pasted object) are no objects of the document,
    // which the flat pass reads: each is cleaned too (fix wave E4, R22-8; ISO 32000-2, 8.11.2.2, Table 97). Their
    // number is bounded by the session; the cleaning of each by MAXIMUM_DIRECT_DEPTH.
    for (PDFInteger number = 1; number < session->getNextNewObjectNumber(); ++number)
    {
        const PDFObjectReference reference(number, PDFContentEditSession::NEW_OBJECT_GENERATION);
        if (!session->getNewObject(reference).isNull())
        {
            owners.push_back(reference);
        }
    }

    for (const PDFObjectReference& owner : owners)
    {
        const PDFObject object = Helper::getObject(session, *replacedObjects, PDFObject::createReference(owner));
        bool isChanged = false;
        PDFObject cleaned = Helper::clean(session, *replacedObjects, object, group, 0, &isChanged);
        if (isChanged)
        {
            (*replacedObjects)[owner] = std::move(cleaned);
        }
    }

    return true;
}

}   // namespace pdf
