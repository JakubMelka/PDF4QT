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

// Edit Content, stage E5: the structure of the content of a container. The contract (7) is the head comment of
// pdfcontenttagging.h.
//
// One walk of the tree of a container (an explicit stack, each node once) decides for every object, which marked
// content above it speaks for it - the nearest one with the tag Artifact or with an MCID - and puts it into one of
// the three lists. getTagOfNode answers the same question for one node by a climb to the root.

#include "pdfcontenttagging.h"

#include "pdfcontenteditsession.h"
#include "pdfoperationcontrol.h"

#include <algorithm>
#include <atomic>
#include <map>
#include <set>
#include <utility>

namespace pdf
{

/// The walk of a container for the structure.
///
/// Threads and ownership: static functions over immutable values; a Classification lives on the stack of one call.
class PDFContentTaggingHelper
{
public:
    PDFContentTaggingHelper() = delete;

    using Kind = PDFContentNodeKind;
    using ElementId = PDFContentStructureElementId;
    using Model = PDFContentStructureModel;

    /// The nodes between two looks at the control
    static constexpr size_t CANCEL_INTERVAL = 1024;

    /// The walks of a container made in this process (PDFContentTagging::getContainerWalkCount)
    static inline std::atomic<quint64> walkCount = 0;

    /// A regular sequence of an element in the container
    struct Sequence
    {
        PDFContentNodeId id;
        PDFInteger mcid = -1;
        ElementId element = -1;
        std::vector<std::pair<size_t, PDFContentNodeId>> objects;   ///< With the number of the visit of each (the order of the content)
    };

    /// What one walk found
    struct Classification
    {
        std::vector<Sequence> sequences;                    ///< In the order of the content
        std::vector<PDFContentTaggedArtifact> artifacts;    ///< In the order of the content, also those without an object
        std::vector<PDFContentNodeId> notTagged;
        bool isComplete = true;
        bool isCanceled = false;
    };

    /// A painting node (pdfcontentlayers.h): a path with a painting operator other than n, a text object, an
    /// image, a shading, a use of a form
    static bool isObject(const PDFContentNode& node)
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

    /// A marked content, which decides the tag of what is inside of it: the tag Artifact, or an MCID
    static bool isDeciding(const PDFContentNode::Data& data)
    {
        return data.kind == Kind::MarkedContent && (data.isArtifact || data.mcid.has_value());
    }

    static bool isPage(const PDFContentContainer& container)
    {
        return container.getKey().kind == PDFContentContainerKey::Kind::Page;
    }

    /// The key of the content of a page (/StructParents): of the container, else the key the session gave the
    /// page (PDFContentStructureModel::getStructuralParentKey); -1 for none and for a container, which is no page
    static PDFInteger getKey(const PDFContentContainer& container, const Model* model)
    {
        if (!isPage(container))
        {
            return -1;
        }

        PDFInteger key = container.getStructuralParentKey();
        if (key < 0 && model)
        {
            key = model->getStructuralParentKey(container.getKey().reference);
        }
        return key;
    }

    static QByteArray getName(const PDFObject& properties, const char* key)
    {
        if (!properties.isDictionary())
        {
            return QByteArray();
        }

        const PDFObject& value = properties.getDictionary()->get(key);
        return value.isName() ? value.getString() : QByteArray();
    }

    /// The tag a deciding marked content gives its content
    static PDFContentNodeTag getTagOfSequence(const PDFContentNode::Data& data, PDFInteger key, const Model* model)
    {
        PDFContentNodeTag tag;
        tag.sequence = data.id;

        if (data.isArtifact)
        {
            tag.kind = PDFContentNodeTag::Kind::Artifact;
            tag.artifactType = getName(data.properties, "Type");
            tag.artifactSubtype = getName(data.properties, "Subtype");
            return tag;
        }

        tag.mcid = *data.mcid;
        const ElementId element = (model && key >= 0) ? model->getElementOfMarkedContent(key, tag.mcid) : ElementId(-1);
        if (element >= 0 && model->isContentRegular(key, tag.mcid))
        {
            tag.kind = PDFContentNodeTag::Kind::Tagged;
            tag.element = element;
        }
        else
        {
            tag.isOrphan = true;
        }
        return tag;
    }

