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

#include "pdfcontentcommands_groups.h"

#include "pdfcontentcommandengine.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentfragment.h"
#include "pdfcontentgroups.h"
#include "pdfblendfunction.h"
#include "pdfcatalog.h"
#include "pdfcontentjson.h"
#include "pdfdocument.h"
#include "pdfexception.h"
#include "pdfpage.h"

#include <QJsonArray>
#include <QJsonObject>

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include <utility>

namespace pdf
{

// Edit Content, stage E4: the commands of the patterns, the shadings, the forms and the transparency groups. The
// contract is the head of pdfcontentcommands_groups.h (and of pdfcontentgroups.h, pdfshadingwriter.h).

/// Helpers of the commands of this file (stateless)
class PDFContentGroupCommandsHelper
{
public:
    PDFContentGroupCommandsHelper() = delete;

    using Helper = PDFContentCommandHelper;
    using Work = PDFContentCommandWork;
    using Kind = PDFContentNodeKind;
    using Property = PDFContentStateProperty;
    using State = PDFContentCommandState;

    /// The most resource entries PDFContentPatterns::list looks at (the entries, which are no patterns or name a
    /// pattern again, are looked at too): beyond it the list is truncated
    static constexpr size_t MAXIMUM_EXAMINED_ENTRIES = 65536;

    /// The dictionary of a dictionary or of a stream; nullptr for every other object
    static const PDFDictionary* getDictionary(const PDFObject& object)
    {
        if (object.isStream())
        {
            return object.getStream()->getDictionary();
        }
        return object.isDictionary() ? object.getDictionary() : nullptr;
    }

    /// The value of a key of a dictionary as the session sees it (a reference followed once)
    static PDFObject getValue(const PDFContentEditSession* session, const PDFDictionary* dictionary, const char* key)
    {
        return session->getObject(dictionary->get(key));
    }

    /// The device space of a name of PDFContentColorValue::deviceSpace; a space, which is not valid, for another name
    static PDFContentColorSpace getDeviceSpace(const QByteArray& name)
    {
        if (name == "DeviceGray")
        {
            return PDFContentColorSpace::createDevice(PDFContentColorFamily::DeviceGray);
        }
        if (name == "DeviceRGB")
        {
            return PDFContentColorSpace::createDevice(PDFContentColorFamily::DeviceRGB);
        }
        if (name == "DeviceCMYK")
        {
            return PDFContentColorSpace::createDevice(PDFContentColorFamily::DeviceCMYK);
        }
        return PDFContentColorSpace();
    }

    /// Black in DeviceGray: the base color of an uncolored pattern for a paint without a plain color (contract 11)
    static PDFContentColor getDefaultBase()
    {
        return PDFContentColor::createInitial(PDFContentColorSpace::createDevice(PDFContentColorFamily::DeviceGray));
    }

    /// The node, whose state is the state of the paint of a leaf: a path itself; of a text its first show (the color
    /// operators stand inside of BT ... ET)
    static PDFContentNodePointer getPaintStateNode(const PDFContentNodePointer& node)
    {
        if (node && node->getKind() == Kind::TextObject)
        {
            for (const PDFContentNodePointer& item : Helper::getSubtree(node))
            {
                if (item->getKind() == Kind::TextShow)
                {
                    return item;
                }
            }
        }
        return node;
    }

    /// The fill or the stroke color a leaf has now, as a value of an override: of its own override, else of the state
    /// of its place.
    /// \param isInheritedUnknown A property, which a form or a pattern cell inherits, is not known (the state of the
    ///        container is the one of its first use)
    /// \returns false, when the color cannot be read
    static bool getCurrentPaint(const PDFContentNodePointer& node, const PDFContentOperationList& operations, bool isStroking, bool isInheritedUnknown, PDFContentStateValue* value)
    {
        const Property property = isStroking ? Property::StrokeColor : Property::FillColor;

        if (const PDFContentStateOverride* override = node->getOverride())
        {
            auto it = override->properties.find(property);
            if (it != override->properties.cend() && it->second.kind == PDFContentStateValue::Kind::Color)
            {
                *value = it->second;
                return true;
            }
        }

        const PDFContentNodePointer source = getPaintStateNode(node);
        const State state{ source->getState(), source->getSymbolicState() };
        if (!state.isValid() || (isInheritedUnknown && state.symbolic->isInherited(property)))
        {
            return false;
        }

        QString ignoredText;
        return Helper::makeColorValue(isStroking, state, operations, value, &ignoredText);
    }

    /// The plain color of a value of an override; no value for a pattern and for a color, whose space cannot be read
    static std::optional<PDFContentColor> getPlainColor(const PDFContentEditSession* session, const PDFContentColorValue& value)
    {
        if (value.isPattern())
        {
            return std::nullopt;
        }

        if (!value.deviceSpace.isEmpty())
        {
            PDFContentColor color;
            color.space = getDeviceSpace(value.deviceSpace);
            color.components = value.components;
            return color.isValid() ? std::optional<PDFContentColor>(std::move(color)) : std::nullopt;
        }

        QString ignoredText;
        std::optional<PDFContentColor> color = PDFContentColorSpaces::fromValue(session, value, &ignoredText);
        if (!color || !color->isValid() || color->space.family == PDFContentColorFamily::Pattern)
        {
            return std::nullopt;
        }
        return color;
    }

    /// The value of the paint of a pattern (contract 11, "Written"): a colored tiling pattern and a shading pattern
    /// have no color space object and no components; an uncolored tiling pattern has the direct array [/Pattern
    /// <base>] and the components of the base color
    static PDFContentStateValue createPatternValue(PDFObjectReference pattern, const PDFContentColor* base)
    {
        PDFContentStateValue value;
        value.kind = PDFContentStateValue::Kind::Color;
        value.color.patternObject = PDFObject::createReference(pattern);

        if (base)
        {
            PDFArrayBuilder space;
            space.appendItem(PDFObject::createName("Pattern"));
            space.appendItem(base->space.isDevice() ? PDFObject::createName(base->space.deviceSpace) : base->space.object);
            value.color.colorSpaceObject = PDFObject::createArray(std::move(space));
            value.color.components = base->components;
        }

        return value;
    }

    /// A leaf has the paint of \p value already: the same pattern, and - for an uncolored one, whose base color the
    /// caller gives - the same base (without a base of the caller the pattern keeps the base it has)
    static bool isSamePaint(const PDFContentStateValue& current, const PDFContentStateValue& value, bool isBaseCompared)
    {
        if (current.kind != PDFContentStateValue::Kind::Color || !current.color.isPattern() || !(current.color.patternObject == value.color.patternObject))
        {
            return false;
        }

        // A colored pattern: the space is /Pattern, whichever way the content names it
        return !isBaseCompared || PDFContentStateValue::isEqual(current, value);
    }

    /// The pattern paints the container \p target: the target is its own cell, or a form or a cell its cell paints
    /// through other forms and patterns (contract 11: "A pattern cannot be used inside of its own cell."). The walk of
    /// PDFContentCommandHelper::isPaintingContainer from one pattern: one visited set for the whole walk, the depth
    /// limit of the session, the limit of the walked objects of the helper; what the walk cannot finish is taken for
    /// a loop.
    /// \param source The container of the node (a form or a cell without /Resources of its own takes those of the
    ///        content, which draws it)
    static bool isPatternPaintingContainer(const PDFContentEditSession* session, PDFObjectReference pattern, const PDFContentContainer& source, const PDFContentContainerKey& target)
    {
        const PDFDocument* document = session->getDocument();
        if (!document || !target.isValid() || target.kind == PDFContentContainerKey::Kind::Page)
        {
            return false;
        }

        std::set<PDFObjectReference> visited = { pattern };
        std::vector<std::pair<PDFObjectReference, int>> stack = { std::make_pair(pattern, 1) };

        while (!stack.empty())
        {
            const std::pair<PDFObjectReference, int> current = stack.back();
            stack.pop_back();

            if (current.first == target.reference)
            {
                return true;
            }

            std::vector<PDFObjectReference> next;
            PDFContentContainerPointer container = session->getContainer(PDFContentContainerKey::createForm(current.first));
            if (!container)
            {
                container = session->getContainer(PDFContentContainerKey::createPatternCell(current.first));
            }

            if (container && container->getRoot())
            {
                Helper::addPaintedObjects(*container, container->getRoot(), &next);
            }
            else
            {
                const PDFObject object = session->getObjectByReference(current.first);
                const PDFDictionary* dictionary = object.isStream() ? object.getStream()->getDictionary() : nullptr;
                if (!dictionary)
                {
                    // A shading pattern, an image, or nothing a reader paints as a content
                    continue;
                }

                const PDFObject subtype = getValue(session, dictionary, "Subtype");
                const PDFObject patternType = getValue(session, dictionary, "PatternType");
                const bool isForm = subtype.isName() && subtype.getString() == "Form";
                const bool isTilingPattern = patternType.isInt() && patternType.getInteger() == 1;
                if (!isForm && !isTilingPattern)
                {
                    continue;
                }

                if (dictionary->hasKey("Resources"))
                {
                    Helper::addResourceObjects(document, dictionary->get("Resources"), &next);
                }
                else
                {
                    for (const PDFContentResourceCategory category : { PDFContentResourceCategory::XObject, PDFContentResourceCategory::Pattern })
                    {
                        for (const PDFContentResources::Entry& entry : source.getResources().getEntries(category))
                        {
                            if (entry.object.isReference())
                            {
                                next.push_back(entry.object.getReference());
                            }
                        }
                    }
                }
            }

            for (const PDFObjectReference& reference : next)
            {
                if (reference == target.reference)
                {
                    return true;
                }

                if (!visited.insert(reference).second)
                {
                    continue;
                }

                if (current.second >= PDFContentEditSession::MAXIMUM_CONTAINER_NESTING || visited.size() > Helper::MAXIMUM_WALKED_FORMS)
                {
                    // Deeper or larger than the walk goes: not known, so not allowed
                    return true;
                }

                stack.emplace_back(reference, current.second + 1);
            }
        }

        return false;
    }

    /// The Path and TextObject leaves below a node, through groups and marked contents (as
    /// PDFContentCommandWork::setProperties gives the appearance to the leaves; the same depth limit)
    static void addPaintLeaves(const PDFContentNodePointer& node, int depth, std::vector<PDFContentNodeId>* leaves)
    {
        if (!node)
        {
            return;
        }

        const Kind kind = node->getKind();
        if (kind == Kind::Path || kind == Kind::TextObject)
        {
            leaves->push_back(node->getId());
            return;
        }

        if ((kind != Kind::Group && kind != Kind::MarkedContent) || depth > PDFContentContainer::MAXIMUM_DEPTH + 2)
        {
            return;
        }

        for (const PDFContentNodePointer& child : node->getChildren())
        {
            addPaintLeaves(child, depth + 1, leaves);
        }
    }

    /// The name of an object in the resources of a container as they were read from the document ("/<name>" of a
    /// script: never a name the editor allocated); empty, when no original entry has the object
    static QByteArray getOriginalName(const PDFContentContainer& container, PDFContentResourceCategory category, const PDFObject& object)
    {
        for (const PDFContentResources::Entry& entry : container.getResources().getEntries(category))
        {
            if (entry.isOriginal && entry.object == object)
            {
                return entry.name;
            }
        }
        return QByteArray();
    }

    /// How a script names an object of the resources: "/<name>" of the original resources of \p first, else of the
    /// first loaded container, which has it (\p of gets the root of that container).
    /// \returns an empty name, when no loaded container names the object in its original resources
    static QByteArray getScriptName(const PDFContentEditSession* session, PDFContentResourceCategory category, const PDFObject& object, const PDFContentContainerKey& first, PDFContentNodeReference* of)
    {
        *of = PDFContentNodeReference();

        const PDFContentContainerPointer firstContainer = session->getContainer(first);
        if (firstContainer)
        {
            const QByteArray name = getOriginalName(*firstContainer, category, object);
            if (!name.isEmpty())
            {
                return name;
            }
        }

        for (const PDFContentContainerKey& key : session->getContainerKeys())
        {
            const PDFContentContainerPointer container = session->getContainer(key);
            if (!container || !container->getRoot())
            {
                continue;
            }

            const QByteArray name = getOriginalName(*container, category, object);
            if (!name.isEmpty())
            {
                *of = PDFContentNodeReference{ key, container->getRoot()->getId() };
                return name;
            }
        }

        return QByteArray();
    }

