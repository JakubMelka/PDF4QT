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

#include "pdfcontentgroups.h"

#include "pdfcontentcolor.h"
#include "pdfcontentcommands_groups.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentnode.h"
#include "pdfdocument.h"
#include "pdfoperationcontrol.h"
#include "pdfresourcewalk.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <set>

namespace pdf
{

// Edit Content, stage E4, package P43. The contract is the head of pdfcontentgroups.h. Written: the owners of the
// document and the number of the uses (contract 8), the reading of a transparency group and the box of a new group
// (contract 9).

/// Helpers of this file (static functions only)
class PDFContentGroupsHelper
{
public:
    PDFContentGroupsHelper() = delete;

    /// The most nodes of the loaded containers one count of the uses looks at; beyond it the count is not exact
    static constexpr size_t MAXIMUM_COUNTED_NODES = 4000000;

    /// The stream dictionary of a form XObject (/Subtype /Form); nullptr for anything else
    static const PDFDictionary* getFormDictionary(const PDFObject& object)
    {
        if (!object.isStream())
        {
            return nullptr;
        }

        const PDFDictionary* dictionary = object.getStream()->getDictionary();
        const PDFObject& subtype = dictionary->get("Subtype");
        return subtype.isName() && subtype.getString() == "Form" ? dictionary : nullptr;
    }

    /// The form XObject of a use as the session sees it; a null object for a node, which is no use of a form
    static PDFObject getFormObject(const PDFContentEditSession* session, const PDFContentContainerKey& key, PDFContentNodeId nodeId)
    {
        const PDFContentContainerPointer container = session ? session->getContainer(key) : PDFContentContainerPointer();
        const PDFContentNodePointer node = container ? container->getNode(nodeId) : PDFContentNodePointer();
        if (!node || node->getKind() != PDFContentNodeKind::FormUse)
        {
            return PDFObject();
        }

        const PDFContentNode::Data& data = node->getData();
        const PDFObject form = data.xobject.isValid() ? session->getObjectByReference(data.xobject)
                                                      : session->getObject(container->getResources().getObject(PDFContentResourceCategory::XObject, data.resourceName));
        return getFormDictionary(form) ? form : PDFObject();
    }

    /// The dictionary /Group of a form, when it is a transparency group (/S /Transparency; ISO 32000-2, 11.6.6)
    static PDFObject getGroupDictionary(const PDFContentEditSession* session, const PDFObject& form)
    {
        const PDFDictionary* dictionary = getFormDictionary(form);
        const PDFObject group = dictionary ? session->getObject(dictionary->get("Group")) : PDFObject();
        if (!group.isDictionary())
        {
            return PDFObject();
        }

        const PDFObject subtype = session->getObject(group.getDictionary()->get("S"));
        return subtype.isName() && subtype.getString() == "Transparency" ? group : PDFObject();
    }

    static void addPage(std::vector<PDFInteger>* pages, PDFInteger pageIndex)
    {
        if (pageIndex >= 0 && std::find(pages->cbegin(), pages->cend(), pageIndex) == pages->cend())
        {
            pages->push_back(pageIndex);
        }
    }

    /// The largest scale of a matrix: the square root of the larger eigenvalue of A^T x A of its linear part A
    static PDFReal getLargestScale(const QTransform& matrix)
    {
        const PDFReal a = matrix.m11();
        const PDFReal b = matrix.m12();
        const PDFReal c = matrix.m21();
        const PDFReal d = matrix.m22();
        const PDFReal mean = (a * a + b * b + c * c + d * d) / 2.0;
        const PDFReal difference = (a * a + b * b - c * c - d * d) / 2.0;
        const PDFReal mixed = a * c + b * d;
        const PDFReal scale = std::sqrt(mean + std::sqrt(difference * difference + mixed * mixed));
        return std::isfinite(scale) ? scale : 0.0;
    }

    /// The value of a property of a leaf: of the wraps, which reach it, else of its state
    static const PDFContentStateValue* getOverrideValue(const std::optional<PDFContentStateOverride>& override, PDFContentStateProperty property)
    {
        if (!override)
        {
            return nullptr;
        }

        const auto it = override->properties.find(property);
        return it != override->properties.cend() ? &it->second : nullptr;
    }