    /// The first show of a text object in the order of the content with the deciding marked content between the
    /// text object and it (nullptr: none); \p show is nullptr for a text object without a show
    static void findFirstShow(const PDFContentNode& textObject, const PDFContentNode** show, const PDFContentNode** deciding)
    {
        *show = nullptr;
        *deciding = nullptr;

        std::vector<std::pair<const PDFContentNode*, const PDFContentNode*>> stack = { std::make_pair(&textObject, static_cast<const PDFContentNode*>(nullptr)) };
        while (!stack.empty())
        {
            const PDFContentNode* node = stack.back().first;
            const PDFContentNode* nearest = stack.back().second;
            stack.pop_back();

            if (node->getKind() == Kind::TextShow)
            {
                *show = node;
                *deciding = nearest;
                return;
            }

            if (isDeciding(node->getData()))
            {
                nearest = node;
            }

            const std::vector<PDFContentNodePointer>& children = node->getChildren();
            for (auto it = children.crbegin(); it != children.crend(); ++it)
            {
                if (*it)
                {
                    stack.emplace_back(it->get(), nearest);
                }
            }
        }
    }

    /// The one walk of a container. \p maximumObjects bounds the objects of all the lists together.
    static Classification classify(const PDFContentContainer& container, const Model* model, const PDFOperationControl* control, size_t maximumObjects)
    {
        walkCount.fetch_add(1, std::memory_order_relaxed);

        Classification result;
        if (!container.getRoot())
        {
            return result;
        }

        const bool isPageContainer = isPage(container);
        const PDFInteger key = getKey(container, model);

        /// What speaks for the content of a deciding marked content: a list of the result
        struct Decision
        {
            PDFContentNodeTag::Kind kind = PDFContentNodeTag::Kind::NotTagged;
            size_t index = 0;   ///< Of the sequence or of the artifact
        };

        /// A text object without a deciding marked content above it: it is listed once in every list one of its
        /// shows belongs to
        struct TextObject
        {
            PDFContentNodeId id;
            size_t order = 0;
            std::set<int> decisions;    ///< The decisions (-1: none) it was listed for
        };

        struct Frame
        {
            const PDFContentNode* node = nullptr;
            int decision = -1;      ///< Index of the nearest decision above the node, -1 for none
            int textObject = -1;    ///< Index of the text object above the node, which is listed by its shows
        };

        std::vector<Decision> decisions;
        std::vector<TextObject> textObjects;
        std::vector<Frame> stack = { Frame{ container.getRoot().get(), -1, -1 } };
        size_t visitCount = 0;
        size_t objectCount = 0;

        // Puts an object into the list of a decision; false, when the bound of the lists is reached
        auto addObject = [&](int decision, PDFContentNodeId id, size_t order)
        {
            if (objectCount >= maximumObjects)
            {
                result.isComplete = false;
                return false;
            }
            ++objectCount;

            const Decision* item = decision >= 0 ? &decisions[size_t(decision)] : nullptr;
            if (!item || item->kind == PDFContentNodeTag::Kind::NotTagged)
            {
                result.notTagged.push_back(id);
            }
            else if (item->kind == PDFContentNodeTag::Kind::Artifact)
            {
                result.artifacts[item->index].objects.push_back(id);
            }
            else
            {
                result.sequences[item->index].objects.emplace_back(order, id);
            }
            return true;
        };

        while (!stack.empty())
        {
            const Frame frame = stack.back();
            stack.pop_back();

            const size_t order = visitCount++;
            if (order % CANCEL_INTERVAL == 0 && PDFOperationControl::isOperationCanceled(control))
            {
                result.isCanceled = true;
                return result;
            }

            const PDFContentNode& node = *frame.node;
            const PDFContentNode::Data& data = node.getData();
            int decision = frame.decision;
            int textObject = frame.textObject;

            if (isPageContainer && isDeciding(data))
            {
                const PDFContentNodeTag tag = getTagOfSequence(data, key, model);

                Decision item;
                item.kind = tag.kind;
                if (tag.kind == PDFContentNodeTag::Kind::Artifact)
                {
                    PDFContentTaggedArtifact artifact;
                    artifact.sequence = data.id;
                    artifact.type = tag.artifactType;
                    artifact.subtype = tag.artifactSubtype;
                    item.index = result.artifacts.size();
                    result.artifacts.push_back(std::move(artifact));
                }
                else if (tag.kind == PDFContentNodeTag::Kind::Tagged)
                {
                    Sequence sequence;
                    sequence.id = data.id;
                    sequence.mcid = tag.mcid;
                    sequence.element = tag.element;
                    item.index = result.sequences.size();
                    result.sequences.push_back(std::move(sequence));
                }

                decision = int(decisions.size());
                decisions.push_back(item);
            }

            bool isAdded = true;
            if (isObject(node))
            {
                if (data.kind == Kind::TextObject && decision < 0 && isPageContainer)
                {
                    // Its shows decide; a text object without a show is not tagged
                    const PDFContentNode* show = nullptr;
                    const PDFContentNode* deciding = nullptr;
                    findFirstShow(node, &show, &deciding);
                    if (show)
                    {
                        textObject = int(textObjects.size());
                        textObjects.push_back(TextObject{ data.id, order, { } });
                    }
                    else
                    {
                        isAdded = addObject(-1, data.id, order);
                    }
                }
                else
                {
                    isAdded = addObject(decision, data.id, order);
                }
            }
            else if (data.kind == Kind::TextShow && textObject >= 0)
            {
                TextObject& item = textObjects[size_t(textObject)];
                if (item.decisions.insert(decision).second)
                {
                    isAdded = addObject(decision, item.id, item.order);
                }
            }

            if (!isAdded)
            {
                break;
            }

            const std::vector<PDFContentNodePointer>& children = node.getChildren();
            for (auto it = children.crbegin(); it != children.crend(); ++it)
            {
                if (*it)
                {
                    stack.push_back(Frame{ it->get(), decision, textObject });
                }
            }
        }

        return result;
    }