    /// The object of "/<name>" of a script in the original resources of a container; a null object, when there is none
    static PDFObject getScriptObject(const PDFContentEditSession* session, PDFContentResourceCategory category, const QString& text, const PDFContentContainerKey& key)
    {
        const PDFContentContainerPointer container = session ? session->getContainer(key) : nullptr;
        if (!container || !text.startsWith(QLatin1Char('/')))
        {
            return PDFObject();
        }

        const QByteArray name = text.mid(1).toLatin1();
        for (const PDFContentResources::Entry& entry : container->getResources().getEntries(category))
        {
            if (entry.isOriginal && entry.name == name)
            {
                return entry.object;
            }
        }
        return PDFObject();
    }

    // ---- shadings ----

    /// The most new shadings one command creates (one new pattern object per painted leaf of the named objects)
    static constexpr int MAXIMUM_NEW_SHADINGS = 4096;

    /// The tolerance, within which two stops are the same (contract 10: "Refused as unchanged")
    static constexpr PDFReal STOP_TOLERANCE = 1e-9;

    static constexpr const char* KEY_SPACE_OF = "spaceOf";
    static constexpr const char* SHADING_AXIAL = "axial";
    static constexpr const char* SHADING_RADIAL = "radial";

    /// Two checked models write the same shading: the same type, coordinates, extensions and space, and the same
    /// stops within the tolerance (an exponent nothing uses is not compared)
    static bool isSameShading(const PDFContentShadingModel& left, const PDFContentShadingModel& right)
    {
        if (left.shadingType != right.shadingType || left.start != right.start || left.end != right.end || left.isExtendedBefore != right.isExtendedBefore ||
            left.isExtendedAfter != right.isExtendedAfter || left.stops.size() != right.stops.size() || !left.space.isEqual(right.space))
        {
            return false;
        }

        if (left.isRadial() && (left.startRadius != right.startRadius || left.endRadius != right.endRadius))
        {
            return false;
        }

        for (size_t i = 0; i < left.stops.size(); ++i)
        {
            const PDFContentShadingStop& first = left.stops[i];
            const PDFContentShadingStop& second = right.stops[i];
            if (std::abs(first.offset - second.offset) > STOP_TOLERANCE || first.color.size() != second.color.size())
            {
                return false;
            }

            for (size_t j = 0; j < first.color.size(); ++j)
            {
                if (std::abs(first.color[j] - second.color[j]) > STOP_TOLERANCE)
                {
                    return false;
                }
            }

            const bool isExponentUsed = i + 1 < left.stops.size() && first.offset != left.stops[i + 1].offset;
            if (isExponentUsed && std::abs(first.exponent - second.exponent) > STOP_TOLERANCE)
            {
                return false;
            }
        }

        return true;
    }

    /// The matrix of a pattern dictionary as the session sees it: the identity without /Matrix
    /// \returns false for a /Matrix, which is no array of six finite numbers
    static bool readPatternMatrix(const PDFContentEditSession* session, const PDFDictionary* dictionary, QTransform* matrix)
    {
        *matrix = QTransform();
        if (!dictionary->hasKey("Matrix"))
        {
            return true;
        }

        const PDFObject array = session->getObject(dictionary->get("Matrix"));
        if (!array.isArray() || array.getArray()->getCount() != 6)
        {
            return false;
        }

        PDFReal numbers[6] = { };
        for (size_t i = 0; i < 6; ++i)
        {
            const PDFObject number = session->getObject(array.getArray()->getItem(i));
            if (!number.isInt() && !number.isReal())
            {
                return false;
            }
            numbers[i] = number.isInt() ? PDFReal(number.getInteger()) : number.getReal();
        }

        *matrix = QTransform(numbers[0], numbers[1], numbers[2], numbers[3], numbers[4], numbers[5]);
        return PDFGeometryUtils::isFiniteAffineMatrix(*matrix);
    }

    /// The shading of a node as the session sees it: of a Shading node the object of its name in the /Shading
    /// resources, of a path or a text the /Shading of the shading pattern of its paint. A null object for a node
    /// without a shading.
    /// \param pattern Gets the dictionary of the shading pattern (a null object for a Shading node)
    static PDFObject getShadingOfNode(const PDFContentEditSession* session, const PDFContentResources& resources, const PDFContentNodeReference& reference, const PDFContentNode& node, bool isStroking, PDFObject* pattern)
    {
        *pattern = PDFObject();

        if (node.getKind() == Kind::Shading)
        {
            return resources.getObject(PDFContentResourceCategory::Shading, node.getData().resourceName);
        }

        if (node.getKind() != Kind::Path && node.getKind() != Kind::TextObject)
        {
            return PDFObject();
        }

        const PDFObject patternObject = PDFContentPatterns::getPatternOfNode(session, reference.container, reference.node, isStroking);
        const PDFObject patternValue = patternObject.isNull() ? PDFObject() : session->getObject(patternObject);
        const PDFDictionary* dictionary = getDictionary(patternValue);
        const PDFObject patternType = dictionary ? getValue(session, dictionary, "PatternType") : PDFObject();
        if (!patternType.isInt() || patternType.getInteger() != 2 || !dictionary->hasKey("Shading"))
        {
            return PDFObject();
        }

        *pattern = patternValue;
        return dictionary->get("Shading");
    }
};

// ------------------------------------------------------------------------------------------------- the patterns

std::vector<PDFContentPatternInfo> PDFContentPatterns::list(const PDFContentEditSession* session, bool* isTruncated)
{
    using GroupHelper = PDFContentGroupCommandsHelper;

    std::vector<PDFContentPatternInfo> result;
    bool isBoundReached = false;

    if (session)
    {
        std::set<PDFObjectReference> listed;
        size_t examinedCount = 0;

        for (const PDFContentContainerKey& key : session->getContainerKeys())
        {
            const PDFContentContainerPointer container = session->getContainer(key);
            if (!container || isBoundReached)
            {
                continue;
            }

            // The entries of one container in the order of their names (the plain order of the bytes: a test and
            // a script see one order)
            std::vector<const PDFContentResources::Entry*> entries;
            for (const PDFContentResources::Entry& entry : container->getResources().getEntries(PDFContentResourceCategory::Pattern))
            {
                if (++examinedCount > GroupHelper::MAXIMUM_EXAMINED_ENTRIES)
                {
                    isBoundReached = true;
                    break;
                }
                entries.push_back(&entry);
            }
            std::stable_sort(entries.begin(), entries.end(), [](const PDFContentResources::Entry* left, const PDFContentResources::Entry* right) { return left->name < right->name; });

            for (const PDFContentResources::Entry* entry : entries)
            {
                if (entry->object.isReference())
                {
                    if (listed.count(entry->object.getReference()))
                    {
                        continue;
                    }
                }
                else if (std::any_of(result.cbegin(), result.cend(), [entry](const PDFContentPatternInfo& info) { return info.object == entry->object; }))
                {
                    // A direct pattern dictionary written twice (at most MAXIMUM_LISTED_PATTERNS comparisons)
                    continue;
                }

                std::optional<PDFContentPatternInfo> info = describe(session, entry->object);
                if (!info)
                {
                    continue;
                }

                if (result.size() >= MAXIMUM_LISTED_PATTERNS)
                {
                    isBoundReached = true;
                    break;
                }

                if (entry->object.isReference())
                {
                    listed.insert(entry->object.getReference());
                }

                info->container = key;
                info->resourceName = entry->name;
                result.push_back(std::move(*info));
            }
        }
    }

    if (isTruncated)
    {
        *isTruncated = isBoundReached;
    }
    return result;
}

std::optional<PDFContentPatternInfo> PDFContentPatterns::describe(const PDFContentEditSession* session, const PDFObject& pattern)
{
    using GroupHelper = PDFContentGroupCommandsHelper;

    if (!session)
    {
        return std::nullopt;
    }

    const PDFObject object = session->getObject(pattern);
    const PDFDictionary* dictionary = GroupHelper::getDictionary(object);
    if (!dictionary)
    {
        return std::nullopt;
    }

    // ISO 32000-2, 8.7.3.1 (a tiling pattern is a content stream with /PatternType 1 and /PaintType 1 or 2) and
    // 8.7.4.3 (a shading pattern is a dictionary with /PatternType 2 and /Shading)
    const PDFObject patternType = GroupHelper::getValue(session, dictionary, "PatternType");
    if (!patternType.isInt())
    {
        return std::nullopt;
    }

    PDFContentPatternInfo info;
    info.object = pattern;

    switch (patternType.getInteger())
    {
        case 1:
        {
            const PDFObject paintType = GroupHelper::getValue(session, dictionary, "PaintType");
            if (!object.isStream() || !paintType.isInt() || (paintType.getInteger() != 1 && paintType.getInteger() != 2))
            {
                return std::nullopt;
            }
            info.kind = paintType.getInteger() == 1 ? PDFContentPatternInfo::Kind::ColoredTiling : PDFContentPatternInfo::Kind::UncoloredTiling;
            break;
        }

        case 2:
        {
            const PDFDictionary* shading = GroupHelper::getDictionary(GroupHelper::getValue(session, dictionary, "Shading"));
            const PDFObject shadingType = shading ? GroupHelper::getValue(session, shading, "ShadingType") : PDFObject();
            if (!shadingType.isInt() || shadingType.getInteger() < 1 || shadingType.getInteger() > 7)
            {
                return std::nullopt;
            }
            info.kind = PDFContentPatternInfo::Kind::Shading;
            info.shadingType = int(shadingType.getInteger());
            break;
        }

        default:
            return std::nullopt;
    }

    return info;
}

PDFObject PDFContentPatterns::getPatternOfNode(const PDFContentEditSession* session, const PDFContentContainerKey& container, PDFContentNodeId node, bool isStroking)
{
    using GroupHelper = PDFContentGroupCommandsHelper;

    const PDFContentContainerPointer source = session ? session->getContainer(container) : nullptr;
    const PDFContentNodePointer leaf = source ? source->getNode(node) : nullptr;
    if (!leaf || (leaf->getKind() != PDFContentNodeKind::Path && leaf->getKind() != PDFContentNodeKind::TextObject))
    {
        return PDFObject();
    }

    // The override, with which the content draws the node (the wraps of its ancestors included), wins over the content
    const PDFContentStateProperty property = isStroking ? PDFContentStateProperty::StrokeColor : PDFContentStateProperty::FillColor;
    const std::optional<PDFContentStateOverride> override = source->getEffectiveOverride(node);
    if (override)
    {
        auto it = override->properties.find(property);
        if (it != override->properties.cend())
        {
            return it->second.color.patternObject;
        }
    }

    const PDFContentNodePointer stateNode = GroupHelper::getPaintStateNode(leaf);
    return stateNode->getSymbolicState() ? stateNode->getSymbolicState()->getSource(property).patternObject : PDFObject();
}

// ------------------------------------------------------------------------------------------------- SetPatternFill

/// SetPatternFill with an existing pattern, JSON "set_pattern_fill" (contract 11)
class PDFContentSetPatternFillCommand : public PDFContentModelCommand
{
public:
    using GroupHelper = PDFContentGroupCommandsHelper;

    explicit PDFContentSetPatternFillCommand(std::vector<PDFContentNodeReference> nodes, bool isStroking, PDFObjectReference pattern, std::optional<PDFContentColor> base) :
        m_nodes(std::move(nodes)),
        m_pattern(pattern),
        m_base(std::move(base)),
        m_isStroking(isStroking)
    {
        if (!m_nodes.empty())
        {
            setPlace(nullptr, m_nodes.front().container);
        }
    }

    virtual QString getText() const override
    {
        return m_isStroking ? PDFContentGroupCommands::tr("Set Pattern Stroke") : PDFContentGroupCommands::tr("Set Pattern Fill");
    }

    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_SET_PATTERN_FILL; }

