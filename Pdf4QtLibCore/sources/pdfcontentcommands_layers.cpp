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

#include "pdfcontentcommands_layers.h"

#include "pdfcontentcommandengine.h"
#include "pdfcontentjson.h"
#include "pdfcontentstreamtext.h"
#include "pdfoptionalcontentwriter.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>

#include <algorithm>
#include <limits>
#include <map>
#include <set>
#include <utility>

namespace pdf
{

// The contract is the head of pdfcontentcommands_layers.h (contracts 5 and 6) and of pdfcontentlayers.h (contract 4).

/// The functions the commands of the layers share
class PDFContentLayerCommandsHelper
{
public:
    PDFContentLayerCommandsHelper() = delete;

    using Work = PDFContentCommandWork;
    using Kind = PDFContentNodeKind;
    using Json = PDFContentCommandJson;

    /// The layers model of the session; nullptr with the text, while it is not read
    static PDFContentLayersModelPointer getModel(const Work& work, QString* errorText)
    {
        PDFContentLayersModelPointer model = work.getLayers();
        if (!model)
        {
            *errorText = PDFContentLayerCommands::tr("The layers of the document are still being read.");
        }
        return model;
    }

    /// The objects the change of the model replaces (PDFOptionalContentWriter) given to the work, then the model
    static bool applyModel(Work& work,
                           const PDFContentLayersModel& before,
                           const PDFContentLayersModelPointer& after,
                           PDFObjectReference deletedGroup,
                           const PDFContentLayerUsage* usage,
                           QString* errorText)
    {
        std::map<PDFObjectReference, PDFObject> objects;
        if (!PDFOptionalContentWriter::write(work.getSession(), before, *after, &objects, errorText))
        {
            return false;
        }

        if (usage && deletedGroup.isValid() && !PDFOptionalContentWriter::writeDeletedUses(work.getSession(), deletedGroup, *usage, &objects, errorText))
        {
            return false;
        }

        for (const auto& item : objects)
        {
            if (!work.replaceObject(item.first, item.second, errorText))
            {
                return false;
            }
        }

        return work.setLayers(after, errorText);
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

    static void setUnchanged(PDFContentCommand* command, QString* errorText)
    {
        Q_UNUSED(command);
        *errorText = PDFTranslationContext::tr("There is nothing to change.");
    }

    // ---- JSON ----

    /// A layer of a script ("layer:12", "layer:new1", "none" when \p isNoneAllowed)
    static bool readLayer(const QJsonObject& object,
                          const char* key,
                          const PDFContentEditSession* session,
                          const QString& path,
                          bool isNoneAllowed,
                          std::vector<QString>* errors,
                          PDFObjectReference* layer,
                          QString* text)
    {
        const QJsonValue value = object.value(QLatin1String(key));
        if (!value.isString())
        {
            Json::addError(errors, path, key, PDFContentLayerCommands::tr("A layer (\"layer:<number>\", \"layer:new<number>\" or \"none\") is expected."));
            return false;
        }

        const PDFContentLayersModelPointer model = session ? session->getLayers() : nullptr;
        if (!model)
        {
            Json::addError(errors, path, key, PDFContentLayerCommands::tr("The layers of the document are not read."));
            return false;
        }

        const std::optional<PDFObjectReference> reference = model->parseLayerText(value.toString());
        if (!reference || (!reference->isValid() && !isNoneAllowed))
        {
            Json::addError(errors, path, key, PDFContentLayerCommands::tr("The layer does not exist."));
            return false;
        }

        *layer = *reference;
        *text = value.toString();
        return true;
    }

    static QString getUsageStateText(PDFContentLayerUsageState state)
    {
        switch (state)
        {
            case PDFContentLayerUsageState::On:
                return QStringLiteral("on");
            case PDFContentLayerUsageState::Off:
                return QStringLiteral("off");
            case PDFContentLayerUsageState::Unset:
                break;
        }
        return QStringLiteral("unset");
    }

    static bool readUsageState(const QJsonObject& object, const char* key, const QString& path, std::vector<QString>* errors, std::optional<PDFContentLayerUsageState>* state)
    {
        if (!object.contains(QLatin1String(key)))
        {
            return true;
        }

        const QString text = object.value(QLatin1String(key)).toString();
        if (text == QLatin1String("on"))
        {
            *state = PDFContentLayerUsageState::On;
        }
        else if (text == QLatin1String("off"))
        {
            *state = PDFContentLayerUsageState::Off;
        }
        else if (text == QLatin1String("unset"))
        {
            *state = PDFContentLayerUsageState::Unset;
        }
        else
        {
            Json::addError(errors, path, key, PDFContentLayerCommands::tr("One of \"on\", \"off\" and \"unset\" is expected."));
            return false;
        }
        return true;
    }

    static bool readBoolean(const QJsonObject& object, const char* key, const QString& path, std::vector<QString>* errors, std::optional<bool>* value)
    {
        if (!object.contains(QLatin1String(key)))
        {
            return true;
        }
        if (!object.value(QLatin1String(key)).isBool())
        {
            Json::addError(errors, path, key, PDFContentLayerCommands::tr("A boolean value is expected."));
            return false;
        }
        *value = object.value(QLatin1String(key)).toBool();
        return true;
    }

    static bool readName(const QJsonObject& object, const QString& path, std::vector<QString>* errors, QString* name)
    {
        const QJsonValue value = object.value(QLatin1String(PDFContentLayerCommands::KEY_NAME));
        if (!value.isString())
        {
            Json::addError(errors, path, PDFContentLayerCommands::KEY_NAME, PDFContentLayerCommands::tr("The name of the layer is expected."));
            return false;
        }
        *name = value.toString();
        return true;
    }

    // ---- the content ----

    /// A marked content of a layer, which the command may dissolve or change (closed, not a sequence of the structure)
    static bool isLayerWrapper(const PDFContentContainer& container, const PDFContentNode& node)
    {
        return node.getKind() == Kind::MarkedContent && node.getData().optionalContent.isValid() && !node.getData().mcid && !container.isUnclosed(node.getId());
    }

    /// The marked contents of a layer in a container, in the order of the content (a node before its children)
    static std::vector<PDFContentNodeId> getWrappers(const PDFContentContainer& container, PDFObjectReference layer)
    {
        std::vector<PDFContentNodeId> result;
        std::vector<PDFContentNodePointer> stack = { container.getRoot() };
        while (!stack.empty())
        {
            const PDFContentNodePointer node = std::move(stack.back());
            stack.pop_back();
            if (!node)
            {
                continue;
            }

            if (isLayerWrapper(container, *node) && node->getData().optionalContent == layer)
            {
                result.push_back(node->getId());
            }

            const std::vector<PDFContentNodePointer>& children = node->getChildren();
            stack.insert(stack.end(), children.crbegin(), children.crend());
        }
        return result;
    }

    /// The operation "/OC /<name> BDC" of a layer, its name of /Properties in the resources of the container
    static bool createLayerOperation(Work& work, Work::Container* container, PDFObjectReference layer, QByteArray* name, PDFContentOperationSpan* prefix, QString* errorText)
    {
        *name = container->editor->getResources().addObject(PDFContentResourceCategory::Properties, "MC", PDFObject::createReference(layer));
        if (name->isEmpty())
        {
            *errorText = PDFContentLayerCommands::tr("The layer cannot be named in the resources of the content.");
            return false;
        }

        QByteArray bytes = PDFContentStreamText::formatName("OC");
        bytes.append(' ');
        bytes.append(PDFContentStreamText::formatName(*name));
        bytes.append(" BDC");

        std::vector<PDFContentResourceName> resourceNames = { PDFContentResourceName{ PDFContentResourceCategory::Properties, *name } };
        *prefix = PDFContentOperationSpan{ work.appendOperation(container, PDFContentCommandHelper::createOperation(PDFContentOperator::MarkedContentBeginWithProperties, bytes, std::move(resourceNames))), 1 };
        return true;
    }

    /// A new marked content of a layer (no children) at a place
    static bool insertLayerWrapper(Work& work,
                                   Work::Container* container,
                                   PDFObjectReference layer,
                                   PDFContentNodeId parentId,
                                   PDFInteger index,
                                   const PDFContentCommandState& state,
                                   PDFContentNodeId* wrapperId,
                                   QString* errorText)
    {
        PDFContentNode::Data data;
        data.kind = Kind::MarkedContent;
        data.id = work.getSession()->allocateNodeId();
        data.state = state.resolved;
        data.symbolicState = state.symbolic;
        data.tag = "OC";
        data.properties = PDFObject::createReference(layer);
        data.optionalContent = layer;
        if (!createLayerOperation(work, container, layer, &data.propertiesName, &data.prefix, errorText))
        {
            return false;
        }
        data.suffix = PDFContentOperationSpan{ work.appendOperation(container, PDFContentCommandHelper::createOperation(PDFContentOperator::MarkedContentEnd, "EMC")), 1 };

        *wrapperId = data.id;
        return work.insertNode(container, std::move(data), parentId, index, errorText);
    }

    /// The state of the place of a node (its own state: BDC and EMC change no state)
    static PDFContentCommandState getNodeState(const Work::Container* container, PDFContentNodeId id)
    {
        const PDFContentNode::Data* data = container->editor->getNodeData(id);
        return data ? PDFContentCommandState{ data->state, data->symbolicState } : PDFContentCommandState();
    }

    /// The node is content (not a state run) - read through the editor
    static bool isContent(const Work::Container* container, PDFContentNodeId id)
    {
        return Work::hasContent(container, id);
    }

    // ---- the content of a deleted layer (contract 6, DeleteContent) ----

    /// Replaces a show of a text by a move of the same length: "[n] TJ" (ISO 32000-2, 9.4.3, Table 107: a number of
    /// TJ moves Tm by -n / 1000 * Tfs * Th; 9.4.4), so the glyphs are gone and the text after them stays where it was
    /// (8.11.3.1: the text position is updated even for hidden optional content). ' keeps its T*, " its Tw, Tc and T*
    /// (Table 107). Refused for a show without a known width (a glyph without a width, the vertical writing mode, no
    /// font: PDFContentNode::Data::isTextComplete) and for a show, whose move cannot be written by a number.
    static bool removeShow(Work& work, Work::Container* container, PDFContentNodeId id, QString* errorText)
    {
        using Operator = PDFContentOperator;

        const PDFContentNodePointer node = container->editor->getNode(id);
        if (!node)
        {
            return true;
        }

        PDFContentNode::Data data = node->getData();
        const QString refusal = PDFContentLayerCommands::tr("A part of a text of the layer has no known width, so it cannot be deleted without moving the rest of the text.");
        const PDFContentOperationList& operations = container->editor->getOperations();
        if (!data.isTextComplete || !data.textState.font || data.prefix.count != 1 || data.prefix.first >= operations.getCount())
        {
            *errorText = refusal;
            return false;
        }

        PDFReal move = 0.0;
        for (const PDFContentTextItem& textItem : data.textItems)
        {
            move += textItem.advance;
        }

        // tx = -n / 1000 * Tfs * Th
        const PDFReal scale = data.textState.fontSize * data.textState.horizontalScaling / 100.0;
        PDFReal number = 0.0;
        if (move != 0.0)
        {
            number = scale != 0.0 ? -move * 1000.0 / scale : std::numeric_limits<PDFReal>::infinity();
            if (!PDFContentStreamText::isNumberWritable(number))
            {
                *errorText = refusal;
                return false;
            }
        }

        const PDFContentOperation& show = operations.getOperation(data.prefix.first);
        std::vector<std::pair<Operator, QByteArray>> replacement;
        switch (show.getOperator())
        {
            case Operator::TextShowTextString:
            case Operator::TextShowTextIndividualSpacing:
                break;

            case Operator::TextNextLineShowText:
                replacement.emplace_back(Operator::TextMoveByLeading, QByteArray("T*"));
                break;

            case Operator::TextSetSpacingAndShowText:
            {
                const PDFContentOperation::Operands& operands = show.getOperands();
                const auto isNumber = [](const PDFLexicalAnalyzer::Token& token)
                {
                    return token.type == PDFLexicalAnalyzer::TokenType::Integer || token.type == PDFLexicalAnalyzer::TokenType::Real;
                };
                if (operands.size() != 3 || !isNumber(operands[0]) || !isNumber(operands[1]))
                {
                    *errorText = refusal;
                    return false;
                }
                replacement.emplace_back(Operator::TextSetWordSpacing, PDFContentStreamText::formatNumber(operands[0].data.toDouble()) + " Tw");
                replacement.emplace_back(Operator::TextSetCharacterSpacing, PDFContentStreamText::formatNumber(operands[1].data.toDouble()) + " Tc");
                replacement.emplace_back(Operator::TextMoveByLeading, QByteArray("T*"));
                break;
            }

            default:
                *errorText = refusal;
                return false;
        }
        replacement.emplace_back(Operator::TextShowTextIndividualSpacing, "[" + PDFContentStreamText::formatNumber(number) + "] TJ");

        // The operations of one node are a span of the pool: appended one after another
        const size_t first = work.appendOperation(container, PDFContentCommandHelper::createOperation(replacement.front().first, replacement.front().second));
        for (size_t i = 1; i < replacement.size(); ++i)
        {
            work.appendOperation(container, PDFContentCommandHelper::createOperation(replacement[i].first, replacement[i].second));
        }

        PDFContentTextItem spacer;
        spacer.kind = PDFContentTextItem::Kind::Spacer;
        spacer.adjustment = number;
        spacer.advance = move;
        if (!data.textItems.empty())
        {
            spacer.textMatrix = data.textItems.front().textMatrix;
        }

        data.prefix = PDFContentOperationSpan{ first, replacement.size() };
        data.textItems = { spacer };
        data.boundingBox = QRectF();
        work.setNodeData(container, id, std::move(data));
        return true;
    }

    /// The change of one loaded container by DeleteLayer (contract 6, "Out", step 3) and by the batches of the run
    /// (RemoveLayerContent): with DeleteContent the shows of the layer inside of texts become moves and its objects are
    /// deleted as Delete deletes them (R-3; a sequence of the structure without content leaves it); then every wrapper
    /// of the layer is dissolved, the inner ones first (what is left in it stays at its place). A container, which is
    /// read-only or not loaded, is left alone. The content of the layer is PDFContentLayers::getContentOfLayer (the
    /// one rule of "the objects of a layer", contract 4) with \p original and \p goneLayers.
    ///  R25-4: with \p previousGoneLayers (a layer deleted with its content by an EARLIER command, \p mode
    /// DeleteContent) only the content, which belongs to the layer with \p goneLayers and did not with
    /// \p previousGoneLayers, is deleted - the content of a membership dictionary, which the deletion of another layer
    /// has just left without a group outside of the deleted ones -, and no wrapper is dissolved. \p handled (may be
    /// nullptr) holds the objects and the shows an earlier call of the same command removed from this container; they
    /// are skipped and the removed ones added.
    static bool changeContainer(Work& work,
                                const PDFContentContainerKey& key,
                                PDFObjectReference layer,
                                PDFContentLayerContentMode mode,
                                const PDFDocument* original,
                                const std::set<PDFObjectReference>& goneLayers,
                                QString* errorText,
                                const std::set<PDFObjectReference>* previousGoneLayers = nullptr,
                                std::set<PDFContentNodeId>* handled = nullptr)
    {
        PDFContentEditSession* session = work.getSession();
        const PDFContentContainerPointer source = session->getContainer(key);
        if (!source || source->isReadOnly() || !source->getRoot())
        {
            return true;
        }

        const std::vector<PDFContentNodeId> wrappers = previousGoneLayers ? std::vector<PDFContentNodeId>() : getWrappers(*source, layer);
        std::vector<PDFContentNodeId> objects;
        std::vector<PDFContentNodeId> shows;
        if (mode == PDFContentLayerContentMode::DeleteContent)
        {
            PDFContentLayers::getContentOfLayer(session, key, layer, original, goneLayers, &objects, &shows);
        }

        std::set<PDFContentNodeId> skipped;
        if (previousGoneLayers)
        {
            std::vector<PDFContentNodeId> previousObjects;
            std::vector<PDFContentNodeId> previousShows;
            PDFContentLayers::getContentOfLayer(session, key, layer, original, *previousGoneLayers, &previousObjects, &previousShows);
            skipped.insert(previousObjects.cbegin(), previousObjects.cend());
            skipped.insert(previousShows.cbegin(), previousShows.cend());
        }
        if (handled)
        {
            skipped.insert(handled->cbegin(), handled->cend());
        }
        if (!skipped.empty())
        {
            auto isSkipped = [&skipped](const PDFContentNodeId& id) { return skipped.count(id) > 0; };
            objects.erase(std::remove_if(objects.begin(), objects.end(), isSkipped), objects.end());
            shows.erase(std::remove_if(shows.begin(), shows.end(), isSkipped), shows.end());
        }
        if (handled)
        {
            handled->insert(objects.cbegin(), objects.cend());
            handled->insert(shows.cbegin(), shows.cend());
        }

        if (wrappers.empty() && objects.empty() && shows.empty())
        {
            return true;
        }

        Work::Container* container = work.getContainer(key, errorText);
        if (!container)
        {
            return false;
        }

        for (const PDFContentNodeId& id : shows)
        {
            if (!removeShow(work, container, id, errorText))
            {
                return false;
            }
        }

        for (const PDFContentNodeId& id : objects)
        {
            if (!container->editor->getNodeData(id) || source->isUnclosed(id))
            {
                continue;
            }

            const PDFContentNodeId parentId = container->editor->getParentId(id);
            const PDFContentNodeId sequenceId = Work::getSequence(container, parentId);
            const PDFContentNodePointer node = container->editor->getNode(id);
            if (!work.removeSequences(container, node, errorText) || !work.removeNode(container, id, errorText))
            {
                return false;
            }
            work.refreshLeaks(container, parentId);
            if (sequenceId.isValid() && !work.finishSequence(container, sequenceId, errorText))
            {
                return false;
            }
        }

        for (auto it = wrappers.rbegin(); it != wrappers.rend(); ++it)
        {
            if (container->editor->getNodeData(*it) && !work.dissolveMarkedContent(container, *it, errorText))
            {
                return false;
            }
        }
        return true;
    }
};

/// AddLayer, RenameLayer, SetLayerProperties, ReorderLayer: the commands of the model alone
class PDFContentLayerModelCommand : public PDFContentModelCommand
{
public:
    using Helper = PDFContentLayerCommandsHelper;

