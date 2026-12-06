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

// The commands SetColor, ConvertColor and SetProduction. The contract is the head of pdfcontentcommands_color.h.

#include "pdfcontentcommands_color.h"

#include "pdfcontentcommandengine.h"
#include "pdfcontentcommands_paths.h"
#include "pdfcontentcommands_text.h"
#include "pdfcontentjson.h"
#include "pdfcontentresources.h"
#include "pdfcontenttext.h"
#include "pdfexception.h"
#include "pdffont.h"
#include "pdfparser.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <tuple>
#include <utility>

namespace pdf
{

/// How a color space is named in the JSON of a command: a device space by its name, a space of the document by the
/// name of an original entry of the /ColorSpace resources of a container ("spaceOf": a node of that container, when
/// it is not the container of the first node of the command). The reader and the writer of a color with its space
/// are the shared ones of PDFContentJson (getColorSpaceName, readColorSpace, writeColorSpace, readSpaceColor,
/// writeSpaceColor) - this file has none of its own.
using PDFContentColorCommandSpaceName = PDFContentJson::ColorSpaceName;

/// The walks of the commands of this file
class PDFContentColorCommandsHelper
{
public:
    PDFContentColorCommandsHelper() = delete;

    using Kind = PDFContentNodeKind;
    using Property = PDFContentStateProperty;
    using Json = PDFContentCommandJson;
    using Commands = PDFContentColorCommands;

    /// The rendering intent of a name (ISO 32000-2, 8.6.5.8); no value for another name
    static std::optional<RenderingIntent> getIntent(const QByteArray& name)
    {
        if (name == "AbsoluteColorimetric")
        {
            return RenderingIntent::AbsoluteColorimetric;
        }
        if (name == "RelativeColorimetric")
        {
            return RenderingIntent::RelativeColorimetric;
        }
        if (name == "Saturation")
        {
            return RenderingIntent::Saturation;
        }
        if (name == "Perceptual")
        {
            return RenderingIntent::Perceptual;
        }
        return std::nullopt;
    }

    /// The intent an object is drawn with: of its override, else of its state; RelativeColorimetric, when neither
    /// sets one (the default of ISO 32000-2, 8.6.5.8)
    static RenderingIntent getNodeIntent(const PDFContentNode& node)
    {
        const PDFContentNode::Data& data = node.getData();
        if (data.override)
        {
            auto it = data.override->properties.find(Property::RenderingIntent);
            if (it != data.override->properties.cend() && it->second.kind == PDFContentStateValue::Kind::Name)
            {
                if (const std::optional<RenderingIntent> intent = getIntent(it->second.name))
                {
                    return *intent;
                }
            }
        }

        if (data.state)
        {
            if (const std::optional<RenderingIntent> intent = getIntent(data.state->getState().getRenderingIntentName()))
            {
                return *intent;
            }
        }
        return RenderingIntent::RelativeColorimetric;
    }

    /// The nodes of a subtree, which have a color of their own (a path, which is no clipping path, a text object), or
    /// with \p isTextOnly the text objects: the node itself, or the leaves under its groups and marked contents. The
    /// walk has an explicit stack, each node once (a tree has no cycle), bounded by the nodes of the container.
    static std::vector<PDFContentNodeId> getColoredLeaves(const PDFContentContainerEditor& editor, PDFContentNodeId id, size_t maximumNodes, bool isTextOnly)
    {
        std::vector<PDFContentNodeId> result;
        std::vector<PDFContentNodePointer> stack;
        if (PDFContentNodePointer node = editor.getNode(id))
        {
            stack.push_back(std::move(node));
        }

        size_t visited = 0;
        while (!stack.empty() && visited <= maximumNodes)
        {
            const PDFContentNodePointer node = stack.back();
            stack.pop_back();
            ++visited;

            switch (node->getKind())
            {
                case Kind::Group:
                case Kind::MarkedContent:
                {
                    const std::vector<PDFContentNodePointer>& children = node->getChildren();
                    stack.insert(stack.end(), children.crbegin(), children.crend());
                    break;
                }

                case Kind::Path:
                    if (!isTextOnly && !node->getData().paint.isClippingPath())
                    {
                        result.push_back(node->getId());
                    }
                    break;

                case Kind::TextObject:
                    result.push_back(node->getId());
                    break;

                default:
                    break;
            }
        }
        return result;
    }

    /// The shows of a text object have ONE color of a paint: every show, which paints it (by its rendering mode, ISO
    /// 32000-2, 9.3.6), has the color of the first such show - the color of the effective override, else of the state
    /// of the show (PDFContentEyedropper::getPaintColor). A color operator inside of a text object sets the color of
    /// the shows behind it (8.6.8), and a conversion of the text as a whole sets one color for all of them (the wrap
    /// of R-1 suppresses the operators inside): it is right only for a text of one color. False also, when it cannot
    /// be told: the color of a show beside a readable one cannot be read, or the text has more nodes than
    /// PDFContentEyedropper::MAXIMUM_VISITED_NODES. The walk has an explicit stack, each node once.
    static bool isTextOfOneColor(const PDFContentContainer& container, const PDFContentNodePointer& text, bool isStroking)
    {
        std::optional<PDFContentStateValue> first;
        bool isUnknown = false;
        std::vector<PDFContentNodePointer> stack = { text };
        size_t visited = 0;
        while (!stack.empty())
        {
            if (++visited > PDFContentEyedropper::MAXIMUM_VISITED_NODES)
            {
                return false;
            }

            const PDFContentNodePointer node = stack.back();
            stack.pop_back();
            if (node->getKind() != Kind::TextShow)
            {
                const std::vector<PDFContentNodePointer>& children = node->getChildren();
                stack.insert(stack.end(), children.crbegin(), children.crend());
                continue;
            }

            QString ignoredText;
            const std::optional<PDFContentEyedropper::PickedColor> picked = PDFContentEyedropper::getPaintColor(container, node->getId(), isStroking, &ignoredText);
            if (!picked)
            {
                isUnknown = true;
                continue;
            }

            if (!picked->isPainted)
            {
                continue;
            }

            if (!first)
            {
                first = picked->value;
            }
            else if (!PDFContentStateValue::isEqual(*first, picked->value))
            {
                return false;
            }
        }

        return !(first && isUnknown);
    }
};

/// SetColor (contract 1 of pdfcontentcommands_color.h)
class PDFContentSetColorCommand : public PDFContentModelCommand
{
public:
    using CommandsHelper = PDFContentColorCommandsHelper;
    using Commands = PDFContentColorCommands;