    virtual QJsonObject toJson() const override
    {
        using Keys = PDFContentGroupCommands;

        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        object.insert(QLatin1String(PDFContentCommandJson::KEY_IDS), writeIds(m_nodes));
        object.insert(QLatin1String(Keys::KEY_STROKE), m_isStroking);

        // The names of the script were found, when the command was computed (a command, which was never applied, has
        // none: a reader refuses the null)
        object.insert(QLatin1String(Keys::KEY_PATTERN), m_scriptPattern.isEmpty() ? QJsonValue() : QJsonValue(QLatin1Char('/') + QString::fromLatin1(m_scriptPattern)));
        if (m_scriptPatternOf.isValid())
        {
            object.insert(QLatin1String(Keys::KEY_PATTERN_OF), writeId(m_scriptPatternOf));
        }

        if (m_base)
        {
            // A color with its space as every command writes it (PDFContentJson)
            PDFContentJson::ColorSpaceName name = m_scriptBase;
            if (m_base->space.isDevice())
            {
                name.space = QString::fromLatin1(m_base->space.deviceSpace);
                name.spaceOf = PDFContentNodeReference();
            }
            object.insert(QLatin1String(Keys::KEY_BASE), PDFContentJson::writeSpaceColor(name, name.spaceOf.isValid() ? writeId(name.spaceOf) : QString(), m_base->components));
        }

        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Json = PDFContentCommandJson;
        using Keys = PDFContentGroupCommands;

        bool result = Json::checkKeys(object, { PDFContentJson::KEY_ID, Json::KEY_IDS, Keys::KEY_STROKE, Keys::KEY_PATTERN, Keys::KEY_PATTERN_OF, Keys::KEY_NEW, Keys::KEY_BASE }, path, errors);

        std::vector<PDFContentNodeReference> nodes;
        result = Json::readNodes(object, session, path, errors, &nodes) && result;

        bool isStroking = false;
        if (object.contains(QLatin1String(Keys::KEY_STROKE)))
        {
            const QJsonValue value = object.value(QLatin1String(Keys::KEY_STROKE));
            if (value.isBool())
            {
                isStroking = value.toBool();
            }
            else
            {
                Json::addError(errors, path, Keys::KEY_STROKE, PDFTranslationContext::tr("true or false is expected."));
                result = false;
            }
        }

        const bool hasPattern = object.contains(QLatin1String(Keys::KEY_PATTERN));
        const bool hasNew = object.contains(QLatin1String(Keys::KEY_NEW));
        if (hasPattern == hasNew)
        {
            Json::addError(errors, path, nullptr, Keys::tr("The operation needs exactly one of 'pattern' and 'new'."));
            return nullptr;
        }

        if (hasNew)
        {
            const QString kind = object.value(QLatin1String(Keys::KEY_NEW)).toString();
            if (kind != QLatin1String(NEW_AXIAL) && kind != QLatin1String(NEW_RADIAL))
            {
                Json::addError(errors, path, Keys::KEY_NEW, Keys::tr("One of 'axial' and 'radial' is expected."));
                return nullptr;
            }
            if (object.contains(QLatin1String(Keys::KEY_PATTERN_OF)) || object.contains(QLatin1String(Keys::KEY_BASE)))
            {
                Json::addError(errors, path, Keys::KEY_NEW, Keys::tr("A new shading takes neither 'patternOf' nor 'base'."));
                return nullptr;
            }
            if (!result)
            {
                return nullptr;
            }

            PDFContentCommandPointer command = Keys::createSetNewShadingFill(std::move(nodes), isStroking, kind == QLatin1String(NEW_AXIAL) ? Keys::NewShading::Axial : Keys::NewShading::Radial);
            if (!command)
            {
                Json::addError(errors, path, Keys::KEY_NEW, Keys::tr("The shading cannot be created."));
            }
            return command;
        }

        // The container, whose original resources name the pattern: of "patternOf", else of the first node
        PDFContentContainerKey patternContainer = nodes.empty() ? PDFContentContainerKey() : nodes.front().container;
        if (object.contains(QLatin1String(Keys::KEY_PATTERN_OF)))
        {
            PDFContentNodeReference of;
            if (Json::readNode(object.value(QLatin1String(Keys::KEY_PATTERN_OF)), session, path, Keys::KEY_PATTERN_OF, errors, &of))
            {
                patternContainer = of.container;
            }
            else
            {
                result = false;
            }
        }

        PDFObjectReference pattern;
        const QJsonValue patternValue = object.value(QLatin1String(Keys::KEY_PATTERN));
        const PDFObject patternObject = patternValue.isString() ? GroupHelper::getScriptObject(session, PDFContentResourceCategory::Pattern, patternValue.toString(), patternContainer) : PDFObject();
        if (patternObject.isReference())
        {
            pattern = patternObject.getReference();
        }
        else
        {
            Json::addError(errors, path, Keys::KEY_PATTERN, Keys::tr("A pattern of the resources of the content is expected ('/' and its name)."));
            result = false;
        }

        std::optional<PDFContentColor> base;
        if (object.contains(QLatin1String(Keys::KEY_BASE)))
        {
            // The base color: a color with its space, read by the one reader of PDFContentJson (as "fill" of set_color)
            base = PDFContentJson::readSpaceColor(object.value(QLatin1String(Keys::KEY_BASE)), session, nodes.empty() ? PDFContentContainerKey() : nodes.front().container, path, Keys::KEY_BASE, errors);
            result = result && base.has_value();
        }

        return result ? Keys::createSetPatternFill(std::move(nodes), isStroking, pattern, std::move(base)) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        if (!checkNodes(m_nodes, PDFTranslationContext::tr("There is no object to change."), errorText))
        {
            return false;
        }

        PDFContentEditSession* session = work.getSession();
        const std::optional<PDFContentPatternInfo> info = m_pattern.isValid() ? PDFContentPatterns::describe(session, PDFObject::createReference(m_pattern)) : std::nullopt;
        if (!info)
        {
            *errorText = PDFContentGroupCommands::tr("The object is not a pattern.");
            return false;
        }

        // The base color of an uncolored pattern, when the caller gives it (for a colored pattern it is ignored)
        const bool isUncolored = info->kind == PDFContentPatternInfo::Kind::UncoloredTiling;
        std::optional<PDFContentColor> givenBase;
        if (isUncolored && m_base)
        {
            givenBase = m_base;
            if (givenBase->space.family == PDFContentColorFamily::Pattern)
            {
                *errorText = PDFContentColorSpaces::tr("A pattern is not a color of this command.");
                return false;
            }
            if (!PDFContentColorSpaces::check(&*givenBase, errorText))
            {
                return false;
            }
        }

        std::vector<std::pair<Work::Container*, size_t>> changed;
        if (!collectMovedNodes(work, m_nodes, PDFTranslationContext::tr("A part of a text cannot be restyled yet."), false, &changed, errorText))
        {
            return false;
        }

        // The containers: no pattern inside of an uncolored cell (ISO 32000-2, 8.7.3.3), no pattern inside of its own
        // cell
        std::set<Work::Container*> checkedContainers;
        for (const auto& item : changed)
        {
            Work::Container* container = item.first;
            if (!checkedContainers.insert(container).second)
            {
                continue;
            }

            if (container->source->isColorIgnored())
            {
                *errorText = PDFContentGroupCommands::tr("A pattern cannot be used inside of the cell of an uncolored pattern.");
                return false;
            }

            if (info->kind != PDFContentPatternInfo::Kind::Shading && GroupHelper::isPatternPaintingContainer(session, m_pattern, *container->source, container->key))
            {
                *errorText = PDFContentGroupCommands::tr("A pattern cannot be used inside of its own cell.");
                return false;
            }
        }

        size_t count = 0;
        for (const auto& item : changed)
        {
            Work::Container* container = item.first;
            const PDFContentNodeId namedId = m_nodes[item.second].node;

            // The leaves first, then the changes (a change makes new nodes on the way to the root)
            std::vector<PDFContentNodeId> leaves;
            GroupHelper::addPaintLeaves(container->editor->getNode(namedId), 0, &leaves);

            for (const PDFContentNodeId leafId : leaves)
            {
                const PDFContentNodePointer leaf = container->editor->getNode(leafId);
                if (!leaf)
                {
                    continue;
                }

                const bool isNamed = leafId == namedId;
                const PDFContentNode::Data& data = leaf->getData();
                if (data.kind == Kind::Path && data.paint.isClippingPath() && !isNamed)
                {
                    // A clipping path of a group paints nothing: it is left alone (as the appearance leaves it)
                    continue;
                }

                PDFContentStateValue current;
                const bool hasCurrent = GroupHelper::getCurrentPaint(leaf, container->editor->getOperations(), m_isStroking, container->isForm, &current);

                // An uncolored pattern takes the base color of the caller, else the plain color the paint has now, else
                // black in DeviceGray
                std::optional<PDFContentColor> base;
                if (isUncolored)
                {
                    base = givenBase;
                    if (!base && hasCurrent)
                    {
                        base = GroupHelper::getPlainColor(session, current.color);
                    }
                    if (!base)
                    {
                        base = GroupHelper::getDefaultBase();
                    }
                }

                const PDFContentStateValue value = GroupHelper::createPatternValue(m_pattern, base ? &*base : nullptr);

                // A fill pattern for a path, which is not filled, switches the fill on: the choice must show
                PDFContentPaintSwitches switches;
                if (!m_isStroking && data.kind == Kind::Path && !data.paint.fill)
                {
                    switches.fill = true;
                }

                if (switches.isEmpty() && hasCurrent && GroupHelper::isSamePaint(current, value, isUncolored && givenBase.has_value()))
                {
                    // The leaf has the pattern already: nothing is touched
                    ++count;
                    continue;
                }

                std::map<Property, PDFContentStateValue> properties;
                properties[m_isStroking ? Property::StrokeColor : Property::FillColor] = value;
                if (!work.setProperties(container, leafId, properties, switches, true, isNamed, 0, &count, errorText))
                {
                    return false;
                }
            }
        }

        if (count == 0)
        {
            // No path and no text among the objects: nothing takes a pattern
            *errorText = PDFTranslationContext::tr("The objects hold nothing, which this change could change.");
            setRefusedAsUnchanged(true);
            return false;
        }

        // The names of a script (toJson has no session)
        const PDFContentContainerKey first = m_nodes.front().container;
        m_scriptPattern = GroupHelper::getScriptName(session, PDFContentResourceCategory::Pattern, PDFObject::createReference(m_pattern), first, &m_scriptPatternOf);
        if (m_scriptPatternOf.isValid())
        {
            setPlace(session, m_scriptPatternOf.container);
        }
        if (m_base && !m_base->space.isDevice())
        {
            m_scriptBase = PDFContentJson::getColorSpaceName(session, m_base->space, first);
            if (m_scriptBase.spaceOf.isValid())
            {
                setPlace(session, m_scriptBase.spaceOf.container);
            }
        }

        return true;
    }

private:
    static constexpr const char* NEW_AXIAL = "axial";
    static constexpr const char* NEW_RADIAL = "radial";

    std::vector<PDFContentNodeReference> m_nodes;
    PDFObjectReference m_pattern;
    std::optional<PDFContentColor> m_base;
    bool m_isStroking = false;

    QByteArray m_scriptPattern;                     ///< The name of the pattern for a script (compute)
    PDFContentNodeReference m_scriptPatternOf;      ///< The container, whose resources have that name, when it is not the one of the first node
    PDFContentJson::ColorSpaceName m_scriptBase;    ///< The name of the space of the base color for a script (compute; PDFContentJson::getColorSpaceName)

    static const bool s_isRegistered;
};

/// What the commands of a form share (static functions only)
class PDFContentFormCommandsHelper
{
public:
    PDFContentFormCommandsHelper() = delete;

    /// The most nodes of a form, whose tagged content is written anew for a unique copy
    static constexpr size_t MAXIMUM_COPIED_NODES = 1000000;

    /// The stream of the form of a use as the session sees it and its dictionary; nullptr for a node, which is no use
    /// of a form XObject with an object of its own
    static const PDFDictionary* getForm(const PDFContentCommandWork& work, const PDFContentNodePointer& node, PDFObject* form)
    {
        if (!node || node->getKind() != PDFContentNodeKind::FormUse || !node->getData().xobject.isValid())
        {
            return nullptr;
        }

        *form = work.getObject(PDFObject::createReference(node->getData().xobject));
        if (!form->isStream())
        {
            return nullptr;
        }

        const PDFDictionary* dictionary = form->getStream()->getDictionary();
        const PDFObject& subtype = dictionary->get("Subtype");
        return subtype.isName() && subtype.getString() == "Form" ? dictionary : nullptr;
    }