    enum class Operation
    {
        Add,
        Rename,
        SetProperties,
        Reorder
    };

    explicit PDFContentLayerModelCommand(Operation operation) :
        m_operation(operation)
    {

    }

    static std::shared_ptr<PDFContentLayerModelCommand> createAdd(QString name)
    {
        std::shared_ptr<PDFContentLayerModelCommand> command = std::make_shared<PDFContentLayerModelCommand>(Operation::Add);
        command->m_name = std::move(name);
        return command;
    }

    static std::shared_ptr<PDFContentLayerModelCommand> createProperties(Operation operation, PDFObjectReference layer, PDFContentLayerProperties properties)
    {
        std::shared_ptr<PDFContentLayerModelCommand> command = std::make_shared<PDFContentLayerModelCommand>(operation);
        command->m_layer = layer;
        command->m_properties = std::move(properties);
        return command;
    }

    static std::shared_ptr<PDFContentLayerModelCommand> createReorder(PDFObjectReference layer, PDFObjectReference parent, PDFInteger index)
    {
        std::shared_ptr<PDFContentLayerModelCommand> command = std::make_shared<PDFContentLayerModelCommand>(Operation::Reorder);
        command->m_layer = layer;
        command->m_parent = parent;
        command->m_index = index;
        return command;
    }