    explicit PDFContentSetColorCommand(std::vector<PDFContentNodeReference> nodes, std::optional<PDFContentColor> fill, std::optional<PDFContentColor> stroke) :
        m_nodes(std::move(nodes)),
        m_fill(std::move(fill)),
        m_stroke(std::move(stroke))
    {
        if (!m_nodes.empty())
        {
            setPlace(nullptr, m_nodes.front().container);
        }
    }

    virtual QString getText() const override { return Commands::tr("Change Color of %Ln Object(s)", nullptr, int(m_nodes.size())); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_SET_COLOR; }

    virtual bool mergeWith(const PDFContentCommand& next) override
    {
        // A dragged value: the same paints of the same objects again within the merge interval
        const PDFContentSetColorCommand* other = dynamic_cast<const PDFContentSetColorCommand*>(&next);
        if (!other || other->m_nodes != m_nodes || other->m_fill.has_value() != m_fill.has_value() || other->m_stroke.has_value() != m_stroke.has_value() || !mergeResult(*other))
        {
            return false;
        }

        m_fill = other->m_fill;
        m_stroke = other->m_stroke;
        m_fillName = other->m_fillName;
        m_strokeName = other->m_strokeName;
        return true;
    }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(PDFContentCommandFactory::TYPE_SET_COLOR));
        object.insert(QLatin1String(PDFContentCommandJson::KEY_IDS), writeIds(m_nodes));

        for (const auto& item : { std::make_tuple(Commands::KEY_FILL, &m_fill, &m_fillName), std::make_tuple(Commands::KEY_STROKE, &m_stroke, &m_strokeName) })
        {
            const std::optional<PDFContentColor>& color = *std::get<1>(item);
            if (!color)
            {
                continue;
            }

            const PDFContentColorCommandSpaceName& name = *std::get<2>(item);
            object.insert(QLatin1String(std::get<0>(item)), PDFContentJson::writeSpaceColor(name, name.spaceOf.isValid() ? writeId(name.spaceOf) : QString(), color->components));
        }
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Json = PDFContentCommandJson;

        std::vector<PDFContentNodeReference> nodes;
        bool result = Json::checkKeys(object, { PDFContentJson::KEY_ID, Json::KEY_IDS, Commands::KEY_FILL, Commands::KEY_STROKE }, path, errors);
        result = Json::readNodes(object, session, path, errors, &nodes) && result;

        const PDFContentContainerKey defaultContainer = !nodes.empty() ? nodes.front().container : PDFContentContainerKey();
        std::optional<PDFContentColor> fill;
        std::optional<PDFContentColor> stroke;
        for (const auto& item : { std::make_pair(Commands::KEY_FILL, &fill), std::make_pair(Commands::KEY_STROKE, &stroke) })
        {
            if (object.contains(QLatin1String(item.first)))
            {
                *item.second = PDFContentJson::readSpaceColor(object.value(QLatin1String(item.first)), session, defaultContainer, path, item.first, errors);
                result = item.second->has_value() && result;
            }
        }

        if (!fill && !stroke && result)
        {
            Json::addError(errors, path, nullptr, Commands::tr("A fill or a stroke color is expected."));
            result = false;
        }

        return result ? Commands::createSetColor(std::move(nodes), std::move(fill), std::move(stroke)) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        if (!checkNodes(m_nodes, Commands::tr("There is no object to color."), errorText))
        {
            return false;
        }

        if (!m_fill && !m_stroke)
        {
            *errorText = Commands::tr("There is no color to set.");
            return false;
        }

        std::map<Property, PDFContentStateValue> properties;
        for (const auto& item : { std::make_pair(Property::FillColor, &m_fill), std::make_pair(Property::StrokeColor, &m_stroke) })
        {
            std::optional<PDFContentColor>& color = *item.second;
            if (!color)
            {
                continue;
            }

            if (color->space.family == PDFContentColorFamily::Pattern)
            {
                *errorText = Commands::tr("A pattern is set by the command Set Pattern Fill.");
                return false;
            }

            if (!PDFContentColorSpaces::check(&*color, errorText))
            {
                return false;
            }

            PDFContentStateValue value;
            value.kind = PDFContentStateValue::Kind::Color;
            value.color = color->toValue();
            properties[item.first] = std::move(value);
        }

        std::vector<std::pair<Work::Container*, size_t>> changed;
        if (!collectMovedNodes(work, m_nodes, Commands::tr("A part of a text cannot be colored alone."), false, &changed, errorText))
        {
            return false;
        }

        // The cell of an uncolored tiling pattern has no check here: the one check of the engine
        // (PDFContentCommandWork::checkUncoloredCells) refuses the result with its one text.