    /// The content of a form with tagged sequences for its unique copy (contract 8, "No MCID in the copy"): the
    /// bytes of the operations as they are, but every BDC of a sequence of the structure without its /MCID - "/P <<
    /// /MCID 3 >> BDC" is "/P BMC", a property list with other keys keeps them as a direct dictionary.
    /// \returns false, when the content cannot be read whole (an Opaque node, a property list, which cannot be
    ///          written inline, too many nodes)
    static bool getUntaggedContent(const PDFContentContainer& container, QByteArray* content)
    {
        // The BDC operations to change, by their index (a walk over the tree: each node once)
        std::map<size_t, QByteArray> changed;
        std::vector<const PDFContentNode*> stack{ container.getRoot().get() };
        size_t visited = 0;
        while (!stack.empty())
        {
            const PDFContentNode* node = stack.back();
            stack.pop_back();
            if (++visited > MAXIMUM_COPIED_NODES || node->getKind() == PDFContentNodeKind::Opaque)
            {
                return false;
            }

            const PDFContentNode::Data& data = node->getData();
            if (node->getKind() == PDFContentNodeKind::MarkedContent && data.mcid.has_value())
            {
                if (data.prefix.count != 1 || !data.properties.isDictionary())
                {
                    return false;
                }

                PDFDictionaryBuilder properties(*data.properties.getDictionary());
                properties.removeEntry("MCID");

                QByteArray text = PDFContentStreamText::formatName(data.tag);
                if (properties.getCount() == 0)
                {
                    text += " BMC";
                }
                else
                {
                    text += ' ';
                    if (!PDFContentCommandHelper::writeObject(PDFObject::createDictionary(std::move(properties)), 0, &text))
                    {
                        return false;
                    }
                    text += " BDC";
                }
                changed[data.prefix.first] = std::move(text);
            }

            for (const PDFContentNodePointer& child : node->getChildren())
            {
                stack.push_back(child.get());
            }
        }

        // The original operations by their bytes (their white space is a part of them); a changed one on a line of
        // its own
        const PDFContentOperationList& operations = container.getOperations();
        content->clear();
        for (size_t index = 0; index < operations.getOriginalCount(); ++index)
        {
            const auto it = changed.find(index);
            if (it != changed.cend())
            {
                content->append('\n');
                content->append(it->second);
                content->append('\n');
            }
            else
            {
                content->append(operations.getOperation(index).getRawBytes());
            }
        }
        content->append(operations.getTail());
        return true;
    }

    // ---- a transparency group (contract 9) ----

    /// The most entries of dictionaries one search for a soft mask looks at; beyond it the answer is "it may be one"
    static constexpr size_t MAXIMUM_MASK_ENTRIES = 16000000;

    /// The direct dictionaries below an indirect object the search for a soft mask enters (a page - /Resources -
    /// /ExtGState - a state - /SMask is four)
    static constexpr int MAXIMUM_MASK_DEPTH = 6;

    /// An ICCBased space is a blending space only with a profile of gray, RGB or CMYK data: ISO 32000-2, 11.3.4 and
    /// 11.6.6 exclude the "lightness-chromaticity ICCBased colour spaces" (L*a*b*, L*u*v*, HSV and the like). The
    /// signature of the data color space is the bytes 16 - 19 of the header of the profile (ICC.1, 7.2.6). A profile,
    /// which cannot be read, is no blending space. Every other family: true (PDFContentColorSpace::isBlendSpace
    /// decides them).
    static bool isBlendProfile(const PDFContentCommandWork& work, const PDFDocument* document, const PDFContentColorSpace& space)
    {
        if (space.family != PDFContentColorFamily::ICCBased)
        {
            return true;
        }

        const PDFObject array = work.getObject(space.object);
        const PDFObject stream = array.isArray() && array.getArray()->getCount() >= 2 ? work.getObject(array.getArray()->getItem(1)) : PDFObject();
        if (!stream.isStream() || !document)
        {
            return false;
        }

        QByteArray signature;
        try
        {
            signature = document->getDecodedStream(stream.getStream()).mid(16, 4);
        }
        catch (const PDFException&)
        {
            return false;
        }

        return signature == "GRAY" || signature == "RGB " || signature == "CMYK";
    }

    /// The form is the group /G of a soft mask of the subtype Luminosity of the document: such a group has no parent
    /// to take a blending space from, its /CS "shall be present" (ISO 32000-2, 11.6.6, the entry CS; 11.6.5.1). One
    /// pass over the objects of the document: every dictionary (of a stream too) and its direct dictionaries down to
    /// MAXIMUM_MASK_DEPTH levels, at most MAXIMUM_MASK_ENTRIES entries - beyond them there is NO VALUE (not known:
    /// the caller refuses with a text of its own, which does not claim that the form is such a group).
    /// The new objects of the session are not searched: no command of the editor makes a soft mask of a form.
    static std::optional<bool> isLuminosityMaskGroup(const PDFDocument* document, PDFObjectReference form)
    {
        if (!document || !form.isValid() || form.generation == PDFContentEditSession::NEW_OBJECT_GENERATION)
        {
            return false;
        }

        size_t budget = MAXIMUM_MASK_ENTRIES;
        std::vector<std::pair<const PDFObject*, int>> stack;
        for (const PDFObjectStorage::Entry& entry : document->getStorage().getObjects())
        {
            stack.emplace_back(&entry.object, 0);
            while (!stack.empty())
            {
                const PDFObject* object = stack.back().first;
                const int depth = stack.back().second;
                stack.pop_back();

                const PDFDictionary* dictionary = object->isDictionary() ? object->getDictionary() : (object->isStream() ? object->getStream()->getDictionary() : nullptr);
                if (!dictionary)
                {
                    continue;
                }

                const PDFObject& group = dictionary->get("G");
                if (group.isReference() && group.getReference() == form)
                {
                    const PDFObject& subtype = document->getObject(dictionary->get("S"));
                    if (subtype.isName() && subtype.getString() == "Luminosity")
                    {
                        return true;
                    }
                }

                for (size_t i = 0; i < dictionary->getCount(); ++i)
                {
                    if (budget-- == 0)
                    {
                        return std::nullopt;
                    }

                    const PDFObject& value = dictionary->getValue(i);
                    if (value.isDictionary() && depth < MAXIMUM_MASK_DEPTH)
                    {
                        stack.emplace_back(&value, depth + 1);
                    }
                }
            }
        }
        return false;
    }

    /// The tail of a content: bytes, which are no operations (an opaque node without any)
    static bool isTail(const PDFContentNode& node)
    {
        return node.getKind() == PDFContentNodeKind::Opaque && node.getPrefix().isEmpty() && node.getSuffix().isEmpty() && node.getChildren().empty();
    }

    /// A value of an override: a number, a name
    static PDFContentStateValue createReal(PDFReal real)
    {
        PDFContentStateValue value;
        value.kind = PDFContentStateValue::Kind::Real;
        value.real = real;
        return value;
    }

    static PDFContentStateValue createName(const QByteArray& name)
    {
        PDFContentStateValue value;
        value.kind = PDFContentStateValue::Kind::Name;
        value.name = name;
        return value;
    }

    /// The transparency group of a container is a knockout group: /K of the /Group with /S /Transparency of the form
    /// of a form container, of the page of a page container (ISO 32000-2, 11.6.6, 11.4.7). It is the PARENT GROUP of
    /// a group made in the container. false for a container without such a group: the content of a plain form and
    /// of a pattern cell is painted into the group of the content, which draws it - that group is not known inside
    /// of the container (it may be another one per use).
    static bool isKnockoutContainer(const PDFContentCommandWork& work, const PDFContentContainerKey& key)
    {
        const PDFDocument* document = work.getSession()->getDocument();
        PDFObject group;
        if (key.kind == PDFContentContainerKey::Kind::Page)
        {
            const PDFCatalog* catalog = document ? document->getCatalog() : nullptr;
            if (catalog && key.pageIndex >= 0 && size_t(key.pageIndex) < catalog->getPageCount())
            {
                group = work.getObject(catalog->getPage(size_t(key.pageIndex))->getTransparencyGroup(&document->getStorage()));
            }
        }
        else if (key.kind == PDFContentContainerKey::Kind::Form && key.reference.isValid())
        {
            const PDFObject form = work.getObject(PDFObject::createReference(key.reference));
            if (form.isStream())
            {
                group = work.getObject(form.getStream()->getDictionary()->get("Group"));
            }
        }

        if (!group.isDictionary())
        {
            return false;
        }

        const PDFObject subtype = work.getObject(group.getDictionary()->get("S"));
        const PDFObject knockout = work.getObject(group.getDictionary()->get("K"));
        return subtype.isName() && subtype.getString() == "Transparency" && knockout.isBool() && knockout.getBool();
    }
};

/// MakeFormUnique (contract 8 of pdfcontentgroups.h): the use gets its own copy of the form - a new object of the
/// session; only this level becomes unique
class PDFContentMakeFormUniqueCommand : public PDFContentModelCommand
{
public:
    explicit PDFContentMakeFormUniqueCommand(PDFContentNodeReference use) :
        m_use(use)
    {
        if (m_use.isValid())
        {
            setPlace(nullptr, m_use.container);
        }
    }

    virtual QString getText() const override { return PDFContentGroupCommands::tr("Make Use Unique"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_MAKE_FORM_UNIQUE; }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        object.insert(QLatin1String(PDFContentJson::KEY_ID), writeId(m_use));
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Json = PDFContentCommandJson;

        bool result = Json::checkKeys(object, { PDFContentJson::KEY_ID }, path, errors);
        PDFContentNodeReference use;
        result = Json::readNode(object.value(QLatin1String(PDFContentJson::KEY_ID)), session, path, PDFContentJson::KEY_ID, errors, &use) && result;
        return result ? PDFContentGroupCommands::createMakeFormUnique(use) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        using FormHelper = PDFContentFormCommandsHelper;

        if (!checkNodes({ m_use }, PDFTranslationContext::tr("There is no object to change."), errorText))
        {
            return false;
        }

        Work::Container* container = nullptr;
        const PDFContentNodePointer node = work.getNode(m_use, &container, errorText);
        if (!node)
        {
            return false;
        }

        PDFObject form;
        const PDFDictionary* dictionary = FormHelper::getForm(work, node, &form);
        if (!dictionary)
        {
            *errorText = PDFContentGroupCommands::tr("The object is not a form XObject.");
            return false;
        }

        // The copy is made from the stream of the document: changes of the content of the form, which are not
        // applied, would be lost
        PDFContentEditSession* session = work.getSession();
        const PDFContentNode::Data old = node->getData();
        const PDFContentContainerPointer loaded = session->getContainer(PDFContentContainerKey::createForm(old.xobject));
        if (loaded && !loaded->isUnchanged())
        {
            *errorText = PDFContentGroupCommands::tr("The content of the form was changed. Apply or undo the changes inside of it before this use gets its own copy.");
            return false;
        }

        // Every key by value - a reference stays that reference (the resources, the nested forms, /Group, /OC) -,
        // without the keys of the parent tree (ISO 32000-2, 14.7.5.4) and the private data of an application
        PDFDictionaryBuilder copy(*dictionary);
        copy.removeEntry("StructParents");
        copy.removeEntry("StructParent");
        copy.removeEntry("PieceInfo");
        copy.removeEntry("LastModified");

        QByteArray content = *form.getStream()->getContent();
        if (dictionary->hasKey("StructParents"))
        {
            // The content has sequences of the structure: written anew without their MCID, decoded
            if (!loaded || loaded->isReadOnly() || !loaded->getRoot() || !FormHelper::getUntaggedContent(*loaded, &content))
            {
                *errorText = PDFContentGroupCommands::tr("The form has tagged content, which cannot be read whole; a copy would break the structure of the document.");
                return false;
            }
            copy.removeEntry("Filter");
            copy.removeEntry("DecodeParms");
            copy.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(PDFInteger(content.size())));
        }

        if (content.size() > PDFContentEditSession::MAXIMUM_REPLACED_OBJECT_SIZE)
        {
            *errorText = PDFTranslationContext::tr("The changed object is too large.");
            return false;
        }

        const PDFObjectReference reference = session->addNewObject(PDFObject::createStream(PDFStream(std::move(copy), std::move(content))));

        // The use keeps its place, its matrix, its state and its override; it draws the copy under a new name of the
        // resources (the old name stays for the other uses of the container)
        PDFContentNode::Data data = old;
        const QByteArray name = container->editor->getResources().addObject(PDFContentResourceCategory::XObject, QByteArrayLiteral("Fm"), PDFObject::createReference(reference));
        const QByteArray text = PDFContentStreamText::formatName(name) + " Do";
        data.prefix = PDFContentOperationSpan{ work.appendOperation(container, PDFContentCommandHelper::createOperation(PDFContentOperator::PaintXObject, text, { PDFContentResourceName{ PDFContentResourceCategory::XObject, name } })), 1 };
        data.xobject = reference;
        data.resourceName = name;
        work.setNodeData(container, old.id, std::move(data));
        return true;
    }

private:
    PDFContentNodeReference m_use;

    static const bool s_isRegistered;
};

/// SetTransparencyGroup (contract 9 of pdfcontentgroups.h): /I, /K and /CS of the group dictionary of the form of
/// a use, written as a direct dictionary into a replaced stream of the form
class PDFContentSetTransparencyGroupCommand : public PDFContentModelCommand
{
public:
    using GroupHelper = PDFContentGroupCommandsHelper;

    /// The value of "space" of a script, which removes /CS
    static constexpr const char* SPACE_NONE = "none";

