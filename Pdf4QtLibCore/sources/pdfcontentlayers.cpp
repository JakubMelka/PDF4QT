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

#include "pdfcontentlayers.h"

#include "pdfcms.h"
#include "pdfcolorspaces.h"
#include "pdfcontentcommands_layers.h"
#include "pdfcontenteditsession.h"
#include "pdfcontenttreebuilder.h"
#include "pdfdocument.h"
#include "pdfencoding.h"
#include "pdfexecutionpolicy.h"
#include "pdffont.h"
#include "pdfobjectutils.h"
#include "pdfoperationcontrol.h"
#include "pdfresourcewalk.h"

#include <QRegularExpression>

#include <algorithm>
#include <array>
#include <atomic>
#include <functional>
#include <limits>
#include <set>
#include <utility>

namespace pdf
{

// The contract is the head of pdfcontentlayers.h (contract 4) and, for collectUsage, the head of
// pdfcontentcommands_layers.h (contract 6).

/// The reading of /OCProperties, the changes of the order tree and the counts of the layers
class PDFContentLayersHelper
{
public:
    PDFContentLayersHelper() = delete;

    using OrderItem = PDFContentLayerOrderItem;
    using Kind = PDFContentNodeKind;

    /// The most items of /OCGs of a membership dictionary read by the walk of the objects of a layer
    static constexpr size_t MAXIMUM_MEMBERSHIP_GROUPS = 100000;

    /// Resolves a reference to its object: the session (with its replaced objects) or the immutable document of a job
    class ObjectResolver
    {
    public:
        explicit ObjectResolver(std::function<PDFObject(PDFObjectReference)> function) :
            m_function(std::move(function))
        {

        }

        PDFObject operator()(PDFObjectReference reference) const { return m_function(reference); }
        PDFObject getObject(const PDFObject& object) const { return object.isReference() ? m_function(object.getReference()) : object; }

    private:
        std::function<PDFObject(PDFObjectReference)> m_function;
    };

    /// What the walk of the objects of a layer reads (walkLayers)
    struct LayerSource
    {
        ObjectResolver resolver;                    ///< The objects (XObjects, membership dictionaries, groups)
        std::set<PDFObjectReference> goneLayers;    ///< The groups deleted with their content together (addLayersOf)
        std::function<PDFObject(const PDFContentContainerKey&, const PDFContentNode&)> getPropertyList;  ///< The property list of a wrapper; empty: PDFContentNode::Data::properties
    };

    /// A painting object with its layers and the own layers (of a text object: without those of its shows)
    using ObjectVisitor = std::function<void(const PDFContentNode&, const std::vector<PDFObjectReference>&, const std::vector<PDFObjectReference>&)>;

    /// A show inside of a text object with its layers and the own layers of its text object
    using ShowVisitor = std::function<void(const PDFContentNode&, const std::vector<PDFObjectReference>&, const std::vector<PDFObjectReference>&)>;

    static const PDFDictionary* getDictionary(const PDFDocument* document, const PDFObject& object)
    {
        const PDFObject& dereferenced = document->getObject(object);
        return dereferenced.isDictionary() ? dereferenced.getDictionary() : nullptr;
    }

    static QByteArray getName(const PDFDocument* document, const PDFObject& object)
    {
        const PDFObject& dereferenced = document->getObject(object);
        return dereferenced.isName() ? dereferenced.getString() : QByteArray();
    }

    /// The references of an array (a direct array, or one reference to an array); a single reference is taken too
    static std::vector<PDFObjectReference> getReferences(const PDFDocument* document, const PDFObject& object)
    {
        std::vector<PDFObjectReference> result;
        const PDFArray* array = nullptr;
        if (object.isReference())
        {
            const PDFObject& target = document->getObject(object);
            if (!target.isArray())
            {
                result.push_back(object.getReference());
                return result;
            }
            array = target.getArray();
        }
        else if (object.isArray())
        {
            array = object.getArray();
        }

        if (array)
        {
            for (size_t i = 0; i < array->getCount(); ++i)
            {
                if (array->getItem(i).isReference())
                {
                    result.push_back(array->getItem(i).getReference());
                }
            }
        }
        return result;
    }

    static PDFContentLayerUsageState getUsageState(const PDFDocument* document, const PDFDictionary* usage, const char* category, const char* key)
    {
        const PDFDictionary* dictionary = usage ? getDictionary(document, usage->get(category)) : nullptr;
        const QByteArray state = dictionary ? getName(document, dictionary->get(key)) : QByteArray();
        if (state == "ON")
        {
            return PDFContentLayerUsageState::On;
        }
        if (state == "OFF")
        {
            return PDFContentLayerUsageState::Off;
        }
        return PDFContentLayerUsageState::Unset;
    }

    /// A group dictionary (ISO 32000-2, 8.11.2.1): /Name, /Intent, /Usage
    static PDFContentLayer readGroup(const PDFDocument* document, PDFObjectReference reference, const PDFDictionary* dictionary)
    {
        PDFContentLayer layer;
        layer.reference = reference;

        const PDFObject& name = document->getObject(dictionary->get("Name"));
        if (name.isString())
        {
            layer.name = PDFEncoding::convertTextString(name.getString());
        }

        const PDFObject& intent = document->getObject(dictionary->get("Intent"));
        if (intent.isName())
        {
            layer.intents.push_back(intent.getString());
        }
        else if (intent.isArray())
        {
            const PDFArray* array = intent.getArray();
            for (size_t i = 0; i < array->getCount(); ++i)
            {
                const QByteArray item = getName(document, array->getItem(i));
                if (!item.isEmpty())
                {
                    layer.intents.push_back(item);
                }
            }
        }

        const PDFDictionary* usage = getDictionary(document, dictionary->get("Usage"));
        layer.printState = getUsageState(document, usage, "Print", "PrintState");
        layer.exportState = getUsageState(document, usage, "Export", "ExportState");
        layer.viewState = getUsageState(document, usage, "View", "ViewState");
        return layer;
    }

    /// The reading of the tree /Order: one walk over the arrays (each indirect array once), the depth and the
    /// number of the items bounded
    class OrderReader
    {
    public:
        explicit OrderReader(const PDFDocument* document, std::function<bool(PDFObjectReference)> isGroup) :
            m_document(document),
            m_isGroup(std::move(isGroup)),
            m_walk(PDFContentLayersModel::MAXIMUM_ORDER_DEPTH, PDFObjectWalk::DEFAULT_MAXIMUM_NODES)
        {

        }

        /// Reads the top level of /Order (the value of the key)
        std::vector<OrderItem> read(const PDFObject& order)
        {
            const PDFArray* array = nullptr;
            if (order.isReference())
            {
                const PDFObject& target = m_document->getObject(order);
                if (target.isArray() && m_walk.enterReference(order.getReference(), 0))
                {
                    array = target.getArray();
                }
            }
            else if (order.isArray() && m_walk.enter(order, 0))
            {
                array = order.getArray();
            }

            return array ? readArray(array, 0, 0) : std::vector<OrderItem>();
        }

        bool isComplete() const { return m_isComplete; }

    private:
        static OrderItem createOther(const PDFObject& object)
        {
            OrderItem item;
            item.kind = OrderItem::Kind::Other;
            item.object = object;
            return item;
        }

        std::vector<OrderItem> readArray(const PDFArray* array, int depth, size_t first)
        {
            std::vector<OrderItem> result;
            bool isAfterLayer = false;

            for (size_t i = first; i < array->getCount(); ++i)
            {
                const PDFObject& item = array->getItem(i);
                if (m_itemCount >= PDFContentLayersModel::MAXIMUM_ORDER_ITEMS)
                {
                    // Beyond the bound the rest stays as it is
                    m_isComplete = false;
                    result.push_back(createOther(item));
                    isAfterLayer = false;
                    continue;
                }
                ++m_itemCount;

                if (item.isReference() && m_isGroup(item.getReference()))
                {
                    OrderItem layer;
                    layer.kind = OrderItem::Kind::Layer;
                    layer.layer = item.getReference();
                    layer.isDuplicate = !m_layers.insert(layer.layer).second;
                    result.push_back(std::move(layer));
                    isAfterLayer = true;
                    continue;
                }

                const PDFArray* nested = nullptr;
                if (item.isReference())
                {
                    const PDFObject& target = m_document->getObject(item);
                    if (target.isArray())
                    {
                        if (m_walk.isVisited(item.getReference()))
                        {
                            // An array reached a second time (a cycle, a shared array) is read once
                            nested = nullptr;
                        }
                        else if (m_walk.enterReference(item.getReference(), depth + 1))
                        {
                            nested = target.getArray();
                        }
                        else
                        {
                            m_isComplete = false;
                        }
                    }
                }
                else if (item.isArray())
                {
                    if (m_walk.enter(item, depth + 1))
                    {
                        nested = item.getArray();
                    }
                    else
                    {
                        m_isComplete = false;
                    }
                }

                if (!nested)
                {
                    result.push_back(createOther(item));
                    isAfterLayer = false;
                    continue;
                }

                const bool hasLabel = nested->getCount() > 0 && nested->getItem(0).isString();
                if (hasLabel)
                {
                    OrderItem label;
                    label.kind = OrderItem::Kind::Label;
                    label.label = PDFEncoding::convertTextString(nested->getItem(0).getString());
                    label.children = readArray(nested, depth + 1, 1);
                    result.push_back(std::move(label));
                }
                else if (isAfterLayer)
                {
                    // The sublayers of the layer it follows (ISO 32000-2, 8.11.4.3, /Order)
                    result.back().children = readArray(nested, depth + 1, 0);
                }
                else
                {
                    OrderItem list;
                    list.kind = OrderItem::Kind::List;
                    list.children = readArray(nested, depth + 1, 0);
                    result.push_back(std::move(list));
                }
                isAfterLayer = false;
            }

            return result;
        }