        // A path and a text get the colors into their overrides, a group and a marked content give them to their
        // leaves; an image, a shading, a use of a form and a clipping path are skipped (isNamed false)
        size_t count = 0;
        for (const auto& item : changed)
        {
            if (!work.setProperties(item.first, m_nodes[item.second].node, properties, PDFContentPaintSwitches(), true, false, 0, &count, errorText))
            {
                return false;
            }
        }

        if (count == 0)
        {
            *errorText = Commands::tr("None of the selected objects has a fill or a stroke color.");
            return false;
        }

        // The names of the spaces for the JSON, from the resources as the document has them
        const PDFContentContainerKey firstContainer = m_nodes.front().container;
        if (m_fill)
        {
            m_fillName = PDFContentJson::getColorSpaceName(work.getSession(), m_fill->space, firstContainer);
        }
        if (m_stroke)
        {
            m_strokeName = PDFContentJson::getColorSpaceName(work.getSession(), m_stroke->space, firstContainer);
        }
        for (const PDFContentColorCommandSpaceName* name : { &m_fillName, &m_strokeName })
        {
            if (name->spaceOf.isValid())
            {
                setPlace(work.getSession(), name->spaceOf.container);
            }
        }
        return true;
    }

private:
    static bool registerTypes()
    {
        return PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_SET_COLOR, &PDFContentSetColorCommand::fromJson);
    }

    static const bool s_isRegistered;

    std::vector<PDFContentNodeReference> m_nodes;
    std::optional<PDFContentColor> m_fill;
    std::optional<PDFContentColor> m_stroke;
    PDFContentColorCommandSpaceName m_fillName;
    PDFContentColorCommandSpaceName m_strokeName;
};

const bool PDFContentSetColorCommand::s_isRegistered = PDFContentSetColorCommand::registerTypes();

/// ConvertColor (contract 2 of pdfcontentcommands_color.h)
class PDFContentConvertColorCommand : public PDFContentModelCommand
{
public:
    using CommandsHelper = PDFContentColorCommandsHelper;
    using Commands = PDFContentColorCommands;

    explicit PDFContentConvertColorCommand(std::vector<PDFContentNodeReference> nodes, PDFContentColorSpace target, bool isFill, bool isStroke) :
        m_nodes(std::move(nodes)),
        m_target(std::move(target)),
        m_isFill(isFill),
        m_isStroke(isStroke)
    {
        if (!m_nodes.empty())
        {
            setPlace(nullptr, m_nodes.front().container);
        }
    }

    size_t getConvertedCount() const { return m_result.getConvertedCount(); }
    const PDFContentColorConversionResult& getConversionResult() const { return m_result; }