    virtual QString getText() const override
    {
        switch (m_operation)
        {
            case Operation::Add:
                return PDFContentLayerCommands::tr("New Layer");
            case Operation::Rename:
                return PDFContentLayerCommands::tr("Rename Layer");
            case Operation::SetProperties:
                return PDFContentLayerCommands::tr("Layer Properties");
            case Operation::Reorder:
                return PDFContentLayerCommands::tr("Move Layer");
        }
        return QString();
    }

    virtual QByteArray getType() const override
    {
        switch (m_operation)
        {
            case Operation::Add:
                return PDFContentCommandFactory::TYPE_ADD_LAYER;
            case Operation::Rename:
                return PDFContentCommandFactory::TYPE_RENAME_LAYER;
            case Operation::SetProperties:
                return PDFContentCommandFactory::TYPE_SET_LAYER_PROPERTIES;
            case Operation::Reorder:
                return PDFContentCommandFactory::TYPE_REORDER_LAYER;
        }
        return QByteArray();
    }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        switch (m_operation)
        {
            case Operation::Add:
                object.insert(QLatin1String(PDFContentLayerCommands::KEY_NAME), m_name);
                break;

            case Operation::Rename:
                object.insert(QLatin1String(PDFContentLayerCommands::KEY_LAYER), m_layerText);
                object.insert(QLatin1String(PDFContentLayerCommands::KEY_NAME), m_properties.name.value_or(QString()));
                break;

            case Operation::SetProperties:
                object.insert(QLatin1String(PDFContentLayerCommands::KEY_LAYER), m_layerText);
                if (m_properties.name)
                {
                    object.insert(QLatin1String(PDFContentLayerCommands::KEY_NAME), *m_properties.name);
                }
                if (m_properties.isOn)
                {
                    object.insert(QLatin1String(PDFContentLayerCommands::KEY_ON), *m_properties.isOn);
                }
                if (m_properties.printState)
                {
                    object.insert(QLatin1String(PDFContentLayerCommands::KEY_PRINT), Helper::getUsageStateText(*m_properties.printState));
                }
                if (m_properties.exportState)
                {
                    object.insert(QLatin1String(PDFContentLayerCommands::KEY_EXPORT), Helper::getUsageStateText(*m_properties.exportState));
                }
                if (m_properties.isLocked)
                {
                    object.insert(QLatin1String(PDFContentLayerCommands::KEY_LOCKED), *m_properties.isLocked);
                }
                break;

            case Operation::Reorder:
                object.insert(QLatin1String(PDFContentLayerCommands::KEY_LAYER), m_layerText);
                object.insert(QLatin1String(PDFContentLayerCommands::KEY_PARENT), m_parentText);
                object.insert(QLatin1String(PDFContentLayerCommands::KEY_INDEX), qint64(m_index));
                break;
        }
        return object;
    }