        const PDFDocument* m_document;
        std::function<bool(PDFObjectReference)> m_isGroup;
        PDFObjectWalk m_walk;
        std::set<PDFObjectReference> m_layers;
        size_t m_itemCount = 0;
        bool m_isComplete = true;
    };

    /// An item of the order is shown in the tab Layers (and counts for an index of a move)
    static bool isShown(const OrderItem& item)
    {
        return (item.kind == OrderItem::Kind::Layer && !item.isDuplicate) || item.kind == OrderItem::Kind::Label || item.kind == OrderItem::Kind::List;
    }

    /// The first item of a layer, which is no duplicate (nullptr: none)
    static OrderItem* findItem(std::vector<OrderItem>& items, PDFObjectReference layer)
    {
        for (OrderItem& item : items)
        {
            if (item.kind == OrderItem::Kind::Layer && !item.isDuplicate && item.layer == layer)
            {
                return &item;
            }
            if (OrderItem* found = findItem(item.children, layer))
            {
                return found;
            }
        }
        return nullptr;
    }

    /// Takes the first item of a layer, which is no duplicate, out of the tree (with its children)
    static bool takeItem(std::vector<OrderItem>& items, PDFObjectReference layer, OrderItem* result)
    {
        for (auto it = items.begin(); it != items.end(); ++it)
        {
            if (it->kind == OrderItem::Kind::Layer && !it->isDuplicate && it->layer == layer)
            {
                *result = std::move(*it);
                items.erase(it);
                return true;
            }
            if (takeItem(it->children, layer, result))
            {
                return true;
            }
        }
        return false;
    }

    /// The layer is the item or one of its descendants
    static bool isInSubtree(const OrderItem& item, PDFObjectReference layer)
    {
        if (item.kind == OrderItem::Kind::Layer && item.layer == layer)
        {
            return true;
        }
        return std::any_of(item.children.cbegin(), item.children.cend(), [layer](const OrderItem& child) { return isInSubtree(child, layer); });
    }

    /// Removes every item of a layer; its children take its place
    static void removeLayer(std::vector<OrderItem>& items, PDFObjectReference layer)
    {
        std::vector<OrderItem> result;
        result.reserve(items.size());
        for (OrderItem& item : items)
        {
            removeLayer(item.children, layer);
            if (item.kind == OrderItem::Kind::Layer && item.layer == layer)
            {
                for (OrderItem& child : item.children)
                {
                    result.push_back(std::move(child));
                }
                continue;
            }
            result.push_back(std::move(item));
        }
        items = std::move(result);
    }

    static void setError(QString* errorText, const QString& text)
    {
        if (errorText)
        {
            *errorText = text;
        }
    }

    /// The checks every change of a layer makes
    static bool checkLayer(const PDFContentLayersModel& model, PDFObjectReference layer, QString* errorText)
    {
        if (!model.isComplete())
        {
            setError(errorText, PDFContentLayersModel::tr("The document has too many layers to edit them."));
            return false;
        }
        if (!model.getLayer(layer))
        {
            setError(errorText, PDFContentLayersModel::tr("The layer does not exist."));
            return false;
        }
        return true;
    }

    static bool checkName(const QString& name, QString* errorText)
    {
        if (name.isEmpty())
        {
            setError(errorText, PDFContentLayersModel::tr("A layer needs a name."));
            return false;
        }
        if (name.size() > PDFContentLayersModel::MAXIMUM_NAME_LENGTH)
        {
            setError(errorText, PDFContentLayersModel::tr("The name of a layer is too long."));
            return false;
        }
        return true;
    }

    // ---- the counts ----

    /// The node paints: a path with a painting operator other than n, a text object, an image, a shading, a use
    /// of a form (contract 4, "The counts")
    static bool isCountedObject(const PDFContentNode& node)
    {
        switch (node.getKind())
        {
            case Kind::Path:
                return node.getData().paint.fill || node.getData().paint.stroke;

            case Kind::TextObject:
            case Kind::Image:
            case Kind::FormUse:
            case Kind::Shading:
                return true;

            default:
                return false;
        }
    }

    /// The layers an object of optional content gives to the content it controls (contract 4, "The objects of a
    /// layer"; fix wave E4, decisions 3 and 5): \p object is the property list of a marked content of the tag OC or
    /// /OC of an XObject - a reference or a direct dictionary. A reference to anything, which is no membership
    /// dictionary, gives itself (a group; ISO 32000-2, 8.11.3.2). A membership dictionary (8.11.2.2, Table 97) gives
    /// its own reference (when it has one) and the groups, without which its content cannot be visible: with /VE
    /// none (the expression is used in preference to /OCGs and /P); /P /AllOn every group of /OCGs; /P /AnyOn (the
    /// default, also for an unknown value, as PDFOptionalContentMembershipObject reads it) all groups of /OCGs, when
    /// each is in \p goneLayers (every group deleted in the session, R25-4), else the one group not in \p goneLayers,
    /// when there is exactly one, else none; /P
    /// /AnyOff and /AllOff none (their content is visible while the groups are off). Null entries and references to
    /// missing objects of /OCGs are ignored (Table 97). The result is added to \p layers (not sorted).
    static void addLayersOf(const PDFObject& object,
                            const ObjectResolver& resolver,
                            const std::set<PDFObjectReference>& goneLayers,
                            std::vector<PDFObjectReference>* layers)
    {
        const PDFObjectReference reference = object.isReference() ? object.getReference() : PDFObjectReference();
        const PDFObject dereferenced = reference.isValid() ? resolver(reference) : object;
        const PDFDictionary* dictionary = dereferenced.isDictionary() ? dereferenced.getDictionary() : nullptr;
        const PDFObject type = dictionary ? resolver.getObject(dictionary->get("Type")) : PDFObject();
        if (!type.isName() || type.getString() != "OCMD")
        {
            if (reference.isValid())
            {
                layers->push_back(reference);
            }
            return;
        }

        if (reference.isValid())
        {
            layers->push_back(reference);
        }
        if (!dictionary->get("VE").isNull())
        {
            return;
        }

        // The groups of /OCGs (an array, also an indirect one, or a single group): each reference once, the null ones
        // and those to a missing object left out; at most MAXIMUM_MEMBERSHIP_GROUPS items are read
        std::vector<PDFObjectReference> groups;
        std::set<PDFObjectReference> known;
        auto addGroup = [&groups, &known, &resolver](const PDFObject& item)
        {
            if (item.isReference() && known.insert(item.getReference()).second && !resolver(item.getReference()).isNull())
            {
                groups.push_back(item.getReference());
            }
        };
        const PDFObject& ocgs = dictionary->get("OCGs");
        const PDFObject ocgsObject = resolver.getObject(ocgs);
        if (ocgsObject.isArray())
        {
            const PDFArray* array = ocgsObject.getArray();
            for (size_t i = 0; i < array->getCount() && i < MAXIMUM_MEMBERSHIP_GROUPS; ++i)
            {
                addGroup(array->getItem(i));
            }
        }
        else
        {
            addGroup(ocgs);
        }

        const PDFObject policy = resolver.getObject(dictionary->get("P"));
        const QByteArray policyName = policy.isName() ? policy.getString() : QByteArray("AnyOn");
        if (policyName == "AllOn")
        {
            layers->insert(layers->end(), groups.cbegin(), groups.cend());
        }
        else if (policyName != "AnyOff" && policyName != "AllOff")
        {
            std::vector<PDFObjectReference> remaining;
            std::copy_if(groups.cbegin(), groups.cend(), std::back_inserter(remaining), [&goneLayers](const PDFObjectReference& group) { return goneLayers.count(group) == 0; });
            if (remaining.empty())
            {
                layers->insert(layers->end(), groups.cbegin(), groups.cend());
            }
            else if (remaining.size() == 1)
            {
                layers->push_back(remaining.front());
            }
        }
    }