    virtual QString getText() const override
    {
        const size_t count = m_result.getConvertedCount() > 0 ? m_result.getConvertedCount() : m_nodes.size();
        return Commands::tr("Convert Color of %Ln Object(s)", nullptr, int(count));
    }

    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_CONVERT_COLOR; }

    // Never merged (unlike SetColor and SetProduction, whose values a user drags): each choice of a space is a step of
    // its own, Undo takes one conversion back (the notice of the card says "Undo restores the ... values")

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(PDFContentCommandFactory::TYPE_CONVERT_COLOR));
        object.insert(QLatin1String(PDFContentCommandJson::KEY_IDS), writeIds(m_nodes));
        PDFContentJson::writeColorSpace(m_targetName, m_targetName.spaceOf.isValid() ? writeId(m_targetName.spaceOf) : QString(), &object);
        object.insert(QLatin1String(Commands::KEY_FILL), m_isFill);
        object.insert(QLatin1String(Commands::KEY_STROKE), m_isStroke);
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Json = PDFContentCommandJson;

        std::vector<PDFContentNodeReference> nodes;
        bool result = Json::checkKeys(object, { PDFContentJson::KEY_ID, Json::KEY_IDS, Commands::KEY_SPACE, Commands::KEY_SPACE_OF, Commands::KEY_FILL, Commands::KEY_STROKE }, path, errors);
        result = Json::readNodes(object, session, path, errors, &nodes) && result;

        const PDFContentContainerKey defaultContainer = !nodes.empty() ? nodes.front().container : PDFContentContainerKey();
        const std::optional<PDFContentColorSpace> target = PDFContentJson::readColorSpace(object, session, defaultContainer, path, errors);
        result = target.has_value() && result;

        bool isFill = false;
        bool isStroke = false;
        for (const auto& item : { std::make_pair(Commands::KEY_FILL, &isFill), std::make_pair(Commands::KEY_STROKE, &isStroke) })
        {
            const QJsonValue value = object.value(QLatin1String(item.first));
            if (value.isBool())
            {
                *item.second = value.toBool();
            }
            else if (!value.isUndefined())
            {
                Json::addError(errors, path, item.first, PDFTranslationContext::tr("true or false is expected."));
                result = false;
            }
        }

        return result ? Commands::createConvertColor(std::move(nodes), *target, isFill, isStroke) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        using Family = PDFContentColorFamily;

        m_result = PDFContentColorConversionResult();
        m_keptTextRefusal.clear();
        if (!checkNodes(m_nodes, Commands::tr("There is no object to convert."), errorText))
        {
            return false;
        }

        if (!m_isFill && !m_isStroke)
        {
            *errorText = Commands::tr("Neither the fill nor the stroke is to be converted.");
            return false;
        }

        // The target first: a refused target is the same refusal for every object
        if (m_target.family == Family::Indexed)
        {
            *errorText = PDFContentColorConverter::tr("A color cannot be converted into an indexed color space.");
            return false;
        }
        if (!PDFContentColorConverter::isTarget(m_target) || m_target.components.empty())
        {
            *errorText = PDFContentColorConverter::tr("A color cannot be converted into this color space.");
            return false;
        }

        std::vector<std::pair<Work::Container*, size_t>> changed;
        if (!collectMovedNodes(work, m_nodes, Commands::tr("A part of a text cannot be colored alone."), false, &changed, errorText))
        {
            return false;
        }

        // The cell of an uncolored tiling pattern: the one check of the engine, as SetColor

        // Object by object, each from its own space with its own intent (never through a common space)
        size_t alreadyCount = 0;
        size_t skippedCount = 0;
        PDFContentColorConversionResult result;
        std::optional<PDFContentColorConversion> firstManaged;
        for (const auto& item : changed)
        {
            Work::Container* container = item.first;
            for (const PDFContentNodeId leafId : CommandsHelper::getColoredLeaves(*container->editor, m_nodes[item.second].node, container->nodeCount, false))
            {
                const PDFContentNodePointer leaf = container->source->getNode(leafId);
                if (!leaf)
                {
                    continue;
                }

                if (leaf->getKind() == Kind::TextObject && hasOwnColoredGlyphs(*leaf))
                {
                    // R25-7: a glyph of a Type 3 font described with d0, which sets colors of its own (ISO 32000-2,
                    // Table 111: it "specifies both its shape and its colour"), keeps them whatever the color of the
                    // text is - the text is left alone and counted as kept, never as converted
                    ++result.keptTextCount;
                    if (m_keptTextRefusal.isEmpty())
                    {
                        m_keptTextRefusal = Commands::tr("A text of a Type 3 font, whose glyphs set their own colors, cannot be converted.");
                    }
                    continue;
                }

                std::vector<PDFContentColorConversion> conversions;
                if (leaf->getKind() == Kind::TextObject && isTextOfMoreColors(*container->source, leaf))
                {
                    // Fix wave E4, decision 2: a text, whose shows have more than one color of an asked paint (8.6.8:
                    // a color operator inside of a text object sets the color of the shows behind it), is converted
                    // show by show - the text object is rewritten with each run converted from its own space
                    bool isKept = false;
                    if (!convertText(work, container, leafId, &conversions, &alreadyCount, &skippedCount, &isKept, errorText))
                    {
                        return false;
                    }
                    result.keptTextCount += isKept ? 1 : 0;
                    countConversions(conversions, &result, &firstManaged);
                    continue;
                }

                const RenderingIntent intent = CommandsHelper::getNodeIntent(*leaf);
                std::map<Property, PDFContentStateValue> properties;
                for (const bool isStroking : { false, true })
                {
                    if ((isStroking && !m_isStroke) || (!isStroking && !m_isFill))
                    {
                        continue;
                    }

                    QString ignoredText;
                    const std::optional<PDFContentEyedropper::PickedColor> picked = PDFContentEyedropper::getPaintColor(*container->source, leafId, isStroking, &ignoredText);
                    if (!picked || !picked->isPainted || picked->value.kind != PDFContentStateValue::Kind::Color || picked->value.color.isPattern())
                    {
                        // No such paint, a pattern (its colors are those of the cards of the patterns and shadings), a
                        // color, which cannot be read: left alone
                        ++skippedCount;
                        continue;
                    }

                    const std::optional<PDFContentColor> source = PDFContentColorSpaces::fromValue(work.getSession(), picked->value.color, &ignoredText);
                    if (!source || source->space.family == Family::Pattern || !source->isValid())
                    {
                        ++skippedCount;
                        continue;
                    }

                    if (source->space.isEqual(m_target))
                    {
                        ++alreadyCount;
                        continue;
                    }

                    QString convertText;
                    PDFContentColorConversion conversion;
                    const std::optional<PDFContentColor> converted = PDFContentColorConverter::convert(work.getSession(), *source, m_target, intent, &conversion, &convertText);
                    if (!converted)
                    {
                        if (convertText == PDFContentColorSpaces::tr("The color space cannot be read."))
                        {
                            // The space of this object cannot be read: left alone
                            ++skippedCount;
                            continue;
                        }

                        // A refusal of the target (an ICC profile without the color management, ...): the command
                        *errorText = convertText;
                        return false;
                    }

                    PDFContentStateValue value;
                    value.kind = PDFContentStateValue::Kind::Color;
                    value.color = converted->toValue();
                    properties[isStroking ? Property::StrokeColor : Property::FillColor] = std::move(value);
                    conversions.push_back(std::move(conversion));
                }

                if (properties.empty())
                {
                    continue;
                }

                size_t count = 0;
                if (!work.setProperties(container, leafId, properties, PDFContentPaintSwitches(), true, false, 0, &count, errorText))
                {
                    return false;
                }

                countConversions(conversions, &result, &firstManaged);
            }
        }

        if (firstManaged)
        {
            result.first = *firstManaged;
        }
        m_result = result;

        if (m_result.getConvertedCount() == 0)
        {
            if (alreadyCount > 0 && skippedCount == 0 && result.keptTextCount == 0)
            {
                // Every paint is in the target space already: the model is what the command asks for
                *errorText = Commands::tr("The colors are in this color space already.");
                setRefusedAsUnchanged(true);
                return false;
            }

            if (result.keptTextCount > 0)
            {
                // The refusal of the first kept text (convertText, the Type 3 glyphs of R25-7)
                *errorText = m_keptTextRefusal;
                return false;
            }

            *errorText = Commands::tr("None of the selected objects has a color, which can be converted.");
            return false;
        }

        m_targetName = PDFContentJson::getColorSpaceName(work.getSession(), m_target, m_nodes.front().container);
        if (m_targetName.spaceOf.isValid())
        {
            setPlace(work.getSession(), m_targetName.spaceOf.container);
        }
        return true;
    }