    static PDFContentCommandPointer fromJsonAdd(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        Q_UNUSED(session);
        bool result = PDFContentCommandJson::checkKeys(object, { PDFContentLayerCommands::KEY_NAME }, path, errors);
        QString name;
        result = Helper::readName(object, path, errors, &name) && result;
        return result ? PDFContentLayerCommands::createAddLayer(std::move(name)) : nullptr;
    }

    static PDFContentCommandPointer fromJsonRename(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        bool result = PDFContentCommandJson::checkKeys(object, { PDFContentLayerCommands::KEY_LAYER, PDFContentLayerCommands::KEY_NAME }, path, errors);
        PDFObjectReference layer;
        QString text;
        result = Helper::readLayer(object, PDFContentLayerCommands::KEY_LAYER, session, path, false, errors, &layer, &text) && result;
        QString name;
        result = Helper::readName(object, path, errors, &name) && result;
        if (!result)
        {
            return nullptr;
        }

        PDFContentLayerProperties properties;
        properties.name = std::move(name);
        std::shared_ptr<PDFContentLayerModelCommand> command = createProperties(Operation::Rename, layer, std::move(properties));
        command->m_layerText = text;
        return command;
    }

    static PDFContentCommandPointer fromJsonProperties(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Commands = PDFContentLayerCommands;
        bool result = PDFContentCommandJson::checkKeys(object, { Commands::KEY_LAYER, Commands::KEY_NAME, Commands::KEY_ON, Commands::KEY_PRINT, Commands::KEY_EXPORT, Commands::KEY_LOCKED }, path, errors);
        PDFObjectReference layer;
        QString text;
        result = Helper::readLayer(object, Commands::KEY_LAYER, session, path, false, errors, &layer, &text) && result;

        PDFContentLayerProperties properties;
        if (object.contains(QLatin1String(Commands::KEY_NAME)))
        {
            QString name;
            result = Helper::readName(object, path, errors, &name) && result;
            properties.name = std::move(name);
        }
        result = Helper::readBoolean(object, Commands::KEY_ON, path, errors, &properties.isOn) && result;
        result = Helper::readUsageState(object, Commands::KEY_PRINT, path, errors, &properties.printState) && result;
        result = Helper::readUsageState(object, Commands::KEY_EXPORT, path, errors, &properties.exportState) && result;
        result = Helper::readBoolean(object, Commands::KEY_LOCKED, path, errors, &properties.isLocked) && result;
        if (result && properties.isEmpty())
        {
            PDFContentCommandJson::addError(errors, path, nullptr, Commands::tr("At least one property of the layer is expected."));
            result = false;
        }
        if (!result)
        {
            return nullptr;
        }

        std::shared_ptr<PDFContentLayerModelCommand> command = createProperties(Operation::SetProperties, layer, std::move(properties));
        command->m_layerText = text;
        return command;
    }

    static PDFContentCommandPointer fromJsonReorder(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Commands = PDFContentLayerCommands;
        bool result = PDFContentCommandJson::checkKeys(object, { Commands::KEY_LAYER, Commands::KEY_PARENT, Commands::KEY_INDEX }, path, errors);
        PDFObjectReference layer;
        QString layerText;
        result = Helper::readLayer(object, Commands::KEY_LAYER, session, path, false, errors, &layer, &layerText) && result;
        PDFObjectReference parent;
        QString parentText;
        result = Helper::readLayer(object, Commands::KEY_PARENT, session, path, true, errors, &parent, &parentText) && result;
        PDFInteger index = 0;
        if (!PDFContentCommandJson::readInteger(object.value(QLatin1String(Commands::KEY_INDEX)), 0, std::numeric_limits<int>::max(), &index))
        {
            PDFContentCommandJson::addError(errors, path, Commands::KEY_INDEX, Commands::tr("An index among the layers, from 0, is expected."));
            result = false;
        }
        if (!result)
        {
            return nullptr;
        }

        std::shared_ptr<PDFContentLayerModelCommand> command = createReorder(layer, parent, index);
        command->m_layerText = layerText;
        command->m_parentText = parentText;
        return command;
    }

    PDFObjectReference getAddedLayer() const { return m_addedLayer; }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        const PDFContentLayersModelPointer model = Helper::getModel(work, errorText);
        if (!model)
        {
            return false;
        }

        PDFContentLayersModelPointer after;
        switch (m_operation)
        {
            case Operation::Add:
            {
                const QString name = m_name.trimmed();
                if (name.isEmpty())
                {
                    *errorText = PDFContentLayersModel::tr("A layer needs a name.");
                    return false;
                }
                if (name.size() > PDFContentLayersModel::MAXIMUM_NAME_LENGTH)
                {
                    *errorText = PDFContentLayersModel::tr("The name of a layer is too long.");
                    return false;
                }

                // The group is a new object of the session (dropped with a refused command)
                const PDFObjectReference group = work.getSession()->addNewObject(PDFOptionalContentWriter::createGroup(name));
                after = model->withNewLayer(name, group, errorText);
                if (!after)
                {
                    return false;
                }
                m_addedLayer = group;
                break;
            }

            case Operation::Rename:
            case Operation::SetProperties:
            {
                m_layerText = model->getLayerText(m_layer);
                after = model->withProperties(m_layer, m_properties, errorText);
                if (!after)
                {
                    return false;
                }
                if (*model->getLayer(m_layer) == *after->getLayer(m_layer))
                {
                    setRefusedAsUnchanged(true);
                    Helper::setUnchanged(this, errorText);
                    return false;
                }
                break;
            }

            case Operation::Reorder:
            {
                m_layerText = model->getLayerText(m_layer);
                m_parentText = model->getLayerText(m_parent);
                after = model->withMovedLayer(m_layer, m_parent, m_index, errorText);
                if (!after)
                {
                    return false;
                }
                if (Helper::isEqualOrder(model->getOrder(), after->getOrder()))
                {
                    setRefusedAsUnchanged(true);
                    Helper::setUnchanged(this, errorText);
                    return false;
                }
                break;
            }
        }

        return Helper::applyModel(work, *model, after, PDFObjectReference(), nullptr, errorText);
    }

private:
    static bool registerTypes()
    {
        bool result = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_ADD_LAYER, &PDFContentLayerModelCommand::fromJsonAdd);
        result = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_RENAME_LAYER, &PDFContentLayerModelCommand::fromJsonRename) && result;
        result = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_SET_LAYER_PROPERTIES, &PDFContentLayerModelCommand::fromJsonProperties) && result;
        result = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_REORDER_LAYER, &PDFContentLayerModelCommand::fromJsonReorder) && result;
        return result;
    }

    static const bool s_isRegistered;

    Operation m_operation;
    QString m_name;
    PDFObjectReference m_layer;
    QString m_layerText;
    PDFContentLayerProperties m_properties;
    PDFObjectReference m_parent;
    QString m_parentText = QStringLiteral("none");
    PDFInteger m_index = 0;
    PDFObjectReference m_addedLayer;
};

const bool PDFContentLayerModelCommand::s_isRegistered = PDFContentLayerModelCommand::registerTypes();