    /// The property list of a wrapper of the tag OC as \p original has it: the item of /Properties of the resources of
    /// its container under the name of the node (a page: its resources, also inherited ones; a form, a pattern cell:
    /// its own /Resources); the properties of the node, when the original document has nothing under that name (a
    /// new container, a new name, a form without /Resources)
    static PDFObject getOriginalPropertyList(const PDFDocument* original, const PDFContentContainerKey& key, const PDFContentNode& node)
    {
        const QByteArray& name = node.getData().propertiesName;
        if (!name.isEmpty())
        {
            PDFObject resources;
            if (key.kind == PDFContentContainerKey::Kind::Page)
            {
                const PDFCatalog* catalog = original->getCatalog();
                const PDFPage* page = (key.pageIndex >= 0 && size_t(key.pageIndex) < catalog->getPageCount()) ? catalog->getPage(size_t(key.pageIndex)) : nullptr;
                resources = page ? page->getResources() : PDFObject();
            }
            else
            {
                const PDFObject object = original->getObjectByReference(key.reference);
                resources = object.isStream() ? object.getStream()->getDictionary()->get("Resources") : PDFObject();
            }

            const PDFDictionary* resourceDictionary = getDictionary(original, resources);
            const PDFDictionary* properties = resourceDictionary ? getDictionary(original, resourceDictionary->get("Properties")) : nullptr;
            if (properties && !properties->get(name).isNull())
            {
                return properties->get(name);
            }
        }
        return node.getData().properties;
    }

    /// The source of the walk of a job: the immutable document
    static LayerSource createSource(const PDFDocument* document)
    {
        return LayerSource{ ObjectResolver([document](PDFObjectReference reference) { return document->getObjectByReference(reference); }), {}, {} };
    }

    /// The source of the walk in the thread of the session: its objects with the replaced ones
    static LayerSource createSource(const PDFContentEditSession* session)
    {
        return LayerSource{ ObjectResolver([session](PDFObjectReference reference) { return session->getObjectByReference(reference); }), {}, {} };
    }

    /// The sets of layers met by walkLayers (R25-5). A frame is a link to its parent frame and the list of the layers
    /// its own object gives (a list of the cache below, read once per object of the walk) - never a copy of the
    /// layers of its parent, so the memory of a walk grows by the wrappers, not by the wrappers times their depth.
    /// Frame 0 is the empty set. The lists of the object at hand are built on demand, each kind (Slot) into its own
    /// buffer, which holds until the next request of that kind.
    class LayerFrames
    {
    public:
        enum class Slot
        {
            Object,     ///< A painting object, which is no text object
            Own,        ///< The own layers of a text object
            Show,       ///< A show inside of a text object
            Count
        };

        explicit LayerFrames(const LayerSource& source) :
            m_source(source),
            m_frames(1)
        {

        }

        /// The frame of the content inside of \p object (a property list of a marked content of the tag OC, or /OC
        /// of an XObject) inside of \p frame: \p frame itself, when the object gives no layer or the chain of
        /// \p frame has the list of the same object; the same frame for every object, which gives the same list in
        /// the same parent frame (sibling wrappers of one layer)
        size_t getFrame(size_t frame, const PDFObject& object)
        {
            const std::vector<PDFObjectReference>* layers = getList(object);
            if (!layers)
            {
                return frame;
            }
            for (size_t current = frame; current != 0; current = m_frames[current].parent)
            {
                if (m_frames[current].layers == layers)
                {
                    return frame;
                }
            }

            const auto key = std::make_pair(frame, layers);
            auto it = m_children.find(key);
            if (it != m_children.cend())
            {
                return it->second;
            }

            m_frames.push_back(Frame{ frame, layers });
            m_children.emplace(key, m_frames.size() - 1);
            updatePeak(0);
            return m_frames.size() - 1;
        }

        /// The layers of \p frame (sorted, each once) in the buffer of \p slot
        const std::vector<PDFObjectReference>& getLayers(size_t frame, Slot slot)
        {
            Buffer& buffer = m_buffers[size_t(slot)];
            if (buffer.frame != frame)
            {
                buffer.frame = frame;
                buffer.layers.clear();
                std::set<size_t> visited;
                appendChain(frame, &visited, &buffer.layers);
                std::sort(buffer.layers.begin(), buffer.layers.end());
                buffer.layers.erase(std::unique(buffer.layers.begin(), buffer.layers.end()), buffer.layers.end());
                updatePeak(0);
            }
            return buffer.layers;
        }

        /// The union of the layers of \p frames (sorted, each once): each frame of their chains read once
        void getLayers(const std::set<size_t>& frames, std::vector<PDFObjectReference>* layers)
        {
            layers->clear();
            std::set<size_t> visited;
            for (const size_t frame : frames)
            {
                appendChain(frame, &visited, layers);
            }
            std::sort(layers->begin(), layers->end());
            layers->erase(std::unique(layers->begin(), layers->end()), layers->end());
            updatePeak(layers->size());
        }

        /// The most entries the walk held at one time: a frame, a layer of a list of the cache, a layer of a buffer
        /// or of a union being built (PDFContentLayerContainerCounts::walkEntries)
        size_t getPeakEntryCount() const { return m_peak; }

    private:
        struct Frame
        {
            size_t parent = 0;
            const std::vector<PDFObjectReference>* layers = nullptr;
        };

        struct Buffer
        {
            size_t frame = std::numeric_limits<size_t>::max();
            std::vector<PDFObjectReference> layers;
        };

        /// The layers \p object gives (addLayersOf; sorted, each once), read once per object of the walk: a
        /// reference by the reference, a direct dictionary by its identity (the object is kept, so the identity is
        /// never taken by another one); nullptr, when it gives none
        const std::vector<PDFObjectReference>* getList(const PDFObject& object)
        {
            std::vector<PDFObjectReference>* list = nullptr;
            if (object.isReference())
            {
                auto it = m_referenced.find(object.getReference());
                if (it == m_referenced.end())
                {
                    std::vector<PDFObjectReference> layers;
                    addLayersOf(object, m_source.resolver, m_source.goneLayers, &layers);
                    it = m_referenced.emplace(object.getReference(), std::move(layers)).first;
                    addList(&it->second);
                }
                list = &it->second;
            }
            else if (object.isDictionary())
            {
                auto it = m_direct.find(object.getDictionary());
                if (it == m_direct.end())
                {
                    std::vector<PDFObjectReference> layers;
                    addLayersOf(object, m_source.resolver, m_source.goneLayers, &layers);
                    it = m_direct.emplace(object.getDictionary(), std::make_pair(object, std::move(layers))).first;
                    addList(&it->second.second);
                }
                list = &it->second.second;
            }
            return (list && !list->empty()) ? list : nullptr;
        }

        void addList(std::vector<PDFObjectReference>* list)
        {
            std::sort(list->begin(), list->end());
            list->erase(std::unique(list->begin(), list->end()), list->end());
            m_listEntries += list->size();
            updatePeak(0);
        }

        /// Appends the lists of the chain of \p frame up to the first frame of \p visited (the chain above it is
        /// there already); the depth of a chain is bounded by the depth of the container
        void appendChain(size_t frame, std::set<size_t>* visited, std::vector<PDFObjectReference>* layers) const
        {
            for (size_t current = frame; current != 0 && visited->insert(current).second; current = m_frames[current].parent)
            {
                layers->insert(layers->end(), m_frames[current].layers->cbegin(), m_frames[current].layers->cend());
            }
        }

        void updatePeak(size_t building)
        {
            size_t entries = m_frames.size() + m_listEntries + building;
            for (const Buffer& buffer : m_buffers)
            {
                entries += buffer.layers.size();
            }
            m_peak = std::max(m_peak, entries);
        }

        const LayerSource& m_source;
        std::vector<Frame> m_frames;
        std::map<PDFObjectReference, std::vector<PDFObjectReference>> m_referenced;
        std::map<const PDFDictionary*, std::pair<PDFObject, std::vector<PDFObjectReference>>> m_direct;
        std::map<std::pair<size_t, const std::vector<PDFObjectReference>*>, size_t> m_children;
        std::array<Buffer, size_t(Slot::Count)> m_buffers;
        size_t m_listEntries = 0;
        size_t m_peak = 0;
    };