    /// The objects of some sequences in the order of the content, each once
    static std::vector<PDFContentNodeId> getObjects(const std::vector<const Sequence*>& sequences)
    {
        std::vector<std::pair<size_t, PDFContentNodeId>> objects;
        for (const Sequence* sequence : sequences)
        {
            objects.insert(objects.end(), sequence->objects.cbegin(), sequence->objects.cend());
        }

        std::sort(objects.begin(), objects.end());
        objects.erase(std::unique(objects.begin(), objects.end()), objects.end());

        std::vector<PDFContentNodeId> result;
        result.reserve(objects.size());
        for (const auto& object : objects)
        {
            result.push_back(object.second);
        }
        return result;
    }

    /// The items of the reading order (the contract 7, "items"): one per element with a regular sequence in the
    /// container, in the order of the first of its identifiers in the reading order of the model; a sequence the
    /// reading order does not have (an element, whose page the model does not know) follows in the order of the
    /// content
    static std::vector<PDFContentTaggedItem> createItems(const Classification& classification, const Model* model, PDFInteger key)
    {
        const std::vector<Sequence>& sequences = classification.sequences;

        std::map<PDFInteger, std::vector<size_t>> sequencesOfIdentifier;
        for (size_t i = 0; i < sequences.size(); ++i)
        {
            sequencesOfIdentifier[sequences[i].mcid].push_back(i);
        }

        std::vector<std::vector<const Sequence*>> itemSequences;
        std::map<ElementId, size_t> itemOfElement;
        std::vector<bool> isPlaced(sequences.size(), false);

        auto place = [&](size_t index)
        {
            if (isPlaced[index])
            {
                return;
            }
            isPlaced[index] = true;

            const Sequence& sequence = sequences[index];
            auto it = itemOfElement.find(sequence.element);
            if (it == itemOfElement.end())
            {
                it = itemOfElement.emplace(sequence.element, itemSequences.size()).first;
                itemSequences.emplace_back();
            }
            itemSequences[it->second].push_back(&sequence);
        };

        if (model && key >= 0)
        {
            for (const PDFInteger mcid : model->getReadingOrder(key))
            {
                auto it = sequencesOfIdentifier.find(mcid);
                if (it != sequencesOfIdentifier.end())
                {
                    for (const size_t index : it->second)
                    {
                        place(index);
                    }
                }
            }
        }

        for (size_t i = 0; i < sequences.size(); ++i)
        {
            place(i);
        }

        std::vector<PDFContentTaggedItem> items;
        items.reserve(itemSequences.size());
        for (const std::vector<const Sequence*>& sequencesOfItem : itemSequences)
        {
            PDFContentTaggedItem item;
            item.number = PDFInteger(items.size()) + 1;
            item.element = sequencesOfItem.front()->element;
            for (const Sequence* sequence : sequencesOfItem)
            {
                item.sequences.push_back(sequence->id);
                item.mcids.push_back(sequence->mcid);
            }
            item.objects = getObjects(sequencesOfItem);
            items.push_back(std::move(item));
        }
        return items;
    }