    explicit PDFContentSetTransparencyGroupCommand(PDFContentNodeReference use, std::optional<bool> isIsolated, std::optional<bool> isKnockout, std::optional<PDFContentColorSpace> space) :
        m_use(use),
        m_isIsolated(isIsolated),
        m_isKnockout(isKnockout),
        m_space(std::move(space))
    {
        if (m_use.isValid())
        {
            setPlace(nullptr, m_use.container);
        }
    }

    virtual QString getText() const override { return PDFContentGroupCommands::tr("Change Transparency Group"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_SET_TRANSPARENCY_GROUP; }

    virtual QJsonObject toJson() const override
    {
        using Keys = PDFContentGroupCommands;

        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        object.insert(QLatin1String(PDFContentJson::KEY_ID), writeId(m_use));
        if (m_isIsolated)
        {
            object.insert(QLatin1String(Keys::KEY_ISOLATED), *m_isIsolated);
        }
        if (m_isKnockout)
        {
            object.insert(QLatin1String(Keys::KEY_KNOCKOUT), *m_isKnockout);
        }
        if (m_space)
        {
            if (!m_space->isValid())
            {
                object.insert(QLatin1String(Keys::KEY_SPACE), QString::fromLatin1(SPACE_NONE));
            }
            else if (m_space->isDevice())
            {
                object.insert(QLatin1String(Keys::KEY_SPACE), QString::fromLatin1(m_space->deviceSpace));
            }
            else
            {
                // The name of the space in the resources was found, when the command was computed
                object.insert(QLatin1String(Keys::KEY_SPACE), m_scriptSpace.isEmpty() ? QJsonValue() : QJsonValue(QLatin1Char('/') + QString::fromLatin1(m_scriptSpace)));
            }
        }
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Json = PDFContentCommandJson;
        using Keys = PDFContentGroupCommands;

        bool result = Json::checkKeys(object, { PDFContentJson::KEY_ID, Keys::KEY_ISOLATED, Keys::KEY_KNOCKOUT, Keys::KEY_SPACE }, path, errors);
        PDFContentNodeReference use;
        result = Json::readNode(object.value(QLatin1String(PDFContentJson::KEY_ID)), session, path, PDFContentJson::KEY_ID, errors, &use) && result;

        std::optional<bool> flags[2];
        const char* flagKeys[2] = { Keys::KEY_ISOLATED, Keys::KEY_KNOCKOUT };
        for (int i = 0; i < 2; ++i)
        {
            if (!object.contains(QLatin1String(flagKeys[i])))
            {
                continue;
            }

            const QJsonValue value = object.value(QLatin1String(flagKeys[i]));
            if (value.isBool())
            {
                flags[i] = value.toBool();
            }
            else
            {
                Json::addError(errors, path, flagKeys[i], PDFTranslationContext::tr("true or false is expected."));
                result = false;
            }
        }

        // "none", a device space by its name, or a space of the resources of the container of the use ('/' and its name)
        std::optional<PDFContentColorSpace> space;
        if (object.contains(QLatin1String(Keys::KEY_SPACE)))
        {
            const QJsonValue value = object.value(QLatin1String(Keys::KEY_SPACE));
            const QString text = value.toString();
            if (text == QLatin1String(SPACE_NONE))
            {
                space = PDFContentColorSpace();
            }
            else if (GroupHelper::getDeviceSpace(text.toLatin1()).isValid())
            {
                space = GroupHelper::getDeviceSpace(text.toLatin1());
            }
            else
            {
                QString errorText;
                const PDFObject spaceObject = use.isValid() ? GroupHelper::getScriptObject(session, PDFContentResourceCategory::ColorSpace, text, use.container) : PDFObject();
                std::optional<PDFContentColorSpace> resolved = spaceObject.isNull() ? std::nullopt : PDFContentColorSpaces::resolve(session, spaceObject, &errorText);
                if (resolved)
                {
                    space = std::move(resolved);
                }
                else
                {
                    Json::addError(errors, path, Keys::KEY_SPACE, Keys::tr("'none', a device color space or a color space of the resources of the content ('/' and its name) is expected."));
                    result = false;
                }
            }
        }

        return result ? Keys::createSetTransparencyGroup(use, flags[0], flags[1], std::move(space)) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        if (!checkNodes({ m_use }, PDFTranslationContext::tr("There is no object to change."), errorText))
        {
            return false;
        }

        Work::Container* container = nullptr;
        const PDFContentNodePointer node = work.getNode(m_use, &container, errorText);
        if (!node)
        {
            return false;
        }

        // The group dictionary of the form: read through a reference, written as a direct dictionary (an indirect
        // /Group object may be shared by other forms and is not changed)
        PDFObject form;
        const PDFDictionary* dictionary = PDFContentFormCommandsHelper::getForm(work, node, &form);
        const PDFObject group = dictionary ? work.getObject(dictionary->get("Group")) : PDFObject();
        const PDFObject subtype = group.isDictionary() ? work.getObject(group.getDictionary()->get("S")) : PDFObject();
        if (!subtype.isName() || subtype.getString() != "Transparency")
        {
            *errorText = PDFContentGroupCommands::tr("The object is not a transparency group.");
            return false;
        }

        const PDFDictionary* entries = group.getDictionary();
        const PDFObject oldIsolated = work.getObject(entries->get("I"));
        const PDFObject oldKnockout = work.getObject(entries->get("K"));
        const bool isIsolated = m_isIsolated.value_or(oldIsolated.isBool() && oldIsolated.getBool());
        const bool isKnockout = m_isKnockout.value_or(oldKnockout.isBool() && oldKnockout.getBool());

        // The blending space (ISO 32000-2, 11.6.6): only an isolated group has one of its own
        PDFObject space = entries->get("CS");
        if (m_space)
        {
            if (!m_space->isValid())
            {
                space = PDFObject();
            }
            else
            {
                if (!m_space->isBlendSpace() || !PDFContentFormCommandsHelper::isBlendProfile(work, work.getSession()->getDocument(), *m_space))
                {
                    *errorText = PDFContentGroupCommands::tr("A transparency group cannot blend in this color space.");
                    return false;
                }
                if (!isIsolated)
                {
                    *errorText = PDFContentGroupCommands::tr("Only an isolated group has a blending space of its own.");
                    return false;
                }
                space = m_space->isDevice() ? PDFObject::createName(m_space->deviceSpace) : m_space->object;
                if (!m_space->isDevice())
                {
                    PDFContentNodeReference of;
                    m_scriptSpace = GroupHelper::getScriptName(work.getSession(), PDFContentResourceCategory::ColorSpace, m_space->object, m_use.container, &of);
                }
            }
        }
        if (!isIsolated)
        {
            space = PDFObject();
        }

        // A group, which is also the /G of a luminosity soft mask, has no parent to take a space from: its /CS shall
        // be present (ISO 32000-2, 11.6.6). The command refuses to take it away; a use with its own copy of the form
        // (MakeFormUnique) can be changed.
        if (space.isNull() && entries->hasKey("CS"))
        {
            const std::optional<bool> isMaskGroup = PDFContentFormCommandsHelper::isLuminosityMaskGroup(work.getSession()->getDocument(), node->getData().xobject);
            if (!isMaskGroup)
            {
                // The search ended at its bound: it is not known, and the text must not say that it is one
                *errorText = PDFContentGroupCommands::tr("The document is too large to find out, whether the form is also the group of a luminosity soft mask, which needs its blending space: the space cannot be removed. Give this use its own copy of the form first.");
                return false;
            }
            if (*isMaskGroup)
            {
                *errorText = PDFContentGroupCommands::tr("The form is also the group of a luminosity soft mask, which needs a blending space of its own: the space cannot be removed. Give this use its own copy of the form first.");
                return false;
            }
        }

        PDFDictionaryBuilder newGroup(*entries);
        newGroup.setEntry(PDFInplaceOrMemoryString("S"), PDFObject::createName("Transparency"));
        newGroup.setEntry(PDFInplaceOrMemoryString("I"), PDFObject::createBool(isIsolated));
        newGroup.setEntry(PDFInplaceOrMemoryString("K"), PDFObject::createBool(isKnockout));
        if (space.isNull())
        {
            newGroup.removeEntry("CS");
        }
        else
        {
            newGroup.setEntry(PDFInplaceOrMemoryString("CS"), space);
        }

        PDFDictionaryBuilder newForm(*dictionary);
        newForm.setEntry(PDFInplaceOrMemoryString("Group"), PDFObject::createDictionary(std::move(newGroup)));
        if (newForm == PDFDictionaryBuilder(*dictionary))
        {
            *errorText = PDFTranslationContext::tr("The objects hold nothing, which this change could change.");
            setRefusedAsUnchanged(true);
            return false;
        }

        // A stream by a stream: the data are the same object
        QByteArray content = *form.getStream()->getContent();
        return work.replaceObject(node->getData().xobject, PDFObject::createStream(PDFStream(std::move(newForm), std::move(content))), errorText);
    }

private:
    PDFContentNodeReference m_use;
    std::optional<bool> m_isIsolated;
    std::optional<bool> m_isKnockout;
    std::optional<PDFContentColorSpace> m_space;
    QByteArray m_scriptSpace;       ///< The name of the space in the resources of the container of the use (found by compute)

    static const bool s_isRegistered;
};

/// MakeTransparencyGroup (contract 9 of pdfcontentgroups.h): one run of siblings becomes the content of a new form
/// with /Group << /S /Transparency /I false /K false >> - a new object of the session - and one use of it at the
/// place of the run
class PDFContentMakeTransparencyGroupCommand : public PDFContentPlaceCommand
{
public:
    explicit PDFContentMakeTransparencyGroupCommand(std::vector<PDFContentNodeReference> nodes) :
        m_nodes(std::move(nodes))
    {
        if (!m_nodes.empty() && m_nodes.front().isValid())
        {
            setPlace(nullptr, m_nodes.front().container);
        }
    }