    /// The walk of "the objects of a layer" (contract 4): ONE walk over the tree of a container (explicit stack; the
    /// depth is bounded by the container), in the order of the content. \p onObject gets every painting object
    /// (isCountedObject) with the layers it belongs to - the layers of EVERY marked content of the tag OC around it
    /// (ISO 32000-2, 8.11.2.1: content of nested groups belongs to each of them), for an image or a use of a form
    /// also those of /OC of its XObject (8.11.3.3); for a text object also the layers of the wrappers around its
    /// shows inside of it (14.6.1: marked content may stand inside of BT ... ET), \p ownLayers only those around the
    /// text object itself. \p onShow gets every TextShow inside of a text object with the layers around it and the
    /// own layers of its text object (before the text object itself). Each list is sorted and has each layer once
    /// and holds only during the call. The memory is bounded by LayerFrames (contract 4, "The counts", bounds);
    /// \p peakEntryCount, when given, gets LayerFrames::getPeakEntryCount.
    /// False, when \p control canceled the walk (asked every CANCEL_CHECK_NODES nodes).
    static bool walkLayers(const PDFContentContainer& container,
                           const LayerSource& source,
                           const ObjectVisitor& onObject,
                           const ShowVisitor& onShow,
                           const PDFOperationControl* control,
                           size_t* peakEntryCount = nullptr)
    {
        if (!container.getRoot())
        {
            return true;
        }

        constexpr size_t CANCEL_CHECK_NODES = 4096;
        size_t visited = 0;
        auto isCanceled = [&visited, control]()
        {
            return control && (++visited % CANCEL_CHECK_NODES) == 0 && PDFOperationControl::isOperationCanceled(control);
        };

        // The sets of layers met on the way (index 0: none); a node carries the index of its set
        using Slot = LayerFrames::Slot;
        LayerFrames frames(source);
        auto getWrapperFrame = [&frames, &source, &container](size_t frame, const PDFContentNode& node) -> size_t
        {
            if (node.getKind() != Kind::MarkedContent || node.getData().tag != "OC")
            {
                return frame;
            }
            return frames.getFrame(frame, source.getPropertyList ? source.getPropertyList(container.getKey(), node) : node.getData().properties);
        };

        std::vector<std::pair<PDFContentNodePointer, size_t>> stack;
        stack.emplace_back(container.getRoot(), 0);
        while (!stack.empty())
        {
            if (isCanceled())
            {
                return false;
            }

            const PDFContentNodePointer node = std::move(stack.back().first);
            size_t frame = stack.back().second;
            stack.pop_back();

            if (!node)
            {
                continue;
            }

            if (node->getKind() == Kind::TextObject)
            {
                // The shows inside: their layers join the layers of the text object - the union of the frames met,
                // each frame once (never a list per show: R25-5)
                const size_t ownFrame = frame;
                std::set<size_t> showFrames = { ownFrame };
                std::vector<std::pair<PDFContentNodePointer, size_t>> textStack;
                const std::vector<PDFContentNodePointer>& textChildren = node->getChildren();
                for (auto it = textChildren.rbegin(); it != textChildren.rend(); ++it)
                {
                    textStack.emplace_back(*it, ownFrame);
                }
                while (!textStack.empty())
                {
                    if (isCanceled())
                    {
                        return false;
                    }

                    const PDFContentNodePointer textNode = std::move(textStack.back().first);
                    const size_t parentFrame = textStack.back().second;
                    textStack.pop_back();
                    if (!textNode)
                    {
                        continue;
                    }
                    const size_t textFrame = getWrapperFrame(parentFrame, *textNode);

                    if (textNode->getKind() == Kind::TextShow)
                    {
                        if (onShow)
                        {
                            onShow(*textNode, frames.getLayers(textFrame, Slot::Show), frames.getLayers(ownFrame, Slot::Own));
                        }
                        showFrames.insert(textFrame);
                        continue;
                    }

                    const std::vector<PDFContentNodePointer>& children = textNode->getChildren();
                    for (auto it = children.rbegin(); it != children.rend(); ++it)
                    {
                        textStack.emplace_back(*it, textFrame);
                    }
                }

                std::vector<PDFObjectReference> all;
                frames.getLayers(showFrames, &all);
                onObject(*node, all, frames.getLayers(ownFrame, Slot::Own));
                continue;
            }

            if (isCountedObject(*node))
            {
                if ((node->getKind() == Kind::Image || node->getKind() == Kind::FormUse) && node->getData().xobject.isValid())
                {
                    const PDFObject xobject = source.resolver(node->getData().xobject);
                    if (xobject.isStream())
                    {
                        frame = frames.getFrame(frame, xobject.getStream()->getDictionary()->get("OC"));
                    }
                }
                const std::vector<PDFObjectReference>& layers = frames.getLayers(frame, Slot::Object);
                onObject(*node, layers, layers);
                continue;
            }

            frame = getWrapperFrame(frame, *node);
            const std::vector<PDFContentNodePointer>& children = node->getChildren();
            for (auto it = children.rbegin(); it != children.rend(); ++it)
            {
                stack.emplace_back(*it, frame);
            }
        }
        if (peakEntryCount)
        {
            *peakEntryCount = frames.getPeakEntryCount();
        }
        return true;
    }

    /// The objects of a container by their layers (walkLayers): \p counts by the layer, the key, which is not valid,
    /// for an object of no layer; \p objects the objects of each layer in the order of the content, at most
    /// PDFContentLayerContainerCounts::MAXIMUM_LISTED_OBJECTS entries together (\p isObjectsComplete false beyond).
    /// \p peakEntryCount gets the peak of the memory of the walk (walkLayers). False, when \p control canceled the walk.
    static bool countContainer(const PDFContentContainer& container,
                               const LayerSource& source,
                               std::map<PDFObjectReference, PDFInteger>* counts,
                               std::map<PDFObjectReference, std::vector<PDFContentNodeId>>* objects,
                               bool* isObjectsComplete,
                               const PDFOperationControl* control = nullptr,
                               size_t* peakEntryCount = nullptr)
    {
        size_t listed = 0;
        auto onObject = [counts, objects, isObjectsComplete, &listed](const PDFContentNode& node, const std::vector<PDFObjectReference>& layers, const std::vector<PDFObjectReference>&)
        {
            if (layers.empty())
            {
                if (counts)
                {
                    ++(*counts)[PDFObjectReference()];
                }
                return;
            }

            for (const PDFObjectReference& layer : layers)
            {
                if (counts)
                {
                    ++(*counts)[layer];
                }
                if (objects)
                {
                    if (listed < PDFContentLayerContainerCounts::MAXIMUM_LISTED_OBJECTS)
                    {
                        (*objects)[layer].push_back(node.getId());
                        ++listed;
                    }
                    else if (isObjectsComplete)
                    {
                        *isObjectsComplete = false;
                    }
                }
            }
        };
        return walkLayers(container, source, onObject, ShowVisitor(), control, peakEntryCount);
    }

    /// The reference of /OC of an XObject (a stream), when it is a reference
    static PDFObjectReference getXObjectLayer(const PDFObject& xobject)
    {
        if (!xobject.isStream())
        {
            return PDFObjectReference();
        }
        const PDFObject& layer = xobject.getStream()->getDictionary()->get("OC");
        return layer.isReference() ? layer.getReference() : PDFObjectReference();
    }

    // ---- the uses (collectUsage) ----

    /// The pass over the direct objects of one indirect object
    class UsagePass
    {
    public:
        explicit UsagePass(const PDFDocument* document, PDFContentLayerUsage* usage) :
            m_document(document),
            m_usage(usage),
            m_expressionWalk(PDFContentLayersModel::MAXIMUM_ORDER_DEPTH, PDFObjectWalk::DEFAULT_MAXIMUM_NODES)
        {

        }

        /// Walks the direct structure of an indirect object; false, when a bound is reached
        bool pass(PDFObjectReference owner, const PDFObject& object)
        {
            m_owner = owner;
            m_isOwnerReplaceable = object.isDictionary() ||
                                   (object.isStream() && object.getStream()->getContent()->size() <= PDFContentEditSession::MAXIMUM_REPLACED_OBJECT_SIZE);

            // An explicit stack: a direct object is a tree inside of its indirect object, so no visited set is needed;
            // the depth and the number of the nodes are bounded
            std::vector<std::pair<const PDFObject*, int>> stack;
            stack.emplace_back(&object, 0);
            while (!stack.empty())
            {
                const PDFObject* current = stack.back().first;
                const int depth = stack.back().second;
                stack.pop_back();

                if (++m_nodeCount > PDFObjectWalk::DEFAULT_MAXIMUM_NODES)
                {
                    return false;
                }

                const PDFDictionary* dictionary = nullptr;
                if (current->isStream())
                {
                    dictionary = current->getStream()->getDictionary();
                }
                else if (current->isDictionary())
                {
                    dictionary = current->getDictionary();
                }

                if (dictionary)
                {
                    if (!readDictionary(dictionary))
                    {
                        return false;
                    }

                    if (depth < PDFContentLayerCommands::MAXIMUM_DIRECT_DEPTH)
                    {
                        for (size_t i = 0; i < dictionary->getCount(); ++i)
                        {
                            const PDFObject& value = dictionary->getValue(i);
                            if (value.isDictionary() || value.isArray())
                            {
                                stack.emplace_back(&value, depth + 1);
                            }
                        }
                    }
                    else
                    {
                        m_usage->isComplete = false;
                    }
                }
                else if (current->isArray())
                {
                    const PDFArray* array = current->getArray();
                    if (depth < PDFContentLayerCommands::MAXIMUM_DIRECT_DEPTH)
                    {
                        for (size_t i = 0; i < array->getCount(); ++i)
                        {
                            const PDFObject& value = array->getItem(i);
                            if (value.isDictionary() || value.isArray())
                            {
                                stack.emplace_back(&value, depth + 1);
                            }
                        }
                    }
                    else
                    {
                        m_usage->isComplete = false;
                    }
                }
            }

            return true;
        }