    /// Some elements (those the model has and has not removed) and, when asked for, every element below them: one
    /// visited set for all of them, depth PDFContentStructureModel::MAXIMUM_DEPTH below each given element. An element
    /// is reached twice, when one given element lies below another given one; the visited set is also the result set,
    /// so it changes the cost only (the subtree is not walked again), never the result.
    static std::set<ElementId> getElements(const Model& model, const std::vector<ElementId>& elements, bool withDescendants)
    {
        std::set<ElementId> visited;
        std::vector<std::pair<ElementId, int>> stack;
        for (const ElementId element : elements)
        {
            const PDFContentStructureElement* data = model.getElement(element);
            if (data && !data->isRemoved && visited.insert(element).second)
            {
                stack.emplace_back(element, 0);
            }
        }

        if (!withDescendants)
        {
            return visited;
        }

        while (!stack.empty())
        {
            const ElementId current = stack.back().first;
            const int depth = stack.back().second;
            stack.pop_back();

            const PDFContentStructureElement* data = model.getElement(current);
            if (!data || data->isRemoved || depth >= Model::MAXIMUM_DEPTH)
            {
                continue;
            }

            for (const PDFContentStructureChild& child : data->children)
            {
                if (child.kind == PDFContentStructureChild::Kind::Element && visited.insert(child.element).second)
                {
                    stack.emplace_back(child.element, depth + 1);
                }
            }
        }
        return visited;
    }
};

const PDFContentTaggedItem* PDFContentTaggedPage::getItem(PDFContentStructureElementId element) const
{
    for (const PDFContentTaggedItem& item : items)
    {
        if (item.element == element)
        {
            return &item;
        }
    }

    return nullptr;
}

std::vector<PDFContentNodeId> PDFContentTaggedPage::getArtifactObjects() const
{
    std::vector<PDFContentNodeId> result;
    for (const PDFContentTaggedArtifact& artifact : artifacts)
    {
        result.insert(result.end(), artifact.objects.cbegin(), artifact.objects.cend());
    }

    return result;
}

PDFContentNodeTag PDFContentTagging::getTagOfNode(const PDFContentContainer* container, const PDFContentStructureModel* model, PDFContentNodeId node)
{
    using Helper = PDFContentTaggingHelper;

    // Nothing is tagged in a form or in a pattern cell for the editor (the contract 7, "Not a page")
    if (!container || !Helper::isPage(*container))
    {
        return PDFContentNodeTag();
    }

    const PDFContentNodePointer start = container->getNode(node);
    if (!start)
    {
        return PDFContentNodeTag();
    }

    const PDFInteger key = Helper::getKey(*container, model);

    // The nearest deciding marked content, the node itself included
    int depth = 0;
    for (PDFContentNodePointer current = start; current && depth <= PDFContentContainer::MAXIMUM_DEPTH + 2; current = container->getParent(current->getId()), ++depth)
    {
        if (Helper::isDeciding(current->getData()))
        {
            return Helper::getTagOfSequence(current->getData(), key, model);
        }
    }

    // A text object, which is in none: its first show answers
    if (start->getKind() == PDFContentNodeKind::TextObject)
    {
        const PDFContentNode* show = nullptr;
        const PDFContentNode* deciding = nullptr;
        Helper::findFirstShow(*start, &show, &deciding);
        if (show && deciding)
        {
            return Helper::getTagOfSequence(deciding->getData(), key, model);
        }
    }

    return PDFContentNodeTag();
}

PDFContentTaggedPagePointer PDFContentTagging::classify(PDFContentContainerPointer container, PDFContentStructureModelPointer model, const PDFOperationControl* control)
{
    return classify(std::move(container), std::move(model), control, PDFContentTaggedPage::MAXIMUM_LISTED_OBJECTS);
}

PDFContentTaggedPagePointer PDFContentTagging::classify(PDFContentContainerPointer container,
                                                        PDFContentStructureModelPointer model,
                                                        const PDFOperationControl* control,
                                                        size_t maximumListedObjects)
{
    using Helper = PDFContentTaggingHelper;

    if (!container || PDFOperationControl::isOperationCanceled(control))
    {
        return nullptr;
    }

    Helper::Classification classification = Helper::classify(*container, model.get(), control, qMin(maximumListedObjects, PDFContentTaggedPage::MAXIMUM_LISTED_OBJECTS));
    if (classification.isCanceled)
    {
        return nullptr;
    }

    auto result = std::make_shared<PDFContentTaggedPage>();
    result->container = container->getKey();
    result->containerVersion = container->getVersion();
    result->structureVersion = model ? model->getVersion() : 0;
    result->isPage = Helper::isPage(*container);
    result->structuralParentKey = Helper::getKey(*container, model.get());
    result->items = Helper::createItems(classification, model.get(), result->structuralParentKey);
    result->notTagged = std::move(classification.notTagged);
    result->isComplete = classification.isComplete;

    // An artifact without an object is not listed
    for (PDFContentTaggedArtifact& artifact : classification.artifacts)
    {
        if (!artifact.objects.empty())
        {
            result->artifacts.push_back(std::move(artifact));
        }
    }

    return result;
}

PDFContentTaggedPagePointer PDFContentTagging::classifyLoaded(const PDFContentEditSession* session, const PDFContentContainerKey& container)
{
    PDFContentContainerPointer content = session ? session->getContainer(container) : nullptr;
    if (!content || content->getNodeCount() > MAXIMUM_DIRECT_NODES)
    {
        return nullptr;
    }

    return classify(std::move(content), session->getStructure(), nullptr);
}

std::vector<PDFContentNodeId> PDFContentTagging::getNodesOfElement(const PDFContentContainer* container,
                                                                   const PDFContentStructureModel* model,
                                                                   PDFContentStructureElementId element,
                                                                   bool withDescendants)
{
    return getNodesOfElements(container, model, std::vector<PDFContentStructureElementId>{ element }, withDescendants);
}

std::vector<PDFContentNodeId> PDFContentTagging::getNodesOfElements(const PDFContentContainer* container,
                                                                    const PDFContentStructureModel* model,
                                                                    const std::vector<PDFContentStructureElementId>& elements,
                                                                    bool withDescendants)
{
    using Helper = PDFContentTaggingHelper;

    if (!container || !model || !Helper::isPage(*container))
    {
        return {};
    }

    const std::set<PDFContentStructureElementId> found = Helper::getElements(*model, elements, withDescendants);
    if (found.empty())
    {
        return {};
    }

    // One walk of the container for all the elements
    const Helper::Classification classification = Helper::classify(*container, model, nullptr, PDFContentTaggedPage::MAXIMUM_LISTED_OBJECTS);

    std::vector<const Helper::Sequence*> sequences;
    for (const Helper::Sequence& sequence : classification.sequences)
    {
        if (found.count(sequence.element))
        {
            sequences.push_back(&sequence);
        }
    }

    return Helper::getObjects(sequences);
}

quint64 PDFContentTagging::getContainerWalkCount()
{
    return PDFContentTaggingHelper::walkCount.load(std::memory_order_relaxed);
}

}   // namespace pdf