    virtual QString getText() const override { return PDFContentGroupCommands::tr("Make Transparency Group"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_MAKE_TRANSPARENCY_GROUP; }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        object.insert(QLatin1String(PDFContentCommandJson::KEY_IDS), writeIds(m_nodes));
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        std::vector<PDFContentNodeReference> nodes;
        bool result = PDFContentCommandJson::checkKeys(object, { PDFContentJson::KEY_ID, PDFContentCommandJson::KEY_IDS }, path, errors);
        result = PDFContentCommandJson::readNodes(object, session, path, errors, &nodes) && result;
        return result ? PDFContentGroupCommands::createMakeTransparencyGroup(std::move(nodes)) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        using FormHelper = PDFContentFormCommandsHelper;

        if (!checkNodes(m_nodes, PDFTranslationContext::tr("There is no object to group."), errorText))
        {
            return false;
        }

        // The nodes: of one container and of one parent (the texts of the Group command of stage E0), each movable
        Work::Container* container = nullptr;
        PDFContentNodeId parentId;
        std::map<PDFInteger, PDFContentNodeId> ordered;
        for (const PDFContentNodeReference& reference : m_nodes)
        {
            if (reference.container != m_nodes.front().container)
            {
                *errorText = PDFTranslationContext::tr("The objects to group are not of one content.");
                return false;
            }

            const PDFContentNodePointer node = work.getNode(reference, &container, errorText);
            if (!node || !checkMovable(container, node, errorText))
            {
                return false;
            }

            if (parentId.isValid() && node->getParentId() != parentId)
            {
                *errorText = PDFTranslationContext::tr("Only objects of one parent can be grouped.");
                return false;
            }

            // A sequence of the structure never moves into another content stream (the form would need
            // /StructParents and an array of the parent tree, ISO 32000-2, 14.7.5.4)
            for (const PDFContentNodePointer& item : Helper::getSubtree(node))
            {
                if (item->getKind() == Kind::MarkedContent && item->getData().mcid.has_value())
                {
                    *errorText = PDFContentGroupCommands::tr("Tagged content cannot be moved into a transparency group: the form would need structure entries of its own. Select the objects inside of one tag, or remove the tag first.");
                    return false;
                }
            }

            parentId = node->getParentId();
            ordered[Work::getIndex(container, reference.node)] = reference.node;
        }

        const PDFContentContainerKey key = m_nodes.front().container;
        setPlace(work.getSession(), key);

        const PDFContentNodePointer parent = container->editor->getNode(parentId);
        if (!parent || !checkParent(container, parent, errorText))
        {
            return false;
        }

        // The clipping paths, as the Group command of stage E0 refuses them (its texts word by word): the content
        // of a form ends a clipping path set inside as q ... Q does
        const std::vector<PDFContentNodePointer>& children = parent->getChildren();
        std::set<PDFContentNodeId> grouped;
        for (const auto& item : ordered)
        {
            grouped.insert(item.second);
        }

        bool isClipSet = false;
        bool isClipLost = false;
        size_t firstGrouped = children.size();
        size_t lastGrouped = 0;
        for (size_t i = 0; i < children.size(); ++i)
        {
            const PDFContentNodePointer& child = children[i];
            if (grouped.count(child->getId()))
            {
                isClipSet = isClipSet || child->hasClipEffect() || child->getLeak().isClipChanged;
                firstGrouped = std::min(firstGrouped, i);
                lastGrouped = i;
            }
            else
            {
                isClipLost = isClipLost || (isClipSet && Helper::hasContent(*child) && !FormHelper::isTail(*child));
            }
        }

        // A marked content does not end a clipping path (only Q does): the clip reaches the content behind the
        // marked contents the objects stand in
        int depth = 0;
        PDFContentNodePointer wrap = parent;
        while (isClipSet && !isClipLost && wrap && wrap->getKind() == Kind::MarkedContent && depth++ <= PDFContentContainer::MAXIMUM_DEPTH + 2)
        {
            const PDFContentNodePointer outer = container->editor->getNode(wrap->getParentId());
            bool isBehind = false;
            for (const PDFContentNodePointer& child : outer ? outer->getChildren() : std::vector<PDFContentNodePointer>())
            {
                isClipLost = isClipLost || (isBehind && Helper::hasContent(*child) && !FormHelper::isTail(*child));
                isBehind = isBehind || child->getId() == wrap->getId();
            }
            wrap = outer;
        }

        if (isClipLost)
        {
            *errorText = PDFTranslationContext::tr("An object to group sets a clipping path for the objects behind it: in a group it would not clip them any more. Group it together with them.");
            return false;
        }

        // One run of siblings: between the first and the last node only nodes of the command and state runs (the
        // group stands at ONE place of the order)
        for (size_t i = firstGrouped + 1; i < lastGrouped; ++i)
        {
            const PDFContentNodePointer& child = children[i];
            if (grouped.count(child->getId()))
            {
                continue;
            }

            if (child->hasClipEffect() || child->getLeak().isClipChanged)
            {
                *errorText = PDFTranslationContext::tr("A clipping path lies between the objects to group: the objects behind it would lose it. Group it together with them, or group objects on one side of it.");
                return false;
            }

            if (child->getKind() != Kind::StateRun)
            {
                *errorText = PDFContentGroupCommands::tr("The objects of a transparency group must follow each other in the content: another object stands between them. Select it too, or change the order first.");
                return false;
            }
        }

        // The nodes in the order of the content
        std::vector<PDFContentNodeReference> references;
        std::vector<PDFContentNodeId> ids;
        for (const auto& item : ordered)
        {
            references.push_back(PDFContentNodeReference{ key, item.second });
            ids.push_back(item.second);
        }

        PDFContentEditSession* session = work.getSession();
        const QRectF box = PDFContentTransparencyGroups::getGroupBox(session, key, ids);
        if (box.isNull())
        {
            *errorText = PDFContentGroupCommands::tr("The objects paint nothing: a transparency group of them would be empty.");
            return false;
        }

        // The state of the use and of its place. The use is a node of the default state of the container, which
        // placeNode puts to its place: the wrap gets the inverse of the matrix of the place and every property the
        // place sets otherwise (R-2), so the group is painted with the default graphics state.
        const PDFInteger index = ordered.cbegin()->first;
        const PDFContentContainer::Data& containerData = container->editor->getContainerData();
        const State defaultState{ containerData.initialState, containerData.initialSymbolicState };
        const State place = Work::getStateAt(container, parentId, index);
        if (!defaultState.isValid() || !place.isValid())
        {
            *errorText = PDFTranslationContext::tr("The graphics state behind the object is not known.");
            return false;
        }

        // The use inside of a form or a pattern cell (ISO 32000-2, 8.10.1: such a content begins with the state of
        // its Do, which the editor knows for the first use only). The alpha constants, the blend mode and the soft
        // mask of the place are applied to the group as a whole (11.6.6): what the container has set itself is
        // reset by the wrap of the use (below) and set inside of the group by each object; what the container
        // INHERITS cannot be reset - its value is not known there. With the neutral value (1, Normal, no mask) the
        // group paints what the objects painted; a first use with another value is a picture the group would
        // change, so the command is refused.
        PDFContentStateOverride formUseOverride;
        if (container->isForm)
        {
            const PDFPageContentProcessorState& placeState = place.resolved->getState();
            const bool isBlendNeutral = placeState.getBlendMode() == BlendMode::Normal || placeState.getBlendMode() == BlendMode::Compatible;
            const std::vector<std::tuple<Property, bool, PDFContentStateValue>> transparency = { { Property::AlphaStroking, placeState.getAlphaStroking() == 1.0, FormHelper::createReal(1.0) },
                                                                                                 { Property::AlphaFilling, placeState.getAlphaFilling() == 1.0, FormHelper::createReal(1.0) },
                                                                                                 { Property::BlendMode, isBlendNeutral, FormHelper::createName("Normal") },
                                                                                                 { Property::SoftMask, !place.resolved->hasSoftMask(), FormHelper::createName("None") } };
            for (const auto& [property, isNeutral, neutral] : transparency)
            {
                if (isNeutral)
                {
                    continue;
                }

                if (place.symbolic->isInherited(property))
                {
                    *errorText = PDFContentGroupCommands::tr("The objects take their transparency from the place, where their form is used: a transparency group of them would not look the same.");
                    return false;
                }
                formUseOverride.properties[property] = neutral;
            }

            // The form space is the default space of the container: M x CTM of the place = the identity
            QTransform inverted;
            if (!Helper::invertMatrix(place.resolved->getCurrentTransformationMatrix(), &inverted))
            {
                *errorText = PDFTranslationContext::tr("The object cannot be placed there, because the transformation matrix of the place cannot be inverted.");
                return false;
            }
            formUseOverride.transform = defaultState.resolved->getCurrentTransformationMatrix() * inverted;
        }

        // The content of the form and its resources BY REFERENCE (PDFContentFragment::createFormContent: the nodes
        // with their matrices of the default space of the container and with their state against the beginning of
        // the container - in a form a property it inherits stays unset, the group inherits it through its own Do).
        // Nothing is copied; the function reads the container as the session has it: nothing of this command is in
        // it yet. The limit is the one of the object the command writes.
        QString contentText;
        const std::optional<PDFContentFragment::FormContent> formContent = PDFContentFragment::createFormContent(session, references, &contentText);
        if (!formContent)
        {
            *errorText = contentText.isEmpty() ? PDFContentGroupCommands::tr("The objects cannot be moved into a transparency group.") : contentText;
            return false;
        }

        if (formContent->content.size() > PDFContentEditSession::MAXIMUM_REPLACED_OBJECT_SIZE)
        {
            *errorText = PDFTranslationContext::tr("The changed object is too large.");
            return false;
        }

        // The resources: a direct dictionary, every object by reference under the name the stream writer gave it
        std::map<PDFContentResourceCategory, PDFDictionaryBuilder> categories;
        for (const PDFContentFragment::Resource& resource : formContent->resources)
        {
            categories[resource.category].addEntry(PDFInplaceOrMemoryString(resource.name), resource.value);
        }

        PDFDictionaryBuilder resources;
        for (const PDFContentResourceCategory category : PDFContentResources::getCategories())
        {
            auto it = categories.find(category);
            if (it != categories.end())
            {
                resources.addEntry(PDFInplaceOrMemoryString(PDFContentResources::getCategoryKey(category)), PDFObject::createDictionary(std::move(it->second)));
            }
        }

        // The form (ISO 32000-2, 8.10.2 and 11.6.6): no /Matrix (the form space is the default space of the
        // container), not isolated, and a knockout group exactly when its parent group is one - 11.4.4, NOTE 5: such
        // a group with the opacity 1 and the blend mode Normal paints what its objects painted one by one
        PDFArrayBuilder boxArray;
        for (const PDFReal number : { box.left(), box.top(), box.right(), box.bottom() })
        {
            boxArray.appendItem(PDFObject::createReal(number));
        }

        PDFDictionaryBuilder group;
        group.addEntry(PDFInplaceOrMemoryString("S"), PDFObject::createName("Transparency"));
        group.addEntry(PDFInplaceOrMemoryString("I"), PDFObject::createBool(false));
        group.addEntry(PDFInplaceOrMemoryString("K"), PDFObject::createBool(FormHelper::isKnockoutContainer(work, key)));

        PDFDictionaryBuilder form;
        form.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
        form.addEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Form"));
        form.addEntry(PDFInplaceOrMemoryString("BBox"), PDFObject::createArray(std::move(boxArray)));
        form.addEntry(PDFInplaceOrMemoryString("Group"), PDFObject::createDictionary(std::move(group)));
        form.addEntry(PDFInplaceOrMemoryString("Resources"), PDFObject::createDictionary(std::move(resources)));
        form.addEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(PDFInteger(formContent->content.size())));

        QByteArray content = formContent->content;
        const PDFObjectReference reference = session->addNewObject(PDFObject::createStream(PDFStream(std::move(form), std::move(content))));

        // The use: one node at the place of the first node of the run. Its wrap is written also when the place has
        // the default state ("q /Fm Do Q").
        PDFContentNode::Data data;
        data.kind = Kind::FormUse;
        data.id = session->allocateNodeId();
        data.state = defaultState.resolved;
        data.symbolicState = defaultState.symbolic;
        const QByteArray name = container->editor->getResources().addObject(PDFContentResourceCategory::XObject, QByteArrayLiteral("Fm"), PDFObject::createReference(reference));
        const QByteArray text = PDFContentStreamText::formatName(name) + " Do";
        data.prefix = PDFContentOperationSpan{ work.appendOperation(container, PDFContentCommandHelper::createOperation(PDFContentOperator::PaintXObject, text, { PDFContentResourceName{ PDFContentResourceCategory::XObject, name } })), 1 };
        data.xobject = reference;
        data.resourceName = name;
        data.boundingBox = box;
        data.override = PDFContentStateOverride();

        const PDFContentNodeId useId = data.id;
        if (container->isForm)
        {
            // In a form or a pattern cell the use stands at its place with the override computed above: the inverse
            // matrix and the neutral transparency. Every other property of the place reaches the group through its
            // Do - the inherited ones with the value of each use (the objects, which inherit them, set nothing in the
            // group), the ones the container has set with that value (the objects set them again in the group).
            data.boundingBox = Helper::getBoxAtState(data, defaultState.resolved->getCurrentTransformationMatrix(), place.resolved->getCurrentTransformationMatrix());
            data.state = place.resolved;
            data.symbolicState = place.symbolic;
            data.override = std::move(formUseOverride);
            if (!work.insertNode(container, std::move(data), parentId, index, errorText))
            {
                return false;
            }
        }
        else
        {
            PDFContentNodeId topId;
            if (!work.insertNode(container, std::move(data), parentId, index, errorText) ||
                !work.placeNode(container, useId, defaultState, place, false, true, container->editor->getOperations(), &topId, errorText))
            {
                return false;
            }
        }
        work.setAddedNodeAsObject(container, useId);

        // The nodes of the run leave the container; what they set for the nodes behind them stays as a state run
        // (R-3), and the state runs of the run stay behind the use in their order
        for (const auto& item : ordered)
        {
            if (!work.removeNode(container, item.second, errorText))
            {
                return false;
            }
        }
        work.refreshLeaks(container, parentId);
        return true;
    }

private:
    std::vector<PDFContentNodeReference> m_nodes;

    static const bool s_isRegistered;
};

// ------------------------------------------------------------------------------------------------- shadings

/// SetPatternFill with a new shading per painted leaf (contract 11, "A new shading"; the model and the matrix:
/// PDFShadingWriter::createNew, the head of pdfshadingwriter.h). JSON "set_pattern_fill" with "new".
class PDFContentSetNewShadingFillCommand : public PDFContentModelCommand
{
public:
    using GroupHelper = PDFContentGroupCommandsHelper;

    explicit PDFContentSetNewShadingFillCommand(std::vector<PDFContentNodeReference> nodes, bool isStroking, PDFContentGroupCommands::NewShading kind) :
        m_nodes(std::move(nodes)),
        m_kind(kind),
        m_isStroking(isStroking)
    {
        if (!m_nodes.empty())
        {
            setPlace(nullptr, m_nodes.front().container);
        }
    }