        /// The walk of the visibility expressions reached a bound
        bool isExpressionLimitReached() const { return m_expressionWalk.isLimitReached(); }

    private:
        bool addEntry(PDFObjectReference group, bool isExpression)
        {
            if (++m_entryCount > PDFContentLayerUsage::MAXIMUM_ENTRIES)
            {
                return false;
            }

            PDFContentLayerUsage::Uses& uses = m_usage->uses[group];
            if (isExpression)
            {
                if (std::find(uses.expressionOwners.cbegin(), uses.expressionOwners.cend(), m_owner) == uses.expressionOwners.cend())
                {
                    uses.expressionOwners.push_back(m_owner);
                }
            }
            else if (m_isOwnerReplaceable)
            {
                uses.cleanedObjects.insert(m_owner);
            }
            else
            {
                uses.blockedObjects.insert(m_owner);
            }
            return true;
        }

        bool readDictionary(const PDFDictionary* dictionary)
        {
            const QByteArray type = getName(m_document, dictionary->get("Type"));
            if (type == "OCMD")
            {
                // ISO 32000-2, 8.11.2.2: /OCGs is a group or an array of groups
                for (const PDFObjectReference& group : getReferences(m_document, dictionary->get("OCGs")))
                {
                    if (!addEntry(group, false))
                    {
                        return false;
                    }
                }

                const PDFObject& expression = dictionary->get("VE");
                if (!expression.isNull() && !readExpression(expression, 0))
                {
                    return false;
                }
            }

            if (getName(m_document, dictionary->get("S")) == "SetOCGState")
            {
                // ISO 32000-2, 12.6.4.13: /State is an array of names and groups
                for (const PDFObjectReference& group : getReferences(m_document, dictionary->get("State")))
                {
                    if (!addEntry(group, false))
                    {
                        return false;
                    }
                }
            }

            return true;
        }

        /// A visibility expression (ISO 32000-2, 8.11.2.2): nested arrays of /And, /Or, /Not with groups. One walk
        /// for every expression of the pass: a sub-array reached again is read once.
        bool readExpression(const PDFObject& expression, int depth)
        {
            const PDFObject* value = &expression;
            if (expression.isReference())
            {
                if (m_expressionWalk.isVisited(expression.getReference()))
                {
                    return true;
                }
                if (!m_expressionWalk.enterReference(expression.getReference(), depth))
                {
                    return true;
                }
                value = &m_document->getObject(expression);
                if (value->isDictionary())
                {
                    // A group of the expression
                    return addEntry(expression.getReference(), true);
                }
            }
            else if (!m_expressionWalk.enter(expression, depth))
            {
                return true;
            }

            if (!value->isArray())
            {
                return true;
            }

            const PDFArray* array = value->getArray();
            for (size_t i = 0; i < array->getCount(); ++i)
            {
                const PDFObject& item = array->getItem(i);
                if ((item.isReference() || item.isArray()) && !readExpression(item, depth + 1))
                {
                    return false;
                }
            }
            return true;
        }

        const PDFDocument* m_document;
        PDFContentLayerUsage* m_usage;
        PDFObjectWalk m_expressionWalk;
        PDFObjectReference m_owner;
        bool m_isOwnerReplaceable = false;
        qint64 m_nodeCount = 0;
        size_t m_entryCount = 0;
    };