private:
    static bool registerTypes()
    {
        return PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_CONVERT_COLOR, &PDFContentConvertColorCommand::fromJson);
    }

    /// The shows of the text have more than one color of a paint the command converts (isTextOfOneColor)
    bool isTextOfMoreColors(const PDFContentContainer& container, const PDFContentNodePointer& text) const
    {
        return (m_isFill && !CommandsHelper::isTextOfOneColor(container, text, false)) || (m_isStroke && !CommandsHelper::isTextOfOneColor(container, text, true));
    }

    /// The most tokens of a glyph description read by isOwnColoredGlyph; a longer one counts as colored
    static constexpr size_t MAXIMUM_GLYPH_TOKENS = 100000;

    /// R25-7: a glyph description of a Type 3 font, whose colors are its own (ISO 32000-2, 9.6.4, Table 111): it
    /// begins with d0 (it "specifies both its shape and its colour"; with d1 the color operators are ignored, 8.6.8)
    /// and sets a color (g, G, rg, RG, k, K, cs, CS, sc, SC, scn, SCN) or paints content, which may have colors of its
    /// own (Do, sh, an inline image). A d0 glyph without these paints with the color of the text it inherits. A
    /// description, which cannot be read or has more than MAXIMUM_GLYPH_TOKENS tokens, counts as colored (its colors
    /// are not known, so the text is left alone).
    static bool isOwnColoredGlyph(const QByteArray& description)
    {
        static const std::set<QByteArray> s_colorOperators = { "g", "G", "rg", "RG", "k", "K", "cs", "CS", "sc", "SC", "scn", "SCN", "Do", "sh", "BI" };
        try
        {
            PDFLexicalAnalyzer analyzer(description.constData(), description.constData() + description.size());
            bool isFirstOperator = true;
            for (size_t tokens = 0; tokens < MAXIMUM_GLYPH_TOKENS; ++tokens)
            {
                const PDFLexicalAnalyzer::Token token = analyzer.fetch();
                if (token.type == PDFLexicalAnalyzer::TokenType::EndOfFile)
                {
                    return false;
                }
                if (token.type != PDFLexicalAnalyzer::TokenType::Command)
                {
                    continue;
                }

                const QByteArray command = token.data.toByteArray();
                if (isFirstOperator)
                {
                    if (command != "d0")
                    {
                        return false;
                    }
                    isFirstOperator = false;
                    continue;
                }
                if (s_colorOperators.count(command))
                {
                    return true;
                }
            }
        }
        catch (const PDFException&)
        {
            return true;
        }
        return true;
    }

    /// R25-7: a show of the text object (also inside of a marked content in it) shows a glyph of a Type 3 font, whose
    /// colors are its own (isOwnColoredGlyph; each glyph of a font read once). The walk is bounded by the text object
    /// (a tree); a show without laid-out glyphs asks every glyph description of its font.
    static bool hasOwnColoredGlyphs(const PDFContentNode& text)
    {
        std::map<std::pair<const PDFFont*, int>, bool> known;
        auto isColored = [&known](const PDFType3Font* font, int code)
        {
            auto it = known.find(std::make_pair(font, code));
            if (it == known.cend())
            {
                const QByteArray* description = font->getContentStream(code);
                it = known.emplace(std::make_pair(font, code), description && isOwnColoredGlyph(*description)).first;
            }
            return it->second;
        };

        std::vector<const PDFContentNode*> stack = { &text };
        while (!stack.empty())
        {
            const PDFContentNode* node = stack.back();
            stack.pop_back();

            const PDFContentNode::Data& data = node->getData();
            if (node->getKind() == Kind::TextShow && data.textState.font && data.textState.font->getFontType() == FontType::Type3)
            {
                const PDFType3Font* font = dynamic_cast<const PDFType3Font*>(data.textState.font.get());
                if (!font)
                {
                    continue;
                }
                if (data.textItems.empty())
                {
                    for (const auto& item : font->getContentStreams())
                    {
                        if (isColored(font, item.first))
                        {
                            return true;
                        }
                    }
                }
                for (const PDFContentTextItem& item : data.textItems)
                {
                    if (item.kind == PDFContentTextItem::Kind::Glyph && isColored(font, int(item.code)))
                    {
                        return true;
                    }
                }
            }

            for (const PDFContentNodePointer& child : node->getChildren())
            {
                if (child)
                {
                    stack.push_back(child.get());
                }
            }
        }
        return false;
    }

    /// Who converted each paint (the notice of the card names it)
    static void countConversions(const std::vector<PDFContentColorConversion>& conversions, PDFContentColorConversionResult* result, std::optional<PDFContentColorConversion>* firstManaged)
    {
        for (const PDFContentColorConversion& conversion : conversions)
        {
            switch (conversion.method)
            {
                case PDFContentColorConversion::Method::ColorManagement:
                    ++result->managedCount;
                    if (!*firstManaged)
                    {
                        *firstManaged = conversion;
                    }
                    result->isSourceProfileMixed = result->isSourceProfileMixed || !(conversion.sourceProfile == (*firstManaged)->sourceProfile);
                    result->isIntentMixed = result->isIntentMixed || conversion.intent != (*firstManaged)->intent;
                    break;

                case PDFContentColorConversion::Method::Copied:
                    ++result->copiedCount;
                    break;

                case PDFContentColorConversion::Method::Formulas:
                case PDFContentColorConversion::Method::None:
                    ++result->formulaCount;
                    break;
            }

            if (result->first.method == PDFContentColorConversion::Method::None)
            {
                result->first = conversion;
            }
        }
    }

    /// ConvertColor of a text of more colors (fix wave E4, decision 2; contract 2, "A text of more colors"): the text is
    /// rewritten by PDFContentTextCommands::rewriteRunColors, every run, which paints an asked paint (its rendering
    /// mode, ISO 32000-2, 9.3.6, Table 104), converted from its own space with its own intent; a run of a pattern, of
    /// a color, which cannot be read, or already in the target space keeps its color. A paint of the text counts ONCE
    /// in \p conversions (the conversion of its first converted run; the color management first). A text, which cannot
    /// be edited (PDFContentTextModel::isEditable), is kept: \p isKept, the refusal with the reason in m_keptTextRefusal.
    /// \returns false with \p errorText: the command is refused (a refusal of the target, of the rewrite)
    bool convertText(Work& work,
                     Work::Container* container,
                     PDFContentNodeId textId,
                     std::vector<PDFContentColorConversion>* conversions,
                     size_t* alreadyCount,
                     size_t* skippedCount,
                     bool* isKept,
                     QString* errorText)
    {
        using Family = PDFContentColorFamily;

        const PDFContentTextModel model = PDFContentTextModel::create(*container->source, textId);
        if (!model.isEditable())
        {
            *isKept = true;
            if (m_keptTextRefusal.isEmpty())
            {
                // The reason is a sentence of its own with its full stop (PDFContentTextModel::getEditabilityText)
                m_keptTextRefusal = Commands::tr("A text of several colors cannot be converted, because it cannot be edited. %1").arg(PDFContentTextModel::getEditabilityText(model.getEditability()));
            }
            return true;
        }

        PDFContentEditSession* session = work.getSession();
        const PDFContentOperationList& operations = container->editor->getOperations();
        std::map<bool, std::vector<PDFContentColorConversion>> runConversions;
        std::map<bool, size_t> runsAlready;
        std::map<bool, size_t> runsSkipped;
        auto colorOf = [&](const PDFContentTextRun& run, bool isStroking, std::optional<PDFContentTextCommands::RunColor>* color, QString* text) -> bool
        {
            const int mode = int(run.state->getState().getTextRenderingMode());
            const bool isPainted = isStroking ? (mode == 1 || mode == 2 || mode == 5 || mode == 6) : (mode == 0 || mode == 2 || mode == 4 || mode == 6);
            if (!isPainted)
            {
                return true;
            }

            QString ignoredText;
            PDFContentStateValue value;
            const PDFContentCommandState state{ run.state, run.symbolicState };
            if (!PDFContentCommandHelper::makeColorValue(isStroking, state, operations, &value, &ignoredText) || value.color.isPattern())
            {
                ++runsSkipped[isStroking];
                return true;
            }

            const std::optional<PDFContentColor> source = PDFContentColorSpaces::fromValue(session, value.color, &ignoredText);
            if (!source || source->space.family == Family::Pattern || !source->isValid())
            {
                ++runsSkipped[isStroking];
                return true;
            }
            if (source->space.isEqual(m_target))
            {
                ++runsAlready[isStroking];
                return true;
            }

            const std::optional<RenderingIntent> runIntent = CommandsHelper::getIntent(run.state->getState().getRenderingIntentName());
            const RenderingIntent intent = runIntent.value_or(RenderingIntent::RelativeColorimetric);
            QString convertText;
            PDFContentColorConversion conversion;
            const std::optional<PDFContentColor> converted = PDFContentColorConverter::convert(session, *source, m_target, intent, &conversion, &convertText);
            if (!converted)
            {
                if (convertText == PDFContentColorSpaces::tr("The color space cannot be read."))
                {
                    ++runsSkipped[isStroking];
                    return true;
                }
                *text = convertText;
                return false;
            }

            PDFContentTextCommands::RunColor runColor;
            runColor.value = converted->toValue();
            runColor.displayColor = PDFContentColorSpaces::getDisplayColor(session, *converted, intent);
            runColor.space = PDFContentColorSpaces::createProcessorSpace(session, converted->space);
            if (!runColor.space || !runColor.displayColor.isValid())
            {
                *text = PDFContentColorConverter::tr("A color cannot be converted into this color space.");
                return false;
            }
            *color = std::move(runColor);
            runConversions[isStroking].push_back(conversion);
            return true;
        };

        bool isChanged = false;
        if (!PDFContentTextCommands::rewriteRunColors(work, PDFContentNodeReference{ container->source->getKey(), textId }, m_isFill, m_isStroke, colorOf, &isChanged, errorText))
        {
            return false;
        }

        // One paint per asked paint of the text: converted (by its first conversion, the color management first), in
        // the target space already, or left alone
        for (const bool isStroking : { false, true })
        {
            if ((isStroking && !m_isStroke) || (!isStroking && !m_isFill))
            {
                continue;
            }

            const std::vector<PDFContentColorConversion>& paintConversions = runConversions[isStroking];
            if (!paintConversions.empty())
            {
                auto it = std::find_if(paintConversions.cbegin(), paintConversions.cend(), [](const PDFContentColorConversion& conversion) { return conversion.method == PDFContentColorConversion::Method::ColorManagement; });
                conversions->push_back(it != paintConversions.cend() ? *it : paintConversions.front());
            }
            else if (runsAlready[isStroking] > 0 && runsSkipped[isStroking] == 0)
            {
                ++*alreadyCount;
            }
            else
            {
                ++*skippedCount;
            }
        }
        return true;
    }

    static const bool s_isRegistered;

    std::vector<PDFContentNodeReference> m_nodes;
    PDFContentColorSpace m_target;
    bool m_isFill = true;
    bool m_isStroke = false;
    PDFContentColorCommandSpaceName m_targetName;
    PDFContentColorConversionResult m_result;
    QString m_keptTextRefusal;  ///< The refusal with the reason of the first kept text (keptTextCount), when nothing was converted
};