    virtual QString getText() const override
    {
        return m_isStroking ? PDFContentGroupCommands::tr("Set Pattern Stroke") : PDFContentGroupCommands::tr("Set Pattern Fill");
    }

    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_SET_PATTERN_FILL; }

    virtual QJsonObject toJson() const override
    {
        using Keys = PDFContentGroupCommands;

        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        object.insert(QLatin1String(PDFContentCommandJson::KEY_IDS), writeIds(m_nodes));
        object.insert(QLatin1String(Keys::KEY_STROKE), m_isStroking);
        object.insert(QLatin1String(Keys::KEY_NEW), QString::fromLatin1(m_kind == Keys::NewShading::Radial ? GroupHelper::SHADING_RADIAL : GroupHelper::SHADING_AXIAL));
        return object;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        if (!checkNodes(m_nodes, PDFTranslationContext::tr("There is no object to change."), errorText))
        {
            return false;
        }

        std::vector<std::pair<Work::Container*, size_t>> changed;
        if (!collectMovedNodes(work, m_nodes, PDFTranslationContext::tr("A part of a text cannot be restyled yet."), false, &changed, errorText))
        {
            return false;
        }

        // ISO 32000-2, 8.7.3.3: no pattern and no shading inside of the cell of an uncolored pattern
        for (const auto& item : changed)
        {
            if (item.first->source->isColorIgnored())
            {
                *errorText = PDFContentGroupCommands::tr("A pattern cannot be used inside of the cell of an uncolored pattern.");
                return false;
            }
        }

        PDFContentEditSession* session = work.getSession();
        size_t count = 0;
        int createdCount = 0;

        for (const auto& item : changed)
        {
            Work::Container* container = item.first;
            const PDFContentNodeId namedId = m_nodes[item.second].node;

            // The leaves first, then the changes (a change makes new nodes on the way to the root)
            std::vector<PDFContentNodeId> leaves;
            GroupHelper::addPaintLeaves(container->editor->getNode(namedId), 0, &leaves);

            for (const PDFContentNodeId leafId : leaves)
            {
                const PDFContentNodePointer leaf = container->editor->getNode(leafId);
                if (!leaf)
                {
                    continue;
                }

                const bool isNamed = leafId == namedId;
                const PDFContentNode::Data& data = leaf->getData();
                if (data.kind == Kind::Path && data.paint.isClippingPath() && !isNamed)
                {
                    // A clipping path of a group paints nothing: it is left alone
                    continue;
                }

                if (++createdCount > GroupHelper::MAXIMUM_NEW_SHADINGS)
                {
                    *errorText = PDFContentGroupCommands::tr("The change would create more than %Ln shading(s).", nullptr, GroupHelper::MAXIMUM_NEW_SHADINGS);
                    return false;
                }

                // The first stop: the plain color the paint has now; of a space, in which white is not known, the
                // color of the display in DeviceRGB; black without a readable color
                std::optional<PDFContentColor> color;
                PDFContentStateValue current;
                if (GroupHelper::getCurrentPaint(leaf, container->editor->getOperations(), m_isStroking, container->isForm, &current))
                {
                    color = GroupHelper::getPlainColor(session, current.color);
                }

                if (color && !PDFShadingWriter::isSpaceOfNewShading(color->space))
                {
                    const RenderingIntent intent = leaf->getState() ? leaf->getState()->getState().getRenderingIntent() : RenderingIntent::RelativeColorimetric;
                    const QColor display = PDFContentColorSpaces::getDisplayColor(session, *color, intent);
                    color.reset();
                    if (display.isValid())
                    {
                        color = PDFContentColor{ PDFContentColorSpace::createDevice(PDFContentColorFamily::DeviceRGB), { display.redF(), display.greenF(), display.blueF() } };
                    }
                }

                // The unit square of the pattern space is the box of the object in the space of its container
                QTransform matrix;
                PDFContentShadingModel model = PDFShadingWriter::createNew(m_kind == PDFContentGroupCommands::NewShading::Radial, container->source->getDrawnBoundingBox(leafId), color, &matrix);
                if (!PDFShadingWriter::check(&model, errorText))
                {
                    return false;
                }

                const PDFObject shading = PDFShadingWriter::write(session, model, PDFObject(), errorText);
                if (shading.isNull())
                {
                    return false;
                }

                const PDFObjectReference pattern = session->addNewObject(PDFShadingWriter::writePattern(shading, matrix, PDFObject()));

                // A fill pattern for a path, which is not filled, switches the fill on: the choice must show
                PDFContentPaintSwitches switches;
                if (!m_isStroking && data.kind == Kind::Path && !data.paint.fill)
                {
                    switches.fill = true;
                }

                std::map<Property, PDFContentStateValue> properties;
                properties[m_isStroking ? Property::StrokeColor : Property::FillColor] = GroupHelper::createPatternValue(pattern, nullptr);
                if (!work.setProperties(container, leafId, properties, switches, true, isNamed, 0, &count, errorText))
                {
                    return false;
                }
            }
        }

        if (count == 0)
        {
            // No path and no text among the objects: nothing takes a shading
            *errorText = PDFTranslationContext::tr("The objects hold nothing, which this change could change.");
            setRefusedAsUnchanged(true);
            return false;
        }

        return true;
    }

private:
    std::vector<PDFContentNodeReference> m_nodes;
    PDFContentGroupCommands::NewShading m_kind = PDFContentGroupCommands::NewShading::Axial;
    bool m_isStroking = false;
};

/// EditShading (contract 10 of pdfcontentcommands_groups.h): the shading of one node becomes a new object of the
/// session with the given model; no object of the document changes
class PDFContentEditShadingCommand : public PDFContentModelCommand
{
public:
    using GroupHelper = PDFContentGroupCommandsHelper;

    /// \param isSpaceKept The model has no space: the shading keeps the one it has (a script without "space")
    explicit PDFContentEditShadingCommand(PDFContentNodeReference node, bool isStroking, PDFContentShadingModel model, bool isSpaceKept, quint64 mergeKey) :
        m_node(node),
        m_model(std::move(model)),
        m_mergeKey(mergeKey),
        m_isStroking(isStroking),
        m_isSpaceKept(isSpaceKept)
    {
        if (m_node.isValid())
        {
            setPlace(nullptr, m_node.container);
        }
    }