    /// The margin of a stroke around its path (contract 9, "/BBox"): w x s x j / 2, with j the miter limit for the
    /// miter join (not below the square root of 2), else the square root of 2
    static PDFReal getStrokeMargin(const PDFContentNode& node, const std::optional<PDFContentStateOverride>& override, PDFReal scale)
    {
        using Property = PDFContentStateProperty;
        using Kind = PDFContentStateValue::Kind;

        if (!node.getState())
        {
            return 0.0;
        }

        const PDFPageContentProcessorState& state = node.getState()->getState();
        const PDFContentStateValue* widthValue = getOverrideValue(override, Property::LineWidth);
        const PDFContentStateValue* joinValue = getOverrideValue(override, Property::LineJoin);
        const PDFContentStateValue* limitValue = getOverrideValue(override, Property::MiterLimit);

        const PDFReal width = widthValue && widthValue->kind == Kind::Real ? widthValue->real : state.getLineWidth();
        const bool isMiter = joinValue && joinValue->kind == Kind::Integer ? joinValue->integer == 0 : state.getLineJoinStyle() == Qt::MiterJoin;
        const PDFReal limit = limitValue && limitValue->kind == Kind::Real ? limitValue->real : state.getMitterLimit();

        const PDFReal root = std::sqrt(PDFReal(2.0));
        const PDFReal factor = isMiter && std::isfinite(limit) ? std::max(limit, root) : root;
        const PDFReal margin = std::abs(width) * scale * factor / 2.0;
        return std::isfinite(margin) ? margin : 0.0;
    }

    /// The margin of one leaf around its box (contract 9, "/BBox"): a stroked path, a text object (one em of its
    /// largest font, and its stroke), every other node 0
    static PDFReal getLeafMargin(const PDFContentContainer& container, const PDFContentNode& node)
    {
        using Property = PDFContentStateProperty;

        if (!node.getState() || (node.getKind() != PDFContentNodeKind::Path && node.getKind() != PDFContentNodeKind::TextObject))
        {
            return 0.0;
        }

        const std::optional<PDFContentStateOverride> override = container.getEffectiveOverride(node.getId());
        const QTransform matrix = (override ? override->transform : QTransform()) * node.getState()->getCurrentTransformationMatrix();
        const PDFReal scale = getLargestScale(matrix);

        if (node.getKind() == PDFContentNodeKind::Path)
        {
            return node.getData().paint.stroke ? getStrokeMargin(node, override, scale) : 0.0;
        }

        // The shows of the text: at most the children of one text object, each once
        PDFReal margin = 0.0;
        const PDFContentStateValue* modeValue = getOverrideValue(override, Property::TextRenderingMode);
        for (const PDFContentNodePointer& child : node.getChildren())
        {
            if (child->getKind() != PDFContentNodeKind::TextShow)
            {
                continue;
            }

            const PDFContentNode::Data& data = child->getData();
            const QTransform textMatrix = (data.textItems.empty() ? QTransform() : data.textItems.front().textMatrix) * matrix;
            const PDFReal em = std::abs(data.textState.fontSize) * getLargestScale(textMatrix);
            margin = std::max(margin, std::isfinite(em) ? em : 0.0);

            const TextRenderingMode mode = modeValue && modeValue->kind == PDFContentStateValue::Kind::Integer ? TextRenderingMode(modeValue->integer) : data.textState.renderingMode;
            switch (mode)
            {
                case TextRenderingMode::Stroke:
                case TextRenderingMode::FillStroke:
                case TextRenderingMode::StrokeClip:
                case TextRenderingMode::FillStrokeClip:
                    margin = std::max(margin, getStrokeMargin(*child, override, scale));
                    break;

                default:
                    break;
            }
        }
        return margin;
    }