/// DeleteLayer (contract 6)
class PDFContentDeleteLayerCommand : public PDFContentModelCommand
{
public:
    using Helper = PDFContentLayerCommandsHelper;

    explicit PDFContentDeleteLayerCommand(PDFObjectReference layer, PDFContentLayerContentMode mode, PDFContentLayerUsagePointer usage) :
        m_layer(layer),
        m_mode(mode),
        m_usage(std::move(usage))
    {

    }

    virtual QString getText() const override { return PDFContentLayerCommands::tr("Delete Layer"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_DELETE_LAYER; }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(PDFContentCommandFactory::TYPE_DELETE_LAYER));
        object.insert(QLatin1String(PDFContentLayerCommands::KEY_LAYER), m_layerText);
        object.insert(QLatin1String(PDFContentLayerCommands::KEY_CONTENT), m_mode == PDFContentLayerContentMode::DeleteContent ? QStringLiteral("delete") : QStringLiteral("keep"));
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Commands = PDFContentLayerCommands;
        bool result = PDFContentCommandJson::checkKeys(object, { Commands::KEY_LAYER, Commands::KEY_CONTENT }, path, errors);
        PDFObjectReference layer;
        QString text;
        result = Helper::readLayer(object, Commands::KEY_LAYER, session, path, false, errors, &layer, &text) && result;

        PDFContentLayerContentMode mode = PDFContentLayerContentMode::KeepContent;
        const QString content = object.value(QLatin1String(Commands::KEY_CONTENT)).toString();
        if (content == QLatin1String("delete"))
        {
            mode = PDFContentLayerContentMode::DeleteContent;
        }
        else if (content != QLatin1String("keep"))
        {
            PDFContentCommandJson::addError(errors, path, Commands::KEY_CONTENT, Commands::tr("One of \"keep\" and \"delete\" is expected."));
            result = false;
        }

        if (!result)
        {
            return nullptr;
        }

        std::shared_ptr<PDFContentDeleteLayerCommand> command = std::make_shared<PDFContentDeleteLayerCommand>(layer, mode, nullptr);
        command->m_layerText = text;
        return command;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        PDFContentEditSession* session = work.getSession();
        const PDFContentLayersModelPointer model = Helper::getModel(work, errorText);
        if (!model)
        {
            return false;
        }

        const PDFContentLayer* layer = model->getLayer(m_layer);
        if (!layer)
        {
            *errorText = PDFContentLayersModel::tr("The layer does not exist.");
            return false;
        }
        m_layerText = model->getLayerText(m_layer);

        // The name of a layer of the document goes into an error text, which an assistant reads and the application
        // shows: sanitized and bounded as every text of the document or of a script in an error of the script path
        const QString name = PDFContentJson::quoteForMessage(PDFContentLayers::getDisplayName(*layer));

        // The uses: those of the dialog, when they are of the current table of replaced objects, else collected here
        PDFContentLayerUsagePointer usage = m_usage;
        if (!usage || usage->replacedObjectsRevision != session->getReplacedObjectsRevision())
        {
            const PDFDocumentPointer document = session->getDocumentWithReplacedObjects();
            usage = PDFContentLayerCounter::collectUsage(document.data(), session->getReplacedObjectsRevision(), nullptr);
        }

        if (!usage || !usage->isComplete)
        {
            *errorText = PDFContentLayerCommands::tr("The document uses its layers at too many places to delete one safely.");
            return false;
        }

        auto itUses = usage->uses.find(m_layer);
        if (itUses != usage->uses.cend())
        {
            if (!itUses->second.expressionOwners.empty())
            {
                *errorText = PDFContentLayerCommands::tr("The layer “%1” is used by a visibility expression of the document (object %2) and cannot be deleted.")
                                 .arg(name)
                                 .arg(itUses->second.expressionOwners.front().objectNumber);
                return false;
            }
            if (!itUses->second.blockedObjects.empty())
            {
                *errorText = PDFContentLayerCommands::tr("The layer “%1” is used at a place of the document, which the editor cannot change (object %2).")
                                 .arg(name)
                                 .arg(itUses->second.blockedObjects.begin()->objectNumber);
                return false;
            }
        }

        const PDFContentLayersModelPointer after = model->withDeletedLayer(m_layer, m_mode, errorText);
        if (!after || !Helper::applyModel(work, *model, after, m_layer, usage.get(), errorText))
        {
            return false;
        }

        // R25-4: ONE rule with the run of the tool (contract 6): a membership dictionary is read as the document the
        // session was opened with has it (each deletion cleans the deleted group out of the session's copy, which
        // would make the answer depend on the order) and every group deleted in the session counts as gone, whatever
        // the mode. A layer deleted with its content EARLIER takes the
        // content of a membership dictionary, whose last group outside of the deleted ones this command deletes
        // (/AnyOn of [A B]: B kept, A deleted with its content - in either order).
        const PDFDocument* original = session->getDocument();
        std::set<PDFObjectReference> goneLayers;
        std::set<PDFObjectReference> previousGoneLayers;
        std::vector<PDFObjectReference> earlierContentLayers;
        for (const auto& item : after->getDeletedLayers())
        {
            goneLayers.insert(item.first);
            if (item.first != m_layer)
            {
                previousGoneLayers.insert(item.first);
                if (item.second == PDFContentLayerContentMode::DeleteContent)
                {
                    earlierContentLayers.push_back(item.first);
                }
            }
        }

        // The loaded containers, which can be changed, in the order of their keys
        for (const PDFContentContainerKey& key : session->getContainerKeys())
        {
            std::set<PDFContentNodeId> handled;
            if (!Helper::changeContainer(work, key, m_layer, m_mode, original, goneLayers, errorText, nullptr, &handled))
            {
                return false;
            }
            for (const PDFObjectReference& earlierLayer : earlierContentLayers)
            {
                if (!Helper::changeContainer(work, key, earlierLayer, PDFContentLayerContentMode::DeleteContent, original, goneLayers, errorText, &previousGoneLayers, &handled))
                {
                    return false;
                }
            }
        }

        return true;
    }

private:
    static bool registerTypes()
    {
        return PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_DELETE_LAYER, &PDFContentDeleteLayerCommand::fromJson);
    }

    static const bool s_isRegistered;

    PDFObjectReference m_layer;
    PDFContentLayerContentMode m_mode;
    PDFContentLayerUsagePointer m_usage;
    QString m_layerText;
};

const bool PDFContentDeleteLayerCommand::s_isRegistered = PDFContentDeleteLayerCommand::registerTypes();

/// RemoveLayerContent: the change of one container by the batches of the run (contract 6, the pages not opened)
class PDFContentRemoveLayerContentCommand : public PDFContentModelCommand
{
public:
    using Helper = PDFContentLayerCommandsHelper;

    explicit PDFContentRemoveLayerContentCommand(PDFContentContainerKey container, std::vector<PDFObjectReference> layers, std::set<PDFObjectReference> goneLayers, const PDFDocument* original) :
        m_container(std::move(container)),
        m_layers(std::move(layers)),
        m_goneLayers(std::move(goneLayers)),
        m_original(original)
    {

    }

    virtual QString getText() const override { return PDFContentLayerCommands::tr("Delete Layer"); }
    virtual QByteArray getType() const override { return QByteArray("remove_layer_content"); }
    virtual QJsonObject toJson() const override { return QJsonObject(); }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        setPlace(work.getSession(), m_container);
        std::set<PDFContentNodeId> handled;
        for (const PDFObjectReference& layer : m_layers)
        {
            if (!Helper::changeContainer(work, m_container, layer, PDFContentLayerContentMode::DeleteContent, m_original, m_goneLayers, errorText, nullptr, &handled))
            {
                return false;
            }
        }
        return true;
    }