    /// The groups an owner of resources uses: /Properties values, /OC of its XObjects
    static std::set<PDFObjectReference> getUsedGroups(const PDFDocument* document, const PDFObject& resources, const std::set<PDFObjectReference>& goneLayers)
    {
        std::set<PDFObjectReference> result;
        const PDFDictionary* dictionary = getDictionary(document, resources);
        if (!dictionary)
        {
            return result;
        }

        // Each value of /Properties and /OC of each XObject by the rule of "the objects of a layer" (addLayersOf): a
        // group, a membership dictionary and the groups it requires
        const LayerSource source = createSource(document);
        std::vector<PDFObjectReference> layers;
        if (const PDFDictionary* properties = getDictionary(document, dictionary->get("Properties")))
        {
            for (size_t i = 0; i < properties->getCount(); ++i)
            {
                addLayersOf(properties->getValue(i), source.resolver, goneLayers, &layers);
            }
        }

        if (const PDFDictionary* xobjects = getDictionary(document, dictionary->get("XObject")))
        {
            for (size_t i = 0; i < xobjects->getCount(); ++i)
            {
                const PDFObject& xobject = document->getObject(xobjects->getValue(i));
                if (xobject.isStream())
                {
                    addLayersOf(xobject.getStream()->getDictionary()->get("OC"), source.resolver, goneLayers, &layers);
                }
            }
        }

        result.insert(layers.cbegin(), layers.cend());
        return result;
    }
};

void PDFContentLayersModel::updateIndex()
{
    m_layerIndex.clear();
    for (size_t i = 0; i < m_layers.size(); ++i)
    {
        m_layerIndex[m_layers[i].reference] = i;
    }
}

PDFContentLayersModelPointer PDFContentLayersModel::read(const PDFDocument* document, const PDFOperationControl* control)
{
    using Helper = PDFContentLayersHelper;

    if (!document || PDFOperationControl::isOperationCanceled(control))
    {
        return nullptr;
    }

    std::shared_ptr<PDFContentLayersModel> model = std::make_shared<PDFContentLayersModel>();

    const PDFDictionary* trailer = document->getTrailerDictionary();
    const PDFDictionary* catalog = trailer ? Helper::getDictionary(document, trailer->get("Root")) : nullptr;
    const PDFObject& propertiesObject = catalog ? document->getObject(catalog->get("OCProperties")) : PDFObject();
    if (!propertiesObject.isDictionary())
    {
        if (!propertiesObject.isNull())
        {
            model->m_issues.push_back(tr("The optional content properties of the document are not a dictionary."));
        }
        return model;
    }

    model->m_hasProperties = true;
    const PDFDictionary* properties = propertiesObject.getDictionary();

    // The groups of /OCGs, each once, at most MAXIMUM_LAYERS
    const PDFObject& groups = document->getObject(properties->get("OCGs"));
    if (groups.isArray())
    {
        const PDFArray* array = groups.getArray();
        for (size_t i = 0; i < array->getCount(); ++i)
        {
            if ((i % 1024) == 0 && PDFOperationControl::isOperationCanceled(control))
            {
                return nullptr;
            }

            const PDFObject& item = array->getItem(i);
            const PDFDictionary* dictionary = item.isReference() ? Helper::getDictionary(document, item) : nullptr;
            if (!dictionary)
            {
                model->m_issues.push_back(tr("An item of the list of the optional content groups is no reference to a group."));
                continue;
            }
            if (model->m_layerIndex.count(item.getReference()))
            {
                model->m_issues.push_back(tr("The optional content group %1 is listed twice.").arg(item.getReference().objectNumber));
                continue;
            }
            if (model->m_layers.size() >= MAXIMUM_LAYERS)
            {
                model->m_isComplete = false;
                break;
            }

            model->m_layerIndex[item.getReference()] = model->m_layers.size();
            model->m_layers.push_back(Helper::readGroup(document, item.getReference(), dictionary));
        }
    }

    // A group, which only /D names, is a layer too (not listed)
    auto addUnlisted = [&model, document](PDFObjectReference reference) -> bool
    {
        if (model->m_layerIndex.count(reference))
        {
            return true;
        }

        const PDFDictionary* dictionary = Helper::getDictionary(document, PDFObject::createReference(reference));
        if (!dictionary || Helper::getName(document, dictionary->get("Type")) != "OCG")
        {
            return false;
        }

        if (model->m_layers.size() >= MAXIMUM_LAYERS)
        {
            model->m_isComplete = false;
            return true;
        }

        PDFContentLayer layer = Helper::readGroup(document, reference, dictionary);
        layer.isListed = false;
        model->m_layerIndex[reference] = model->m_layers.size();
        model->m_layers.push_back(std::move(layer));
        return true;
    };

    const PDFDictionary* configuration = Helper::getDictionary(document, properties->get("D"));
    QByteArray baseState = "ON";
    std::set<PDFObjectReference> on;
    std::set<PDFObjectReference> off;
    std::set<PDFObjectReference> locked;
    if (configuration)
    {
        Helper::OrderReader reader(document, addUnlisted);
        model->m_order = reader.read(configuration->get("Order"));
        model->m_isOrderComplete = reader.isComplete();

        const QByteArray base = Helper::getName(document, configuration->get("BaseState"));
        if (!base.isEmpty())
        {
            baseState = base;
        }

        for (const char* key : { "ON", "OFF", "Locked" })
        {
            std::set<PDFObjectReference>& target = QByteArray(key) == "ON" ? on : (QByteArray(key) == "OFF" ? off : locked);
            for (const PDFObjectReference& reference : Helper::getReferences(document, configuration->get(key)))
            {
                if (addUnlisted(reference))
                {
                    target.insert(reference);
                }
            }
        }
    }

    if (PDFOperationControl::isOperationCanceled(control))
    {
        return nullptr;
    }

    // The initial state (ISO 32000-2, 8.11.4.3, Table 99): /BaseState, then /ON, then /OFF. A group in both arrays
    // breaks the "shall not" of Table 99, which orders nothing; /OFF wins as in the renderer of the project
    // (PDFOptionalContentActivity::applyConfiguration), so the tab Layers and the viewer agree (fix wave E4, R22-10)
    for (PDFContentLayer& layer : model->m_layers)
    {
        const bool isOn = on.count(layer.reference) > 0;
        const bool isOff = off.count(layer.reference) > 0;
        layer.isOn = baseState != "OFF";
        if (isOn)
        {
            layer.isOn = true;
        }
        if (isOff)
        {
            layer.isOn = false;
        }
        layer.isInitialStateExplicit = !(baseState == "Unchanged" && !isOn && !isOff);
        layer.isLocked = locked.count(layer.reference) > 0;
    }

    return model;
}

const PDFContentLayer* PDFContentLayersModel::getLayer(PDFObjectReference reference) const
{
    auto it = m_layerIndex.find(reference);
    return it != m_layerIndex.cend() ? &m_layers[it->second] : nullptr;
}

QString PDFContentLayersModel::getLayerText(PDFObjectReference reference) const
{
    if (!reference.isValid())
    {
        return QStringLiteral("none");
    }

    const PDFContentLayer* layer = getLayer(reference);
    if (layer && layer->isNew)
    {
        return QStringLiteral("layer:new%1").arg(layer->newIndex);
    }

    if (reference.generation == 0)
    {
        return QStringLiteral("layer:%1").arg(reference.objectNumber);
    }
    return QStringLiteral("layer:%1:%2").arg(reference.objectNumber).arg(reference.generation);
}

std::optional<PDFObjectReference> PDFContentLayersModel::parseLayerText(const QString& text) const
{
    if (text == QLatin1String("none"))
    {
        return PDFObjectReference();
    }

    static const QRegularExpression newExpression(QStringLiteral("^layer:new([1-9][0-9]{0,17})$"));
    static const QRegularExpression referenceExpression(QStringLiteral("^layer:([1-9][0-9]{0,17})(?::(0|[1-9][0-9]{0,8}))?$"));

    const QRegularExpressionMatch newMatch = newExpression.match(text);
    if (newMatch.hasMatch())
    {
        bool isOk = false;
        const PDFInteger index = newMatch.captured(1).toLongLong(&isOk);
        for (const PDFContentLayer& layer : m_layers)
        {
            if (isOk && layer.isNew && layer.newIndex == index)
            {
                return layer.reference;
            }
        }
        return std::nullopt;
    }

    const QRegularExpressionMatch match = referenceExpression.match(text);
    if (!match.hasMatch())
    {
        return std::nullopt;
    }

    bool isNumberOk = false;
    bool isGenerationOk = true;
    const PDFInteger objectNumber = match.captured(1).toLongLong(&isNumberOk);
    const PDFInteger generation = match.captured(2).isEmpty() ? 0 : match.captured(2).toLongLong(&isGenerationOk);
    const PDFObjectReference reference(objectNumber, generation);
    if (!isNumberOk || !isGenerationOk || !getLayer(reference) || getLayer(reference)->isNew)
    {
        return std::nullopt;
    }
    return reference;
}

PDFContentLayersModelPointer PDFContentLayersModel::withNewLayer(const QString& name, PDFObjectReference reference, QString* errorText) const
{
    using Helper = PDFContentLayersHelper;

    const QString trimmed = name.trimmed();
    if (!isComplete())
    {
        Helper::setError(errorText, tr("The document has too many layers to edit them."));
        return nullptr;
    }
    if (!Helper::checkName(trimmed, errorText))
    {
        return nullptr;
    }
    if (!reference.isValid() || getLayer(reference) || isDeleted(reference))
    {
        Helper::setError(errorText, tr("The layer does not exist."));
        return nullptr;
    }

    std::shared_ptr<PDFContentLayersModel> model = std::make_shared<PDFContentLayersModel>(*this);

    PDFContentLayer layer;
    layer.reference = reference;
    layer.name = trimmed;
    layer.isNew = true;
    layer.newIndex = model->m_nextNewIndex++;
    model->m_layerIndex[reference] = model->m_layers.size();
    model->m_layers.push_back(std::move(layer));

    PDFContentLayerOrderItem item;
    item.kind = PDFContentLayerOrderItem::Kind::Layer;
    item.layer = reference;
    model->m_order.push_back(std::move(item));

    model->m_hasProperties = true;
    model->m_isModified = true;
    return model;
}

PDFContentLayersModelPointer PDFContentLayersModel::withProperties(PDFObjectReference layer, const PDFContentLayerProperties& properties, QString* errorText) const
{
    using Helper = PDFContentLayersHelper;

    if (!Helper::checkLayer(*this, layer, errorText))
    {
        return nullptr;
    }

    std::optional<QString> name;
    if (properties.name)
    {
        name = properties.name->trimmed();
        if (!Helper::checkName(*name, errorText))
        {
            return nullptr;
        }
    }

    std::shared_ptr<PDFContentLayersModel> model = std::make_shared<PDFContentLayersModel>(*this);
    PDFContentLayer& changed = model->m_layers[model->m_layerIndex.at(layer)];
    if (name)
    {
        changed.name = *name;
    }
    if (properties.isOn)
    {
        changed.isOn = *properties.isOn;
        changed.isInitialStateExplicit = true;
    }
    if (properties.printState)
    {
        changed.printState = *properties.printState;
    }
    if (properties.exportState)
    {
        changed.exportState = *properties.exportState;
    }
    if (properties.isLocked)
    {
        changed.isLocked = *properties.isLocked;
    }

    model->m_isModified = true;
    return model;
}

PDFContentLayersModelPointer PDFContentLayersModel::withMovedLayer(PDFObjectReference layer, PDFObjectReference parent, PDFInteger index, QString* errorText) const
{
    using Helper = PDFContentLayersHelper;
    using Item = PDFContentLayerOrderItem;

    if (!Helper::checkLayer(*this, layer, errorText))
    {
        return nullptr;
    }
    if (!isOrderComplete())
    {
        Helper::setError(errorText, tr("The order of the layers of the document is too deep or too long to change it."));
        return nullptr;
    }
    if (parent.isValid() && !getLayer(parent))
    {
        Helper::setError(errorText, tr("The layer does not exist."));
        return nullptr;
    }
    if (parent == layer)
    {
        Helper::setError(errorText, tr("A layer cannot be moved into itself."));
        return nullptr;
    }

    std::shared_ptr<PDFContentLayersModel> model = std::make_shared<PDFContentLayersModel>(*this);

    Item moved;
    if (Helper::takeItem(model->m_order, layer, &moved))
    {
        if (parent.isValid() && Helper::isInSubtree(moved, parent))
        {
            Helper::setError(errorText, tr("A layer cannot be moved into itself."));
            return nullptr;
        }
    }
    else
    {
        moved.kind = Item::Kind::Layer;
        moved.layer = layer;
    }

    std::vector<Item>* target = &model->m_order;
    if (parent.isValid())
    {
        Item* parentItem = Helper::findItem(model->m_order, parent);
        if (!parentItem)
        {
            Item item;
            item.kind = Item::Kind::Layer;
            item.layer = parent;
            model->m_order.push_back(std::move(item));
            parentItem = &model->m_order.back();
        }
        target = &parentItem->children;
    }

    // The place: in front of the shown item of the index (an Other or duplicate item stays behind the shown item it
    // followed); an index beyond the end appends
    size_t position = target->size();
    PDFInteger shown = 0;
    for (size_t i = 0; i < target->size(); ++i)
    {
        if (Helper::isShown((*target)[i]))
        {
            if (shown == index)
            {
                position = i;
                break;
            }
            ++shown;
        }
    }
    target->insert(target->begin() + std::ptrdiff_t(position), std::move(moved));

    model->m_isModified = true;
    return model;
}

PDFContentLayersModelPointer PDFContentLayersModel::withDeletedLayer(PDFObjectReference layer, PDFContentLayerContentMode mode, QString* errorText) const
{
    using Helper = PDFContentLayersHelper;

    if (!Helper::checkLayer(*this, layer, errorText))
    {
        return nullptr;
    }
    if (!isOrderComplete())
    {
        Helper::setError(errorText, tr("The order of the layers of the document is too deep or too long to change it."));
        return nullptr;
    }

    std::shared_ptr<PDFContentLayersModel> model = std::make_shared<PDFContentLayersModel>(*this);
    model->m_layers.erase(model->m_layers.begin() + std::ptrdiff_t(model->m_layerIndex.at(layer)));
    model->updateIndex();
    model->m_deletedLayers[layer] = mode;
    Helper::removeLayer(model->m_order, layer);
    model->m_isModified = true;
    return model;
}

PDFContentLayerCountsPointer PDFContentLayerCounter::count(const PDFDocument* document, const PDFOperationControl* control)
{
    using Helper = PDFContentLayersHelper;

    if (!document || PDFOperationControl::isOperationCanceled(control))
    {
        return nullptr;
    }

    std::vector<PDFInteger> pages;
    const PDFInteger pageCount = PDFInteger(document->getCatalog()->getPageCount());
    for (PDFInteger i = 0; i < pageCount; ++i)
    {
        pages.push_back(i);
    }

    PDFResourceWalk::Options options;
    options.includeAnnotations = false;
    options.maximumDepth = PDFContentEditSession::MAXIMUM_CONTAINER_NESTING;
    const PDFResourceWalkResult walk = PDFResourceWalk::walk(document, pages, options, control);
    if (walk.isCanceled || PDFOperationControl::isOperationCanceled(control))
    {
        return nullptr;
    }

    // The owners with a content of their own
    struct Owner
    {
        PDFContentContainerKey key;
        PDFInteger pageIndex = -1;
    };

    std::vector<Owner> owners;
    for (const PDFResourceWalkNode& node : walk.nodes)
    {
        Owner owner;
        owner.pageIndex = node.pageIndex;
        switch (node.kind)
        {
            case PDFResourceOwnerKind::Page:
                owner.key = PDFContentContainerKey::createPage(node.pageIndex, node.reference);
                break;
            case PDFResourceOwnerKind::Form:
                owner.key = PDFContentContainerKey::createForm(node.reference);
                break;
            case PDFResourceOwnerKind::Pattern:
                owner.key = PDFContentContainerKey::createPatternCell(node.reference);
                break;
            default:
                continue;
        }

        if (owner.key.isValid())
        {
            owners.push_back(owner);
        }
    }

    // The containers are read by the tree builder (the one reader of the operations, no layout of the texts); the
    // font cache locks itself and does not shrink while the job runs. The document is never changed: the cache only
    // reads it.
    PDFFontCache fontCache(64, 256);
    fontCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(document), nullptr));
    fontCache.setCacheShrinkEnabled(&fontCache, false);
    const PDFCMSGeneric cms;

    std::vector<std::map<PDFObjectReference, PDFInteger>> results(owners.size());
    std::atomic_bool isCanceled = false;

    auto countOwner = [&](size_t index)
    {
        if (isCanceled.load() || PDFOperationControl::isOperationCanceled(control))
        {
            isCanceled.store(true);
            return;
        }

        PDFICCProfileCache iccProfileCache;
        iccProfileCache.setDocument(document);

        PDFContentBuildContext context;
        context.fontCache = &fontCache;
        context.iccProfileCache = &iccProfileCache;
        context.cms = &cms;
        context.pageIndex = owners[index].pageIndex;

        PDFContentBuildOptions buildOptions;
        buildOptions.layoutText = false;

        const PDFContentBuildResult result = PDFContentTreeBuilder::build(document, owners[index].key, nullptr, context, buildOptions, control, nullptr);
        if (result.isCanceled)
        {
            isCanceled.store(true);
            return;
        }
        if (!result.container)
        {
            // A content, which cannot be read, counts nothing
            return;
        }

        Helper::countContainer(*result.container, Helper::createSource(document), &results[index], nullptr, nullptr);
    };

    std::vector<size_t> indices(owners.size());
    for (size_t i = 0; i < indices.size(); ++i)
    {
        indices[i] = i;
    }
    PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Page, indices.cbegin(), indices.cend(), countOwner);

    if (isCanceled.load() || PDFOperationControl::isOperationCanceled(control))
    {
        return nullptr;
    }

    // The items ordered by the container, then by the layer; the objects of no layer are not items
    std::map<std::pair<PDFContentContainerKey, PDFObjectReference>, PDFInteger> sorted;
    for (size_t i = 0; i < owners.size(); ++i)
    {
        for (const auto& item : results[i])
        {
            if (item.first.isValid() && item.second > 0)
            {
                sorted[std::make_pair(owners[i].key, item.first)] += item.second;
            }
        }
    }

    std::shared_ptr<PDFContentLayerCounts> counts = std::make_shared<PDFContentLayerCounts>();
    counts->isComplete = !walk.isLimitReached;
    for (const auto& item : sorted)
    {
        if (counts->items.size() >= PDFContentLayerCounts::MAXIMUM_ITEMS)
        {
            counts->isComplete = false;
            break;
        }

        PDFContentLayerCounts::Item countItem;
        countItem.container = item.first.first;
        countItem.layer = item.first.second;
        countItem.count = item.second;
        counts->items.push_back(countItem);
    }

    return counts;
}