    /// A number of a box rounded outward to 2 decimals (the noise of the arithmetic is no reason to grow the box)
    static PDFReal roundOutward(PDFReal value, bool isUpper)
    {
        constexpr PDFReal NOISE = 1e-6;
        return isUpper ? std::ceil(value * 100.0 - NOISE) / 100.0 : std::floor(value * 100.0 + NOISE) / 100.0;
    }
};

PDFContentSharedOwnersPointer PDFContentSharedContent::collectOwners(const PDFDocument* document, quint64 replacedObjectsRevision, const PDFOperationControl* control)
{
    if (!document)
    {
        return nullptr;
    }

    // One walk over the resources of all pages (PDFResourceWalk: one visited set, a depth limit, a budget of the nodes;
    // an owner reached by two paths or by a cycle is one node)
    std::vector<PDFInteger> pageIndices(document->getCatalog()->getPageCount());
    std::iota(pageIndices.begin(), pageIndices.end(), PDFInteger(0));
    const PDFResourceWalkResult walk = PDFResourceWalk::walk(document, pageIndices, PDFResourceWalk::Options(), control);
    if (walk.isCanceled || PDFOperationControl::isOperationCanceled(control))
    {
        return nullptr;
    }

    std::shared_ptr<PDFContentSharedOwners> owners = std::make_shared<PDFContentSharedOwners>();
    owners->replacedObjectsRevision = replacedObjectsRevision;
    owners->isComplete = !walk.isLimitReached;

    size_t entryCount = 0;
    for (size_t index = 0; index < walk.nodes.size() && owners->isComplete; ++index)
    {
        if (PDFOperationControl::isOperationCanceled(control))
        {
            return nullptr;
        }

        const PDFResourceWalkNode& node = walk.nodes[index];
        if (!node.resources.isDictionary())
        {
            continue;
        }

        // The forms of /XObject and the patterns of /Pattern the owner names, each once (two names of one object are
        // one owner)
        std::set<PDFObjectReference> named;
        const PDFDictionary* resources = node.resources.getDictionary();
        for (const char* category : { "XObject", "Pattern" })
        {
            const PDFObject& entries = document->getObject(resources->get(category));
            if (!entries.isDictionary())
            {
                continue;
            }

            const PDFDictionary* dictionary = entries.getDictionary();
            const bool isForms = qstrcmp(category, "XObject") == 0;
            for (size_t i = 0; i < dictionary->getCount(); ++i)
            {
                const PDFObject& value = dictionary->getValue(i);
                if (value.isReference() && (!isForms || PDFContentGroupsHelper::getFormDictionary(document->getObject(value))))
                {
                    named.insert(value.getReference());
                }
            }
        }
        if (named.empty())
        {
            continue;
        }

        PDFContentSharedOwners::Owner owner;
        owner.reference = node.reference;
        switch (node.kind)
        {
            case PDFResourceOwnerKind::Page:
                owner.container = PDFContentContainerKey::createPage(node.pageIndex, node.reference);
                break;
            case PDFResourceOwnerKind::Form:
                owner.container = PDFContentContainerKey::createForm(node.reference);
                break;
            case PDFResourceOwnerKind::Pattern:
                owner.container = PDFContentContainerKey::createPatternCell(node.reference);
                break;
            default:
                // An appearance stream, a glyph of a Type 3 font, the group of a soft mask: no container of the editor
                break;
        }
        owner.pages = walk.getPageIndices(index);

        for (const PDFObjectReference& reference : named)
        {
            if (entryCount >= PDFContentSharedOwners::MAXIMUM_ENTRIES)
            {
                owners->isComplete = false;
                break;
            }
            owners->owners[reference].push_back(owner);
            ++entryCount;
        }
    }

    return owners;
}

PDFContentSharedUses PDFContentSharedContent::getUses(const PDFContentEditSession* session, const PDFContentSharedOwners* owners, PDFObjectReference object)
{
    PDFContentSharedUses uses;
    if (!session || !object.isValid())
    {
        return uses;
    }

    // What the object is decides, which nodes use it: a form - the FormUse nodes; a pattern - the paths and the texts
    // painted with it
    const PDFObject value = session->getObjectByReference(object);
    const bool isForm = PDFContentGroupsHelper::getFormDictionary(value) != nullptr;
    const bool isPattern = !isForm && PDFContentPatterns::describe(session, PDFObject::createReference(object)).has_value();
    if (!isForm && !isPattern)
    {
        return uses;
    }

    // The loaded containers: counted exactly. Each container is a tree walked once; the nodes of all of them together
    // are bounded.
    bool isBounded = true;
    size_t visited = 0;
    std::vector<const PDFContentNode*> stack;
    for (const PDFContentContainerKey& key : session->getContainerKeys())
    {
        const PDFContentContainerPointer container = session->getContainer(key);
        if (!container || !container->getRoot())
        {
            continue;
        }

        PDFInteger found = 0;
        stack.assign(1, container->getRoot().get());
        while (!stack.empty())
        {
            const PDFContentNode* node = stack.back();
            stack.pop_back();
            if (++visited > PDFContentGroupsHelper::MAXIMUM_COUNTED_NODES)
            {
                isBounded = false;
                stack.clear();
                break;
            }

            switch (node->getKind())
            {
                case PDFContentNodeKind::FormUse:
                    found += isForm && node->getData().xobject == object ? 1 : 0;
                    break;

                case PDFContentNodeKind::Path:
                case PDFContentNodeKind::TextObject:
                    if (isPattern)
                    {
                        const PDFObject fill = PDFContentPatterns::getPatternOfNode(session, key, node->getId(), false);
                        const PDFObject stroke = PDFContentPatterns::getPatternOfNode(session, key, node->getId(), true);
                        found += (fill.isReference() && fill.getReference() == object) || (stroke.isReference() && stroke.getReference() == object) ? 1 : 0;
                    }
                    break;

                default:
                    for (const PDFContentNodePointer& child : node->getChildren())
                    {
                        stack.push_back(child.get());
                    }
                    break;
            }
        }

        if (found > 0)
        {
            uses.count += found;
            PDFInteger pageIndex = key.kind == PDFContentContainerKey::Kind::Page ? key.pageIndex : -1;
            if (key.kind == PDFContentContainerKey::Kind::Form)
            {
                std::vector<PDFContentNodeId> path;
                session->getFormPath(key, &pageIndex, &path);
            }
            PDFContentGroupsHelper::addPage(&uses.pages, pageIndex);
        }
    }

    // The owners of the document, which are not loaded: one each (a page, which draws the form twice, counts once; an
    // owner, which is no container of the editor, is never loaded)
    bool isEveryOwnerLoaded = true;
    if (owners)
    {
        const auto it = owners->owners.find(object);
        if (it != owners->owners.cend())
        {
            for (const PDFContentSharedOwners::Owner& owner : it->second)
            {
                if (owner.container.isValid() && session->getContainer(owner.container))
                {
                    // Counted above; its pages are those of the document too (a form drawn by more pages)
                    for (const PDFInteger pageIndex : owner.pages)
                    {
                        PDFContentGroupsHelper::addPage(&uses.pages, pageIndex);
                    }
                    continue;
                }

                isEveryOwnerLoaded = false;
                ++uses.count;
                for (const PDFInteger pageIndex : owner.pages)
                {
                    PDFContentGroupsHelper::addPage(&uses.pages, pageIndex);
                }
            }
        }
    }
    std::sort(uses.pages.begin(), uses.pages.end());

    // Exact: every owner is a loaded container. A new object of the session has no owner in the document.
    const bool isNewObject = object.generation == PDFContentEditSession::NEW_OBJECT_GENERATION && !session->getNewObject(object).isNull();
    const bool areOwnersKnown = owners && owners->isComplete && owners->replacedObjectsRevision == session->getReplacedObjectsRevision();
    uses.isExact = isBounded && (isNewObject || (areOwnersKnown && isEveryOwnerLoaded));
    return uses;
}

bool PDFContentTransparencyGroups::isGroup(const PDFContentEditSession* session, const PDFContentContainerKey& container, PDFContentNodeId node)
{
    return !PDFContentGroupsHelper::getGroupDictionary(session, PDFContentGroupsHelper::getFormObject(session, container, node)).isNull();
}

std::optional<PDFContentTransparencyGroup> PDFContentTransparencyGroups::getGroup(const PDFContentEditSession* session, const PDFContentContainerKey& container, PDFContentNodeId node)
{
    const PDFObject dictionary = PDFContentGroupsHelper::getGroupDictionary(session, PDFContentGroupsHelper::getFormObject(session, container, node));
    if (!dictionary.isDictionary())
    {
        return std::nullopt;
    }

    // ISO 32000-2, 11.6.6, the table of the entries of a transparency group attributes dictionary: /I and /K are
    // booleans with the default false; /CS is the blending space
    PDFContentTransparencyGroup group;
    const PDFDictionary* entries = dictionary.getDictionary();
    const PDFObject isolated = session->getObject(entries->get("I"));
    const PDFObject knockout = session->getObject(entries->get("K"));
    group.isIsolated = isolated.isBool() && isolated.getBool();
    group.isKnockout = knockout.isBool() && knockout.getBool();
    if (entries->hasKey("CS"))
    {
        QString errorText;
        const PDFObject& space = entries->get("CS");
        if (space.isName())
        {
            const QByteArray name = space.getString();
            const PDFContentColorFamily family = name == "DeviceGray" ? PDFContentColorFamily::DeviceGray
                                               : name == "DeviceRGB" ? PDFContentColorFamily::DeviceRGB
                                               : name == "DeviceCMYK" ? PDFContentColorFamily::DeviceCMYK
                                                                      : PDFContentColorFamily::Unknown;
            const PDFContentColorSpace device = PDFContentColorSpace::createDevice(family);
            if (device.isValid())
            {
                group.space = device;
            }
        }
        else if (std::optional<PDFContentColorSpace> resolved = PDFContentColorSpaces::resolve(session, space, &errorText))
        {
            group.space = std::move(resolved);
        }
    }
    return group;
}

QRectF PDFContentTransparencyGroups::getGroupBox(const PDFContentEditSession* session, const PDFContentContainerKey& container, const std::vector<PDFContentNodeId>& nodes)
{
    using Helper = PDFContentGroupsHelper;

    const PDFContentContainerPointer content = session ? session->getContainer(container) : PDFContentContainerPointer();
    if (!content || !content->getRoot())
    {
        return QRectF();
    }

    // The union of the boxes as the written content draws them, and the largest margin of a leaf. One walk over the
    // subtrees of the nodes: each node once (a node selected twice or below another selected node too), bounded by
    // MAXIMUM_COUNTED_NODES.
    bool hasBox = false;
    PDFReal left = 0.0;
    PDFReal bottom = 0.0;
    PDFReal right = 0.0;
    PDFReal top = 0.0;
    PDFReal margin = 0.0;

    std::set<PDFContentNodeId> visited;
    std::vector<const PDFContentNode*> stack;
    for (const PDFContentNodeId& id : nodes)
    {
        const PDFContentNodePointer node = content->getNode(id);
        if (!node)
        {
            continue;
        }

        const QRectF box = content->getDrawnBoundingBox(id);
        const bool isBoxValid = std::isfinite(box.left()) && std::isfinite(box.top()) && std::isfinite(box.right()) && std::isfinite(box.bottom());
        if (isBoxValid && (box.width() != 0.0 || box.height() != 0.0))
        {
            const QRectF normalized = box.normalized();
            left = hasBox ? std::min(left, normalized.left()) : normalized.left();
            bottom = hasBox ? std::min(bottom, normalized.top()) : normalized.top();
            right = hasBox ? std::max(right, normalized.right()) : normalized.right();
            top = hasBox ? std::max(top, normalized.bottom()) : normalized.bottom();
            hasBox = true;
        }

        stack.push_back(node.get());
        while (!stack.empty())
        {
            const PDFContentNode* current = stack.back();
            stack.pop_back();
            if (visited.size() >= Helper::MAXIMUM_COUNTED_NODES || !visited.insert(current->getId()).second)
            {
                continue;
            }

            switch (current->getKind())
            {
                case PDFContentNodeKind::Path:
                case PDFContentNodeKind::TextObject:
                    margin = std::max(margin, Helper::getLeafMargin(*content, *current));
                    break;

                default:
                    for (const PDFContentNodePointer& child : current->getChildren())
                    {
                        stack.push_back(child.get());
                    }
                    break;
            }
        }
    }

    if (!hasBox)
    {
        return QRectF();
    }

    left -= margin;
    bottom -= margin;
    right += margin;
    top += margin;

    // A box narrower or lower than 1 unit is grown to 1 unit around its center
    if (right - left < 1.0)
    {
        const PDFReal center = (left + right) / 2.0;
        left = center - 0.5;
        right = center + 0.5;
    }
    if (top - bottom < 1.0)
    {
        const PDFReal center = (bottom + top) / 2.0;
        bottom = center - 0.5;
        top = center + 0.5;
    }

    left = Helper::roundOutward(left, false);
    bottom = Helper::roundOutward(bottom, false);
    right = Helper::roundOutward(right, true);
    top = Helper::roundOutward(top, true);
    return QRectF(QPointF(left, bottom), QPointF(right, top));
}

}   // namespace pdf