private:
    PDFContentContainerKey m_container;
    std::vector<PDFObjectReference> m_layers;
    std::set<PDFObjectReference> m_goneLayers;
    const PDFDocument* m_original;
};

/// AssignLayer (contract 5)
class PDFContentAssignLayerCommand : public PDFContentModelCommand
{
public:
    using Helper = PDFContentLayerCommandsHelper;

    explicit PDFContentAssignLayerCommand(std::vector<PDFContentNodeReference> nodes, PDFObjectReference layer) :
        m_nodes(std::move(nodes)),
        m_layer(layer)
    {
        if (!m_nodes.empty())
        {
            setPlace(nullptr, m_nodes.front().container);
        }
    }

    virtual QString getText() const override { return PDFContentLayerCommands::tr("Move to Layer"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_ASSIGN_LAYER; }

    /// PDFContentLayerCommands::getMovedObjects
    const std::vector<PDFContentNodeReference>& getMovedObjects() const { return m_movedObjects; }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(PDFContentCommandFactory::TYPE_ASSIGN_LAYER));
        object.insert(QLatin1String(PDFContentCommandJson::KEY_IDS), writeIds(m_nodes));
        object.insert(QLatin1String(PDFContentLayerCommands::KEY_LAYER), m_layerText);
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        bool result = PDFContentCommandJson::checkKeys(object, { PDFContentJson::KEY_ID, PDFContentCommandJson::KEY_IDS, PDFContentLayerCommands::KEY_LAYER }, path, errors);
        std::vector<PDFContentNodeReference> nodes;
        result = PDFContentCommandJson::readNodes(object, session, path, errors, &nodes) && result;
        PDFObjectReference layer;
        QString text;
        result = Helper::readLayer(object, PDFContentLayerCommands::KEY_LAYER, session, path, true, errors, &layer, &text) && result;
        if (!result)
        {
            return nullptr;
        }

        std::shared_ptr<PDFContentAssignLayerCommand> command = std::make_shared<PDFContentAssignLayerCommand>(std::move(nodes), layer);
        command->m_layerText = text;
        return command;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        using Kind = PDFContentNodeKind;

        PDFContentEditSession* session = work.getSession();
        const PDFContentLayersModelPointer model = Helper::getModel(work, errorText);
        if (!model)
        {
            return false;
        }

        if (m_layer.isValid() && !model->getLayer(m_layer))
        {
            *errorText = PDFContentLayersModel::tr("The layer does not exist.");
            return false;
        }
        m_layerText = model->getLayerText(m_layer);

        if (!checkNodes(m_nodes, PDFContentLayerCommands::tr("Choose the objects to move to a layer."), errorText))
        {
            return false;
        }

        const PDFContentContainerKey key = m_nodes.front().container;
        for (const PDFContentNodeReference& reference : m_nodes)
        {
            if (reference.container != key)
            {
                *errorText = PDFContentLayerCommands::tr("The objects moved to a layer must be on the page or in one form.");
                return false;
            }
        }

        Work::Container* container = work.getContainer(key, errorText);
        if (!container)
        {
            return false;
        }
        setPlace(session, key);

        // Every object is checked in the tree before the command
        const PDFContentContainer& source = *container->source;
        std::set<PDFContentNodeId> named;
        for (const PDFContentNodeReference& reference : m_nodes)
        {
            const PDFContentNodePointer node = source.getNode(reference.node);
            if (!node || node->getKind() == Kind::Root)
            {
                *errorText = PDFTranslationContext::tr("The object does not exist.");
                return false;
            }

            if (node->getKind() == Kind::TextShow || Work::isInSourceTextObject(container, reference.node))
            {
                *errorText = PDFContentLayerCommands::tr("A part of a text cannot be moved to a layer; the whole text object is in one layer.");
                return false;
            }

            if (node->getKind() == Kind::Opaque || node->getKind() == Kind::StateRun || (node->getKind() == Kind::Path && node->getData().paint.isClippingPath()))
            {
                *errorText = PDFContentLayerCommands::tr("A clipping path, a change of the graphics state and content the editor does not understand cannot be moved to a layer alone.");
                return false;
            }

            if (source.isUnclosed(reference.node))
            {
                *errorText = PDFContentLayerCommands::tr("The object is not closed in the content, so it cannot be moved to a layer.");
                return false;
            }

            const PDFContentLayers::NodeLayer layer = PDFContentLayers::getLayerOfNode(session, key, reference.node);
            if (layer.isOfXObject)
            {
                *errorText = PDFContentLayerCommands::tr("The image or form is assigned to a layer by its own dictionary; it cannot be moved to a layer here.");
                return false;
            }
            if (layer.isMembership)
            {
                *errorText = PDFContentLayerCommands::tr("The object is shown by a visibility rule of the document (a membership dictionary); it cannot be moved to a layer.");
                return false;
            }

            named.insert(reference.node);
        }

        // A selected tagged sequence without a layer gets the layer INSIDE of it: its children are named instead (fix
        // wave E4, R22-11; ISO 32000-2, 8.11.3.2: "the optional content markers should be nested inside the other
        // marked-content"); the sequence, its MCID and the structure stay as they are. A sequence in a layer already
        // is moved as any other node (its wrapper is changed or split).
        if (m_layer.isValid())
        {
            std::set<PDFContentNodeId> expanded;
            for (const PDFContentNodeId& id : named)
            {
                const PDFContentNodePointer node = source.getNode(id);
                if (node->getKind() == Kind::MarkedContent && node->getData().mcid && !node->getData().optionalContent.isValid() &&
                    !PDFContentLayers::getLayerOfNode(session, key, id).reference.isValid())
                {
                    for (const PDFContentNodePointer& child : node->getChildren())
                    {
                        if (child)
                        {
                            expanded.insert(child->getId());
                        }
                    }
                    continue;
                }
                expanded.insert(id);
            }
            named = std::move(expanded);
        }

        // A node, whose ancestor is named too, is carried by the ancestor
        std::map<PDFContentNodeId, std::vector<std::pair<PDFInteger, PDFContentNodeId>>> byParent;
        for (const PDFContentNodeId& id : named)
        {
            bool isCarried = false;
            PDFContentNodePointer parent = source.getParent(id);
            for (int depth = 0; parent && depth <= PDFContentContainer::MAXIMUM_DEPTH + 2; ++depth)
            {
                if (named.count(parent->getId()))
                {
                    isCarried = true;
                    break;
                }
                parent = source.getParent(parent->getId());
            }

            if (!isCarried)
            {
                const PDFContentNodePointer node = source.getNode(id);
                byParent[node->getParentId()].emplace_back(source.getIndexInParent(id), id);
            }
        }

        // The runs: per parent, the maximal runs of named siblings; a state run or a clipping path between two named
        // siblings belongs to the run; a marked content of a layer is a run of its own (it is changed, never wrapped)
        struct Run
        {
            PDFContentNodeId parentId;
            std::vector<PDFContentNodeId> nodes;
            bool isWrapper = false;
        };