    virtual QString getText() const override { return PDFContentGroupCommands::tr("Edit Shading"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_EDIT_SHADING; }

    virtual bool mergeWith(const PDFContentCommand& next) override
    {
        // The rule of EditPath (the steps of one field of a card, one drag of one handle): the same paint of the same
        // node and the same key, never 0 - two changes without a key, or of two keys (a stop moved, then a stop
        // added), are two steps of undo. The merged command names the last new object; mergeResult drops the object
        // nothing names any more.
        const PDFContentEditShadingCommand* other = dynamic_cast<const PDFContentEditShadingCommand*>(&next);
        if (!other || m_mergeKey == 0 || other->m_mergeKey != m_mergeKey || other->m_node != m_node || other->m_isStroking != m_isStroking || !mergeResult(*other))
        {
            return false;
        }

        // The space of the merged command is the last one a command of the two has set
        if (!other->m_isSpaceKept)
        {
            if (other->m_isSpaceChanged)
            {
                m_scriptSpace = other->m_scriptSpace;
                m_scriptSpaceOf = other->m_scriptSpaceOf;
            }
            m_isSpaceChanged = m_isSpaceChanged || other->m_isSpaceChanged;
            m_isSpaceKept = m_isSpaceKept && !other->m_isSpaceChanged;
            m_model = other->m_model;
        }
        else
        {
            // The next command kept the space: the merged model has the space of this one
            PDFContentColorSpace space = m_model.space;
            m_model = other->m_model;
            m_model.space = std::move(space);
        }
        return true;
    }

    virtual QJsonObject toJson() const override
    {
        using Keys = PDFContentGroupCommands;

        QJsonObject shading;
        shading.insert(QLatin1String(KEY_TYPE), QString::fromLatin1(m_model.isRadial() ? GroupHelper::SHADING_RADIAL : GroupHelper::SHADING_AXIAL));

        QJsonArray coords;
        if (m_model.isRadial())
        {
            for (const PDFReal value : { m_model.start.x(), m_model.start.y(), m_model.startRadius, m_model.end.x(), m_model.end.y(), m_model.endRadius })
            {
                coords.append(value);
            }
        }
        else
        {
            for (const PDFReal value : { m_model.start.x(), m_model.start.y(), m_model.end.x(), m_model.end.y() })
            {
                coords.append(value);
            }
        }
        shading.insert(QLatin1String(KEY_COORDS), coords);
        shading.insert(QLatin1String(KEY_EXTEND), QJsonArray{ m_model.isExtendedBefore, m_model.isExtendedAfter });

        // The space only, when the command changes it (a shading, which keeps its space, needs no name of it: the
        // space of a shading need not be a resource of any content)
        if (!m_isSpaceKept && m_isSpaceChanged)
        {
            // The one writer of a space of a script (PDFContentJson)
            PDFContentJson::ColorSpaceName name;
            if (m_model.space.isDevice())
            {
                name.space = QString::fromLatin1(m_model.space.deviceSpace);
            }
            else if (!m_scriptSpace.isEmpty())
            {
                name.space = QLatin1Char('/') + QString::fromLatin1(m_scriptSpace);
                name.spaceOf = m_scriptSpaceOf;
            }
            PDFContentJson::writeColorSpace(name, name.spaceOf.isValid() ? writeId(name.spaceOf) : QString(), &shading);
        }

        QJsonArray stops;
        for (const PDFContentShadingStop& stop : m_model.stops)
        {
            QJsonArray color;
            for (const PDFReal component : stop.color)
            {
                color.append(component);
            }

            QJsonObject item;
            item.insert(QLatin1String(KEY_OFFSET), stop.offset);
            item.insert(QLatin1String(KEY_COLOR), color);
            item.insert(QLatin1String(KEY_EXPONENT), stop.exponent);
            stops.append(item);
        }
        shading.insert(QLatin1String(KEY_STOPS), stops);

        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        object.insert(QLatin1String(PDFContentJson::KEY_ID), writeId(m_node));
        object.insert(QLatin1String(Keys::KEY_STROKE), m_isStroking);
        object.insert(QLatin1String(Keys::KEY_SHADING), shading);
        if (m_mergeKey != 0)
        {
            object.insert(QLatin1String(Keys::KEY_MERGE_KEY), qint64(m_mergeKey));
        }
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Json = PDFContentCommandJson;
        using Keys = PDFContentGroupCommands;

        bool result = Json::checkKeys(object, { PDFContentJson::KEY_ID, Keys::KEY_STROKE, Keys::KEY_SHADING, Keys::KEY_MERGE_KEY }, path, errors);

        PDFContentNodeReference node;
        result = Json::readNode(object.value(QLatin1String(PDFContentJson::KEY_ID)), session, path, PDFContentJson::KEY_ID, errors, &node) && result;

        // As "mergeKey" of edit_path
        PDFInteger mergeKey = 0;
        if (object.contains(QLatin1String(Keys::KEY_MERGE_KEY)) &&
            !Json::readInteger(object.value(QLatin1String(Keys::KEY_MERGE_KEY)), 0, PDFInteger(1) << 53, &mergeKey))
        {
            Json::addError(errors, path, Keys::KEY_MERGE_KEY, PDFContentGroupCommands::tr("A whole number from 0 to 2^53 is expected."));
            result = false;
        }

        bool isStroking = false;
        if (object.contains(QLatin1String(Keys::KEY_STROKE)))
        {
            const QJsonValue value = object.value(QLatin1String(Keys::KEY_STROKE));
            if (value.isBool())
            {
                isStroking = value.toBool();
            }
            else
            {
                Json::addError(errors, path, Keys::KEY_STROKE, PDFTranslationContext::tr("true or false is expected."));
                result = false;
            }
        }

        PDFContentShadingModel model;
        bool isSpaceKept = true;
        if (!readModel(object.value(QLatin1String(Keys::KEY_SHADING)), session, node.container, path, errors, &model, &isSpaceKept))
        {
            return nullptr;
        }

        return result ? std::make_shared<PDFContentEditShadingCommand>(node, isStroking, std::move(model), isSpaceKept, quint64(mergeKey)) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        if (!checkNodes({ m_node }, PDFTranslationContext::tr("There is no object to change."), errorText))
        {
            return false;
        }

        Work::Container* container = nullptr;
        const PDFContentNodePointer node = work.getNode(m_node, &container, errorText);
        if (!node)
        {
            return false;
        }

        PDFContentEditSession* session = work.getSession();
        setPlace(session, m_node.container);

        if (container->source->isColorIgnored())
        {
            // ISO 32000-2, 8.7.3.3
            *errorText = PDFContentGroupCommands::tr("A shading cannot be used inside of the cell of an uncolored pattern.");
            return false;
        }

        PDFObject pattern;
        const PDFObject shading = GroupHelper::getShadingOfNode(session, container->editor->getResources(), m_node, *node, m_isStroking, &pattern);
        if (shading.isNull())
        {
            *errorText = PDFContentGroupCommands::tr("The object has no shading.");
            return false;
        }

        QString ignoredText;
        const std::optional<PDFContentShadingModel> current = PDFShadingWriter::read(session, shading, &ignoredText);
        if (!current || !current->isEditable)
        {
            *errorText = PDFContentGroupCommands::tr("Only axial and radial shadings can be edited.");
            return false;
        }

        PDFContentShadingModel model = m_model;
        if (m_isSpaceKept)
        {
            model.space = current->space;
        }
        if (!PDFShadingWriter::check(&model, errorText))
        {
            return false;
        }

        PDFContentShadingModel checkedCurrent = *current;
        if (PDFShadingWriter::check(&checkedCurrent, &ignoredText) && GroupHelper::isSameShading(checkedCurrent, model))
        {
            *errorText = PDFTranslationContext::tr("The objects hold nothing, which this change could change.");
            setRefusedAsUnchanged(true);
            return false;
        }

        // The new shading dictionary: the model, with /BBox, /AntiAlias and /Background of the old one
        const PDFObject newShading = PDFShadingWriter::write(session, model, shading, errorText);
        if (newShading.isNull())
        {
            return false;
        }

        if (node->getKind() == Kind::Shading)
        {
            // The operator sh: a new shading object under a new name of the /Shading resources; the old name stays for
            // every other operator, which paints the old shading
            const PDFObjectReference reference = session->addNewObject(newShading);
            PDFContentNode::Data data = node->getData();
            const QByteArray name = container->editor->getResources().addObject(PDFContentResourceCategory::Shading, QByteArrayLiteral("Sh"), PDFObject::createReference(reference));
            const QByteArray text = PDFContentStreamText::formatName(name) + " sh";
            data.prefix = PDFContentOperationSpan{ work.appendOperation(container, Helper::createOperation(PDFContentOperator::ShadingPaintShape, text, { PDFContentResourceName{ PDFContentResourceCategory::Shading, name } })), 1 };
            data.resourceName = name;
            work.setNodeData(container, m_node.node, std::move(data));
        }
        else
        {
            // A shading pattern: a new pattern object with the matrix and the /ExtGState of the old one; this one node
            // names it by its override, every other object keeps the old pattern
            QTransform matrix;
            if (!GroupHelper::readPatternMatrix(session, GroupHelper::getDictionary(pattern), &matrix))
            {
                *errorText = PDFTranslationContext::tr("The pattern of the object cannot be read.");
                return false;
            }

            const PDFObjectReference reference = session->addNewObject(PDFShadingWriter::writePattern(newShading, matrix, pattern));

            std::map<Property, PDFContentStateValue> properties;
            properties[m_isStroking ? Property::StrokeColor : Property::FillColor] = GroupHelper::createPatternValue(reference, nullptr);

            size_t count = 0;
            if (!work.setProperties(container, m_node.node, properties, PDFContentPaintSwitches(), true, true, 0, &count, errorText))
            {
                return false;
            }
        }

        // The name of a changed space for a script (toJson has no session)
        m_isSpaceChanged = !model.space.isEqual(current->space);
        if (m_isSpaceChanged && !model.space.isDevice())
        {
            m_scriptSpace = GroupHelper::getScriptName(session, PDFContentResourceCategory::ColorSpace, model.space.object, m_node.container, &m_scriptSpaceOf);
            if (m_scriptSpaceOf.isValid())
            {
                setPlace(session, m_scriptSpaceOf.container);
            }
        }

        return true;
    }

private:
    static constexpr const char* KEY_TYPE = "type";
    static constexpr const char* KEY_COORDS = "coords";
    static constexpr const char* KEY_EXTEND = "extend";
    static constexpr const char* KEY_STOPS = "stops";
    static constexpr const char* KEY_OFFSET = "offset";
    static constexpr const char* KEY_COLOR = "color";
    static constexpr const char* KEY_EXPONENT = "exponent";

    /// The model of a script: { "type": "axial" | "radial", "coords": [ numbers ], "extend": [ bool, bool ], "space":
    /// as in set_color (with "spaceOf"; without it the shading keeps its space), "stops": [ { "offset": n, "color":
    /// [ numbers ], "exponent": n } ] }. Bounds: 4 / 6 coordinates, MAXIMUM_STOPS stops, MAXIMUM_COMPONENTS components.
    static bool readModel(const QJsonValue& value, const PDFContentEditSession* session, const PDFContentContainerKey& firstContainer, const QString& path, std::vector<QString>* errors,
                          PDFContentShadingModel* model, bool* isSpaceKept)
    {
        using Json = PDFContentCommandJson;
        using Keys = PDFContentGroupCommands;

        const QJsonObject object = value.toObject();
        const QString type = object.value(QLatin1String(KEY_TYPE)).toString();
        const QJsonValue coordsValue = object.value(QLatin1String(KEY_COORDS));
        const QJsonValue extendValue = object.value(QLatin1String(KEY_EXTEND));
        const QJsonValue stopsValue = object.value(QLatin1String(KEY_STOPS));
        const QJsonArray coords = coordsValue.toArray();
        const QJsonArray extend = extendValue.toArray();
        const QJsonArray stops = stopsValue.toArray();

        const bool isRadial = type == QLatin1String(GroupHelper::SHADING_RADIAL);
        bool isValid = value.isObject() && (isRadial || type == QLatin1String(GroupHelper::SHADING_AXIAL)) && coordsValue.isArray() && coords.size() == (isRadial ? 6 : 4) &&
                       stopsValue.isArray() && (!object.contains(QLatin1String(KEY_EXTEND)) || (extendValue.isArray() && extend.size() == 2 && extend[0].isBool() && extend[1].isBool()));
        for (auto it = object.constBegin(); isValid && it != object.constEnd(); ++it)
        {
            isValid = it.key() == QLatin1String(KEY_TYPE) || it.key() == QLatin1String(KEY_COORDS) || it.key() == QLatin1String(KEY_EXTEND) || it.key() == QLatin1String(KEY_STOPS) ||
                      it.key() == QLatin1String(Keys::KEY_SPACE) || it.key() == QLatin1String(GroupHelper::KEY_SPACE_OF);
        }

        PDFReal numbers[6] = { };
        for (qsizetype i = 0; isValid && i < coords.size(); ++i)
        {
            isValid = Json::readReal(coords[i], &numbers[i]);
        }

        if (isValid && size_t(stops.size()) > PDFShadingWriter::MAXIMUM_STOPS)
        {
            Json::addError(errors, path, Keys::KEY_SHADING, PDFShadingWriter::tr("A shading cannot have more than %1 color stops.").arg(PDFShadingWriter::MAXIMUM_STOPS));
            return false;
        }

        for (qsizetype i = 0; isValid && i < stops.size(); ++i)
        {
            const QJsonObject item = stops[i].toObject();
            const QJsonValue colorValue = item.value(QLatin1String(KEY_COLOR));
            const QJsonArray color = colorValue.toArray();

            PDFContentShadingStop stop;
            isValid = stops[i].isObject() && Json::readReal(item.value(QLatin1String(KEY_OFFSET)), &stop.offset) && colorValue.isArray() && size_t(color.size()) <= PDFContentColorSpace::MAXIMUM_COMPONENTS &&
                      (!item.contains(QLatin1String(KEY_EXPONENT)) || Json::readReal(item.value(QLatin1String(KEY_EXPONENT)), &stop.exponent));
            for (qsizetype j = 0; isValid && j < color.size(); ++j)
            {
                PDFReal component = 0.0;
                isValid = Json::readReal(color[j], &component);
                stop.color.push_back(component);
            }
            model->stops.push_back(std::move(stop));
        }

        if (!isValid)
        {
            Json::addError(errors, path, Keys::KEY_SHADING, Keys::tr("A shading { \"type\": \"axial\" or \"radial\", \"coords\": [...], \"extend\": [...], \"stops\": [ { \"offset\": ..., \"color\": [...], \"exponent\": ... } ] } is expected."));
            return false;
        }

        model->shadingType = isRadial ? 3 : 2;
        model->isEditable = true;
        model->isExact = true;
        if (isRadial)
        {
            model->start = QPointF(numbers[0], numbers[1]);
            model->startRadius = numbers[2];
            model->end = QPointF(numbers[3], numbers[4]);
            model->endRadius = numbers[5];
        }
        else
        {
            model->start = QPointF(numbers[0], numbers[1]);
            model->end = QPointF(numbers[2], numbers[3]);
        }
        model->isExtendedBefore = extend.size() == 2 && extend[0].toBool();
        model->isExtendedAfter = extend.size() == 2 && extend[1].toBool();

        // The space: a device space by its name, or "/<name>" of the original /ColorSpace resources of the container
        // of "spaceOf" (else of the node); without "space" the shading keeps its space
        *isSpaceKept = !object.contains(QLatin1String(Keys::KEY_SPACE));
        if (!*isSpaceKept)
        {
            // The one reader of a space of a script (PDFContentJson), as the target of convert_color
            const std::optional<PDFContentColorSpace> space = PDFContentJson::readColorSpace(object, session, firstContainer, QStringLiteral("%1.%2").arg(path, QString::fromLatin1(Keys::KEY_SHADING)), errors);
            if (!space)
            {
                return false;
            }
            model->space = *space;
        }

        return true;
    }

    PDFContentNodeReference m_node;
    PDFContentShadingModel m_model;
    quint64 m_mergeKey = 0;                 ///< 0: never merged (mergeWith)
    bool m_isStroking = false;
    bool m_isSpaceKept = false;             ///< A script without "space": the space of the shading as it is
    bool m_isSpaceChanged = false;          ///< The command changed the space of the shading (compute)
    QByteArray m_scriptSpace;               ///< The name of a changed space for a script (compute)
    PDFContentNodeReference m_scriptSpaceOf;

    static const bool s_isRegistered;
};

// ------------------------------------------------------------------------------------------------- factory functions

PDFContentCommandPointer PDFContentGroupCommands::createMakeFormUnique(PDFContentNodeReference use)
{
    return std::make_shared<PDFContentMakeFormUniqueCommand>(use);
}

PDFContentCommandPointer PDFContentGroupCommands::createSetTransparencyGroup(PDFContentNodeReference use, std::optional<bool> isIsolated, std::optional<bool> isKnockout, std::optional<PDFContentColorSpace> space)
{
    return std::make_shared<PDFContentSetTransparencyGroupCommand>(use, isIsolated, isKnockout, std::move(space));
}

PDFContentCommandPointer PDFContentGroupCommands::createMakeTransparencyGroup(std::vector<PDFContentNodeReference> nodes)
{
    return std::make_shared<PDFContentMakeTransparencyGroupCommand>(std::move(nodes));
}

PDFContentCommandPointer PDFContentGroupCommands::createSetPatternFill(std::vector<PDFContentNodeReference> nodes, bool isStroking, PDFObjectReference pattern, std::optional<PDFContentColor> base)
{
    return std::make_shared<PDFContentSetPatternFillCommand>(std::move(nodes), isStroking, pattern, std::move(base));
}

PDFContentCommandPointer PDFContentGroupCommands::createSetNewShadingFill(std::vector<PDFContentNodeReference> nodes, bool isStroking, NewShading kind)
{
    return std::make_shared<PDFContentSetNewShadingFillCommand>(std::move(nodes), isStroking, kind);
}

PDFContentCommandPointer PDFContentGroupCommands::createEditShading(PDFContentNodeReference node, bool isStroking, PDFContentShadingModel model, quint64 mergeKey)
{
    return std::make_shared<PDFContentEditShadingCommand>(node, isStroking, std::move(model), false, mergeKey);
}

// ------------------------------------------------------------------------------------------------- registration

const bool PDFContentSetPatternFillCommand::s_isRegistered = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_SET_PATTERN_FILL, &PDFContentSetPatternFillCommand::fromJson);
const bool PDFContentEditShadingCommand::s_isRegistered = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_EDIT_SHADING, &PDFContentEditShadingCommand::fromJson);
const bool PDFContentMakeFormUniqueCommand::s_isRegistered =PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_MAKE_FORM_UNIQUE, &PDFContentMakeFormUniqueCommand::fromJson);
const bool PDFContentMakeTransparencyGroupCommand::s_isRegistered = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_MAKE_TRANSPARENCY_GROUP, &PDFContentMakeTransparencyGroupCommand::fromJson);
const bool PDFContentSetTransparencyGroupCommand::s_isRegistered =PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_SET_TRANSPARENCY_GROUP, &PDFContentSetTransparencyGroupCommand::fromJson);

}   // namespace pdf