const bool PDFContentConvertColorCommand::s_isRegistered = PDFContentConvertColorCommand::registerTypes();

/// SetProduction (contract 3 of pdfcontentcommands_color.h)
class PDFContentSetProductionCommand : public PDFContentModelCommand
{
public:
    using CommandsHelper = PDFContentColorCommandsHelper;
    using Commands = PDFContentColorCommands;

    explicit PDFContentSetProductionCommand(std::vector<PDFContentNodeReference> nodes, PDFContentProduction production) :
        m_nodes(std::move(nodes)),
        m_production(std::move(production))
    {
        if (!m_nodes.empty())
        {
            setPlace(nullptr, m_nodes.front().container);
        }
    }

    virtual QString getText() const override { return Commands::tr("Change Print Production of %Ln Object(s)", nullptr, int(m_nodes.size())); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_SET_PRODUCTION; }

    virtual bool mergeWith(const PDFContentCommand& next) override
    {
        const PDFContentSetProductionCommand* other = dynamic_cast<const PDFContentSetProductionCommand*>(&next);
        if (!other || other->m_nodes != m_nodes || !isSameFields(other->m_production) || !mergeResult(*other))
        {
            return false;
        }

        m_production = other->m_production;
        return true;
    }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(PDFContentCommandFactory::TYPE_SET_PRODUCTION));
        object.insert(QLatin1String(PDFContentCommandJson::KEY_IDS), writeIds(m_nodes));
        if (m_production.overprintFilling)
        {
            object.insert(QLatin1String(Commands::KEY_OVERPRINT_FILL), *m_production.overprintFilling);
        }
        if (m_production.overprintStroking)
        {
            object.insert(QLatin1String(Commands::KEY_OVERPRINT_STROKE), *m_production.overprintStroking);
        }
        if (m_production.overprintMode)
        {
            object.insert(QLatin1String(Commands::KEY_OVERPRINT_MODE), qint64(*m_production.overprintMode));
        }
        if (m_production.renderingIntent)
        {
            object.insert(QLatin1String(Commands::KEY_INTENT), QString::fromLatin1(*m_production.renderingIntent));
        }
        if (m_production.textKnockout)
        {
            object.insert(QLatin1String(Commands::KEY_TEXT_KNOCKOUT), *m_production.textKnockout);
        }
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Json = PDFContentCommandJson;

        std::vector<PDFContentNodeReference> nodes;
        bool result = Json::checkKeys(object, { PDFContentJson::KEY_ID, Json::KEY_IDS, Commands::KEY_OVERPRINT_FILL, Commands::KEY_OVERPRINT_STROKE, Commands::KEY_OVERPRINT_MODE,
                                                Commands::KEY_INTENT, Commands::KEY_TEXT_KNOCKOUT }, path, errors);
        result = Json::readNodes(object, session, path, errors, &nodes) && result;

        PDFContentProduction production;
        for (const auto& item : { std::make_pair(Commands::KEY_OVERPRINT_FILL, &production.overprintFilling), std::make_pair(Commands::KEY_OVERPRINT_STROKE, &production.overprintStroking),
                                  std::make_pair(Commands::KEY_TEXT_KNOCKOUT, &production.textKnockout) })
        {
            const QJsonValue value = object.value(QLatin1String(item.first));
            if (value.isBool())
            {
                *item.second = value.toBool();
            }
            else if (!value.isUndefined())
            {
                Json::addError(errors, path, item.first, PDFTranslationContext::tr("true or false is expected."));
                result = false;
            }
        }

        if (object.contains(QLatin1String(Commands::KEY_OVERPRINT_MODE)))
        {
            PDFInteger mode = 0;
            if (Json::readInteger(object.value(QLatin1String(Commands::KEY_OVERPRINT_MODE)), 0, 1, &mode))
            {
                production.overprintMode = mode;
            }
            else
            {
                Json::addError(errors, path, Commands::KEY_OVERPRINT_MODE, Commands::tr("The overprint mode is 0 or 1."));
                result = false;
            }
        }

        if (object.contains(QLatin1String(Commands::KEY_INTENT)))
        {
            const QJsonValue value = object.value(QLatin1String(Commands::KEY_INTENT));
            if (value.isString() && CommandsHelper::getIntent(value.toString().toLatin1()))
            {
                production.renderingIntent = value.toString().toLatin1();
            }
            else
            {
                Json::addError(errors, path, Commands::KEY_INTENT, Commands::tr("The rendering intent is not one of the four intents of PDF."));
                result = false;
            }
        }

        return result ? Commands::createSetProduction(std::move(nodes), std::move(production)) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        if (!checkNodes(m_nodes, Commands::tr("There is no object to change."), errorText))
        {
            return false;
        }

        if (m_production.isEmpty())
        {
            *errorText = PDFTranslationContext::tr("There is no property to set.");
            return false;
        }

        if (m_production.overprintMode && *m_production.overprintMode != 0 && *m_production.overprintMode != 1)
        {
            *errorText = Commands::tr("The overprint mode is 0 or 1.");
            return false;
        }

        if (m_production.renderingIntent && !CommandsHelper::getIntent(*m_production.renderingIntent))
        {
            *errorText = Commands::tr("The rendering intent is not one of the four intents of PDF.");
            return false;
        }

        // ISO 32000-2, 8.4.5 (Table 57: /OP, /op, /OPM, /TK), 8.6.5.8 (ri)
        std::map<Property, PDFContentStateValue> properties;
        auto setBoolean = [&properties](Property property, bool boolean)
        {
            PDFContentStateValue value;
            value.kind = PDFContentStateValue::Kind::Boolean;
            value.boolean = boolean;
            properties[property] = std::move(value);
        };

        if (m_production.overprintFilling)
        {
            setBoolean(Property::OverprintFilling, *m_production.overprintFilling);
        }
        if (m_production.overprintStroking)
        {
            setBoolean(Property::OverprintStroking, *m_production.overprintStroking);
        }
        if (m_production.overprintMode)
        {
            PDFContentStateValue value;
            value.kind = PDFContentStateValue::Kind::Integer;
            value.integer = *m_production.overprintMode;
            properties[Property::OverprintMode] = std::move(value);
        }
        if (m_production.renderingIntent)
        {
            PDFContentStateValue value;
            value.kind = PDFContentStateValue::Kind::Name;
            value.name = *m_production.renderingIntent;
            properties[Property::RenderingIntent] = std::move(value);
        }

        std::vector<std::pair<Work::Container*, size_t>> changed;
        if (!collectMovedNodes(work, m_nodes, Commands::tr("A part of a text cannot be changed alone."), false, &changed, errorText))
        {
            return false;
        }

        // Every leaf, which paints (a path, a text, an image, a shading, a use of a form)
        size_t count = 0;
        if (!properties.empty())
        {
            for (const auto& item : changed)
            {
                if (!work.setProperties(item.first, m_nodes[item.second].node, properties, PDFContentPaintSwitches(), false, false, 0, &count, errorText))
                {
                    return false;
                }
            }
        }

        // The text knockout: text objects only (ISO 32000-2, 9.3.8), the wrap around BT ... ET
        size_t textCount = 0;
        if (m_production.textKnockout)
        {
            std::map<Property, PDFContentStateValue> knockout;
            knockout[Property::TextKnockout].kind = PDFContentStateValue::Kind::Boolean;
            knockout[Property::TextKnockout].boolean = *m_production.textKnockout;

            for (const auto& item : changed)
            {
                for (const PDFContentNodeId textId : CommandsHelper::getColoredLeaves(*item.first->editor, m_nodes[item.second].node, item.first->nodeCount, true))
                {
                    if (!work.setProperties(item.first, textId, knockout, PDFContentPaintSwitches(), false, false, 0, &textCount, errorText))
                    {
                        return false;
                    }
                }
            }

            if (textCount == 0 && properties.empty())
            {
                *errorText = Commands::tr("Text knockout applies to text only.");
                return false;
            }
        }

        if (count + textCount == 0)
        {
            *errorText = PDFTranslationContext::tr("The objects hold nothing, which this change could change.");
            return false;
        }
        return true;
    }