        std::vector<Run> runs;
        for (auto& item : byParent)
        {
            std::vector<std::pair<PDFInteger, PDFContentNodeId>>& children = item.second;
            std::sort(children.begin(), children.end());
            const PDFContentNodePointer parent = source.getNode(item.first);
            if (!parent)
            {
                continue;
            }

            const std::vector<PDFContentNodePointer>& siblings = parent->getChildren();
            Run current;
            PDFInteger lastIndex = -1;
            for (const auto& child : children)
            {
                const PDFContentNodePointer node = source.getNode(child.second);
                const bool isWrapper = Helper::isLayerWrapper(source, *node);

                bool isJoined = !current.nodes.empty() && !current.isWrapper && !isWrapper;
                for (PDFInteger i = lastIndex + 1; isJoined && i < child.first; ++i)
                {
                    const PDFContentNode& between = *siblings[size_t(i)];
                    isJoined = between.getKind() == Kind::StateRun || (between.getKind() == Kind::Path && between.getData().paint.isClippingPath());
                }

                if (isJoined)
                {
                    for (PDFInteger i = lastIndex + 1; i < child.first; ++i)
                    {
                        current.nodes.push_back(siblings[size_t(i)]->getId());
                    }
                }
                else if (!current.nodes.empty())
                {
                    runs.push_back(std::move(current));
                    current = Run();
                }

                current.parentId = item.first;
                current.isWrapper = isWrapper;
                current.nodes.push_back(child.second);
                lastIndex = child.first;
            }
            if (!current.nodes.empty())
            {
                runs.push_back(std::move(current));
            }
        }

        bool isChanged = false;
        std::vector<PDFContentNodeReference> movedObjects;
        for (const Run& run : runs)
        {
            bool isRunChanged = false;
            if (!processRun(work, container, run.parentId, run.nodes, run.isWrapper, &isRunChanged, errorText))
            {
                return false;
            }
            isChanged = isChanged || isRunChanged;

            // The objects of the run (getMovedObjects): the named nodes, not the state runs and clipping paths it carries
            for (size_t i = 0; isRunChanged && i < run.nodes.size(); ++i)
            {
                const PDFContentNodeId id = run.nodes[i];
                const PDFContentNodePointer node = source.getNode(id);
                const bool isObject = node && node->getKind() != Kind::StateRun && !(node->getKind() == Kind::Path && node->getData().paint.isClippingPath());
                if (named.count(id) && isObject)
                {
                    movedObjects.push_back(PDFContentNodeReference{ key, id });
                }
            }
        }

        if (!isChanged)
        {
            setRefusedAsUnchanged(true);
            Helper::setUnchanged(this, errorText);
            return false;
        }

        m_movedObjects = std::move(movedObjects);
        return true;
    }

private:
    /// One run of siblings to the layer of the command
    bool processRun(Work& work, Work::Container* container, PDFContentNodeId parentId, const std::vector<PDFContentNodeId>& nodes, bool isWrapper, bool* isChanged, QString* errorText)
    {
        PDFContentEditSession* session = work.getSession();
        const PDFContentContainer& source = *container->source;

        if (isWrapper)
        {
            // A marked content of a layer named itself: it is changed (or dissolved), never nested
            const PDFContentNodeId wrapperId = nodes.front();
            if (source.getNode(wrapperId)->getData().optionalContent == m_layer)
            {
                return true;
            }
            *isChanged = true;
            return changeWrapper(work, container, wrapperId, errorText);
        }

        // The layer, in which the run stands: of its parent (or above)
        PDFContentLayers::NodeLayer layer;
        if (source.getNode(parentId) && source.getNode(parentId)->getKind() != PDFContentNodeKind::Root)
        {
            layer = PDFContentLayers::getLayerOfNode(session, container->key, parentId);
        }

        if (layer.reference == m_layer)
        {
            // In that layer already (or in no layer for "none")
            return true;
        }

        if (layer.isMembership)
        {
            *errorText = PDFContentLayerCommands::tr("The object is shown by a visibility rule of the document (a membership dictionary); it cannot be moved to a layer.");
            return false;
        }

        if (layer.reference.isValid() && layer.wrapper != parentId)
        {
            *errorText = PDFContentLayerCommands::tr("The object is inside of a group, which is in a layer; move the whole group to the layer.");
            return false;
        }

        *isChanged = true;
        if (!layer.reference.isValid())
        {
            return wrapRun(work, container, parentId, nodes, errorText);
        }
        return moveOutOfWrapper(work, container, parentId, nodes, errorText);
    }

    /// The wrapper itself becomes one of the layer of the command, or is dissolved for "none"
    bool changeWrapper(Work& work, Work::Container* container, PDFContentNodeId wrapperId, QString* errorText)
    {
        if (!m_layer.isValid())
        {
            return work.dissolveMarkedContent(container, wrapperId, errorText);
        }

        PDFContentNode::Data data = *container->editor->getNodeData(wrapperId);
        data.tag = "OC";
        data.properties = PDFObject::createReference(m_layer);
        data.optionalContent = m_layer;
        if (!Helper::createLayerOperation(work, container, m_layer, &data.propertiesName, &data.prefix, errorText))
        {
            return false;
        }
        data.isModified = true;
        work.setNodeData(container, wrapperId, std::move(data));
        return true;
    }

    /// A run of nodes without a layer: into the neighbor of the same layer, else into a new wrapper at its place
    bool wrapRun(Work& work, Work::Container* container, PDFContentNodeId parentId, const std::vector<PDFContentNodeId>& nodes, QString* errorText)
    {
        using Kind = PDFContentNodeKind;
        const PDFContentContainer& source = *container->source;

        const PDFInteger first = Work::getIndex(container, nodes.front());
        const PDFInteger last = Work::getIndex(container, nodes.back());
        const PDFInteger count = Work::getChildCount(container, parentId);

        auto isNeighbor = [&](PDFContentNodeId id)
        {
            const PDFContentNode::Data* data = container->editor->getNodeData(id);
            return data && data->kind == Kind::MarkedContent && data->optionalContent == m_layer && !data->mcid && !source.isUnclosed(id);
        };

        // The neighbor in front: only state runs between
        std::vector<PDFContentNodeId> between;
        for (PDFInteger i = first - 1; i >= 0; --i)
        {
            const PDFContentNodeId id = container->editor->getChildId(parentId, i);
            if (isNeighbor(id))
            {
                std::reverse(between.begin(), between.end());
                for (const PDFContentNodeId& item : between)
                {
                    if (!work.moveNode(container, item, id, -1, errorText))
                    {
                        return false;
                    }
                }
                for (const PDFContentNodeId& item : nodes)
                {
                    if (!work.moveNode(container, item, id, -1, errorText))
                    {
                        return false;
                    }
                }
                work.refreshLeaks(container, id);
                return true;
            }
            if (container->editor->getNodeData(id)->kind != Kind::StateRun)
            {
                break;
            }
            between.push_back(id);
        }

        // The neighbor behind
        between.clear();
        for (PDFInteger i = last + 1; i < count; ++i)
        {
            const PDFContentNodeId id = container->editor->getChildId(parentId, i);
            if (isNeighbor(id))
            {
                PDFInteger index = 0;
                for (const PDFContentNodeId& item : nodes)
                {
                    if (!work.moveNode(container, item, id, index++, errorText))
                    {
                        return false;
                    }
                }
                for (const PDFContentNodeId& item : between)
                {
                    if (!work.moveNode(container, item, id, index++, errorText))
                    {
                        return false;
                    }
                }
                work.refreshLeaks(container, id);
                return true;
            }
            if (container->editor->getNodeData(id)->kind != Kind::StateRun)
            {
                break;
            }
            between.push_back(id);
        }

        PDFContentNodeId wrapperId;
        if (!Helper::insertLayerWrapper(work, container, m_layer, parentId, first, Helper::getNodeState(container, nodes.front()), &wrapperId, errorText))
        {
            return false;
        }
        for (const PDFContentNodeId& item : nodes)
        {
            if (!work.moveNode(container, item, wrapperId, -1, errorText))
            {
                return false;
            }
        }
        work.refreshLeaks(container, wrapperId);
        return true;
    }

    /// A run, whose parent is a wrapper of another layer: the wrapper is changed, when the run is all its content,
    /// else split at the run (the content behind the run goes into a wrapper like the original one)
    bool moveOutOfWrapper(Work& work, Work::Container* container, PDFContentNodeId wrapperId, const std::vector<PDFContentNodeId>& nodes, QString* errorText)
    {
        const PDFInteger first = Work::getIndex(container, nodes.front());
        const PDFInteger last = Work::getIndex(container, nodes.back());
        const PDFInteger count = Work::getChildCount(container, wrapperId);

        std::vector<PDFContentNodeId> before;
        std::vector<PDFContentNodeId> after;
        bool hasContentBefore = false;
        bool hasContentAfter = false;
        for (PDFInteger i = 0; i < count; ++i)
        {
            const PDFContentNodeId id = container->editor->getChildId(wrapperId, i);
            if (i < first)
            {
                before.push_back(id);
                hasContentBefore = hasContentBefore || Helper::isContent(container, id);
            }
            else if (i > last)
            {
                after.push_back(id);
                hasContentAfter = hasContentAfter || Helper::isContent(container, id);
            }
        }

        if (!hasContentBefore && !hasContentAfter)
        {
            return changeWrapper(work, container, wrapperId, errorText);
        }

        const PDFContentNode::Data original = *container->editor->getNodeData(wrapperId);
        const PDFContentNodeId parentId = original.parentId;
        const PDFInteger place = Work::getIndex(container, wrapperId) + 1;

        // The content behind the run: a wrapper like the original one, behind the original
        if (hasContentAfter)
        {
            PDFContentNodeId copyId;
            if (!work.insertMarkedContentLike(container, original, std::nullopt, parentId, place, Helper::getNodeState(container, after.front()), &copyId, errorText))
            {
                return false;
            }
            for (const PDFContentNodeId& item : after)
            {
                if (!work.moveNode(container, item, copyId, -1, errorText))
                {
                    return false;
                }
            }
            work.refreshLeaks(container, copyId);
        }

        // The run between them: in its new wrapper, or bare for "none"
        if (m_layer.isValid())
        {
            PDFContentNodeId newId;
            if (!Helper::insertLayerWrapper(work, container, m_layer, parentId, place, Helper::getNodeState(container, nodes.front()), &newId, errorText))
            {
                return false;
            }
            for (const PDFContentNodeId& item : nodes)
            {
                if (!work.moveNode(container, item, newId, -1, errorText))
                {
                    return false;
                }
            }
            work.refreshLeaks(container, newId);
        }
        else
        {
            PDFInteger index = place;
            for (const PDFContentNodeId& item : nodes)
            {
                if (!work.moveNode(container, item, parentId, index++, errorText))
                {
                    return false;
                }
            }
        }

        // The original wrapper keeps the content in front of the run; without any it is dissolved (its state runs stay)
        if (!hasContentBefore)
        {
            return work.dissolveMarkedContent(container, wrapperId, errorText);
        }
        work.refreshLeaks(container, wrapperId);
        return true;
    }

    static bool registerTypes()
    {
        return PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_ASSIGN_LAYER, &PDFContentAssignLayerCommand::fromJson);
    }

    static const bool s_isRegistered;

    std::vector<PDFContentNodeReference> m_nodes;
    PDFObjectReference m_layer;
    QString m_layerText = QStringLiteral("none");
    std::vector<PDFContentNodeReference> m_movedObjects;    ///< getMovedObjects: set by the computation of the first apply
};