PDFInteger PDFContentLayerContainerCounts::getCount(PDFObjectReference layer) const
{
    auto it = counts.find(layer);
    return it != counts.cend() ? it->second : 0;
}

const std::vector<PDFContentNodeId>& PDFContentLayerContainerCounts::getObjects(PDFObjectReference layer) const
{
    static const std::vector<PDFContentNodeId> s_empty;
    auto it = objects.find(layer);
    return it != objects.cend() ? it->second : s_empty;
}

PDFContentLayerContainerCountsPointer PDFContentLayerCounter::countContainer(PDFContentContainerPointer container, const PDFDocument* document, const PDFOperationControl* control)
{
    using Helper = PDFContentLayersHelper;

    if (!container || !document || PDFOperationControl::isOperationCanceled(control))
    {
        return nullptr;
    }

    std::shared_ptr<PDFContentLayerContainerCounts> result = std::make_shared<PDFContentLayerContainerCounts>();
    result->container = container->getKey();
    result->version = container->getVersion();

    if (!Helper::countContainer(*container, Helper::createSource(document), &result->counts, &result->objects, &result->isObjectsComplete, control, &result->walkEntries))
    {
        return nullptr;
    }
    return result;
}

PDFContentLayerUsagePointer PDFContentLayerCounter::collectUsage(const PDFDocument* document, quint64 replacedObjectsRevision, const PDFOperationControl* control)
{
    using Helper = PDFContentLayersHelper;

    if (!document || PDFOperationControl::isOperationCanceled(control))
    {
        return nullptr;
    }

    std::shared_ptr<PDFContentLayerUsage> usage = std::make_shared<PDFContentLayerUsage>();
    usage->replacedObjectsRevision = replacedObjectsRevision;

    // One flat pass over the indirect objects, in the order of their numbers; no reference is followed (a dictionary
    // of the file is a part of exactly one indirect object), so a cycle or a shared node cannot be met twice
    Helper::UsagePass pass(document, usage.get());
    const PDFObjectStorage::PDFObjects& objects = document->getStorage().getObjects();
    for (size_t i = 0; i < objects.size(); ++i)
    {
        if ((i % 4096) == 0 && PDFOperationControl::isOperationCanceled(control))
        {
            return nullptr;
        }

        const PDFObject& object = objects[i].object;
        if (object.isNull())
        {
            continue;
        }

        if (!pass.pass(PDFObjectReference(PDFInteger(i), objects[i].generation), object))
        {
            usage->isComplete = false;
            break;
        }
    }

    if (pass.isExpressionLimitReached())
    {
        usage->isComplete = false;
    }

    // The pages, which use a group by the resources of their content (their own, of a form or a pattern they reach)
    std::vector<PDFInteger> pages;
    const PDFInteger pageCount = PDFInteger(document->getCatalog()->getPageCount());
    for (PDFInteger i = 0; i < pageCount; ++i)
    {
        pages.push_back(i);
    }

    PDFResourceWalk::Options options;
    options.includeAnnotations = false;
    const PDFResourceWalkResult walk = PDFResourceWalk::walk(document, pages, options, control);
    if (walk.isCanceled || PDFOperationControl::isOperationCanceled(control))
    {
        return nullptr;
    }
    if (walk.isLimitReached)
    {
        usage->isComplete = false;
    }

    std::map<PDFObjectReference, std::set<PDFInteger>> pagesOfGroups;
    for (size_t i = 0; i < walk.nodes.size(); ++i)
    {
        const PDFResourceWalkNode& node = walk.nodes[i];
        if (node.kind != PDFResourceOwnerKind::Page && node.kind != PDFResourceOwnerKind::Form && node.kind != PDFResourceOwnerKind::Pattern)
        {
            continue;
        }

        const std::set<PDFObjectReference> groups = Helper::getUsedGroups(document, node.resources, {});
        if (groups.empty())
        {
            continue;
        }

        const std::vector<PDFInteger> nodePages = walk.getPageIndices(i);
        for (const PDFObjectReference& group : groups)
        {
            pagesOfGroups[group].insert(nodePages.cbegin(), nodePages.cend());
        }
    }

    for (const auto& item : pagesOfGroups)
    {
        usage->uses[item.first].pageCount = PDFInteger(item.second.size());
    }

    return usage;
}