private:
    bool isSameFields(const PDFContentProduction& other) const
    {
        return other.overprintFilling.has_value() == m_production.overprintFilling.has_value() &&
               other.overprintStroking.has_value() == m_production.overprintStroking.has_value() &&
               other.overprintMode.has_value() == m_production.overprintMode.has_value() &&
               other.renderingIntent.has_value() == m_production.renderingIntent.has_value() &&
               other.textKnockout.has_value() == m_production.textKnockout.has_value();
    }

    static bool registerTypes()
    {
        return PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_SET_PRODUCTION, &PDFContentSetProductionCommand::fromJson);
    }

    static const bool s_isRegistered;

    std::vector<PDFContentNodeReference> m_nodes;
    PDFContentProduction m_production;
};

const bool PDFContentSetProductionCommand::s_isRegistered = PDFContentSetProductionCommand::registerTypes();

PDFContentCommandPointer PDFContentColorCommands::createSetColor(std::vector<PDFContentNodeReference> nodes, std::optional<PDFContentColor> fill, std::optional<PDFContentColor> stroke)
{
    return std::make_shared<PDFContentSetColorCommand>(std::move(nodes), std::move(fill), std::move(stroke));
}

PDFContentCommandPointer PDFContentColorCommands::createConvertColor(std::vector<PDFContentNodeReference> nodes, PDFContentColorSpace target, bool isFill, bool isStroke)
{
    return std::make_shared<PDFContentConvertColorCommand>(std::move(nodes), std::move(target), isFill, isStroke);
}

PDFContentCommandPointer PDFContentColorCommands::createSetProduction(std::vector<PDFContentNodeReference> nodes, PDFContentProduction production)
{
    return std::make_shared<PDFContentSetProductionCommand>(std::move(nodes), std::move(production));
}

size_t PDFContentColorCommands::getConvertedCount(const PDFContentCommandPointer& command)
{
    const PDFContentConvertColorCommand* convert = dynamic_cast<const PDFContentConvertColorCommand*>(command.get());
    return convert ? convert->getConvertedCount() : 0;
}

PDFContentColorConversionResult PDFContentColorCommands::getConversionResult(const PDFContentCommandPointer& command)
{
    const PDFContentConvertColorCommand* convert = dynamic_cast<const PDFContentConvertColorCommand*>(command.get());
    return convert ? convert->getConversionResult() : PDFContentColorConversionResult();
}

}   // namespace pdf