const bool PDFContentAssignLayerCommand::s_isRegistered = PDFContentAssignLayerCommand::registerTypes();

PDFContentCommandPointer PDFContentLayerCommands::createAddLayer(QString name)
{
    return PDFContentLayerModelCommand::createAdd(std::move(name));
}

PDFContentCommandPointer PDFContentLayerCommands::createRenameLayer(PDFObjectReference layer, QString name)
{
    PDFContentLayerProperties properties;
    properties.name = std::move(name);
    return PDFContentLayerModelCommand::createProperties(PDFContentLayerModelCommand::Operation::Rename, layer, std::move(properties));
}

PDFContentCommandPointer PDFContentLayerCommands::createSetLayerProperties(PDFObjectReference layer, PDFContentLayerProperties properties)
{
    return PDFContentLayerModelCommand::createProperties(PDFContentLayerModelCommand::Operation::SetProperties, layer, std::move(properties));
}

PDFContentCommandPointer PDFContentLayerCommands::createReorderLayer(PDFObjectReference layer, PDFObjectReference parent, PDFInteger index)
{
    return PDFContentLayerModelCommand::createReorder(layer, parent, index);
}

PDFContentCommandPointer PDFContentLayerCommands::createDeleteLayer(PDFObjectReference layer, PDFContentLayerContentMode mode, PDFContentLayerUsagePointer usage)
{
    return std::make_shared<PDFContentDeleteLayerCommand>(layer, mode, std::move(usage));
}

PDFContentCommandPointer PDFContentLayerCommands::createRemoveLayerContent(PDFContentContainerKey container,
                                                                          std::vector<PDFObjectReference> layers,
                                                                          std::set<PDFObjectReference> goneLayers,
                                                                          const PDFDocument* original)
{
    return std::make_shared<PDFContentRemoveLayerContentCommand>(std::move(container), std::move(layers), std::move(goneLayers), original);
}

bool PDFContentLayerCommands::hasLayerContent(const PDFContentEditSession* session,
                                              const PDFContentContainerKey& container,
                                              const std::vector<PDFObjectReference>& layers,
                                              const std::set<PDFObjectReference>& goneLayers,
                                              const PDFDocument* original)
{
    const PDFContentContainerPointer content = session ? session->getContainer(container) : nullptr;
    if (!content || !content->getRoot())
    {
        return false;
    }

    for (const PDFObjectReference& layer : layers)
    {
        std::vector<PDFContentNodeId> objects;
        std::vector<PDFContentNodeId> shows;
        PDFContentLayers::getContentOfLayer(session, container, layer, original, goneLayers, &objects, &shows);
        if (!objects.empty() || !shows.empty())
        {
            return true;
        }
    }
    return false;
}

PDFContentCommandPointer PDFContentLayerCommands::createAssignLayer(std::vector<PDFContentNodeReference> nodes, PDFObjectReference layer)
{
    return std::make_shared<PDFContentAssignLayerCommand>(std::move(nodes), layer);
}

PDFObjectReference PDFContentLayerCommands::getAddedLayer(const PDFContentCommandPointer& command)
{
    const PDFContentLayerModelCommand* modelCommand = dynamic_cast<const PDFContentLayerModelCommand*>(command.get());
    return modelCommand ? modelCommand->getAddedLayer() : PDFObjectReference();
}

std::vector<PDFContentNodeReference> PDFContentLayerCommands::getMovedObjects(const PDFContentCommandPointer& command)
{
    const PDFContentAssignLayerCommand* assignCommand = dynamic_cast<const PDFContentAssignLayerCommand*>(command.get());
    return assignCommand ? assignCommand->getMovedObjects() : std::vector<PDFContentNodeReference>();
}

}   // namespace pdf