PDFContentLayers::NodeLayer PDFContentLayers::getLayerOfNode(const PDFContentEditSession* session, const PDFContentContainerKey& container, PDFContentNodeId node)
{
    using Helper = PDFContentLayersHelper;

    NodeLayer result;
    const PDFContentContainerPointer content = session ? session->getContainer(container) : nullptr;
    PDFContentNodePointer current = content ? content->getNode(node) : nullptr;
    if (!current)
    {
        return result;
    }

    if ((current->getKind() == PDFContentNodeKind::Image || current->getKind() == PDFContentNodeKind::FormUse) && current->getData().xobject.isValid())
    {
        result.reference = Helper::getXObjectLayer(session->getObjectByReference(current->getData().xobject));
        result.isOfXObject = result.reference.isValid();
    }

    const PDFContentNodePointer start = current;
    for (int depth = 0; !result.reference.isValid() && current && depth <= PDFContentContainer::MAXIMUM_DEPTH + 2; ++depth)
    {
        if (current->getKind() == PDFContentNodeKind::MarkedContent && current->getData().optionalContent.isValid())
        {
            result.reference = current->getData().optionalContent;
            result.wrapper = current->getId();
            break;
        }
        current = current->getParentId().isValid() ? content->getNode(current->getParentId()) : PDFContentNodePointer();
    }

    // FX24b's request 2: a marked content of no layer (a tagged sequence, which AssignLayer wrapped INSIDE, R22-11),
    // whose whole content is in ONE wrapper of a layer - every child but its state runs is that marked content of the
    // tag OC - is in that layer (by that wrapper). One pass over its children.
    if (!result.reference.isValid() && start->getKind() == PDFContentNodeKind::MarkedContent)
    {
        PDFContentNodePointer inner;
        bool isWhole = true;
        for (const PDFContentNodePointer& child : start->getChildren())
        {
            if (!child || child->getKind() == PDFContentNodeKind::StateRun)
            {
                continue;
            }
            if (inner || child->getKind() != PDFContentNodeKind::MarkedContent || !child->getData().optionalContent.isValid())
            {
                isWhole = false;
                break;
            }
            inner = child;
        }
        if (isWhole && inner)
        {
            result.reference = inner->getData().optionalContent;
            result.wrapper = inner->getId();
        }
    }

    if (!result.reference.isValid())
    {
        return result;
    }

    const PDFContentLayersModelPointer model = session->getLayers();
    if (model && model->getLayer(result.reference))
    {
        result.isLayer = true;
    }
    else if (model && model->isDeleted(result.reference))
    {
        result.isDeleted = true;
    }
    else
    {
        result.isMembership = true;
    }
    return result;
}

std::map<PDFObjectReference, PDFInteger> PDFContentLayers::countObjects(const PDFContentEditSession* session, const PDFContentContainerKey& container)
{
    using Helper = PDFContentLayersHelper;

    std::map<PDFObjectReference, PDFInteger> result;
    const PDFContentContainerPointer content = session ? session->getContainer(container) : nullptr;
    if (content)
    {
        Helper::countContainer(*content, Helper::createSource(session), &result, nullptr, nullptr);
    }
    return result;
}

PDFContentLayerContainerCountsPointer PDFContentLayers::countLoaded(const PDFContentEditSession* session, const PDFContentContainerKey& container)
{
    using Helper = PDFContentLayersHelper;

    const PDFContentContainerPointer content = session ? session->getContainer(container) : nullptr;
    if (!content || content->getNodeCount() > MAXIMUM_DIRECT_COUNT_NODES)
    {
        return nullptr;
    }

    std::shared_ptr<PDFContentLayerContainerCounts> result = std::make_shared<PDFContentLayerContainerCounts>();
    result->container = content->getKey();
    result->version = content->getVersion();

    Helper::countContainer(*content, Helper::createSource(session), &result->counts, &result->objects, &result->isObjectsComplete, nullptr, &result->walkEntries);
    return result;
}

std::vector<PDFContentNodeId> PDFContentLayers::getObjects(const PDFContentEditSession* session, const PDFContentContainerKey& container, PDFObjectReference layer)
{
    using Helper = PDFContentLayersHelper;

    std::vector<PDFContentNodeId> result;
    const PDFContentContainerPointer content = session ? session->getContainer(container) : nullptr;
    if (content && layer.isValid())
    {
        auto onObject = [&result, layer](const PDFContentNode& node, const std::vector<PDFObjectReference>& layers, const std::vector<PDFObjectReference>&)
        {
            if (std::binary_search(layers.cbegin(), layers.cend(), layer))
            {
                result.push_back(node.getId());
            }
        };
        Helper::walkLayers(*content, Helper::createSource(session), onObject, Helper::ShowVisitor(), nullptr);
    }
    return result;
}

void PDFContentLayers::getContentOfLayer(const PDFContentEditSession* session,
                                         const PDFContentContainerKey& container,
                                         PDFObjectReference layer,
                                         const PDFDocument* original,
                                         const std::set<PDFObjectReference>& goneLayers,
                                         std::vector<PDFContentNodeId>* objects,
                                         std::vector<PDFContentNodeId>* shows)
{
    using Helper = PDFContentLayersHelper;

    const PDFContentContainerPointer content = session ? session->getContainer(container) : nullptr;
    if (!content || !layer.isValid())
    {
        return;
    }

    Helper::LayerSource source = Helper::createSource(session);
    source.goneLayers = goneLayers;
    if (original)
    {
        // The membership dictionaries as the original document has them (the write cleaned the deleted groups out of
        // them); an object, which the original document does not have, from the session
        source.resolver = Helper::ObjectResolver([session, original](PDFObjectReference reference)
        {
            PDFObject object = original->getObjectByReference(reference);
            return !object.isNull() ? object : session->getObjectByReference(reference);
        });
        source.getPropertyList = [original](const PDFContentContainerKey& key, const PDFContentNode& node)
        {
            return Helper::getOriginalPropertyList(original, key, node);
        };
    }

    auto onObject = [objects, layer](const PDFContentNode& node, const std::vector<PDFObjectReference>&, const std::vector<PDFObjectReference>& ownLayers)
    {
        if (std::binary_search(ownLayers.cbegin(), ownLayers.cend(), layer))
        {
            objects->push_back(node.getId());
        }
    };
    auto onShow = [shows, layer](const PDFContentNode& node, const std::vector<PDFObjectReference>& layers, const std::vector<PDFObjectReference>& textLayers)
    {
        if (!std::binary_search(textLayers.cbegin(), textLayers.cend(), layer) && std::binary_search(layers.cbegin(), layers.cend(), layer))
        {
            shows->push_back(node.getId());
        }
    };
    Helper::walkLayers(*content, source, onObject, onShow, nullptr);
}

std::set<PDFObjectReference> PDFContentLayers::getUsedLayers(const PDFDocument* document, const PDFObject& resources, const std::set<PDFObjectReference>& goneLayers)
{
    return document ? PDFContentLayersHelper::getUsedGroups(document, resources, goneLayers) : std::set<PDFObjectReference>();
}

QString PDFContentLayers::getDisplayName(const PDFContentLayer& layer)
{
    return !layer.name.isEmpty() ? layer.name : tr("Layer %1").arg(layer.reference.objectNumber);
}

}   // namespace pdf
